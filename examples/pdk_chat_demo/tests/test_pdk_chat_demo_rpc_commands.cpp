// examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_commands.cpp
// 功能描述：Pi #67 RPC 命令面 —— **本批新增的 11 条命令**（清单见
//          `docs/research/2026-12-03-pi-rpc-command-inventory.md`）。
//
// 设计依据：
//  - 清单文档的「本批实现」11 条：clear_queue / new_session / cycle_model /
//    get_available_models / switch_session / get_session_stats / get_fork_messages /
//    get_entries / get_last_assistant_text / set_session_name / get_commands；
//  - 并发模型判据（沿用既有口径，**不逐条重争**）：改会话状态 ⇒ 排队（单 worker 串行）；
//    只碰自带锁的独立面或只读快照 ⇒ 带外（读线程立即回响应）。
//
// 测试形态：**表驱动**（一张 `{method, params, 期望}` 表 + 一个循环），
// 不写一堆复制粘贴的 TEST_CASE；带外/排队两条路径都覆盖（带外额外断言「立即回响应」）。
//
// 作者：AgenticDSL Pi 对齐 Phase 3（3.1b）
// 最后修改日期：2026-12-03

#include "catch_amalgamated.hpp"

#include "rpc_handler.h"

#include "commands/command_globals.h"

#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/pdk/chat_session.h>
#include <agenticdsl/pdk/command_macros.h>
#include <common/tools/command_registry.h>
#include <common/tools/registry.h>
#include <core/engine.h>
#include <core/session_manager.h>

#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

using namespace hydraforge::pdk;

namespace {

namespace fs = std::filesystem;

/// 线程安全的行收集器（handler 在 worker / 读线程 / 总线回调线程写）。
class LineCollector : public std::streambuf {
 public:
  std::vector<std::string> lines() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return out_;
  }

 protected:
  std::streamsize xsputn(const char* s, std::streamsize n) override {
    std::lock_guard<std::mutex> lock(mutex_);
    buf_.append(s, static_cast<std::size_t>(n));
    std::size_t pos = 0;
    while ((pos = buf_.find('\n')) != std::string::npos) {
      out_.push_back(buf_.substr(0, pos));
      buf_.erase(0, pos + 1);
    }
    return n;
  }

  int_type overflow(int_type c) override {
    if (c != traits_type::eof()) {
      const char ch = static_cast<char>(c);
      xsputn(&ch, 1);
    }
    return c;
  }

 private:
  mutable std::mutex mutex_;
  std::string buf_;
  std::vector<std::string> out_;
};

class ScriptedTurnProvider : public agenticdsl::ITurnProvider {
 public:
  std::vector<agenticdsl::TurnResponse> script;

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&,
                                     std::stop_token) override {
    agenticdsl::TurnResponse r;
    r.ok = true;
    if (script.empty()) {
      r.text = "(no more scripted responses)";
      return r;
    }
    r = script.front();
    script.erase(script.begin());
    return r;
  }
};

