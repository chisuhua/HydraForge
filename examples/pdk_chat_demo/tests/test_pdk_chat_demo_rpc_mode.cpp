// examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_mode.cpp
// 功能描述：Pi #67 / #68 —— `--mode rpc` 的命令面 + 命令-响应 id 关联。
// 设计依据：ADR（roadmap §五 3.1）+ `.rddf/improvements/coding-agent-interfaces.md`
//          「3. `--mode rpc`：stdin 命令 + stdout 响应/事件；`id` 关联」与 AC「id 回显正确；
//          并发两个请求不串话；SIGTERM 有序关闭」
// 作者：AgenticDSL Pi 对齐 Phase 3（3.1 RPC）
// 最后修改日期：2026-12-02

#include "catch_amalgamated.hpp"

#include "rpc_handler.h"

#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/pdk/chat_session.h>
#include <common/tools/registry.h>
#include <core/engine.h>

#include <chrono>
#include <memory>
#include <mutex>
#include <ostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

using namespace hydraforge::pdk;

namespace {

/// 线程安全的行收集器：handler 在 worker 线程 / 读线程 / 总线回调线程写，
/// 测试随时读 ⇒ **不能**直接用 std::ostringstream（那是 data race）。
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

/// 脚本化 turn provider，可选每轮延迟（用来制造「prompt 还在跑」的时间窗）。
class ScriptedTurnProvider : public agenticdsl::ITurnProvider {
 public:
  std::vector<agenticdsl::TurnResponse> script;
  std::chrono::milliseconds delay{0};
  std::atomic<int> calls{0};

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&,
                                     std::stop_token) override {
    calls.fetch_add(1);
    if (delay.count() > 0) std::this_thread::sleep_for(delay);
    if (script.empty()) {
      agenticdsl::TurnResponse r;
      r.ok = true;
      r.text = "(no more scripted responses)";
      return r;
    }
    auto next = script.front();
    script.erase(script.begin());
    return next;
  }
};

agenticdsl::TurnResponse text_response(const std::string& text) {
  agenticdsl::TurnResponse r;
  r.ok = true;
  r.text = text;
  return r;
}

struct Fixture {
  std::unique_ptr<agenticdsl::DSLEngine> engine;
  std::shared_ptr<agenticdsl::InMemoryBus> bus;
  std::unique_ptr<agenticdsl::ToolRegistry> registry;
  std::unique_ptr<ChatSession> session;
  LineCollector collector;
  std::ostream out;

  Fixture() : out(&collector) {
    registry = std::make_unique<agenticdsl::ToolRegistry>();
    engine = std::make_unique<agenticdsl::DSLEngine>(std::vector<agenticdsl::ParsedGraph>{});
    bus = std::make_shared<agenticdsl::InMemoryBus>();
    engine->set_interaction_bus(bus);

    AgentConfig agent_cfg;
    agent_cfg.enable_turn_loop = true;   // 走 harness 路径
    agent_cfg.provider = "mock";
    agent_cfg.model = "mock-model";
    agent_cfg.tools = {};
    SessionConfig session_cfg;
    session_cfg.persist_dir = "";
    session = std::make_unique<ChatSession>(engine.get(), bus, registry.get(), agent_cfg,
                                            session_cfg);
    // ADR-0091 §二.7.4：装配期能力位（mock provider 宣告 ToolUse ⇒ 原生协议路径）。
    session->set_model_capabilities(true);
  }

  /// 解析已收集的行里 id == `id` 的那条（找不到返回空 object）。
  nlohmann::json response_for(const std::string& id) const {
    for (const auto& line : collector.lines()) {
      if (line.empty()) continue;
      auto j = nlohmann::json::parse(line, nullptr, /*allow_exceptions=*/false);
      if (j.is_discarded() || !j.is_object()) continue;
      if (j.contains("id") && j.value("id", std::string{}) == id) return j;
    }
    return nlohmann::json::object();
  }

  /// 已收集的行里**第一个** id == `id` 的行在列表中的下标（找不到 ⇒ -1）。
  int index_of_response(const std::string& id) const {
    const auto lines = collector.lines();
    for (std::size_t i = 0; i < lines.size(); ++i) {
      if (lines[i].empty()) continue;
      auto j = nlohmann::json::parse(lines[i], nullptr, /*allow_exceptions=*/false);
      if (j.is_discarded() || !j.is_object()) continue;
      if (j.contains("id") && j.value("id", std::string{}) == id) return static_cast<int>(i);
    }
    return -1;
  }
};

}  // namespace

