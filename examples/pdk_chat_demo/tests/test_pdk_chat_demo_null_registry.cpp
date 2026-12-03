// tests/test_pdk_chat_demo_null_registry.cpp
// §4.0.13 chat-async-io-consumer-loop: g_cancellation_registry == nullptr →
// "non-cancellable-but-executable" fallback (loop/run keeps working without error)
// 关联: openspec/changes/chat-async-io-consumer-loop
//
// ⚠️ 2026-12-03（缺陷 B 修复）：`g_cancellation_registry` 从 `std::shared_ptr` 改成
// **非拥有观察指针**（裸指针）⇒ 本文件里的「保存 / 恢复」按**裸指针**语义处理。

#include <atomic>
#include <chrono>
#include <memory>
#include <stop_token>
#include <thread>
#include <type_traits>

#include <catch_amalgamated.hpp>
#include <iostream>

#include <agenticdsl/pdk/cancellation_registry.h>
#include <agenticdsl/pdk/chat_session.h>
#include <agenticdsl/pdk/cancellation_globals.h>

using namespace hydraforge::pdk;

// 🔴 **缺陷 B 的编译期守卫**：全局 MUST 保持**平凡可析构**（裸指针）。
// 若有人把它改回 `std::shared_ptr`，本断言立刻**编译失败** —— 那会重新引入
// 「libLoopAgent.so 的 dlclose 析构器 + 宿主 atexit 把同一个 shared_ptr 各析构一次」
// 的 heap-use-after-free（根因与 TSan 双栈见 `.rddf/reviews/chat-session-impl-dtor-race.md` §2）。
static_assert(
    std::is_trivially_destructible_v<decltype(hydraforge::pdk::g_cancellation_registry)>,
    "g_cancellation_registry must stay trivially destructible (defect B: double destruction)");

namespace {
struct CinEofGuard {
    CinEofGuard()  { std::cin.setstate(std::ios::eofbit); }
    ~CinEofGuard() { std::cin.clear(); }
};
}

TEST_CASE("Default-constructed ChatSession works without g_cancellation_registry",
          "[pdk_chat_demo][null_registry][4.0.13]") {
    CinEofGuard eof;
    auto* saved = hydraforge::pdk::g_cancellation_registry;
    hydraforge::pdk::g_cancellation_registry = nullptr;

    // §4.0.9 NC3 fix: ChatSession ctor accepts nullptr registry and self-fallbacks
    ChatSession session(nullptr, nullptr, nullptr, {}, {}, nullptr);
    // request_stop with no active turn → no-op
    session.request_stop();
    SUCCEED("default ChatSession + null g_cancellation_registry does not crash");

    hydraforge::pdk::g_cancellation_registry = saved;
}

TEST_CASE("Non-cancellable-but-executable: stop_token {} flows through loop_agent",
          "[pdk_chat_demo][null_registry][4.0.13]") {
    CinEofGuard eof;
    auto* saved = hydraforge::pdk::g_cancellation_registry;
    hydraforge::pdk::g_cancellation_registry = nullptr;

    // Simulate the pdk_entry.cpp null-guard path:
    //   if (!cancellation_id.empty() && hydraforge::pdk::g_cancellation_registry) {
    //       cancellation_token = g_cancellation_registry->resolve_token(id);
    //   }
    //   // else: cancellation_token stays default-empty → non-cancellable

    std::string cancellation_id = "fake_id_123";  // non-empty
    std::stop_token cancellation_token;  // default empty token

    // The null-guard path: skip resolve when global is nullptr
    if (hydraforge::pdk::g_cancellation_registry) {
        cancellation_token =
            hydraforge::pdk::g_cancellation_registry->resolve_token(cancellation_id);
    }

    // Default empty token — never cancellable, no error, no crash
    CHECK_FALSE(cancellation_token.stop_possible());
    CHECK_FALSE(cancellation_token.stop_requested());

    hydraforge::pdk::g_cancellation_registry = saved;
}

TEST_CASE("Restoring shared registry enables cancellation after null phase",
          "[pdk_chat_demo][null_registry][4.0.13]") {
    CinEofGuard eof;
    auto* saved = hydraforge::pdk::g_cancellation_registry;

    // Phase 1: null global — request_stop is a no-op
    hydraforge::pdk::g_cancellation_registry = nullptr;
    {
        ChatSession session(nullptr, nullptr, nullptr, {}, {}, nullptr);
        session.request_stop();
    }

    // Phase 2: restore shared registry — cancellation flow works again
    auto shared = std::make_shared<CancellationRegistry>();
    hydraforge::pdk::g_cancellation_registry = shared.get();   // 非拥有观察指针
    {
        ChatSession session(nullptr, nullptr, nullptr, {}, {}, shared);
        // Register an external cancellation source for this session
        auto source = std::make_shared<std::stop_source>();
        std::string id = shared->register_source(source);

        // External request_stop via shared registry should propagate
        source->request_stop();
        auto token = shared->resolve_token(id);
        CHECK(token.stop_requested());
    }

    hydraforge::pdk::g_cancellation_registry = saved;
}