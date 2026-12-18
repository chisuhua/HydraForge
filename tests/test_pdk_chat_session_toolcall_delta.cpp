// tests/test_pdk_chat_session_toolcall_delta.cpp
// 功能描述：coding-agent-toolcall-delta-progress —— harness 层守卫 + 真实链 e2e
//   AC-F1 事件 payload 最小集 / 可选键空则省略
//   AC-F2 时序（全在 harness.turn.decision 前、早于 turn.end/run.done/run.error；混合轮交错）
//   AC-S1 真实链实时性（首事件绝对裕量，事后回放判红）
//   AC-S2 零事件路径（enable_streaming=false / 能力位 false 回落 / 无 tools 轮 / 纯文本 /
//        非流式 provider / free-text 路径）
//   AC-S3a 进度事件到达时工具尚未执行；正常轮执行一次
//   AC-S4 聚合失败 / 流中 error / 取消：有进度事件后必有终态，无完整 tool_calls
//   AC-S5 截断（finish_reason=length）不执行工具
//   AC-S6 扩展门控把 turn.decision 改写为 respond ⇒ 进度事件存在 ≠ 工具执行
// 作者：AgenticDSL coding-agent-toolcall-delta-progress
// 最后修改日期：2026-12-17
#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/iextension_registry.h>
#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/contract/iturn_provider_tool_call_delta.h>
#include <agenticdsl/pdk/chat_session.h>
#include <common/extensions/extension_registry.h>
#include <common/llm/cloud_adapter.h>
#include <common/llm/llm_config.h>
#include <common/llm/llm_types.h>
#include <common/llm/mock_provider.h>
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
#include <variant>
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
            ("hf_toolcalldelta_" + std::to_string(counter.fetch_add(1)) + "_" +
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

struct ScriptedTurnDelta {
  agenticdsl::TurnResponse response;
  std::vector<std::variant<std::string, agenticdsl::ToolCallDelta>> events;
  std::chrono::milliseconds delay{0};
  std::function<void()> after_events;
};

/// 实现 ITurnProvider + ITurnProviderToolCallDelta 的脚本化 provider。
class ScriptedDeltaProvider : public agenticdsl::ITurnProvider,
                              public agenticdsl::ITurnProviderToolCallDelta {
 public:
  std::vector<ScriptedTurnDelta> turns;
  bool stream_enabled = true;
  std::atomic<int> generate_calls{0};
  std::atomic<int> stream_calls{0};
  std::atomic<int> set_callback_calls{0};

  void set_tool_call_delta_callback(
      agenticdsl::ToolCallDeltaCallback cb) override {
    std::lock_guard<std::mutex> lk(mu_);
    cb_ = std::move(cb);
    set_callback_calls.fetch_add(1);
  }
  bool has_callback() {
    std::lock_guard<std::mutex> lk(mu_);
    return static_cast<bool>(cb_);
  }

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&,
                                    std::stop_token) override {
    generate_calls.fetch_add(1);
    return next_turn().response;
  }

  bool generate_stream(const agenticdsl::TurnRequest&, std::stop_token token,
                       const agenticdsl::TurnStreamCallback& on_delta,
                       agenticdsl::TurnResponse& out) override {
    stream_calls.fetch_add(1);
    if (!stream_enabled) return false;
    ScriptedTurnDelta t = next_turn();
    for (const auto& ev : t.events) {
      if (t.delay.count() > 0) std::this_thread::sleep_for(t.delay);
      if (token.stop_requested()) {
        out = agenticdsl::TurnResponse{};
        out.ok = false;
        out.error_message = "cancelled by caller";
        return true;
      }
      if (std::holds_alternative<std::string>(ev)) {
        on_delta(std::get<std::string>(ev));
      } else {
        agenticdsl::ToolCallDeltaCallback cb;
        {
          std::lock_guard<std::mutex> lk(mu_);
          cb = cb_;
        }
        if (cb) cb(std::get<agenticdsl::ToolCallDelta>(ev));
      }
    }
    if (t.after_events) t.after_events();
    out = t.response;
    return true;
  }

 private:
  ScriptedTurnDelta next_turn() {
    if (index_ >= turns.size()) {
      ScriptedTurnDelta t;
      t.response.ok = true;
      t.response.text = "done";
      t.response.finish_reason = "stop";
      return t;
    }
    return turns[index_++];
  }
  std::mutex mu_;
  agenticdsl::ToolCallDeltaCallback cb_;
  std::size_t index_ = 0;
};

