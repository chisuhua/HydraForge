// tests/test_toolcall_delta_progress.cpp
// 功能描述：coding-agent-toolcall-delta-progress —— provider / adapter / 装饰器层守卫
//   AC-S1 实时性（首回调远早于流结束，绝对裕量口径）
//   AC-F1 payload 最小集（ToolCallDelta 字段）
//   AC-F4 多 index 按槽归属 / 缺 index 默认 0 / 空片段过滤 / 首片 name·id
//   AC-S2 零回调路径（enable_streaming=false / 无 tools / 能力位 false 回落）
//   AC-S3b out.tool_calls 与非流式 generate() 逐字段相等
//   AC-S4 聚合失败 / 流中 error / 取消：已有进度回调 + ok=false + 无完整 tool_calls
//   装饰器条件转发 + 无 listener 流回退既有排空路径
// 作者：AgenticDSL coding-agent-toolcall-delta-progress
// 最后修改日期：2026-12-17
#include "catch_amalgamated.hpp"

#include "common/llm/cloud_adapter.h"
#include "common/llm/cost_tracking_decorator.h"
#include "common/llm/llm_types.h"
#include "common/llm/mock_provider.h"
#include "common/llm/tool_call_stream.h"
#include "common/llm/turn_provider_adapter.h"
#include "core/engine.h"
#include "modules/budget/budget_controller.h"
#include "test_helpers/http_mock_server.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace agenticdsl;
using agenticdsl::test::HttpMockServer;
using Clock = std::chrono::steady_clock;

namespace {

std::string sse_event(const nlohmann::json& j) {
  return "data: " + j.dump() + "\n\n";
}

std::string sse_tool_event(const nlohmann::json& tool_calls) {
  return sse_event({{"choices", nlohmann::json::array(
                                   {{{"index", 0},
                                     {"delta", {{"tool_calls", tool_calls}}}}})}});
}

/// 后续片：只有 arguments（无 id/name）。
nlohmann::json tc_args(int index, const std::string& args) {
  return {{"index", index}, {"function", {{"arguments", args}}}};
}

/// 首片：带 id + name + arguments。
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

LLMConfig config_for(const HttpMockServer& mock) {
  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.api_url = "http://127.0.0.1:" + std::to_string(mock.port());
  cfg.api_endpoint = "/v1/chat/completions";
  cfg.model = "test-model";
  cfg.api_key = "test-key";
  cfg.timeout_seconds = 5;
  cfg.max_retries = 0;
  return cfg;
}

TurnRequest req_with_tools() {
  TurnRequest req;
  req.messages.push_back(ChatMessage("user", "hi"));
  req.tools.push_back(ToolSpec{"lookup", "desc", nlohmann::json::object()});
  return req;
}

void serve_content(HttpMockServer& mock, const std::string& sse) {
  mock.server().Post("/v1/chat/completions",
                     [sse](const httplib::Request&, httplib::Response& res) {
                       res.set_content(sse, "text/event-stream");
                     });
}

void serve_chunks(HttpMockServer& mock, std::vector<std::string> chunks,
                  int delay_ms) {
  mock.server().Post(
      "/v1/chat/completions",
      [chunks = std::move(chunks), delay_ms](const httplib::Request&,
                                             httplib::Response& res) {
        res.set_chunked_content_provider(
            "text/event-stream",
            [chunks, delay_ms, i = std::size_t{0}](
                std::size_t, httplib::DataSink& sink) mutable -> bool {
              if (i >= chunks.size()) {
                sink.done();
                return true;
              }
              std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
              sink.write(chunks[i].data(), chunks[i].size());
              ++i;
              return true;
            });
      });
}

/// 不实现 listener 接口的假流（验证「listener 未命中 ⇒ 既有排空路径」）。
class NonListenerChunkStream : public IGenerationStream, public IToolCallChunkStream {
 public:
  explicit NonListenerChunkStream(std::vector<ToolCallChunk> chunks)
      : chunks_(std::move(chunks)) {}
  std::optional<std::string> next(std::stop_token) override {
    active_ = false;
    return std::nullopt;
  }
  bool is_active() const override { return active_; }
  std::optional<LLMError> error() const override { return std::nullopt; }
  std::optional<ToolCallChunk> next_chunk() override {
    if (pos_ >= chunks_.size()) return std::nullopt;
    return chunks_[pos_++];
  }
  bool supports_tool_call_chunks() const override { return true; }

