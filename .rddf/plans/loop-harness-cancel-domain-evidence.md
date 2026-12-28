# loop-harness-cancel-domain-evidence Implementation Plan

> **For agentic workers:** Implement this plan task-by-task, following the TDD 5-step structure below. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 把 ADR-0095 V4 的**可达**取消子项落成根 `tests/` 树里可机判的测试用例（provider 调用中取消 ×2 / `dispose()` 生效 / 取消后注册项零残留 / 重复取消幂等），使 Gate 3 条件② 的「取消无回归」在默认 CI 门禁中**可判定**。

**Architecture:** 一个**跨树共享的 header-only helper**（`tests/test_helpers/lc9_cancel_domain.h`）承载全部取消夹具与**断言体**（不含 `TEST_CASE` 定义）；根 `tests/` 树新建测试文件持有 4 条薄壳用例；`examples/pdk_chat_demo/tests/` 树的两条既有 `[lc9]` 用例改为调用同一 helper 的薄壳（**保留覆盖、不删除**）⇒ 两树跑的是同一套断言，不可能各自漂移。**零生产代码变更**：取消域实现已就位（`chat_session.cpp:692-708` / `:710-715` / `:809-825` / `:816-817` / `:837-844`），本切片只补证据。

**Tech Stack:** C++20 / Catch2 v3 amalgamated / `hydraforge::pdk::ChatSession` / `agenticdsl::ITurnProvider` / `hydraforge::pdk::CancellationRegistry` / `agenticdsl::InMemoryBus` / CMake GLOB 自动注册。

---

## File Structure

### Production Code

**无。** 本切片**不修改任何生产文件** —— `include/agenticdsl/pdk/chat_session.h`、`pdk/chat_session/src/chat_session.cpp`、
`include/agenticdsl/pdk/cancellation_registry.h`、`include/agenticdsl/tools/tool_execution_backend.h` 一律不动
（AC-V4-9 的机判：`git diff --name-only <base>..HEAD -- pdk/chat_session include/agenticdsl/pdk` 输出为空）。

### Tests

| File | Responsibility |
|---|---|
| `tests/test_helpers/lc9_cancel_domain.h`（**新增**） | 跨树共享夹具与**断言体**：阻塞型 `ITurnProvider`（cv + `std::stop_callback`，无 sleep）、`loop/run` 计数 spy、`run_cancel_case()` 观测采集、`assert_cancel_case()` 共享断言。**不得**含 `TEST_CASE` 定义 |
| `tests/test_pdk_chat_session_cancel_domain.cpp`（**新增**） | 根树 4 条薄壳用例（① provider 调用中 `request_stop()` ② 外部 `chat(token)` ③ `dispose()` + 幂等 ④ 注册项零残留两段式） |
| `examples/pdk_chat_demo/tests/test_agent_harness.cpp`（**改**） | 既有两条 `[lc9]` 用例改为调用同一 helper 的薄壳（**不删覆盖**） |
| `examples/pdk_chat_demo/tests/CMakeLists.txt`（**改**） | 该 target 增加 `${PROJECT_SOURCE_DIR}/tests/test_helpers` include 路径（`PROJECT_SOURCE_DIR` = 仓库根：该目录无独立 `project()`，由根 `CMakeLists.txt` 的 `add_subdirectory` 引入） |

---

### 关键事实（实施者零背景必读，均为 2026-12-27 实测）

1. **取消语义**：`ChatSession::chat()` 每次调用都 `register_source` 并把**同一个** source 的 token 交给 harness
   （`chat_session.cpp:812` / `:816-817`）⇒ `request_stop()`（`:692-708`）能停掉 harness；
   外部 `chat(token)` 经 `std::stop_callback` 桥接到同一 source（`:837-844`）。
