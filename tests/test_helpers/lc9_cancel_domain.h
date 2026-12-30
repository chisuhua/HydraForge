// tests/test_helpers/lc9_cancel_domain.h
// 功能描述：ADR-0095 V4 取消域证据的**跨树共享**夹具 + 断言体
//   —— 根 `tests/` 树与 `examples/pdk_chat_demo/tests/` 树共用同一套取消断言（防漂移）。
// ⚠ 本文件**不得**包含 TEST_CASE 定义（两树是两个独立 Catch2 二进制，同名用例会撞名）。
// ⚠ 阻塞等待一律用 condition_variable + std::stop_callback，**禁固定 sleep**。
// 设计依据：.rddf/improvements/loop-harness-cancel-domain-evidence.md（AC-V4-1..AC-V4-13）
//          + docs/adr/adr-0095-default-loop-path-convergence.md V4（取消 / `L-C9` 前置）
// 最后修改日期：2026-12-27
#pragma once

#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/pdk/cancellation_registry.h>
#include <agenticdsl/pdk/chat_session.h>
#include <common/tools/registry.h>
#include <core/engine.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace hydraforge::pdk::testing {

/// 阻塞型 provider：进入 generate() 即置 started；随后阻塞在 cv 上，由 std::stop_callback 唤醒；
/// 被取消时返回 ok=false（⇒ harness 走 cancelled 分支，agent_harness.cpp:657-668）。
class BlockingTurnProvider : public agenticdsl::ITurnProvider {
 public:
  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&,
                                    std::stop_token token) override {
    generate_calls.fetch_add(1);
    {
      std::lock_guard<std::mutex> lock(mu_);
      started_.store(true, std::memory_order_release);
    }
    started_cv_.notify_all();

    std::unique_lock<std::mutex> lock(mu_);
    // 取消回调只做「唤醒」；predicate 复核在 wait_for 内部完成 ⇒ 不丢唤醒、不轮询。
    std::stop_callback<std::function<void()>> wake(token,
                                               [this] { cancel_cv_.notify_all(); });
    cancel_cv_.wait_for(lock, std::chrono::seconds(30),
                        [&] { return token.stop_requested(); });

    agenticdsl::TurnResponse r;
    if (token.stop_requested()) {
      cancelled.store(true, std::memory_order_release);
      r.ok = false;
      r.error_message = "cancelled";
      r.finish_reason = "cancelled";
      return r;
    }
    // 未被取消 ⇒ 用例失败信号（调用方断言 cancelled == true 即可定位）
    r.ok = true;
    r.text = "unexpected-timeout";
    r.finish_reason = "stop";
    return r;
  }

  /// 等 provider 进入 generate()（有界等待）。
  /// 注册（register_source）早于 harness_->run ⇒ provider started 即意味着注册已完成
  /// ⇒ 此时 request_stop() 才不是 no-op（chat_session.cpp:699）。
  bool wait_started(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mu_);
    return started_cv_.wait_for(lock, timeout,
                                [&] { return started_.load(std::memory_order_acquire); });
  }

  std::atomic<int> generate_calls{0};
  std::atomic<bool> cancelled{false};

 private:
  std::mutex mu_;
  std::condition_variable started_cv_;
  std::condition_variable cancel_cv_;
  std::atomic<bool> started_{false};
};

/// 立即应答的 provider（正常路径用；不阻塞）
class ImmediateTurnProvider : public agenticdsl::ITurnProvider {
 public:
  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&, std::stop_token) override {
    generate_calls.fetch_add(1);
    agenticdsl::TurnResponse r;
    r.ok = true;
    r.text = "ok";
    r.finish_reason = "stop";
    return r;
  }
  std::atomic<int> generate_calls{0};
};

/// `loop/run` 计数 spy：legacy 路径若被误走则计数 > 0（⇒ 用例失败信号）。
struct LoopRunSpy {
  std::shared_ptr<std::atomic<int>> calls = std::make_shared<std::atomic<int>>(0);
  std::shared_ptr<std::atomic<int>> counter() const { return calls; }
};

enum class CancelTrigger { RequestStop, ExternalToken, Dispose };

