// tests/test_pdk_chat_session_toolcall_streaming.cpp
// 功能描述：coding-agent-toolcall-streaming AC-8/AC-9/AC-11/AC-12/AC-14
//          harness 截断不执行工具 + 无悬挂 tool_calls / 工具执行一次 /
//          事件时序（混合轮 / 纯工具轮）/ 取消终态 / 生产接线 e2e
// 作者：AgenticDSL coding-agent-toolcall-streaming
// 最后修改日期：2026-12-16
#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/pdk/chat_session.h>
#include <common/llm/cloud_adapter.h>
#include <common/llm/llm_config.h>
#include <common/llm/llm_types.h>
#include <common/llm/turn_provider_adapter.h>
#include <common/tools/registry.h>
#include <core/engine.h>
#include <core/session_manager.h>
#include <test_helpers/http_mock_server.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace hydraforge::pdk;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

class TempDir {
 public:
  TempDir() {
    static std::atomic<int> counter{0};
    path_ = fs::temp_directory_path() /
            ("hf_toolstream_" + std::to_string(counter.fetch_add(1)) + "_" +
             std::to_string(Clock::now().time_since_epoch().count()));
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

struct ScriptedTurn {
  agenticdsl::TurnResponse response;
  std::vector<std::string> deltas;
  std::chrono::milliseconds delta_delay{0};
};

class ScriptedTurnProvider : public agenticdsl::ITurnProvider {
 public:
  std::vector<ScriptedTurn> turns;
  bool stream_enabled = true;
  std::atomic<int> generate_calls{0};
  std::atomic<int> stream_calls{0};
  std::function<void()> on_generate;
  std::function<void()> on_stream;

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&,
                                    std::stop_token token) override {
    generate_calls.fetch_add(1);
    if (on_generate) on_generate();
    if (token.stop_requested()) {
      agenticdsl::TurnResponse r;
      r.ok = false;
      r.error_message = "cancelled by caller";
      return r;
    }
    return next_response();
  }

  bool generate_stream(const agenticdsl::TurnRequest&, std::stop_token token,
                       const agenticdsl::TurnStreamCallback& on_delta,
                       agenticdsl::TurnResponse& out) override {
    stream_calls.fetch_add(1);
    if (!stream_enabled) return false;
    if (on_stream) on_stream();
    const ScriptedTurn turn = next_turn();
    for (const auto& d : turn.deltas) {
      if (turn.delta_delay.count() > 0) std::this_thread::sleep_for(turn.delta_delay);
      if (token.stop_requested()) {
        out = agenticdsl::TurnResponse{};
        out.ok = false;
        out.error_message = "cancelled by caller";
        return true;
      }
      on_delta(d);
    }
    if (token.stop_requested()) {
      out = agenticdsl::TurnResponse{};
      out.ok = false;
      out.error_message = "cancelled by caller";
      return true;
    }
    out = turn.response;
    return true;
  }

 private:
  ScriptedTurn next_turn() {
    if (index_ >= turns.size()) {
      ScriptedTurn t;
      t.response.ok = true;
      t.response.text = "done";
      t.response.finish_reason = "stop";
      return t;
    }
    return turns[index_++];
  }
  agenticdsl::TurnResponse next_response() {
    auto t = next_turn();
    for (const auto& d : t.deltas) t.response.text += d;
    return t.response;
  }
  std::size_t index_ = 0;
};

agenticdsl::TurnResponse tool_call_response(std::string finish_reason = "tool_calls") {
  agenticdsl::TurnResponse r;
  r.ok = true;
  r.tool_calls.push_back(agenticdsl::ToolCall{"call_a", "lookup", "{\"q\":\"cat\"}"});
  r.finish_reason = std::move(finish_reason);
  return r;
}

struct Fixture {
  TempDir tmp;
  std::shared_ptr<agenticdsl::InMemoryBus> bus =
      std::make_shared<agenticdsl::InMemoryBus>();
  agenticdsl::ToolRegistry registry;
  agenticdsl::SessionManager mgr{tmp.path()};
  AgentConfig agent;
  SessionConfig sess;
  std::unique_ptr<ChatSession> session;
  std::string sid = "sess_toolcall_streaming";
  std::atomic<int> tool_calls{0};
  std::string last_args;

