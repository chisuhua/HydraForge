// tests/test_subengine_wire_envelope.cpp
// ADR-0023 v1.1 V1 ③ 段：方案 A′（无 seam 真桥接单 run 端到端矩阵）+ (b) wire-only。
// 覆盖 S1..S7（见 improvement `## 关键场景`）与 AC-5 / AC-13 / AC-15 / AC-16 / AC-17 / AC-18。
#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/plugin/plugin_loader.h>
#include <agenticdsl/tools/tool_call_executor.h>

#include "common/llm/mock_provider.h"
#include "common/policy/agent_mode_policy.h"
#include "common/policy/approval_callbacks.h"
#include "common/tools/coordinator_backend.h"
#include "common/runtime/stream_handle.h"
#include "test_helpers/dsl_harness.h"
#include "common/tools/registry.h"
#include "core/engine.h"
#include "core/types/node.h"
#include "core/types/tool_result.h"
#include "executor/node_executor.h"

#include <cstdlib>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;
using namespace agenticdsl;

namespace {

const char* kDummyMain = R"(
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/end"]}
  - {id: end, type: end}
# --- END AgenticDSL ---
```
)";

std::string loop_agent_so() {
  return std::string(HYDRAFORGE_BUILD_DIR) + "/pdk/loop_agent/libLoopAgent.so";
}

void ensure_plugin_path_env() {
  if (std::getenv("HYDRAFORGE_PLUGIN_PATH")) return;
  auto p = fs::path(loop_agent_so());
  auto pdk_dir = p.parent_path().parent_path().string();
  setenv("HYDRAFORGE_PLUGIN_PATH", pdk_dir.c_str(), 0);
}

std::string markdown_with_nodes(const std::string& nodes_yaml) {
  return std::string("### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\n") +
         "graph_type: subgraph\nnodes:\n" + nodes_yaml + "\n# --- END AgenticDSL ---\n```\n";
}

std::string plan_with_tool_call(const std::string& tool, const std::string& args = "{}") {
  return "### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\n"
         "graph_type: subgraph\nnodes:\n"
         "  - {id: start, type: start, next: [\"/main/t\"]}\n"
         "  - {id: t, type: tool_call, tool: \"" + tool + "\", arguments: " + args +
         ", output_keys: [\"r\"]}\n"
         "# --- END AgenticDSL ---\n```\n";
}

// 内层 plan：heading 用单 `#`（`###` 会撞 Inja line_statement 前缀 `##`）。
std::string plan_with_tool_call_single_hash(const std::string& tool, const std::string& args = "{}") {
  return "# AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\n"
         "graph_type: subgraph\nnodes:\n"
         "  - {id: start, type: start, next: [\"/main/t\"]}\n"
         "  - {id: t, type: tool_call, tool: \"" + tool + "\", arguments: " + args +
         ", output_keys: [\"r\"]}\n"
         "# --- END AgenticDSL ---\n```\n";
}

// 外层 plan：单节点 tool_call loop/execute_plan，参数 plan = 内层 plan（YAML 双引号转义）。
std::string nested_execute_plan(const std::string& inner_plan) {
  std::string esc;
  for (char c : inner_plan) {
    if (c == '\\') esc += "\\\\";
    else if (c == '"') esc += "\\\"";
    else if (c == '\n') esc += "\\n";
    else if (c == '#') esc += "\\x23";  // 防 extract_pathed_blocks 先命中内层标记
    else esc += c;
  }
  return "### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\n"
         "graph_type: subgraph\nnodes:\n"
         "  - {id: start, type: start, next: [\"/main/t\"]}\n"
         "  - {id: t, type: tool_call, tool: \"loop/execute_plan\", arguments: {plan: \"" +
         esc + "\"}, output_keys: [\"r\"]}\n"
         "# --- END AgenticDSL ---\n```\n";
}

nlohmann::json parse_or_empty(const std::string& s) {
  try { return nlohmann::json::parse(s); } catch (...) { return nlohmann::json::object(); }
}