/// 一次取消用例的可观测结果（纯数据；断言在 assert_cancel_case 里 ⇒ 跨树单源）
struct CancelObservations {
  hydraforge::pdk::ChatResult result;
  bool provider_cancelled = false;
  int provider_generate_calls = 0;
  int loop_run_calls = 0;
  std::size_t registry_baseline = 0;
  std::size_t registry_after = 0;
  int harness_run_error_events = 0;
  std::string harness_run_error_code;
  int harness_run_done_events = 0;
  int session_disconnected_events = 0;
  int session_disposed_events = 0;
};

namespace detail {

/// 装配「harness 路径 + 显式 registry + loop/run spy + 事件采集」的全套夹具
struct CancelFixture {
  std::shared_ptr<CancellationRegistry> registry = std::make_shared<CancellationRegistry>();
  std::shared_ptr<agenticdsl::InMemoryBus> bus = std::make_shared<agenticdsl::InMemoryBus>();
  std::unique_ptr<agenticdsl::ToolRegistry> tools;
  std::unique_ptr<agenticdsl::DSLEngine> engine;
  std::unique_ptr<ChatSession> session;
  std::shared_ptr<BlockingTurnProvider> provider;
  LoopRunSpy loop_run_spy;

  std::atomic<int> harness_run_error_events{0};
  std::atomic<int> harness_run_done_events{0};
  std::atomic<int> session_disconnected_events{0};
  std::atomic<int> session_disposed_events{0};
  mutable std::mutex error_code_mu;
  mutable std::string harness_run_error_code;

  CancelFixture() {
    tools = std::make_unique<agenticdsl::ToolRegistry>();
    // harness 每轮 build_tool_declarations(strict=true) ⇒ 白名单里的工具**必须已注册**
    // （否则 run 在 provider 调用前就因 "tool(s) not registered" 失败 ⇒ 取消路径不可观测）。
    {
      agenticdsl::ToolMetadata echo_meta{
          .name = "demo/echo",
          .description = "Echo the input back",
          .domain = "demo",
          .category = agenticdsl::ToolCategory::ReadOnly,
          .min_layer = agenticdsl::LayerProfile::Workflow,
          .approval = agenticdsl::ApprovalPolicy{}};
      echo_meta.input_schema = nlohmann::json{{"type", "object"},
                                             {"properties", {{"input", {{"type", "string"}}}}},
                                             {"required", nlohmann::json::array({"input"})}};
      tools->register_tool_function(
          "demo/echo", echo_meta,
          [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
            auto it = args.find("input");
            return nlohmann::json{{"echo", it == args.end() ? std::string() : it->second}};
          });
    }
    tools->register_tool_function(
        "loop/run",
        agenticdsl::ToolMetadata{.name = "loop/run",
                                 .description = "counting loop/run spy",
                                 .domain = "loop",
                                 .category = agenticdsl::ToolCategory::Execute,
                                 .min_layer = agenticdsl::LayerProfile::Workflow,
                                 .approval = agenticdsl::ApprovalPolicy{},
                                 .allowed_layers = {agenticdsl::LayerProfile::Workflow}},
        [this](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
          loop_run_spy.counter()->fetch_add(1);
          return nlohmann::json{{"ok", true},
                                {"response", "legacy loop response"},
                                {"steps", 1},
                                {"tokens_used", 7},
                                {"cost_usd", 0.0}};
        });

    engine = std::make_unique<agenticdsl::DSLEngine>(std::vector<agenticdsl::ParsedGraph>{});
    engine->set_interaction_bus(bus);

    AgentConfig agent_cfg;
    agent_cfg.provider = "mock";
    agent_cfg.enable_turn_loop = true;
    agent_cfg.tools = {"demo/echo"};
    SessionConfig session_cfg;
    session_cfg.persist_dir = "";

    // 第 6 参显式传 registry ⇒ 外部可观测 active_count()（否则 session 自持，句柄拿不到）
    session = std::make_unique<ChatSession>(engine.get(), bus, tools.get(), agent_cfg, session_cfg,
                                            registry);
    // ADR-0091 §二.7.4：装配期能力位（否则 harness run 启动即 fail-fast）
    session->set_model_capabilities(true);

    provider = std::make_shared<BlockingTurnProvider>();
    session->set_provider(provider);

    bus->subscribe("harness.run.error", [this](const agenticdsl::BusEvent& ev) {
      harness_run_error_events.fetch_add(1);
      std::lock_guard<std::mutex> lock(error_code_mu);
      harness_run_error_code = ev.payload.data.value("error_code", std::string{});
    });
    bus->subscribe("harness.run.done", [this](const agenticdsl::BusEvent&) {
      harness_run_done_events.fetch_add(1);
    });
    bus->subscribe("session.disconnected", [this](const agenticdsl::BusEvent&) {
      session_disconnected_events.fetch_add(1);
    });
    bus->subscribe("session.disposed", [this](const agenticdsl::BusEvent&) {
      session_disposed_events.fetch_add(1);
    });
  }