  Fixture() {
    agent.provider = "mock";
    agent.enable_turn_loop = true;
    sess.persist_dir = tmp.path().string();
    sess.enable_input_thread = false;
    mgr.open(sid);
    agenticdsl::ToolMetadata meta;
    meta.name = "lookup";
    meta.description = "lookup tool";
    meta.domain = "test";
    registry.register_tool(
        "lookup", meta,
        [this](const std::unordered_map<std::string, std::string>& args)
            -> nlohmann::json {
          tool_calls.fetch_add(1);
          if (args.count("q")) last_args = args.at("q");
          return nlohmann::json{{"result", "ok"}};
        });
    session = std::make_unique<ChatSession>(nullptr, bus, &registry, agent, sess,
                                            nullptr, nullptr, nullptr, nullptr,
                                            &mgr);
    session->set_model_capabilities(true);
  }

  void set_provider(std::shared_ptr<agenticdsl::ITurnProvider> p) {
    session->set_provider(std::move(p));
  }
};

struct ErrorCollector {
  std::mutex mu;
  std::vector<std::string> error_codes;
  std::vector<std::string> messages;

  void attach(const std::shared_ptr<agenticdsl::InMemoryBus>& bus) {
    bus->subscribe("harness.run.error", [this](const agenticdsl::BusEvent& ev) {
      std::lock_guard<std::mutex> lk(mu);
      error_codes.push_back(ev.payload.data.value("error_code", std::string{}));
      messages.push_back(ev.payload.data.value("message", std::string{}));
    });
  }
  std::vector<std::string> codes() {
    std::lock_guard<std::mutex> lk(mu);
    return error_codes;
  }
};

agenticdsl::LLMConfig config_for(const agenticdsl::test::HttpMockServer& mock) {
  agenticdsl::LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_url = "http://127.0.0.1:" + std::to_string(mock.port());
  cfg.api_endpoint = "/v1/chat/completions";
  cfg.model = "test-model";
  cfg.api_key = "test-key";
  cfg.timeout_seconds = 5;
  cfg.max_retries = 0;
  return cfg;
}

std::string sse_content_event(const std::string& text) {
  nlohmann::json j;
  j["choices"] = nlohmann::json::array(
      {{{"index", 0}, {"delta", {{"content", text}}}}});
  return "data: " + j.dump() + "\n\n";
}

std::string sse_tool_event(const std::string& id, const std::string& name,
                           const std::string& arguments) {
  nlohmann::json tc = {{"index", 0},
                       {"id", id},
                       {"type", "function"},
                       {"function", {{"name", name}, {"arguments", arguments}}}};
  nlohmann::json j;
  j["choices"] = nlohmann::json::array(
      {{{"index", 0}, {"delta", {{"tool_calls", nlohmann::json::array({tc})}}}}});
  return "data: " + j.dump() + "\n\n";
}

std::string sse_finish_event(const std::string& reason) {
  nlohmann::json j;
  j["choices"] = nlohmann::json::array(
      {{{"index", 0}, {"delta", nlohmann::json::object()}, {"finish_reason", reason}}});
  return "data: " + j.dump() + "\n\n";
}

constexpr const char* kDone = "data: [DONE]\n\n";

}  // namespace

