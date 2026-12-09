// tests/test_dsl_semantics.cpp
// DSL 运行时语义契约套件（Phase 0.7 测试先行）。
// 设计依据: .rddf/improvements/dsl-test-first-harness.md；条目映射见 roadmap §9.1。
// 注: 标 KNOWN_DEFECT 的用例"必须失败" —— 缺陷修好后 Catch2 报 unexpected pass，
//     强制更新 tests/DSL_KNOWN_DEFECTS.md 并移除标记。
#include "test_helpers/dsl_harness.h"

// YIELD resume 只能经具体 TopoScheduler 触发（IScheduler 未暴露 resume_yield），
// 因此这一组用例直接用调度器 + 节点构造。
#include "modules/scheduler/topo_scheduler.h"
#include "modules/scheduler/resource_manager.h"
#include "common/tools/registry.h"
#include "core/types/node.h"
#include <taskflow/taskflow.hpp>

using namespace agenticdsl;
using dsl::Harness;
using dsl::graph;
using dsl::dynamic_graph;

// ── 图形态 ──────────────────────────────────────────────────────────────────
TEST_CASE("linear graph executes and writes context", "[dsl-runtime][shape][linear]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/mid"]}
    - {id: mid, type: assign, assign: {k: "v"}, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/start");
  dsl::expect_trace_has(h, "/main/mid");
  dsl::expect_trace_has(h, "/main/end");
  REQUIRE(r.final_context.value("k", "") == "v");
}

TEST_CASE("diamond converges once at the join node", "[dsl-runtime][shape][diamond]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/x", "/main/y"]}
    - {id: x, type: assign, assign: {x: "1"}, next: ["/main/join"]}
    - {id: y, type: assign, assign: {y: "2"}, next: ["/main/join"]}
    - {id: join, type: assign, assign: {joined: "yes"}, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_count(h, "/main/x", 1);
  dsl::expect_trace_count(h, "/main/y", 1);
  dsl::expect_trace_count(h, "/main/join", 1);  // in_degree=2 → 只执行一次
  REQUIRE(r.final_context.value("joined", "") == "yes");
}

TEST_CASE("wait_for gates a node until its dependency ran", "[dsl-runtime][shape][wait_for]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/a"]}
    - {id: a, type: assign, assign: {a: "done"}}
    # 注意: wait_for 写字符串 = 动态表达式（会被模板渲染后按 JSON 解析）；
    # 静态依赖必须用对象形式 {all_of: [...]}。
    - {id: b, type: assign, assign: {b: "after"}, wait_for: {all_of: ["/main/a"]}}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  const auto paths = h.trace_paths();
  auto ia = std::find(paths.begin(), paths.end(), "/main/a") - paths.begin();
  auto ib = std::find(paths.begin(), paths.end(), "/main/b") - paths.begin();
  INFO(dsl::join_paths(paths));
  REQUIRE(ia < ib);
}

// ── 单趟语义 ────────────────────────────────────────────────────────────────
TEST_CASE("each node executes at most once per run", "[dsl-runtime][single-pass]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/a"]}
    - {id: a, type: assign, assign: {a: "1"}, next: ["/main/b"]}
    - {id: b, type: assign, assign: {b: "2"}, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  REQUIRE(h.run().success);
  for (const char* p : {"/main/start", "/main/a", "/main/b", "/main/end"}) {
    dsl::expect_trace_count(h, p, 1);
  }
}

TEST_CASE("back edge fails the whole run and names unexecuted nodes",
          "[dsl-runtime][single-pass][cycle]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/a"]}
    - {id: a, type: assign, assign: {ping: "pong"}, next: ["/main/b"]}
    - {id: b, type: assign, assign: {pong: "ping"}, next: ["/main/a"]}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::expect_failed_with(r, "Unmet dependencies or cycles");
  dsl::expect_unexecuted(r, {"/main/a", "/main/b"});
}