struct ScopedLoopDir {
  std::string saved;
  bool had_saved = false;
  explicit ScopedLoopDir(const fs::path& dir) {
    if (const char* old = std::getenv("HYDRAFORGE_LOOP_DIR")) { saved = old; had_saved = true; }
    setenv("HYDRAFORGE_LOOP_DIR", dir.string().c_str(), 1);
  }
  ~ScopedLoopDir() {
    if (had_saved) setenv("HYDRAFORGE_LOOP_DIR", saved.c_str(), 1);
    else unsetenv("HYDRAFORGE_LOOP_DIR");
  }
};

struct LoopFixture {
  hydraforge::PluginLoader loader;
  std::unique_ptr<DSLEngine> engine;
  MockLLMProvider* provider = nullptr;
  ILLMProvider* parent = nullptr;

  LoopFixture() {
    ensure_plugin_path_env();
    engine = DSLEngine::from_markdown(kDummyMain);
    REQUIRE(engine != nullptr);
    auto mock_up = std::make_unique<MockLLMProvider>();
    provider = mock_up.get();
    engine->set_llm_provider(std::move(mock_up));
    parent = engine->get_llm_provider();
    REQUIRE(loader.load_so(loop_agent_so(), engine->get_tool_registry()));
  }
};

struct EventLog {
  std::mutex mu;
  std::vector<BusEvent> ends;
  std::vector<BusEvent> audits;
};

struct RowOutcome {
  nlohmann::json msg;
  ToolResult result;
  std::vector<BusEvent> ends;
  std::vector<BusEvent> audits;
};

// 单 run 执行一行：execute_tool_calls（no-backend 或 backend）+ 三投影采集。
RowOutcome run_row(LoopFixture& f, const std::string& tool_name, const std::string& args_json,
                   bool with_backend, LlmProviderResolver resolver) {
  RowOutcome out;
  auto bus = std::make_shared<InMemoryBus>();
  EventLog log;
  bus->subscribe("tool.execution.end", [&](const BusEvent& ev) {
    std::lock_guard<std::mutex> l(log.mu);
    log.ends.push_back(ev);
  });
  bus->subscribe("tool.audit.completed", [&](const BusEvent& ev) {
    std::lock_guard<std::mutex> l(log.mu);
    log.audits.push_back(ev);
  });

  std::unique_ptr<CoordinatorBackend> backend;
  if (with_backend) {
    auto policy = std::make_shared<AgentModePolicy>();
    backend = std::make_unique<CoordinatorBackend>(
        f.engine->get_tool_registry(), policy, ToolApprovalGate{},
        bus, "sess-m", "workflow", make_test_auto_callback(true));
  }

  const std::vector<ToolCall> calls = {ToolCall{"c1", tool_name, args_json}};
  auto batch = execute_tool_calls(f.engine->get_tool_registry(), calls, "sess-m", bus.get(),
                                  {}, {}, {}, backend.get(), ToolCallProtocol::kUnset,
                                  false, nullptr, std::stop_token{}, resolver);
  bus->wait_for_drain();

  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE(batch.tool_messages.size() == 1);
  out.msg = parse_or_empty(batch.tool_messages[0].content);
  out.result = batch.outcomes[0].result;
  out.ends = log.ends;
  out.audits = log.audits;
  return out;
}