TEST_CASE("rpc: the response echoes the request id", "[rpc][pi-67][pi-68]") {
  Fixture fx;
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  fx.session->set_provider(std::make_shared<ScriptedTurnProvider>());
  rpc.submit_line(R"({"id":"req-1","method":"get_state"})");
  rpc.drain();

  const auto resp = fx.response_for("req-1");
  REQUIRE_FALSE(resp.empty());
  REQUIRE(resp.value("ok", false) == true);
  REQUIRE(resp.contains("result"));
  REQUIRE(resp["result"].contains("session_id"));
}

TEST_CASE("rpc: an unknown method fails with the id still echoed",
          "[rpc][pi-67][pi-68]") {
  Fixture fx;
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  rpc.submit_line(R"({"id":"req-2","method":"no_such_method"})");
  rpc.drain();

  const auto resp = fx.response_for("req-2");
  REQUIRE_FALSE(resp.empty());
  REQUIRE(resp.value("ok", true) == false);
  REQUIRE(resp.value("error", nlohmann::json::object()).value("code", std::string{}) ==
          "unknown_method");
}

TEST_CASE("rpc: malformed input never throws and answers with an error",
          "[rpc][pi-67][pi-68]") {
  Fixture fx;
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  rpc.submit_line("this is not json");
  rpc.submit_line(R"({"id":"req-3"})");           // 缺 method
  rpc.submit_line(R"({"id":"req-4","method":"prompt"})");   // 缺 params.text
  rpc.drain();

  // 非法 JSON：没有 id（无法回显）⇒ id 为空串的错误响应
  bool saw_parse_error = false;
  for (const auto& line : fx.collector.lines()) {
    if (line.empty()) continue;
    auto j = nlohmann::json::parse(line, nullptr, /*allow_exceptions=*/false);
    if (j.is_discarded() || !j.is_object()) continue;
    if (j.value("ok", true) == false &&
        j.value("error", nlohmann::json::object()).value("code", std::string{}) == "invalid_json") {
      saw_parse_error = true;
    }
  }
  REQUIRE(saw_parse_error);

  // 缺 method ⇒ id 回显 + invalid_params
  const auto missing = fx.response_for("req-3");
  REQUIRE_FALSE(missing.empty());
  REQUIRE(missing.value("ok", true) == false);
  REQUIRE(missing.value("error", nlohmann::json::object()).value("code", std::string{}) ==
          "invalid_params");

  // prompt 缺 text ⇒ invalid_params（且 id 回显）
  const auto no_text = fx.response_for("req-4");
  REQUIRE_FALSE(no_text.empty());
  REQUIRE(no_text.value("ok", true) == false);
  REQUIRE(no_text.value("error", nlohmann::json::object()).value("code", std::string{}) ==
          "invalid_params");
}

TEST_CASE("rpc: a queued prompt runs and answers with its own id",
          "[rpc][pi-67][pi-68]") {
  Fixture fx;
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {text_response("hello from the model")};
  fx.session->set_provider(provider);

  rpc.submit_line(R"({"id":"p1","method":"prompt","params":{"text":"hi"}})");
  rpc.drain();

  const auto resp = fx.response_for("p1");
  REQUIRE_FALSE(resp.empty());
  REQUIRE(resp.value("ok", false) == true);
  REQUIRE(resp["result"].value("text", std::string{}) == "hello from the model");
  REQUIRE(provider->calls.load() == 1);
}