TEST_CASE("hard END stops the run and leaves siblings unexecuted",
          "[dsl-runtime][end-scope][characterization]") {
  // 这条锁定"主图 END 全局终止"的现状（D2 的根因）。若引入 END 作用域改动，
  // 本用例必须同步更新为新的语义，而不是被删除。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/e", "/main/slow"]}
    - {id: e, type: end}
    - {id: slow, type: assign, assign: {slow: "1"}}
  )");
  Harness h(md);
  auto r = h.run();

  REQUIRE_FALSE(r.success);
  dsl::expect_unexecuted(r, {"/main/slow"});
}

// ── 预算 ────────────────────────────────────────────────────────────────────
TEST_CASE("max_nodes budget rejects the node that would exceed it", "[dsl-runtime][budget]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/a"]}
    - {id: a, type: assign, assign: {a: "1"}}
  )", "execution_budget:\n  max_nodes: 1");
  Harness h(md);
  auto r = h.run();

  dsl::expect_failed_with(r, "Node limit reached");
}

// ── 控制流跳转 ──────────────────────────────────────────────────────────────
TEST_CASE("assert on_failure jumps forward to the target",
          "[dsl-runtime][jump]") {
  // change 2026-12-09-fix-dsl-assert-jump-target 已修复（层 1 目标裁剪 / 层 2 短路 / 层 3 条件边），
  // 原 known-defect 标记 `assert-jump` 已摘除 —— 本用例现在必须真正通过。
  // （注意：此处不要写出宏调用字面量，否则 scripts/check-known-defects.py 会把它当成真标记。）
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/check"]}
    - {id: check, type: assert, condition: "{{ 0 }}", on_failure: "/main/end", next: ["/main/never"]}
    - {id: never, type: assign, assign: {never: "1"}}
    - {id: end, type: end}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/end");
  dsl::expect_trace_missing(h, "/main/never");
}

// ── 引擎重复执行 ────────────────────────────────────────────────────────────
TEST_CASE("engine can run the same DSL three times (fresh scheduler each run)",
          "[dsl-runtime][engine][rerun]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/inc"]}
    - {id: inc, type: assign, assign: {inc: "1"}, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  for (int i = 0; i < 3; ++i) {
    auto r = h.run();
    INFO("run " << i);
    dsl::require_ok(r);
    dsl::expect_trace_has(h, "/main/start");
    dsl::expect_trace_has(h, "/main/end");
  }
}

// ── 动态子图（generate_subgraph）───────────────────────────────────────────
TEST_CASE("generate_subgraph runs the generated graph when the node has no next",
          "[dsl-runtime][meta-loop][dynamic]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "next", output_keys: ["paths"]}
  )");
  Harness h(md);
  h.mock().set_fixed_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/a"]}
    - {id: a, type: assign, assign: {from_dynamic: "yes"}}
  )"));
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d1/start");
  dsl::expect_trace_has(h, "/dynamic/d1/a");
  REQUIRE(r.final_context.value("from_dynamic", "") == "yes");
}

TEST_CASE("generate_subgraph still runs when the node has a next edge",
          "[dsl-runtime][meta-loop][dynamic]") {
  // D1 已修（2026-11-28, dsl-generator-loop-hardening）：END 在有未执行 `/dynamic/**`
  // 节点时延后终止 ⇒ 生成节点带 next 时动态图仍会跑完。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "next", output_keys: ["paths"], next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  h.mock().set_fixed_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/a"]}
    - {id: a, type: assign, assign: {from_dynamic: "yes"}}
  )"));
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d1/a");
}

TEST_CASE("dynamic graphs can reproduce themselves across two hops",
          "[dsl-runtime][meta-loop][dynamic][self-reproduction]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: generate_subgraph, prompt_template: "hop1", output_keys: ["paths"]}
  )");
  Harness h(md);
  h.mock().enqueue_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "hop2", output_keys: ["p"]}
  )"));
  h.mock().enqueue_response(dynamic_graph("d2", R"(
    - {id: start, type: start, next: ["/dynamic/d2/c"]}
    - {id: c, type: assign, assign: {hop2: "done"}}
  )"));
  h.mock().set_fixed_response("");  // 第三轮：不再生成

  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/dynamic/d1/start");
  dsl::expect_trace_has(h, "/dynamic/d1/gen2");
  dsl::expect_trace_has(h, "/dynamic/d2/start");
  dsl::expect_trace_has(h, "/dynamic/d2/c");
  REQUIRE(r.final_context.value("hop2", "") == "done");
}