  void collect(CancelObservations& obs) const {
    obs.provider_generate_calls = provider->generate_calls.load();
    obs.provider_cancelled = provider->cancelled.load();
    obs.loop_run_calls = loop_run_spy.counter()->load();
    obs.registry_after = registry->active_count();
    obs.harness_run_error_events = harness_run_error_events.load();
    {
      std::lock_guard<std::mutex> lock(error_code_mu);
      obs.harness_run_error_code = harness_run_error_code;
    }
    obs.harness_run_done_events = harness_run_done_events.load();
    obs.session_disconnected_events = session_disconnected_events.load();
    obs.session_disposed_events = session_disposed_events.load();
  }
};

}  // namespace detail

/// 跑一条取消用例：装配 → 起 worker → 等 provider started → 触发取消 → join → 采集观测。
inline CancelObservations run_cancel_case(CancelTrigger trigger) {
  CancelObservations obs;
  detail::CancelFixture fx;
  obs.registry_baseline = fx.registry->active_count();

  std::stop_source external_stop;
  std::thread worker([&] {
    if (trigger == CancelTrigger::ExternalToken) {
      obs.result = fx.session->chat("hello", external_stop.get_token());
    } else {
      obs.result = fx.session->chat("hello");
    }
  });

  if (!fx.provider->wait_started(std::chrono::seconds(10))) {
    // provider 未启动 ⇒ 收尾并返回（断言会失败并给出定位）
    fx.session->request_stop();
    worker.join();
    fx.bus->wait_for_drain();
    fx.collect(obs);
    return obs;
  }

  switch (trigger) {
    case CancelTrigger::RequestStop:
      fx.session->request_stop();
      break;
    case CancelTrigger::ExternalToken:
      external_stop.request_stop();
      break;
    case CancelTrigger::Dispose:
      fx.session->dispose();
      // 幂等：第二次 dispose() 直接返回（disposed_.exchange），不得重复发事件
      fx.session->dispose();
      break;
  }

  worker.join();             // 所有断言都在 join 之后
  fx.bus->wait_for_drain();  // 事件计数前必须 drain

  fx.collect(obs);
  return obs;
}

/// 正常路径（不取消）：用于「注册项零残留」的正常段
inline CancelObservations run_no_cancel_case() {
  CancelObservations obs;
  detail::CancelFixture fx;
  // 正常路径不阻塞：换成立即应答的 provider（同一个 fixture 的其余装配保持一致）
  auto immediate = std::make_shared<ImmediateTurnProvider>();
  fx.session->set_provider(immediate);

  obs.registry_baseline = fx.registry->active_count();
  obs.result = fx.session->chat("hello");
  fx.bus->wait_for_drain();
  obs.provider_generate_calls = immediate->generate_calls.load();
  obs.registry_after = fx.registry->active_count();
  return obs;
}

