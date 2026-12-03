// examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_error_containment.cpp
// 功能描述：Pi #67 / 3.1b —— RPC「后台路径异常不逃逸」的**回归守卫**。
//
// 承诺（`openspec/changes/archive/2026-12-03-interfaces-rpc-commands/specs/`
//       `interfaces-rpc-commands/spec.md` 的 Requirement「后台路径 MUST NOT 让异常逃逸」）：
//   「排队与带外两条路径 MUST 捕获异常并转成错误响应；**未捕获异常导致进程终止**是禁止的。」
//
// 为什么这条断言**不是人造 seam**（异常来自真实产品路径，不是测试塞进去的假故障）：
//   SessionManager **未 open** ⇒ `SessionManager::flush_append` 抛
//   「no session opened (call open() first)」（`src/core/session_manager.cpp:269`）。
//   `ChatSession::set_model` → `append_model_change_entry` → `flush_append` ⇒ 异常沿
//   **生产调用链**冒出来。
//   ⚠️ 同一夹具的既有注释也这么写（`test_pdk_chat_demo_rpc_commands.cpp:156-158`）：
//   「SessionManager 必须**先打开**会话，否则 ChatSession 的逐轮持久化（flush_append）
//   会抛「no session opened」」⇒ 本用例复现的是**已知的真实误配**，不是构造出来的异常。
//
// 覆盖面（诚实边界）：
//   - **排队路径（worker 线程）**：可达 ⇒ 本文件给出**真断言**（`set_model` 走这条路）。
//   - **带外路径（读线程）**：`handle_out_of_band` 的 8 条命令当前**没有可达的抛异常点**
//     （abort / shutdown / get_state / steer / follow_up / clear_queue /
//     get_available_models / get_commands 调用的都是不落盘、不抛异常的会话面）
//     ⇒ 那侧 try/catch 是**防御性代码**，本文件用**代码审阅**结论记录，不假装有断言。
//     待 3.2b 的「command 面 ABI」把扩展命令接进 RPC 后，带外路径才有可达触发点
//     （插件命令抛异常）⇒ 那时本守卫应补一条带外用例。
//
// 作者：AgenticDSL Pi 对齐 Phase 3（验收债收口）
// 最后修改日期：2026-12-03

#include "catch_amalgamated.hpp"

#include "rpc_handler.h"

#include "commands/command_globals.h"

#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/pdk/chat_session.h>
#include <common/tools/registry.h>
#include <core/engine.h>
#include <core/session_manager.h>

#include <unistd.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <ostream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

using namespace hydraforge::pdk;

namespace {

namespace fs = std::filesystem;

/// 线程安全的行收集器（handler 在 worker 线程 / 读线程写）。
class LineCollector : public std::streambuf {
 public:
  std::vector<std::string> lines() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return out_;
  }

 protected:
  std::streamsize xsputn(const char* s, std::streamsize n) override {
    std::lock_guard<std::mutex> lock(mutex_);
    out_.emplace_back(s, static_cast<std::size_t>(n));
    return n;
  }

  int overflow(int c) override {
    if (c != EOF) {
      std::lock_guard<std::mutex> lock(mutex_);
      out_.emplace_back(1, static_cast<char>(c));
    }
    return c;
  }

 private:
  mutable std::mutex mutex_;
  std::vector<std::string> out_;
};

/// 临时目录（RAII）。
class TempDir {
 public:
  TempDir() {
    path_ = fs::temp_directory_path() / ("rpc-err-" + std::to_string(::getpid()) + "-" +
                                         std::to_string(reinterpret_cast<std::uintptr_t>(this)));
    fs::create_directories(path_);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path_, ec);
  }
  fs::path path() const { return path_; }

 private:
  fs::path path_;
};

/// 夹具：**故意不 open 会话**的 SessionManager（= 异常触发源，见文件头注释）。
struct Fixture {
  TempDir dir;
  agenticdsl::SessionManager sm{dir.path()};
  agenticdsl::SessionManager* prev_sm = nullptr;