TEST_CASE("rpc: two concurrent requests do not cross-talk",
          "[rpc][pi-67][pi-68][concurrency]") {
  Fixture fx;
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->delay = std::chrono::milliseconds(300);   // 让 prompt 真的在跑
  provider->script = {text_response("slow answer")};
  fx.session->set_provider(provider);

  // p1 = 排队命令（改会话状态 ⇒ worker 串行执行）；s1 = 带外命令（立即回）。
  rpc.submit_line(R"({"id":"p1","method":"prompt","params":{"text":"hi"}})");
  rpc.submit_line(R"({"id":"s1","method":"get_state"})");

  // 先把排队命令跑完（p1 的响应此刻才存在）。
  // ⚠️ 但**顺序**才是判据：s1 是在 p1 **还在执行时**就被回答的（带外路径），
  //    所以 s1 的响应行必然排在 p1 之前 —— 若实现是全串行，顺序会反过来（p1 < s1）。
  rpc.drain();
  const int s1_idx = fx.index_of_response("s1");
  const int p1_idx = fx.index_of_response("p1");
  REQUIRE(s1_idx >= 0);
  REQUIRE(p1_idx >= 0);
  REQUIRE(s1_idx < p1_idx);

  // 两条响应各自带着自己的 id，且内容互不串
  const auto s1 = fx.response_for("s1");
  const auto p1 = fx.response_for("p1");
  REQUIRE(s1.value("ok", false) == true);
  REQUIRE(p1.value("ok", false) == true);
  REQUIRE(p1["result"].value("text", std::string{}) == "slow answer");
  REQUIRE(s1["result"].value("session_id", std::string{}) == fx.session->session_id());
}

TEST_CASE("rpc: abort is answered out of band while a prompt is in flight",
          "[rpc][pi-67][pi-68][concurrency]") {
  Fixture fx;
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->delay = std::chrono::milliseconds(400);
  provider->script = {text_response("late answer")};
  fx.session->set_provider(provider);

  rpc.submit_line(R"({"id":"p1","method":"prompt","params":{"text":"hi"}})");
  rpc.submit_line(R"({"id":"a1","method":"abort"})");

  rpc.drain();
  const int a1_idx = fx.index_of_response("a1");
  const int p1_idx = fx.index_of_response("p1");
  REQUIRE(a1_idx >= 0);
  REQUIRE(p1_idx >= 0);
  // abort 必须**先于** prompt 的结果返回（它在 prompt 还在跑时就生效了）
  REQUIRE(a1_idx < p1_idx);

  const auto a1 = fx.response_for("a1");
  REQUIRE(a1.value("ok", false) == true);
  REQUIRE(a1["result"].value("aborted", false) == true);
}

TEST_CASE("rpc: steering is accepted and lands in the steering queue",
          "[rpc][pi-67][pi-68]") {
  Fixture fx;
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  rpc.submit_line(R"({"id":"st1","method":"steer","params":{"text":"do it differently"}})");
  rpc.drain();

  const auto resp = fx.response_for("st1");
  REQUIRE_FALSE(resp.empty());
  REQUIRE(resp.value("ok", false) == true);
  REQUIRE(resp["result"].value("queued", false) == true);
  REQUIRE(fx.session->queue_size(QueueKind::Steering) == 1);

  rpc.submit_line(R"({"id":"fu1","method":"follow_up","params":{"text":"and then this"}})");
  rpc.drain();
  REQUIRE(fx.response_for("fu1").value("ok", false) == true);
  REQUIRE(fx.session->queue_size(QueueKind::FollowUp) == 1);
}

TEST_CASE("rpc: shutdown stops the loop and emits a shutdown line",
          "[rpc][pi-67][pi-68]") {
  Fixture fx;
  pdk_chat_demo::RpcHandler rpc(*fx.session, fx.bus, &fx.out);

  std::istringstream in(R"({"id":"x1","method":"shutdown"})"
                        "\n"
                        R"({"id":"x2","method":"get_state"})"
                        "\n");
  const int rc = rpc.run(in);

  REQUIRE(rc == 0);
  const auto resp = fx.response_for("x1");
  REQUIRE_FALSE(resp.empty());
  REQUIRE(resp.value("ok", false) == true);
  REQUIRE(resp["result"].value("shutdown", false) == true);

  // shutdown 之后的命令**不应**被执行（循环已停）
  REQUIRE(fx.response_for("x2").empty());

  // 收尾行
  bool saw_shutdown = false;
  std::string reason;
  for (const auto& line : fx.collector.lines()) {
    if (line.empty()) continue;
    auto j = nlohmann::json::parse(line, nullptr, /*allow_exceptions=*/false);
    if (j.is_discarded() || !j.is_object()) continue;
    if (j.value("type", std::string{}) == "shutdown") {
      saw_shutdown = true;
      reason = j.value("reason", std::string{});
    }
  }
  REQUIRE(saw_shutdown);
  // 停止来源可判别：命令停 = "command"（信号停 = "signal"，EOF = "eof"）
  REQUIRE(reason == "command");
}