/// 共享断言体（两树共用 ⇒ 不可能各自漂移）
inline void assert_cancel_case(const CancelObservations& obs, CancelTrigger trigger) {
  INFO("[AC-V4-3] provider generate 调用数 >= 1（证明进了 harness）");
  CHECK(obs.provider_generate_calls >= 1);
  INFO("[AC-V4-3] loop/run spy 调用数 == 0（未误落 legacy）");
  CHECK(obs.loop_run_calls == 0);

  INFO("[AC-V4-4] provider 侧观测到取消");
  CHECK(obs.provider_cancelled);
  INFO("[AC-V4-4] chat() 返回 success == false");
  CHECK_FALSE(obs.result.success);
  INFO("[AC-V4-4] stop_reason == cancelled");
  CHECK(obs.result.stop_reason == "cancelled");
  INFO("[AC-V4-4] error_message 含 cancelled");
  CHECK(obs.result.error_message.find("cancelled") != std::string::npos);
  INFO("[AC-V4-4] 总线 harness.run.error 的 error_code == Cancelled");
  CHECK(obs.harness_run_error_events == 1);
  CHECK(obs.harness_run_error_code == "Cancelled");
  INFO("[AC-V4-4] harness.run.done 计数 == 0（取消分支早退）");
  CHECK(obs.harness_run_done_events == 0);
  // ⚠ 反向护栏：取消分支不设 out.error_code（agent_harness.cpp 全文仅 :453 设过 BudgetExhausted）
  //   ⇒ result.error_code 必为空串，**不得**断言它非空。

  if (trigger == CancelTrigger::Dispose) {
    INFO("[AC-V4-6] dispose() 幂等：事件各 1 次");
    CHECK(obs.session_disconnected_events == 1);
    CHECK(obs.session_disposed_events == 1);
  } else {
    INFO("[AC-V4-6] 非 dispose 路径不得发 session.disposed");
    CHECK(obs.session_disposed_events == 0);
  }
}

/// 「注册项零残留」断言（正常段 + 取消段共用）
inline void assert_zero_residual(const CancelObservations& obs, bool expect_success) {
  INFO("[AC-V4-5] chat() 返回后 active_count() == 用例开始时基线");
  CHECK(obs.registry_after == obs.registry_baseline);
  if (expect_success) {
    INFO("[AC-V4-5] 正常段 success == true");
    CHECK(obs.result.success);
  }
}

// ===========================================================================
// ADR-0095 V4 · 「工具执行中停止 run」补证（切片 `loop-harness-tool-cancel-evidence`）
// ===========================================================================
//
// ⚠ 与上面的「provider 在途取消」用例**并列**的第二组断言 —— **不复用** `assert_cancel_case`：
//   该函数的 `provider_cancelled` 断言在「工具执行中取消」场景恒为 false（provider 未被取消，
//   被取消的是工具）⇒ 复用必假红；改旧断言体又会破跨树单源 ⇒ 故新增**并列**断言函数。
// ⚠ 旧 4 条 `TEST_CASE` 与旧断言函数体**逐字节不动**（跨树单源 + examples 侧薄壳不动）。
// ⚠ 本块**不含** `TEST_CASE` 定义（两树是两个独立 Catch2 二进制 ⇒ 同名用例会撞名 / ODR）。
//
// 取消链路（本切片锁定的证据链）：
//   `RunScope.cancel_token`（`pdk/chat_session/src/chat_session.cpp:830`）
//     → `AgentHarness::run` 的 `scope`（`:944`）
//     → `execute_tool_calls(..., scope->cancel_token, ...)`（`agent_harness.cpp:860`）
//     → `ToolCallContext.cancel_token`（`include/agenticdsl/tools/tool_call_executor.h:401,432`）
//     → 工具侧的 `std::stop_callback`（协作式：**不抢占**不配合的工具线程）。
//   工具批次返回后由**下一 turn 的取消检查点**停止 run
//   （`agent_harness.cpp:399-407`：`stop_reason="cancelled"` + `harness.run.error`(`Cancelled`)）。

namespace detail {

/// 阻塞型 contextual 工具的注册名（provider 第 1 轮的工具调用目标）。
inline constexpr const char* kBlockingToolName = "demo/block";

}  // namespace detail