void check_row_three_projections(const RowOutcome& out, const std::string& code,
                                 bool with_backend, const std::string& label,
                                 bool expect_subengine_ran = true) {
  INFO("row=" << label << " code=" << code << " msg=" << out.msg.dump());
  // 桥接产出端（经 extract_error_fields 落入 result.meta）
  CHECK(out.result.meta.value("error_code", std::string{}) == code);
  // tool message
  CHECK(out.msg["ok"] == false);
  CHECK(out.msg["meta"]["error_code"] == code);
  // tool.execution.end
  REQUIRE(out.ends.size() == 1);
  CHECK(out.ends[0].payload.data.value("ok", true) == false);
  CHECK(out.ends[0].payload.data.value("error_code", std::string{}) == code);
  // tool.audit.completed（仅 backend 路）
  if (with_backend) {
    REQUIRE(out.audits.size() == 1);
    CHECK(out.audits[0].payload.data.value("error_code", std::string{}) == code);
    CHECK(out.audits[0].payload.meta.value("error_code", std::string{}) == code);
  } else {
    CHECK(out.audits.size() == 0);
  }
  // AC-5（子引擎确已运行证据）：桥接用例的错误文案须含「Node execution failed: Tool '…' failed:」
  // 形态 —— 外层 pre-child guard 路径（pdk_entry.cpp:600 / :1104-1122 / :1182-1193 /
  // :1215-1229 / :812-815）不会产出该形态 ⇒ 据此排除「窄路径冒充真桥接」。
  // S2（BudgetExhausted 预算入口）走预算准入、工具未运行 ⇒ 传 expect_subengine_ran=false。
  if (expect_subengine_ran) {
    const std::string err_text = out.msg.value("meta", nlohmann::json::object())
                                     .value("error_message", std::string{});
    CHECK(err_text.find("Node execution failed: Tool '") != std::string::npos);
    CHECK(err_text.find("' failed:") != std::string::npos);
  }
  // AC-7（error_code_normalized 回归）：6 码失败结果的 meta 不得含该键。
  // 本函数覆盖 S1 的 5 码（InvalidParams / Cancelled / ProviderNotConfigured /
  // ToolNotRegistered / PermissionDenied）+ S2 的 BudgetExhausted = 6 码 × 两路。
  CHECK_FALSE(out.result.meta.contains("error_code_normalized"));
  CHECK_FALSE(out.msg.value("meta", nlohmann::json::object()).contains("error_code_normalized"));
  CHECK_FALSE(out.ends[0].payload.meta.contains("error_code_normalized"));
  if (with_backend) {
    CHECK_FALSE(out.audits[0].payload.meta.contains("error_code_normalized"));
  }
  REQUIRE(code != "Unknown");
}

} // namespace

// ── S1：A′ 6 行矩阵（5 码 wire + 1 码预算）× 两路（no-backend / backend） ──

TEST_CASE("S1-A′ 矩阵：5 码 wire 路径 × 两路三投影", "[subengine][wire-envelope][e2e]") {
  LoopFixture f;

  auto plan_arg = [](const std::string& tool, const std::string& args = "{}") {
    return nlohmann::json({{"plan", plan_with_tool_call(tool, args)}}).dump();
  };

  for (bool backend : {false, true}) {
    // 1) InvalidParams —— loop/decide_react 缺 response
    {
      auto r = run_row(f, "loop/execute_plan", plan_arg("loop/decide_react"), backend,
                       [p = f.parent]() -> ILLMProvider* { return p; });
      check_row_three_projections(r, "InvalidParams", backend,
                                  backend ? "InvalidParams/backend" : "InvalidParams/no-backend");
    }
    // 2) Cancelled —— loop/process_task + Mock 返回 LLMError::Code::Cancelled
    {
      f.provider->set_simulate_error(LLMError::Code::Cancelled, "cancelled by mock");
      auto r = run_row(f, "loop/execute_plan",
                       plan_arg("loop/process_task", R"({task_id: t1, input: hi})"), backend,
                       [p = f.parent]() -> ILLMProvider* { return p; });
      f.provider->reset();
      check_row_three_projections(r, "Cancelled", backend,
                                  backend ? "Cancelled/backend" : "Cancelled/no-backend");
    }
    // 3) ProviderNotConfigured —— 计数 resolver（第 1 次外层返回 mock，后续 nullptr）
    {
      int n = 0;
      auto counting = [p = f.parent, &n]() -> ILLMProvider* {
        return (n++ == 0) ? p : nullptr;
      };
      auto r = run_row(f, "loop/execute_plan",
                       plan_arg("loop/process_task", R"({task_id: t1, input: hi})"), backend,
                       counting);
      check_row_three_projections(r, "ProviderNotConfigured", backend,
                                  backend ? "ProviderNotConfigured/backend"
                                          : "ProviderNotConfigured/no-backend");
    }
    // 4) ToolNotRegistered —— 嵌套 loop/execute_plan → foo/not_registered
    {
      const std::string outer = nested_execute_plan(plan_with_tool_call_single_hash("foo/not_registered"));
      auto r = run_row(f, "loop/execute_plan", nlohmann::json({{"plan", outer}}).dump(), backend,
                       [p = f.parent]() -> ILLMProvider* { return p; });
      check_row_three_projections(r, "ToolNotRegistered", backend,
                                  backend ? "ToolNotRegistered/backend"
                                          : "ToolNotRegistered/no-backend");
    }
    // 5) PermissionDenied —— 嵌套 loop/execute_plan → llama-default
    {
      const std::string outer = nested_execute_plan(plan_with_tool_call_single_hash("llama-default"));
      auto r = run_row(f, "loop/execute_plan", nlohmann::json({{"plan", outer}}).dump(), backend,
                       [p = f.parent]() -> ILLMProvider* { return p; });
      check_row_three_projections(r, "PermissionDenied", backend,
                                  backend ? "PermissionDenied/backend" : "PermissionDenied/no-backend");
    }
  }
}