2. **取消时的返回语义**：`agent_harness.cpp:657-668` —— provider 返回 `ok=false` **且** `token.stop_requested()` 为真 ⇒
   `out.ok = false`、`out.stop_reason = "cancelled"`、`out.error_message = "harness: cancelled during provider call"`、
   发 `harness.run.error`（`error_code == "Cancelled"`）并**早退** ⇒ **不会**发 `harness.run.done`（`:996` 是成功路径）。
   ⚠ 取消分支**不设** `out.error_code`（全文只有 `:453` 设过 `BudgetExhausted`）⇒ `result.error_code` 为**空串**。
3. **`dispose()` 语义**：第一步即 `request_stop()`（`:710-715`），**不等待**在途 run（ADR-0096 E1 AC-E1-2(d)）；
   幂等由 `disposed_.exchange` 保证（`:712`）⇒ 二次调用不重复发事件。
4. **零残留判据**：`CancellationRegistry::active_count()`（`cancellation_registry.h:39-40`，内部加锁）——
   RAII guard（`CancellationRegistrationGuard`，`chat_session.cpp:820-825`）在 `chat()` 返回路径注销注册项。
5. **registry 句柄**：不显式传入时 `ChatSession` 自持 registry（`chat_session.h:350` 第 6 参默认 `nullptr`）⇒
   外部拿不到句柄 ⇒ fixture **必须**显式 `make_shared<CancellationRegistry>()` 并传入。
6. **不可达子项**：V4 字面的「工具执行**中**停止 run」当前不可达（`IToolExecutionBackend::execute(call, meta)` 不收
   stop_token；harness 取消检查点只在工具执行**前**，`agent_harness.cpp:795-804`）⇒ 本切片**不覆盖**，
   且**禁止**据本切片回填 ADR-0095 V4 `[x]`（AC-V4-12）。
7. **反 flaky 纪律**（`tests/AGENTS.md`）：禁 `SKIP`（并行 ctest 下抛异常打乱 RAII 析构 ⇒ abort）；
   禁固定 `sleep` 轮询；线程必须 RAII 收尾；断言必须在 `join()` 之后。

---

### Task 1: 共享 helper + 用例①（provider 调用中 `request_stop()` 取消）

**Files:**
- Create: `tests/test_helpers/lc9_cancel_domain.h`
- Create: `tests/test_pdk_chat_session_cancel_domain.cpp`
- Test: `tests/test_pdk_chat_session_cancel_domain.cpp`

- [ ] **Step 1: 写用例①（此时 helper 尚不存在 ⇒ 预期编译失败）**

创建 `tests/test_pdk_chat_session_cancel_domain.cpp`：

```cpp
// tests/test_pdk_chat_session_cancel_domain.cpp
// 功能描述：ADR-0095 V4 取消域证据（根 tests/ 树，默认 CI 门禁可判定）
//   用例① provider 调用中 request_stop() 取消
//   用例② 外部 chat(token) 取消
//   用例③ dispose() 在途取消 + 幂等
//   用例④ 取消后 CancellationRegistry 注册项零残留（正常段 + 取消段）
// 设计依据：.rddf/improvements/loop-harness-cancel-domain-evidence.md（AC-V4-1..AC-V4-13）
//           + docs/adr/adr-0095-default-loop-path-convergence.md V4
// 最后修改日期：2026-12-27
#include "catch_amalgamated.hpp"

#include "tests/test_helpers/lc9_cancel_domain.h"

using hydraforge::pdk::testing::CancelTrigger;

TEST_CASE("V4: request_stop() cancels an in-flight harness provider call",
          "[lc9][v4][cancel]") {
  const auto obs = hydraforge::pdk::testing::run_cancel_case(CancelTrigger::RequestStop);
  hydraforge::pdk::testing::assert_cancel_case(obs, CancelTrigger::RequestStop);
}
```

- [ ] **Step 2: 运行编译，验证它失败**

Run: `cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"`
Expected: **FAIL** —— `fatal error: test_helpers/lc9_cancel_domain.h: No such file or directory`
（helper 尚未创建 ⇒ 这就是本任务的「红」）

- [ ] **Step 3: 写最小实现 —— 共享 helper**