/// 临时目录（会话文件落点）。
class TempDir {
 public:
  TempDir() {
    static std::atomic<int> counter{0};
    const auto n = counter.fetch_add(1);
    path_ = fs::temp_directory_path() /
            ("rpc_cmd_test_" + std::to_string(::getpid()) + "_" + std::to_string(n));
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

/// RPC 命令面测试夹具：会话 + SessionManager（与 `g_session_manager` 同一实例）
/// + CommandRegistry（与 `g_command_registry` 同一实例）。
struct Fixture {
  TempDir dir;
  agenticdsl::SessionManager sm{dir.path()};
  agenticdsl::SessionManager* prev_sm = nullptr;
  agenticdsl::CommandRegistry* prev_reg = nullptr;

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
    session = std::make_unique<ChatSession>(engine.get(), bus, registry.get(), agent_cfg,
                                            session_cfg, nullptr, nullptr, nullptr, nullptr, &sm);
    session->set_model_capabilities(true);
    // 宿主职责（main.cpp 同样先 open 再注入）：SessionManager 必须**先打开**会话，
    // 否则 ChatSession 的逐轮持久化（flush_append）会抛「no session opened」。
    sm.open(session->session_id());
  }

  ~Fixture() {
    pdk_chat_demo::g_session_manager = prev_sm;
    pdk_chat_demo::g_command_registry = prev_reg;
  }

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

/// 注入一个带 1 条命令的 CommandRegistry（`get_commands` 的数据源）。
/// 原值由 Fixture 的析构恢复（`prev_reg`）。
void install_command_registry(agenticdsl::CommandRegistry& reg) {
  hydraforge::pdk::CommandSpec spec;
  spec.name = "/rpc-demo";
  spec.description = "demo command for get_commands";
  spec.usage = "/rpc-demo";
  spec.plugin_origin = "rpc-test";
  spec.handler = [](agenticdsl::ToolCallContext&) { return std::string("ok"); };
  reg.register_command(spec);
  pdk_chat_demo::g_command_registry = &reg;
}

}  // namespace

TEST_CASE("rpc: the 11 new commands answer with their own id and the expected shape",
          "[rpc][pi-67][rpc-commands]") {
  struct CommandCase {
    const char* method;
    const char* params;
    bool expect_ok;
    const char* expect_key;      ///< result 里必须有的键（expect_ok 时）
    const char* expect_error_code;///< 错误码（expect_ok == false 时）
    bool out_of_band;             ///< 带外 ⇒ submit_line 后**立即**回响应
  };

  const std::vector<CommandCase> cases = {
      {"clear_queue", "{}", true, "steering", "", true},
      {"get_available_models", "{}", true, "models", "", true},
      {"get_commands", "{}", true, "commands", "", true},
      {"get_session_stats", "{}", true, "sessionId", "", false},
      {"get_entries", "{}", true, "entries", "", false},
      {"get_fork_messages", "{}", true, "messages", "", false},
      {"get_last_assistant_text", "{}", true, "text", "", false},
      {"set_session_name", R"({"name":"rpc-named"})", true, "name", "", false},
      {"cycle_model", "{}", true, "model", "", false},
      {"new_session", R"({"session_id":"rpc-new"})", true, "session_id", "", false},
      {"switch_session", R"({"session_id":"no-such-session"})", false, "",
       "session_not_found", false},
  };

  Fixture fx;
  agenticdsl::CommandRegistry reg;
  install_command_registry(reg);

  std::vector<pdk_chat_demo::RpcModel> models;
  pdk_chat_demo::RpcModel m1;
  m1.name = "model-a";
  m1.provider = "mock";
  m1.context_window = 4096;
  models.push_back(m1);

  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out, {}, models, "model-a");

  int index = 0;
  for (const auto& c : cases) {
    ++index;
    const std::string id = "cmd-" + std::to_string(index);
    const std::string line =
        std::string(R"({"id":")") + id + R"(","method":")" + c.method + R"(","params":)" +
        c.params + "}";
    rpc.submit_line(line);

    if (c.out_of_band) {
      // 带外：读线程**立即**处理 ⇒ 不 drain 也能看到响应（排队命令做不到这一点）
      const auto immediate = fx.response_for(id);
      INFO("method=" << c.method);
      REQUIRE_FALSE(immediate.empty());
    }

    rpc.drain();
    const auto resp = fx.response_for(id);
    INFO("method=" << c.method);
    REQUIRE_FALSE(resp.empty());
    REQUIRE(resp.value("ok", false) == c.expect_ok);
    if (c.expect_ok) {
      REQUIRE(resp.contains("result"));
      REQUIRE(resp["result"].contains(c.expect_key));
    } else {
      REQUIRE(resp.value("error", nlohmann::json::object()).value("code", std::string{}) ==
              c.expect_error_code);
    }
  }
}

TEST_CASE("rpc: clear_queue returns the discarded texts", "[rpc][pi-67][rpc-commands]") {
  Fixture fx;
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);
  REQUIRE(fx.session->push_steering("steer-me"));
  REQUIRE(fx.session->push_follow_up("follow-me"));

  rpc.submit_line(R"({"id":"cq","method":"clear_queue"})");
  rpc.drain();

  const auto resp = fx.response_for("cq");
  REQUIRE(resp.value("ok", false) == true);
  REQUIRE(resp["result"]["steering"].size() == 1);
  REQUIRE(resp["result"]["steering"][0] == "steer-me");
  REQUIRE(resp["result"]["followUp"].size() == 1);
  REQUIRE(resp["result"]["followUp"][0] == "follow-me");
  // 队列真的空了
  REQUIRE(fx.session->queue_size(QueueKind::Steering) == 0);
  REQUIRE(fx.session->queue_size(QueueKind::FollowUp) == 0);
}

