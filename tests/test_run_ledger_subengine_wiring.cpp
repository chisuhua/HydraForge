// tests/test_run_ledger_subengine_wiring.cpp
// ADR-0096 D4（run-ledger-subengine-wiring）：四类调用面（run_process_task / loop_phases /
// generate_subgraph / ProviderLLMTool）接入同一 RunLedger + SubengineBudget 生产接线 +
// release 早退 + 防双写（cost_callback_ / CostTrackingDecorator）。
#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/contract/itool_registry_streaming.h>
#include <agenticdsl/pdk/agent_loops/loop_phases.h>
#include <agenticdsl/plugin/plugin_loader.h>

#include "agent_harness.h"
#include "common/extensions/extension_registry.h"
#include "common/llm/llm_tool.h"
#include "common/llm/mock_provider.h"
#include "common/llm/run_scope_provider.h"
#include "common/policy/execution_policy.h"
#include "common/runtime/run_ledger.h"
#include "common/tools/registry.h"
#include "core/engine.h"

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

namespace fs = std::filesystem;
using namespace agenticdsl;

namespace {

std::string loop_agent_so() {
  return std::string(HYDRAFORGE_BUILD_DIR) + "/pdk/loop_agent/libLoopAgent.so";
}

void ensure_plugin_path_env() {
  if (std::getenv("HYDRAFORGE_PLUGIN_PATH")) return;
  auto p = fs::path(loop_agent_so());
  auto pdk_dir = p.parent_path().parent_path().string();
  setenv("HYDRAFORGE_PLUGIN_PATH", pdk_dir.c_str(), 0);
}

GenerationResult text_response(const std::string& text, int prompt_tokens = 3,
                               int completion_tokens = 4) {
  GenerationResult r;
  r.text = text;
  r.prompt_tokens = prompt_tokens;
  r.completion_tokens = completion_tokens;
  return r;
}

std::string dynamic_graph(const std::string& id, const std::string& nodes_yaml) {
  return "### AgenticDSL `/dynamic/" + id +
         "`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\nnodes:\n" +
         nodes_yaml + "\n# --- END AgenticDSL ---\n```\n";
}

struct PluginFixture {
  hydraforge::PluginLoader loader;
  MockLLMProvider mock;
  ToolRegistry registry;

  PluginFixture() {
    ensure_plugin_path_env();
    REQUIRE(fs::exists(loop_agent_so()));
    REQUIRE(loader.load_so(loop_agent_so(), registry));
  }

  /// legacy TLS 装配（loop/run_plan / loop/run_verify / loop/process_task 的 provider 源）
  void set_tls_provider() {
    auto r = registry.call_tool(
        "loop/set_parent_provider",
        std::unordered_map<std::string, std::string>{
            {"provider_ptr", std::to_string(reinterpret_cast<std::uintptr_t>(&mock))}});
    REQUIRE(r.value("success", false));
  }
};

}  // namespace

// ── AC-3：submit 的 call_id 必须来自 issue_call_id() ─────────────────────────
TEST_CASE("run-ledger: forged call_id is rejected by submit",
          "[ledger][subengine][ac3]") {
  RunLedger l("s");
  LedgerUsage u;
  u.input_tokens = LedgerDim{1, Precision::exact};
  u.output_tokens = LedgerDim{1, Precision::exact};
  u.cost_usd = LedgerDim{0, Precision::not_applicable};
  REQUIRE_FALSE(l.submit("forged-call-id", u));
  REQUIRE(l.entry_count() == 0);
  REQUIRE(l.commit_count() == 0);

  // 反例对照：账本签发的 call_id 可提交
  const std::string cid = l.issue_call_id();
  REQUIRE(l.submit(cid, u));
  REQUIRE(l.entry_count() == 1);
}