创建 `tests/test_helpers/lc9_cancel_domain.h`：

```cpp
// tests/test_helpers/lc9_cancel_domain.h
// 功能描述：ADR-0095 V4 取消域证据的**跨树共享**夹具 + 断言体
//   —— 根 tests/ 树与 examples/pdk_chat_demo/tests/ 树共用同一套取消断言（防漂移）。
// ⚠ 本文件**不得**包含 TEST_CASE 定义（两树是两个独立 Catch2 二进制，同名用例会撞名）。
// ⚠ 阻塞等待一律用 condition_variable + std::stop_callback，**禁固定 sleep**。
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
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace hydraforge::pdk::testing {

using agenticdsl::nlohmann::json;

/// 阻塞型 provider：进入 generate() 即置 started；随后阻塞在 cv 上，
/// 由 std::stop_callback 唤醒；被取消时返回 ok=false（⇒ harness 走 cancelled 分支）。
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
    std::stop_callback<std::function<void()>> wake(token, [this] { cancel_cv_.notify_all(); });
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
    // 未被取消 ⇒ 用例失败信号（调用方断言 cancelled==true 即可定位）
    r.ok = true;
    r.text = "unexpected-timeout";
    r.finish_reason = "stop";
    return r;
  }

  /// 等 provider 进入 generate()（有界等待；注册已完成 ⇒ 此时 request_stop() 才不是 no-op）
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

/// `loop/run` 计数 spy：legacy 路径若被误走则计数 > 0（⇒ 用例失败信号）。
struct LoopRunSpy {
  std::shared_ptr<std::atomic<int>> calls = std::make_shared<std::atomic<int>>(0);
  std::shared_ptr<std::atomic<int>> counter() const { return calls; }
};

enum class CancelTrigger { RequestStop, ExternalToken, Dispose };

/// 一次取消用例的可观测结果（纯数据；断言在 assert_cancel_case 里，跨树单源）
struct CancelObservations {
  agenticdsl::ChatResult result;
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

/// 跑一条取消用例：装配 → 起 worker → 等 provider started → 触发取消 → join → 采集观测。
inline CancelObservations run_cancel_case(CancelTrigger trigger) {
  CancelObservations obs;

  auto registry = std::make_shared<CancellationRegistry>();
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  agenticdsl::ToolRegistry tools;

  LoopRunSpy loop_run_spy;
  tools.register_tool_function(
      "loop/run",
      agenticdsl::ToolMetadata{.name = "loop/run",
                               .description = "counting loop/run spy",
                               .domain = "loop",
                               .category = agenticdsl::ToolCategory::Execute,
                               .min_layer = agenticdsl::LayerProfile::Workflow,
                               .approval = agenticdsl::ApprovalPolicy{},
                               .allowed_layers = {agenticdsl::LayerProfile::Workflow}},
      [loop_run_spy](const std::unordered_map<std::string, std::string>&) -> json {
        loop_run_spy.counter()->fetch_add(1);
        return json{{"ok", true}, {"response", "legacy loop response"},
                    {"steps", 1}, {"tokens_used", 7}, {"cost_usd", 0.0}};
      });

  agenticdsl::DSLEngine engine(std::vector<agenticdsl::ParsedGraph>{});
  engine.set_interaction_bus(bus);

  AgentConfig agent_cfg;
  agent_cfg.provider = "mock";
  agent_cfg.enable_turn_loop = true;
  agent_cfg.tools = {"demo/echo"};
  SessionConfig session_cfg;
  session_cfg.persist_dir = "";

  auto session = std::make_unique<ChatSession>(&engine, bus, &tools, agent_cfg, session_cfg,
                                               registry);
  session->set_model_capabilities(true);  // ADR-0091 §二.7.4：否则 harness run 启动即 fail-fast

  auto provider = std::make_shared<BlockingTurnProvider>();
  session->set_provider(provider);

  // 事件采集（断言前必须 drain）
  int run_error_events = 0;
  std::string run_error_code;
  int run_done_events = 0;
  int disconnected_events = 0;
  int disposed_events = 0;
  bus->subscribe("harness.run.error", [&](const agenticdsl::BusEvent& ev) {
    ++run_error_events;
    run_error_code = ev.payload.data.value("error_code", std::string{});
  });
  bus->subscribe("harness.run.done", [&](const agenticdsl::BusEvent&) { ++run_done_events; });
  bus->subscribe("session.disconnected", [&](const agenticdsl::BusEvent&) { ++disconnected_events; });
  bus->subscribe("session.disposed", [&](const agenticdsl::BusEvent&) { ++disposed_events; });

  obs.registry_baseline = registry->active_count();

  std::stop_source external_stop;
  std::thread worker([&] {
    if (trigger == CancelTrigger::ExternalToken) {
      obs.result = session->chat("hello", external_stop.get_token());
    } else {
      obs.result = session->chat("hello");
    }
  });

  if (!provider->wait_started(std::chrono::seconds(10))) {
    // provider 未启动 ⇒ 收尾并返回（断言会失败并给出定位）
    session->request_stop();
    worker.join();
    bus->wait_for_drain();
    obs.registry_after = registry->active_count();
    return obs;
  }

  switch (trigger) {
    case CancelTrigger::RequestStop:
      session->request_stop();
      break;
    case CancelTrigger::ExternalToken:
      external_stop.request_stop();
      break;
    case CancelTrigger::Dispose:
      session->dispose();
      break;
  }

  worker.join();          // 所有断言都在 join 之后
  bus->wait_for_drain();  // 事件计数前必须 drain

  obs.provider_cancelled = provider->cancelled.load();
  obs.provider_generate_calls = provider->generate_calls.load();
  obs.loop_run_calls = loop_run_spy.counter()->load();
  obs.registry_after = registry->active_count();
  obs.harness_run_error_events = run_error_events;
  obs.harness_run_error_code = run_error_code;
  obs.harness_run_done_events = run_done_events;
  obs.session_disconnected_events = disconnected_events;
  obs.session_disposed_events = disposed_events;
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
  // ⚠ 反向护栏：取消分支不设 out.error_code ⇒ result.error_code 必为空串（不断言它非空）

  if (trigger == CancelTrigger::Dispose) {
    INFO("[AC-V4-6] dispose() 幂等：事件各 1 次");
    CHECK(obs.session_disconnected_events == 1);
    CHECK(obs.session_disposed_events == 1);
  }
}

}  // namespace hydraforge::pdk::testing
```