// ── S2：BudgetExhausted 预算入口（loop/run + /__meta__ max_nodes: 0；非 wire 判别力） ──
TEST_CASE("S2: BudgetExhausted via loop/run max_nodes:0 (预算入口 / 防回归)",
          "[subengine][wire-envelope][e2e]") {
  LoopFixture f;
  auto tmp = fs::temp_directory_path() / "hydraforge_wire_env_loop_budget";
  fs::remove_all(tmp);
  fs::create_directories(tmp);
  {
    std::ofstream out(tmp / "react.agent.md");
    out << "### AgenticDSL `/__meta__`\n```yaml\n# --- BEGIN AgenticDSL ---\n"
           "execution_budget:\n  max_nodes: 0\n"
           "# --- END AgenticDSL ---\n```\n\n"
        << plan_with_tool_call("foo/not_registered");
  }
  ScopedLoopDir guard(tmp);

  for (bool backend : {false, true}) {
    auto r = run_row(f, "loop/run", nlohmann::json({{"loop_type", "react"}, {"prompt", "x"}}).dump(),
                     backend, [p = f.parent]() -> ILLMProvider* { return p; });
    check_row_three_projections(r, "BudgetExhausted", backend,
                                backend ? "BudgetExhausted/backend" : "BudgetExhausted/no-backend",
                                false);  // 预算入口：工具未运行 ⇒ 无「子引擎确已运行」形态
  }
  fs::remove_all(tmp);
}

// ── S3：ok=true 负向行（清码点不回退） ──
TEST_CASE("S3: ok=true negative row carries no error_code", "[subengine][wire-envelope][e2e]") {
  LoopFixture f;
  const std::string ok_plan = markdown_with_nodes(
      "  - {id: start, type: start, next: [\"/main/end\"]}\n"
      "  - {id: end, type: end}\n");
  for (bool backend : {false, true}) {
    auto r = run_row(f, "loop/execute_plan", nlohmann::json({{"plan", ok_plan}}).dump(), backend,
                     [p = f.parent]() -> ILLMProvider* { return p; });
    INFO("backend=" << backend << " msg=" << r.msg.dump());
    CHECK(r.msg["ok"] == true);
    CHECK_FALSE(r.msg["meta"].contains("error_code"));
    REQUIRE(r.ends.size() == 1);
    CHECK(r.ends[0].payload.data.value("ok", false) == true);
    CHECK_FALSE(r.ends[0].payload.data.contains("error_code"));
    if (backend) {
      REQUIRE(r.audits.size() == 1);
      CHECK(r.audits[0].payload.data.value("error_code", std::string{}) == "");
    } else {
      CHECK(r.audits.size() == 0);
    }
  }
}