/// 阻塞型 contextual 工具的共享状态（工具线程 ↔ 测试线程）。
///
/// ⚠ 全部等待走 `condition_variable` + 谓词（**禁固定等待轮询** ⇒ 不产生 flake）；
///   `wait_started` / `wait_cancel` 的超时**不得**判绿 —— 调用方把超时结果显式断言出去。
struct BlockingToolState {
  std::mutex mu;
  std::condition_variable cv;
  bool started = false;
  bool saw_cancel = false;
  bool stop_possible = false;
  bool stop_requested = false;

  void mark_started() {
    {
      std::lock_guard<std::mutex> lock(mu);
      started = true;
    }
    cv.notify_all();
  }

  void mark_cancel() {
    {
      std::lock_guard<std::mutex> lock(mu);
      saw_cancel = true;
    }
    cv.notify_all();
  }

  bool wait_started(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mu);
    return cv.wait_for(lock, timeout, [this] { return started; });
  }

  bool wait_cancel(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mu);
    return cv.wait_for(lock, timeout, [this] { return saw_cancel; });
  }
};

/// 工具轮 provider：第 1 次返回**工具调用**（⇒ harness 进入工具执行回路），
/// 第 2 次返回**哨兵**文本 —— 取消检查点若失效，harness 会进第 2 轮 ⇒ 哨兵被消费 ⇒ 用例必红。
class ToolCancelTurnProvider : public agenticdsl::ITurnProvider {
 public:
  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&,
                                    std::stop_token) override {
    const int call = generate_calls.fetch_add(1);
    agenticdsl::TurnResponse r;
    if (call == 0) {
      agenticdsl::ToolCall tc;
      tc.id = "tool_cancel_call_0";
      tc.name = detail::kBlockingToolName;
      tc.arguments = "{}";
      r.ok = true;
      r.tool_calls.push_back(tc);
      r.finish_reason = "tool_calls";
      return r;
    }
    // ⚠ 哨兵段：正常路径**不可达**（工具轮结束后由取消检查点早退）。
    r.ok = true;
    r.text = "SENTINEL_SECOND_TURN";
    r.finish_reason = "stop";
    return r;
  }

  std::atomic<int> generate_calls{0};
};

/// 一次「工具执行中取消」用例的可观测结果（纯数据；断言在 assert_tool_cancel_case 里 ⇒ 跨树单源）。
struct ToolCancelObservations {
  hydraforge::pdk::ChatResult result;
  int provider_generate_calls = 0;
  int loop_run_calls = 0;
  std::size_t registry_baseline = 0;
  std::size_t registry_after = 0;
  int harness_run_error_events = 0;
  std::string harness_run_error_code;
  int harness_run_done_events = 0;
  int harness_turn_end_events = 0;
  std::string harness_turn_end_decision;
  int session_disconnected_events = 0;
  int session_disposed_events = 0;
  // 工具侧观测（协作式取消的可判定证据）
  bool tool_started = false;
  bool tool_saw_cancel = false;
  bool tool_stop_possible = false;
  bool tool_stop_requested = false;
};

namespace detail {

/// 「工具执行中取消」用例的装配：harness 路径 + 显式 registry + loop/run spy + 事件采集
/// + 一个**阻塞型 contextual 工具**。
///
/// ⚠ 工具经 `register_tool_function_contextual` 注册 ⇒ 拿得到 `ctx.cancel_token`；
///   非 contextual 路径退回 `call_tool`（`src/common/tools/registry.cpp:221-224`）⇒ 拿不到取消域。
/// ⚠ metadata 须完整（`build_tool_declarations(strict=true)` 提前失败 ⇒ 取消路径不可观测）。
struct ToolCancelFixture {
  std::shared_ptr<CancellationRegistry> registry = std::make_shared<CancellationRegistry>();
  std::shared_ptr<agenticdsl::InMemoryBus> bus = std::make_shared<agenticdsl::InMemoryBus>();
  std::unique_ptr<agenticdsl::ToolRegistry> tools;
  std::unique_ptr<agenticdsl::DSLEngine> engine;
  std::unique_ptr<ChatSession> session;
  std::shared_ptr<ToolCancelTurnProvider> provider;
  std::shared_ptr<BlockingToolState> tool_state = std::make_shared<BlockingToolState>();
  LoopRunSpy loop_run_spy;