 private:
  std::vector<ToolCallChunk> chunks_;
  std::size_t pos_ = 0;
  bool active_ = true;
};

class NonListenerProvider : public ILLMProvider {
 public:
  explicit NonListenerProvider(std::vector<ToolCallChunk> chunks)
      : chunks_(std::move(chunks)) {}
  std::expected<GenerationResult, LLMError> generate(
      const GenerationRequest&, std::stop_token) override {
    GenerationResult r;
    r.finish_reason = "tool_calls";
    return r;
  }
  std::unique_ptr<IGenerationStream> generate_stream(
      const GenerationRequest&, std::stop_token) override {
    return std::make_unique<NonListenerChunkStream>(chunks_);
  }
  std::vector<ModelInfo> available_models() const override {
    return {ModelInfo{"fake", {ModelCapability::ToolUse,
                               ModelCapability::ToolUseStreaming},
                      0, "fake"}};
  }

 private:
  std::vector<ToolCallChunk> chunks_;
};

}  // namespace

TEST_CASE("adapter tool_call delta: realtime callback and payload fields",
          "[toolcall_delta][adapter]") {
  HttpMockServer mock;
  std::vector<std::string> chunks;
  chunks.push_back(sse_tool_event(
      nlohmann::json::array({tc_full(0, "call_a", "lookup", "{\"q\"")})));
  for (const char* piece : {":", "\"c", "at", "\"", "}"}) {
    chunks.push_back(
        sse_tool_event(nlohmann::json::array({tc_args(0, piece)})));
  }
  chunks.push_back(sse_finish_event("tool_calls"));
  chunks.push_back(kDone);
  serve_chunks(mock, std::move(chunks), /*delay_ms=*/50);

  CloudLLMAdapter cloud(config_for(mock));
  TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
  std::vector<ToolCallDelta> got;
  std::vector<Clock::time_point> times;
  adapter.set_tool_call_delta_callback([&](const ToolCallDelta& d) {
    got.push_back(d);
    times.push_back(Clock::now());
  });

  TurnResponse out;
  const auto t0 = Clock::now();
  std::string text;
  REQUIRE(adapter.generate_stream(req_with_tools(), std::stop_token{},
                                  [&](const std::string& d) { text += d; },
                                  out));
  const auto t1 = Clock::now();
  REQUIRE(out.ok);
  REQUIRE(out.tool_calls.size() == 1);
  REQUIRE(out.tool_calls[0].id == "call_a");
  REQUIRE(out.tool_calls[0].name == "lookup");
  REQUIRE(out.tool_calls[0].arguments == "{\"q\":\"cat\"}");

  // AC-F1 / AC-F4：字段与片段序列
  REQUIRE(got.size() == 6);
  std::string args;
  for (const auto& d : got) {
    REQUIRE(d.index == 0);
    args += d.arguments_delta;
  }
  REQUIRE(args == "{\"q\":\"cat\"}");
  REQUIRE(got[0].tool_call_id == "call_a");
  REQUIRE(got[0].name == "lookup");
  REQUIRE(got[0].arguments_delta == "{\"q\"");
  for (std::size_t i = 1; i < got.size(); ++i) {
    REQUIRE(got[i].tool_call_id.empty());
    REQUIRE(got[i].name.empty());
  }

  // AC-S1 实时性：首回调远早于流结束（绝对裕量口径，抗调度延迟）
  const double total_ms =
      std::chrono::duration<double, std::milli>(t1 - t0).count();
  const double first_ms =
      std::chrono::duration<double, std::milli>(times.front() - t0).count();
  INFO("first_ms=" << first_ms << " total_ms=" << total_ms);
  REQUIRE(total_ms - first_ms > 3.0 * 50.0);
}

