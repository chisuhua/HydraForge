// tests/test_tool_registry_concurrency.cpp
// 功能描述：ToolRegistry 读路径并发安全的**证伪守卫**（change `2026-12-05-tool-registry-read-safety` T1.1–T1.3）。
//
// ⚠️ 本文件的判据分两层，**读代码时别混**：
//   ① 普通构建（ctest 直接跑）⇒ 通过。断言「不崩 + 终态可复算 + 进行中的调用不被打断」。
//      ⚠️ 但它在**修复前也会通过**（数据竞争不必然显形 ⇒ UB ≠ 必崩），
//      所以**普通构建绿不等于契约成立**。
//   ② TSan / ASan 构建 ⇒ **判定权在这里**。
//      Phase 1（修复前，2026-12-05）实测：TSan **112 条 data race**（rc=66）、
//      ASan **heap-use-after-free**、普通构建 24 次采样 7 次 SIGSEGV。
//      Phase 2（COW 快照，2026-12-07）实测：TSan **0 race**、ASan **0 报错**（817 断言全过）。
//      负向对照三组全部实测变红：M1 读侧不持锁 ⇒ 391 race；M2 写者就地改快照 ⇒ 64 race；
//      M3 调用前释放快照引用 ⇒ ASan heap-use-after-free。
//      ⇒ AC-1/AC-2 的判定权在 TSan，AC-3 的在 ASan，都不在这个文件的普通构建里。
//
// **运行条件（关键，别改成无条件跑）**：
//   压测用例在**修复前的普通构建**下实测崩溃率 8/12（SIGSEGV，读路径无锁所致）。
//   修复后普通构建已不再崩，但门控**保留**：理由不是"它还会崩"，而是
//   ① 无条件跑一个 4×4 线程压测会拖慢每一次 CI，而它的判定价值只在 sanitizer 层；
//   ② 一旦将来有人把读路径改回裸访问，普通构建下的崩溃**不稳定**，
//      靠普通构建当门禁会给出假安心（"今天没崩"≠"没 race"）。
//   ⇒ 执行条件仍然是：
//     - 编译期带 `__SANITIZE_THREAD__` / `__SANITIZE_ADDRESS__`（gcc 自动定义）⇒ 真跑
//     - 或显式设环境变量 `HYDRAFORGE_TOOLREG_STRESS=1`（本地想复现时用）
//     - 其余情况 ⇒ WARN + SUCCEED + return 跳过（**不用 Catch2 SKIP() 宏**：
//       本仓 tests/AGENTS.md 模式 #3 记录过它会打乱 RAII 析构导致并行下挂死）
//
// AC-5（计时）判据**只在普通构建断言**：sanitizer 把耗时放大约 50×，
//   拿它判"生产热路径有没有变慢"是错误的判据来源（详见 timing_gate_applies 注释）。
//
// 为什么不用 [!shouldfail] 已知缺陷机制（Phase 0.7 那套）：
//   该机制要求「缺陷存在时稳定失败」。并发 race 在普通构建下**不稳定**（今天可能碰巧不报），
//   标 shouldfail 会造成「unexpected pass」的随机红。⇒ 判据放在 TSan 门禁层，不在标签层。
//
// 设计依据：openspec/changes/2026-12-05-tool-registry-read-safety/{design,tasks}.md（D1–D7）
// 作者：Phase T1（立项期证伪）+ Phase 2/3/4（COW 落地与守卫）
// 最后修改日期：2026-12-07
#include "catch_amalgamated.hpp"

#include <algorithm>
#include <atomic>
#include <barrier>
#include <cstdlib>
#include <chrono>
#include <cstdlib>
#include <string>
#include <type_traits>
#include <thread>
#include <unordered_set>
#include <vector>

#include "common/tools/registry.h"

using nlohmann::json;

