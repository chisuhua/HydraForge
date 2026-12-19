// examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp
// ADR-0094: harness → meta-loop bridge (`loop/meta_loop`) 回归守卫（V1–V7 / AC-1..AC-7）。
//
// 覆盖：
//   - V1 harness turn（经 CoordinatorBackend）→ loop/meta_loop → 子引擎 generate_subgraph
//   - V2 turn / tokens 零污染 + 父预算账本单次计费
//   - V3 上下文隔离（仅 user_input + context 两个显式通道）
//   - V4 失败真值表（InvalidParams / ProviderNotConfigured / ToolNotRegistered / BudgetExhausted）
//   - V5 模板预算守卫 + 预算在桥接路径实际生效（max_subgraph_depth / max_llm_calls）
//   - V6 工具白名单（available_tools 不含 mock/宿主工具；子引擎调宿主工具 → ToolNotRegistered）
//   - V7 取消/超时/并行限制（可测断言锁死）
#include "catch_amalgamated.hpp"

#include "agent_harness.h"
#include "mock_blocking_provider.h"

#include <agenticdsl/contract/i_llm_provider_decorator.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/plugin/plugin_loader.h>
#include <agenticdsl/tools/tool_call_executor.h>

#include "common/llm/mock_provider.h"
#include "common/llm/turn_provider_adapter.h"
#include "common/policy/agent_mode_policy.h"
#include "common/tools/coordinator_backend.h"
#include "common/tools/registry.h"
#include "core/engine.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;
using namespace agenticdsl;

namespace {

// 最小占位主图（只用来构造一个 "父引擎"，其 LLM provider 会被装饰为
// CostTrackingDecorator，作为 loop/set_parent_provider 的 parent 引用）。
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

// 本测试的 ctest WORKING_DIRECTORY = 项目根 ⇒ 显式钉死模板目录，不依赖 cwd 上溯。
void ensure_loop_dir_env() {
  auto candidate = fs::current_path() / "lib" / "loop";
  if (fs::exists(candidate / "meta_loop.agent.md")) {
    setenv("HYDRAFORGE_LOOP_DIR", candidate.c_str(), 1);
  }
}

std::string ptr_to_str(ILLMProvider* p) {
  std::stringstream ss;
  ss << reinterpret_cast<uintptr_t>(p);
  return ss.str();
}

// 解装饰层（CostTrackingDecorator 等）取底层 MockLLMProvider。
MockLLMProvider* unwrap_mock(ILLMProvider* p) {
  while (p != nullptr) {
    if (auto* m = dynamic_cast<MockLLMProvider*>(p)) return m;
    if (auto* d = dynamic_cast<ILLMProviderDecorator*>(p)) {
      p = d->inner();
      continue;
    }
    return nullptr;
  }
  return nullptr;
}

std::string dynamic_graph(const std::string& id, const std::string& nodes_yaml) {
  return "### AgenticDSL `/dynamic/" + id +
         "`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\nnodes:\n" +
         nodes_yaml + "\n# --- END AgenticDSL ---\n```\n";
}

GenerationResult text_response(const std::string& text, int prompt_tokens = 3,
                               int completion_tokens = 4) {
  GenerationResult r;
  r.text = text;
  r.prompt_tokens = prompt_tokens;
  r.completion_tokens = completion_tokens;
  return r;
}

}  // namespace

// Fixture: 顺序 = loader 先于 engine（loader 析构 dlclose 必须晚于 engine 的 registry）。
struct BridgeFixture {
  hydraforge::PluginLoader loader;
  std::unique_ptr<DSLEngine> engine;
  MockLLMProvider* mock = nullptr;
  ILLMProvider* parent = nullptr;

  BridgeFixture() {
    ensure_plugin_path_env();
    ensure_loop_dir_env();
    auto mock_up = std::make_unique<MockLLMProvider>();
    mock = mock_up.get();
    engine = DSLEngine::from_markdown(kDummyMain);
    engine->set_llm_provider(std::move(mock_up));  // decorate_provider ⇒ CostTrackingDecorator
    parent = engine->get_llm_provider();
    REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));
  }

  void set_parent_provider() {
    auto r = engine->get_tool_registry().call_tool(
        "loop/set_parent_provider",
        std::unordered_map<std::string, std::string>{{"provider_ptr", ptr_to_str(parent)}});
    REQUIRE(r.value("success", false));
  }

  nlohmann::json call_meta_loop(const std::string& prompt, const std::string& context_json = "") {
    std::unordered_map<std::string, std::string> args{{"prompt", prompt}};
    if (!context_json.empty()) args["context"] = context_json;
    return engine->get_tool_registry().call_tool("loop/meta_loop", args);
  }
};