> ⚠ 若 `agenticdsl::nlohmann::json` 在本仓不可直接引用，改用 `nlohmann::json`（`external/nlohmann_json`），
> 并把 `using json = nlohmann::json;` 放到 namespace 内 —— **以 `tests/test_pdk_chat_session_token_streaming.cpp`
> 的既有 include 形态为准**（该文件用 `nlohmann::json` 直接引用）。

- [ ] **Step 4: 运行测试，验证它通过**

Run: `cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" && ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --output-on-failure`
Expected: **PASS**（用例① 绿；用例②③④ 尚未写 ⇒ 本 target 此刻只有 1 条用例）

> ⚠ **GLOB 提示**：新增 `.cpp` 后必须**重跑顶层 cmake configure**（GLOB 在 configure 期求值）：
> `cmake -S . -B build-test` 后再 build。

- [ ] **Step 5: 延后 commit**

按仓库约定，execute 阶段不逐任务 commit；所有变更在 archive 阶段统一提交。

---

### Task 2: 用例②（外部 `chat(token)` 取消）

**Files:**
- Modify: `tests/test_pdk_chat_session_cancel_domain.cpp`
- Test: `tests/test_pdk_chat_session_cancel_domain.cpp`

- [ ] **Step 1: 写用例②**

在 Task 1 的用例①之后追加：