  std::unique_ptr<agenticdsl::DSLEngine> engine;
  std::shared_ptr<agenticdsl::InMemoryBus> bus;
  std::unique_ptr<agenticdsl::ToolRegistry> registry;
  std::unique_ptr<ChatSession> session;
  LineCollector collector;
  std::ostream out;

  Fixture() : out(&collector) {
    prev_sm = pdk_chat_demo::g_session_manager;
    pdk_chat_demo::g_session_manager = &sm;

    registry = std::make_unique<agenticdsl::ToolRegistry>();
    engine = std::make_unique<agenticdsl::DSLEngine>(std::vector<agenticdsl::ParsedGraph>{});
    bus = std::make_shared<agenticdsl::InMemoryBus>();
    engine->set_interaction_bus(bus);

    AgentConfig agent_cfg;
    agent_cfg.enable_turn_loop = true;
    agent_cfg.provider = "mock";
    agent_cfg.model = "mock-model";
    agent_cfg.tools = {};
    SessionConfig session_cfg;
    session_cfg.persist_dir = dir.path().string();
    // 第 10 个参数 = SessionManager*（**不 open** ⇒ flush_append 会抛）
    session = std::make_unique<ChatSession>(engine.get(), bus, registry.get(), agent_cfg,
                                            session_cfg, nullptr, nullptr, nullptr, nullptr, &sm);
    session->set_model_capabilities(true);
    // ⚠️ **刻意不调 sm.open(...)** —— 这就是异常源。
  }

  ~Fixture() { pdk_chat_demo::g_session_manager = prev_sm; }

  nlohmann::json response_for(const std::string& id) const {
    for (const auto& line : collector.lines()) {
      if (line.empty()) continue;
      auto j = nlohmann::json::parse(line, nullptr, /*allow_exceptions=*/false);
      if (j.is_discarded() || !j.is_object()) continue;
      if (j.contains("id") && j.value("id", std::string{}) == id) return j;
    }
    return nlohmann::json::object();
  }
};

}  // namespace

TEST_CASE("rpc: an exception in a queued command becomes command_failed and the process survives",
          "[rpc][pi-67][error-containment]") {
  Fixture fx;
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  // `set_model` 是**排队**命令（is_queued_method）⇒ 走 worker 线程的 try/catch。
  rpc.submit_line(R"({"id":"boom","method":"set_model","params":{"model":"m2"}})");
  rpc.drain();

  const auto resp = fx.response_for("boom");
  REQUIRE(resp.is_object());
  REQUIRE(resp.value("id", std::string{}) == "boom");
  REQUIRE_FALSE(resp.value("ok", true));
  REQUIRE(resp.contains("error"));
  REQUIRE(resp["error"].value("code", std::string{}) == "command_failed");
  // 错误信息可读（点名真实失败原因，而不是「unknown exception」）
  const std::string message = resp["error"].value("message", std::string{});
  REQUIRE(message.find("no session opened") != std::string::npos);

  // 进程**继续存活**：worker 线程没死 ⇒ 后续命令照常被处理。
  rpc.submit_line(R"({"id":"after","method":"get_state"})");
  rpc.drain();
  const auto alive = fx.response_for("after");
  REQUIRE(alive.is_object());
  REQUIRE(alive.value("ok", false));
}

TEST_CASE("rpc: a queued command keeps the queue alive after a failure",
          "[rpc][pi-67][error-containment]") {
  Fixture fx;
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  // 先失败再成功 ⇒ 失败**没有**毒死 worker（否则第二条永远得不到响应）。
  rpc.submit_line(R"({"id":"e1","method":"set_model","params":{"model":"m2"}})");
  rpc.submit_line(R"({"id":"e2","method":"get_state"})");
  rpc.drain();

  REQUIRE(fx.response_for("e1").value("ok", true) == false);
  REQUIRE(fx.response_for("e2").value("ok", false) == true);
}