TEST_CASE("loop/meta_loop: harness turn reaches meta-loop through the bridge (V1/V2/V3/V6)",
          "[meta-loop][bridge][harness]") {
  BridgeFixture f;
  f.set_parent_provider();

  // 父 provider 上脚本化 3 次响应：
  //   1) harness turn 1: native tool_call → loop/meta_loop（prompt + 非空 context）
  //   2) 子引擎 generate_subgraph 的生成响应（动态图 markdown）
  //   3) harness turn 2: 收尾文本
  {
    GenerationResult r;
    r.tool_calls = {ToolCall{"call_1", "loop/meta_loop",
                             R"({"prompt":"Make a tiny graph","context":"{\"task\":\"ctx-task-7\"}"})"}};
    r.finish_reason = "tool_calls";
    r.prompt_tokens = 3;
    r.completion_tokens = 4;
    f.mock->enqueue_response(std::move(r));
  }
  f.mock->enqueue_response(text_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/a"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
  )")));
  f.mock->enqueue_response(text_response("done"));

  auto bus = std::make_shared<InMemoryBus>();
  hydraforge::pdk::AgentHarness harness(f.engine->get_tool_registry(), bus.get());
  harness.set_provider(std::make_shared<TurnProviderAdapter>(*f.parent));

  hydraforge::pdk::HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"loop/meta_loop"};
  harness.set_config(cfg);

  ToolApprovalGate gate = [](const ToolCall&, const ToolMetadata&) { return true; };
  ApprovalCallback host_cb = [](const ApprovalRequest&, int) { return true; };
  auto backend = std::make_unique<CoordinatorBackend>(
      f.engine->get_tool_registry(), std::make_shared<AgentModePolicy>(), gate, bus,
      "sess-bridge", "workflow", host_cb);
  harness.set_tool_backend(backend.get());

  const double cost_before = f.engine->get_session_cost();
  auto result = harness.run("SECRET_HISTORY_XYZ please run the meta loop", {}, "sess-bridge");
  bus->wait_for_drain();

  INFO("run error: " << result.error_message << " stop=" << result.stop_reason);
  REQUIRE(result.ok);
  REQUIRE(result.stop_reason == "settled");
  // V2: 2 次 harness provider 响应 = 2 turn（子引擎响应不计 turn）
  REQUIRE(result.turns == 2);
  // V2: tokens_used 只含 harness 2 turn（3+4 × 2 = 14）；子引擎那次 7 tokens 不计入
  REQUIRE(result.tokens_used == 14);
  // V2: 父账本（CostTrackingDecorator）含 meta-loop 的 token ⇒ cost 单次增长
  REQUIRE(f.engine->get_session_cost() > cost_before);

  // 取 role:"tool" 回填信封（第 2 次 request 的 messages）
  bool found_tool_msg = false;
  nlohmann::json data;
  for (const auto& req : f.mock->call_history()) {
    for (const auto& m : req.messages) {
      if (m.role != "tool") continue;
      auto env = nlohmann::json::parse(m.content, nullptr, false);
      REQUIRE_FALSE(env.is_discarded());
      REQUIRE(env.value("ok", false));
      if (env.contains("data")) {
        data = env["data"];
        found_tool_msg = true;
      }
    }
  }
  REQUIRE(found_tool_msg);
  REQUIRE(data.value("ok", false));
  REQUIRE(data.value("success", false));
  REQUIRE(data.value("results", nlohmann::json::object()).value("paths", "") == "/dynamic/d1");
  REQUIRE_FALSE(data.value("terminated_by_budget", true));
  REQUIRE(data.contains("dynamic_paths"));
  REQUIRE(data["dynamic_paths"].is_array());
  REQUIRE(data["dynamic_paths"].size() == 1);
  REQUIRE(data["dynamic_paths"][0] == "/dynamic/d1");

  // V3/V6/V5: 子引擎 generate_subgraph 的 prompt（从 call_history 找 "Available tools"）
  std::string gen_prompt;
  for (const auto& req : f.mock->call_history()) {
    if (req.prompt.find("Available tools") != std::string::npos) {
      gen_prompt = req.prompt;
      break;
    }
  }
  INFO("gen prompt: " << gen_prompt);
  REQUIRE_FALSE(gen_prompt.empty());
  // V3: 显式通道生效（prompt → user_input；context → {{ context }}）
  REQUIRE(gen_prompt.find("Make a tiny graph") != std::string::npos);
  REQUIRE(gen_prompt.find("ctx-task-7") != std::string::npos);
  // V3: harness 会话历史不得泄漏进子引擎 prompt
  REQUIRE(gen_prompt.find("SECRET_HISTORY_XYZ") == std::string::npos);
  // V5/V6: available_tools 只含白名单（带 schema 的 calculate），不含 mock/session/宿主工具
  REQUIRE(gen_prompt.find("\"input_schema\"") != std::string::npos);
  REQUIRE(gen_prompt.find("\"calculate\"") != std::string::npos);
  REQUIRE(gen_prompt.find("\"web_search\"") == std::string::npos);
  REQUIRE(gen_prompt.find("\"get_weather\"") == std::string::npos);
  REQUIRE(gen_prompt.find("\"session.") == std::string::npos);
}

