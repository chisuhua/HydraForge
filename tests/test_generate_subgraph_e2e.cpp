// tests/test_generate_subgraph_e2e.cpp
// generate_subgraph 元循环端到端矩阵（A–I）。
// 依据: docs/research/2026-11-27-generate-subgraph-loop-capability.md（9 个运行时实验）
//       .rddf/improvements/dsl-generator-loop-hardening.md（D1/D2/D3/D5 修复提案）
// 2026-11-28: D1/D2/D3/D5 已修（dsl-generator-loop-hardening 第一阶段），4 个用例转为普通
// 回归守卫（A/D/E/F 均带 [regression]）。历史: 这 4 条最初以 KNOWN_DEFECT 形式登记，
// 修复后 Catch2 报 unexpected pass → 标记已移除、登记表已移入「已修复」。
#include "test_helpers/dsl_harness.h"
#include "common/llm/llm_tool.h"  // ILLMTool（动态图内 dsl_call/llm_call 用 mock 工具）

using namespace agenticdsl;
using dsl::Harness;
using dsl::graph;
using dsl::dynamic_graph;

namespace {

// 主图：start → gen（可带 next）
std::string main_with_gen(bool gen_has_next, const std::string& meta = "") {
  const std::string tail = gen_has_next ? R"(, next: ["/main/end"])" : "";
  const std::string end_node = gen_has_next ? "\n    - {id: end, type: end}" : "";
  return graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "next", output_keys: ["paths"])" + tail + "}" + end_node,
               meta);
}

// 动态图：start → assign(leaf)
std::string dyn_leaf(const std::string& id, const std::string& key) {
  return dynamic_graph(id, "    - {id: start, type: start, next: [\"/dynamic/" + id +
                                "/a\"]}\n    - {id: a, type: assign, assign: {" + key +
                                ": \"yes\"}}");
}

}  // namespace

// A: 生成节点有 next → 动态图仍应执行（D1 已修: END 在有未执行动态节点时延后终止）
TEST_CASE("A: dynamic graph runs even when the generator has a next edge",
          "[meta-loop][e2e][regression]") {
  Harness h(main_with_gen(/*gen_has_next=*/true));
  h.mock().set_fixed_response(dyn_leaf("d1", "a_ran"));
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d1/a");
}

// B: 生成节点无 next → 动态图执行
TEST_CASE("B: dynamic graph runs when the generator is terminal", "[meta-loop][e2e]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().set_fixed_response(dyn_leaf("d1", "a_ran"));
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d1/start");
  dsl::expect_trace_has(h, "/dynamic/d1/a");
  REQUIRE(r.final_context.value("a_ran", "") == "yes");
}

// C: 两层自繁殖（本文件的核心断言：元循环成立）
TEST_CASE("C: meta-loop self-reproduces across two generated graphs", "[meta-loop][e2e]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().enqueue_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "hop2", output_keys: ["p"]}
  )"));
  h.mock().enqueue_response(dyn_leaf("d2", "hop2_done"));
  h.mock().set_fixed_response("");

  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d1/gen2");
  dsl::expect_trace_has(h, "/dynamic/d2/a");
  REQUIRE(r.final_context.value("hop2_done", "") == "yes");
}

// D: 动态图内含硬 end → 后续动态图仍应执行（D2 已修: /dynamic/** 的 END 只结束本图）
TEST_CASE("D: a hard END inside a dynamic graph must not kill later graphs",
          "[meta-loop][e2e][regression]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().enqueue_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "hop2", output_keys: ["p"], next: ["/dynamic/d1/end"]}
    - {id: end, type: end}
  )"));
  h.mock().enqueue_response(dyn_leaf("d2", "d2_ran"));
  h.mock().set_fixed_response("");

  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d2/a");
}

// E: 达到 max_subgraph_depth → 优雅收尾（D3 已修: success + terminated_by_budget）
TEST_CASE("E: hitting max_subgraph_depth ends the run gracefully",
          "[meta-loop][e2e][regression]") {
  Harness h(main_with_gen(/*gen_has_next=*/false,
                          "execution_budget:\n  max_subgraph_depth: 1"));
  h.mock().enqueue_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "hop2", output_keys: ["p"]}
  )"));
  h.mock().set_fixed_response("");

  auto r = h.run();

  dsl::require_ok(r);  // 期望: terminated_by_budget 语义，而非失败
}

