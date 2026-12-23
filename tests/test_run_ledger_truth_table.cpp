// tests/test_run_ledger_truth_table.cpp
// ADR-0096 D3/V3：父子预算真值表（design.md §4 T1–T16）表驱动测试。
// 每行断言：输入元组 → 三元组（scope/kind/also） + 可观测输出。
#include <catch_amalgamated.hpp>

#include <atomic>
#include <cstdint>
#include <limits>
#include <thread>

#include "common/runtime/run_ledger.h"

using namespace agenticdsl;

namespace {

LedgerUsage exact_usage(std::int64_t in, std::int64_t out, std::int64_t cost_micro) {
  LedgerUsage u;
  u.input_tokens = LedgerDim{in, Precision::exact};
  u.output_tokens = LedgerDim{out, Precision::exact};
  u.cost_usd = LedgerDim{cost_micro, Precision::exact};
  return u;
}

}  // namespace

TEST_CASE("T1 父子共存（均未触顶）→ none/none/none 成功", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_llm_calls = 10;
  l.set_run_limits(r);
  SubengineBudget child;
  child.max_llm_calls = 3;
  for (int i = 0; i < 2; ++i) {
    auto h = l.admit("llm_call", &child);
    REQUIRE_FALSE(h.hit);
    REQUIRE(h.scope == "none");
    REQUIRE(h.kind == "none");
    REQUIRE(l.submit(l.issue_call_id(), exact_usage(1, 1, 1)));
  }
  REQUIRE(l.entry_count() == 2);
  REQUIRE(l.commit_count() == 2);
}

TEST_CASE("T2 取 min（父先到）→ run/max_llm_calls 全局失败", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_llm_calls = 2;
  l.set_run_limits(r);
  SubengineBudget child;
  child.max_llm_calls = 5;
  for (int i = 0; i < 2; ++i) {
    REQUIRE_FALSE(l.admit("llm_call", &child).hit);
  }
  auto h = l.admit("llm_call", &child);
  REQUIRE(h.hit);
  REQUIRE(h.scope == "run");
  REQUIRE(h.kind == "max_llm_calls");
  REQUIRE(h.also.empty());
}

TEST_CASE("T3 取 min（子先到）→ subengine/max_llm_calls 局部硬失败", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_llm_calls = 10;
  l.set_run_limits(r);
  SubengineBudget child;
  child.max_llm_calls = 1;
  REQUIRE_FALSE(l.admit("llm_call", &child).hit);
  auto h = l.admit("llm_call", &child);
  REQUIRE(h.hit);
  REQUIRE(h.scope == "subengine");
  REQUIRE(h.kind == "max_llm_calls");
}

TEST_CASE("T4 预留（admit/settle）→ 成功且 commit_count==1，下次仍允许", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_cost_usd_micro = 1000000;  // $1
  l.set_run_limits(r);
  REQUIRE_FALSE(l.admit("llm_call").hit);
  REQUIRE(l.inflight_calls() == 1);
  auto cid = l.issue_call_id();
  REQUIRE(l.submit(cid, exact_usage(3, 4, 400000)));
  REQUIRE(l.commit_count() == 1);
  REQUIRE(l.inflight_calls() == 0);
  REQUIRE_FALSE(l.admit("llm_call").hit);  // 仍允许下一次
}

TEST_CASE("T5 同时触顶归父 run（constraint_also）", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_llm_calls = 1;
  l.set_run_limits(r);
  SubengineBudget child;
  child.max_llm_calls = 1;
  REQUIRE_FALSE(l.admit("llm_call", &child).hit);
  auto h = l.admit("llm_call", &child);
  REQUIRE(h.hit);
  REQUIRE(h.scope == "run");
  REQUIRE(h.kind == "max_llm_calls");
  REQUIRE(h.also == "subengine:max_llm_calls");
}

TEST_CASE("T6 constraint_also：父 cost 与子 llm_calls 同时触顶", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_cost_usd_micro = 1000;
  l.set_run_limits(r);
  SubengineBudget child;
  child.max_llm_calls = 1;
  REQUIRE_FALSE(l.admit("llm_call", &child).hit);
  auto cid = l.issue_call_id();
  REQUIRE(l.submit(cid, exact_usage(1, 1, 1000)));
  auto h = l.admit("llm_call", &child);
  REQUIRE(h.hit);
  REQUIRE(h.scope == "run");
  REQUIRE(h.kind == "max_cost_usd");
  REQUIRE(h.also == "subengine:max_llm_calls");
}

TEST_CASE("T7 优雅收尾：深度耗尽 → subengine/max_subgraph_depth", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_llm_calls = 10;
  l.set_run_limits(r);
  SubengineBudget child;
  child.max_subgraph_depth = 1;
  REQUIRE_FALSE(l.admit("subgraph_depth", &child).hit);
  auto h = l.admit("subgraph_depth", &child);
  REQUIRE(h.hit);
  REQUIRE(h.scope == "subengine");
  REQUIRE(h.kind == "max_subgraph_depth");
}

TEST_CASE("T8 全局失败（父成本到限）→ run/max_cost_usd；已发生不反悔", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_cost_usd_micro = 1000000;
  l.set_run_limits(r);
  REQUIRE_FALSE(l.admit("llm_call").hit);
  auto cid = l.issue_call_id();
  REQUIRE(l.submit(cid, exact_usage(1, 1, 1000000)));
  REQUIRE(l.cost_micro() == 1000000);  // 已发生不反悔
  auto h = l.admit("llm_call");
  REQUIRE(h.hit);
  REQUIRE(h.scope == "run");
  REQUIRE(h.kind == "max_cost_usd");
}