// ═══════════════════════════════════════════════════════════════════════════
// 以下为矩阵补齐段（图形态 / 单趟 / 环 / END 作用域 / 预算 / YIELD / 跳转 /
// 引擎 append / 解析）。每条注释说明「锁定的是什么语义」以及「改语义时该改哪里」。
// ═══════════════════════════════════════════════════════════════════════════

// ── 图形态：跨图边 ──────────────────────────────────────────────────────────
TEST_CASE("edge can cross graph boundaries and come back", "[dsl-runtime][shape][cross-graph]") {
  auto md = dsl::graph_multi({
      {"/main", R"(
    - {id: start, type: start, next: ["/sub/x"]}
    - {id: end, type: end}
  )"},
      {"/sub", R"(
    - {id: x, type: assign, assign: {sub_ran: "yes"}, next: ["/main/end"]}
  )"},
  });
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/sub/x");
  dsl::expect_trace_has(h, "/main/end");
  REQUIRE(r.final_context.value("sub_ran", "") == "yes");
}

// ── 单趟：同一目标被重复写进 next ───────────────────────────────────────────
TEST_CASE("duplicate entries in next execute the target only once", "[dsl-runtime][single-pass]") {
  // 语义: next 里重复路径只增加 in_degree 计数，目标仍只执行一次。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/a", "/main/a"]}
    - {id: a, type: assign, assign: {a: "1"}, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  dsl::require_ok(h.run());
  dsl::expect_trace_count(h, "/main/a", 1);
}

// ── 环：自环 ────────────────────────────────────────────────────────────────
TEST_CASE("self-loop is rejected as a cycle", "[dsl-runtime][single-pass][cycle]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/a"]}
    - {id: a, type: assign, assign: {a: "1"}, next: ["/main/a"]}
  )");
  Harness h(md);
  auto r = h.run();

  INFO("message: " << r.message);
  REQUIRE_FALSE(r.success);
  REQUIRE(r.message.find("/main/a") != std::string::npos);
}

// ── END 作用域：系统图 END 不终止主图 ───────────────────────────────────────
TEST_CASE("END in the system graph does not terminate the run",
          "[dsl-runtime][end-scope]") {
  // check_end_termination: path 以 /__system__/ 开头时不算终止（topo_scheduler.cpp）。
  auto md = dsl::graph_multi({
      {"/main", R"(
    - {id: start, type: start, next: ["/__system__/end", "/main/slow"]}
    - {id: slow, type: assign, assign: {slow_ran: "yes"}}
  )"},
      {"/__system__", R"(
    - {id: end, type: end}
  )"},
  });
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/slow");
  REQUIRE(r.final_context.value("slow_ran", "") == "yes");
}

// ── END 作用域：fork 分支内 soft END 只结束该分支（metadata 形式）───────────
TEST_CASE("soft END inside a fork branch ends only that branch",
          "[dsl-runtime][end-scope][fork]") {
  // 语义: 分支内 termination_mode=soft → process_branch_end_node 返回 true（只收尾分支）。
  // 注: 这里必须写成 metadata 形式 —— 顶层 termination_mode 目前被 parser 丢弃
  //     （见下方 termination-mode-top-level 用例）。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/f"]}
    - {id: f, type: fork, branches: ["/main/e1", "/main/e2"], join_strategy: "all"}
    - {id: e1, type: end, metadata: {termination_mode: soft}}
    - {id: e2, type: end, metadata: {termination_mode: soft}}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/e1");
  dsl::expect_trace_has(h, "/main/e2");
}