```cpp
TEST_CASE("V4: external stop_token cancels an in-flight harness provider call",
          "[lc9][v4][cancel]") {
  const auto obs = hydraforge::pdk::testing::run_cancel_case(CancelTrigger::ExternalToken);
  hydraforge::pdk::testing::assert_cancel_case(obs, CancelTrigger::ExternalToken);
}
```

- [ ] **Step 2: 运行测试，验证它通过（该用例的“红”已由 Task 1 的 helper 覆盖）**

Run: `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --output-on-failure`
Expected: PASS（用例①② 绿）

> 说明：外部 token 桥接路径（`chat_session.cpp:837-844`）已由实现提供，本步验证其**可观察**行为；
> 若红 ⇒ 说明桥接未生效 ⇒ 立即停止并按 §实施阶段的新发现 走 `design_drift`（不得自行改生产代码）。

- [ ] **Step 3: 补一条反向断言（外部取消不得误伤正常路径）**

在 helper 的 `assert_cancel_case` 末尾追加（非 dispose 分支）：

```cpp
  if (trigger != CancelTrigger::Dispose) {
    INFO("[AC-V4-6] 非 dispose 路径不得发 session.disposed");
    CHECK(obs.session_disposed_events == 0);
  }
```

- [ ] **Step 4: 运行测试，验证它通过**

Run: `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --output-on-failure`
Expected: PASS

- [ ] **Step 5: 延后 commit**

---

### Task 3: 用例③（`dispose()` 在途取消 + 幂等）

**Files:**
- Modify: `tests/test_pdk_chat_session_cancel_domain.cpp`
- Test: `tests/test_pdk_chat_session_cancel_domain.cpp`

- [ ] **Step 1: 写用例③**

追加：

```cpp
TEST_CASE("V4: dispose() cancels an in-flight harness provider call and is idempotent",
          "[lc9][v4][cancel]") {
  const auto obs = hydraforge::pdk::testing::run_cancel_case(CancelTrigger::Dispose);
  hydraforge::pdk::testing::assert_cancel_case(obs, CancelTrigger::Dispose);
}
```

- [ ] **Step 2: 运行测试，验证它通过**

Run: `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --output-on-failure`
Expected: PASS

- [ ] **Step 3: 在 helper 里补「二次 dispose 幂等」断言**

在 `run_cancel_case` 的 `case CancelTrigger::Dispose:` 分支之后追加（**二次 dispose 不崩** + 事件不重复）：

```cpp
  if (trigger == CancelTrigger::Dispose) {
    // 幂等：第二次 dispose() 直接返回（disposed_.exchange），不得重复发事件
    session->dispose();
  }
```

并在 `assert_cancel_case` 的 dispose 分支追加：

```cpp
    INFO("[AC-V4-6] 二次 dispose() 后事件计数仍为 1（幂等）");
    CHECK(obs.session_disconnected_events == 1);
    CHECK(obs.session_disposed_events == 1);
```

- [ ] **Step 4: 运行测试，验证它通过**

Run: `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --output-on-failure`
Expected: PASS（用例①②③ 绿）

- [ ] **Step 5: 延后 commit**

---

### Task 4: 用例④（注册项零残留 —— 正常段 + 取消段两段式）

**Files:**
- Modify: `tests/test_helpers/lc9_cancel_domain.h`（新增 `run_no_cancel_case()` 与对应断言）
- Modify: `tests/test_pdk_chat_session_cancel_domain.cpp`
- Test: `tests/test_pdk_chat_session_cancel_domain.cpp`

- [ ] **Step 1: 在 helper 里加「不取消」路径**

在 `run_cancel_case` 之后追加（**顺序固定：先正常段、后取消段** ⇒ 正常段不污染会话状态）：