// F: 重复生成同一路径 → 注册阶段拒绝并给出可读错误（D5 已修）
TEST_CASE("F: duplicate dynamic path is rejected", "[meta-loop][e2e][regression]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().enqueue_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "again", output_keys: ["p"]}
  )"));
  h.mock().enqueue_response(dyn_leaf("d1", "dup"));  // 同路径第二次
  h.mock().set_fixed_response("");

  auto r = h.run();
  INFO("message: " << r.message);

  // 现状: 重复路径被静默注册，之后靠 executed_ 跳过 start 派生出一个**误导性**的
  // "Unmet dependencies or cycles" —— 用户无法据此判断是生成器重复了路径。
  // 期望: 注册阶段就拒绝，错误信息点名重复路径且不伪装成 DAG 环/依赖问题。
  REQUIRE_FALSE(r.success);
  REQUIRE(r.message.find("/dynamic/d1") != std::string::npos);
  REQUIRE(r.message.find("Unmet dependencies") == std::string::npos);
  REQUIRE(r.message.find("uplicate") != std::string::npos);
}

// G: 动态图内有未执行的兄弟节点 → 仍应全部完成
TEST_CASE("G: unexecuted sibling in a dynamic graph still runs", "[meta-loop][e2e]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().enqueue_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/gen2", "/dynamic/d1/b"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "hop2", output_keys: ["p"]}
    - {id: b, type: assign, assign: {b_ran: "yes"}}
  )"));
  h.mock().enqueue_response(dyn_leaf("d2", "c_ran"));
  h.mock().set_fixed_response("");

  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d1/b");
  REQUIRE(r.final_context.value("b_ran", "") == "yes");
  REQUIRE(r.final_context.value("c_ran", "") == "yes");
}

// H: 动态图内 fork/join
TEST_CASE("H: dynamic graph can carry a fork/join fan-out", "[meta-loop][e2e]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().set_fixed_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/f"]}
    - {id: f, type: fork, branches: ["/dynamic/d1/x", "/dynamic/d1/y"], next: ["/dynamic/d1/j"]}
    - {id: x, type: assign, assign: {x_ran: "yes"}}
    - {id: y, type: assign, assign: {y_ran: "yes"}}
    - {id: j, type: join, join_strategy: "all"}
  )"));

  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d1/x");
  dsl::expect_trace_has(h, "/dynamic/d1/y");
  REQUIRE(r.final_context.value("x_ran", "") == "yes");
  REQUIRE(r.final_context.value("y_ran", "") == "yes");
}

// I: 未执行前驱 + 重复 5 次 → 不得出现 in_degree 重复计数卡死
TEST_CASE("I: unexecuted predecessor does not corrupt the DAG across repeats",
          "[meta-loop][e2e][regression]") {
  for (int trial = 0; trial < 5; ++trial) {
    INFO("trial " << trial);
    Harness h(main_with_gen(/*gen_has_next=*/false));
    h.mock().enqueue_response(dynamic_graph("d1", R"(
      - {id: start, type: start, next: ["/dynamic/d1/gen2", "/dynamic/d1/p1"]}
      - {id: gen2, type: generate_subgraph, prompt_template: "hop2", output_keys: ["p"]}
      - {id: p1, type: assign, assign: {p1_ran: "yes"}, next: ["/dynamic/d1/q"]}
      - {id: q, type: assign, assign: {q_ran: "yes"}}
    )"));
    h.mock().enqueue_response(dyn_leaf("d2", "c_ran"));
    h.mock().set_fixed_response("");

    auto r = h.run();
    dsl::require_ok(r);
    dsl::expect_trace_has(h, "/dynamic/d1/q");
    REQUIRE(r.final_context.value("q_ran", "") == "yes");
  }
}

// ── J: max_llm_calls 约束生成次数（第一阶段的第 4 项）────────────────────────
TEST_CASE("J: max_llm_calls limits generate_subgraph rounds", "[meta-loop][e2e][budget]") {
  // 生成调用也是 LLM 调用 ⇒ 计入 max_llm_calls（旧行为只消耗 max_subgraph_depth）。
  // 第 1 次（主图 gen）消耗预算；d1 的 gen2 是第 2 次 ⇒ 被拒。
  Harness h(main_with_gen(/*gen_has_next=*/false,
                          "execution_budget:\n  max_llm_calls: 1"));
  h.mock().enqueue_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "hop2", output_keys: ["p"]}
  )"));
  h.mock().set_fixed_response("");

  auto r = h.run();

  INFO("message: " << r.message);
  REQUIRE_FALSE(r.success);
  REQUIRE(r.message.find("LLM call limit reached") != std::string::npos);
}

