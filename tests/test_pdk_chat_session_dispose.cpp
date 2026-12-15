// tests/test_pdk_chat_session_dispose.cpp
// 功能描述：Pi #70 的 SDK 边界 —— `ChatSession::dispose()`（幂等 / 阻断后续 chat /
//           置 shutdown 标志 / 只发一次事件 / 运行期替换 provider 不会「复活」已释放会话）
// 设计依据：openspec/changes/archive/2026-12-01-interfaces-json/specs/interfaces-json/spec.md
// 作者：HydraForge interfaces-json change
// 最后修改日期：2026-12-01
#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/pdk/chat_session.h>
#include <common/tools/registry.h>
#include <core/session_manager.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>

using namespace hydraforge::pdk;
namespace fs = std::filesystem;

namespace {

class TempDir {
 public:
  TempDir() {
    static std::atomic<int> counter{0};
    path_ = fs::temp_directory_path() /
            ("hf_dispose_" + std::to_string(counter.fetch_add(1)) + "_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(path_);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path_, ec);
  }
  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

class StubProvider : public agenticdsl::ITurnProvider {
 public:
  std::atomic<int> calls{0};
  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&, std::stop_token) override {
    calls.fetch_add(1);
    agenticdsl::TurnResponse resp;
    resp.ok = true;
    resp.text = "stub-answer";
    resp.finish_reason = "stop";
    return resp;
  }
};

struct Fixture {
  TempDir tmp;
  std::shared_ptr<agenticdsl::InMemoryBus> bus = std::make_shared<agenticdsl::InMemoryBus>();
  agenticdsl::ToolRegistry registry;
  agenticdsl::SessionManager mgr{tmp.path()};
  AgentConfig agent;
  SessionConfig sess;
  std::shared_ptr<StubProvider> provider = std::make_shared<StubProvider>();
  std::unique_ptr<ChatSession> session;
  const std::string sid = "sess_dispose";

  Fixture() {
    agent.provider = "mock";
    agent.enable_turn_loop = true;
    sess.persist_dir = tmp.path().string();
    sess.enable_input_thread = false;  // 本测试只验 dispose 的可观测契约，不起读线程
    mgr.open(sid);
    session = std::make_unique<ChatSession>(nullptr, bus, &registry, agent, sess, nullptr,
                                            nullptr, nullptr, nullptr, &mgr);
    session->set_provider(provider);
    // ADR-0091 §二.7.4：装配期能力位（脚本化 provider 走原生协议路径）。
    session->set_model_capabilities(true);
  }
};

}  // namespace

TEST_CASE("dispose is idempotent and blocks every later chat", "[dispose][pi-70]") {
  Fixture f;
  REQUIRE(f.session->chat("hello").success);
  REQUIRE(f.provider->calls.load() == 1);

  f.session->dispose();

  const auto blocked = f.session->chat("after dispose");
  REQUIRE_FALSE(blocked.success);
  REQUIRE(blocked.error_message == "session disposed");
  // 释放后不再调用 provider（运行时引用已释放）
  REQUIRE(f.provider->calls.load() == 1);

  // 幂等：第二次 dispose 不崩溃、不改变状态
  f.session->dispose();
  REQUIRE_FALSE(f.session->chat("still disposed").success);
  REQUIRE(f.provider->calls.load() == 1);
}

TEST_CASE("dispose sets the shutdown flag so a waiting host unblocks", "[dispose][pi-70]") {
  Fixture f;
  REQUIRE_FALSE(f.session->is_input_thread_shutdown());
  f.session->dispose();
  REQUIRE(f.session->is_input_thread_shutdown());
}

TEST_CASE("dispose emits session.disposed exactly once", "[dispose][pi-70]") {
  Fixture f;
  std::atomic<int> disposed_events{0};
  f.bus->subscribe("session.disposed", [&](const agenticdsl::BusEvent&) {
    disposed_events.fetch_add(1);
  });

  f.session->dispose();
  f.session->dispose();
  f.bus->wait_for_drain();
  REQUIRE(disposed_events.load() == 1);
}

TEST_CASE("runtime provider replacement does not resurrect a disposed session",
          "[dispose][pi-70]") {
  Fixture f;
  REQUIRE(f.session->chat("before").success);
  f.session->dispose();

  auto replacement = std::make_shared<StubProvider>();
  f.session->set_provider(replacement);
  // ADR-0091 §二.7.4：装配期能力位（脚本化 provider 走原生协议路径）。
  f.session->set_model_capabilities(true);

  REQUIRE_FALSE(f.session->chat("after replacement").success);
  REQUIRE(replacement->calls.load() == 0);
}

TEST_CASE("dispose leaves no callback firing through the bus", "[dispose][pi-70]") {
  Fixture f;
  std::atomic<int> callbacks{0};
  for (const char* topic : {"conversation.assistant_message", "harness.turn.start",
                            "harness.run.done", "session.disposed"}) {
    f.bus->subscribe(topic, [&](const agenticdsl::BusEvent&) { callbacks.fetch_add(1); });
  }

  REQUIRE(f.session->chat("hello").success);
  f.bus->wait_for_drain();
  const int before = callbacks.load();
  REQUIRE(before > 0);  // 基线：dispose 前确有回调

  f.session->dispose();
  f.bus->wait_for_drain();
  const int after_dispose = callbacks.load();
  REQUIRE(after_dispose == before + 1);  // 只多一条 session.disposed

  // dispose 之后再 chat（被阻断）⇒ 总线不再触发任何回调
  REQUIRE_FALSE(f.session->chat("after dispose").success);
  f.bus->wait_for_drain();
  REQUIRE(callbacks.load() == after_dispose);
}