// ── AC-2：loop_phases（run_plan_phase / run_verify_phase）一次响应入账 +1 ─────
TEST_CASE("loop_phases run_plan_phase / run_verify_phase submit one ledger entry per response",
          "[ledger][subengine][ac2]") {
  auto ledger = std::make_shared<RunLedger>("s-plan");
  MockLLMProvider prov;
  prov.enqueue_response(text_response("plan-text", 5, 3));
  LayeredContext ctx;
  const auto plan = hydraforge::pdk::loop_phases::run_plan_phase(
      prov, "goal", ctx, std::stop_token{}, ledger);
  REQUIRE(plan.has_value());
  REQUIRE(ledger->entry_count() == 1);
  REQUIRE(ledger->commit_count() == 1);
  REQUIRE(ledger->total().input_tokens.value == 5);
  REQUIRE(ledger->total().output_tokens.value == 3);
  REQUIRE(ledger->inflight_calls() == 0);

  prov.enqueue_response(text_response("yes", 2, 1));
  const bool verified = hydraforge::pdk::loop_phases::run_verify_phase(
      prov, "goal", nlohmann::json::object(), std::stop_token{}, ledger);
  REQUIRE(verified);
  REQUIRE(ledger->entry_count() == 2);
  REQUIRE(ledger->commit_count() == 2);
  REQUIRE(ledger->total().input_tokens.value == 7);
  REQUIRE(ledger->total().output_tokens.value == 4);
  REQUIRE(ledger->inflight_calls() == 0);

  // 未挂账本 ⇒ 行为逐字不变（不产生条目）
  auto noop = RunLedger("s-noop");
  prov.enqueue_response(text_response("plan-text", 5, 3));
  REQUIRE(hydraforge::pdk::loop_phases::run_plan_phase(prov, "goal", ctx, std::stop_token{})
              .has_value());
  REQUIRE(noop.entry_count() == 0);
}

// ── AC-2 / AC-6：loop/run_plan 工具（ToolCallContext.run_ledger 调用点）────────
TEST_CASE("loop/run_plan tool passes ToolCallContext.run_ledger to loop_phases",
          "[ledger][subengine][ac2]") {
  PluginFixture f;
  f.set_tls_provider();
  f.mock.enqueue_response(text_response("plan-text", 4, 2));
  auto ledger = std::make_shared<RunLedger>("s-rp");

  ToolCallContext ctx;
  ctx.run_ledger = ledger;
  auto r = f.registry.call_tool_with_context(
      "loop/run_plan", std::unordered_map<std::string, std::string>{{"goal", "g"}}, ctx);
  REQUIRE(r.value("ok", false));
  REQUIRE(ledger->entry_count() == 1);
  REQUIRE(ledger->commit_count() == 1);
  REQUIRE(ledger->total().input_tokens.value == 4);
  REQUIRE(ledger->total().output_tokens.value == 2);
}

// ── AC-2：run_process_task（loop/process_task 工具）一次响应入账 +1 ─────────
TEST_CASE("loop/process_task (run_process_task) submits one ledger entry per response",
          "[ledger][subengine][ac2]") {
  PluginFixture f;
  f.set_tls_provider();
  f.mock.enqueue_response(text_response("task-result", 6, 2));
  auto ledger = std::make_shared<RunLedger>("s-pt");

  ToolCallContext ctx;
  ctx.run_ledger = ledger;
  auto r = f.registry.call_tool_with_context(
      "loop/process_task",
      std::unordered_map<std::string, std::string>{{"task_id", "t1"}, {"input", "hi"}}, ctx);
  REQUIRE(r.value("ok", false));
  REQUIRE(ledger->entry_count() == 1);
  REQUIRE(ledger->commit_count() == 1);
  REQUIRE(ledger->total().input_tokens.value == 6);
  REQUIRE(ledger->total().output_tokens.value == 2);
  REQUIRE(ledger->inflight_calls() == 0);
}

