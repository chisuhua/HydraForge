// tests/test_run_ledger_single_ledger.cpp
// ADR-0096 D4/V4 + v1.1 amendment D3.3：单账本等式（三独立来源）+ 不双写负向断言 +
// 重复投递不二次扣费。
#include <catch_amalgamated.hpp>

#include <cstdint>

#include "common/runtime/run_ledger.h"

using namespace agenticdsl;

namespace {

/// 测试替身 provider：自己记录「响应内容」（U_d），非账本派生。
struct StubProvider {
  std::int64_t in = 11;
  std::int64_t out = 7;
  std::int64_t cost_micro = 100000;  // $0.10
  LedgerUsage recorded() const {
    LedgerUsage u;
    u.input_tokens = LedgerDim{in, Precision::exact};
    u.output_tokens = LedgerDim{out, Precision::exact};
    u.cost_usd = LedgerDim{cost_micro, Precision::exact};
    return u;
  }
};

/// 投影只读视图（逐维度读取账本，不写入）。
struct ProjectionView {
  LedgerDim in;
  LedgerDim out;
  LedgerDim cost;
};

ProjectionView project(const RunLedger& l, const std::string& cid) {
  const auto u = l.entry(cid);
  return ProjectionView{u.input_tokens, u.output_tokens, u.cost_usd};
}

}  // namespace

TEST_CASE("AC-E2-4 单账本等式：三独立来源（U_d / 账本 / 投影）+ commit_count==1",
          "[e2][ledger][single-ledger]") {
  RunLedger l("sess");
  StubProvider provider;
  const LedgerUsage u_d = provider.recorded();
  REQUIRE(u_d.input_tokens.value > 0);
  REQUIRE(u_d.output_tokens.value > 0);
  REQUIRE(u_d.cost_usd.value > 0);

  const std::string cid = l.issue_call_id();
  REQUIRE(l.submit(cid, u_d));

  // ① 账本读数 == U_d（逐维度，不跨维度相加）
  const auto ledger_read = l.entry(cid);
  REQUIRE(ledger_read.input_tokens.value == u_d.input_tokens.value);
  REQUIRE(ledger_read.output_tokens.value == u_d.output_tokens.value);
  REQUIRE(ledger_read.cost_usd.value == u_d.cost_usd.value);
  REQUIRE(ledger_read.input_tokens.precision == Precision::exact);

  // ② 每个适用投影逐维度 == U_d
  const auto p = project(l, cid);
  REQUIRE(p.in.value == u_d.input_tokens.value);
  REQUIRE(p.out.value == u_d.output_tokens.value);
  REQUIRE(p.cost.value == u_d.cost_usd.value);

  // ③ 扣费提交次数 == 1
  REQUIRE(l.commit_count() == 1);

  // 「求和必错」守卫：对非零 U_d，投影求和 != 账本读数
  REQUIRE(u_d.input_tokens.value * 2 != ledger_read.input_tokens.value);
  REQUIRE(u_d.cost_usd.value * 2 != ledger_read.cost_usd.value);
}

TEST_CASE("AC-E2-5 不双写负向断言：不适用标 not_applicable；缺失 ⇒ 无条目",
          "[e2][ledger][single-ledger]") {
  RunLedger l("sess");
  const std::string cid = l.issue_call_id();
  LedgerUsage u;
  u.input_tokens = LedgerDim{10, Precision::exact};
  u.output_tokens = LedgerDim{4, Precision::exact};
  u.cost_usd = LedgerDim{0, Precision::not_applicable};  // TurnUsage.cost_usd 恒 0
  REQUIRE(l.submit(cid, u));
  const auto read = l.entry(cid);
  REQUIRE(read.cost_usd.precision == Precision::not_applicable);
  REQUIRE(read.input_tokens.precision == Precision::exact);

  // 按契约应存在却缺失 ⇒ 无条目（判 FAIL 的机判入口）
  REQUIRE_FALSE(l.has_entry("missing-call"));
  // 未签发的 call_id 提交被拒（不新增条目）
  REQUIRE_FALSE(l.submit("not-issued", u));
  REQUIRE(l.entry_count() == 1);
}

TEST_CASE("AC-E2-6 重复投递不二次扣费（读数与 commit_count 均不变）",
          "[e2][ledger][single-ledger]") {
  RunLedger l("sess");
  StubProvider provider;
  const LedgerUsage u = provider.recorded();
  const std::string cid = l.issue_call_id();
  REQUIRE(l.submit(cid, u));
  const int commits_before = l.commit_count();
  const auto before = l.entry(cid);

  // 同一 usage 经工具链再次投递（同 call_id）
  REQUIRE(l.submit(cid, u));
  REQUIRE(l.commit_count() == commits_before);
  const auto after = l.entry(cid);
  REQUIRE(after.input_tokens.value == before.input_tokens.value);
  REQUIRE(after.output_tokens.value == before.output_tokens.value);
  REQUIRE(after.cost_usd.value == before.cost_usd.value);
  REQUIRE(l.cost_micro() == u.cost_usd.value);
}

TEST_CASE("AC-E2-9/AC-E2-10 提交后 close 拒绝；estimated→exact 修订一次",
          "[e2][ledger][single-ledger]") {
  RunLedger l("sess");
  const std::string cid = l.issue_call_id();
  LedgerUsage est;
  est.input_tokens = LedgerDim{9, Precision::estimated};
  est.output_tokens = LedgerDim{3, Precision::estimated};
  est.cost_usd = LedgerDim{0, Precision::estimated};
  REQUIRE(l.submit(cid, est));

  LedgerUsage exact;
  exact.input_tokens = LedgerDim{11, Precision::exact};
  exact.output_tokens = LedgerDim{5, Precision::exact};
  exact.cost_usd = LedgerDim{100000, Precision::exact};
  REQUIRE(l.refine(cid, exact));          // 修订一次
  REQUIRE_FALSE(l.refine(cid, exact));    // 第二次拒绝
  REQUIRE(l.commit_count() == 1);         // 修订不增加 commit_count

  l.close();
  REQUIRE(l.closed());
  REQUIRE_FALSE(l.submit(l.issue_call_id(), exact));
}