/// 纯非流式 provider（仅实现 ITurnProvider）。
class PlainTurnProvider : public agenticdsl::ITurnProvider {
 public:
  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&,
                                    std::stop_token) override {
    agenticdsl::TurnResponse r;
    r.ok = true;
    r.text = "plain-answer";
    r.finish_reason = "stop";
    return r;
  }
};

struct Fixture {
  TempDir tmp;
  std::shared_ptr<agenticdsl::InMemoryBus> bus =
      std::make_shared<agenticdsl::InMemoryBus>();
  agenticdsl::ToolRegistry registry;
  agenticdsl::SessionManager mgr{tmp.path()};
  AgentConfig agent;
  SessionConfig sess;
  std::unique_ptr<ChatSession> session;
  std::string sid = "sess_toolcall_delta";
  std::atomic<int> tool_calls{0};
  std::string last_args;

  explicit Fixture(bool with_tool = true) {
    agent.provider = "mock";
    agent.enable_turn_loop = true;
    sess.persist_dir = tmp.path().string();
    sess.enable_input_thread = false;
    mgr.open(sid);
    if (with_tool) {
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
    }
    session = std::make_unique<ChatSession>(
        nullptr, bus, &registry, agent, sess, nullptr, nullptr, nullptr,
        nullptr, &mgr);
    session->set_model_capabilities(true);
  }

  void set_provider(std::shared_ptr<agenticdsl::ITurnProvider> p) {
    session->set_provider(std::move(p));
  }
};

struct EventRecord {
  std::string topic;
  nlohmann::json data;
  Clock::time_point ts;
};

struct EventCollector {
  std::mutex mu;
  std::vector<EventRecord> events;