TEST_CASE("AC-8 length truncation executes no tools and emits length stop",
          "[toolcall_streaming][harness]") {
  for (bool streaming : {true, false}) {
    Fixture f;
    auto provider = std::make_shared<ScriptedTurnProvider>();
    provider->stream_enabled = streaming;
    ScriptedTurn t;
    t.response = tool_call_response("length");
    t.deltas = {"part"};
    provider->turns.push_back(t);
    f.set_provider(provider);

    std::vector<std::string> turn_end_decisions;
    f.bus->subscribe("harness.turn.end", [&](const agenticdsl::BusEvent& ev) {
      turn_end_decisions.push_back(
          ev.payload.data.value("decision", std::string{}));
    });

    const auto res = f.session->chat("go");
    f.bus->wait_for_drain();

    REQUIRE(res.success);
    REQUIRE(f.tool_calls.load() == 0);
    if (streaming) {
      REQUIRE(provider->stream_calls.load() == 1);
      REQUIRE(provider->generate_calls.load() == 0);
    } else {
      REQUIRE(provider->generate_calls.load() == 1);
    }
    REQUIRE(!turn_end_decisions.empty());
    REQUIRE(turn_end_decisions.back() == "respond");
  }
}

TEST_CASE("AC-9 tool call executes exactly once with equal arguments",
          "[toolcall_streaming][harness]") {
  Fixture f;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  ScriptedTurn t1;
  t1.response = tool_call_response();
  provider->turns.push_back(t1);
  ScriptedTurn t2;
  t2.response.ok = true;
  t2.response.text = "done";
  t2.response.finish_reason = "stop";
  provider->turns.push_back(t2);
  f.set_provider(provider);

  const auto res = f.session->chat("go");
  f.bus->wait_for_drain();
  REQUIRE(res.success);
  REQUIRE(f.tool_calls.load() == 1);
  REQUIRE(f.last_args == "cat");
}

TEST_CASE("AC-11 mixed round first delta precedes completion; pure tool round emits no delta",
          "[toolcall_streaming][harness]") {
  SECTION("mixed round") {
    Fixture f;
    auto provider = std::make_shared<ScriptedTurnProvider>();
    ScriptedTurn t1;
    t1.response = tool_call_response();
    t1.deltas = {"a", "b", "c", "d", "e"};
    t1.delta_delay = std::chrono::milliseconds(20);
    provider->turns.push_back(t1);
    ScriptedTurn t2;
    t2.response.ok = true;
    t2.response.text = "done";
    t2.response.finish_reason = "stop";
    provider->turns.push_back(t2);
    f.set_provider(provider);

    std::mutex mu;
    int delta_count = 0;
    Clock::time_point first_delta;
    f.bus->subscribe("harness.token.delta", [&](const agenticdsl::BusEvent&) {
      std::lock_guard<std::mutex> lk(mu);
      if (delta_count == 0) first_delta = Clock::now();
      ++delta_count;
    });

    const auto t0 = Clock::now();
    const auto res = f.session->chat("go");
    const auto t_end = Clock::now();
    f.bus->wait_for_drain();
    REQUIRE(res.success);
    {
      std::lock_guard<std::mutex> lk(mu);
      REQUIRE(delta_count == 5);
      const double total_ms =
          std::chrono::duration<double, std::milli>(t_end - t0).count();
      const double first_ms =
          std::chrono::duration<double, std::milli>(first_delta - t0).count();
      REQUIRE(total_ms - first_ms > 60.0);
    }
  }
  SECTION("pure tool round") {
    Fixture f;
    auto provider = std::make_shared<ScriptedTurnProvider>();
    ScriptedTurn t1;
    t1.response = tool_call_response();
    provider->turns.push_back(t1);
    ScriptedTurn t2;
    t2.response.ok = true;
    t2.response.text = "done";
    t2.response.finish_reason = "stop";
    provider->turns.push_back(t2);
    f.set_provider(provider);

    std::atomic<int> delta_count{0};
    f.bus->subscribe("harness.token.delta", [&](const agenticdsl::BusEvent&) {
      delta_count.fetch_add(1);
    });
    const auto res = f.session->chat("go");
    f.bus->wait_for_drain();
    REQUIRE(res.success);
    REQUIRE(delta_count.load() == 0);
  }
}

