// examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp
// 功能描述：ADR-0097 V2/V4 收口（E3.5 AC-1 / AC-3）——
//   - 子引擎错误码端到端：loop 工具 JSON error_code → harness 三层（ToolResult.meta /
//     tool.execution.end args / tool.audit.completed args+meta）
//   - 实际 loop 路径的审计 sink 父侧可读（ToolCallContext::subengine_audit_sink）
//     + FailingSink fail-closed（生产 InMemoryAuditSink 恒 true，不伪造失败）
// 作者：HydraForge（builder，change loop-subengine-policy-audit-v2-v4-closure）
// 最后修改日期：2026-12-25
#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/plugin/plugin_loader.h>
#include <agenticdsl/tools/tool_call_executor.h>

#include "common/llm/mock_provider.h"
#include "common/policy/agent_mode_policy.h"
#include "common/policy/approval_callbacks.h"
#include "common/policy/subengine_contract.h"
#include "common/tools/registry.h"
#include "common/tools/tool_coordinator.h"
#include "core/engine.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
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

std::string find_loop_agent_so() {
#ifdef LOOP_AGENT_SO_PATH
  const char* p = LOOP_AGENT_SO_PATH;
  if (fs::exists(p)) return fs::canonical(p).string();
#endif
  for (const char* c : {"build/pdk/loop_agent/libLoopAgent.so", "pdk/loop_agent/libLoopAgent.so"}) {
    if (fs::exists(c)) return fs::canonical(c).string();
  }
  throw std::runtime_error("libLoopAgent.so not found");
}

void ensure_plugin_path_env() {
  if (std::getenv("HYDRAFORGE_PLUGIN_PATH")) return;
#ifdef LOOP_AGENT_SO_PATH
  auto p = fs::path(LOOP_AGENT_SO_PATH);
  auto pdk_dir = p.parent_path().parent_path().string();
  setenv("HYDRAFORGE_PLUGIN_PATH", pdk_dir.c_str(), 0);
#endif
}

// 最小 plan：start → tool_call(tool) → (隐式 end)
std::string plan_with_tool_call(const std::string& tool, const std::string& args = "{}") {
  return "### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\n"
         "graph_type: subgraph\nnodes:\n"
         "  - {id: start, type: start, next: [\"/main/t\"]}\n"
         "  - {id: t, type: tool_call, tool: \"" + tool + "\", arguments: " + args +
         ", output_keys: [\"r\"]}\n"
         "# --- END AgenticDSL ---\n```\n";
}

struct ScopedLoopDir {
  std::string saved;
  bool had_saved = false;
  explicit ScopedLoopDir(const fs::path& dir) {
    if (const char* old = std::getenv("HYDRAFORGE_LOOP_DIR")) {
      saved = old;
      had_saved = true;
    }
    setenv("HYDRAFORGE_LOOP_DIR", dir.string().c_str(), 1);
  }
  ~ScopedLoopDir() {
    if (had_saved) setenv("HYDRAFORGE_LOOP_DIR", saved.c_str(), 1);
    else unsetenv("HYDRAFORGE_LOOP_DIR");
  }
};

struct Fixture {
  hydraforge::PluginLoader loader;
  std::unique_ptr<DSLEngine> engine;
  MockLLMProvider* provider = nullptr;
  ILLMProvider* parent = nullptr;

  Fixture() {
    ensure_plugin_path_env();
    engine = DSLEngine::from_markdown(kDummyMain);
    REQUIRE(engine != nullptr);
    auto mock_up = std::make_unique<MockLLMProvider>();
    provider = mock_up.get();
    engine->set_llm_provider(std::move(mock_up));  // decorate_provider ⇒ CostTrackingDecorator
    parent = engine->get_llm_provider();
    REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));
  }

  nlohmann::json call_execute_plan(const std::string& plan, const ToolCallContext* ctx_in = nullptr) {
    auto ctx = ctx_in != nullptr ? *ctx_in : ToolCallContext{};
    if (ctx.caller_layer.empty()) ctx.caller_layer = "workflow";
    ctx.llm_provider_resolver = [this]() -> ILLMProvider* { return parent; };
    return engine->get_tool_registry().call_tool_with_context(
        "loop/execute_plan",
        std::unordered_map<std::string, std::string>{{"plan", plan}}, ctx);
  }
};

class FailingAuditSink : public IAuditSink {
 public:
  int attempts = 0;
  bool record(const SubEngineAuditRecord&) override {
    ++attempts;
    return false;
  }
};

}  // namespace

// ===== AC-1：错误码透传（loop/execute_plan）=====

TEST_CASE("AC-1: loop/execute_plan propagates ToolNotRegistered (not Unknown)",
          "[subengine][v2][error-code]") {
  Fixture f;
  auto out = f.call_execute_plan(plan_with_tool_call("foo/not_registered"));
  INFO("out: " << out.dump());
  REQUIRE(out.value("ok", true) == false);
  REQUIRE(out.value("error_code", std::string()) == "ToolNotRegistered");
}