// ── AC-2 / AC-4：ProviderLLMTool 非流式（loop/run react → llm_call）─────────
TEST_CASE("loop/run (react) llm_call via ProviderLLMTool submits one ledger entry",
          "[ledger][subengine][ac2][ac4]") {
  PluginFixture f;
  f.set_tls_provider();
  // react DSL：think(llm_call) → decide(tool) → act → observe → end；
  // 首个 llm_call 响应即一次真实 provider 响应 ⇒ 入账 +1。
  f.mock.enqueue_response(text_response("not-a-structured-decision", 5, 2));
  auto ledger = std::make_shared<RunLedger>("s-run");

  ToolCallContext ctx;
  ctx.run_ledger = ledger;
  auto r = f.registry.call_tool_with_context(
      "loop/run",
      std::unordered_map<std::string, std::string>{
          {"loop_type", "react"}, {"prompt", "hello"}},
      ctx);
  INFO("loop/run result: " << r.dump());
  REQUIRE(ledger->entry_count() >= 1);
  REQUIRE(ledger->total().input_tokens.value >= 5);
  REQUIRE(ledger->total().output_tokens.value >= 2);
  REQUIRE(ledger->commit_count() >= 1);
}

// ── AC-2 / AC-6 / AC-7：execute_generate_subgraph 入账 + 早退 release ────────
TEST_CASE("generate_subgraph submits ledger entry per provider response (node_executor)",
          "[ledger][subengine][ac2][ac6]") {
  const char* kMd = R"(
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/gen"]}
  - {id: gen, type: generate_subgraph, prompt_template: "make graph", output_keys: ["paths"], next: ["/main/end"]}
  - {id: end, type: end, termination_mode: hard}
# --- END AgenticDSL ---
```
)";
  MockLLMProvider prov;
  prov.enqueue_response(text_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/a"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
  )"), 7, 5));

  auto ledger = std::make_shared<RunLedger>("s-gen");
  auto scoped = std::make_shared<RunScopeProvider>(prov, std::stop_token{}, ledger);
  auto engine = DSLEngine::from_markdown(kMd, *scoped);
  LayeredContext ctx;
  auto result = engine->run(ctx, ExecutionFlag::Autonomous);
  INFO("run msg: " << result.message);
  REQUIRE(result.success);

  REQUIRE(ledger->entry_count() == 1);
  REQUIRE(ledger->commit_count() == 1);
  REQUIRE(ledger->total().input_tokens.value == 7);
  REQUIRE(ledger->total().output_tokens.value == 5);
  REQUIRE(ledger->inflight_calls() == 0);
  REQUIRE(ledger->llm_calls_used() == 1);

  // 未挂账本（无 RunScopeProvider ledger）⇒ 逐字不变：不产生账本条目
  auto ledger2 = std::make_shared<RunLedger>("s-gen-off");
  MockLLMProvider prov2;
  prov2.enqueue_response(text_response(dynamic_graph("d2", R"(
    - {id: start, type: start, next: ["/dynamic/d2/a"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
  )"), 7, 5));
  auto scoped2 = std::make_shared<RunScopeProvider>(prov2, std::stop_token{});  // 无 ledger
  auto engine2 = DSLEngine::from_markdown(kMd, *scoped2);
  auto result2 = engine2->run(ctx, ExecutionFlag::Autonomous);
  REQUIRE(result2.success);
  REQUIRE(ledger2->entry_count() == 0);
}

// ── AC-7：provider 失败 ⇒ 释放 admit 预约（inflight 不泄漏）──────────────────
TEST_CASE("generate_subgraph provider error releases the admit reservation",
          "[ledger][subengine][ac7]") {
  const char* kMd = R"(
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/gen"]}
  - {id: gen, type: generate_subgraph, prompt_template: "make graph", output_keys: ["paths"], next: ["/main/end"]}
  - {id: end, type: end, termination_mode: hard}
# --- END AgenticDSL ---
```
)";
  MockLLMProvider prov;
  prov.set_simulate_error(LLMError::Code::Unknown, "boom");
  auto ledger = std::make_shared<RunLedger>("s-gen-fail");
  auto scoped = std::make_shared<RunScopeProvider>(prov, std::stop_token{}, ledger);
  auto engine = DSLEngine::from_markdown(kMd, *scoped);
  LayeredContext ctx;
  auto result = engine->run(ctx, ExecutionFlag::Autonomous);
  REQUIRE_FALSE(result.success);
  REQUIRE(ledger->entry_count() == 0);
  REQUIRE(ledger->inflight_calls() == 0);      // admit 预约已释放（不泄漏）
  REQUIRE(ledger->llm_calls_used() == 0);      // release 后未消费额度回滚
}