  std::atomic<int> harness_run_error_events{0};
  std::atomic<int> harness_run_done_events{0};
  std::atomic<int> harness_turn_end_events{0};
  std::atomic<int> session_disconnected_events{0};
  std::atomic<int> session_disposed_events{0};
  mutable std::mutex error_code_mu;
  mutable std::string harness_run_error_code;
  mutable std::mutex turn_decision_mu;
  mutable std::string harness_turn_end_decision;

  ToolCancelFixture() {
    tools = std::make_unique<agenticdsl::ToolRegistry>();
    {
      agenticdsl::ToolMetadata block_meta{
          .name = kBlockingToolName,
          .description = "Blocks until the run cancel token is requested",
          .domain = "demo",
          .category = agenticdsl::ToolCategory::ReadOnly,
          .min_layer = agenticdsl::LayerProfile::Workflow,
          .approval = agenticdsl::ApprovalPolicy{}};
      block_meta.input_schema = nlohmann::json{{"type", "object"},
                                               {"properties", nlohmann::json::object()},
                                               {"required", nlohmann::json::array()}};
      tools->register_tool_function_contextual(
          kBlockingToolName, block_meta,
          [this](const std::unordered_map<std::string, std::string>&,
                 const agenticdsl::ToolCallContext& ctx) -> nlohmann::json {
            tool_state->mark_started();
            {
              std::lock_guard<std::mutex> lock(tool_state->mu);
              tool_state->stop_possible = ctx.cancel_token.stop_possible();
            }
            // 协作式取消：工具**不抢占**，只观测 token 并被唤醒。
            // ⚠ `std::stop_callback` 在 token 已处于 stopped 时构造 ⇒ 立即同步回调 ⇒ 不丢唤醒。
            std::stop_callback<std::function<void()>> wake(ctx.cancel_token,
                                                           [this] { tool_state->mark_cancel(); });
            const bool cancelled = tool_state->wait_cancel(std::chrono::seconds(10));
            {
              std::lock_guard<std::mutex> lock(tool_state->mu);
              tool_state->stop_requested = ctx.cancel_token.stop_requested();
            }
            // ⚠ 超时（未被取消）也**返回** ⇒ 让 run 走完 ⇒ 断言显式判红（不得静默绿）。
            return nlohmann::json{{"ok", true}, {"saw_cancel", cancelled}};
          });
    }
    // legacy `loop/run` spy：harness 路径下**必须**零调用（误落 legacy ⇒ 计数 > 0）。
    tools->register_tool_function(
        "loop/run",
        agenticdsl::ToolMetadata{.name = "loop/run",
                                 .description = "counting loop/run spy",
                                 .domain = "loop",
                                 .category = agenticdsl::ToolCategory::Execute,
                                 .min_layer = agenticdsl::LayerProfile::Workflow,
                                 .approval = agenticdsl::ApprovalPolicy{},
                                 .allowed_layers = {agenticdsl::LayerProfile::Workflow}},
        [this](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
          loop_run_spy.counter()->fetch_add(1);
          return nlohmann::json{{"ok", true},
                                {"response", "legacy loop response"},
                                {"steps", 1},
                                {"tokens_used", 7},
                                {"cost_usd", 0.0}};
        });

    engine = std::make_unique<agenticdsl::DSLEngine>(std::vector<agenticdsl::ParsedGraph>{});
    engine->set_interaction_bus(bus);

    AgentConfig agent_cfg;
    agent_cfg.provider = "mock";
    agent_cfg.enable_turn_loop = true;
    // ⚠ `max_turns` 显式留余量：`agent_harness.cpp:387-397` 的 `max_turns` 判定**先于**
    //   `:399` 的取消检查 ⇒ 工具批次恰为末轮时表现为 "max_turns" 而非 "cancelled"。
    agent_cfg.max_turns = 4;
    agent_cfg.tools = {kBlockingToolName};
    SessionConfig session_cfg;
    session_cfg.persist_dir = "";

    // 第 6 参显式传 registry ⇒ 外部可观测 active_count()（否则 session 自持，句柄拿不到）
    session = std::make_unique<ChatSession>(engine.get(), bus, tools.get(), agent_cfg, session_cfg,
                                            registry);
    // ADR-0091 §二.7.4：装配期能力位（否则 harness run 启动即 fail-fast）
    session->set_model_capabilities(true);

    provider = std::make_shared<ToolCancelTurnProvider>();
    session->set_provider(provider);

    bus->subscribe("harness.run.error", [this](const agenticdsl::BusEvent& ev) {
      harness_run_error_events.fetch_add(1);
      std::lock_guard<std::mutex> lock(error_code_mu);
      harness_run_error_code = ev.payload.data.value("error_code", std::string{});
    });
    bus->subscribe("harness.run.done", [this](const agenticdsl::BusEvent&) {
      harness_run_done_events.fetch_add(1);
    });
    bus->subscribe("harness.turn.end", [this](const agenticdsl::BusEvent& ev) {
      harness_turn_end_events.fetch_add(1);
      std::lock_guard<std::mutex> lock(turn_decision_mu);
      harness_turn_end_decision = ev.payload.data.value("decision", std::string{});
    });
    bus->subscribe("session.disconnected", [this](const agenticdsl::BusEvent&) {
      session_disconnected_events.fetch_add(1);
    });
    bus->subscribe("session.disposed", [this](const agenticdsl::BusEvent&) {
      session_disposed_events.fetch_add(1);
    });
  }