// ── fork 分支：多节点分支的中间节点未记入 executed_ ──────────────────────────
TEST_CASE("multi-node fork branch still reports success", "[dsl-runtime][fork]") {
  // execute_single_branch 现在把分支内**每个**节点写进成员 executed_
  // （topo_scheduler.cpp），finalize_execution 不再把中间节点判为未执行。
  // 分支形状照 lib/loop/fork_join.agent.md 的规范：fork.next → join，
  // 分支节点 → 中间节点 → join（中间节点即「多节点分支」的关键）。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/fork_tasks"]}
    - {id: fork_tasks, type: fork, branches: ["/main/task_a", "/main/task_b"], next: ["/main/join_results"]}
    - {id: task_a, type: assign, assign: {result_a: "A"}, next: ["/main/mid_a"]}
    - {id: mid_a, type: assign, assign: {mid_a: "1"}, next: ["/main/join_results"]}
    - {id: task_b, type: assign, assign: {result_b: "B"}, next: ["/main/mid_b"]}
    - {id: mid_b, type: assign, assign: {mid_b: "1"}, next: ["/main/join_results"]}
    - {id: join_results, type: join, wait_for: ["/main/mid_a", "/main/mid_b"], next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/task_a");
  dsl::expect_trace_has(h, "/main/mid_a");
  dsl::expect_trace_has(h, "/main/task_b");
  dsl::expect_trace_has(h, "/main/mid_b");
  // JOIN 是调度语义（主循环前移路由），不经 NodeExecutor → 不产生 trace；
  // 它推进的 next 边落到 /main/end。
  dsl::expect_trace_has(h, "/main/end");
}

// ── 解析：顶层 termination_mode 目前被丢弃 ─────────────────────────────────
TEST_CASE("top-level termination_mode: soft is honored as documented",
          "[dsl-runtime][parser]") {
  // docs/specs/dsl.md §5.6 把 termination_mode 列为 end 的顶层字段；
  // parse_context 现已把顶层写法透传进 metadata（node_factory.cpp）。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/f"]}
    - {id: f, type: fork, branches: ["/main/b1"], join_strategy: "all"}
    - {id: b1, type: assign, assign: {b1_ran: "yes"}, next: ["/main/e1"]}
    - {id: e1, type: end, termination_mode: soft}
  )");
  Harness h(md);

  agenticdsl::ExecutionResult r;
  REQUIRE_NOTHROW(r = h.run());
  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/b1");
}

TEST_CASE("top-level termination_mode wins over the metadata form", "[dsl-runtime][parser]") {
  // 优先级：顶层覆盖 metadata（顶层是更显式的写法，docs/specs/dsl.md §5.6）。
  // 本例顶层 soft + metadata hard → 若顶层优先则按 soft 收尾，不抛 HardEndException。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/f"]}
    - {id: f, type: fork, branches: ["/main/b1"], join_strategy: "all"}
    - {id: b1, type: assign, assign: {b1_ran: "yes"}, next: ["/main/e1"]}
    - {id: e1, type: end, termination_mode: soft, metadata: {termination_mode: hard}}
  )");
  Harness h(md);

  agenticdsl::ExecutionResult r;
  REQUIRE_NOTHROW(r = h.run());
  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/b1");
}

// ── END 作用域：fork 分支内 hard END 终止整轮（characterization）────────────
TEST_CASE("hard END inside a fork branch aborts the whole run (characterization)",
          "[dsl-runtime][end-scope][fork][characterization]") {
  // 现状: process_branch_end_node 对 hard END **抛异常**（不是返回 ExecutionResult），
  // 异常穿出 DSLEngine::run。若将来改成返回失败结果，本用例必须同步更新。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/f"]}
    - {id: f, type: fork, branches: ["/main/b1"], join_strategy: "all"}
    - {id: b1, type: assign, assign: {b1_ran: "yes"}, next: ["/main/e1"]}
    - {id: e1, type: end}
  )");
  Harness h(md);
  REQUIRE_THROWS_WITH(h.run(),
                      "Hard end node encountered in branch, terminating main execution.");
}

// ── 预算：max_llm_calls 只拦 DSL_CALL ───────────────────────────────────────
TEST_CASE("max_llm_calls rejects a dsl_call node that would exceed it",
          "[dsl-runtime][budget][llm-calls]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/call"]}
    - {id: call, type: dsl_call, prompt_template: "hi", output_keys: ["out"]}
  )", "execution_budget:\n  max_llm_calls: 0");
  Harness h(md);
  auto r = h.run();

  dsl::expect_failed_with(r, "LLM call limit reached");
}