// ── K: 缺 graph_type: subgraph ⇒ 可读格式错误（不是静默无图）───────────────
TEST_CASE("K: block without graph_type yields a readable format error",
          "[meta-loop][e2e][parser]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  // 有 `### AgenticDSL` 块，但缺 `graph_type: subgraph` ⇒ 旧行为：parser 静默跳过 →
  // 节点「成功但什么也没注册」，用户看到下游 Unmet 或空跑。
  h.mock().set_fixed_response(dsl::dynamic_graph_without_type("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/a"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
  )"));

  auto r = h.run();

  INFO("message: " << r.message);
  REQUIRE_FALSE(r.success);
  REQUIRE(r.message.find("graph_type") != std::string::npos);
  REQUIRE(r.message.find("/dynamic/") != std::string::npos);
}

// ── L: 长链 ≥20 轮（无崩溃 / 无 Unmet / 节点数随轮次增长）──────────────────
TEST_CASE("L: a 20-hop generation chain completes without corruption", "[meta-loop][e2e][stress]") {
  constexpr int kHops = 20;
  Harness h(main_with_gen(/*gen_has_next=*/false));
  for (int i = 1; i <= kHops; ++i) {
    const std::string id = "d" + std::to_string(i);
    if (i < kHops) {
      const std::string next_id = "d" + std::to_string(i + 1);
      h.mock().enqueue_response(dynamic_graph(id, R"(
    - {id: start, type: start, next: ["/dynamic/)" + id + R"(/next_gen"]}
    - {id: next_gen, type: generate_subgraph, prompt_template: "hop", output_keys: ["p"]}
  )"));
    } else {
      h.mock().enqueue_response(dyn_leaf(id, "final_ran"));
    }
  }
  h.mock().set_fixed_response("");

  auto r = h.run();

  INFO("message: " << r.message);
  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d" + std::to_string(kHops) + "/a");
  REQUIRE(r.final_context.value("final_ran", "") == "yes");
}

// ── M/N/O: on_signature_violation（2026-12-18：从 "not yet supported" 改为真跳转）──
// 语义依据：跳转复用 assert 跳转的 "Jumping to:" 契约（topo_scheduler.cpp::process_jump）
// ⇒ 清空待跑队列、短路被放弃分支。违规图在签名校验失败时**不注册**。

namespace {
// 带非法 signature 的动态图（strict 模式下 SignatureValidator 会抛）
std::string dyn_bad_signature(const std::string& id) {
  return "### AgenticDSL `/dynamic/" + id +
         "`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\n"
         "signature: \"garbage\"\nnodes:\n"
         "  - {id: start, type: start, next: [\"/dynamic/" + id + "/a\"]}\n"
         "  - {id: a, type: assign, assign: {dynamic_ran: \"yes\"}}\n"
         "# --- END AgenticDSL ---\n```\n";
}
}  // namespace

TEST_CASE("M: on_signature_violation jumps to the declared target",
          "[meta-loop][e2e][signature]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "next", output_keys: ["p"], signature_validation: strict, on_signature_violation: "/main/handler", next: ["/main/handler"]}
    - {id: handler, type: assign, assign: {recovered: "yes"}, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  h.mock().set_fixed_response(dyn_bad_signature("d1"));

  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/handler");
  dsl::expect_trace_missing(h, "/dynamic/d1/a");  // 违规图未注册
  REQUIRE(r.final_context.value("recovered", "") == "yes");
}

TEST_CASE("N: signature violation without a target fails readably",
          "[meta-loop][e2e][signature]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().set_fixed_response(dyn_bad_signature("d1"));

  auto r = h.run();

  dsl::expect_failed_with(r, "Signature");
}

TEST_CASE("O: on_signature_violation with an unknown target fails readably",
          "[meta-loop][e2e][signature]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "next", output_keys: ["p"], signature_validation: strict, on_signature_violation: "/main/nope", next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  h.mock().set_fixed_response(dyn_bad_signature("d1"));

  auto r = h.run();

  dsl::expect_failed_with(r, "/main/nope");
}

// ── P: output_keys 的值类型（单图 = 字符串 / 多图 = 数组）──────────────────
TEST_CASE("P1: output_keys stores a string for a single generated graph",
          "[meta-loop][e2e][output_keys]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().set_fixed_response(dyn_leaf("d1", "a_ran"));

  auto r = h.run();

  dsl::require_ok(r);
  REQUIRE(r.final_context.at("paths").is_string());
  REQUIRE(r.final_context.at("paths").get<std::string>() == "/dynamic/d1");
}

TEST_CASE("P2: output_keys stores an array for multiple generated graphs",
          "[meta-loop][e2e][output_keys]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().set_fixed_response(dyn_leaf("d1", "a_ran") + dyn_leaf("d2", "b_ran"));

  auto r = h.run();

  dsl::require_ok(r);
  REQUIRE(r.final_context.at("paths").is_array());
  REQUIRE(r.final_context.at("paths").size() == 2);
}

// ── Q: 生成图内 tool_call（2026-12-18 补）────────────────────────────────────
// 架构文档 §十 Q2 的 tool_call 半边：A–I 实验只验过 assign / 再生成 / fork-join，
// 这里用 mock（CI 无 key）钉住「动态图内 tool_call 可执行并写上下文」。
// 真实 LLM 对应用例：tests/test_generate_subgraph_real_llm.cpp（must_realllm）。
TEST_CASE("Q: a tool_call inside a generated dynamic graph executes",
          "[meta-loop][e2e][tool_call]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().set_fixed_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/calc"]}
    - {id: calc, type: tool_call, tool: calculate, arguments: {a: "2", b: "3", op: "+"}, output_keys: ["sum"], next: ["/dynamic/d1/done"]}
    - {id: done, type: assign, assign: {tool_ran: "yes"}}
  )"));

  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d1/calc");
  REQUIRE(r.final_context.value("tool_ran", "") == "yes");
  REQUIRE(r.final_context.contains("sum"));
  REQUIRE(r.final_context["sum"].value("result", 0.0) == 5.0);
}