TEST_CASE("AC-12 cancel maps to Cancelled and executes no tools",
          "[toolcall_streaming][harness]") {
  SECTION("cancel during streaming read") {
    Fixture f;
    auto provider = std::make_shared<ScriptedTurnProvider>();
    ScriptedTurn t;
    t.response = tool_call_response();
    t.deltas = std::vector<std::string>(20, "chunk");
    t.delta_delay = std::chrono::milliseconds(20);
    provider->turns.push_back(t);
    f.set_provider(provider);

    ErrorCollector collector;
    collector.attach(f.bus);
    std::stop_source source;
    std::thread canceller([&] {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      source.request_stop();
    });
    (void)f.session->chat("go", source.get_token());
    canceller.join();
    f.bus->wait_for_drain();

    REQUIRE(f.tool_calls.load() == 0);
    auto codes = collector.codes();
    REQUIRE(std::find(codes.begin(), codes.end(), "Cancelled") != codes.end());
  }
  SECTION("cancel after provider returns before tool execution") {
    Fixture f;
    auto provider = std::make_shared<ScriptedTurnProvider>();
    provider->stream_enabled = false;
    ScriptedTurn t;
    t.response = tool_call_response();
    provider->turns.push_back(t);
    std::stop_source source;
    provider->on_generate = [&] { source.request_stop(); };
    f.set_provider(provider);

    ErrorCollector collector;
    collector.attach(f.bus);
    (void)f.session->chat("go", source.get_token());
    f.bus->wait_for_drain();

    REQUIRE(f.tool_calls.load() == 0);
    auto codes = collector.codes();
    REQUIRE(std::find(codes.begin(), codes.end(), "Cancelled") != codes.end());
  }
}

TEST_CASE("AC-14 production reachability through real decorator chain",
          "[toolcall_streaming][harness][e2e]") {
  agenticdsl::test::HttpMockServer mock;
  std::mutex mu;
  std::vector<nlohmann::json> bodies;
  int request_index = 0;
  mock.server().Post(
      "/v1/chat/completions",
      [&](const httplib::Request& req, httplib::Response& res) {
        nlohmann::json body = nlohmann::json::parse(req.body);
        int idx;
        {
          std::lock_guard<std::mutex> lk(mu);
          bodies.push_back(body);
          idx = request_index++;
        }
        std::string sse;
        if (idx == 0) {
          sse += sse_content_event("thinking ");
          sse += sse_tool_event("call_a", "lookup", "{\"q\":\"cat\"}");
          sse += sse_finish_event("tool_calls");
        } else {
          sse += sse_content_event("done");
          sse += sse_finish_event("stop");
        }
        sse += kDone;
        res.set_content(sse, "text/event-stream");
      });

  const std::string kEmptyDsl = R"(
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - id: start
    type: start
    next: ["/main/end"]
  - id: end
    type: end
# --- END AgenticDSL ---
```
)";
  auto engine = agenticdsl::DSLEngine::from_markdown(kEmptyDsl);
  REQUIRE(engine != nullptr);
  engine->set_llm_provider(
      std::make_unique<agenticdsl::CloudLLMAdapter>(config_for(mock)));
  auto* provider = engine->get_llm_provider();
  REQUIRE(provider != nullptr);

  Fixture f;
  auto adapter = std::make_shared<agenticdsl::TurnProviderAdapter>(
      *provider, /*enable_streaming=*/true);
  f.set_provider(adapter);
  f.session->set_model_capabilities(
      agenticdsl::native_tool_capability(provider->available_models()));

  std::atomic<int> delta_count{0};
  f.bus->subscribe("harness.token.delta", [&](const agenticdsl::BusEvent&) {
    delta_count.fetch_add(1);
  });

  const auto res = f.session->chat("go");
  f.bus->wait_for_drain();
  REQUIRE(res.success);
  REQUIRE(f.tool_calls.load() == 1);
  REQUIRE(delta_count.load() > 0);

  std::lock_guard<std::mutex> lk(mu);
  int stream_true = 0;
  for (const auto& b : bodies) {
    if (b.value("stream", false)) ++stream_true;
  }
  REQUIRE(stream_true >= 1);
}