namespace {

/// 本条压测是否应当真正执行（见文件头的运行条件）。
bool stress_should_run() {
#if defined(__SANITIZE_THREAD__) || defined(__SANITIZE_ADDRESS__)
  return true;  // sanitizer 构建：这就是 AC-1/AC-2 的门禁现场
#else
  const char* forced = std::getenv("HYDRAFORGE_TOOLREG_STRESS");
  return forced != nullptr && std::string(forced) == "1";
#endif
}

/// AC-5 的**计时**判据是否适用。
/// ⚠️ 只在普通构建适用：TSan/ASan 会把一切放大一到两个数量级（实测本用例
/// 单次 list_metadata() 从 ~78 µs 涨到 ~4.5 ms），拿绝对阈值或比值去判"生产热路径
/// 有没有变慢"是**错的判据来源**。sanitizer 层的判据是 AC-1/AC-2/AC-3，不是 AC-5。
/// ⇒ sanitizer 下本用例只**报数**不断言（数字仍然留档，便于对照）。
bool timing_gate_applies() {
#if defined(__SANITIZE_THREAD__) || defined(__SANITIZE_ADDRESS__)
  return false;
#else
  return true;
#endif
}

/// 每个写线程独占的名字前缀 ⇒ 不依赖跨线程的注册顺序，终态可复算。
std::string key_for(int writer, int round) {
  return "w" + std::to_string(writer) + "/tool-" + std::to_string(round);
}

agenticdsl::ToolMetadata make_meta(const std::string& name) {
  agenticdsl::ToolMetadata meta{};
  meta.name = name;
  meta.description = "concurrency probe";
  meta.domain = "probe";
  // ReadOnly + 默认 approval ⇒ 不触发 `register_tool_function` 的
  // 「危险类别却免审批」校验（registry.cpp:100-112），本用例只测并发，不测策略。
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.input_schema = json{{"type", "object"}};
  return meta;
}

// 逐次调用耗时的**中位数**（纳秒）。
//
// ⚠️ 为什么不用「批均值 × best-of-N」（2026-12-14 改）：批均值口径下，**一次**
// deschedule 就把整批的平均值抬高（共享机 load 28 实测：单次 ≈140µs，
// 一次 700ms deschedule ⇒ 批均值 ≈970µs ⇒ 比值判据假红）。
// 逐次采样取中位数 ⇒ 一次 deschedule 只污染 1 个样本 ⇒ 阈值不必放宽。
double median_of(std::vector<double> samples) {
  if (samples.empty()) return 0.0;
  std::sort(samples.begin(), samples.end());
  const std::size_t mid = samples.size() / 2;
  if (samples.size() % 2 == 1) return samples[mid];
  return (samples[mid - 1] + samples[mid]) / 2.0;
}

}  // namespace

TEST_CASE("ToolRegistry concurrent read/write does not crash and converges predictably",
          "[tool-registry][concurrency][tsan-gate]") {
  // 规模刻意做小（<100 项），贴近真实工具表：本仓现状是内置 3 + 插件数十 + MCP N。
  // 写线程数与读线程数相等 ⇒ 读不会把写饿死，反向亦然，两个方向都有机会暴露 race。
  constexpr int kWriters = 4;
  constexpr int kReaders = 4;
  constexpr int kRounds = 200;

  if (!stress_should_run()) {
    WARN("skipped in a non-sanitizer build: measured SIGSEGV rate 8/12 on the current "
         "implementation; run under TSan/ASan or set HYDRAFORGE_TOOLREG_STRESS=1 to reproduce");
    SUCCEED("concurrency stress gated to sanitizer builds");
    return;
  }

  agenticdsl::ToolRegistry registry;
  std::atomic<bool> stop{false};
  std::atomic<int> readers_observing{0};
  std::barrier go(kWriters + kReaders);

  std::vector<std::thread> writers;
  writers.reserve(kWriters);
  for (int w = 0; w < kWriters; ++w) {
    writers.emplace_back([&registry, w, &go, &stop]() {
      go.arrive_and_wait();
      for (int round = 0; round < kRounds && !stop.load(std::memory_order_relaxed); ++round) {
        const std::string name = key_for(w, round);
        try {
          // 每个 round 唯一名字 ⇒ 不会撞 already-registered 校验
          registry.register_tool_function(name, make_meta(name),
                                          [](const std::unordered_map<std::string, std::string>&) {
                                            return json{{"ok", true}};
                                          });
        } catch (const std::exception&) {
          // 策略校验或重名失败都不是本用例关心的事（也不得让线程逃逸异常 ⇒ 会 terminate）
          continue;
        }
        if (round % 3 == 0) {
          // 注销刚注册的那个：制造「读者正在遍历、容器正在缩」的窗口
          try {
            registry.unregister_tool_function(name);
          } catch (const std::exception&) {
          }
        }
      }
    });
  }

  std::vector<std::thread> readers;
  readers.reserve(kReaders);
  for (int r = 0; r < kReaders; ++r) {
    readers.emplace_back([&registry, &go, &stop, &readers_observing, r]() {
      go.arrive_and_wait();
      ++readers_observing;
      while (!stop.load(std::memory_order_relaxed)) {
        // 四种读法混着来 —— 全部是 registry.cpp 里当前**不加锁**的路径
        (void)registry.list_metadata();   // :185 遍历整张 metadata 表（harness 每轮走这条）
        (void)registry.list_tools();      // :86  遍历 tools_ + llm_tools_
        (void)registry.has_tool(key_for(r % 4, 1));  // :69
        (void)registry.call_tool(key_for(r % 4, 2), {});  // :73 查到后调用 handler
      }
    });
  }

  // 写线程跑完就收尾；读线程靠 stop 标志退出（不用 detach ⇒ 无悬垂引用面）
  for (auto& t : writers) t.join();
  // 给读线程留出至少一轮的机会，避免"写完就停"导致读者几乎没跑
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  stop.store(true, std::memory_order_relaxed);
  for (auto& t : readers) t.join();

  // ① 无崩溃、无线程逃逸 ⇒ 能走到这里本身就是断言
  SUCCEED("survived concurrent read/write without crash or exception escape");

  // ② 终态可复算：写线程全部结束后，每个 writer 的 round 0..kRounds-1 中
  //    只有 round%3!=0 的那些留在表里（round%3==0 的被自己注销）。
    //    ⇒ 期望 = 4 * (200 - ceil(200/3)) = 4 * 133
  const auto final_meta = registry.list_metadata();
  std::size_t expected = 0;
  for (int w = 0; w < kWriters; ++w) {
    for (int round = 0; round < kRounds; ++round) {
      if (round % 3 != 0) ++expected;
    }
  }
  // 内置 3 个工具（web_search / get_weather / calculate）也在表里
  const std::size_t builtin = 3;
  CHECK(final_meta.size() == expected + builtin);

  // ③ 一致性：留下的必须都是"该留的"，消失的必须都是"该注销的"
  std::unordered_set<std::string> present;
  for (const auto& [name, meta] : final_meta) {
    (void)meta;
    present.insert(name);
  }
  for (int w = 0; w < kWriters; ++w) {
    for (int round = 0; round < kRounds; ++round) {
      const std::string name = key_for(w, round);
      if (round % 3 == 0) {
        CHECK_FALSE(present.count(name) > 0);  // 注销掉的不得复活
      } else {
        CHECK(present.count(name) > 0);        // 未注销的不得丢失
      }
    }
  }

  // ④ 读线程确实观察到过内容（防止"读线程一秒都没跑"造成假过的守卫）
  CHECK(readers_observing.load() == kReaders);
}

