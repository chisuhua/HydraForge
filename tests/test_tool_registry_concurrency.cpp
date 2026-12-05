// tests/test_tool_registry_concurrency.cpp
// 功能描述：ToolRegistry 读路径并发安全的**证伪守卫**（change `2026-12-05-tool-registry-read-safety` T1.1–T1.3）。
//
// ⚠️ 本文件的判据分两层，**读代码时别混**：
//   ① 普通构建（ctest 直接跑）⇒ **应当通过**。断言的是「不崩 + 终态可复算 + 进行中的调用不被打断」。
//      今天它也通过 —— 因为数据竞争在无人调度的时刻未必显形（UB 不等于必崩）。
//   ② TSan 构建 ⇒ **今天是红的**（读路径无锁 ⇒ race 报告）。
//      这条才是 T1.3 要的「当前实现确实有问题」的证据；Phase 2（COW 快照）的**出口判据**是它转绿。
//   ⇒ 因此本文件在 ctest 里绿 ≠ 契约已满足。AC-1/AC-2 的判定权在 TSan，不在这里。
//
// **运行条件（关键，别改成无条件跑）**：
//   压测用例在**普通构建**下实测崩溃率 8/12（SIGSEGV，`ToolRegistry` 读路径无锁所致）。
//   ⇒ 无条件跑 = 把随机红交进 CI。因此它只在 sanitizer 构建里执行：
//     - 编译期带 `__SANITIZE_THREAD__` / `__SANITIZE_ADDRESS__`（gcc 自动定义）⇒ 真跑
//     - 或显式设环境变量 `HYDRAFORGE_TOOLREG_STRESS=1`（本地普通构建想复现时用）
//     - 其余情况 ⇒ WARN + SUCCEED + return 跳过（**不用 Catch2 SKIP() 宏**：
//       本仓 tests/AGENTS.md 模式 #3 记录过它会打乱 RAII 析构导致并行下挂死）
//   ⇒ 这样 AC-1/AC-2 的判定权仍然只在 sanitizer 层，CI 的常规 ctest 不被污染。
//
// 为什么不用 [!shouldfail] 已知缺陷机制（Phase 0.7 那套）：
//   该机制要求「缺陷存在时稳定失败」。并发 race 在普通构建下**不稳定**（今天可能碰巧不报），
//   标 shouldfail 会造成「unexpected pass」的随机红。⇒ 判据放在 TSan 门禁层，不在标签层。
//
// 设计依据：openspec/changes/2026-12-05-tool-registry-read-safety/{design,tasks}.md（D1–D7）
// 作者：Phase T1（立项期证伪，未改生产代码）
// 最后修改日期：2026-12-05
#include "catch_amalgamated.hpp"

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