// ── S7-a：顶层 loop/execute_plan + foo/not_registered ⇒ typed fallback ──
TEST_CASE("S7-a: top-level loop/execute_plan foo/not_registered ⇒ typed fallback ToolNotRegistered",
          "[subengine][wire-envelope][e2e]") {
  LoopFixture f;
  auto r = run_row(f, "loop/execute_plan",
                   nlohmann::json({{"plan", plan_with_tool_call("foo/not_registered")}}).dump(),
                   false, [p = f.parent]() -> ILLMProvider* { return p; });
  INFO("msg=" << r.msg.dump());
  CHECK(r.msg["ok"] == false);
  CHECK(r.msg["meta"]["error_code"] == "ToolNotRegistered");
  CHECK(r.result.meta.value("error_code", std::string{}) == "ToolNotRegistered");
}

// ── S4：任意自定义非枚举码（VendorProprietaryCode）走自建 DSLEngine 载体 ──
namespace {
ToolMetadata probe_meta(const std::string& name) {
  ToolMetadata m{};
  m.name = name;
  m.description = "wire-envelope probe";
  m.domain = "probe";
  m.category = ToolCategory::ReadOnly;
  m.min_layer = LayerProfile::Workflow;
  m.approval.requires_approval_in_plan = false;
  m.approval.requires_approval_in_agent = false;
  m.approval.requires_approval_in_yolo = false;
  return m;
}
} // namespace

TEST_CASE("S4: wire carrier via self-built DSLEngine (6 codes + arbitrary extension code)",
          "[subengine][wire-envelope][e2e]") {
  for (const char* code : {"InvalidParams", "Cancelled", "ProviderNotConfigured",
                           "ToolNotRegistered", "PermissionDenied", "BudgetExhausted",
                           "VendorProprietaryCode"}) {
    INFO("code=" << code);
    const std::string md = markdown_with_nodes(
        "  - {id: start, type: start, next: [\"/main/t\"]}\n"
        "  - {id: t, type: tool_call, tool: \"probe/fail\", arguments: {}, output_keys: [\"r\"]}\n");
    auto engine = DSLEngine::from_markdown(md);
    REQUIRE(engine != nullptr);
    engine->register_tool("probe/fail", probe_meta("probe/fail"),
                         [code](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
                           return nlohmann::json{{"ok", false},
                                                 {"meta", {{"error_code", code}}}};
                         });
    auto r = engine->run(LayeredContext{});
    CHECK_FALSE(r.success);
    REQUIRE(r.wire_error_code.has_value());
    CHECK(*r.wire_error_code == code);
    // (b) wire-only：不写 typed（实现隔离断言）
    CHECK_FALSE(r.error_code.has_value());
  }
}

TEST_CASE("S4-parent-probe: arbitrary extension code via parent probe three projections",
          "[subengine][wire-envelope][e2e]") {
  LoopFixture f;
  f.engine->register_tool("probe/fail", probe_meta("probe/fail"),
                          [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
                            return nlohmann::json{
                                {"ok", false},
                                {"meta", {{"error_code", "VendorProprietaryCode"}}}};
                          });
  for (bool backend : {false, true}) {
    auto r = run_row(f, "probe/fail", "{}", backend,
                     [p = f.parent]() -> ILLMProvider* { return p; });
    check_row_three_projections(r, "VendorProprietaryCode", backend,
                                backend ? "ext/backend" : "ext/no-backend",
                                false);  // 父侧探针（不经真桥接，AC-13）⇒ 非「桥接用例」，无子引擎节点失败形态
  }
}

