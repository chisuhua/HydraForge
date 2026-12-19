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

// Phase 2（D5）生成质量对照：prompt 里**不再手写工具清单**，只放引擎注入的
// `available_tools` / `remaining_budget`（带 input_schema 的 add_numbers 工具）⇒
// 模型据注入的工具 schema 生成含 tool_call 的动态图。
namespace {
// ⚠️ prompt 内不要出现「heading 行 + 代码围栏 + BEGIN」连续三行：parse_from_string 的
//    全文正则会把 prompt 示例当成额外图块解析（同 kRealLlmMetaLoopDsl 的注意事项）。
const char* kRealLlmInjectedPromptDsl = R"(
### AgenticDSL `/__meta__`
```yaml
# --- BEGIN AgenticDSL ---
execution_budget:
  max_nodes: 20
  max_llm_calls: 3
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
      Available tools (injected by the engine; use one of these tools):
      {{ available_tools }}
      Remaining budget: {{ remaining_budget }}
      Reply with exactly one AgenticDSL markdown block and nothing else.
      The block's heading line must be: ### AgenticDSL `/dynamic/injected_plan`
      Below the heading, wrap the body in a yaml code fence (triple backticks,
      optionally followed by yaml). The body must start with the comment line
      # --- BEGIN AgenticDSL --- and end with the matching END comment
      (the same comment line with BEGIN replaced by END).
      Inside the body emit:
        graph_type: subgraph
        nodes:
          - {id: start, type: start, next: ["/dynamic/injected_plan/calc"]}
          - {id: calc, type: tool_call, tool: add_numbers, arguments: {a: "2", b: "3"}, output_keys: ["sum"], next: ["/dynamic/injected_plan/done"]}
          - {id: done, type: assign, assign: {llm_generated: "yes"}}
      Use the add_numbers tool (its argument schema is in available_tools) to compute 2 + 3
      and write the result to the key `sum`.
    output_keys: ["generated_path"]
    on_invalid: retry
# --- END AgenticDSL ---
```
)";
}  // namespace

TEST_CASE("real LLM: injected available_tools drive a tool_call generation",
          "[must_realllm][realllm][meta-loop][prompt]") {
  require_real_llm_env();
  if (real_llm_env_skipped()) {
    SUCCEED("skipped: HYDRAFORGE_SKIP_REAL_LLM=1");
    return;
  }

  auto provider = real_llm_provider();
  REQUIRE(provider != nullptr);

  auto engine = agenticdsl::DSLEngine::from_markdown(kRealLlmInjectedPromptDsl);
  REQUIRE(engine != nullptr);

  // 内置 calculate 的元数据没有 input_schema；注册一个带 schema 的工具供 prompt 注入展示。
  agenticdsl::ToolMetadata meta;
  meta.name = "add_numbers";
  meta.description = "Add two numbers and return their sum";
  meta.domain = "test";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.approval = agenticdsl::ApprovalPolicy{true, true, false, false};
  meta.input_schema = nlohmann::json{
      {"type", "object"},
      {"properties", {{"a", {{"type", "string"}}}, {"b", {{"type", "string"}}}}},
      {"required", nlohmann::json::array({"a", "b"})}};
  engine->register_tool(
      "add_numbers", meta,
      [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
        return nlohmann::json{{"result", std::stod(args.at("a")) + std::stod(args.at("b"))}};
      });

  engine->set_llm_provider(std::move(provider));

  agenticdsl::Context ctx;
  ctx["task"] = std::string(
      "emit a minimal subgraph that calls add_numbers(a=2, b=3) and writes the result to key sum");

  auto r = engine->run(ctx);

  if (!r.success) {
    if (real_llm_env_blocked_message(r.message)) {
      WARN("real LLM environment blocked: " << r.message);
      SUCCEED("skipped: real LLM environment blocked (balance/auth/network)");
      return;
    }
    INFO("message: " << r.message);
    REQUIRE(r.success);
  }

  bool saw_dynamic_node = false;
  bool saw_tool_node = false;
  for (const auto& t : engine->get_last_traces()) {
    if (t.node_path.rfind("/dynamic/injected_plan/", 0) == 0) saw_dynamic_node = true;
    if (t.node_path == "/dynamic/injected_plan/calc") saw_tool_node = true;
  }
  REQUIRE(saw_dynamic_node);
  REQUIRE(saw_tool_node);
  REQUIRE(r.final_context.contains("sum"));
  REQUIRE(r.final_context["sum"].value("result", 0.0) == 5.0);
  REQUIRE(r.final_context.value("llm_generated", "") == "yes");
  REQUIRE(r.final_context.value("generated_path", "") == "/dynamic/injected_plan");
}