  void collect(ToolCancelObservations& obs) const {
    obs.provider_generate_calls = provider->generate_calls.load();
    obs.loop_run_calls = loop_run_spy.counter()->load();
    obs.registry_after = registry->active_count();
    obs.harness_run_error_events = harness_run_error_events.load();
    {
      std::lock_guard<std::mutex> lock(error_code_mu);
      obs.harness_run_error_code = harness_run_error_code;
    }
    obs.harness_run_done_events = harness_run_done_events.load();
    obs.harness_turn_end_events = harness_turn_end_events.load();
    {
      std::lock_guard<std::mutex> lock(turn_decision_mu);
      obs.harness_turn_end_decision = harness_turn_end_decision;
    }
    obs.session_disconnected_events = session_disconnected_events.load();
    obs.session_disposed_events = session_disposed_events.load();
    {
      std::lock_guard<std::mutex> lock(tool_state->mu);
      obs.tool_started = tool_state->started;
      obs.tool_saw_cancel = tool_state->saw_cancel;
      obs.tool_stop_possible = tool_state->stop_possible;
      obs.tool_stop_requested = tool_state->stop_requested;
    }
  }
};

}  // namespace detail

/// 跑一条「工具执行中取消」用例：装配 → 起 worker → 等工具**进入** → 触发取消 → join → 采集观测。
///
/// ⚠ 时序（不可调换）：先等 `tool_started`（谓词式等待，有界超时）⇒ 再触发取消
///   ⇒ 工具的 `std::stop_callback` 被唤醒并记 `saw_cancel` ⇒ `worker.join()` ⇒ `bus->wait_for_drain()`。
/// ⚠ 工具**未**进入（超时）⇒ 收尾后返回 ⇒ 断言显式判红（`tool_started == false`），不得静默绿。
inline ToolCancelObservations run_tool_cancel_case(CancelTrigger trigger) {
  ToolCancelObservations obs;
  detail::ToolCancelFixture fx;
  obs.registry_baseline = fx.registry->active_count();

  std::stop_source external_stop;
  std::thread worker([&] {
    if (trigger == CancelTrigger::ExternalToken) {
      obs.result = fx.session->chat("hello", external_stop.get_token());
    } else {
      obs.result = fx.session->chat("hello");
    }
  });

  if (!fx.tool_state->wait_started(std::chrono::seconds(10))) {
    // 工具未进入 ⇒ 收尾并返回（断言会失败并给出定位）
    fx.session->request_stop();
    worker.join();
    fx.bus->wait_for_drain();
    fx.collect(obs);
    return obs;
  }

  switch (trigger) {
    case CancelTrigger::RequestStop:
      fx.session->request_stop();
      break;
    case CancelTrigger::ExternalToken:
      external_stop.request_stop();
      break;
    case CancelTrigger::Dispose:
      fx.session->dispose();
      // 幂等：第二次 dispose() 直接返回（disposed_.exchange），不得重复发事件
      fx.session->dispose();
      break;
  }

  worker.join();             // 所有断言都在 join 之后
  fx.bus->wait_for_drain();  // 事件计数前必须 drain

  fx.collect(obs);
  return obs;
}