```cpp
/// 正常路径（不取消）：用于「注册项零残留」的正常段
inline CancelObservations run_no_cancel_case() {
  CancelObservations obs;
  auto registry = std::make_shared<CancellationRegistry>();
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  agenticdsl::ToolRegistry tools;

  agenticdsl::DSLEngine engine(std::vector<agenticdsl::ParsedGraph>{});
  engine.set_interaction_bus(bus);

  AgentConfig agent_cfg;
  agent_cfg.provider = "mock";
  agent_cfg.enable_turn_loop = true;
  agent_cfg.tools = {"demo/echo"};
  SessionConfig session_cfg;
  session_cfg.persist_dir = "";

  auto session = std::make_unique<ChatSession>(&engine, bus, &tools, agent_cfg, session_cfg,
                                               registry);
  session->set_model_capabilities(true);

  // 立即应答的 provider（正常路径不阻塞）—— 实现里是共享 helper 的 ImmediateTurnProvider
  auto provider = std::make_shared<ImmediateTurnProvider>();
  session->set_provider(provider);

  obs.registry_baseline = registry->active_count();
  obs.result = session->chat("hello");
  bus->wait_for_drain();
  obs.registry_after = registry->active_count();
  obs.provider_generate_calls = provider->generate_calls.load();
  return obs;
}
```

- [ ] **Step 2: 在 helper 里加「零残留」断言函数**

追加：

```cpp
/// 「注册项零残留」断言（正常段 + 取消段共用）
inline void assert_zero_residual(const CancelObservations& obs, bool expect_success) {
  INFO("[AC-V4-5] chat() 返回后 active_count() == 用例开始时基线");
  CHECK(obs.registry_after == obs.registry_baseline);
  if (expect_success) {
    INFO("[AC-V4-5] 正常段 success == true");
    CHECK(obs.result.success);
  }
}
```

- [ ] **Step 3: 写用例④（两段式）**

在测试文件追加：

```cpp
TEST_CASE("V4: cancellation leaves no residual cancellation registration",
          "[lc9][v4][cancel]") {
  // 段① 正常路径：先跑一次不取消的 chat()（成功 + 零残留）
  const auto normal = hydraforge::pdk::testing::run_no_cancel_case();
  hydraforge::pdk::testing::assert_zero_residual(normal, /*expect_success=*/true);

  // 段② 取消路径：取消后同样零残留
  const auto cancelled = hydraforge::pdk::testing::run_cancel_case(CancelTrigger::RequestStop);
  hydraforge::pdk::testing::assert_cancel_case(cancelled, CancelTrigger::RequestStop);
  hydraforge::pdk::testing::assert_zero_residual(cancelled, /*expect_success=*/false);
}
```

- [ ] **Step 4: 运行测试，验证它通过**

Run: `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --output-on-failure`
Expected: PASS（用例①②③④ 全绿；本 target 共 **4** 条用例）

- [ ] **Step 5: 延后 commit**

---

### Task 5: examples 树薄壳改造（断言跨树单源，保留既有覆盖）

**Files:**
- Modify: `examples/pdk_chat_demo/tests/test_agent_harness.cpp`（两条 `[lc9]` 用例改薄壳）
- Modify: `examples/pdk_chat_demo/tests/CMakeLists.txt`（`test_agent_harness` target 增加 include 路径）
- Test: `examples/pdk_chat_demo/tests/test_agent_harness.cpp`

- [ ] **Step 1: 改 CMake include 路径**

在 `examples/pdk_chat_demo/tests/CMakeLists.txt` 的 `test_agent_harness` target 的
`target_include_directories(...)` 中增加一行：

```cmake
    ${PROJECT_SOURCE_DIR}                       # 共享取消夹具：tests/test_helpers/lc9_cancel_domain.h（ADR-0095 V4 证据）
```

- [ ] **Step 2: 把 examples 的两条 `[lc9]` 用例改成薄壳**

把 `examples/pdk_chat_demo/tests/test_agent_harness.cpp` 中
`TEST_CASE("ChatSession::request_stop cancels an in-flight harness provider call", ...)` 与
`TEST_CASE("external stop_token cancels an in-flight harness provider call", ...)`
两条用例的**函数体**替换为调用共享 helper（**保留用例名与 tag** ⇒ 不破坏既有筛选）：