TEST_CASE("rpc: cycle_model walks the model catalog", "[rpc][pi-67][rpc-commands]") {
  Fixture fx;
  std::vector<pdk_chat_demo::RpcModel> models;
  for (const char* name : {"model-a", "model-b"}) {
    pdk_chat_demo::RpcModel m;
    m.name = name;
    m.provider = "mock";
    models.push_back(m);
  }
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out, {}, models, "model-a");

  rpc.submit_line(R"({"id":"cy1","method":"cycle_model"})");
  rpc.drain();
  const auto first = fx.response_for("cy1");
  REQUIRE(first.value("ok", false) == true);
  REQUIRE(first["result"]["model"]["name"] == "model-b");

  // 再转一次 ⇒ 回到第一个（环形）
  rpc.submit_line(R"({"id":"cy2","method":"cycle_model"})");
  rpc.drain();
  const auto second = fx.response_for("cy2");
  REQUIRE(second.value("ok", false) == true);
  REQUIRE(second["result"]["model"]["name"] == "model-a");
}

TEST_CASE("rpc: get_available_models lists the catalog snapshot",
          "[rpc][pi-67][rpc-commands]") {
  Fixture fx;
  std::vector<pdk_chat_demo::RpcModel> models;
  pdk_chat_demo::RpcModel m;
  m.name = "model-a";
  m.provider = "mock";
  m.context_window = 4096;
  models.push_back(m);

  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out, {}, models, "model-a");
  rpc.submit_line(R"({"id":"gm","method":"get_available_models"})");
  rpc.drain();

  const auto resp = fx.response_for("gm");
  REQUIRE(resp.value("ok", false) == true);
  REQUIRE(resp["result"]["models"].size() == 1);
  REQUIRE(resp["result"]["models"][0]["name"] == "model-a");
  REQUIRE(resp["result"]["models"][0]["contextWindow"] == 4096);
}

TEST_CASE("rpc: new_session clears the context and switches the session id",
          "[rpc][pi-67][rpc-commands]") {
  Fixture fx;
  fx.session->set_provider(std::make_shared<ScriptedTurnProvider>());
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  rpc.submit_line(R"({"id":"p1","method":"prompt","params":{"text":"hello"}})");
  rpc.drain();
  REQUIRE_FALSE(fx.session->history().empty());

  rpc.submit_line(R"({"id":"ns","method":"new_session","params":{"session_id":"rpc-fresh"}})");
  rpc.drain();
  const auto resp = fx.response_for("ns");
  REQUIRE(resp.value("ok", false) == true);
  REQUIRE(resp["result"]["session_id"] == "rpc-fresh");
  REQUIRE(fx.session->history().empty());
  REQUIRE(fx.session->session_id() == "rpc-fresh");
}

TEST_CASE("rpc: get_entries supports the since cursor and rejects an unknown one",
          "[rpc][pi-67][rpc-commands]") {
  Fixture fx;
  fx.session->set_provider(std::make_shared<ScriptedTurnProvider>());
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  rpc.submit_line(R"({"id":"p1","method":"prompt","params":{"text":"hi"}})");
  rpc.drain();

  rpc.submit_line(R"({"id":"ge","method":"get_entries"})");
  rpc.drain();
  const auto all = fx.response_for("ge");
  REQUIRE(all.value("ok", false) == true);
  const auto entries = all["result"]["entries"];
  REQUIRE(entries.size() >= 1);
  REQUIRE(all["result"].contains("leafId"));

  // 游标：只回游标之后的 entry
  const std::string first_id = entries[0]["id"].get<std::string>();
  rpc.submit_line(
      R"({"id":"ge2","method":"get_entries","params":{"since":")" + first_id + R"("}})");
  rpc.drain();
  const auto after = fx.response_for("ge2");
  REQUIRE(after.value("ok", false) == true);
  REQUIRE(after["result"]["entries"].size() == entries.size() - 1);

  // 未知游标 ⇒ 可读错误
  rpc.submit_line(R"({"id":"ge3","method":"get_entries","params":{"since":"nope"}})");
  rpc.drain();
  const auto bad = fx.response_for("ge3");
  REQUIRE(bad.value("ok", true) == false);
  REQUIRE(bad.value("error", nlohmann::json::object()).value("code", std::string{}) ==
          "invalid_params");
}