TEST_CASE("ToolRegistry handler survives a concurrent unregister while executing",
          "[tool-registry][concurrency][tsan-gate][ac3]") {
  // AC-3：进行中的调用不被并发注销打断（COW 相对 shared_mutex 方案的关键收益）。
  // 本用例在**普通构建**下也应绿；ASan 层的判定（无 heap-use-after-free）见 tasks T4.1。
  if (!stress_should_run()) {
    // 本条在普通构建下**会假过**（803 断言场景同理）：UAF 只有 ASan 报得出来。
    WARN("skipped in a non-sanitizer build: heap-use-after-free is only observable under "
         "ASan (normal build passes vacuously)");
    SUCCEED("UAF guard gated to sanitizer builds");
    return;
  }

  agenticdsl::ToolRegistry registry;
  constexpr const char* kName = "slow/while-unregister";

  std::atomic<bool> handler_entered{false};
  std::atomic<bool> allow_return{false};
  registry.register_tool_function(kName, make_meta(kName),
                                  [&](const std::unordered_map<std::string, std::string>&) {
                                    handler_entered.store(true, std::memory_order_release);
                                    // handler 执行期间等待：制造「正在跑 std::function」的窗口
                                    while (!allow_return.load(std::memory_order_relaxed)) {
                                      std::this_thread::sleep_for(std::chrono::milliseconds(1));
                                    }
                                    return json{{"ok", true}, {"finished", true}};
                                  });

  json result;
  std::atomic<bool> done{false};
  std::thread caller([&]() {
    result = registry.call_tool(kName, {});
    done.store(true, std::memory_order_release);
  });

  // 等 handler 真的进去了，再注销它
  while (!handler_entered.load(std::memory_order_acquire)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  registry.unregister_tool_function(kName);

  // 注销之后才允许 handler 返回：若实现把 handler 从被删的容器里裸引用，
  // 这里就会踩到已析构对象（ASan 下报 heap-use-after-free）
  allow_return.store(true, std::memory_order_release);
  caller.join();

  REQUIRE(done.load(std::memory_order_acquire));
  // 语义：**以 call 的结果为准**（design D5 的 TOCTOU 声明 —— 已注销不影响进行中的调用）
  CHECK(result.value("finished", false));
  CHECK_FALSE(registry.has_tool(kName));  // 注销确实生效了
}

TEST_CASE("ToolRegistry remains moveable (guards the unique_ptr<mutex> constraint)",
          "[tool-registry][concurrency][movable]") {
  // 硬约束 2：`registry.h:93` 用 `unique_ptr<std::mutex>` 就是为了保住可移动性，
  // 实测有依赖（test_agent_composition.cpp:28 的 return registry;、
  // test_pdk_chat_session_protocol_labeling.cpp:147/176 的按值接收）。
  // Phase 2 若有人把新加的锁写成裸 std::mutex，这条会在**编译期**变红。
  static_assert(std::is_move_constructible<agenticdsl::ToolRegistry>::value,
                "ToolRegistry must stay move-constructible: registry.h stores the mutation lock as "
                "unique_ptr<mutex> precisely so the type stays movable (see tasks.md ⓪ hard "
                "constraint 2)");
  static_assert(std::is_move_assignable<agenticdsl::ToolRegistry>::value,
                "ToolRegistry must stay move-assignable");

  agenticdsl::ToolRegistry source;
  source.register_tool_function("mv/tool", make_meta("mv/tool"),
                                [](const std::unordered_map<std::string, std::string>&) {
                                  return json{{"ok", true}};
                                });
  agenticdsl::ToolRegistry moved = std::move(source);
  CHECK(moved.has_tool("mv/tool"));
  CHECK(moved.call_tool("mv/tool", {}).value("ok", false));
  SUCCEED("move preserved registry contents");
}

TEST_CASE("ToolRegistry hot read path stays cheap after COW (AC-5 before/after numbers)",
          "[tool-registry][concurrency][ac5]") {
  // design D3 的代价主张：读侧只多「一次 shared_ptr 拷贝 + 一次极短临界区」。
  // 本用例给**可复算的数字**，不接受"应该差不多"（tasks.md T3.4）。
  // 规模取 200 项（内置 3 + 插件数十 + MCP N 的上界估计），遍历整张 metadata 表
  // ⇒ 这正是 harness 每轮 build_tool_declarations() 走的那条路。
  constexpr int kTools = 200;
  constexpr int kIterations = 3000;

  agenticdsl::ToolRegistry registry;
  for (int i = 0; i < kTools; ++i) {
    const std::string name = "ac5/tool-" + std::to_string(i);
    registry.register_tool_function(name, make_meta(name),
                                    [](const std::unordered_map<std::string, std::string>&) {
                                      return json{{"ok", true}};
                                    });
  }

  // ⚠️ **估计量 = 每次调用的中位数**（2026-12-14 改，原为「5 轮批均值取最小」）：
  //   批均值口径下，**一次** deschedule 就会把整批 3000 次的平均值抬高
  //   （实测共享机 load 28 时：单次调用 ≈ 140µs，但一次 700ms 的 deschedule
  //   把批均值抬到 ≈ 970µs ⇒ 比值判据 `best_ns < raw_ns * 2.0` 假红，
  //   2026-12-14 被 commit 门禁拦下）。
  //   逐次采样取**中位数** ⇒ 一次 deschedule 只污染 1 个样本（3000 个中的 1 个），
  //   中位数不受影响 ⇒ 判据在重负载下同样成立，且**没有放宽任何阈值**。
  //   逐次采样的开销可忽略（每次多 2 次 clock 读 ≈ 40ns vs 单次调用 ≈ 140µs）。
  std::vector<double> reg_samples;
  reg_samples.reserve(kIterations);
  std::size_t rows = 0;
  for (int i = 0; i < kIterations; ++i) {
    const auto s = std::chrono::steady_clock::now();
    const auto meta = registry.list_metadata();
    rows = meta.size();
    reg_samples.push_back(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - s)
            .count());
  }
  double best_ns = median_of(reg_samples);

  REQUIRE(rows == static_cast<std::size_t>(kTools) + 3);  // +3 = 内置工具
  INFO("list_metadata() 每项=" << (kTools + 3) << " · 单次耗时 ≈ " << best_ns << " ns");

  // sanitizer 下只报数、不断言（见 timing_gate_applies 的注释：那类数字不是 AC-5 的判据来源）
  const bool timed = timing_gate_applies();
  if (!timed) {
    WARN("AC-5 计时判据在 sanitizer 构建下不适用（实测放大 ~50×）⇒ 数字已报，断言跳过");
  }

  // 绝对上界：整表拷贝是 O(N)，N=203 时单次不该超过 1 ms。
  // 这条不是为了"测快"，是为了抓住**量级**回归（比如误把锁做成跨遍历持有、
  // 或每次调用都重建快照 ⇒ 会慢一到两个数量级）。
  if (timed) CHECK(best_ns < 1.0e6);

  // 另一个可复算量：单线程 3000 次整表读的总耗时（ms），改前/改后各测一组。
  // ⚠️ 只**报数**，不断言（2026-12-13 修 flaky）：这是绝对时间，与并行环境强耦合 ——
  // 实测在 6 个 CPU 压力线程下可从常态涨到 >3000ms（ctest -j4 全量即等价场景）。
  // 绝对上界判据由下面两条承担且**不重复**：
  //   ① `best_ns < 1e6` —— 单次整表读的**量级**守卫（防病态实现：锁跨遍历持有 / 每次重建快照）
  //   ② `best_ns < raw_ns * 2.0` —— **同一次运行内的比值**，与机器快慢无关，是 AC-5 真正承重的那条
  // 本行的绝对 batch 时间不提供这两条之外的判别力 ⇒ 断言移除，数字保留供人工对照。
  const auto batch_start = std::chrono::steady_clock::now();
  for (int i = 0; i < kIterations; ++i) (void)registry.list_metadata();
  const auto batch_ms =
      std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() -
                                                            batch_start)
          .count() /
      1000.0;
  INFO("3000 次整表读总计 = " << batch_ms << " ms（报数不断言：绝对时间与并行度强耦合）");

  // === 成本分解（同一次运行内可比，不受"改前那个二进制"重编时序影响）===========
  // COW 相对旧实现只多两件事：① 一次 mutex lock/unlock ② 一次 shared_ptr 原子引用计数。
  // 整表拷贝（203 个 ToolMetadata，含 string / json / vector）才是主导项。
  // ⇒ 拿一个**同样规模**的裸 map 做对照组，量出"新增同步项"到底占多少。
  std::unordered_map<std::string, agenticdsl::ToolMetadata> raw;
  for (const auto& [name, meta] : registry.list_metadata()) raw.emplace(name, meta);
  REQUIRE(raw.size() == static_cast<std::size_t>(kTools) + 3);

  double raw_ns = 1e18;
  {
    std::vector<double> raw_samples;
    raw_samples.reserve(kIterations);
    for (int i = 0; i < kIterations; ++i) {
      const auto s = std::chrono::steady_clock::now();
      std::vector<std::pair<std::string, agenticdsl::ToolMetadata>> out;
      out.reserve(raw.size());
      for (const auto& [name, meta] : raw) out.emplace_back(name, meta);
      rows += out.size();
      raw_samples.push_back(
          std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - s)
              .count());
    }
    raw_ns = median_of(raw_samples);
  }
  INFO("对照（裸 map 同规模整表拷贝）≈ " << raw_ns << " ns ⇒ 新增同步项占比 ≈ "
                                        << (best_ns / raw_ns - 1.0) * 100.0 << "%");

  // 新增的「锁 + 引用计数」不得把热路径推高一档（>2× 就是量级回归，必须解释）。
  // 这条是**同一次运行内**的比值判据 ⇒ 与机器快慢无关，是 AC-5 真正承重的那条。
  if (timed) CHECK(best_ns < raw_ns * 2.0);
}