```cpp
TEST_CASE("ChatSession::request_stop cancels an in-flight harness provider call",
          "[agent-harness][cancellation][lc9]") {
  // 断言体已迁到共享 helper（tests/test_helpers/lc9_cancel_domain.h）⇒ 根 tests/ 树与本树同源
  const auto obs = hydraforge::pdk::testing::run_cancel_case(
      hydraforge::pdk::testing::CancelTrigger::RequestStop);
  hydraforge::pdk::testing::assert_cancel_case(
      obs, hydraforge::pdk::testing::CancelTrigger::RequestStop);
}

TEST_CASE("external stop_token cancels an in-flight harness provider call",
          "[agent-harness][cancellation][lc9]") {
  const auto obs = hydraforge::pdk::testing::run_cancel_case(
      hydraforge::pdk::testing::CancelTrigger::ExternalToken);
  hydraforge::pdk::testing::assert_cancel_case(
      obs, hydraforge::pdk::testing::CancelTrigger::ExternalToken);
}
```

并在文件头部加 `#include "tests/test_helpers/lc9_cancel_domain.h"`。

> ⚠ examples 树里**保留**原 `BlockingTurnProvider`（本文件其它用例仍在用）⇒ **不得**删除它。
> ⚠ 本步只在本树构建（`AGENTICDSL_BUILD_EXAMPLES=ON`）时才可编译验证；CI 不构建本树 ⇒
> 至少本地跑一次 `cmake -S . -B build-examples -DAGENTICDSL_BUILD_EXAMPLES=ON` + 编译该 target（**不**需跑全量）。

- [ ] **Step 3: 编译 examples 树该 target，验证通过**

Run: `cmake -S . -B build-examples -DAGENTICDSL_BUILD_EXAMPLES=ON -DCMAKE_BUILD_TYPE=Debug && cmake --build build-examples --target test_agent_harness -j"$($HOME/.config/opencode/scripts/build-budget.sh)"`
Expected: **编译通过**（0 error）

- [ ] **Step 4: 跑 examples 树该 binary 的两条 `[lc9]` 用例**

Run: `ctest --test-dir build-examples -R test_agent_harness --output-on-failure`
Expected: PASS

- [ ] **Step 5: 延后 commit**

---

### Task 6: 门禁实测 + 抗 flake + 验收报告

**Files:**
- Create: `.rddf/reviews/loop-harness-cancel-domain-evidence-verify.md`
- Modify: `openspec/changes/loop-harness-cancel-domain-evidence/tasks.md`（勾选）

- [ ] **Step 1: 跑 AC 逐条实测命令并记录**

逐条执行并把**命令原文 + 输出摘要**写进验收报告：

```bash
# AC-V4-1
ctest --test-dir build-test -N | grep -c "test_pdk_chat_session_cancel_domain"     # == 1
cmake -LA -N build-test | grep AGENTICDSL_BUILD_EXAMPLES                          # == OFF
# AC-V4-2
grep -c '^TEST_CASE(' tests/test_pdk_chat_session_cancel_domain.cpp                # == 4
./build-test/tests/test_pdk_chat_session_cancel_domain --list-tests | tail -3       # 用例数 == 4
# AC-V4-8
grep -cE '^\s*TEST_CASE\(' tests/test_helpers/lc9_cancel_domain.h                 # == 0（定义形态；注释提及不计）
grep -c 'lc9_cancel_domain.h' tests/test_pdk_chat_session_cancel_domain.cpp         # >= 1
grep -c 'lc9_cancel_domain.h' examples/pdk_chat_demo/tests/test_agent_harness.cpp    # >= 1
grep -c '\[lc9\]' examples/pdk_chat_demo/tests/test_agent_harness.cpp                # >= 2（覆盖未删）
# AC-V4-9（base = 本 change 的实现起点 commit）
git diff --name-only <base>..HEAD -- pdk/chat_session include/agenticdsl/pdk        # 空
git diff --name-only <base>..HEAD -- .rddf/roadmap/objectives                       # 空
# AC-V4-10
grep -cE 'sleep_for|sleep\(' tests/test_pdk_chat_session_cancel_domain.cpp         # == 0
grep -cE 'sleep_for|sleep\(' tests/test_helpers/lc9_cancel_domain.h                  # == 0
```