// ── R: Phase 2 prompt 注入（available_tools / last_generated / remaining_budget）────
// 依据: openspec/changes/generate-subgraph-min-support/design.md §D5
TEST_CASE("R1: prompt carries available_tools and remaining_budget",
          "[meta-loop][e2e][prompt]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "TOOLS={{ available_tools }}|BUDGET={{ remaining_budget }}", output_keys: ["p"]}
  )", "execution_budget:\n  max_nodes: 10\n  max_llm_calls: 5\n  max_subgraph_depth: 3");
  Harness h(md);
  ToolMetadata meta;
  meta.name = "echo_tool";
  meta.description = "Echo input";
  meta.domain = "test";
  meta.category = ToolCategory::ReadOnly;
  meta.min_layer = LayerProfile::Workflow;
  meta.approval = ApprovalPolicy{true, true, false, false};
  meta.input_schema = nlohmann::json{{"type", "object"},
                                     {"properties", {{"text", {{"type", "string"}}}}}};
  h.engine().register_tool(
      "echo_tool", meta,
      [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
        return nlohmann::json{{"echo", args.at("text")}};
      });
  h.mock().set_fixed_response(dyn_leaf("d1", "a_ran"));

  auto r = h.run();

  dsl::require_ok(r);
  REQUIRE(h.mock().call_count() == 1);
  const std::string prompt = h.mock().call_history().front().prompt;
  INFO("prompt: " << prompt);
  REQUIRE(prompt.find("echo_tool") != std::string::npos);
  REQUIRE(prompt.find("\"input_schema\"") != std::string::npos);
  REQUIRE(prompt.find("\"description\":\"Echo input\"") != std::string::npos);
  // 渲染时点：本节点已扣一次 llm / depth / node（5-1=4 / 3-1=2）；
  // node 计数还含 3 个 /__system__ END 节点 + /main/start + gen = 5 used ⇒ 10-5=5。
  REQUIRE(prompt.find("\"llm_calls_left\":4") != std::string::npos);
  REQUIRE(prompt.find("\"subgraph_depth_left\":2") != std::string::npos);
  REQUIRE(prompt.find("\"nodes_left\":5") != std::string::npos);
}

