// tests/test_tool_parallel_execution.cpp
// ADR-0091 §二.3 / §二.7.1 / §二.7.2 + §五 V5：同一响应里多个工具调用**并行执行**。
//
// 判据（§五 V5，逐条对应下面的 case）：
//  - V5-1 mock 下 2 个各 200ms 的 sleep 工具在同一批次里返回 ⇒ **执行区间真的重叠**
//         （`max_in_flight == 2`，消融 == 1）。墙钟比值在共享机器上失去判别力
//         （实测依据见 case 内注释）⇒ 只报数不断言；
//  - V5-2 回填消息顺序 == 调用顺序（与完成先后无关）；
//  - V5-3 本批次每个 `tool_call_id` 恰好 1 条 start + 1 条 end（按 `args["tool_call_id"]` 配对，
//         **不断言**跨调用的事件发射顺序），且本地拒绝路径（未注册 / hidden / 审批拒绝）同样配对；
//  - V5-4 含 hook 的并行批次（hook 回调会被并发调用 ⇒ 测试侧用原子计数）；
//  - V5-5 审批回调串行化：外层审批持锁期间同线程重入内层审批**不得**自死锁，
//         且每线程的「当前调用」在内层返回后**恢复**成外层（不是 nullptr）；
//  - V5-6 嵌套守卫的跨代际播种：worker 继承父线程的深度预算与调用栈
//         （不播种 ⇒ 深度预算清零 ⇒ 可跨代际无限递归）。
#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/tools/tool_call_executor.h"
#include "agenticdsl/tools/tool_coordinator_seed.h"
#include "common/policy/policy_factory.h"
#include "common/tools/coordinator_backend.h"
#include "common/tools/registry.h"
#include "common/tools/tool_hook_registry.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;

agenticdsl::ToolMetadata make_meta(const std::string& name,
                                   agenticdsl::ToolCategory category =
                                       agenticdsl::ToolCategory::ReadOnly,
                                   agenticdsl::ToolExposure exposure =
                                       agenticdsl::ToolExposure::kDirect) {
  agenticdsl::ToolMetadata meta{};
  meta.name = name;
  meta.description = "parallel execution test tool";
  meta.domain = "test";
  meta.category = category;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.exposure = exposure;
  meta.input_schema = nlohmann::json{
      {"type", "object"},
      {"properties", {{"ms", {{"type", "string"}}}}}};
  return meta;
}

/// 并发探针：记录同时在飞的最大调用数（证明**真的**重叠执行过，而不只是比值凑巧）。
struct ConcurrencyProbe {
  std::atomic<int> in_flight{0};
  std::atomic<int> max_in_flight{0};

  void enter() {
    const int now = in_flight.fetch_add(1) + 1;
    int observed = max_in_flight.load();
    while (now > observed && !max_in_flight.compare_exchange_weak(observed, now)) {
    }
  }
  void leave() { in_flight.fetch_sub(1); }
  void reset() {
    in_flight.store(0);
    max_in_flight.store(0);
  }
};

/// 注册一个「睡 `args["ms"]` 毫秒」的工具（默认 10ms），返回 `{"slept": <ms>}`。
void add_sleep_tool(agenticdsl::ToolRegistry& registry, const std::string& name,
                    ConcurrencyProbe* probe = nullptr) {
  registry.register_tool_function(
      name, make_meta(name),
      [probe](const std::unordered_map<std::string, std::string>& args) {
        const auto it = args.find("ms");
        const int ms = (it == args.end() || it->second.empty()) ? 10 : std::stoi(it->second);
        if (probe != nullptr) probe->enter();
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        if (probe != nullptr) probe->leave();
        return nlohmann::json{{"slept", ms}};
      });
}

std::uint64_t elapsed_ms_since(std::chrono::steady_clock::time_point start) {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - start)
          .count());
}

agenticdsl::ToolCall sleep_call(const std::string& id, int ms) {
  return agenticdsl::ToolCall{id, "demo/sleep", "{\"ms\":\"" + std::to_string(ms) + "\"}"};
}

}  // namespace