- [ ] **Step 2: 跑抗 flake 复跑**

Run: `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --repeat until-fail:20 --output-on-failure`
Expected: **exit 0**

- [ ] **Step 3: 跑全量门禁**

Run: `ctest --test-dir build-test -LE must_realllm --output-on-failure`
Expected: **100% tests passed**（基线 400/400；本切片新增 1 个 target ⇒ 总数应 ≥ 401）

- [ ] **Step 4: 写验收报告**

创建 `.rddf/reviews/loop-harness-cancel-domain-evidence-verify.md`，必含三段：
① **「V4 逐子项 → 证据行映射表」**（含**未覆盖项**行：「工具执行中取消」= 未覆盖（不可达，附锚点））；
② 全部验证命令**原文** + 输出摘要；
③ TSan preset 下该 target 的编译/运行结论（或未跑原因）。

- [ ] **Step 5: 勾选 tasks.md 并延后 commit**

把 `openspec/changes/loop-harness-cancel-domain-evidence/tasks.md` 的任务逐条勾上；commit 留待 archive 阶段统一提交。

---

## 自检（写完 plan 后逐条核对）

- [ ] Spec 覆盖：本 plan 的 Task 1~6 覆盖 improvement 的 AC-V4-1..AC-V4-13；AC-V4-12（禁止代勾 V4）与
      AC-V4-13（回滚）由 Step 1 的命令与验收报告承担。
- [ ] 占位符扫描：全文无 TBD / TODO / 「类似 Task N」/ 未给代码的步骤。
- [ ] 类型一致性：`CancelTrigger` / `CancelObservations` / `run_cancel_case()` / `assert_cancel_case()` /
      `run_no_cancel_case()` / `assert_zero_residual()` 的名字在 Task 1~4 中前后一致。
- [ ] 边界：不触碰任何生产文件；不删 examples 既有覆盖；不勾 ADR-0095 V4。

---

## 实施实录（2026-12-27 · 与实现对齐的修正）

1. **include 拼写**：根 `tests/` 树的 `add_catch_test` 已把 `${PROJECT_SOURCE_DIR}`（= 仓库根）列入 include 路径
   ⇒ 共享 helper 用 `#include "tests/test_helpers/lc9_cancel_domain.h"` 解析；examples 树**额外**把
   `${PROJECT_SOURCE_DIR}` 加入 `test_agent_harness` 的 `target_include_directories`（同一拼法两树通用）。
2. **`dispose()` 幂等**：二次 `dispose()` 调用放在共享 helper 的 `run_cancel_case` 的 Dispose 分支内
   （`disposed_.exchange` ⇒ 直接返回、不得重复发事件）⇒ 断言 `session.disconnected` / `session.disposed` 各 == 1。
3. **正常段 provider**：实现用共享 helper 的 `ImmediateTurnProvider`（立即应答、不阻塞）替换 plan 里的内联类。
4. **fixture 收口**：装配逻辑集中在 `detail::CancelFixture`（registry / bus / tools / engine / session /
   provider / 事件订阅），`run_cancel_case` 与 `run_no_cancel_case` 共用 ⇒ 断言面与装配面同源。
5. **Task 5 注释更正（2026-12-28）**：plan 原写「保留原 `BlockingTurnProvider`（本文件其它用例仍在用）」
   —— 实测不成立（`grep -n BlockingTurnProvider` 仅命中定义自身；两条 `[lc9]` 改薄壳后无引用）
   ⇒ 删除该死类及其独占的 3 个 include（`<atomic>` / `<chrono>` / `<thread>`）；重新编译该 target +
   `ctest -R '^test_agent_harness$'` 与 `[lc9]` 筛选（20 assertions / 2 cases）均通过。