TEST_CASE("adapter tool_call delta: interleaved indexes attributed per slot",
          "[toolcall_delta][adapter]") {
  HttpMockServer mock;
  std::string sse;
  sse += sse_tool_event(
      nlohmann::json::array({tc_full(0, "call_a", "lookup", "{\"q\":")}));
  sse += sse_tool_event(
      nlohmann::json::array({tc_full(1, "call_b", "ping", "{\"x\":")}));
  sse += sse_tool_event(nlohmann::json::array({tc_args(0, "\"cat\"}")}));
  sse += sse_tool_event(nlohmann::json::array({tc_args(1, "1}")}));
  sse += sse_finish_event("tool_calls");
  sse += kDone;
  serve_content(mock, sse);

  CloudLLMAdapter cloud(config_for(mock));
  TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
  std::vector<std::pair<int, std::string>> seq;
  adapter.set_tool_call_delta_callback([&](const ToolCallDelta& d) {
    seq.emplace_back(d.index, d.arguments_delta);
  });

  TurnResponse out;
  REQUIRE(adapter.generate_stream(req_with_tools(), std::stop_token{},
                                  [](const std::string&) {}, out));
  REQUIRE(out.ok);
  REQUIRE(seq == std::vector<std::pair<int, std::string>>{
                    {0, "{\"q\":"}, {1, "{\"x\":"}, {0, "\"cat\"}"}, {1, "1}"}});
  REQUIRE(out.tool_calls.size() == 2);
  REQUIRE(out.tool_calls[0].id == "call_a");
  REQUIRE(out.tool_calls[0].arguments == "{\"q\":\"cat\"}");
  REQUIRE(out.tool_calls[1].id == "call_b");
  REQUIRE(out.tool_calls[1].arguments == "{\"x\":1}");
}

TEST_CASE("adapter tool_call delta: missing index defaults to 0; empty chunk skipped",
          "[toolcall_delta][adapter]") {
  SECTION("missing index defaults to slot 0") {
    HttpMockServer mock;
    std::string sse;
    nlohmann::json tc = {{"id", "call_a"},
                         {"type", "function"},
                         {"function",
                          {{"name", "lookup"}, {"arguments", "{}"}}}};
    sse += sse_tool_event(nlohmann::json::array({tc}));
    sse += sse_finish_event("tool_calls");
    sse += kDone;
    serve_content(mock, sse);

    CloudLLMAdapter cloud(config_for(mock));
    TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
    std::vector<ToolCallDelta> got;
    adapter.set_tool_call_delta_callback(
        [&](const ToolCallDelta& d) { got.push_back(d); });
    TurnResponse out;
    REQUIRE(adapter.generate_stream(req_with_tools(), std::stop_token{},
                                    [](const std::string&) {}, out));
    REQUIRE(out.ok);
    REQUIRE(got.size() == 1);
    REQUIRE(got[0].index == 0);
    REQUIRE(got[0].arguments_delta == "{}");
    REQUIRE(got[0].tool_call_id == "call_a");
    REQUIRE(got[0].name == "lookup");
  }
  SECTION("empty chunk skipped; name/id-only first chunk emitted") {
    HttpMockServer mock;
    std::string sse;
    // 空片段（args/name/id 全空）⇒ 不发。
    sse += sse_tool_event(nlohmann::json::array(
        {nlohmann::json{{"index", 0}}}));
    // 首片仅带 id/name（arguments 空串）⇒ 照发。
    sse += sse_tool_event(nlohmann::json::array(
        {tc_full(0, "call_a", "lookup", "")}));
    sse += sse_tool_event(nlohmann::json::array({tc_args(0, "{}")}));
    sse += sse_finish_event("tool_calls");
    sse += kDone;
    serve_content(mock, sse);

    CloudLLMAdapter cloud(config_for(mock));
    TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
    std::vector<ToolCallDelta> got;
    adapter.set_tool_call_delta_callback(
        [&](const ToolCallDelta& d) { got.push_back(d); });
    TurnResponse out;
    REQUIRE(adapter.generate_stream(req_with_tools(), std::stop_token{},
                                    [](const std::string&) {}, out));
    REQUIRE(out.ok);
    REQUIRE(got.size() == 2);
    REQUIRE(got[0].arguments_delta.empty());
    REQUIRE(got[0].name == "lookup");
    REQUIRE(got[0].tool_call_id == "call_a");
    REQUIRE(got[1].arguments_delta == "{}");
    REQUIRE(out.tool_calls.size() == 1);
    REQUIRE(out.tool_calls[0].arguments == "{}");
  }
}

