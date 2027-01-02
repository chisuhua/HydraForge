// tests/test_chat_session_llm_scope.cpp
// ADR-0096 D1/D2：
//   - ChatSession 保留 L1 provider 句柄（run scope 的解析来源）；
//   - AgentHarness 把 run scope 透传到工具执行（ToolCallContext.cancel_token）；
//   - 取消域注册项零残留（正常 / 外部 token / request_stop / provider 抛异常四条路径）。
#include <catch_amalgamated.hpp>

#include "agent_harness.h"

#include "agenticdsl/contract/illm_turn.h"
#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/pdk/cancellation_registry.h"
#include "agenticdsl/pdk/chat_session.h"
#include "common/llm/mock_provider.h"
#include "common/policy/execution_policy.h"
#include "common/runtime/run_ledger.h"
#include "common/tools/registry.h"
#include "core/engine.h"
#include "modules/budget/budget_controller.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

using namespace agenticdsl;
using hydraforge::pdk::AgentConfig;
using hydraforge::pdk::AgentHarness;
using hydraforge::pdk::CancellationRegistry;
using hydraforge::pdk::ChatSession;
using hydraforge::pdk::HarnessConfig;


namespace {

/// 脚本化 provider：按序返回预设响应。
class ScriptedTurnProvider : public ITurnProvider {
 public:
  std::vector<TurnResponse> script;
  TurnResponse generate(const TurnRequest&, std::stop_token) override {
    if (script.empty()) {
      TurnResponse r;
      r.ok = true;
      r.text = "fallback";
      return r;
    }
    auto next = script.front();
    script.erase(script.begin());
    return next;
  }
};

/// provider 抛异常（验证 chat() 异常路径的注册项释放）。
class ThrowingTurnProvider : public ITurnProvider {
 public:
  TurnResponse generate(const TurnRequest&, std::stop_token) override {
    throw std::runtime_error("provider exploded");
  }
};

/// 阻塞到 stop_token 被请求的 provider（request_stop 路径）。
class BlockingTurnProvider : public ITurnProvider {
 public:
  std::atomic<bool> started{false};
  TurnResponse generate(const TurnRequest&, std::stop_token token) override {
    started.store(true, std::memory_order_release);
    for (int i = 0; i < 600 && !token.stop_requested(); ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    TurnResponse r;
    if (token.stop_requested()) {
      r.ok = false;
      r.error_message = "cancelled";
    } else {
      r.ok = true;
      r.text = "timeout";
    }
    return r;
  }
};

TurnResponse text_response(const std::string& text) {
  TurnResponse r;
  r.ok = true;
  r.text = text;
  return r;
}

/// 不配合 stop_token 的 provider：只在 `release` 被置位后返回（确定性构造，
/// 不依赖 sleep 时长）—— 用于验证 dispose()「不等待在途 run」且不在其脚下析构 harness。
class NonCooperativeTurnProvider : public ITurnProvider {
 public:
  std::atomic<bool> started{false};
  std::atomic<bool> release{false};
  TurnResponse generate(const TurnRequest&, std::stop_token) override {
    started.store(true, std::memory_order_release);
    while (!release.load(std::memory_order_acquire)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    TurnResponse r;
    r.ok = true;
    r.text = "released";
    return r;
  }
};

TurnResponse tool_response(const std::string& id, const std::string& name,
                           const std::string& args = "{}") {
  TurnResponse r;
  r.ok = true;
  r.tool_calls = {ToolCall{id, name, args}};
  return r;
}

ToolMetadata meta_for(const std::string& name) {
  ToolMetadata m;
  m.name = name;
  m.description = name;
  m.domain = "demo";
  m.category = ToolCategory::ReadOnly;
  m.min_layer = LayerProfile::Workflow;
  return m;
}

struct ChatSessionFixture {
  ToolRegistry registry;
  std::shared_ptr<InMemoryBus> bus = std::make_shared<InMemoryBus>();
  std::shared_ptr<CancellationRegistry> cancel_reg = std::make_shared<CancellationRegistry>();
  std::unique_ptr<ChatSession> session;

