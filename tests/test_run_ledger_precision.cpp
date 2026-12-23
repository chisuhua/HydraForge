// tests/test_run_ledger_precision.cpp
// ADR-0096 D4 / AC-E2-7：四态精度（exact / estimated / unavailable / not_applicable）。
#include <catch_amalgamated.hpp>

#include <cstdint>

#include "common/runtime/run_ledger.h"

using namespace agenticdsl;

TEST_CASE("AC-E2-7 四态精度：exact 行", "[e2][ledger][precision]") {
  RunLedger l("s");
  const std::string cid = l.issue_call_id();
  LedgerUsage u;
  u.input_tokens = LedgerDim{12, Precision::exact};
  u.output_tokens = LedgerDim{3, Precision::exact};
  u.cost_usd = LedgerDim{42, Precision::exact};
  REQUIRE(l.submit(cid, u));
  const auto r = l.entry(cid);
  REQUIRE(r.input_tokens.precision == Precision::exact);
  REQUIRE(r.input_tokens.value == 12);
}

TEST_CASE("AC-E2-7 四态精度：estimated 行（不与精确值混算）", "[e2][ledger][precision]") {
  RunLedger l("s");
  const std::string cid = l.issue_call_id();
  LedgerUsage u;
  u.input_tokens = LedgerDim{9, Precision::estimated};
  u.output_tokens = LedgerDim{3, Precision::estimated};
  u.cost_usd = LedgerDim{0, Precision::not_applicable};
  REQUIRE(l.submit(cid, u));
  REQUIRE(l.entry(cid).input_tokens.precision == Precision::estimated);

  // 另一个 exact 条目 → total 精度降为 estimated（不冒充 exact）
  const std::string cid2 = l.issue_call_id();
  LedgerUsage u2;
  u2.input_tokens = LedgerDim{1, Precision::exact};
  u2.output_tokens = LedgerDim{1, Precision::exact};
  u2.cost_usd = LedgerDim{0, Precision::not_applicable};
  REQUIRE(l.submit(cid2, u2));
  REQUIRE(l.total().input_tokens.precision == Precision::estimated);
}

TEST_CASE("AC-E2-7 四态精度：unavailable 行（断言枚举，不是数值 == 0）",
          "[e2][ledger][precision]") {
  RunLedger l("s");
  const std::string cid = l.issue_call_id();
  LedgerUsage u;  // 默认全 unavailable
  REQUIRE(l.submit(cid, u));
  const auto r = l.entry(cid);
  REQUIRE(r.input_tokens.precision == Precision::unavailable);
  REQUIRE(r.output_tokens.precision == Precision::unavailable);
  REQUIRE(r.cost_usd.precision == Precision::unavailable);
  // 不用 0 伪装精确值：不是 exact
  REQUIRE(r.input_tokens.precision != Precision::exact);
}

TEST_CASE("AC-E2-7 四态精度：not_applicable 行", "[e2][ledger][precision]") {
  RunLedger l("s");
  const std::string cid = l.issue_call_id();
  LedgerUsage u;
  u.input_tokens = LedgerDim{5, Precision::exact};
  u.output_tokens = LedgerDim{2, Precision::exact};
  u.cost_usd = LedgerDim{0, Precision::not_applicable};  // TurnUsage.cost_usd 恒 0
  REQUIRE(l.submit(cid, u));
  REQUIRE(l.entry(cid).cost_usd.precision == Precision::not_applicable);
  REQUIRE(l.cost_micro() == 0);  // not_applicable 不计入 cost 总额
}