TEST_CASE("R2: last_generated carries the previous round's result into the next prompt",
          "[meta-loop][e2e][prompt]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  // 主图 gen 的 output_keys 是 ["paths"]；d1 内 gen2 的 prompt 引用 last_generated
  h.mock().enqueue_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "SECOND LAST={{ last_generated }}", output_keys: ["p"]}
  )"));
  h.mock().enqueue_response(dyn_leaf("d2", "hop2_done"));
  h.mock().set_fixed_response("");

  auto r = h.run();

  dsl::require_ok(r);
  REQUIRE(h.mock().call_count() == 2);
  const std::string second = h.mock().call_history()[1].prompt;
  REQUIRE(second.rfind("SECOND LAST=", 0) == 0);
  REQUIRE(second.find("\"paths\"") != std::string::npos);
  REQUIRE(second.find("/dynamic/d1") != std::string::npos);
}

TEST_CASE("R3: prompt injection defaults are empty and do not throw",
          "[meta-loop][e2e][prompt]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "TOOLS={{ available_tools }}|LAST={{ last_generated }}|BUDGET={{ remaining_budget }}", output_keys: ["p"]}
  )");
  Harness h(md);
  auto& reg = h.engine().get_tool_registry();
  for (const auto& name : reg.list_tools()) reg.unregister_tool_function(name);
  h.mock().set_fixed_response(dyn_leaf("d1", "a_ran"));

  auto r = h.run();

  dsl::require_ok(r);
  REQUIRE(h.mock().call_count() == 1);
  const std::string prompt = h.mock().call_history().front().prompt;
  INFO("prompt: " << prompt);
  REQUIRE(prompt.find("TOOLS=[]|LAST=|BUDGET=") != std::string::npos);
  REQUIRE(prompt.find("\"llm_calls_left\":null") != std::string::npos);
  REQUIRE(prompt.find("\"subgraph_depth_left\":null") != std::string::npos);
  REQUIRE(prompt.find("\"nodes_left\":null") != std::string::npos);
}

// ── S: Phase 3 on_invalid: retry | fail ──────────────────────────────────────
// 依据: openspec/changes/generate-subgraph-min-support/design.md §D6
namespace {
// 非法 YAML（解析异常）
std::string dyn_parse_error(const std::string& id) {
  return "### AgenticDSL `/dynamic/" + id +
         "`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\n"
         "nodes: [unclosed\n# --- END AgenticDSL ---\n```\n";
}
}  // namespace

TEST_CASE("S1: on_invalid: retry feeds the parse error back and succeeds",
          "[meta-loop][e2e][retry]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "make a graph", output_keys: ["p"], on_invalid: retry}
  )");
  Harness h(md);
  h.mock().enqueue_response(dyn_parse_error("d1"));
  h.mock().enqueue_response(dyn_leaf("d1", "a_ran"));

  auto r = h.run();

  dsl::require_ok(r);
  REQUIRE(h.mock().call_count() == 2);
  const std::string second = h.mock().call_history()[1].prompt;
  REQUIRE(second.find("make a graph") != std::string::npos);
  REQUIRE(second.find("Your previous reply was invalid:") != std::string::npos);
  REQUIRE(second.find("YAML parse error") != std::string::npos);
  dsl::expect_trace_has(h, "/dynamic/d1/a");
  REQUIRE(r.final_context.value("a_ran", "") == "yes");
}

TEST_CASE("S2: on_invalid: retry recovers from a block without graph_type",
          "[meta-loop][e2e][retry]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "make a graph", output_keys: ["p"], on_invalid: retry}
  )");
  Harness h(md);
  h.mock().enqueue_response(dsl::dynamic_graph_without_type("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/a"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
  )"));
  h.mock().enqueue_response(dyn_leaf("d1", "a_ran"));

  auto r = h.run();

  dsl::require_ok(r);
  REQUIRE(h.mock().call_count() == 2);
  const std::string second = h.mock().call_history()[1].prompt;
  REQUIRE(second.find("graph_type: subgraph") != std::string::npos);
  REQUIRE(r.final_context.value("a_ran", "") == "yes");
}