TEST_CASE("max_llm_calls also rejects llm_call nodes", "[dsl-runtime][budget][llm-calls]") {
  // llm_call 与 dsl_call 都由 make_dsl_or_llm_call 构造成 DSLNode（NodeType::DSL_CALL），
  // 因此共用同一段预算检查（execution_session.cpp:182-188）。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/gen"]}
    - {id: gen, type: llm_call, prompt_template: "hi", output_keys: ["out"], next: ["/main/end"]}
    - {id: end, type: end}
  )", "execution_budget:\n  max_llm_calls: 0");
  Harness h(md);
  auto r = h.run();

  dsl::expect_failed_with(r, "LLM call limit reached");
}

// ── YIELD：暂停语义 ─────────────────────────────────────────────────────────
TEST_CASE("yield node pauses the run with a YIELDED result", "[dsl-runtime][yield]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/y"]}
    - {id: y, type: yield, yield_value: "hello", mode: NEXT}
  )");
  Harness h(md);
  h.mock().set_stream_tokens({"Hel", "lo"});
  auto r = h.run();

  INFO("message: " << r.message);
  REQUIRE(r.success);
  REQUIRE(r.message.find("YIELDED") != std::string::npos);
  dsl::expect_trace_count(h, "/main/y", 1);
}

// ── 预算：max_nodes = 0 ─────────────────────────────────────────────────────
TEST_CASE("max_nodes 0 rejects the first node", "[dsl-runtime][budget]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/a"]}
    - {id: a, type: assign, assign: {a: "1"}}
  )", "execution_budget:\n  max_nodes: 0");
  Harness h(md);
  dsl::expect_failed_with(h.run(), "Node limit reached");
}

// ── 跳转：assert 通过时按 next 前进（正例对照）──────────────────────────────
TEST_CASE("assert that passes follows its next edge", "[dsl-runtime][jump]") {
  // 注意: on_failure 目标若没有入边会被 build_dag 当成独立根节点 seed，
  // 所以这里只看「通过后确实走了 next」，不引入无入边节点。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/check"]}
    - {id: check, type: assert, condition: "{{ 1 }}", on_failure: "/main/end", next: ["/main/ok"]}
    - {id: ok, type: assign, assign: {ok: "1"}, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_count(h, "/main/ok", 1);
}

// ── 跳转：on_failure 目标不存在 → 可读失败 ──────────────────────────────────
TEST_CASE("assert on_failure with an unknown target fails readably", "[dsl-runtime][jump]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/check"]}
    - {id: check, type: assert, condition: "{{ 0 }}", on_failure: "/main/nope", next: ["/main/never"]}
    - {id: never, type: assign, assign: {never: "1"}}
  )");
  Harness h(md);
  auto r = h.run();

  INFO("message: " << r.message);
  REQUIRE_FALSE(r.success);
  REQUIRE(r.message.find("/main/nope") != std::string::npos);
  // 层 1 守卫（change 2026-12-09-fix-dsl-assert-jump-target）：
  // 目标解析 MUST 裁掉 marker 之后的前导空格 ⇒ 错误信息是**单空格**形式。
  // 修复前是 "Node not found in map:  /main/nope"（两个空格）。
  REQUIRE(r.message.find("map: /main/nope") != std::string::npos);
}

// ── 跳转：短路分支的汇合点仍执行（层 2 细化 / design D5）──────────────────
TEST_CASE("assert jump short-circuits its branch but the merge point still runs",
          "[dsl-runtime][jump]") {
  // check 失败 ⇒ 跳到 handler；b 分支被短路。merge 的入边来自 b 与 handler 两条，
  // 若短路不消费 b→merge 的入度，merge 永远不执行（design D5 的失败点）。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/check"]}
    - {id: check, type: assert, condition: "{{ 0 }}", on_failure: "/main/handler", next: ["/main/b"]}
    - {id: b, type: assign, assign: {b: "1"}, next: ["/main/merge"]}
    - {id: handler, type: assign, assign: {handled: "1"}, next: ["/main/merge"]}
    - {id: merge, type: assign, assign: {joined: "1"}}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/handler");
  dsl::expect_trace_has(h, "/main/merge");
  dsl::expect_trace_missing(h, "/main/b");
}