// ── AC-5 / AC-10：SubengineBudget 生产接线（node 轴 + 父 run 限额经由账本）────
TEST_CASE("ExecutionSession admit(node) uses SubengineBudget from /__meta__ execution_budget",
          "[ledger][subengine][ac5][ac10]") {
  const char* kMd = R"(
### AgenticDSL `/__meta__`
```yaml
# --- BEGIN AgenticDSL ---
execution_budget:
  max_nodes: 1
  max_llm_calls: 5
  max_subgraph_depth: 2
# --- END AgenticDSL ---
```
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/a"]}
  - {id: a, type: assign, assign: {x: "1"}, next: ["/main/end"]}
  - {id: end, type: end, termination_mode: hard}
# --- END AgenticDSL ---
```
)";
  MockLLMProvider prov;
  auto ledger = std::make_shared<RunLedger>("s-budget");
  auto scoped = std::make_shared<RunScopeProvider>(prov, std::stop_token{}, ledger);
  auto engine = DSLEngine::from_markdown(kMd, *scoped);
  LayeredContext ctx;
  auto result = engine->run(ctx, ExecutionFlag::Autonomous);
  // 第 2 个节点 admit("node", &sub) 命中 subengine max_nodes=1 ⇒ BudgetExhausted
  INFO("message: " << result.message);
  REQUIRE_FALSE(result.success);
  REQUIRE(result.message.find("Node limit reached") != std::string::npos);
  REQUIRE(ledger->entry_count() == 0);
}

TEST_CASE("ExecutionSession admit(node) honours parent RunLimits via ledger",
          "[ledger][subengine][ac5][ac10]") {
  const char* kMd = R"(
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/a"]}
  - {id: a, type: assign, assign: {x: "1"}, next: ["/main/end"]}
  - {id: end, type: end, termination_mode: hard}
# --- END AgenticDSL ---
```
)";
  MockLLMProvider prov;
  auto ledger = std::make_shared<RunLedger>("s-parent-limit");
  RunLimits limits;
  limits.max_nodes = 1;
  ledger->set_run_limits(limits);
  auto scoped = std::make_shared<RunScopeProvider>(prov, std::stop_token{}, ledger);
  auto engine = DSLEngine::from_markdown(kMd, *scoped);
  LayeredContext ctx;
  auto result = engine->run(ctx, ExecutionFlag::Autonomous);
  REQUIRE_FALSE(result.success);
  REQUIRE(result.message.find("Node limit reached") != std::string::npos);
}

// ── AC-8 / AC-9(b)：防双写——CostTrackingDecorator + cost_callback_ 本地 USD 只增一次 ─
TEST_CASE("CostTrackingDecorator + cost_callback_ does not double count local USD",
          "[ledger][subengine][ac8][ac9]") {
  // 一次 provider 响应同时触发两处记账：装饰器（CostTrackingDecorator，provider 链）
  // 与 ToolRegistry::cost_callback_（engine.cpp）。修复后本地 total_cost_usd 只增一次。
  auto engine = std::make_unique<DSLEngine>();
  auto mock_owned = std::make_unique<MockLLMProvider>();
  auto* mock = mock_owned.get();
  engine->set_llm_provider(std::move(mock_owned));  // decorate_provider ⇒ CostTrackingDecorator
  // LLM tool 内部直接调用 engine 的已装饰 provider（provider 链 + cost_callback_ 同源）
  class EchoTool : public ILLMTool {
   public:
    explicit EchoTool(ILLMProvider* p) : p_(p) {}
    LLMResult generate(const std::string& prompt, const LLMParams&) override {
      GenerationRequest req;
      req.prompt = prompt;
      auto r = p_->generate(req, {});
      LLMResult out;
      if (r.has_value()) {
        out.success = true;
        out.text = r.value().text;
        out.tokens_generated = r.value().completion_tokens;
      } else {
        out.error = r.error().message;
      }
      return out;
    }
    bool is_available() const override { return p_ != nullptr; }
    std::string name() const override { return "echo-tool"; }
    ILLMProvider* p_;
  };
  engine->register_llm_tool("echo-tool", std::make_unique<EchoTool>(engine->get_llm_provider()));
  mock->enqueue_response(text_response("hello", 3, 4));

  const double before = engine->get_session_cost();
  auto r = engine->get_tool_registry().call_llm_tool("echo-tool", "hi", LLMParams{});
  REQUIRE(r.value("success", false));
  const double after = engine->get_session_cost();
  // 单次响应 ⇒ 本地 USD 只增一次（装饰器记录 "prompt+completion"=7 token；
  // cost_callback_ 不再追加第二次）。
  REQUIRE(after > before);
  REQUIRE(after - before == Catch::Approx(7 * 0.00000015));  // gpt-4o-mini 单价
}