TEST_CASE("S3: on_invalid: retry gives up after one retry and fails readably",
          "[meta-loop][e2e][retry]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "make a graph", output_keys: ["p"], on_invalid: retry}
  )");
  Harness h(md);
  h.mock().set_fixed_response(dsl::dynamic_graph_without_type("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/a"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
  )"));

  auto r = h.run();

  dsl::expect_failed_with(r, "graph_type");
  REQUIRE(h.mock().call_count() == 2);
}

TEST_CASE("S4: default on_invalid (fail) does not retry", "[meta-loop][e2e][retry]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().set_fixed_response(dsl::dynamic_graph_without_type("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/a"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
  )"));

  auto r = h.run();

  dsl::expect_failed_with(r, "graph_type");
  REQUIRE(h.mock().call_count() == 1);
}

TEST_CASE("S5a: a retry consumes a second max_llm_calls slot", "[meta-loop][e2e][retry]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "make a graph", output_keys: ["p"], on_invalid: retry}
  )", "execution_budget:\n  max_llm_calls: 2");
  Harness h(md);
  h.mock().enqueue_response(dyn_parse_error("d1"));
  h.mock().enqueue_response(dyn_leaf("d1", "a_ran"));

  auto r = h.run();

  dsl::require_ok(r);
  REQUIRE(h.mock().call_count() == 2);
  REQUIRE(r.final_context.value("a_ran", "") == "yes");
}

TEST_CASE("S5b: a retry is refused when max_llm_calls is exhausted",
          "[meta-loop][e2e][retry]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "make a graph", output_keys: ["p"], on_invalid: retry}
  )", "execution_budget:\n  max_llm_calls: 1");
  Harness h(md);
  h.mock().enqueue_response(dyn_parse_error("d1"));
  h.mock().enqueue_response(dyn_leaf("d1", "a_ran"));

  auto r = h.run();

  dsl::expect_failed_with(r, "LLM call limit reached");
  REQUIRE(h.mock().call_count() == 1);
}

TEST_CASE("S6: a signature violation is not retried by on_invalid: retry",
          "[meta-loop][e2e][retry]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "next", output_keys: ["p"], signature_validation: strict, on_invalid: retry}
  )");
  Harness h(md);
  h.mock().set_fixed_response(dyn_bad_signature("d1"));

  auto r = h.run();

  dsl::expect_failed_with(r, "Signature");
  REQUIRE(h.mock().call_count() == 1);
}

// ── T: Phase 5 增量注册（只注册新动态图节点）的 DAG 边语义回归 ───────────────
// 依据: design D8 —— 新节点的 next / 静态 wait_for / conditional_only_ 必须与全量 build_dag 同口径。
TEST_CASE("T1: static wait_for inside a dynamic graph is honored after incremental registration",
          "[meta-loop][e2e][phase5]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().set_fixed_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/a", "/dynamic/d1/b"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
    - {id: b, type: assign, assign: {b_ran: "yes"}, wait_for: {all_of: ["/dynamic/d1/a"]}}
  )"));

  auto r = h.run();

  dsl::require_ok(r);
  REQUIRE(r.final_context.value("a_ran", "") == "yes");
  REQUIRE(r.final_context.value("b_ran", "") == "yes");
  int a_idx = -1, b_idx = -1;
  const auto& traces = h.traces();
  for (int i = 0; i < static_cast<int>(traces.size()); ++i) {
    if (traces[i].node_path == "/dynamic/d1/a") a_idx = i;
    if (traces[i].node_path == "/dynamic/d1/b") b_idx = i;
  }
  REQUIRE(a_idx >= 0);
  REQUIRE(b_idx > a_idx);  // wait_for ⇒ b 必须在 a 之后执行
}

TEST_CASE("T2: conditional on_failure target in a dynamic graph is not seeded as a root",
          "[meta-loop][e2e][phase5]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().set_fixed_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/check"]}
    - {id: check, type: assert, condition: "{{ 1 }}", on_failure: "/dynamic/d1/handler", next: ["/dynamic/d1/ok"]}
    - {id: handler, type: assign, assign: {handled: "yes"}}
    - {id: ok, type: assign, assign: {ok_ran: "yes"}}
  )"));

  auto r = h.run();

  dsl::require_ok(r);
  REQUIRE(r.final_context.value("ok_ran", "") == "yes");
  dsl::expect_trace_missing(h, "/dynamic/d1/handler");
  REQUIRE_FALSE(r.final_context.contains("handled"));
}