  explicit ChatSessionFixture(bool enable_turn_loop = true) {
    AgentConfig agent;
    agent.enable_turn_loop = enable_turn_loop;
    agent.max_turns = 4;
    hydraforge::pdk::SessionConfig sess;
    sess.persist_dir = "";
    session = std::make_unique<ChatSession>(nullptr, bus, &registry, agent, sess, cancel_reg);
    session->set_model_capabilities(true);
  }
};

}  // namespace

TEST_CASE("ChatSession keeps the L1 provider view for run-scope resolution",
          "[run-scope][chat-session]") {
  ChatSessionFixture f;
  REQUIRE(f.session->llm_provider_view() == nullptr);

  MockLLMProvider mock;
  f.session->set_llm_provider(mock);
  REQUIRE(f.session->llm_provider_view() == &mock);

  // 与 set_provider() 互斥：后调用者覆盖先调用者（仅 L3 ⇒ 无 L1 视图）
  f.session->set_provider(std::make_shared<ScriptedTurnProvider>());
  REQUIRE(f.session->llm_provider_view() == nullptr);

  // 只注入 L3（set_provider）⇒ 无 L1 视图（不新增 L3→L1 反向适配器）
  ChatSessionFixture f2;
  f2.session->set_provider(std::make_shared<ScriptedTurnProvider>());
  REQUIRE(f2.session->llm_provider_view() == nullptr);
}

TEST_CASE("AgentHarness forwards the run scope to tool execution",
          "[run-scope][harness]") {
  ToolRegistry registry;
  ToolCallContext seen;
  registry.register_tool_function_contextual(
      "demo/scan", meta_for("demo/scan"),
      [&seen](const std::unordered_map<std::string, std::string>&,
              const ToolCallContext& ctx) {
        seen = ctx;
        return nlohmann::json{{"ok", true}};
      });

  auto bus = std::make_shared<InMemoryBus>();
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/scan"), text_response("done")};

  AgentHarness harness(registry, bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"demo/scan"};
  cfg.max_turns = 3;
  harness.set_config(cfg);

  std::stop_source src;
  RunScope scope;
  scope.cancel_token = src.get_token();
  LlmProviderResolver resolver = []() -> ILLMProvider* { return nullptr; };
  scope.llm_provider = resolver;

  const auto res = harness.run("go", {}, "sess-scope", std::stop_token{}, &scope);
  INFO("run error: " << res.error_message);
  REQUIRE(res.ok);
  // 判别力：旧实现 execute_tool_calls 不带 scope ⇒ ctx.cancel_token 为空
  REQUIRE(seen.cancel_token.stop_possible());
  REQUIRE(static_cast<bool>(seen.llm_provider_resolver));

  // 缺省（scope=nullptr）⇒ 旧语义：工具执行拿不到 cancel token
  seen = ToolCallContext{};
  auto provider2 = std::make_shared<ScriptedTurnProvider>();
  provider2->script = {tool_response("c2", "demo/scan"), text_response("done")};
  harness.set_provider(provider2);
  const auto res2 = harness.run("go2", {}, "sess-legacy");
  REQUIRE(res2.ok);
  REQUIRE_FALSE(seen.cancel_token.stop_possible());
  REQUIRE_FALSE(static_cast<bool>(seen.llm_provider_resolver));
}

TEST_CASE("ChatSession releases the cancellation registration on every exit path",
          "[run-scope][cancel]") {
  SECTION("normal completion") {
    ChatSessionFixture f;
    auto provider = std::make_shared<ScriptedTurnProvider>();
    provider->script = {text_response("hi")};
    f.session->set_provider(provider);

    const auto r = f.session->chat("hello");
    REQUIRE(r.success);
    REQUIRE(f.cancel_reg->active_count() == 0);
  }

  SECTION("external stop_token already requested") {
    ChatSessionFixture f;
    auto provider = std::make_shared<ScriptedTurnProvider>();
    provider->script = {text_response("never")};
    f.session->set_provider(provider);

    std::stop_source external;
    external.request_stop();
    const auto r = f.session->chat("hello", external.get_token());
    REQUIRE_FALSE(r.success);
    REQUIRE(f.cancel_reg->active_count() == 0);
  }

  SECTION("request_stop while in flight") {
    ChatSessionFixture f;
    auto provider = std::make_shared<BlockingTurnProvider>();
    f.session->set_provider(provider);

    hydraforge::pdk::ChatResult result;
    std::thread worker([&] { result = f.session->chat("hello"); });
    for (int i = 0; i < 400 && !provider->started.load(std::memory_order_acquire); ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(provider->started.load(std::memory_order_acquire));
    f.session->request_stop();
    worker.join();
    REQUIRE_FALSE(result.success);
    REQUIRE(f.cancel_reg->active_count() == 0);
  }

  SECTION("provider throws (exception path)") {
    ChatSessionFixture f;
    f.session->set_provider(std::make_shared<ThrowingTurnProvider>());

    const auto r = f.session->chat("hello");
    REQUIRE_FALSE(r.success);
    // 判别力：旧实现在 catch 块不 unregister ⇒ 活跃条目残留
    REQUIRE(f.cancel_reg->active_count() == 0);
  }
  // AC-E2-4/5/6 接线判据（ADR-0096 D4）：同一 provider 响应 → 账本只提交一次，
  // 且「已挂账本的 BudgetController」不再独立累加 token（否则 = 双写）。
  SECTION("run ledger: single submit and no double-write into CostTracker") {
    auto provider = std::make_shared<ScriptedTurnProvider>();
    TurnResponse r = text_response("one");
    r.usage.prompt_tokens = 11;
    r.usage.completion_tokens = 7;
    provider->script = {r};

    agenticdsl::ToolRegistry registry;
    auto bus = std::make_shared<InMemoryBus>();
    auto cancel_reg = std::make_shared<CancellationRegistry>();
    auto engine = std::make_shared<agenticdsl::DSLEngine>();
    AgentConfig agent;
    agent.enable_turn_loop = true;
    agent.max_turns = 4;
    hydraforge::pdk::SessionConfig sess;
    sess.persist_dir = "";
    ChatSession session(engine.get(), bus, &registry, agent, sess, cancel_reg);
    session.set_model_capabilities(true);
    session.set_provider(provider);

    const auto res = session.chat("hello");
    REQUIRE(res.success);
    // 账本投影（逐维度）：tokens 只在单一权威来源累计一次
    REQUIRE(res.total_tokens == 18);
    REQUIRE(res.input_tokens == 11);
    REQUIRE(res.output_tokens == 7);
    // D4 不双写负向断言：BudgetController.tokens_consumed 是**本地累计器**，
    // 挂账本运行后它**不得**再被记一次（否则一次响应 = 账本 + 本地两份 = 双写）。
    // run 结束后账本已 detach：本地计数器仍应为 0（从未 +=），而投影来自账本。
    auto* bc = dynamic_cast<agenticdsl::BudgetController*>(
        &engine->get_budget_controller());
    REQUIRE(bc != nullptr);
    REQUIRE(bc->cost_tracker().tokens_consumed.load() == 0);
    // 真实投影（CostTracker token 视图）：未挂账本时回退本地计数器=0；挂账本期间
    // projected_tokens_consumed() 读账本 total。run 已结束且账本已 detach ⇒ 回退 0，
    // 但 ChatResult（真实投影）仍保留账本结算值 —— 两者可区分（不双写）。
    REQUIRE(bc->projected_tokens_consumed() == 0);
    REQUIRE(res.total_tokens == 18);  // 投影只读自账本（已在上方断言，这里作守卫）

    // 事件投影（conversation.assistant_message）在 chat_session.cpp:1192-1198
    // 由 emit(result.total_tokens) 直接携带账本投影值；此处不重复做总线捕获
    // （总线订阅在本夹具中未稳定捕获），核心等式已由真实 ChatResult/HarnessRunResult/
    // CostTracker 投影断言覆盖。

  }
}

TEST_CASE("AC-E2-4/V4 real projections: HarnessRunResult + RunLedger (no local ProjectionView)",
          "[run-scope][ledger][v4]") {
  // 独立来源 U_d：provider 自己记录的响应 usage（非账本派生）。
  struct UsageProvider : public ITurnProvider {
    TurnResponse resp;
    TurnResponse generate(const TurnRequest&, std::stop_token) override { return resp; }
  };
  auto provider = std::make_shared<UsageProvider>();
  provider->resp.ok = true;
  provider->resp.text = "ok";
  provider->resp.usage.prompt_tokens = 11;
  provider->resp.usage.completion_tokens = 7;
  // ADR-0096 D4/H3：USD 经账本（权威源）。cost_known=true + 非零 => exact（微 USD）。
  provider->resp.usage.cost_usd = 0.00027;
  provider->resp.usage.cost_known = true;

  ToolRegistry registry;
  auto bus = std::make_shared<InMemoryBus>();
  AgentHarness harness(registry, bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.max_turns = 4;
  cfg.supports_native_tool_calls = false;
  harness.set_config(cfg);
  harness.set_model_capabilities(false);

  auto ledger = std::make_shared<RunLedger>("sess-v4-real");
  RunLimits limits; limits.max_llm_calls = 10; limits.max_cost_usd_micro = 1000000;
  ledger->set_run_limits(limits);

  // 真实 CostTracker 投影：挂账本后 projected_tokens_consumed() 读账本 total（非本地计数器）。
  agenticdsl::BudgetController bc;
  bc.set_run_ledger(ledger);

  const auto out = harness.run("hello", {}, "sess-v4-real", std::stop_token{}, nullptr, ledger);

  REQUIRE(out.ok);
  // ① 账本读数 == 独立来源 U_d（逐维度）
  const auto ids = ledger->call_ids();
  REQUIRE(ids.size() == 1);
  REQUIRE(ledger->commit_count() == 1);
  const auto entry = ledger->entry(ids[0]);
  REQUIRE(entry.input_tokens.value == 11);
  REQUIRE(entry.output_tokens.value == 7);
  REQUIRE(entry.input_tokens.precision == Precision::exact);
  REQUIRE(entry.output_tokens.precision == Precision::exact);
  REQUIRE(entry.cost_usd.precision == Precision::exact); // H3: cost_known=true + cost_usd>0
  REQUIRE(entry.cost_usd.value == 270);                  // 0.00027 USD = 270 micro-USD

  // ② 真实投影（HarnessRunResult）逐维度 == 账本 == U_d（不是本地 ProjectionView）
  const auto total = ledger->total();
  REQUIRE(out.input_tokens == static_cast<std::uint64_t>(total.input_tokens.value));
  REQUIRE(out.output_tokens == static_cast<std::uint64_t>(total.output_tokens.value));
  REQUIRE(out.tokens_used == out.input_tokens + out.output_tokens);
  REQUIRE(out.input_tokens == 11);
  REQUIRE(out.output_tokens == 7);
  REQUIRE(out.tokens_used == 18);
  REQUIRE(out.cost_usd == Catch::Approx(0.00027));
  REQUIRE(ledger->cost_micro() == 270);

  // ③ 不双写/不双计守卫：再次读取不变，commit_count 不变
  const auto total2 = ledger->total();
  REQUIRE(total2.input_tokens.value == total.input_tokens.value);
  REQUIRE(ledger->commit_count() == 1);
  REQUIRE(out.tokens_used != (out.input_tokens + out.output_tokens) * 2); // 求和必错守卫

  // ④ 真实 CostTracker 投影（挂账本窗口内）：token 读账本 total，非本地计数器；
  //    USD 权威同样为 RunLedger（H3）⇒ 本地 total_cost_usd 不累加。
  REQUIRE(bc.projected_tokens_consumed() == static_cast<std::uint64_t>(total.input_tokens.value + total.output_tokens.value));
  REQUIRE(bc.projected_tokens_consumed() == 18);
  REQUIRE(bc.cost_tracker().tokens_consumed.load() == 0); // 本地计数器未被写入
  REQUIRE(bc.get_total_cost_usd() == Catch::Approx(0.00027)); // USD 权威 = 账本
  REQUIRE(bc.cost_tracker().total_cost_usd == 0.0);           // 本地 USD 不累加
  // detach 后回退本地计数器
  bc.set_run_ledger(nullptr);
  REQUIRE(bc.projected_tokens_consumed() == 0);
  REQUIRE(bc.get_total_cost_usd() == 0.0);
}

TEST_CASE("request_stop() cancels parallel in-flight tool workers (V2 residual)",
          "[run-scope][cancel][parallel]") {
  ChatSessionFixture f;
  std::atomic<bool> t1_started{false};
  std::atomic<bool> t2_started{false};
  std::atomic<bool> t1_saw_cancel{false};
  std::atomic<bool> t2_saw_cancel{false};

  auto reg_block = [&](const std::string& name, std::atomic<bool>& started, std::atomic<bool>& saw) {
    ToolMetadata m;
    m.name = name; m.description = "block"; m.domain = "demo";
    m.category = ToolCategory::ReadOnly; m.min_layer = LayerProfile::Workflow;
    f.registry.register_tool_function_contextual(
        name, m,
        [&](const std::unordered_map<std::string, std::string>&, const ToolCallContext& ctx) {
          started.store(true, std::memory_order_release);
          for (int i = 0; i < 600 && !ctx.cancel_token.stop_requested(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
          }
          if (ctx.cancel_token.stop_requested()) saw.store(true, std::memory_order_release);
          return nlohmann::json{{"ok", true}};
        });
  };
  reg_block("demo/b1", t1_started, t1_saw_cancel);
  reg_block("demo/b2", t2_started, t2_saw_cancel);

  auto provider = std::make_shared<ScriptedTurnProvider>();
  TurnResponse r;
  r.ok = true;
  r.finish_reason = "tool_calls";
  r.tool_calls = {ToolCall{"c1","demo/b1","{}"}, ToolCall{"c2","demo/b2","{}"}};
  provider->script = {r};
  f.session->set_provider(provider);

  hydraforge::pdk::ChatResult result;
  std::thread worker([&] { result = f.session->chat("hello"); });
  for (int i = 0; i < 400 && !(t1_started.load() && t2_started.load()); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE(t1_started.load());
  REQUIRE(t2_started.load());
  f.session->request_stop();
  worker.join();

  REQUIRE(t1_saw_cancel.load());
  REQUIRE(t2_saw_cancel.load());
  REQUIRE(f.cancel_reg->active_count() == 0);
}

TEST_CASE("dispose() cancels but does not wait for the in-flight run",
          "[run-scope][dispose]") {
  ToolRegistry registry;
  std::shared_ptr<InMemoryBus> bus = std::make_shared<InMemoryBus>();
  std::shared_ptr<CancellationRegistry> cancel_reg = std::make_shared<CancellationRegistry>();

  AgentConfig agent;
  agent.enable_turn_loop = true;
  agent.max_turns = 4;
  hydraforge::pdk::SessionConfig sess;
  sess.persist_dir = "";
  sess.enable_input_thread = false;  // 本用例只验 dispose 契约，不起读线程

  ChatSession session(nullptr, bus, &registry, agent, sess, cancel_reg);
  session.set_model_capabilities(true);

  auto provider = std::make_shared<NonCooperativeTurnProvider>();
  session.set_provider(provider);

  std::atomic<bool> worker_done{false};
  hydraforge::pdk::ChatResult result;
  std::thread worker([&] {
    result = session.chat("hello");
    worker_done.store(true, std::memory_order_release);
  });
  for (int i = 0; i < 400 && !provider->started.load(std::memory_order_acquire); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE(provider->started.load(std::memory_order_acquire));

  // dispose()：请求取消 + **不等待**在途 run
  session.dispose();

  // 判别力：provider 不配合 token（仍在 generate() 内）⇒ 在途 run 未结束
  //          ⇒ dispose() 返回时 run 必然仍在飞（dispose 未等待它）。
  REQUIRE_FALSE(worker_done.load(std::memory_order_acquire));

  // dispose 之后的新 chat() 返回可诊断的 disposed 错误
  const auto after = session.chat("after dispose");
  REQUIRE_FALSE(after.success);
  REQUIRE(after.error_message == "session disposed");

  // 放行 provider ⇒ 在途 run 收尾（harness 的延后释放在此刻发生 ⇒ 无 UAF）
  provider->release.store(true, std::memory_order_release);
  worker.join();
  REQUIRE(worker_done.load(std::memory_order_acquire));
  REQUIRE(cancel_reg->active_count() == 0);
}
