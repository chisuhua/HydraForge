// tests/test_temporal_agent_signal_callback.cpp
// 功能描述：WorkflowCallbackChannel 测试 - Signal 双向通信 (long-poll)
//          验证 Workflow -> Agent 信号传递 + 多信号 + 异常隔离 + 停止清理
// 设计依据：openspec/changes/pkgm-temporal-agent/tasks.md §7.2
//          .rddf/plans/pkgm-temporal-agent.md Task 2
// 作者：pkgm-temporal-agent Phase 2
// 最后修改日期：2026-07-28

#include "catch_amalgamated.hpp"

#include "workflow_callback_channel.h"
#include "temporal_client.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

using json = nlohmann::json;
using namespace pdk_temporal_agent;

// 事件驱动等待（2026-12-14 修负载敏感）：本文件所有 case 等的是「50ms 周期的 polling tick
// 把已入队的信号消费掉」。原先用 `sleep_for(150ms)` 当同步手段 —— 等价于假设 tick 一定在
// 3 个周期内被调度到。共享机器上该假设不成立：本机实测（load 20~36，4 核上另有编译任务）
// 同一个二进制 8 轮挂 3 轮（:71 proceed==2 / :111 ok_count==1，实测都是 0 ⇒ 信号还在队列里，
// 不是丢信号）。
// ⇒ 判据形态换成「等到事件（或真的等到预算耗尽 ⇒ 真回归）+ stop() 之后做语义断言」。
// stop() 的 in-flight barrier 提供 happens-before ⇒ 最终读数不需要额外同步；等待期间为了
// 避免与 timer 线程的数据竞争，被轮询的计数器一律用 atomic / mutex。
// 预算 5s：远大于任何调度抖动，仍远小于 ctest 单测超时；happy path 一命中即返回。
constexpr auto kLivenessBudget = std::chrono::milliseconds(5000);

template <typename Pred>
static bool wait_until(Pred&& pred) {
  const auto deadline = std::chrono::steady_clock::now() + kLivenessBudget;
  while (std::chrono::steady_clock::now() < deadline) {
    if (pred()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return pred();
}

// 辅助: 创建 backend + 启动 workflow (供信号测试)
static std::shared_ptr<InMemoryTemporalBackend> make_backend_with_wf(
    const std::string& wf_id) {
  auto backend = std::make_shared<InMemoryTemporalBackend>();
  backend->start_workflow_async("TestWorkflow", "task-queue", "{}", wf_id);
  return backend;
}

TEST_CASE("WorkflowCallbackChannel: receives Signal from Workflow (long-poll)",
          "[temporal_agent][signal]") {
  const std::string wf_id = "wf-signal-001";
  auto backend = make_backend_with_wf(wf_id);

  WorkflowCallbackChannel channel(wf_id);
  std::mutex received_mu;
  std::vector<json> received;
  channel.on_signal("ready_to_proceed", [&](const json& payload) {
    std::lock_guard<std::mutex> lock(received_mu);
    received.push_back(payload);
  });

  channel.start_polling(backend);
  backend->emit_signal(wf_id, "ready_to_proceed", {{"step", 1}});
  REQUIRE(wait_until([&] {
    std::lock_guard<std::mutex> lock(received_mu);
    return received.size() >= 1;
  }));
  channel.stop();

  std::lock_guard<std::mutex> lock(received_mu);
  REQUIRE(received.size() == 1);  // 恰好一次（重复投递会 > 1）
  REQUIRE(received[0]["step"] == 1);
}

TEST_CASE("WorkflowCallbackChannel: multiple handlers for different signals",
          "[temporal_agent][signal]") {
  const std::string wf_id = "wf-signal-002";
  auto backend = make_backend_with_wf(wf_id);

  WorkflowCallbackChannel channel(wf_id);
  std::atomic<int> proceed_count{0};
  std::atomic<int> cancel_count{0};

  channel.on_signal("ready_to_proceed", [&](const json&) { ++proceed_count; });
  channel.on_signal("cancel", [&](const json&) { ++cancel_count; });

  channel.start_polling(backend);
  backend->emit_signal(wf_id, "ready_to_proceed", {{"v", 1}});
  backend->emit_signal(wf_id, "cancel", {{"reason", "user"}});
  backend->emit_signal(wf_id, "ready_to_proceed", {{"v", 2}});
  REQUIRE(wait_until([&] {
    return proceed_count.load() >= 2 && cancel_count.load() >= 1;
  }));
  channel.stop();

  REQUIRE(proceed_count.load() == 2);  // 每个信号恰好一次（重复投递会 > 2 / > 1）
  REQUIRE(cancel_count.load() == 1);
}

TEST_CASE("WorkflowCallbackChannel: stop terminates polling thread cleanly",
          "[temporal_agent][signal]") {
  const std::string wf_id = "wf-signal-003";
  auto backend = make_backend_with_wf(wf_id);

  WorkflowCallbackChannel channel(wf_id);
  channel.on_signal("noop", [](const json&) {});

  channel.start_polling(backend);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  channel.stop();

  // 析构不阻塞即证明 thread 已 join
  REQUIRE(true);
}

TEST_CASE("WorkflowCallbackChannel: handler exception does not crash poll loop",
          "[temporal_agent][signal]") {
  const std::string wf_id = "wf-signal-004";
  auto backend = make_backend_with_wf(wf_id);

  WorkflowCallbackChannel channel(wf_id);
  std::atomic<int> ok_count{0};

  channel.on_signal("bad", [](const json&) {
    throw std::runtime_error("handler boom");
  });
  channel.on_signal("good", [&](const json&) { ++ok_count; });

  channel.start_polling(backend);
  backend->emit_signal(wf_id, "bad", {});
  backend->emit_signal(wf_id, "good", {});
  REQUIRE(wait_until([&] { return ok_count.load() >= 1; }));
  channel.stop();

  // bad handler 抛异常后, good 仍应被处理 (异常隔离)
  REQUIRE(ok_count.load() == 1);
}

TEST_CASE("WorkflowCallbackChannel: multiple signals in sequence",
          "[temporal_agent][signal]") {
  const std::string wf_id = "wf-signal-005";
  auto backend = make_backend_with_wf(wf_id);

  WorkflowCallbackChannel channel(wf_id);
  std::mutex steps_mu;
  std::vector<int> steps;

  channel.on_signal("step_done", [&](const json& payload) {
    std::lock_guard<std::mutex> lock(steps_mu);
    steps.push_back(payload["n"].get<int>());
  });

  channel.start_polling(backend);
  for (int i = 1; i <= 5; ++i) {
    backend->emit_signal(wf_id, "step_done", {{"n", i}});
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
  }
  // 等 5 个信号都被消费（信号入队后跨若干 tick 才被取走；不用固定 100ms 猜）
  REQUIRE(wait_until([&] {
    std::lock_guard<std::mutex> lock(steps_mu);
    return steps.size() >= 5;
  }));
  channel.stop();

  std::lock_guard<std::mutex> lock(steps_mu);
  REQUIRE(steps.size() == 5);
  REQUIRE(steps[0] == 1);
  REQUIRE(steps[4] == 5);
}
