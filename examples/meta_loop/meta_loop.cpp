// examples/meta_loop/meta_loop.cpp
// 功能描述：generate_subgraph 元循环（meta-loop）示例 —— 无真实模型依赖（MockLLMProvider 模式）
//           主图 start → assign → generate_subgraph → end；
//           每次生成调用消费一条预设响应（一整张 /dynamic/** DAG），调度器注册并执行它；
//           生成的图里再含 generate_subgraph 继续下一 hop，直到模型不再出图（自然停止）。
//           第二个场景用 max_subgraph_depth: 1 演示预算耗尽 = 优雅收尾（terminated_by_budget）。
// 设计依据：docs/architecture/meta-loop-architecture-2026-12.md
//          openspec/changes/generate-subgraph-min-support/（Phase 4 真实消费者）
// 作者：build agent (general 模式)
// 最后修改日期：2026-12-18

#include "core/engine.h"
#include "common/llm/mock_provider.h"
#include "agenticdsl/contract/i_llm_provider_decorator.h"
#include "core/types/context.h"

#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

// 生成一个 /dynamic/<id> 子图块，作为 generate_subgraph 的模型响应。
std::string dynamic_graph(const std::string& id, const std::string& nodes) {
  return "### AgenticDSL `/dynamic/" + id +
         "`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\nnodes:\n" +
         nodes + "\n# --- END AgenticDSL ---\n```\n";
}

// set_llm_provider / 构造器必定用 CostTrackingDecorator 包装 ⇒ 先解装饰层再取 mock。
// 直接 dynamic_cast<MockLLMProvider*> 会失败（与 examples/agent_loop 同一坑）。
agenticdsl::MockLLMProvider* get_mock(agenticdsl::ILLMProvider* provider) {
  if (auto* m = dynamic_cast<agenticdsl::MockLLMProvider*>(provider)) return m;
  if (auto* deco = dynamic_cast<agenticdsl::ILLMProviderDecorator*>(provider)) {
    return dynamic_cast<agenticdsl::MockLLMProvider*>(deco->inner());
  }
  return nullptr;
}

std::vector<std::string> dynamic_trace_paths(const agenticdsl::DSLEngine& engine) {
  std::vector<std::string> out;
  for (const auto& t : engine.get_last_traces()) {
    if (t.node_path.rfind("/dynamic/", 0) == 0) out.push_back(t.node_path);
  }
  return out;
}