// ── `on_failure` 是条件边：assert 通过时目标不执行（层 3 / design D3）──────
TEST_CASE("on_failure target does not run when the assert passes",
          "[dsl-runtime][jump]") {
  // 修复前：handler 只有 on_failure 一个"入边" ⇒ in_degree==0 ⇒ 被当根节点提前执行。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/check"]}
    - {id: check, type: assert, condition: "{{ 1 }}", on_failure: "/main/handler", next: ["/main/ok"]}
    - {id: ok, type: assign, assign: {ok: "1"}, next: ["/main/end"]}
    - {id: handler, type: assign, assign: {handled: "1"}}
    - {id: end, type: end}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/ok");
  dsl::expect_trace_missing(h, "/main/handler");
}

// ── 通过侧对称：assert 通过时 on_failure 分支指向的汇合点仍执行（design D10）──
TEST_CASE("on_failure branch joins the merge point even when the assert passes",
          "[dsl-runtime][jump]") {
  // handler 只经 on_failure 可达 ⇒ assert 通过时它不执行，但它→merge 的入度必须被消费，
  // 否则 merge 永远不执行（lib/inference/*.md 的 handle_error → end_soft 正是这个形状）。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/check"]}
    - {id: check, type: assert, condition: "{{ 1 }}", on_failure: "/main/handler", next: ["/main/ok"]}
    - {id: ok, type: assign, assign: {ok: "1"}, next: ["/main/merge"]}
    - {id: handler, type: assign, assign: {handled: "1"}, next: ["/main/merge"]}
    - {id: merge, type: assign, assign: {joined: "1"}}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/ok");
  dsl::expect_trace_has(h, "/main/merge");
  dsl::expect_trace_missing(h, "/main/handler");
}

// ── 反向验证：跳转 MUST NOT 掩盖无关的真实断链（design D4 的边界）──────────
TEST_CASE("a jump does not mask an unrelated cycle", "[dsl-runtime][jump]") {
  // a↔b 是环（两者 in_degree 永不归零）⇒ 它们本就不会执行。
  // 若短路集合取成「全图中不可达的节点」，这个环会被静默标成 skipped ⇒ 假 success。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/check"]}
    - {id: check, type: assert, condition: "{{ 0 }}", on_failure: "/main/end", next: ["/main/never"]}
    - {id: never, type: assign, assign: {never: "1"}}
    - {id: a, type: assign, assign: {a: "1"}, next: ["/main/b"]}
    - {id: b, type: assign, assign: {b: "1"}, next: ["/main/a"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::expect_failed_with(r, "Unmet dependencies or cycles");
  dsl::expect_unexecuted(r, {"/main/a", "/main/b"});
}

// ── 失败节点自身的出边也必须被释放（critic BLOCKER 1）────────────────────
TEST_CASE("jump keeps the shared continuation of the failed node running",
          "[dsl-runtime][jump]") {
  // 标准错误恢复形状：校验失败 → 修复 → 继续走同一条后续链路。
  // proceed 的入度来自 validate.next 与 repair.next 两条；跳转后 validate 那条边
  // 若不释放，proceed 永远不 ready（假 Unmet）。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/validate"]}
    - {id: validate, type: assert, condition: "{{ 0 }}", on_failure: "/main/repair", next: ["/main/proceed"]}
    - {id: repair, type: assign, assign: {repaired: "1"}, next: ["/main/proceed"]}
    - {id: proceed, type: assign, assign: {proceeded: "1"}, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/repair");
  dsl::expect_trace_has(h, "/main/proceed");
  dsl::expect_trace_has(h, "/main/end");
}

// ── 通过侧死分支的第二跳也必须被短路（critic BLOCKER 2）──────────────────
TEST_CASE("on_failure branch beyond the first hop stays dead when the assert passes",
          "[dsl-runtime][jump]") {
  // handler → cleanup 的 cleanup 入度为 1（来自已死的 handler）。
  // 若蔓延判据是「遇硬入边即停」，cleanup 会被 handler 的出边释放激活并真的执行
  // （若是 tool_call / llm_call 就是真实副作用）。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/check"]}
    - {id: check, type: assert, condition: "{{ 1 }}", on_failure: "/main/handler", next: ["/main/ok"]}
    - {id: handler, type: assign, assign: {handled: "1"}, next: ["/main/cleanup"]}
    - {id: cleanup, type: assign, assign: {cleaned: "1"}, next: ["/main/end"]}
    - {id: ok, type: assign, assign: {ok: "1"}, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_missing(h, "/main/handler");
  dsl::expect_trace_missing(h, "/main/cleanup");
  dsl::expect_trace_has(h, "/main/end");
}

// ── 嵌套 on_failure：被短路 assert 的条件目标同样不可达（critic SHOULD_FIX 2）──
TEST_CASE("nested on_failure target of a short-circuited assert is skipped",
          "[dsl-runtime][jump]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/c1"]}
    - {id: c1, type: assert, condition: "{{ 0 }}", on_failure: "/main/h1", next: ["/main/c2"]}
    - {id: c2, type: assert, condition: "{{ 0 }}", on_failure: "/main/h2", next: ["/main/ok2"]}
    - {id: h1, type: assign, assign: {h1: "1"}}
    - {id: h2, type: assign, assign: {h2: "1"}}
    - {id: ok2, type: assign, assign: {ok2: "1"}}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/h1");
  dsl::expect_trace_missing(h, "/main/c2");
  dsl::expect_trace_missing(h, "/main/ok2");
  dsl::expect_trace_missing(h, "/main/h2");
}

// ── 跳转放弃待跑队列中的兄弟节点，但不得报假 Unmet（critic SHOULD_FIX 2）──
TEST_CASE("a jump abandons queued siblings without a false unmet error",
          "[dsl-runtime][jump]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/check", "/main/sibling"]}
    - {id: check, type: assert, condition: "{{ 0 }}", on_failure: "/main/end", next: ["/main/never"]}
    - {id: sibling, type: assign, assign: {sibling: "1"}}
    - {id: never, type: assign, assign: {never: "1"}}
    - {id: end, type: end}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/end");
  dsl::expect_trace_missing(h, "/main/sibling");
  dsl::expect_trace_missing(h, "/main/never");
}