TEST_CASE("ToolRegistry has_tool is not a promise: call_tool result is authoritative (D5 TOCTOU)",
          "[tool-registry][concurrency][ac4][toctou]") {
  // design D5：本批**不修**跨调用原子性（修它要新增 API ⇒ 动 contract ⇒ 停下交回项）。
  // 但语义必须写死：`has_tool` 为 true 之后工具可能已被别的线程注销 ⇒
  // **以 call_tool 的结果为准**，而不是假装 has_tool 是承诺。
  // 这条是单线程可确定的写法（显式注销模拟"另一个线程赢了"），不靠时序赌。
  agenticdsl::ToolRegistry registry;
  const std::string name = "toctou/winner";
  registry.register_tool_function(name, make_meta(name),
                                  [](const std::unordered_map<std::string, std::string>&) {
                                    return json{{"ok", true}};
                                  });

  // 窗口之前：两者一致
  REQUIRE(registry.has_tool(name));
  CHECK(registry.call_tool(name, {}).value("ok", false));

  // 窗口之后：以 call 的结果为准（可读的 "Tool not found"，不是崩、不是静默成功）
  registry.unregister_tool_function(name);
  CHECK_FALSE(registry.has_tool(name));
  const json late = registry.call_tool(name, {});
  REQUIRE(late.contains("error"));
  CHECK(late["error"].get<std::string>().find("Tool not found") != std::string::npos);
  // 且失败不污染表：调用一个不存在的工具不得留下任何副作用
  CHECK(registry.list_tools().size() == 3);  // 只剩内置 3 个
}