// 场景 1：meta-loop 自繁殖两 hop 后自然停止。
int run_generation_demo(const std::string& dsl_path) {
  auto engine = agenticdsl::DSLEngine::from_file(dsl_path);
  if (!engine) {
    std::cerr << "[ERROR] DSLEngine::from_file returned null: " << dsl_path << "\n";
    return 1;
  }

  auto* mock = get_mock(engine->get_llm_provider());
  if (!mock) {
    std::cerr << "[ERROR] engine is not using MockLLMProvider\n";
    return 1;
  }

  // hop 1：动态图 d1 自己再放一个 generate_subgraph（gen2）继续生图。
  mock->enqueue_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/prep"]}
    - {id: prep, type: assign, assign: {hop1_seen: "yes"}, next: ["/dynamic/d1/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "hop2", output_keys: ["next_path"]}
)"));
  // hop 2：叶子动态图 d2，不再含生成节点 ⇒ 自然停止。
  mock->enqueue_response(dynamic_graph("d2", R"(
    - {id: start, type: start, next: ["/dynamic/d2/finish"]}
    - {id: finish, type: assign, assign: {hop2_done: "yes"}}
)"));
  // 兜底：模型不再出图 = 主动停止（本图没有第三轮生成节点，不会用到）。
  mock->set_fixed_response("");

  agenticdsl::Context ctx;
  ctx["task"] = std::string("decompose a task with the meta-loop");

  auto r = engine->run(ctx);
  const auto dyn_paths = dynamic_trace_paths(*engine);

  std::cout << "[INFO] generation demo: success=" << (r.success ? "true" : "false")
            << " message=" << r.message << "\n";
  for (const auto& p : dyn_paths) std::cout << "  [TRACE] " << p << "\n";

  const bool hop1 = r.final_context.value("hop1_seen", "") == "yes";
  const bool hop2 = r.final_context.value("hop2_done", "") == "yes";
  const bool generated_path_is_string =
      r.final_context.contains("generated_path") &&
      r.final_context["generated_path"].is_string() &&
      r.final_context["generated_path"].get<std::string>() == "/dynamic/d1";
  const bool next_path_is_string =
      r.final_context.contains("next_path") && r.final_context["next_path"].is_string() &&
      r.final_context["next_path"].get<std::string>() == "/dynamic/d2";
  const bool dynamic_nodes = dyn_paths.size() == 5;  // d1: start/prep/gen2 + d2: start/finish

  std::cout << "[INFO] output_keys: generated_path='/dynamic/d1' (string)="
            << (generated_path_is_string ? "yes" : "no")
            << ", next_path='/dynamic/d2' (string)=" << (next_path_is_string ? "yes" : "no")
            << ", dynamic_nodes=" << dyn_paths.size() << "\n";

  return (r.success && hop1 && hop2 && generated_path_is_string && next_path_is_string &&
          dynamic_nodes)
             ? 0
             : 1;
}

// 场景 2：max_subgraph_depth 耗尽 ⇒ 优雅收尾（success + terminated_by_budget），
// 而不是硬失败（dsl-generator-loop-hardening D3）。
const char* kBudgetCappedDsl = R"(### AgenticDSL `/__meta__`
```yaml
# --- BEGIN AgenticDSL ---
execution_budget:
  max_nodes: 30
  max_llm_calls: 8
  max_subgraph_depth: 1
# --- END AgenticDSL ---
```

### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - id: start
    type: start
    next: ["/main/gen"]
  - id: gen
    type: generate_subgraph
    prompt_template: "next"
    output_keys: ["generated_path"]
# --- END AgenticDSL ---
```
)";

int run_budget_demo() {
  auto engine = agenticdsl::DSLEngine::from_markdown(kBudgetCappedDsl);
  if (!engine) {
    std::cerr << "[ERROR] DSLEngine::from_markdown returned null\n";
    return 1;
  }
  auto* mock = get_mock(engine->get_llm_provider());
  if (!mock) {
    std::cerr << "[ERROR] engine is not using MockLLMProvider\n";
    return 1;
  }

  // 模型一直生成自繁殖图 ⇒ 深度预算先耗尽。固定响应用同一张图即可（不会重复注册：
  // 第 2 次生成在消费预算时就被拦下，没进 parser/callback）。
  mock->set_fixed_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "again", output_keys: ["p"]}
)"));

  auto r = engine->run();

  std::cout << "[INFO] budget demo: success=" << (r.success ? "true" : "false")
            << " terminated_by_budget=" << (r.terminated_by_budget ? "true" : "false")
            << " message=" << r.message << "\n";

  return (r.success && r.terminated_by_budget) ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  std::cout << "[INFO] meta_loop: MockLLMProvider mode (no model weights required)\n";
  const std::string dsl_path = (argc > 1) ? argv[1] : "meta_loop.agent.md";

  try {
    const int gen_rc = run_generation_demo(dsl_path);
    const int budget_rc = run_budget_demo();
    const bool ok = (gen_rc == 0) && (budget_rc == 0);
    std::cout << "[SUMMARY] meta_loop " << (ok ? "PASS" : "FAIL")
              << " generation_demo=" << (gen_rc == 0 ? "ok" : "fail")
              << " budget_demo=" << (budget_rc == 0 ? "ok" : "fail") << "\n";
    return ok ? 0 : 1;
  } catch (const std::exception& e) {
    std::cerr << "[FATAL] " << e.what() << "\n";
    return 1;
  }
}