// ── U: 动态图内 dsl_call / llm_call（Q2 残留）+ soft END（Q3）──────────────
namespace {
// 核心测试树不加载 PDK loop_agent plugin ⇒ dsl_call/llm_call 依赖的 LLM 工具
// 需显式注册（同 tests/test_fork_join_dsl_real_parallel.cpp 的 ForkJoinMockLlmTool）。
class RecordingMockLlmTool : public ILLMTool {
 public:
  explicit RecordingMockLlmTool(std::string tool_name) : name_(std::move(tool_name)) {}
  LLMResult generate(const std::string& prompt, const LLMParams& = {}) override {
    prompts.push_back(prompt);
    LLMResult r;
    r.success = true;
    r.text = name_ + ":" + prompt;
    r.tokens_generated = 4;
    return r;
  }
  bool is_available() const override { return true; }
  std::string name() const override { return name_; }

  std::vector<std::string> prompts;

 private:
  std::string name_;
};
}  // namespace

TEST_CASE("U1: dsl_call / llm_call inside a generated dynamic graph execute",
          "[meta-loop][e2e][dsl_call]") {
  // Q2 残留：tool_call 已在用例 Q 覆盖；本例验证 dsl_call（显式 llm_tool_name）
  // 与旧别名 llm_call（默认工具 llama-default）在动态图内可执行并写回上下文。
  Harness h(main_with_gen(/*gen_has_next=*/false));
  auto tool_default = std::make_unique<RecordingMockLlmTool>("llama-default");
  auto* default_raw = tool_default.get();
  h.engine().register_llm_tool("llama-default", std::move(tool_default), LLMParams{});
  auto tool_named = std::make_unique<RecordingMockLlmTool>("mock_summarizer");
  auto* named_raw = tool_named.get();
  h.engine().register_llm_tool("mock_summarizer", std::move(tool_named), LLMParams{});

  h.mock().set_fixed_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/llm"]}
    - {id: llm, type: llm_call, prompt_template: "Explain the task", output_keys: ["summary"], next: ["/dynamic/d1/dsl"]}
    - {id: dsl, type: dsl_call, llm_tool_name: "mock_summarizer", prompt_template: "Summarize: {{ summary }}", output_keys: ["out2"], next: ["/dynamic/d1/done"]}
    - {id: done, type: assign, assign: {llm_ran: "yes"}}
  )"));

  // dsl_call / llm_call 默认 pause（ExecutionFlag::None）⇒ 需 Autonomous 跑完同一 run。
  auto r = h.engine().run(to_context(h.ctx()), ExecutionFlag::Autonomous);
  const auto traces = h.engine().get_last_traces();

  INFO("message: " << r.message);
  REQUIRE(r.success);
  REQUIRE(default_raw->prompts.size() == 1);
  REQUIRE(default_raw->prompts.front() == "Explain the task");
  REQUIRE(named_raw->prompts.size() == 1);
  REQUIRE(named_raw->prompts.front().find("Explain the task") != std::string::npos);
  REQUIRE(r.final_context.value("summary", "") == "llama-default:Explain the task");
  REQUIRE(r.final_context.value("out2", "") == "mock_summarizer:Summarize: llama-default:Explain the task");
  REQUIRE(r.final_context.value("llm_ran", "") == "yes");
  bool has_llm = false, has_done = false;
  for (const auto& t : traces) {
    if (t.node_path == "/dynamic/d1/llm") has_llm = true;
    if (t.node_path == "/dynamic/d1/done") has_done = true;
  }
  REQUIRE(has_llm);
  REQUIRE(has_done);
}

TEST_CASE("U2: a soft END inside a generated dynamic graph does not terminate the run",
          "[meta-loop][e2e][end-scope]") {
  // Q3：dsl.md §5.6 把 termination_mode: soft 列为 end 的顶层字段。
  // 动态图里的 soft end 只结束本图（不触发全局终止）—— 主图下游照常执行。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "next", output_keys: ["paths"], next: ["/main/after"]}
    - {id: after, type: assign, assign: {after_ran: "yes"}, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  h.mock().set_fixed_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/a", "/dynamic/d1/soft_end"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
    - {id: soft_end, type: end, termination_mode: soft}
  )"));

  auto r = h.run();

  INFO("message: " << r.message);
  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d1/a");
  dsl::expect_trace_has(h, "/dynamic/d1/soft_end");
  REQUIRE(r.final_context.value("a_ran", "") == "yes");
  // 若 soft end 误触发全局终止，/main/after 不会执行。
  dsl::expect_trace_has(h, "/main/after");
  REQUIRE(r.final_context.value("after_ran", "") == "yes");
}