// ── S5：emit_failed 保留 wire（bus 显式注入的 NodeExecutor）──
TEST_CASE("S5: execution.failed payload.meta.error_code keeps extension wire code",
          "[subengine][wire-envelope][e2e]") {
  ToolRegistry registry;
  registry.register_tool_function(
      "probe/fail", probe_meta("probe/fail"),
      [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
        return nlohmann::json{{"ok", false},
                              {"meta", {{"error_code", "VendorProprietaryCode"}}}};
      });

  auto bus = std::make_shared<InMemoryBus>();
  std::mutex mu;
  std::vector<ToolResult> failed;
  bus->subscribe("execution.failed", [&](const BusEvent& ev) {
    std::lock_guard<std::mutex> l(mu);
    failed.push_back(ev.payload);
  });

  NodeExecutor executor(registry, nullptr, bus.get());
  ToolCallNode node("/main/t", "probe/fail", {}, {"r"}, {"/main/end"});
  Context ctx;
  REQUIRE_THROWS(executor.execute_node(&node, ctx));
  bus->wait_for_drain();

  REQUIRE(failed.size() == 1);
  CHECK(failed[0].ok == false);
  CHECK(failed[0].meta.value("error_code", std::string{}) == "VendorProprietaryCode");
  // AC-13：typed 视图 == Unknown（D1 枚举零新增）；to_json 不写误导性顶层 error_code
  REQUIRE(failed[0].error_code.has_value());
  CHECK(*failed[0].error_code == ErrorCode::Unknown);
  const auto j = failed[0].to_json();
  CHECK_FALSE(j.contains("error_code"));
}

// ── S6：fork 分支内工具失败 ⇒ wire 保留 ──
TEST_CASE("S6: fork branch tool failure keeps wire_error_code", "[subengine][wire-envelope][e2e]") {
  const std::string md = std::string("### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\n") +
      "graph_type: subgraph\nentry: start\nnodes:\n"
      "  - id: start\n    type: start\n    next: [/main/fork_tasks]\n"
      "  - id: fork_tasks\n    type: fork\n    branches:\n      - path: /main/branch_a\n"
      "    next: [/main/join_only]\n"
      "  - id: branch_a\n    type: tool_call\n    tool: probe/fail\n    arguments: {}\n"
      "    output_keys: [r]\n    next: [/main/join_only]\n"
      "  - id: join_only\n    type: join\n    wait_for:\n      - /main/branch_a\n"
      "    next: [/main/end]\n"
      "  - id: end\n    type: end\n    termination_mode: hard\n"
      "# --- END AgenticDSL ---\n```\n";
  auto engine = DSLEngine::from_markdown(md);
  REQUIRE(engine != nullptr);
  engine->register_tool("probe/fail", probe_meta("probe/fail"),
                       [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
                         return nlohmann::json{{"ok", false},
                                               {"meta", {{"error_code", "InvalidParams"}}}};
                       });
  auto r = engine->run(LayeredContext{});
  INFO("message=" << r.message);
  CHECK_FALSE(r.success);
  REQUIRE(r.wire_error_code.has_value());
  CHECK(*r.wire_error_code == "InvalidParams");
}

// ── S7 流路径（node_executor.cpp:496 stream / :562 非 stream 两调用点）──
TEST_CASE("S7-stream: stream path call site propagates wire error", "[subengine][wire-envelope][e2e]") {
  const std::string md = markdown_with_nodes(
      "  - {id: start, type: start, next: [\"/main/t\"]}\n"
      "  - {id: t, type: tool_call, tool: \"probe/fail\", arguments: {}, output_keys: [\"r\"], stream: true}\n");
  auto engine = DSLEngine::from_markdown(md);
  REQUIRE(engine != nullptr);
  engine->register_tool("probe/fail", probe_meta("probe/fail"),
                       [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
                         return nlohmann::json{{"ok", false},
                                               {"meta", {{"error_code", "InvalidParams"}}}};
                       });
  BufferedStreamHandle sink;
  engine->set_stream_sink(&sink);
  auto r = engine->run(LayeredContext{});
  INFO("message=" << r.message);
  CHECK_FALSE(r.success);
  REQUIRE(r.wire_error_code.has_value());
  CHECK(*r.wire_error_code == "InvalidParams");
}

