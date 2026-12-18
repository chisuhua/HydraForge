// tests/test_generate_subgraph_real_llm.cpp
// 文件头注释
// 功能描述：真实 LLM 覆盖 generate_subgraph 全链路 —— 生成 → 注册 → 执行 → 上下文落地。
//           既有 examples/pdk_chat_demo/tests/test_e2e_real_llm_generate_subgraph.cpp
//           只调 provider->generate（prompt smoke），不经引擎 ⇒ 本文件是该节点的首条
//           真实 LLM E2E（docs/architecture/meta-loop-architecture-2026-12.md §七 D7）。
// 设计依据：openspec/changes/generate-subgraph-min-support/（Phase 4.2）
//          tests/AGENTS.md §REAL-LLM TEST PATTERNS（helper 三态 + skip short-circuit）
// 作者：build agent (general 模式)
// 最后修改日期：2026-12-18
//
// 手动运行：
//   HYDRAFORGE_SKIP_REAL_LLM=0 DEEPSEEK_API_KEY=sk-... \
//     ctest -R test_generate_subgraph_real_llm --output-on-failure

#include "catch_amalgamated.hpp"

#include "test_helpers/real_llm_env.h"

#include "core/engine.h"
#include "core/types/context.h"
#include "common/llm/llm_types.h"

#include <memory>
#include <string>

using agenticdsl::test::real_llm_env_blocked_message;
using agenticdsl::test::real_llm_env_skipped;
using agenticdsl::test::real_llm_provider;
using agenticdsl::test::require_real_llm_env;

namespace {

// ⚠️ prompt 里**不要**写出连续的「### AgenticDSL `/dynamic/...`」+ yaml fence +
//    BEGIN 标记 —— MarkdownParser::parse_from_string 的 extract_pathed_blocks
//    是全文正则，会把 prompt 里的示例当成一个额外的图块解析（路径还会撞车）。
const char* kRealLlmMetaLoopDsl = R"(
### AgenticDSL `/__meta__`
```yaml
# --- BEGIN AgenticDSL ---
execution_budget:
  max_nodes: 20
  max_llm_calls: 2
  max_subgraph_depth: 2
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
    prompt_template: |
      Task: {{ task }}
      Available tools (hand-written list; the engine does not inject a tool schema yet):
        - calculate: evaluates a op b, where op is one of + - * /.
          arguments: a (number string), b (number string), op (operator string).
      Reply with exactly one AgenticDSL markdown block and nothing else.
      The block's heading line must be: ### AgenticDSL `/dynamic/llm_plan`
      Below the heading, wrap the body in a yaml code fence (triple backticks,
      optionally followed by yaml). The body must start with the comment line
      # --- BEGIN AgenticDSL --- and end with the matching END comment
      (the same comment line with BEGIN replaced by END).
      Inside the body emit:
        graph_type: subgraph
        nodes:
          - {id: start, type: start, next: ["/dynamic/llm_plan/calc"]}
          - {id: calc, type: tool_call, tool: calculate, arguments: {a: "2", b: "3", op: "+"}, output_keys: ["sum"], next: ["/dynamic/llm_plan/done"]}
          - {id: done, type: assign, assign: {llm_generated: "yes"}}
      The calculate call must compute 2 + 3 and write its result to the key `sum`.
      Do not use any other tool and do not add other node types.
    output_keys: ["generated_path"]
# --- END AgenticDSL ---
```
)";

}  // namespace

TEST_CASE("real LLM: generate_subgraph registers and executes a /dynamic graph end-to-end",
          "[must_realllm][realllm][meta-loop]") {
  require_real_llm_env();
  if (real_llm_env_skipped()) {
    SUCCEED("skipped: HYDRAFORGE_SKIP_REAL_LLM=1");
    return;
  }

  auto provider = real_llm_provider();
  REQUIRE(provider != nullptr);

  auto engine = agenticdsl::DSLEngine::from_markdown(kRealLlmMetaLoopDsl);
  REQUIRE(engine != nullptr);
  engine->set_llm_provider(std::move(provider));

  agenticdsl::Context ctx;
  ctx["task"] = std::string("emit a minimal subgraph that calls calculate(a=2, b=3, op=+)");

  auto r = engine->run(ctx);

  if (!r.success) {
    // 环境阻断（余额 / 鉴权 / 网络）⇒ WARN + SUCCEED；其余（解析 / 格式错误）⇒ FAIL。
    if (real_llm_env_blocked_message(r.message)) {
      WARN("real LLM environment blocked: " << r.message);
      SUCCEED("skipped: real LLM environment blocked (balance/auth/network)");
      return;
    }
    INFO("message: " << r.message);
    REQUIRE(r.success);
  }

  // 生成 → 注册 → 执行 → 上下文落地
  bool saw_dynamic_node = false;
  bool saw_tool_node = false;
  for (const auto& t : engine->get_last_traces()) {
    if (t.node_path.rfind("/dynamic/llm_plan/", 0) == 0) saw_dynamic_node = true;
    if (t.node_path == "/dynamic/llm_plan/calc") saw_tool_node = true;
  }
  REQUIRE(saw_dynamic_node);
  REQUIRE(saw_tool_node);
  // 动态图内的 tool_call 真执行了：calculate(2, 3, +) → sum.result == 5
  REQUIRE(r.final_context.contains("sum"));
  REQUIRE(r.final_context["sum"].value("result", 0.0) == 5.0);
  REQUIRE(r.final_context.value("llm_generated", "") == "yes");
  REQUIRE(r.final_context.value("generated_path", "") == "/dynamic/llm_plan");
}