TEST_CASE("V5-1 two 200ms tools in one batch run in parallel (overlap-observed)",
          "[tool-parallel][v5][timing]") {
  if (std::thread::hardware_concurrency() < 2) {
    WARN("single-core host: parallel timing assertion is not meaningful");
    SUCCEED("skipped timing assertions (hardware_concurrency < 2)");
    return;
  }

  ConcurrencyProbe probe;
  agenticdsl::ToolRegistry registry;
  add_sleep_tool(registry, "demo/sleep", &probe);

  // 预热（第一次调用含惰性初始化开销，不进基准）
  (void)agenticdsl::execute_tool_calls(registry, {sleep_call("warmup", 200)});

  // === 判据形态：同工作量的 parallel vs serial 比较（2026-12-14 修负载敏感）===
  // 原判据 `parallel_ms < single_ms * 1.5` 拿**两个不同工作量**比墙钟（1 个 sleep vs 2 个）。
  // 共享机器上这个比较系统性失真：parallel 那一次有**两个**线程要等唤醒，墙钟取两者的
  // max ⇒ 抖动被放大；single 那一次只有一个线程。本机实测（load 24~36，4 核）取 5 组
  // 交错配对的中位数比值仍在 1.58~1.67 —— 不是「个别尖峰」，是负载下的**系统性偏差**
  // ⇒ 该判据在共享机上无判别力（中位数也救不回来）。
  // ⇒ 改成与**同工作量**的串行批次比：parallel(2×200ms) vs serial(2×200ms)。两者都
  // 承受同一份调度暴露，差别只剩「是否重叠」⇒ 期望耗时差 = 一个 sleep（50%），
  // 实测余量按 25% 取（`parallel < 0.75 × serial`）。真被串行化时两者相等 ⇒ 红。
  // 三个数仍全部打印（INFO）供人工对照；`max_in_flight == 2/1` 是与负载无关的确定性信号。
  constexpr int kParallelSamples = 5;
  std::vector<std::uint64_t> parallel_ms_samples;
  std::vector<std::uint64_t> single_ms_samples;
  parallel_ms_samples.reserve(kParallelSamples);
  single_ms_samples.reserve(kParallelSamples);
  for (int i = 0; i < kParallelSamples; ++i) {
    // 报数用基线：单个 200ms 调用（1 个调用 ⇒ 无论如何都是串行）
    auto start = std::chrono::steady_clock::now();
    const auto single = agenticdsl::execute_tool_calls(registry, {sleep_call("s1", 200)});
    single_ms_samples.push_back(elapsed_ms_since(start));
    REQUIRE(single.all_ok());

    // 同一批次的 2 个 200ms 调用
    probe.reset();
    start = std::chrono::steady_clock::now();
    const auto parallel = agenticdsl::execute_tool_calls(
        registry, {sleep_call("p1", 200), sleep_call("p2", 200)});
    parallel_ms_samples.push_back(elapsed_ms_since(start));
    REQUIRE(parallel.all_ok());
    REQUIRE(probe.max_in_flight.load() == 2);  // 真的重叠过（确定性信号，与墙钟无关）
  }
  std::sort(parallel_ms_samples.begin(), parallel_ms_samples.end());
  std::sort(single_ms_samples.begin(), single_ms_samples.end());
  const auto parallel_median_ms = parallel_ms_samples[parallel_ms_samples.size() / 2];
  const auto single_median_ms = single_ms_samples[single_ms_samples.size() / 2];

  // 对照（消融）：parallel=false ⇒ 必须回到 ~2× 且**从不**重叠（`max_in_flight == 1`
  // 正是「两段执行区间不相交」的确定性证据）。取 3 组中位数。
  constexpr int kSerialSamples = 3;
  std::vector<std::uint64_t> serial_ms_samples;
  serial_ms_samples.reserve(kSerialSamples);
  for (int i = 0; i < kSerialSamples; ++i) {
    probe.reset();
    const auto start = std::chrono::steady_clock::now();
    const auto serial = agenticdsl::execute_tool_calls(
        registry, {sleep_call("s1", 200), sleep_call("s2", 200)}, "", nullptr, {}, {}, {},
        nullptr, agenticdsl::ToolCallProtocol::kUnset, /*parallel=*/false);
    serial_ms_samples.push_back(elapsed_ms_since(start));
    REQUIRE(serial.all_ok());
    REQUIRE(probe.max_in_flight.load() == 1);  // 确定性信号：两段执行区间**不相交**
  }
  std::sort(serial_ms_samples.begin(), serial_ms_samples.end());
  const auto serial_median_ms = serial_ms_samples[serial_ms_samples.size() / 2];

  // === 墙钟：**报数不断言**（2026-12-14），承重的是确定性信号 ===
  // 实测（本机 4 核，其它会话在编译，load 24~38）三条比值型判据全部失去判别力：
  //   · parallel/single 中位数比值 1.58~1.67（原判据阈值 1.5 ⇒ 必红）
  //   · parallel/serial 只省 16%（median single=202 / parallel=338 / serial=403）
  //   · 甚至「parallel 不慢于 serial」也为假（parallel=443 / serial=406）
  // 原因不是产品退化，而是**测量前提不成立**：并行批次有两个线程要等唤醒，墙钟取 max，
  // 抖动被放大；串行批次的两段 sleep 顺序执行、各自独占一个核。4 核机器上 load≈30 时
  // 没有空闲核，任何墙钟比值都只能测出负载。⇒ 删掉墙钟断言，数字全部打印供人工对照。
  //
  // 留下的是与负载无关的事实（**这也是 V5 真正的契约**）：
  //   `max_in_flight == 2` —— 并行批次里两段执行区间**真的重叠**（enter/leave 夹住 sleep，
  //   任何框架级串行化 —— 包括在工具调用外套全局锁 —— 都会让它变成 1）；
  //   `max_in_flight == 1` —— 消融对照：parallel=false 时**从不**重叠。
  // 这两条与机器快慢、核数、负载都无关。
  INFO("median single=" << single_median_ms << "ms parallel=" << parallel_median_ms
                        << "ms serial=" << serial_median_ms << "ms（墙钟报数不断言）");
}