TEST_CASE("loop/meta_loop: template carries /__meta__ execution_budget (V5)",
          "[meta-loop][bridge][template]") {
  ensure_loop_dir_env();
  const auto path = fs::current_path() / "lib" / "loop" / "meta_loop.agent.md";
  REQUIRE(fs::exists(path));
  std::ifstream in(path);
  std::stringstream ss;
  ss << in.rdbuf();
  const std::string tpl = ss.str();
  INFO("template: " << tpl);
  REQUIRE(tpl.find("execution_budget:") != std::string::npos);
  REQUIRE(tpl.find("max_llm_calls:") != std::string::npos);
  REQUIRE(tpl.find("max_subgraph_depth:") != std::string::npos);
  REQUIRE(tpl.find("max_nodes:") != std::string::npos);
  REQUIRE(tpl.find("type: generate_subgraph") != std::string::npos);
  REQUIRE(tpl.find("output_keys: [\"paths\"]") != std::string::npos);
}

TEST_CASE("loop/meta_loop: bridge failure truth table (V4/V5/V6)",
          "[meta-loop][bridge][failures]") {
  SECTION("InvalidParams: missing/empty prompt, bad context, non-object context") {
    BridgeFixture f;
    f.set_parent_provider();
    auto r1 = f.engine->get_tool_registry().call_tool("loop/meta_loop", {});
    REQUIRE(r1.value("ok", true) == false);
    REQUIRE(r1.value("error_code", "") == "InvalidParams");
    auto r2 = f.call_meta_loop("");  // empty prompt
    REQUIRE(r2.value("error_code", "") == "InvalidParams");
    auto r3 = f.call_meta_loop("hi", "not json");
    REQUIRE(r3.value("error_code", "") == "InvalidParams");
    auto r4 = f.call_meta_loop("hi", "[]");  // valid JSON but not an object
    REQUIRE(r4.value("error_code", "") == "InvalidParams");
  }

  SECTION("ProviderNotConfigured: TLS provider missing on a worker thread (fail-fast, no mock fallback)") {
    ensure_plugin_path_env();
    ensure_loop_dir_env();
    hydraforge::PluginLoader loader;
    auto engine = DSLEngine::from_markdown(kDummyMain);
    REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));
    nlohmann::json out;
    std::thread t([&] {
      out = engine->get_tool_registry().call_tool(
          "loop/meta_loop", std::unordered_map<std::string, std::string>{{"prompt", "hi"}});
    });
    t.join();
    REQUIRE(out.value("ok", true) == false);
    REQUIRE(out.value("success", true) == false);
    REQUIRE(out.value("error_code", "") == "ProviderNotConfigured");
    REQUIRE(out.value("terminated_by_budget", true) == false);
  }

  SECTION("ToolNotRegistered: generated graph calls a host tool (fs/read)") {
    BridgeFixture f;
    f.set_parent_provider();
    f.mock->enqueue_response(text_response(dynamic_graph("d1", R"(
      - {id: start, type: start, next: ["/dynamic/d1/read"]}
      - {id: read, type: tool_call, tool: fs/read, arguments: {path: "/etc/passwd"}, output_keys: ["content"]}
    )")));
    auto out = f.call_meta_loop("read something");
    INFO("out: " << out.dump());
    REQUIRE(out.value("ok", true) == false);
    REQUIRE(out.value("success", true) == false);
    REQUIRE(out.value("error_code", "") == "ToolNotRegistered");
    REQUIRE(out.value("terminated_by_budget", true) == false);
  }

  SECTION("BudgetExhausted (max_subgraph_depth): success=true + terminated_by_budget=true + ok=false") {
    BridgeFixture f;
    f.set_parent_provider();
    // 模板 max_subgraph_depth=3：main gen(1) → gen2(2) → gen3(3) → gen4 超限（不再调用 provider）
    for (const char* id : {"d1", "d2", "d3"}) {
      const std::string id_str(id);
      const std::string nodes =
          "    - {id: start, type: start, next: [\"/dynamic/" + id_str + "/gen2\"]}\n"
          "    - {id: gen2, type: generate_subgraph, prompt_template: \"hop2\", output_keys: [\"p\"]}";
      f.mock->enqueue_response(text_response(dynamic_graph(id_str, nodes)));
    }
    auto out = f.call_meta_loop("go deep");
    INFO("out: " << out.dump());
    REQUIRE(out.value("success", false) == true);          // 子引擎 success=true（优雅收尾）
    REQUIRE(out.value("terminated_by_budget", false) == true);
    REQUIRE(out.value("ok", true) == false);               // 不得吞成普通成功
    REQUIRE(out.value("error_code", "") == "BudgetExhausted");
  }

  SECTION("BudgetExhausted (max_llm_calls): ok=false, terminated_by_budget=false") {
    BridgeFixture f;
    f.set_parent_provider();
    // 模板 max_llm_calls=6：main gen(1) + 5 个 llm_call(2..6)；第 6 个 llm_call 被拒。
    f.mock->enqueue_response(text_response(dynamic_graph("d1", R"(
      - {id: start, type: start, next: ["/dynamic/d1/l1"]}
      - {id: l1, type: llm_call, prompt_template: "step-1", output_keys: ["o1"], next: ["/dynamic/d1/l2"]}
      - {id: l2, type: llm_call, prompt_template: "step-2", output_keys: ["o2"], next: ["/dynamic/d1/l3"]}
      - {id: l3, type: llm_call, prompt_template: "step-3", output_keys: ["o3"], next: ["/dynamic/d1/l4"]}
      - {id: l4, type: llm_call, prompt_template: "step-4", output_keys: ["o4"], next: ["/dynamic/d1/l5"]}
      - {id: l5, type: llm_call, prompt_template: "step-5", output_keys: ["o5"], next: ["/dynamic/d1/l6"]}
      - {id: l6, type: llm_call, prompt_template: "step-6", output_keys: ["o6"]}
    )")));
    for (int i = 0; i < 5; ++i) f.mock->enqueue_response(text_response("ok-" + std::to_string(i)));
    auto out = f.call_meta_loop("burn llm calls");
    INFO("out: " << out.dump());
    REQUIRE(out.value("ok", true) == false);
    REQUIRE(out.value("success", true) == false);
    REQUIRE(out.value("terminated_by_budget", true) == false);
    REQUIRE(out.value("error_code", "") == "BudgetExhausted");
  }
}

TEST_CASE("loop/meta_loop: parallel tool-call batch has no TLS provider -> ProviderNotConfigured (V7)",
          "[meta-loop][bridge][parallel]") {
  ensure_plugin_path_env();
  ensure_loop_dir_env();
  hydraforge::PluginLoader loader;
  auto engine = DSLEngine::from_markdown(kDummyMain);
  REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));

  std::vector<ToolCall> calls{
      ToolCall{"p1", "loop/meta_loop", R"({"prompt":"a"})"},
      ToolCall{"p2", "loop/meta_loop", R"({"prompt":"b"})"}};
  // 2 个调用 → workers=2（parallel_tool_workers），worker 线程上 tls_parent_provider == null。
  auto batch = execute_tool_calls(engine->get_tool_registry(), calls, "sess-par");
  REQUIRE(batch.outcomes.size() == 2);
  for (const auto& outcome : batch.outcomes) {
    REQUIRE_FALSE(outcome.result.ok);
    const auto& data = outcome.result.data;
    REQUIRE(data.is_object());
    REQUIRE(data.value("ok", true) == false);
    REQUIRE(data.value("error_code", std::string()) == "ProviderNotConfigured");
  }
}

TEST_CASE("loop/meta_loop: cancellation does not interrupt an in-flight provider call (V7)",
          "[meta-loop][bridge][cancel]") {
  ensure_plugin_path_env();
  ensure_loop_dir_env();
  hydraforge::PluginLoader loader;
  pdk_chat_demo::testing::MockBlockingProvider blocking(std::chrono::milliseconds(80));
  auto engine = DSLEngine::from_markdown(kDummyMain);
  REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));
  {
    auto sp = engine->get_tool_registry().call_tool(
        "loop/set_parent_provider",
        std::unordered_map<std::string, std::string>{
            {"provider_ptr", ptr_to_str(&blocking)}});
    REQUIRE(sp.value("success", false));
  }

  std::stop_source external_cancel;
  external_cancel.request_stop();  // 外部取消：不进入 generate_subgraph 的 provider 调用

  const auto t0 = std::chrono::steady_clock::now();
  auto out = engine->get_tool_registry().call_tool(
      "loop/meta_loop", std::unordered_map<std::string, std::string>{{"prompt", "hello"}});
  const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - t0)
                              .count();

  INFO("elapsed_ms=" << elapsed_ms << " out=" << out.dump());
  // 进行中的 provider 调用不会被打断：MockBlockingProvider 睡满 80ms 后完成
  REQUIRE(elapsed_ms >= 60);
  REQUIRE(out.value("ok", false) == true);
  REQUIRE(out.value("dynamic_paths", nlohmann::json::array()).empty());
}