TEST_CASE("adapter tool_call delta: zero-callback paths", "[toolcall_delta][adapter]") {
  SECTION("no tools request: no delta callback, aggregation still works") {
    HttpMockServer mock;
    std::string sse;
    sse += sse_tool_event(
        nlohmann::json::array({tc_full(0, "call_a", "lookup", "{}")}));
    sse += sse_finish_event("tool_calls");
    sse += kDone;
    serve_content(mock, sse);

    CloudLLMAdapter cloud(config_for(mock));
    TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
    std::atomic<int> got{0};
    adapter.set_tool_call_delta_callback(
        [&](const ToolCallDelta&) { got.fetch_add(1); });
    TurnRequest req;  // 不带 tools
    req.messages.push_back(ChatMessage("user", "hi"));
    TurnResponse out;
    REQUIRE(adapter.generate_stream(req, std::stop_token{},
                                    [](const std::string&) {}, out));
    REQUIRE(out.ok);
    REQUIRE(got.load() == 0);
    REQUIRE(out.tool_calls.size() == 1);
    REQUIRE(out.tool_calls[0].arguments == "{}");
  }
  SECTION("enable_streaming=false and capability-false fallback emit nothing") {
    MockLLMProvider mock;
    mock.enqueue_tool_calls({{"call_a", "lookup", "{}"}});
    std::atomic<int> got{0};

    TurnProviderAdapter disabled(mock, /*enable_streaming=*/false);
    disabled.set_tool_call_delta_callback(
        [&](const ToolCallDelta&) { got.fetch_add(1); });
    TurnResponse out;
    REQUIRE_FALSE(disabled.generate_stream(req_with_tools(), std::stop_token{},
                                           [](const std::string&) {}, out));
    REQUIRE(got.load() == 0);

    // MockLLMProvider 不宣告 ToolUseStreaming ⇒ 带 tools 的请求前回落。
    TurnProviderAdapter fallback(mock, /*enable_streaming=*/true);
    fallback.set_tool_call_delta_callback(
        [&](const ToolCallDelta&) { got.fetch_add(1); });
    TurnResponse out2;
    REQUIRE_FALSE(fallback.generate_stream(req_with_tools(), std::stop_token{},
                                           [](const std::string&) {}, out2));
    REQUIRE(got.load() == 0);
  }
}

TEST_CASE("adapter tool_call delta: non-listener stream falls back to drain path",
          "[toolcall_delta][adapter]") {
  std::vector<ToolCallChunk> chunks;
  ToolCallChunk first;
  first.index = 0;
  first.id = "call_a";
  first.name = "lookup";
  first.arguments = "{\"q\":";
  chunks.push_back(first);
  ToolCallChunk second;
  second.index = 0;
  second.name.clear();
  second.id.clear();
  second.arguments = "\"cat\"}";
  chunks.push_back(second);

  NonListenerProvider provider(std::move(chunks));
  TurnProviderAdapter adapter(provider, /*enable_streaming=*/true);
  std::atomic<int> got{0};
  adapter.set_tool_call_delta_callback(
      [&](const ToolCallDelta&) { got.fetch_add(1); });

  TurnResponse out;
  REQUIRE(adapter.generate_stream(req_with_tools(), std::stop_token{},
                                  [](const std::string&) {}, out));
  REQUIRE(out.ok);
  REQUIRE(got.load() == 0);  // 无实时回调，但聚合仍正确（既有排空路径）
  REQUIRE(out.tool_calls.size() == 1);
  REQUIRE(out.tool_calls[0].id == "call_a");
  REQUIRE(out.tool_calls[0].name == "lookup");
  REQUIRE(out.tool_calls[0].arguments == "{\"q\":\"cat\"}");
}