TEST_CASE("V5-2 backfill order follows call order regardless of completion order",
          "[tool-parallel][v5][order]") {
  agenticdsl::ToolRegistry registry;
  add_sleep_tool(registry, "demo/sleep");

  // 慢的先发、快的后发 ⇒ 快的先完成；回填仍必须按调用顺序
  const std::vector<agenticdsl::ToolCall> calls = {sleep_call("slow", 250),
                                                   sleep_call("fast", 10)};
  const auto batch = agenticdsl::execute_tool_calls(registry, calls);
  REQUIRE(batch.all_ok());
  REQUIRE(batch.outcomes.size() == 2);
  REQUIRE(batch.tool_messages.size() == 2);

  REQUIRE(batch.outcomes[0].call.id == "slow");
  REQUIRE(batch.outcomes[1].call.id == "fast");
  REQUIRE(batch.tool_messages[0].tool_call_id == "slow");
  REQUIRE(batch.tool_messages[1].tool_call_id == "fast");
  // 槽位内容也必须是各自调用的结果（不是被先完成的那次填进来的）
  REQUIRE(batch.tool_messages[0].content.find("\"slept\":250") != std::string::npos);
  REQUIRE(batch.tool_messages[1].content.find("\"slept\":10") != std::string::npos);
}

TEST_CASE("V5-3 every call gets exactly one start and one end paired by tool_call_id",
          "[tool-parallel][v5][events]") {
  agenticdsl::ToolRegistry registry;
  add_sleep_tool(registry, "demo/sleep");
  // 需要审批的工具：未注入 gate ⇒ 默认拒绝（本地拒绝路径也必须有 start+end）
  registry.register_tool_function(
      "demo/guarded", make_meta("demo/guarded", agenticdsl::ToolCategory::ReadOnly,
                                agenticdsl::ToolExposure::kModelOnly),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"ok", true}};
      });

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  struct Seen {
    int starts = 0;
    int ends = 0;
    bool end_ok = false;
  };
  std::unordered_map<std::string, Seen> seen;
  bus->subscribe("tool.execution.start", [&](const agenticdsl::BusEvent& e) {
    seen[e.payload.data.value("tool_call_id", std::string{})].starts++;
  });
  bus->subscribe("tool.execution.end", [&](const agenticdsl::BusEvent& e) {
    auto& s = seen[e.payload.data.value("tool_call_id", std::string{})];
    s.ends++;
    s.end_ok = e.payload.data.value("ok", false);
  });

  const std::vector<agenticdsl::ToolCall> calls = {
      sleep_call("c-ok", 10),
      agenticdsl::ToolCall{"c-unknown", "demo/nope", "{}"},
      agenticdsl::ToolCall{"c-hidden", "demo/secret", "{}"},
      agenticdsl::ToolCall{"c-guarded", "demo/guarded", "{}"},
  };
  const auto hidden = [](const std::string& name) { return name == "demo/secret"; };
  const auto batch = agenticdsl::execute_tool_calls(registry, calls, "sess-v5",
                                                    bus.get(), hidden, {}, {}, nullptr);
  bus->wait_for_drain();

  REQUIRE(batch.outcomes.size() == 4);
  REQUIRE(batch.outcomes[0].ok());
  REQUIRE_FALSE(batch.outcomes[1].ok());   // 未注册
  REQUIRE_FALSE(batch.outcomes[2].ok());   // hidden ⇒ 按未注册处理
  REQUIRE_FALSE(batch.outcomes[3].ok());   // 审批默认拒绝

  // 配对：每个 tool_call_id 恰好 1 start + 1 end（**不**断言跨调用顺序）
  for (const auto& call : calls) {
    const auto it = seen.find(call.id);
    REQUIRE(it != seen.end());
    INFO("tool_call_id=" << call.id);
    REQUIRE(it->second.starts == 1);
    REQUIRE(it->second.ends == 1);
  }
  REQUIRE(seen.at("c-ok").end_ok);
  REQUIRE_FALSE(seen.at("c-unknown").end_ok);
}