// ── AC-3：handle_tool_errors 权威源（meta 胜 typed / typed fallback / Retry・Abort・Skip 逐字保留）──
TEST_CASE("AC-3: handle_tool_errors authority source and control-flow codes",
          "[subengine][wire-envelope][e2e]") {
  ToolRegistry registry;
  NodeExecutor executor(registry, nullptr);
  ToolCallNode node("/main/t", "probe/x", {}, {"r"}, {"/main/end"});

  SECTION("meta.error_code wins over typed") {
    ToolResult r;
    r.ok = false;
    r.meta = {{"error_code", "ProviderNotConfigured"}, {"error_message", "missing"}};
    r.error_code = ErrorCode::Cancelled;  // 冲突源：typed
    std::string wire;
    REQUIRE_THROWS_AS(executor.handle_tool_errors_for_test(&node, r), ToolFailureWireError);
    try {
      executor.handle_tool_errors_for_test(&node, r);
    } catch (const ToolFailureWireError& e) {
      wire = e.wire_error_code();
    }
    CHECK(wire == "ProviderNotConfigured");
  }

  SECTION("typed fallback when meta has no error_code") {
    ToolResult r;
    r.ok = false;
    r.meta = {{"error_message", "typed only"}};
    r.error_code = ErrorCode::Cancelled;
    std::string wire;
    try {
      executor.handle_tool_errors_for_test(&node, r);
    } catch (const ToolFailureWireError& e) {
      wire = e.wire_error_code();
    }
    CHECK(wire == "Cancelled");
  }

  SECTION("extension wire (typed Unknown) keeps original string") {
    ToolResult r;
    r.ok = false;
    r.meta = {{"error_code", "ProviderNotConfigured"}};
    r.error_code = ErrorCode::Unknown;
    std::string wire;
    try {
      executor.handle_tool_errors_for_test(&node, r);
    } catch (const ToolFailureWireError& e) {
      wire = e.wire_error_code();
    }
    CHECK(wire == "ProviderNotConfigured");
  }

  SECTION("Retry preserves [RETRY] text (not ToolFailureWireError)") {
    ToolResult r;
    r.ok = false;
    r.meta = {{"error_code", "Retry"}, {"error_message", "transient"}};
    REQUIRE_THROWS_WITH(executor.handle_tool_errors_for_test(&node, r),
                        Catch::Matchers::ContainsSubstring("[RETRY] Tool 'probe/x'"));
  }

  SECTION("Abort preserves [ABORT] text") {
    ToolResult r;
    r.ok = false;
    r.meta = {{"error_code", "Abort"}, {"error_message", "fatal"}};
    REQUIRE_THROWS_WITH(executor.handle_tool_errors_for_test(&node, r),
                        Catch::Matchers::ContainsSubstring("[ABORT] Tool 'probe/x'"));
  }

  SECTION("Skip returns false and does not throw") {
    ToolResult r;
    r.ok = false;
    r.meta = {{"error_code", "Skip"}};
    REQUIRE_FALSE(executor.handle_tool_errors_for_test(&node, r));
  }
}

// ── AC-2：terminated_by_budget 分支 wire 保留 nullopt；成功结果同样 nullopt ──
TEST_CASE("AC-2: terminated_by_budget branch keeps wire_error_code nullopt",
          "[subengine][wire-envelope][e2e]") {
  using dsl::dynamic_graph;
  using dsl::graph;
  using dsl::Harness;
  const std::string md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "next", output_keys: ["paths"]}
  )", "execution_budget:\n  max_subgraph_depth: 1");
  Harness h(md);
  h.mock().enqueue_response(dynamic_graph("d1",
      "    - {id: start, type: start, next: [\"/dynamic/d1/gen2\"]}\n"
      "    - {id: gen2, type: generate_subgraph, prompt_template: \"hop2\", output_keys: [\"p\"]}"));
  h.mock().set_fixed_response("");
  auto r = h.run();
  dsl::require_ok(r);
  CHECK(r.terminated_by_budget == true);
  CHECK_FALSE(r.wire_error_code.has_value());
}

TEST_CASE("AC-2: successful ExecutionResult keeps wire_error_code nullopt",
          "[subengine][wire-envelope][e2e]") {
  auto engine = DSLEngine::from_markdown(markdown_with_nodes(
      "  - {id: start, type: start, next: [\"/main/end\"]}\n"
      "  - {id: end, type: end}\n"));
  REQUIRE(engine != nullptr);
  auto r = engine->run(LayeredContext{});
  REQUIRE(r.success);
  CHECK_FALSE(r.wire_error_code.has_value());
  CHECK_FALSE(r.error_code.has_value());
}