TEST_CASE("decorator tool_call listener: non-listener inner falls back to drain",
          "[toolcall_delta][adapter]") {
  std::vector<ToolCallChunk> chunks;
  ToolCallChunk first;
  first.index = 0;
  first.id = "call_a";
  first.name = "lookup";
  first.arguments = "{\"q\":";
  chunks.push_back(first);
  ToolCallChunk second;
  second.index = 0;
  second.arguments = "\"cat\"}";
  chunks.push_back(second);

  // 外层装饰器恒继承 IToolCallChunkStreamListener；内层 NonListenerChunkStream 不支持。
  // 链内能力查询必须返回 false ⇒ 回退既有排空路径，不得静默丢 tool_calls。
  auto provider = std::make_unique<NonListenerProvider>(std::move(chunks));
  auto decorated = std::make_unique<CostTrackingDecorator>(
      std::move(provider), std::make_shared<BudgetController>());
  TurnProviderAdapter adapter(*decorated, /*enable_streaming=*/true);
  std::atomic<int> got{0};
  adapter.set_tool_call_delta_callback(
      [&](const ToolCallDelta&) { got.fetch_add(1); });

  TurnResponse out;
  REQUIRE(adapter.generate_stream(req_with_tools(), std::stop_token{},
                                  [](const std::string&) {}, out));
  REQUIRE(out.ok);
  REQUIRE(got.load() == 0);
  REQUIRE(out.tool_calls.size() == 1);
  REQUIRE(out.tool_calls[0].id == "call_a");
  REQUIRE(out.tool_calls[0].name == "lookup");
  REQUIRE(out.tool_calls[0].arguments == "{\"q\":\"cat\"}");
}

TEST_CASE("adapter tool_call delta: out.tool_calls equals non-streaming generate()",
          "[toolcall_delta][adapter]") {
  HttpMockServer mock;
  mock.server().Post(
      "/v1/chat/completions",
      [&](const httplib::Request& req, httplib::Response& res) {
        const auto body = nlohmann::json::parse(req.body);
        if (body.value("stream", false)) {
          std::string sse;
          sse += sse_tool_event(
              nlohmann::json::array({tc_full(0, "call_a", "lookup", "{\"q\":")}));
          sse += sse_tool_event(nlohmann::json::array({tc_args(0, "\"cat\"}")}));
          sse += sse_finish_event("tool_calls");
          sse += kDone;
          res.set_content(sse, "text/event-stream");
        } else {
          nlohmann::json j;
          j["choices"] = nlohmann::json::array(
              {{{"index", 0},
                {"message",
                 {{"role", "assistant"},
                  {"content", nullptr},
                  {"tool_calls",
                   nlohmann::json::array({{{"id", "call_a"},
                                           {"type", "function"},
                                           {"function",
                                            {{"name", "lookup"},
                                             {"arguments", "{\"q\":\"cat\"}"}}}}})}}},
                {"finish_reason", "tool_calls"}}});
          res.set_content(j.dump(), "application/json");
        }
      });

  CloudLLMAdapter cloud(config_for(mock));
  TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
  std::atomic<int> got{0};
  adapter.set_tool_call_delta_callback(
      [&](const ToolCallDelta&) { got.fetch_add(1); });

  TurnResponse streamed;
  REQUIRE(adapter.generate_stream(req_with_tools(), std::stop_token{},
                                  [](const std::string&) {}, streamed));
  TurnResponse plain = adapter.generate(req_with_tools(), std::stop_token{});
  REQUIRE(got.load() >= 1);
  REQUIRE(streamed.ok);
  REQUIRE(plain.ok);
  REQUIRE(streamed.tool_calls.size() == plain.tool_calls.size());
  for (std::size_t i = 0; i < streamed.tool_calls.size(); ++i) {
    REQUIRE(streamed.tool_calls[i].id == plain.tool_calls[i].id);
    REQUIRE(streamed.tool_calls[i].name == plain.tool_calls[i].name);
    REQUIRE(streamed.tool_calls[i].arguments == plain.tool_calls[i].arguments);
  }
}