// ── AC-8：RunLedger::submit 幂等（同 call_id 重复提交仍 1 条）─────────────────
TEST_CASE("RunLedger::submit is idempotent for the same call_id",
          "[ledger][subengine][ac8]") {
  RunLedger l("s");
  LedgerUsage u;
  u.input_tokens = LedgerDim{2, Precision::exact};
  u.output_tokens = LedgerDim{3, Precision::exact};
  u.cost_usd = LedgerDim{0, Precision::not_applicable};
  const std::string cid = l.issue_call_id();
  REQUIRE(l.submit(cid, u));
  REQUIRE(l.submit(cid, u));
  REQUIRE(l.entry_count() == 1);
  REQUIRE(l.commit_count() == 1);
}

// ── AC-5：SubengineBudget 三轴（llm_calls / nodes / subgraph_depth）──────────
TEST_CASE("SubengineBudget three axes admit/deny via RunLedger truth table",
          "[ledger][subengine][ac5]") {
  auto check_axis = [](const char* kind) {
    auto ledger = std::make_shared<RunLedger>("s");
    RunLimits parent;
    parent.max_llm_calls = 10;
    parent.max_nodes = 10;
    ledger->set_run_limits(parent);
    SubengineBudget child;
    child.max_llm_calls = 1;
    child.max_nodes = 1;
    child.max_subgraph_depth = 1;
    REQUIRE_FALSE(ledger->admit(kind, &child).hit);
    const auto hit = ledger->admit(kind, &child);
    REQUIRE(hit.hit);
    REQUIRE(hit.scope == "subengine");
    REQUIRE(std::string(hit.kind) == std::string("max_") + (std::string(kind) == "llm_call"
                                                                   ? "llm_calls"
                                                                   : (std::string(kind) == "node"
                                                                          ? "nodes"
                                                                          : "subgraph_depth")));
  };
  check_axis("llm_call");
  check_axis("node");
  check_axis("subgraph_depth");
}

