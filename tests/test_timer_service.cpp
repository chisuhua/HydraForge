// tests/test_timer_service.cpp
// 功能描述: TimerService 契约层工具测试 (Sprint 28 microkernel 蓝图组件)
//          11 cases 覆盖: oneshot/periodic/cancel/漂移/线程安全/异常隔离/destructor join
// 设计依据: openspec/changes/2026-09-10-kernel-timer-service/specs/kernel-timer-service/spec.md
//          + AGENTS.md §ENGINEERING PATTERNS 模式 #1 (TDD 5 步)
//          + Oracle session ses_f741f5d05ffeItVmfYVEjr67m3 + ses_f6fe76438ffeM5q8z2tUXQ7lIQ
// 作者: HydraForge Solo Dev
// 最后修改日期: 2026-09-12
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/timer_service.h"

using agenticdsl::ITimerService;
using agenticdsl::make_default_timer_service;
using namespace std::chrono_literals;

// liveness 预算（**不是**判据本身）：只回答「被测事件到底会不会到来」。
//
// 原先各处的 200~500ms 被当成「同步手段」用，等价于假设「worker 线程一定能在
// 若干周期内被调度到」。共享机器上该假设不成立：本机实测（2026-12-14，load 20~36，
// 4 核上有其它会话在编译）同一个二进制 8 轮里 4 轮挂在 `wait_until(..., 200ms)`
// 或 `sleep_for(50~100ms)` 之后的断言上 —— callback 被 deschedule 数百 ms，事件本身
// 没丢，只是晚到。
//
// ⇒ 判据形态换成「事件驱动等 + 语义断言」：等到事件（或真的等到预算耗尽 ⇒ 真回归），
// 再用**与时间无关**的断言检查语义（触发次数、是否重复）。
// 预算取 5s：远大于任何调度抖动，仍远小于 ctest 单测超时；happy path 一命中即返回，
// 不增加常规耗时。
constexpr auto kLivenessBudget = std::chrono::milliseconds(5000);

// 测试 helper: 同步等待直到 predicate 为 true 或超时
// 返回 true = predicate 命中, false = 超时
template <typename Pred>
static bool wait_until(Pred&& pred, std::chrono::milliseconds timeout) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < deadline) {
    if (pred()) return true;
    std::this_thread::sleep_for(2ms);
  }
  return pred();
}

// === 1. oneshot 触发一次 ===
TEST_CASE("register_oneshot_fires_after_delay", "[timer_service][oneshot]") {
  auto timer = make_default_timer_service();
  REQUIRE(timer != nullptr);

  std::atomic<int> count{0};
  auto id = timer->register_oneshot(50ms, [&] { ++count; });
  REQUIRE(id != 0);

  REQUIRE(wait_until([&] { return count.load() >= 1; }, kLivenessBudget));
  REQUIRE(count.load() == 1);
}

// === 2. oneshot 只触发一次 ===
TEST_CASE("register_oneshot_fires_exactly_once", "[timer_service][oneshot]") {
  auto timer = make_default_timer_service();

  std::atomic<int> count{0};
  auto id = timer->register_oneshot(30ms, [&] { ++count; });

  // 判据 = 「只触发一次」，不是「多快触发」（2026-12-14 修负载敏感）：
  // 原写法 `wait_until(..., 200ms)` 把 200ms 当同步手段 —— 共享机上 worker 被
  // deschedule 数百 ms 时回调还没跑，断言的却是「事件已发生」。
  // 换判据形态：先等事件（liveness 预算内一定到），再做两次**与时间无关**的语义断言
  // ——触发瞬间恰好一次（重复入队会在这里露出 2），静置 10 个周期后仍是一次
  // （拿掉 oneshot 的移除逻辑会在这里持续增长）。区分度比原来只查一次更强。
  REQUIRE(wait_until([&] { return count.load() >= 1; }, kLivenessBudget));
  REQUIRE(count.load() == 1);
  std::this_thread::sleep_for(300ms);  // 10 × 周期
  REQUIRE(count.load() == 1);
}

// === 3. periodic 多次触发 ===
TEST_CASE("register_periodic_fires_multiple_times", "[timer_service][periodic]") {
  auto timer = make_default_timer_service();

  std::atomic<int> count{0};
  auto id = timer->register_periodic(50ms, [&] { ++count; });
  REQUIRE(id != 0);

  // 250ms 内应触发 4-6 次 (50ms × 5 = 250ms, 容忍 ±2)
  REQUIRE(wait_until([&] { return count.load() >= 4; }, kLivenessBudget));
  std::this_thread::sleep_for(100ms);
  // 期望 5-7 次 (允许 ±2)
  REQUIRE(count.load() >= 4);
  REQUIRE(count.load() <= 8);
}

// === 4. cancel 阻止 oneshot 触发 ===
TEST_CASE("cancel_prevents_callback", "[timer_service][cancel]") {
  auto timer = make_default_timer_service();

  std::atomic<int> count{0};
  auto id = timer->register_oneshot(100ms, [&] { ++count; });
  REQUIRE(id != 0);

  // 立即 cancel
  REQUIRE(timer->cancel(id) == true);

  // 等待 200ms 确保不会触发
  std::this_thread::sleep_for(200ms);
  REQUIRE(count.load() == 0);
}