TEST_CASE("V5-4 a parallel batch still applies pre/post hooks to every call",
          "[tool-parallel][v5][hooks]") {
  agenticdsl::ToolRegistry registry;
  add_sleep_tool(registry, "demo/sleep");

  agenticdsl::ToolHookRegistry hooks;
  std::atomic<int> pre_calls{0};
  std::atomic<int> post_calls{0};
  hooks.register_pre_hook(
      "demo/*",
      [&pre_calls](const agenticdsl::ToolMetadata&,
                   const agenticdsl::ToolCallContext&,
                   const std::unordered_map<std::string, std::string>&) {
        pre_calls.fetch_add(1);
        std::this_thread::sleep_for(20ms);
        return agenticdsl::PreHookResult{};
      },
      /*priority=*/0, agenticdsl::HookErrorPolicy::FailClosed);
  hooks.register_post_hook(
      "demo/*",
      [&post_calls](const agenticdsl::ToolMetadata&,
                    const agenticdsl::ToolCallContext&, const agenticdsl::ToolResult&) {
        post_calls.fetch_add(1);
        return agenticdsl::PostHookResult{};
      },
      /*priority=*/0, agenticdsl::HookErrorPolicy::FailClosed);

  auto policy = std::shared_ptr<agenticdsl::IExecutionPolicy>(
      agenticdsl::PolicyFactory::create(agenticdsl::PolicyMode::Yolo));
  agenticdsl::CoordinatorBackend backend(registry, policy, {}, nullptr, "sess-v5");
  backend.set_hook_registry(&hooks);

  const std::vector<agenticdsl::ToolCall> calls = {sleep_call("h1", 60), sleep_call("h2", 60),
                                                   sleep_call("h3", 60), sleep_call("h4", 60)};
  const auto batch = agenticdsl::execute_tool_calls(registry, calls, "sess-v5", nullptr, {},
                                                    {}, {}, &backend);
  REQUIRE(batch.all_ok());
  REQUIRE(pre_calls.load() == 4);
  REQUIRE(post_calls.load() == 4);
}

TEST_CASE("V5-5 approval callbacks serialize, re-enter without deadlock, and restore the tls call",
          "[tool-parallel][v5][approval]") {
  agenticdsl::ToolRegistry registry;
  for (const char* name : {"demo/outer", "demo/inner", "demo/after"}) {
    registry.register_tool_function(
        name, make_meta(name, agenticdsl::ToolCategory::ReadOnly,
                        agenticdsl::ToolExposure::kModelOnly),
        [](const std::unordered_map<std::string, std::string>&) {
          return nlohmann::json{{"ok", true}};
        });
  }

  std::vector<std::string> approvals;
  bool entry_call_matches = true;   // gate 入口看到的「当前调用」是否就是被审批的那次
  bool inner_ok = false;
  std::string restored_after_inner = "<unset>";
  // 同时处于 gate 内部的最大层数：== 2 才证明内层审批发生在**外层仍持锁时**
  // （即「同线程重入」这一形状真的被覆盖；普通 std::mutex 会在这里自死锁）
  int gate_depth = 0;
  int max_gate_depth = 0;

  auto policy = std::shared_ptr<agenticdsl::IExecutionPolicy>(
      agenticdsl::PolicyFactory::create(agenticdsl::PolicyMode::Yolo));
  agenticdsl::CoordinatorBackend* backend_ptr = nullptr;

  const agenticdsl::ToolApprovalGate gate = [&](const agenticdsl::ToolCall& call,
                                                const agenticdsl::ToolMetadata&) {
    ++gate_depth;
    if (gate_depth > max_gate_depth) max_gate_depth = gate_depth;
    const agenticdsl::ToolCall* current = agenticdsl::current_thread_tool_call();
    if (current == nullptr || current->id != call.id) entry_call_matches = false;
    approvals.push_back(call.id);
    if (call.id != "outer") {
      --gate_depth;
      return true;
    }
    // 同线程重入：外层审批**持锁期间**再执行一次也需审批的调用。
    // 用普通 std::mutex 这里会自死锁（§二.7.2 条款 1 的递归要求）。
    const agenticdsl::ToolCall inner{"inner", "demo/inner", "{}"};
    inner_ok = backend_ptr->execute(inner, make_meta("demo/inner", agenticdsl::ToolCategory::ReadOnly,
                                                     agenticdsl::ToolExposure::kModelOnly))
                   .ok;
    // 内层 execute 返回后，本线程的「当前调用」必须**恢复**成外层（不是 nullptr）。
    const agenticdsl::ToolCall* after = agenticdsl::current_thread_tool_call();
    restored_after_inner = after == nullptr ? std::string("<null>") : after->id;
    --gate_depth;
    return true;
  };

  agenticdsl::CoordinatorBackend backend(registry, policy, gate, nullptr, "sess-v5");
  backend_ptr = &backend;

  const auto batch = agenticdsl::execute_tool_calls(
      registry, {agenticdsl::ToolCall{"outer", "demo/outer", "{}"}}, "sess-v5", nullptr, {},
      {}, {}, &backend);
  REQUIRE(batch.outcomes[0].ok());
  REQUIRE(inner_ok);
  REQUIRE(entry_call_matches);
  REQUIRE(restored_after_inner == "outer");
  // 内层审批发生在 outer 的 gate **内部**（外层尚未返回）⇒ 两层同时位于 gate 中
  REQUIRE(max_gate_depth == 2);
  REQUIRE(approvals == std::vector<std::string>{"outer", "inner"});

  // 批次结束后同一实例再执行一次：不得读到上一批次的悬垂指针
  approvals.clear();
  const auto after = backend.execute(agenticdsl::ToolCall{"after", "demo/after", "{}"},
                                     make_meta("demo/after", agenticdsl::ToolCategory::ReadOnly,
                                               agenticdsl::ToolExposure::kModelOnly));
  REQUIRE(after.ok);
  REQUIRE(approvals == std::vector<std::string>{"after"});
  REQUIRE(entry_call_matches);
}