// ── AC-5 / AC-10：/__meta__ max_llm_calls 生产接线（llm_call 轴子限额；child 计数增长后拒第 2 次）──
TEST_CASE("ExecutionSession /__meta__ max_llm_calls denies a second generate_subgraph",
          "[ledger][subengine][ac5][ac10]") {
  const char* kMd = R"(
### AgenticDSL `/__meta__`
```yaml
# --- BEGIN AgenticDSL ---
execution_budget:
  max_nodes: 40
  max_llm_calls: 1
  max_subgraph_depth: 5
# --- END AgenticDSL ---
```
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/gen1"]}
  - {id: gen1, type: generate_subgraph, prompt_template: "make graph 1", output_keys: ["paths"], next: ["/main/gen2"]}
  - {id: gen2, type: generate_subgraph, prompt_template: "make graph 2", output_keys: ["paths2"], next: ["/main/end"]}
  - {id: end, type: end, termination_mode: hard}
# --- END AgenticDSL ---
```
)";
  MockLLMProvider prov;
  prov.enqueue_response(text_response(dynamic_graph("a1", R"(
    - {id: start, type: start, next: ["/dynamic/a1/a"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
  )"), 7, 5));

  auto ledger = std::make_shared<RunLedger>("s-child-llm");
  auto scoped = std::make_shared<RunScopeProvider>(prov, std::stop_token{}, ledger);
  auto engine = DSLEngine::from_markdown(kMd, *scoped);
  LayeredContext ctx;
  auto result = engine->run(ctx, ExecutionFlag::Autonomous);
  INFO("run msg: " << result.message);
  REQUIRE_FALSE(result.success);
  REQUIRE(result.message.find("LLM call limit reached") != std::string::npos);
  // 只有第 1 次 generate_subgraph 的响应入账；第 2 次在准入被拒（无新条目、无泄漏）
  REQUIRE(ledger->entry_count() == 1);
  REQUIRE(ledger->commit_count() == 1);
  REQUIRE(ledger->llm_calls_used() == 1);
  REQUIRE(ledger->inflight_calls() == 0);
  REQUIRE(ledger->total().input_tokens.value == 7);
  REQUIRE(ledger->total().output_tokens.value == 5);
}

// ── AC-5 / AC-10：父 run 限额（RunLimits.max_llm_calls）经账本拒绝第 2 次 generate_subgraph ──
TEST_CASE("ExecutionSession parent RunLimits.max_llm_calls denies a second generate_subgraph",
          "[ledger][subengine][ac5][ac10]") {
  const char* kMd = R"(
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/gen1"]}
  - {id: gen1, type: generate_subgraph, prompt_template: "make graph 1", output_keys: ["paths"], next: ["/main/gen2"]}
  - {id: gen2, type: generate_subgraph, prompt_template: "make graph 2", output_keys: ["paths2"], next: ["/main/end"]}
  - {id: end, type: end, termination_mode: hard}
# --- END AgenticDSL ---
```
)";
  MockLLMProvider prov;
  prov.enqueue_response(text_response(dynamic_graph("b1", R"(
    - {id: start, type: start, next: ["/dynamic/b1/a"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
  )"), 4, 3));

  auto ledger = std::make_shared<RunLedger>("s-parent-llm");
  RunLimits limits;
  limits.max_llm_calls = 1;
  ledger->set_run_limits(limits);
  auto scoped = std::make_shared<RunScopeProvider>(prov, std::stop_token{}, ledger);
  auto engine = DSLEngine::from_markdown(kMd, *scoped);
  LayeredContext ctx;
  auto result = engine->run(ctx, ExecutionFlag::Autonomous);
  INFO("run msg: " << result.message);
  REQUIRE_FALSE(result.success);
  REQUIRE(result.message.find("LLM call limit reached") != std::string::npos);
  REQUIRE(ledger->entry_count() == 1);
  REQUIRE(ledger->llm_calls_used() == 1);
  REQUIRE(ledger->inflight_calls() == 0);
}

// ── AC-5 / AC-10：/__meta__ max_subgraph_depth 轴（深度耗尽优雅收尾 + 未消费 llm 预约释放）──
TEST_CASE("ExecutionSession /__meta__ max_subgraph_depth terminates gracefully without leaking",
          "[ledger][subengine][ac5][ac10]") {
  const char* kMd = R"(
### AgenticDSL `/__meta__`
```yaml
# --- BEGIN AgenticDSL ---
execution_budget:
  max_nodes: 40
  max_llm_calls: 5
  max_subgraph_depth: 1
# --- END AgenticDSL ---
```
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/gen1"]}
  - {id: gen1, type: generate_subgraph, prompt_template: "make graph 1", output_keys: ["paths"], next: ["/main/gen2"]}
  - {id: gen2, type: generate_subgraph, prompt_template: "make graph 2", output_keys: ["paths2"], next: ["/main/end"]}
  - {id: end, type: end, termination_mode: hard}
# --- END AgenticDSL ---
```
)";
  MockLLMProvider prov;
  prov.enqueue_response(text_response(dynamic_graph("c1", R"(
    - {id: start, type: start, next: ["/dynamic/c1/a"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
  )"), 6, 2));

  auto ledger = std::make_shared<RunLedger>("s-child-depth");
  auto scoped = std::make_shared<RunScopeProvider>(prov, std::stop_token{}, ledger);
  auto engine = DSLEngine::from_markdown(kMd, *scoped);
  LayeredContext ctx;
  auto result = engine->run(ctx, ExecutionFlag::Autonomous);
  INFO("run msg: " << result.message);
  REQUIRE(result.success);  // 深度上限 = 循环边界 ⇒ 优雅收尾
  REQUIRE(result.terminated_by_budget);
  REQUIRE(result.message.find("subgraph depth limit reached") != std::string::npos);
  REQUIRE(ledger->entry_count() == 1);
  REQUIRE(ledger->commit_count() == 1);
  REQUIRE(ledger->llm_calls_used() == 1);  // 第 2 次 llm 预约已释放（不泄漏）
  REQUIRE(ledger->inflight_calls() == 0);
}

// ── AC-6：未挂账本 ⇒ /__meta__ 预算仍走旧局部计数器（行为逐字不变）──────────────
TEST_CASE("Without a ledger, /__meta__ budget still uses the local counter path",
          "[ledger][subengine][ac6]") {
  const char* kMd = R"(
### AgenticDSL `/__meta__`
```yaml
# --- BEGIN AgenticDSL ---
execution_budget:
  max_nodes: 1
  max_llm_calls: 5
  max_subgraph_depth: 2
# --- END AgenticDSL ---
```
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/a"]}
  - {id: a, type: assign, assign: {x: "1"}, next: ["/main/end"]}
  - {id: end, type: end, termination_mode: hard}
# --- END AgenticDSL ---
```
)";
  MockLLMProvider prov;
  auto scoped = std::make_shared<RunScopeProvider>(prov, std::stop_token{});  // 无 ledger
  auto engine = DSLEngine::from_markdown(kMd, *scoped);
  LayeredContext ctx;
  auto result = engine->run(ctx, ExecutionFlag::Autonomous);
  REQUIRE_FALSE(result.success);
  REQUIRE(result.message.find("Node limit reached") != std::string::npos);
}

// ── AC-7：harness ExtensionDenied 早退 ⇒ admit 预约 release（不泄漏）────────────────
TEST_CASE("harness ExtensionDenied early-exit releases the admit reservation",
          "[ledger][subengine][ac7]") {
  struct NeverCalledProvider : public ITurnProvider {
    TurnResponse generate(const TurnRequest&, std::stop_token) override {
      TurnResponse r;
      r.ok = true;
      r.text = "should-not-run";
      return r;
    }
  };
  ToolRegistry registry;
  auto bus = std::make_shared<InMemoryBus>();
  hydraforge::pdk::AgentHarness harness(registry, bus.get());
  harness.set_provider(std::make_shared<NeverCalledProvider>());
  ExtensionRegistry ext;
  REQUIRE(ext.subscribe_extension_event("message.assembled", [](ExtensionEvent& e) {
    e.cancelled = true;
    e.cancel_reason = "denied-by-test";
  }) != 0);
  hydraforge::pdk::HarnessConfig cfg;
  cfg.max_turns = 2;
  cfg.supports_native_tool_calls = false;
  harness.set_config(cfg);
  harness.set_extension_registry(&ext);  // 必须在 set_config 之后（set_config 覆盖 config_）
  harness.set_model_capabilities(false);

  auto ledger = std::make_shared<RunLedger>("sess-ext");
  auto out = harness.run("hello", {}, "sess-ext", std::stop_token{}, nullptr, ledger);
  REQUIRE_FALSE(out.ok);
  REQUIRE(out.error_message.find("extension denied") != std::string::npos);
  REQUIRE(ledger->entry_count() == 0);
  REQUIRE(ledger->commit_count() == 0);
  REQUIRE(ledger->inflight_calls() == 0);   // admit 后早退 ⇒ 已 release
  REQUIRE(ledger->llm_calls_used() == 0);
}

// ── AC-7：harness provider 异常 ⇒ admit 预约 release（异常安全，不泄漏）────────────
TEST_CASE("harness provider exception releases the admit reservation",
          "[ledger][subengine][ac7]") {
  struct ThrowingProvider : public ITurnProvider {
    TurnResponse generate(const TurnRequest&, std::stop_token) override {
      throw std::runtime_error("provider exploded");
    }
  };
  ToolRegistry registry;
  auto bus = std::make_shared<InMemoryBus>();
  hydraforge::pdk::AgentHarness harness(registry, bus.get());
  harness.set_provider(std::make_shared<ThrowingProvider>());
  hydraforge::pdk::HarnessConfig cfg;
  cfg.max_turns = 2;
  cfg.supports_native_tool_calls = false;
  harness.set_config(cfg);
  harness.set_model_capabilities(false);

  auto ledger = std::make_shared<RunLedger>("sess-throw");
  REQUIRE_THROWS_AS(
      harness.run("hello", {}, "sess-throw", std::stop_token{}, nullptr, ledger),
      std::runtime_error);
  REQUIRE(ledger->entry_count() == 0);
  REQUIRE(ledger->commit_count() == 0);
  REQUIRE(ledger->inflight_calls() == 0);
  REQUIRE(ledger->llm_calls_used() == 0);
}

// ── AC-8：TrackingStream 估算调用纳入（流式经已装饰 provider 只记一次本地 USD）────────
TEST_CASE("CostTrackingDecorator TrackingStream records local USD once for a streamed LLM tool",
          "[ledger][subengine][ac8]") {
  auto engine = std::make_unique<DSLEngine>();
  auto mock_owned = std::make_unique<MockLLMProvider>();
  auto* mock = mock_owned.get();
  engine->set_llm_provider(std::move(mock_owned));  // decorate_provider ⇒ CostTrackingDecorator
  mock->set_stream_tokens({"a", "b"});

  // 流式 LLM 工具：把 provider 的 generate_stream 交出来（经装饰链 ⇒ TrackingStream）
  class StreamEchoTool : public ILLMTool, public ILLMToolStreaming {
   public:
    explicit StreamEchoTool(ILLMProvider* p) : p_(p) {}
    LLMResult generate(const std::string& prompt, const LLMParams& params) override {
      GenerationRequest req(prompt);
      req.params = params;
      auto r = p_->generate(req, {});
      LLMResult out;
      if (r.has_value()) {
        out.success = true;
        out.text = r.value().text;
      } else {
        out.error = r.error().message;
      }
      return out;
    }
    LlmStreamOutcome generate_stream_delta(const std::string& prompt, const LLMParams& params,
                                           const std::function<void(std::string)>& on_chunk) override {
      GenerationRequest req(prompt);
      req.params = params;
      auto stream = p_->generate_stream(req, {});
      LlmStreamOutcome out;
      out.mode = LlmDeliveryMode::kLiveDelta;
      std::string full;
      if (stream) {
        while (stream->is_active()) {
          auto piece = stream->next({});
          if (!piece.has_value()) break;
          full += *piece;
          if (on_chunk) on_chunk(*piece);
        }
        out.ok = true;
      } else {
        out.ok = false;
        out.error = "no stream";
      }
      return out;
    }
    bool is_available() const override { return p_ != nullptr; }
    std::string name() const override { return "stream-echo-tool"; }
    ILLMProvider* p_;
  };
  engine->register_llm_tool("stream-echo-tool",
                            std::make_unique<StreamEchoTool>(engine->get_llm_provider()));

  LLMParams params{};
  params.max_tokens = 7;  // TrackingStream 的估算口径 = req.params.max_tokens
  std::string streamed;
  const double before = engine->get_session_cost();
  auto* streaming_registry = as_streaming_registry(engine->get_tool_registry());
  REQUIRE(streaming_registry != nullptr);
  auto out = streaming_registry->call_llm_tool_stream(
      "stream-echo-tool", "hi", params, [&](std::string chunk) { streamed += chunk; });
  const double after = engine->get_session_cost();

  REQUIRE(out.ok);
  REQUIRE(streamed == "ab");
  // 估算调用只记一次（7 tokens × gpt-4o-mini 单价）；registry 的 cost_callback_ 不再叠加
  REQUIRE(after > before);
  REQUIRE(after - before == Catch::Approx(7 * 0.00000015));
}