  void attach(const std::shared_ptr<agenticdsl::InMemoryBus>& bus) {
    bus->subscribe("*", [this](const agenticdsl::BusEvent& ev) {
      std::lock_guard<std::mutex> lk(mu);
      events.push_back(EventRecord{ev.topic, ev.payload.data, ev.timestamp});
    });
  }
  std::vector<EventRecord> by_topic(const std::string& topic) {
    std::lock_guard<std::mutex> lk(mu);
    std::vector<EventRecord> out;
    for (const auto& e : events) {
      if (e.topic == topic) out.push_back(e);
    }
    return out;
  }
  std::vector<std::string> topics() {
    std::lock_guard<std::mutex> lk(mu);
    std::vector<std::string> out;
    for (const auto& e : events) out.push_back(e.topic);
    return out;
  }
  int first_index(const std::string& topic) {
    std::lock_guard<std::mutex> lk(mu);
    for (std::size_t i = 0; i < events.size(); ++i) {
      if (events[i].topic == topic) return static_cast<int>(i);
    }
    return -1;
  }
  int last_index(const std::string& topic) {
    std::lock_guard<std::mutex> lk(mu);
    int found = -1;
    for (std::size_t i = 0; i < events.size(); ++i) {
      if (events[i].topic == topic) found = static_cast<int>(i);
    }
    return found;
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

std::string sse_event(const nlohmann::json& j) {
  return "data: " + j.dump() + "\n\n";
}
std::string sse_content_event(const std::string& text) {
  return sse_event({{"choices", nlohmann::json::array(
                                   {{{"index", 0},
                                     {"delta", {{"content", text}}}}})}});
}
std::string sse_tool_event(const nlohmann::json& tool_calls) {
  return sse_event({{"choices", nlohmann::json::array(
                                   {{{"index", 0},
                                     {"delta", {{"tool_calls", tool_calls}}}}})}});
}
nlohmann::json tc_args(int index, const std::string& args) {
  return {{"index", index}, {"function", {{"arguments", args}}}};
}
nlohmann::json tc_full(int index, const std::string& id, const std::string& name,
                       const std::string& args) {
  return {{"index", index},
          {"id", id},
          {"type", "function"},
          {"function", {{"name", name}, {"arguments", args}}}};
}
std::string sse_finish_event(const std::string& reason) {
  return sse_event({{"choices", nlohmann::json::array(
                                   {{{"index", 0},
                                     {"delta", nlohmann::json::object()},
                                     {"finish_reason", reason}}})}});
}
constexpr const char* kDone = "data: [DONE]\n\n";

std::string empty_dsl() {
  return R"(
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
}

agenticdsl::TurnResponse tool_call_response(
    std::string finish_reason = "tool_calls") {
  agenticdsl::TurnResponse r;
  r.ok = true;
  r.tool_calls.push_back(
      agenticdsl::ToolCall{"call_a", "lookup", "{\"q\":\"cat\"}"});
  r.finish_reason = std::move(finish_reason);
  return r;
}

agenticdsl::TurnResponse respond_response(const std::string& text = "done") {
  agenticdsl::TurnResponse r;
  r.ok = true;
  r.text = text;
  r.finish_reason = "stop";
  return r;
}

}  // namespace

TEST_CASE("harness tool_call delta: payload minimal set and ordering",
          "[toolcall_delta][harness]") {
  Fixture f;
  auto provider = std::make_shared<ScriptedDeltaProvider>();
  ScriptedTurnDelta t1;
  t1.events.push_back(
      agenticdsl::ToolCallDelta{0, "{\"q\":", "call_a", "lookup"});
  t1.events.push_back(agenticdsl::ToolCallDelta{0, "\"cat\"}", "", ""});
  t1.response = tool_call_response();
  provider->turns.push_back(t1);
  ScriptedTurnDelta t2;
  t2.response = respond_response("done");
  provider->turns.push_back(t2);
  f.set_provider(provider);

  EventCollector collector;
  collector.attach(f.bus);
  const auto res = f.session->chat("go");
  f.bus->wait_for_drain();
  REQUIRE(res.success);
  REQUIRE(res.response == "done");

  // RAII：generate_stream 结束后回调已清除
  REQUIRE_FALSE(provider->has_callback());
  REQUIRE(provider->set_callback_calls.load() >= 2);

  const auto deltas = collector.by_topic("harness.tool_call.delta");
  REQUIRE(deltas.size() == 2);

  // AC-F1：必填 turn / index / arguments_delta + 注入 session_id
  REQUIRE(deltas[0].data.value("turn", -1) == 1);
  REQUIRE(deltas[0].data.value("index", -1) == 0);
  REQUIRE(deltas[0].data.value("arguments_delta", std::string()) == "{\"q\":");
  REQUIRE(deltas[0].data.contains("tool_call_id"));
  REQUIRE(deltas[0].data.value("tool_call_id", std::string()) == "call_a");
  REQUIRE(deltas[0].data.contains("name"));
  REQUIRE(deltas[0].data.value("name", std::string()) == "lookup");
  REQUIRE(deltas[0].data.contains("session_id"));
  REQUIRE_FALSE(deltas[0].data.value("session_id", std::string()).empty());

  // 可选键为空时省略键（不是空串）
  REQUIRE(deltas[1].data.value("index", -1) == 0);
  REQUIRE(deltas[1].data.value("arguments_delta", std::string()) == "\"cat\"}");
  REQUIRE_FALSE(deltas[1].data.contains("tool_call_id"));
  REQUIRE_FALSE(deltas[1].data.contains("name"));

  // 禁止字段不得出现
  for (const auto& d : deltas) {
    REQUIRE_FALSE(d.data.contains("seq"));
    REQUIRE_FALSE(d.data.contains("tokens"));
    REQUIRE_FALSE(d.data.contains("usage"));
    REQUIRE_FALSE(d.data.contains("timestamp"));
  }

  // AC-F2：全部早于 harness.turn.decision / turn.end / run.done
  const int last_delta = collector.last_index("harness.tool_call.delta");
  const int decision = collector.first_index("harness.turn.decision");
  const int turn_end = collector.first_index("harness.turn.end");
  const int run_done = collector.first_index("harness.run.done");
  REQUIRE(decision > last_delta);
  REQUIRE(turn_end > last_delta);
  REQUIRE(run_done > last_delta);
}

TEST_CASE("harness tool_call delta: mixed round interleaves with token delta",
          "[toolcall_delta][harness]") {
  Fixture f;
  auto provider = std::make_shared<ScriptedDeltaProvider>();
  ScriptedTurnDelta t1;
  t1.events.push_back(std::string("a"));
  t1.events.push_back(agenticdsl::ToolCallDelta{0, "{\"q\":", "call_a", "lookup"});
  t1.events.push_back(std::string("b"));
  t1.events.push_back(agenticdsl::ToolCallDelta{0, "\"cat\"}", "", ""});
  t1.response = tool_call_response();
  provider->turns.push_back(t1);
  ScriptedTurnDelta t2;
  t2.response = respond_response("done");
  provider->turns.push_back(t2);
  f.set_provider(provider);

  EventCollector collector;
  collector.attach(f.bus);
  const auto res = f.session->chat("go");
  f.bus->wait_for_drain();
  REQUIRE(res.success);

  std::vector<std::string> filtered;
  for (const auto& topic : collector.topics()) {
    if (topic == "harness.token.delta" || topic == "harness.tool_call.delta") {
      filtered.push_back(topic);
    }
  }
  REQUIRE(filtered == std::vector<std::string>{
                          "harness.token.delta", "harness.tool_call.delta",
                          "harness.token.delta", "harness.tool_call.delta"});
}

TEST_CASE("harness tool_call delta: progress event does not mean tool executed",
          "[toolcall_delta][harness]") {
  Fixture f;
  auto provider = std::make_shared<ScriptedDeltaProvider>();
  ScriptedTurnDelta t1;
  t1.events.push_back(agenticdsl::ToolCallDelta{0, "{\"q\":", "call_a", "lookup"});
  t1.events.push_back(agenticdsl::ToolCallDelta{0, "\"cat\"}", "", ""});
  t1.response = tool_call_response();
  provider->turns.push_back(t1);
  ScriptedTurnDelta t2;
  t2.response = respond_response("done");
  provider->turns.push_back(t2);
  f.set_provider(provider);

  EventCollector collector;
  collector.attach(f.bus);

  const auto res = f.session->chat("go");
  f.bus->wait_for_drain();
  REQUIRE(res.success);
  REQUIRE(f.tool_calls.load() == 1);
  REQUIRE(f.last_args == "cat");

  // 事件序：进度事件全部早于 turn.decision；decision 早于工具执行（tool.execution.start）。
  // 注：测试总线异步派发 ⇒ 不在订阅回调里读执行计数（回调可能晚于执行），
  // 改用事件序这一确定性子据表达「进度事件到达时工具尚未执行」。
  const int last_delta = collector.last_index("harness.tool_call.delta");
  const int decision = collector.first_index("harness.turn.decision");
  const int exec_start = collector.first_index("tool.execution.start");
  REQUIRE(last_delta >= 0);
  REQUIRE(decision > last_delta);
  REQUIRE(exec_start > decision);
  REQUIRE(collector.by_topic("tool.execution.start").size() == 1);
}

TEST_CASE("harness tool_call delta: short seeds",
          "[toolcall_delta][harness][e2e]") {
  // 用例名保留短名（不含 case 名重复）；真实链实时性 + 事件顺序 + payload
  SECTION("real chain e2e: first tool_call.delta arrives well before turn end") {
    agenticdsl::test::HttpMockServer mock;
    std::atomic<int> req_index{0};
    mock.server().Post(
        "/v1/chat/completions",
        [&](const httplib::Request&, httplib::Response& res) {
          const int idx = req_index.fetch_add(1);
          if (idx == 0) {
            std::vector<std::string> chunks;
            chunks.push_back(sse_tool_event(nlohmann::json::array(
                {tc_full(0, "call_a", "lookup", "{\"q\"")})));
            for (const char* piece : {":", "\"c", "at", "\"", "}"}) {
              chunks.push_back(sse_tool_event(
                  nlohmann::json::array({tc_args(0, piece)})));
            }
            chunks.push_back(sse_finish_event("tool_calls"));
            chunks.push_back(kDone);
            res.set_chunked_content_provider(
                "text/event-stream",
                [chunks = std::move(chunks), i = std::size_t{0}](
                    std::size_t, httplib::DataSink& sink) mutable -> bool {
                  if (i >= chunks.size()) {
                    sink.done();
                    return true;
                  }
                  std::this_thread::sleep_for(std::chrono::milliseconds(50));
                  sink.write(chunks[i].data(), chunks[i].size());
                  ++i;
                  return true;
                });
          } else {
            std::string sse;
            sse += sse_content_event("done");
            sse += sse_finish_event("stop");
            sse += kDone;
            res.set_content(sse, "text/event-stream");
          }
        });

    auto engine = agenticdsl::DSLEngine::from_markdown(empty_dsl());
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

    EventCollector collector;
    collector.attach(f.bus);

    const auto t0 = Clock::now();
    const auto res = f.session->chat("go");
    const auto t_end = Clock::now();
    f.bus->wait_for_drain();
    REQUIRE(res.success);
    REQUIRE(f.tool_calls.load() == 1);
    REQUIRE(f.last_args == "cat");

    const auto deltas = collector.by_topic("harness.tool_call.delta");
    REQUIRE(deltas.size() == 6);
    std::string args;
    for (const auto& d : deltas) {
      REQUIRE(d.data.value("index", -1) == 0);
      args += d.data.value("arguments_delta", std::string());
    }
    REQUIRE(args == "{\"q\":\"cat\"}");
    REQUIRE(deltas[0].data.contains("tool_call_id"));
    REQUIRE(deltas[0].data.value("name", std::string()) == "lookup");

    // AC-S1：首事件远早于整轮结束（绝对裕量口径）
    const double end_ms =
        std::chrono::duration<double, std::milli>(t_end - t0).count();
    const double first_ms =
        std::chrono::duration<double, std::milli>(deltas.front().ts - t0)
            .count();
    INFO("first_ms=" << first_ms << " total_ms=" << end_ms);
    REQUIRE(end_ms - first_ms > 3.0 * 50.0);

    // AC-F2：全部早于 turn.decision
    const int last_delta = collector.last_index("harness.tool_call.delta");
    const int decision = collector.first_index("harness.turn.decision");
    REQUIRE(decision > last_delta);
    REQUIRE(collector.first_index("harness.run.done") > last_delta);
  }
}

TEST_CASE("harness tool_call delta: zero-event paths", "[toolcall_delta][harness]") {
  SECTION("enable_streaming=false adapter") {
    Fixture f;
    auto mock = std::make_shared<agenticdsl::MockLLMProvider>();
    mock->enqueue_tool_calls({{"call_a", "lookup", "{\"q\":\"cat\"}"}});
    mock->set_fixed_response("done");
    auto adapter = std::make_shared<agenticdsl::TurnProviderAdapter>(
        *mock, /*enable_streaming=*/false);
    f.set_provider(adapter);
    EventCollector collector;
    collector.attach(f.bus);
    const auto res = f.session->chat("go");
    f.bus->wait_for_drain();
    REQUIRE(res.success);
    REQUIRE(collector.by_topic("harness.tool_call.delta").empty());
  }
  SECTION("capability-false fallback (provider without ToolUseStreaming)") {
    Fixture f;
    auto mock = std::make_shared<agenticdsl::MockLLMProvider>();
    mock->enqueue_tool_calls({{"call_a", "lookup", "{\"q\":\"cat\"}"}});
    mock->set_fixed_response("done");
    auto adapter = std::make_shared<agenticdsl::TurnProviderAdapter>(
        *mock, /*enable_streaming=*/true);
    f.set_provider(adapter);
    EventCollector collector;
    collector.attach(f.bus);
    const auto res = f.session->chat("go");
    f.bus->wait_for_drain();
    REQUIRE(res.success);
    REQUIRE(collector.by_topic("harness.tool_call.delta").empty());
  }
  SECTION("no tools round (no tools registered)") {
    Fixture f(/*with_tool=*/false);
    auto mock = std::make_shared<agenticdsl::MockLLMProvider>();
    mock->set_fixed_response("hello");
    mock->set_stream_tokens({"hello"});
    auto adapter = std::make_shared<agenticdsl::TurnProviderAdapter>(
        *mock, /*enable_streaming=*/true);
    f.set_provider(adapter);
    EventCollector collector;
    collector.attach(f.bus);
    const auto res = f.session->chat("go");
    f.bus->wait_for_drain();
    REQUIRE(res.success);
    REQUIRE(collector.by_topic("harness.tool_call.delta").empty());
  }
  SECTION("non-streaming provider (plain ITurnProvider)") {
    Fixture f;
    f.set_provider(std::make_shared<PlainTurnProvider>());
    EventCollector collector;
    collector.attach(f.bus);
    const auto res = f.session->chat("go");
    f.bus->wait_for_drain();
    REQUIRE(res.success);
    REQUIRE(collector.by_topic("harness.tool_call.delta").empty());
  }
  SECTION("free-text path (native tool calls unsupported)") {
    Fixture f;
    f.session->set_model_capabilities(false);
    auto mock = std::make_shared<agenticdsl::MockLLMProvider>();
    mock->set_fixed_response("Final Answer: hi");
    mock->set_stream_tokens({"Final Answer: hi"});
    auto adapter = std::make_shared<agenticdsl::TurnProviderAdapter>(
        *mock, /*enable_streaming=*/true);
    f.set_provider(adapter);
    EventCollector collector;
    collector.attach(f.bus);
    (void)f.session->chat("go");
    f.bus->wait_for_drain();
    REQUIRE(collector.by_topic("harness.tool_call.delta").empty());
  }
  SECTION("pure text turn with tools declared") {
    Fixture f;
    auto provider = std::make_shared<ScriptedDeltaProvider>();
    ScriptedTurnDelta t;
    t.events.push_back(std::string("hello"));
    t.response = respond_response("hello");
    provider->turns.push_back(t);
    f.set_provider(provider);
    EventCollector collector;
    collector.attach(f.bus);
    const auto res = f.session->chat("go");
    f.bus->wait_for_drain();
    REQUIRE(res.success);
    REQUIRE(collector.by_topic("harness.tool_call.delta").empty());
  }
}

TEST_CASE("harness tool_call delta: failure paths keep progress and emit terminal",
          "[toolcall_delta][harness]") {
  SECTION("aggregate integrity failure through real chain") {
    agenticdsl::test::HttpMockServer mock;
    std::string sse;
    sse += sse_tool_event(
        nlohmann::json::array({tc_full(0, "call_a", "lookup", "{}")}));
    nlohmann::json tc = {{"id", "call_b"},
                         {"type", "function"},
                         {"function", {{"name", "other"}, {"arguments", "{}"}}}};
    sse += sse_tool_event(nlohmann::json::array({tc}));
    sse += sse_finish_event("tool_calls");
    sse += kDone;
    mock.server().Post("/v1/chat/completions",
                       [sse](const httplib::Request&, httplib::Response& res) {
                         res.set_content(sse, "text/event-stream");
                       });

    agenticdsl::CloudLLMAdapter cloud(config_for(mock));
    Fixture f;
    auto adapter = std::make_shared<agenticdsl::TurnProviderAdapter>(
        cloud, /*enable_streaming=*/true);
    f.set_provider(adapter);
    EventCollector collector;
    collector.attach(f.bus);
    const auto res = f.session->chat("go");
    f.bus->wait_for_drain();
    REQUIRE_FALSE(res.success);
    REQUIRE(f.tool_calls.load() == 0);
    REQUIRE(collector.by_topic("harness.tool_call.delta").size() == 2);
    REQUIRE_FALSE(collector.by_topic("harness.run.error").empty());
    REQUIRE(collector.last_index("harness.tool_call.delta") <
            collector.first_index("harness.run.error"));
  }
  SECTION("stream error mid-way") {
    agenticdsl::test::HttpMockServer mock;
    std::string sse;
    sse += sse_tool_event(
        nlohmann::json::array({tc_full(0, "call_a", "lookup", "{\"q\":")}));
    sse += "data: {\"error\":{\"message\":\"boom\"}}\n\n";
    mock.server().Post("/v1/chat/completions",
                       [sse](const httplib::Request&, httplib::Response& res) {
                         res.set_content(sse, "text/event-stream");
                       });

    agenticdsl::CloudLLMAdapter cloud(config_for(mock));
    Fixture f;
    auto adapter = std::make_shared<agenticdsl::TurnProviderAdapter>(
        cloud, /*enable_streaming=*/true);
    f.set_provider(adapter);
    EventCollector collector;
    collector.attach(f.bus);
    const auto res = f.session->chat("go");
    f.bus->wait_for_drain();
    REQUIRE_FALSE(res.success);
    REQUIRE(f.tool_calls.load() == 0);
    REQUIRE(collector.by_topic("harness.tool_call.delta").size() == 1);
    REQUIRE_FALSE(collector.by_topic("harness.run.error").empty());
  }
  SECTION("cancel maps to Cancelled after progress event") {
    Fixture f;
    auto provider = std::make_shared<ScriptedDeltaProvider>();
    std::stop_source source;
    ScriptedTurnDelta t;
    t.events.push_back(
        agenticdsl::ToolCallDelta{0, "{\"q\":", "call_a", "lookup"});
    t.after_events = [&] { source.request_stop(); };
    t.response.ok = false;
    t.response.error_message = "cancelled by caller";
    provider->turns.push_back(t);
    f.set_provider(provider);
    EventCollector collector;
    collector.attach(f.bus);
    const auto res = f.session->chat("go", source.get_token());
    f.bus->wait_for_drain();
    REQUIRE_FALSE(res.success);
    REQUIRE(f.tool_calls.load() == 0);
    REQUIRE(collector.by_topic("harness.tool_call.delta").size() == 1);
    const auto errors = collector.by_topic("harness.run.error");
    REQUIRE_FALSE(errors.empty());
    REQUIRE(errors.back().data.value("error_code", std::string()) == "Cancelled");
  }
}

TEST_CASE("harness tool_call delta: length truncation executes no tools",
          "[toolcall_delta][harness]") {
  Fixture f;
  auto provider = std::make_shared<ScriptedDeltaProvider>();
  ScriptedTurnDelta t1;
  t1.events.push_back(
      agenticdsl::ToolCallDelta{0, "{\"q\":", "call_a", "lookup"});
  t1.response = tool_call_response("length");
  provider->turns.push_back(t1);
  f.set_provider(provider);

  EventCollector collector;
  collector.attach(f.bus);
  const auto res = f.session->chat("go");
  f.bus->wait_for_drain();
  REQUIRE(res.success);
  REQUIRE(f.tool_calls.load() == 0);
  REQUIRE(collector.by_topic("harness.tool_call.delta").size() == 1);

  std::vector<std::string> decisions;
  for (const auto& ev : collector.by_topic("harness.turn.end")) {
    decisions.push_back(ev.data.value("decision", std::string()));
  }
  REQUIRE(!decisions.empty());
  REQUIRE(decisions.back() == "respond");
}

TEST_CASE("harness tool_call delta: extension rewrite to respond skips execution",
          "[toolcall_delta][harness]") {
  Fixture f;
  agenticdsl::ExtensionRegistry ext;
  const size_t token = ext.subscribe_extension_event(
      "turn.decision", [](agenticdsl::ExtensionEvent& ev) {
        ev.payload["decision"] = "respond";
      });
  REQUIRE(token != 0);
  f.session->set_extension_registry(&ext);

  auto provider = std::make_shared<ScriptedDeltaProvider>();
  ScriptedTurnDelta t1;
  t1.events.push_back(
      agenticdsl::ToolCallDelta{0, "{\"q\":", "call_a", "lookup"});
  t1.response = tool_call_response();
  provider->turns.push_back(t1);
  f.set_provider(provider);

  EventCollector collector;
  collector.attach(f.bus);
  const auto res = f.session->chat("go");
  f.bus->wait_for_drain();
  REQUIRE(res.success);
  REQUIRE(f.tool_calls.load() == 0);  // 扩展改写为 respond ⇒ 不执行工具
  REQUIRE(collector.by_topic("harness.tool_call.delta").size() == 1);

  std::vector<std::string> decisions;
  for (const auto& ev : collector.by_topic("harness.turn.end")) {
    decisions.push_back(ev.data.value("decision", std::string()));
  }
  REQUIRE(!decisions.empty());
  REQUIRE(decisions.back() == "respond");
}