TEST_CASE("adapter tool_call delta: failure paths keep progress but no full tool_calls",
          "[toolcall_delta][adapter]") {
  SECTION("aggregate integrity failure") {
    HttpMockServer mock;
    std::string sse;
    sse += sse_tool_event(
        nlohmann::json::array({tc_full(0, "call_a", "lookup", "{}")}));
    // 缺 index + 冲突 id ⇒ 聚合失败
    nlohmann::json tc = {{"id", "call_b"},
                         {"type", "function"},
                         {"function", {{"name", "other"}, {"arguments", "{}"}}}};
    sse += sse_tool_event(nlohmann::json::array({tc}));
    sse += sse_finish_event("tool_calls");
    sse += kDone;
    serve_content(mock, sse);

    CloudLLMAdapter cloud(config_for(mock));
    TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
    std::vector<ToolCallDelta> got;
    adapter.set_tool_call_delta_callback(
        [&](const ToolCallDelta& d) { got.push_back(d); });
    TurnResponse out;
    REQUIRE(adapter.generate_stream(req_with_tools(), std::stop_token{},
                                    [](const std::string&) {}, out));
    REQUIRE_FALSE(out.ok);
    REQUIRE(got.size() == 2);  // 进度已发出
    REQUIRE(out.tool_calls.empty());
  }
  SECTION("stream error mid-way") {
    HttpMockServer mock;
    std::string sse;
    sse += sse_tool_event(
        nlohmann::json::array({tc_full(0, "call_a", "lookup", "{\"q\":")}));
    sse += "data: {\"error\":{\"message\":\"boom\"}}\n\n";
    serve_content(mock, sse);

    CloudLLMAdapter cloud(config_for(mock));
    TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
    std::vector<ToolCallDelta> got;
    adapter.set_tool_call_delta_callback(
        [&](const ToolCallDelta& d) { got.push_back(d); });
    TurnResponse out;
    REQUIRE(adapter.generate_stream(req_with_tools(), std::stop_token{},
                                    [](const std::string&) {}, out));
    REQUIRE_FALSE(out.ok);
    REQUIRE(got.size() == 1);
    REQUIRE(out.tool_calls.empty());
  }
  SECTION("cancel during streaming") {
    HttpMockServer mock;
    std::vector<std::string> chunks;
    for (int i = 0; i < 20; ++i) {
      chunks.push_back(sse_tool_event(
          nlohmann::json::array({tc_args(0, std::string("x"))})));
    }
    chunks.push_back(sse_finish_event("tool_calls"));
    chunks.push_back(kDone);
    serve_chunks(mock, std::move(chunks), /*delay_ms=*/20);

    CloudLLMAdapter cloud(config_for(mock));
    TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
    std::atomic<int> got{0};
    adapter.set_tool_call_delta_callback(
        [&](const ToolCallDelta&) { got.fetch_add(1); });

    std::stop_source source;
    std::thread canceller([&] {
      std::this_thread::sleep_for(std::chrono::milliseconds(60));
      source.request_stop();
    });
    TurnResponse out;
    REQUIRE(adapter.generate_stream(req_with_tools(), source.get_token(),
                                    [](const std::string&) {}, out));
    canceller.join();
    REQUIRE_FALSE(out.ok);
    REQUIRE(got.load() >= 1);
    REQUIRE(out.tool_calls.empty());
  }
}

TEST_CASE("adapter tool_call delta: real decorator chain forwards listener",
          "[toolcall_delta][adapter]") {
  HttpMockServer mock;
  std::string sse;
  sse += sse_tool_event(
      nlohmann::json::array({tc_full(0, "call_a", "lookup", "{}")}));
  sse += sse_finish_event("tool_calls");
  sse += kDone;
  serve_content(mock, sse);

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
  auto engine = DSLEngine::from_markdown(kEmptyDsl);
  REQUIRE(engine != nullptr);
  engine->set_llm_provider(std::make_unique<CloudLLMAdapter>(config_for(mock)));
  auto* provider = engine->get_llm_provider();
  REQUIRE(provider != nullptr);

  TurnProviderAdapter adapter(*provider, /*enable_streaming=*/true);
  std::vector<ToolCallDelta> got;
  adapter.set_tool_call_delta_callback(
      [&](const ToolCallDelta& d) { got.push_back(d); });
  TurnResponse out;
  REQUIRE(adapter.generate_stream(req_with_tools(), std::stop_token{},
                                  [](const std::string&) {}, out));
  REQUIRE(out.ok);
  REQUIRE(got.size() == 1);
  REQUIRE(got[0].arguments_delta == "{}");
  REQUIRE(out.tool_calls.size() == 1);
  REQUIRE(out.tool_calls[0].arguments == "{}");
}
