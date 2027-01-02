// tests/test_run_ledger_usd_cost_wiring.cpp
// ADR-0096 D4/H3（run-ledger-usd-cost-wiring）：USD 经 TurnUsage → RunLedger（唯一权威源）
// + max_cost_usd 准入 + 精度/取整 + add_dim 顺序无关 + 不双计。
#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include "agent_harness.h"
#include "common/runtime/run_ledger.h"
#include "common/tools/registry.h"
#include "modules/budget/budget_controller.h"

#include <memory>
#include <string>

using namespace agenticdsl;
using hydraforge::pdk::AgentHarness;
using hydraforge::pdk::HarnessConfig;

namespace {

struct UsageProvider : public ITurnProvider {
  TurnResponse resp;
  int calls = 0;
  TurnResponse generate(const TurnRequest&, std::stop_token) override {
    ++calls;
    return resp;
  }
};

}  // namespace

TEST_CASE("H3: non-zero USD enters ledger and projects (known price => exact)", "[ledger][usd][h3]") {
  auto provider = std::make_shared<UsageProvider>();
  provider->resp.ok = true;
  provider->resp.text = "ok";
  provider->resp.usage.prompt_tokens = 10;
  provider->resp.usage.completion_tokens = 5;
  provider->resp.usage.cost_usd = 0.0015; // 1500 micro-USD
  provider->resp.usage.cost_known = true;

  ToolRegistry registry;
  auto bus = std::make_shared<InMemoryBus>();
  AgentHarness harness(registry, bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg; cfg.max_turns = 4; cfg.supports_native_tool_calls = false;
  harness.set_config(cfg); harness.set_model_capabilities(false);

  auto ledger = std::make_shared<RunLedger>("sess-usd");
  RunLimits limits; limits.max_llm_calls = 10; limits.max_cost_usd_micro = 2000000;
  ledger->set_run_limits(limits);

  const auto out = harness.run("hi", {}, "sess-usd", std::stop_token{}, nullptr, ledger);
  REQUIRE(out.ok);
  REQUIRE(ledger->commit_count() == 1);
  REQUIRE(ledger->cost_micro() == 1500);
  const auto e = ledger->entry(ledger->call_ids()[0]);
  REQUIRE(e.cost_usd.value == 1500);
  REQUIRE(e.cost_usd.precision == Precision::exact);
  REQUIRE(out.cost_usd == Catch::Approx(0.0015));
}

TEST_CASE("H3: max_cost_usd admit rejects with scope=run kind=max_cost_usd", "[ledger][usd][h3]") {
  auto provider = std::make_shared<UsageProvider>();
  provider->resp.ok = true;
  provider->resp.text = "ok";
  provider->resp.usage.prompt_tokens = 10;
  provider->resp.usage.completion_tokens = 5;
  provider->resp.usage.cost_usd = 0.002; // 2000 micro
  provider->resp.usage.cost_known = true;

  ToolRegistry registry;
  auto bus = std::make_shared<InMemoryBus>();
  AgentHarness harness(registry, bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg; cfg.max_turns = 4; cfg.supports_native_tool_calls = false;
  harness.set_config(cfg); harness.set_model_capabilities(false);

  auto ledger = std::make_shared<RunLedger>("sess-usd-limit");
  RunLimits limits; limits.max_llm_calls = 10; limits.max_cost_usd_micro = 1500; // below 2000
  ledger->set_run_limits(limits);

  // 第 1 次：admit 通过（尚未花费），submit 后 cost_micro=2000
  const auto out1 = harness.run("hi", {}, "sess-usd-limit", std::stop_token{}, nullptr, ledger);
  REQUIRE(out1.ok);
  REQUIRE(ledger->cost_micro() == 2000);

  // 第 2 次：admit 应因成本拒绝（累计 2000 >= 1500）
  const auto out2 = harness.run("hi2", {}, "sess-usd-limit", std::stop_token{}, nullptr, ledger);
  REQUIRE_FALSE(out2.ok);
  REQUIRE(out2.error_code == "BudgetExhausted");
  REQUIRE(out2.constraint_scope == "run");
  REQUIRE(out2.constraint_kind == "max_cost_usd");
  REQUIRE(provider->calls == 1); // 第 2 次未调用 provider
}

TEST_CASE("H3: cost precision — known/unknown/default-zero", "[ledger][usd][h3]") {
  auto mk = [&](double cost, bool known, const std::string& sid) {
    auto provider = std::make_shared<UsageProvider>();
    provider->resp.ok = true; provider->resp.text = "ok";
    provider->resp.usage.prompt_tokens = 1; provider->resp.usage.completion_tokens = 1;
    provider->resp.usage.cost_usd = cost; provider->resp.usage.cost_known = known;
    ToolRegistry registry; auto bus = std::make_shared<InMemoryBus>();
    AgentHarness harness(registry, bus.get()); harness.set_provider(provider);
    HarnessConfig cfg; cfg.max_turns = 2; cfg.supports_native_tool_calls = false;
    harness.set_config(cfg); harness.set_model_capabilities(false);
    auto ledger = std::make_shared<RunLedger>(sid);
    REQUIRE(harness.run("hi", {}, sid, std::stop_token{}, nullptr, ledger).ok);
    return ledger->entry(ledger->call_ids()[0]).cost_usd;
  };

  // 命中价目表（known, >0）=> exact
  auto exact = mk(0.001, true, "s-exact");
  REQUIRE(exact.precision == Precision::exact);
  REQUIRE(exact.value == 1000);

  // 未命中（默认价，unknown, >0）=> estimated（不得 exact）
  auto est = mk(0.001, false, "s-est");
  REQUIRE(est.precision == Precision::estimated);
  REQUIRE(est.value == 1000);

  // 本地/0 价（cost_usd==0）=> not_applicable
  auto na = mk(0.0, true, "s-zero");
  REQUIRE(na.precision == Precision::not_applicable);
  REQUIRE(na.value == 0);

  // 无信息（cost_usd==0, unknown）=> not_applicable
  auto na2 = mk(0.0, false, "s-none");
  REQUIRE(na2.precision == Precision::not_applicable);
}

TEST_CASE("H3: tiny cost rounds to 0 micro must not be exact", "[ledger][usd][h3]") {
  auto provider = std::make_shared<UsageProvider>();
  provider->resp.ok = true; provider->resp.text = "ok";
  provider->resp.usage.prompt_tokens = 1; provider->resp.usage.completion_tokens = 1;
  provider->resp.usage.cost_usd = 0.0000001; // 0.1 micro => rounds to 0
  provider->resp.usage.cost_known = true;
  ToolRegistry registry; auto bus = std::make_shared<InMemoryBus>();
  AgentHarness harness(registry, bus.get()); harness.set_provider(provider);
  HarnessConfig cfg; cfg.max_turns = 2; cfg.supports_native_tool_calls = false;
  harness.set_config(cfg); harness.set_model_capabilities(false);
  auto ledger = std::make_shared<RunLedger>("s-tiny");
  REQUIRE(harness.run("hi", {}, "s-tiny", std::stop_token{}, nullptr, ledger).ok);
  const auto c = ledger->entry(ledger->call_ids()[0]).cost_usd;
  REQUIRE(c.value == 0);
  REQUIRE(c.precision != Precision::exact); // 不得 {0, exact}
  REQUIRE(c.precision == Precision::estimated);
}

TEST_CASE("H3: add_dim order-independent for mixed precision", "[ledger][usd][h3]") {
  // exact + not_applicable（任一顺序）=> exact
  RunLedger a("a");
  a.set_run_limits({-1,-1,-1,-1,-1});
  (void)a.issue_call_id(); // c1
  (void)a.issue_call_id(); // c2
  // manually via submit: build two entries by submitting as two different calls
  RunLedger l1("l1");
  const auto id1 = l1.issue_call_id();
  const auto id2 = l1.issue_call_id();
  LedgerUsage u_exact; u_exact.input_tokens={1,Precision::exact}; u_exact.output_tokens={1,Precision::exact}; u_exact.cost_usd={100,Precision::exact};
  LedgerUsage u_na;    u_na.input_tokens={1,Precision::exact};    u_na.output_tokens={1,Precision::exact};    u_na.cost_usd={0,Precision::not_applicable};
  REQUIRE(l1.submit(id1, u_exact));
  REQUIRE(l1.submit(id2, u_na));
  auto t1 = l1.total();
  REQUIRE(t1.cost_usd.value == 100);
  REQUIRE(t1.cost_usd.precision == Precision::exact);

  // 反向顺序
  RunLedger l2("l2");
  const auto j1 = l2.issue_call_id();
  const auto j2 = l2.issue_call_id();
  REQUIRE(l2.submit(j1, u_na));
  REQUIRE(l2.submit(j2, u_exact));
  auto t2 = l2.total();
  REQUIRE(t2.cost_usd.value == 100);
  REQUIRE(t2.cost_usd.precision == Precision::exact);

  // estimated + exact => estimated（值为和）
  RunLedger l3("l3");
  const auto k1 = l3.issue_call_id();
  const auto k2 = l3.issue_call_id();
  LedgerUsage u_est; u_est.input_tokens={1,Precision::exact}; u_est.output_tokens={1,Precision::exact}; u_est.cost_usd={50,Precision::estimated};
  REQUIRE(l3.submit(k1, u_est));
  REQUIRE(l3.submit(k2, u_exact));
  auto t3 = l3.total();
  REQUIRE(t3.cost_usd.value == 150);
  REQUIRE(t3.cost_usd.precision == Precision::estimated);
}

TEST_CASE("H2: unbound record_llm_call submits to ledger; bound call does not double-submit", "[ledger][h2]") {
  auto ledger = std::make_shared<RunLedger>("sess-h2");
  agenticdsl::BudgetController bc;
  bc.set_run_ledger(ledger);

  // 未绑定（非 harness-submit 调用，如 overflow 摘要）⇒ 直接入账本
  bc.record_llm_call(100, "gpt-4o-mini");
  REQUIRE(ledger->entry_count() == 1);
  REQUIRE(bc.projected_tokens_consumed() == 100);
  REQUIRE(bc.cost_tracker().tokens_consumed.load() == 0);

  // 绑定（harness 将自行 submit）⇒ record_llm_call 不入账
  const std::string cid = ledger->issue_call_id();
  (void)ledger->admit("llm_call");
  bc.bind_pending_ledger_call_id(cid);
  bc.record_llm_call(50, "gpt-4o-mini"); // decorator 触发，但应 no-op
  bc.clear_pending_ledger_call_id();
  REQUIRE(ledger->entry_count() == 1); // 仍 1（未被 record_llm_call 提交）

  // harness 随后 submit
  LedgerUsage u;
  u.input_tokens = {20, Precision::exact};
  u.output_tokens = {30, Precision::exact};
  u.cost_usd = {0, Precision::not_applicable};
  REQUIRE(ledger->submit(cid, u));
  REQUIRE(ledger->entry_count() == 2);
  REQUIRE(bc.projected_tokens_consumed() == 150); // 100(非绑定) + 50(harness提交)
  REQUIRE(bc.cost_tracker().tokens_consumed.load() == 0);
}