TEST_CASE("rpc: get_fork_messages lists the user messages of the active branch",
          "[rpc][pi-67][rpc-commands]") {
  Fixture fx;
  fx.session->set_provider(std::make_shared<ScriptedTurnProvider>());
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  rpc.submit_line(R"({"id":"p1","method":"prompt","params":{"text":"first question"}})");
  rpc.drain();

  rpc.submit_line(R"({"id":"fm","method":"get_fork_messages"})");
  rpc.drain();
  const auto resp = fx.response_for("fm");
  REQUIRE(resp.value("ok", false) == true);
  const auto messages = resp["result"]["messages"];
  REQUIRE(messages.size() >= 1);
  REQUIRE(messages[0]["text"] == "first question");
  REQUIRE(messages[0].contains("entryId"));
}

TEST_CASE("rpc: get_session_stats counts messages and usage entries",
          "[rpc][pi-67][rpc-commands]") {
  Fixture fx;
  fx.session->set_provider(std::make_shared<ScriptedTurnProvider>());
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  rpc.submit_line(R"({"id":"p1","method":"prompt","params":{"text":"hello"}})");
  rpc.drain();

  rpc.submit_line(R"({"id":"st","method":"get_session_stats"})");
  rpc.drain();
  const auto resp = fx.response_for("st");
  REQUIRE(resp.value("ok", false) == true);
  REQUIRE(resp["result"]["userMessages"] >= 1);
  REQUIRE(resp["result"]["assistantMessages"] >= 1);
  REQUIRE(resp["result"]["totalMessages"] >= 2);
  REQUIRE(resp["result"].contains("tokens"));
  REQUIRE(resp["result"].contains("cost"));
}

TEST_CASE("rpc: get_last_assistant_text returns the last assistant reply",
          "[rpc][pi-67][rpc-commands]") {
  Fixture fx;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  agenticdsl::TurnResponse first;
  first.ok = true;
  first.text = "the answer";
  provider->script = {first};
  fx.session->set_provider(provider);

  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);
  rpc.submit_line(R"({"id":"p1","method":"prompt","params":{"text":"question"}})");
  rpc.drain();

  rpc.submit_line(R"({"id":"la","method":"get_last_assistant_text"})");
  rpc.drain();
  const auto resp = fx.response_for("la");
  REQUIRE(resp.value("ok", false) == true);
  REQUIRE(resp["result"]["text"] == "the answer");
}

TEST_CASE("rpc: get_commands lists the registered slash commands", "[rpc][pi-67][rpc-commands]") {
  Fixture fx;
  agenticdsl::CommandRegistry reg;
  install_command_registry(reg);

  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);
  rpc.submit_line(R"({"id":"gc","method":"get_commands"})");
  rpc.drain();

  const auto resp = fx.response_for("gc");
  REQUIRE(resp.value("ok", false) == true);
  const auto commands = resp["result"]["commands"];
  REQUIRE(commands.size() == 1);
  REQUIRE(commands[0]["name"] == "/rpc-demo");
  REQUIRE(commands[0]["source"] == "extension");
}

// Pi #71（2026-12-04 语义变更）：RPC 面 `fork` = 派生新会话、`branch` = 会话内开分支。
// 本用例只验**路由存在**（未装配 coordinator 时应报 `not_initialized`，而不是 `unknown_method`）；
// 语义差异由 `test_session_tree_commands` 的命令/工具级守卫覆盖。
TEST_CASE("rpc: fork and branch are both routed (semantic split is visible on the wire)",
          "[rpc][pi71]") {
  Fixture fx;
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out, {}, {}, "");

  // 排队方法 ⇒ 必须 drain 后才有响应（`response_for` 对空对象返回默认 ok=true，不做断言会假绿）。
  rpc.submit_line(R"({"id":"f1","method":"fork","params":{}})");
  rpc.drain();
  auto f1 = fx.response_for("f1");
  REQUIRE(f1.contains("error"));
  REQUIRE(f1.value("ok", true) == false);
  REQUIRE(f1["error"].value("code", std::string{}) == "not_initialized");

  rpc.submit_line(R"({"id":"b1","method":"branch","params":{}})");
  rpc.drain();
  auto b1 = fx.response_for("b1");
  REQUIRE(b1.contains("error"));
  REQUIRE(b1.value("ok", true) == false);
  REQUIRE(b1["error"].value("code", std::string{}) == "not_initialized");

  // 反证：未注册的方法仍是 `unknown_method`（避免上面两条因「什么都返回 not_initialized」而假绿）。
  rpc.submit_line(R"({"id":"u1","method":"no_such_method","params":{}})");
  rpc.drain();
  auto u1 = fx.response_for("u1");
  REQUIRE(u1.contains("error"));
  REQUIRE(u1["error"].value("code", std::string{}) == "unknown_method");
}