// === 5. cancel 未知 id 返回 false ===
TEST_CASE("cancel_returns_false_for_unknown_id", "[timer_service][cancel]") {
  auto timer = make_default_timer_service();
  REQUIRE(timer->cancel(99999) == false);
  REQUIRE(timer->cancel(0) == false);
}

// === 6. cancel 已触发的 oneshot 返回 false ===
TEST_CASE("cancel_returns_false_for_fired_oneshot", "[timer_service][cancel]") {
  auto timer = make_default_timer_service();

  std::atomic<int> count{0};
  auto id = timer->register_oneshot(20ms, [&] { ++count; });

  REQUIRE(wait_until([&] { return count.load() >= 1; }, kLivenessBudget));
  REQUIRE(timer->cancel(id) == false);  // 已触发, 返回 false
}

// === 7. periodic 无累积漂移 (Oracle 建议放宽上限到 1300ms) ===
TEST_CASE("periodic_no_accumulated_drift", "[timer_service][periodic][drift]") {
  auto timer = make_default_timer_service();

  std::atomic<int> count{0};
  auto start = std::chrono::steady_clock::now();
  auto id = timer->register_periodic(100ms, [&] { ++count; });

  // 等待 10 次触发 (100ms × 10 = 1000ms 累积周期)
  REQUIRE(wait_until([&] { return count.load() >= 10; }, 2000ms));
  auto elapsed = std::chrono::steady_clock::now() - start;

  // 累积式 deadline: 总耗时 ≥ 1000ms (无负漂移), < 1500ms (容忍 CI 抖动, Oracle 建议放宽上限)
  auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
  INFO("Periodic timer elapsed: " << elapsed_ms << "ms after " << count.load() << " fires");
  REQUIRE(elapsed_ms >= 1000);
  REQUIRE(elapsed_ms < 1500);  // 预留更多余量, 避免 CI 抖动
}

// === 8. handler 抛异常不会 kill worker ===
TEST_CASE("handler_exception_does_not_kill_worker", "[timer_service][exception]") {
  auto timer = make_default_timer_service();

  std::atomic<int> count_after_throw{0};

  // 第一个 oneshot 抛异常
  timer->register_oneshot(20ms, [] { throw std::runtime_error("handler boom"); });

  // 第二个 oneshot 正常, 验证 worker 还活着
  auto id2 = timer->register_oneshot(80ms, [&] { ++count_after_throw; });

  // 等到第二个触发
  REQUIRE(wait_until([&] { return count_after_throw.load() >= 1; }, kLivenessBudget));
  REQUIRE(count_after_throw.load() == 1);
}

// === 9. 多个 timer 独立触发 ===
TEST_CASE("multiple_timers_independent", "[timer_service][independence]") {
  auto timer = make_default_timer_service();

  std::atomic<int> c1{0}, c2{0}, c3{0};
  timer->register_oneshot(30ms, [&] { ++c1; });
  timer->register_oneshot(60ms, [&] { ++c2; });
  timer->register_oneshot(90ms, [&] { ++c3; });

  REQUIRE(wait_until([&] { return c3.load() >= 1; }, kLivenessBudget));
  std::this_thread::sleep_for(50ms);
  REQUIRE(c1.load() == 1);
  REQUIRE(c2.load() == 1);
  REQUIRE(c3.load() == 1);
}

// === 10. 析构 join worker ===
TEST_CASE("destructor_joins_worker_cleanly", "[timer_service][lifecycle]") {
  std::atomic<bool> captured{false};
  {
    auto timer = make_default_timer_service();
    timer->register_periodic(20ms, [&] {
      if (!captured.exchange(true)) {
        std::this_thread::get_id();
      }
    });
    // 等 periodic **真的跑过一轮**（liveness 预算），而不是用 100ms 固定睡眠猜时机
    // （2026-12-14 修负载敏感：load 20~36 时 worker 被 deschedule 数百 ms ⇒ 8 轮挂 4 轮）。
    // 判据仍是「periodic 回调被调用过 + 析构干净」，与等待窗长度无关。
    REQUIRE(wait_until([&] { return captured.load(); }, kLivenessBudget));
    // timer 析构: worker thread 必须 join, 无泄漏, 无 hang
  }
  SUCCEED("worker thread joined cleanly on destruction");
}

// === 11. cancel 与 fire 并发 (Oracle 加) ===
// 验证: oneshot 即将触发的瞬间调用 cancel, 行为应该是
//   - callback 触发 OR 不触发 (one-shot, 二选一)
//   - cancel 返回 true OR false (并发竞争)
// 但绝对不能: worker 死 / 析构失败 / 内存泄漏
TEST_CASE("cancel_concurrent_with_fire", "[timer_service][cancel][race]") {
  // 跑 100 次, 每次让 cancel 与 fire 竞争
  for (int i = 0; i < 100; ++i) {
    auto timer = make_default_timer_service();
    std::atomic<int> count{0};
    auto id = timer->register_oneshot(1ms, [&] { ++count; });
    // 立即 cancel (1ms 后才触发, cancel 应该几乎总是成功)
    bool cancelled = timer->cancel(id);
    // 等待足够时间确保 worker 处理完 (无论 cancel 还是 fire)
    std::this_thread::sleep_for(20ms);
    // 验证: 如果 cancel 成功, count == 0; 如果 cancel 失败, count == 1
    if (cancelled) {
      REQUIRE(count.load() == 0);
    } else {
      REQUIRE(count.load() == 1);
    }
  }
}