TEST_CASE("V5-6 workers inherit the parent's nesting budget and call stack",
          "[tool-parallel][v5][nesting]") {
  agenticdsl::ToolRegistry registry;
  add_sleep_tool(registry, "ns/a");
  add_sleep_tool(registry, "ns/b");

  auto policy = std::shared_ptr<agenticdsl::IExecutionPolicy>(
      agenticdsl::PolicyFactory::create(agenticdsl::PolicyMode::Yolo));
  agenticdsl::CoordinatorBackend backend(registry, policy, {}, nullptr, "sess-v5");

  const auto run = [&](const std::vector<agenticdsl::ToolCall>& calls) {
    return agenticdsl::execute_tool_calls(registry, calls, "sess-v5", nullptr, {}, {}, {},
                                          &backend);
  };

  // 对照（父线程不在任何嵌套里）⇒ 两个调用都成功
  REQUIRE(run({agenticdsl::ToolCall{"a", "ns/a", "{\"ms\":\"5\"}"},
               agenticdsl::ToolCall{"b", "ns/b", "{\"ms\":\"5\"}"}})
              .all_ok());

  // 1) 深度预算跨代际：父线程 depth=2 ⇒ worker 里第一次调用就被拒（>2）
  {
    agenticdsl::CoordinatorTlsSeed seed;
    seed.nesting_depth = 2;
    seed.active_call_stack = {"ns/x", "ns/y"};
    agenticdsl::CoordinatorTlsSeedScope scoped(seed);
    const auto batch = run({agenticdsl::ToolCall{"b", "ns/b", "{\"ms\":\"5\"}"}});
    REQUIRE_FALSE(batch.outcomes[0].ok());
    REQUIRE(batch.outcomes[0].result.meta["error_message"]
                .get<std::string>()
                .find("nesting depth") != std::string::npos);
  }

  // 2) 调用栈跨代际：父栈里已有 ns/a ⇒ worker 里再调 ns/a 被判 cycle
  {
    agenticdsl::CoordinatorTlsSeed seed;
    seed.nesting_depth = 1;
    seed.active_call_stack = {"ns/a"};
    agenticdsl::CoordinatorTlsSeedScope scoped(seed);
    const auto batch = run({agenticdsl::ToolCall{"a", "ns/a", "{\"ms\":\"5\"}"}});
    REQUIRE_FALSE(batch.outcomes[0].ok());
    REQUIRE(batch.outcomes[0].result.meta["error_message"]
                .get<std::string>()
                .find("cycle detected") != std::string::npos);
  }

  // 3) 播种作用域退出后父线程状态复原 ⇒ 同样的调用又能跑（不残留污染）
  REQUIRE(run({agenticdsl::ToolCall{"a", "ns/a", "{\"ms\":\"5\"}"}}).all_ok());
}