TEST_CASE("U3: soft END inside a dynamic graph fork branch is honored",
          "[meta-loop][e2e][end-scope]") {
  // 软 end 与硬 end 在 check_end_termination 对动态节点都返回 false（D2），
  // 能区分二者的是 fork 分支路径 process_branch_end_node：mode != "soft" 会抛
  // HardEndException（整轮失败）。本用例证明顶层 termination_mode: soft 在动态图
  // 的解析与分支收尾两处都真正生效。
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().set_fixed_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/f"]}
    - {id: f, type: fork, branches: ["/dynamic/d1/e1", "/dynamic/d1/e2"], next: ["/dynamic/d1/j"]}
    - {id: e1, type: end, termination_mode: soft}
    - {id: e2, type: end, termination_mode: soft}
    - {id: j, type: join, join_strategy: "all"}
  )"));

  auto r = h.run();

  INFO("message: " << r.message);
  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d1/e1");
  dsl::expect_trace_has(h, "/dynamic/d1/e2");
}

// ── L-C7: fork 分支内不支持 generate_subgraph（解析阶段确定性拒绝）──────────
TEST_CASE("L-C7: parser rejects generate_subgraph inside a fork branch",
          "[meta-loop][e2e][fork-branch][lc7]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/f"]}
    - {id: f, type: fork, branches: ["/main/task_a", "/main/task_b"], next: ["/main/j"]}
    - {id: task_a, type: generate_subgraph, prompt_template: "x", output_keys: ["p"], next: ["/main/j"]}
    - {id: task_b, type: assign, assign: {b_ran: "yes"}, next: ["/main/j"]}
    - {id: j, type: join, join_strategy: "all"}
  )");
  bool threw = false;
  try {
    auto engine = DSLEngine::from_markdown(md);
    (void)engine;
  } catch (const std::exception& e) {
    threw = true;
    const std::string msg = e.what();
    INFO("error: " << msg);
    REQUIRE(msg.find("InvalidParams") != std::string::npos);
    REQUIRE(msg.find("fork: /main/f") != std::string::npos);
    REQUIRE(msg.find("branch: /main/task_a") != std::string::npos);
    REQUIRE(msg.find("node: /main/task_a") != std::string::npos);
  }
  REQUIRE(threw);
}

TEST_CASE("L-C7: generate_subgraph after a join is allowed (fork branch boundary)",
          "[meta-loop][e2e][fork-branch][lc7]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/f"]}
    - {id: f, type: fork, branches: ["/main/task_a", "/main/task_b"], next: ["/main/j"]}
    - {id: task_a, type: assign, assign: {a_ran: "yes"}, next: ["/main/j"]}
    - {id: task_b, type: assign, assign: {b_ran: "yes"}, next: ["/main/j"]}
    - {id: j, type: join, join_strategy: "all", next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "next", output_keys: ["p"], next: ["/main/end"]}
    - {id: end, type: end}
  )");
  REQUIRE_NOTHROW(DSLEngine::from_markdown(md));
}

TEST_CASE("L-C7: generated dynamic graph with fork-branch generate_subgraph is rejected",
          "[meta-loop][e2e][fork-branch][lc7]") {
  Harness h(main_with_gen(/*gen_has_next=*/false));
  h.mock().set_fixed_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/f"]}
    - {id: f, type: fork, branches: ["/dynamic/d1/task_a"], next: ["/dynamic/d1/j"]}
    - {id: task_a, type: generate_subgraph, prompt_template: "again", output_keys: ["p"], next: ["/dynamic/d1/j"]}
    - {id: j, type: join, join_strategy: "all"}
  )"));

  auto r = h.run();

  INFO("message: " << r.message);
  REQUIRE_FALSE(r.success);
  REQUIRE(r.message.find("InvalidParams") != std::string::npos);
  REQUIRE(r.message.find("fork: /dynamic/d1/f") != std::string::npos);
  REQUIRE(r.message.find("node: /dynamic/d1/task_a") != std::string::npos);
}