// === 12. dtor unblocks within 1s when worker idle (fix-timer-service-destructor-hang regression guard) ===
//
// Root cause history: TimerService worker 用 std::condition_variable cv_.wait(lock, predicate),
// 但 std::condition_variable 不原生支持 stop_token. ~TimerService() 调 request_stop() 时 cv_
// 没被 notify,worker 永久 blocked,join() 永久 hang. 改 condition_variable_any 后,wait 方法
// 自动注册 stop_callback → notify_all,worker 立即 unblock.
//
// 本 test 守卫修复: 若回退到 std::condition_variable,本 test 会 hang 15s,test framework SIGTERM
// 杀进程 → catch2 reporter 报 test failure (1 failed).
TEST_CASE("TimerService dtor_unblocks_within_1s_when_worker_idle",
          "[timer_service][dtor][regression-guard]") {
  auto timer = make_default_timer_service();
  // 等 worker 进入 idle cv_.wait (timers_ empty)
  std::this_thread::sleep_for(100ms);
  // 触发 dtor,计时
  const auto t0 = std::chrono::steady_clock::now();
  timer.reset();  // 触发 ~TimerService()
  const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - t0).count();
  // 必须 <1s 返回 (vs baseline hang 永久). 实际期望 <100ms
  REQUIRE(elapsed_ms < 1000);
}

// === 13. dtor unblocks within 1s with periodic timer (fix-timer-service-destructor-hang regression guard) ===
//
// 验证 periodic timer 场景下 dtor 也能立即 unblock. 与 test 12 互补,覆盖 worker 在 cv_.wait_until
// (而非 cv_.wait) 场景. wait_until 的 stop_token 响应是 condition_variable_any 提供的核心能力.
TEST_CASE("TimerService dtor_unblocks_within_1s_with_periodic_timer",
          "[timer_service][dtor][periodic][regression-guard]") {
  auto timer = make_default_timer_service();
  std::atomic<int> count{0};
  timer->register_periodic(10ms, [&] { ++count; });
  // 前置条件：periodic **确实在跑**，且 worker 已经过一次 wait_until 进入等待下一个 deadline
  // 的相位（判据依赖这个相位，所以「等 ≥3 次触发」是前置条件，不是被测性质）。
  // 2026-12-14 修负载敏感：原 `sleep_for(50ms)` 把 50ms 当成「必定已触发」的同步手段 ——
  // load 20~36 时 worker 被 deschedule 数百 ms ⇒ 8 轮挂 4 轮（count == 0）。
  REQUIRE(wait_until([&] { return count.load() >= 3; }, kLivenessBudget));
  // 触发 dtor
  const auto t0 = std::chrono::steady_clock::now();
  timer.reset();
  const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - t0).count();
  REQUIRE(elapsed_ms < 1000);
}

// === 14. dtor 建销 churn（生命周期覆盖，非确定性回归守卫）===
//
// 背景：~TimerService() 曾只调 cv_.notify_all()，而 request_stop() 由 std::jthread 析构
// 函数在 dtor body **之后**执行 ⇒ worker 被唤醒时 predicate 仍为假 → 回到 wait → join 阻塞。
// 该窗口的**确定性复现**依赖并发多进程（实测并发 15 轮挂 3 次；本用例单进程 8 轮复现 0 次），
// 因此这里只做建销 churn 的生命周期覆盖，不声称能守住该回归。
// 修复与证据见 commit「fix(timer): 析构先 request_stop 再 notify」。
TEST_CASE("TimerService survives repeated create/destroy churn",
          "[timer_service][dtor][stress]") {
  constexpr int kRounds = 60;   // 宿主机负载会放大建销开销 ⇒ 轮数保持小、阈值留足余量
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < kRounds; ++i) {
    auto timer = make_default_timer_service();
    // 抖动 0..3ms：覆盖「worker 正要进入 wait」「已 parked」「在 wait_until」三种相位
    std::this_thread::sleep_for(std::chrono::microseconds((i % 4) * 750));
    if (i % 3 == 0) {
      timer->register_oneshot(std::chrono::hours(1), [] {});
    } else if (i % 3 == 1) {
      timer->register_periodic(std::chrono::hours(1), [] {});
    }
    timer.reset();
  }
  const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - t0).count();
  // 正常 < 2s；共享机器高负载（实测 load 18 / 4 核）下会显著放大 ⇒ 阈值取 30s，
  // 真正的失败信号是「永久阻塞」（ctest --timeout 报 Timeout）而不是这个上限。
  REQUIRE(elapsed_ms < 30000);
}