/// 「工具执行中取消」用例的共享断言体（两树共用 ⇒ 不可能各自漂移）。
inline void assert_tool_cancel_case(const ToolCancelObservations& obs, CancelTrigger trigger) {
  // ---- 工具侧（协作式取消的可判定证据）----
  INFO("[AC-5] 工具已进入执行（tool_started）");
  CHECK(obs.tool_started);
  INFO("[AC-5] 工具侧观测到取消（stop_callback 被唤醒 ⇒ saw_cancel）");
  CHECK(obs.tool_saw_cancel);
  INFO("[AC-5] 工具拿得到取消域（ctx.cancel_token.stop_possible）");
  CHECK(obs.tool_stop_possible);
  INFO("[AC-5] 工具侧 stop_token 已处于 requested");
  CHECK(obs.tool_stop_requested);

  // ---- run 级 ----
  INFO("[AC-6] provider 只被调用 1 次（第 2 次 = 哨兵 ⇒ 取消检查点失效）");
  CHECK(obs.provider_generate_calls == 1);
  INFO("[AC-6] loop/run spy 调用数 == 0（未误落 legacy 路径）");
  CHECK(obs.loop_run_calls == 0);
  INFO("[AC-6] chat() 返回 success == false");
  CHECK_FALSE(obs.result.success);
  INFO("[AC-6] stop_reason == cancelled");
  CHECK(obs.result.stop_reason == "cancelled");
  INFO("[AC-6] stop_reason != max_turns（max_turns 判定先于取消检查）");
  CHECK(obs.result.stop_reason != "max_turns");
  INFO("[AC-6] harness.run.error 计数 == 1");
  CHECK(obs.harness_run_error_events == 1);
  INFO("[AC-6] harness.run.error 的 error_code == Cancelled");
  CHECK(obs.harness_run_error_code == "Cancelled");
  INFO("[AC-6] error_message 含 cancelled before turn");
  CHECK(obs.result.error_message.find("cancelled before turn") != std::string::npos);
  INFO("[AC-6] harness.run.done 计数 == 0（取消分支早退 ⇒ 不发 done）");
  CHECK(obs.harness_run_done_events == 0);
  INFO("[AC-6] harness.turn.end 计数 == 1（工具轮）");
  CHECK(obs.harness_turn_end_events == 1);
  INFO("[AC-6] harness.turn.end 的 decision == tool_call");
  CHECK(obs.harness_turn_end_decision == "tool_call");
  // ⚠ 反向护栏：取消分支**不设** out.error_code（`agent_harness.cpp:399-407` 未赋值）
  //   ⇒ result.error_code 必为空串，**不得**断言它非空 / 等于 "Cancelled"。
  INFO("[AC-6] result.error_code 为空串（取消分支不赋值）");
  CHECK(obs.result.error_code.empty());

  // ---- 注册项零残留 ----
  INFO("[AC-7] 用例开始时（worker 启动前）注册项基线 == 0");
  CHECK(obs.registry_baseline == 0);
  INFO("[AC-7] 用例结束后注册项回基线");
  CHECK(obs.registry_after == obs.registry_baseline);

  if (trigger == CancelTrigger::Dispose) {
    INFO("[AC-6] dispose() 幂等：事件各 1 次");
    CHECK(obs.session_disconnected_events == 1);
    CHECK(obs.session_disposed_events == 1);
  } else {
    INFO("[AC-6] 非 dispose 路径不得发 session.disposed");
    CHECK(obs.session_disposed_events == 0);
  }
  // ⚠ `session.disconnected` **不断言**：该事件由 `ChatSession::request_stop()` 发
  //   （`chat_session.cpp:704`）⇒ 外部 `chat(token)` 路径**不发**（依 trigger 分叉）。
}

}  // namespace hydraforge::pdk::testing