TEST_CASE("T9 max_turns 用尽非错误 → turn/max_turns", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_turns = 2;
  l.set_run_limits(r);
  REQUIRE_FALSE(l.admit("turn").hit);
  REQUIRE_FALSE(l.admit("turn").hit);
  auto h = l.admit("turn");
  REQUIRE(h.hit);
  REQUIRE(h.scope == "turn");
  REQUIRE(h.kind == "max_turns");
  REQUIRE(l.turns_used() == 2);
}

TEST_CASE("T10 零 / 负 = 不限；超大不溢出", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_cost_usd_micro = 0;
  r.max_llm_calls = -1;
  r.max_nodes = 0;
  r.max_turns = 0;
  l.set_run_limits(r);
  for (int i = 0; i < 3; ++i) {
    REQUIRE_FALSE(l.admit("llm_call").hit);
    REQUIRE_FALSE(l.admit("turn").hit);
    REQUIRE_FALSE(l.admit("node").hit);
  }

  RunLedger big("s2");
  RunLimits rb;
  rb.max_llm_calls = std::numeric_limits<int>::max();
  rb.max_cost_usd_micro = std::numeric_limits<std::int64_t>::max();
  big.set_run_limits(rb);
  REQUIRE_FALSE(big.admit("llm_call").hit);
  const std::int64_t half = std::numeric_limits<std::int64_t>::max() / 2 + 10;
  REQUIRE(big.submit(big.issue_call_id(), exact_usage(1, 1, half)));
  REQUIRE(big.submit(big.issue_call_id(), exact_usage(1, 1, half)));
  REQUIRE(big.cost_micro() == std::numeric_limits<std::int64_t>::max());
}

TEST_CASE("T11 恰好等于 → 当前成功；下一次准入被拒", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_cost_usd_micro = 1000000;
  l.set_run_limits(r);
  REQUIRE_FALSE(l.admit("llm_call").hit);
  REQUIRE(l.submit(l.issue_call_id(), exact_usage(1, 1, 1000000)));
  auto h = l.admit("llm_call");
  REQUIRE(h.hit);
  REQUIRE(h.scope == "run");
  REQUIRE(h.kind == "max_cost_usd");
}

TEST_CASE("T12 超 1（微 USD）→ 下一次准入被拒", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_cost_usd_micro = 1000000;
  l.set_run_limits(r);
  REQUIRE_FALSE(l.admit("llm_call").hit);
  REQUIRE(l.submit(l.issue_call_id(), exact_usage(1, 1, 1000001)));
  auto h = l.admit("llm_call");
  REQUIRE(h.hit);
  REQUIRE(h.kind == "max_cost_usd");
}

TEST_CASE("T13 重试 = 新响应 = 新条目（不重复计上一条）", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  const auto u = exact_usage(5, 7, 11);
  REQUIRE(l.submit(l.issue_call_id(), u));
  REQUIRE(l.submit(l.issue_call_id(), u));  // 新 call_id（重试）
  REQUIRE(l.entry_count() == 2);
  REQUIRE(l.commit_count() == 2);
  REQUIRE(l.total().input_tokens.value == 10);
  REQUIRE(l.total().output_tokens.value == 14);
  REQUIRE(l.total().cost_usd.value == 22);
}

TEST_CASE("T14 取消后释放：未消费预约释放（已结算不反悔）", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_llm_calls = 1;
  l.set_run_limits(r);
  REQUIRE_FALSE(l.admit("llm_call").hit);
  REQUIRE(l.admit("llm_call").hit);  // 额度用完
  l.release("llm_call");             // 取消 → 释放未消费预约
  REQUIRE(l.llm_calls_used() == 0);
  REQUIRE_FALSE(l.admit("llm_call").hit);  // 恢复可用
}

TEST_CASE("T15 并发分支竞争：原子预留只放行一个", "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_llm_calls = 1;
  l.set_run_limits(r);

  std::atomic<int> ready{0};
  std::atomic<int> admitted{0};
  std::atomic<bool> go{false};
  auto worker = [&]() {
    ++ready;
    while (!go.load(std::memory_order_acquire)) {
    }
    if (!l.admit("llm_call").hit) ++admitted;
  };
  std::thread t1(worker);
  std::thread t2(worker);
  while (ready.load() < 2) {
  }
  go.store(true, std::memory_order_release);
  t1.join();
  t2.join();
  REQUIRE(admitted.load() == 1);  // 总扣费 == 1 额度（非 N 倍）
  REQUIRE(l.llm_calls_used() == 1);
}

TEST_CASE("T16 局部 llm/node 失败：子 max_nodes 耗尽 → subengine/max_nodes",
          "[e2][ledger][truth-table]") {
  RunLedger l("s");
  RunLimits r;
  r.max_nodes = 10;
  l.set_run_limits(r);
  SubengineBudget child;
  child.max_nodes = 1;
  REQUIRE_FALSE(l.admit("node", &child).hit);
  auto h = l.admit("node", &child);
  REQUIRE(h.hit);
  REQUIRE(h.scope == "subengine");
  REQUIRE(h.kind == "max_nodes");
}