TEST_CASE("AC-1: loop/execute_plan propagates PermissionDenied (missing metadata -> fail-closed)",
          "[subengine][v2][error-code]") {
  Fixture f;
  // `llama-default` 在子引擎 registry 中以 llm tool 形式存在（has_tool=true）但没有注册元数据
  // ⇒ 子引擎路径走 missing_metadata ⇒ PermissionDenied（ADR-0092 D1 fail-closed）。
  auto out = f.call_execute_plan(plan_with_tool_call("llama-default"));
  INFO("out: " << out.dump());
  REQUIRE(out.value("ok", true) == false);
  REQUIRE(out.value("error_code", std::string()) == "PermissionDenied");
}

TEST_CASE("AC-1: child error_code==nullopt keeps Unknown (negative case)",
          "[subengine][v2][error-code]") {
  Fixture f;
  // 参数模板渲染失败 ⇒ 抛出普通 std::runtime_error ⇒ ExecutionResult.error_code == nullopt
  // ⇒ 合法保留 Unknown（AC-1 负向用例）。
  auto out = f.call_execute_plan(
      plan_with_tool_call("foo/not_registered", R"({x: "{{ no_such_var }}"})"));
  INFO("out: " << out.dump());
  REQUIRE(out.value("ok", true) == false);
  REQUIRE(out.value("error_code", std::string()) == "Unknown");
}

TEST_CASE("AC-1: loop/run propagates child error_code (not Unknown)",
          "[subengine][v2][error-code]") {
  Fixture f;
  // 临时 loop 目录：react.agent.md = 最小图（tool_call 调未注册工具）⇒ 无需 LLM
  auto tmp = fs::temp_directory_path() / "hydraforge_subengine_e2e_react";
  fs::create_directories(tmp);
  {
    std::ofstream out(tmp / "react.agent.md");
    out << plan_with_tool_call("foo/not_registered");
  }
  ScopedLoopDir guard(tmp);

  ToolCallContext ctx;
  ctx.caller_layer = "workflow";
  ctx.llm_provider_resolver = [p = f.parent]() -> ILLMProvider* { return p; };
  auto out = f.engine->get_tool_registry().call_tool_with_context(
      "loop/run",
      std::unordered_map<std::string, std::string>{
          {"loop_type", "react"}, {"prompt", "x"}},
      ctx);
  fs::remove_all(tmp);
  INFO("out: " << out.dump());
  REQUIRE(out.value("ok", true) == false);
  REQUIRE(out.value("error_code", std::string()) == "ToolNotRegistered");
}

// ===== AC-1：harness 三层 E2E =====

// 两码各一：同一条 harness 链路（ToolCoordinator + InMemoryBus）对两个错误码各跑一遍，
// 保证「权限拒绝 vs 工具不存在」的区分在全链上成立（ADR-0097 D4 / V2 判据）。
// 输入工具决定子引擎失败码：
//   - `foo/not_registered` ⇒ 子引擎 registry 无此工具 ⇒ ToolNotRegistered
//   - `llama-default`      ⇒ 子引擎 registry 有该 tool 但无注册元数据 ⇒ missing_metadata
//                             ⇒ PermissionDenied（ADR-0092 D1 fail-closed）
// ⚠️ 不得为造码开放 `fs/*` / `shell/*` 宿主转发（ADR-0097 D4 保持）。
static void check_harness_error_code_chain(Fixture& f, const std::string& tool_name,
                                           const std::string& expected_code) {
  auto bus = std::make_shared<InMemoryBus>();
  auto policy = std::make_shared<AgentModePolicy>();

  std::vector<BusEvent> exec_ends;
  std::vector<BusEvent> audit_completed;
  bus->subscribe("tool.execution.end", [&](const BusEvent& ev) { exec_ends.push_back(ev); });
  bus->subscribe("tool.audit.completed", [&](const BusEvent& ev) {
    audit_completed.push_back(ev);
  });

  ToolMetadata meta;
  for (const auto& [name, m] : f.engine->get_tool_registry().list_metadata()) {
    if (name == "loop/execute_plan") {
      meta = m;
      break;
    }
  }
  REQUIRE_FALSE(meta.name.empty());

  ToolCoordinator coord(f.engine->get_tool_registry(), policy, make_test_auto_callback(true), bus);

  ToolCallContext ctx;
  ctx.caller_layer = "workflow";
  ctx.session_id = "sess-e2e";
  ctx.tool_call_id = "tc-e2e";
  ctx.llm_provider_resolver = [p = f.parent]() -> ILLMProvider* { return p; };

  const std::string plan = plan_with_tool_call(tool_name);
  auto result = coord.execute(meta, ctx, {{"plan", plan}});
  bus->wait_for_drain();

  // ① harness ToolResult.meta.error_code（canonical 落值）
  REQUIRE_FALSE(result.ok);
  CHECK(result.meta.value("error_code", std::string()) == expected_code);
  // ② tool message（回填模型）
  const auto tool_msg = detail::make_tool_message(
      ToolCall{"tc-e2e", "loop/execute_plan", "{}"}, result);
  CHECK(tool_msg.content.find(expected_code) != std::string::npos);
  // ③ tool.execution.end args.error_code
  REQUIRE(exec_ends.size() == 1);
  CHECK(exec_ends[0].payload.data.value("error_code", std::string()) == expected_code);
  // ④ tool.audit.completed args.error_code + meta.error_code
  REQUIRE(audit_completed.size() == 1);
  CHECK(audit_completed[0].payload.data.value("error_code", std::string()) ==
        expected_code);
  CHECK(audit_completed[0].payload.meta.value("error_code", std::string()) ==
        expected_code);
}