// ── 被放弃分支**内部**的环应被短路吞掉（窄定义的边界，防止被误判成 bug）──
TEST_CASE("a cycle inside the abandoned branch is skipped", "[dsl-runtime][jump]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/check"]}
    - {id: check, type: assert, condition: "{{ 0 }}", on_failure: "/main/end", next: ["/main/x"]}
    - {id: x, type: assign, assign: {x: "1"}, next: ["/main/y"]}
    - {id: y, type: assign, assign: {y: "1"}, next: ["/main/x"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/end");
  dsl::expect_trace_missing(h, "/main/x");
}

// ── 死分支闭包 MUST NOT 吞掉跳转目标（critic 第 2 轮新 BLOCKER）────────────
TEST_CASE("jump target is not absorbed by the dead-branch closure",
          "[dsl-runtime][jump]") {
  // check 失败跳 report；work 被短路。report 的入度来自 work ⇒ 满足「前驱全死」，
  // 若闭包不排除「从跳转目标可达」的节点，report/end 会被判死并被派发守卫拦掉 ⇒
  // 错误处理一次没跑，却仍返回 success（最隐蔽的失败形态）。
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/check"]}
    - {id: check, type: assert, condition: "{{ 0 }}", on_failure: "/main/report", next: ["/main/work"]}
    - {id: work, type: assign, assign: {worked: "1"}, next: ["/main/report"]}
    - {id: report, type: assign, assign: {reported: "1"}, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/report");
  dsl::expect_trace_has(h, "/main/end");
  dsl::expect_trace_missing(h, "/main/work");
}

// ── 死分支闭包 MUST NOT 吞掉被共享的跳转目标（嵌套 assert 共用 handler）──
TEST_CASE("shared on_failure target stays live when an outer assert jumps to it",
          "[dsl-runtime][jump]") {
  auto md = graph(R"(
    - {id: start, type: start, next: ["/main/c1"]}
    - {id: c1, type: assert, condition: "{{ 0 }}", on_failure: "/main/h1", next: ["/main/c2"]}
    - {id: c2, type: assert, condition: "{{ 0 }}", on_failure: "/main/h1", next: ["/main/ok2"]}
    - {id: h1, type: assign, assign: {h1: "1"}}
    - {id: ok2, type: assign, assign: {ok2: "1"}}
  )");
  Harness h(md);
  auto r = h.run();

  dsl::require_ok(r);
  dsl::expect_trace_has(h, "/main/h1");
  dsl::expect_trace_missing(h, "/main/c2");
  dsl::expect_trace_missing(h, "/main/ok2");
}

// ── 引擎：append 后的图节点可执行 ───────────────────────────────────────────
TEST_CASE("graphs appended after construction are executable", "[dsl-runtime][engine][append]") {
  Harness h(graph(R"(
    - {id: start, type: start, next: ["/main/end"]}
    - {id: end, type: end}
  )"));
  dsl::require_ok(h.run());

  // 追加一个独立的根节点图：无前驱 → 下次 run 时被 seed 执行。
  h.engine().continue_with_generated_dsl(dsl::graph_multi({
      {"/extra", R"(
    - {id: x, type: assign, assign: {extra_ran: "yes"}}
  )"},
  }));

  auto r2 = h.run();
  dsl::require_ok(r2);
  dsl::expect_trace_has(h, "/extra/x");
  REQUIRE(r2.final_context.value("extra_ran", "") == "yes");
}

// ── 解析：多节点块缺 graph_type ─────────────────────────────────────────────
TEST_CASE("multi-node block without graph_type is rejected readably", "[dsl-runtime][parser]") {
  // 只声明 nodes、不声明 graph_type: subgraph —— 解析器应拒绝而不是猜。
  const std::string md =
      "### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\nnodes:\n"
      "  - {id: a, type: assign, assign: {a: \"1\"}}\n"
      "  - {id: b, type: assign, assign: {b: \"1\"}}\n"
      "# --- END AgenticDSL ---\n```\n";

  std::unique_ptr<DSLEngine> engine;
  std::string err;
  try {
    engine = DSLEngine::from_markdown(md);
  } catch (const std::exception& e) {
    err = e.what();
  }
  INFO("threw: " << err);
  if (engine) {
    // 若解析器接受（宽松模式），至少要能跑完而不是静默丢节点。
    auto r = engine->run(Context{});
    INFO("message: " << r.message);
    dsl::require_ok(r);
  } else {
    REQUIRE_FALSE(err.empty());
  }
}

// ── YIELD：resume 后同一节点可再执行 ────────────────────────────────────────
TEST_CASE("resume_yield re-executes the paused node", "[dsl-runtime][yield][resume]") {
  ToolRegistry tools;
  auto provider = std::make_unique<MockLLMProvider>();
  MockLLMProvider* raw = provider.get();
  raw->set_stream_tokens({"tok1"});

  TopoScheduler::Config cfg;
  TopoScheduler sched(std::move(cfg), tools, provider.get(), nullptr);
  sched.register_node(std::make_unique<AssignNode>(
      "/main/start", std::unordered_map<std::string, std::string>{{"s", "1"}},
      std::vector<NodePath>{"/main/y"}));
  sched.register_node(std::make_unique<YieldNode>(
      "/main/y", std::vector<NodePath>{}, nlohmann::json::object(),
      std::nullopt, std::vector<std::string>{}, "hello", YieldMode::NEXT, ""));
  sched.build_dag();

  auto r1 = sched.execute(Context{});
  INFO("r1: " << r1.message);
  REQUIRE(r1.success);
  REQUIRE(sched.is_yielded());
  REQUIRE(r1.message.find("YIELDED") != std::string::npos);

  raw->set_stream_tokens({"tok2"});
  auto r2 = sched.resume_yield(Context{});
  INFO("r2: " << r2.message);
  REQUIRE(r2.success);

  int count = 0;
  for (const auto& t : sched.get_last_traces()) {
    if (t.node_path == "/main/y") ++count;
  }
  REQUIRE(count == 2);  // 暂停一次 + resume 后重跑一次
}