TEST_CASE("AC-1: harness three-point E2E (meta / tool.execution.end / tool.audit.completed)",
          "[subengine][v2][error-code][e2e]") {
  Fixture f;
  check_harness_error_code_chain(f, "foo/not_registered", "ToolNotRegistered");
}

TEST_CASE("AC-1: harness three-point E2E — PermissionDenied (meta / tool.execution.end / tool.audit.completed)",
          "[subengine][v2][error-code][e2e]") {
  Fixture f;
  // ADR-0097 V2 补证（2026-12-25）：`PermissionDenied` 与 `ToolNotRegistered`
  // **两码**都须走完 harness 四层（meta / tool message / tool.execution.end /
  // tool.audit.completed）；此前四层只覆盖 ToolNotRegistered ⇒ V2 未闭合。
  check_harness_error_code_chain(f, "llama-default", "PermissionDenied");
}

// ===== AC-3：实际 loop 路径的审计 sink 父侧可读 =====

TEST_CASE("AC-3: real loop/execute_plan exposes audit records to the parent sink",
          "[subengine][v4][audit]") {
  Fixture f;
  auto sink = std::make_shared<InMemoryAuditSink>();
  ToolCallContext ctx;
  ctx.subengine_audit_sink = sink;

  auto out = f.call_execute_plan(plan_with_tool_call("foo/not_registered"), &ctx);
  INFO("out: " << out.dump());
  REQUIRE(out.value("ok", true) == false);

  const auto recs = sink->records();
  REQUIRE(recs.size() >= 1);
  const auto& rec = recs.back();
  // ADR-0099 D6：caller_source = 完整传播链（含深度 `#1`）；chain 是结构元数据不受两轴门控，
  // 默认路径同样携带。
  CHECK(rec.caller_source == "loop/execute_plan:execute_plan#1");
  CHECK(rec.tool == "foo/not_registered");
  CHECK(rec.policy_result == "not_registered");
  CHECK_FALSE(rec.trace_id.empty());
  CHECK_FALSE(rec.tool_call_id.empty());
  // 审计明细不进模型可见 JSON
  CHECK(out.dump().find("policy_result") == std::string::npos);
  CHECK(out.dump().find("caller_source") == std::string::npos);
}

TEST_CASE("AC-3: real loop/run exposes audit records to the parent sink",
          "[subengine][v4][audit]") {
  Fixture f;
  auto tmp = fs::temp_directory_path() / "hydraforge_subengine_e2e_audit";
  fs::create_directories(tmp);
  {
    std::ofstream out(tmp / "react.agent.md");
    out << plan_with_tool_call("foo/not_registered");
  }
  ScopedLoopDir guard(tmp);

  auto sink = std::make_shared<InMemoryAuditSink>();
  ToolCallContext ctx;
  ctx.caller_layer = "workflow";
  ctx.llm_provider_resolver = [p = f.parent]() -> ILLMProvider* { return p; };
  ctx.subengine_audit_sink = sink;

  auto out = f.engine->get_tool_registry().call_tool_with_context(
      "loop/run",
      std::unordered_map<std::string, std::string>{
          {"loop_type", "react"}, {"prompt", "x"}},
      ctx);
  fs::remove_all(tmp);
  INFO("out: " << out.dump());
  REQUIRE(out.value("ok", true) == false);

  const auto recs = sink->records();
  REQUIRE(recs.size() >= 1);
  // ADR-0099 D6：caller_source = 完整传播链（含深度 `#1`）
  CHECK(recs.back().caller_source == "loop/run:run#1");
  CHECK(recs.back().tool == "foo/not_registered");
  CHECK_FALSE(recs.back().policy_result.empty());
  CHECK(out.dump().find("policy_result") == std::string::npos);
}

TEST_CASE("AC-3: FailingSink seam fails closed on the real loop path",
          "[subengine][v4][audit]") {
  Fixture f;
  auto sink = std::make_shared<FailingAuditSink>();
  ToolCallContext ctx;
  ctx.subengine_audit_sink = sink;

  auto out = f.call_execute_plan(plan_with_tool_call("foo/not_registered"), &ctx);
  INFO("out: " << out.dump());
  REQUIRE(out.value("ok", true) == false);
  REQUIRE(sink->attempts >= 1);
  // 审计写失败 ⇒ 拒绝原因 audit_write_failed ⇒ 单点映射 PermissionDenied
  REQUIRE(out.value("error_code", std::string()) == "PermissionDenied");
}
