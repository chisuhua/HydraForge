// tests/test_toolcall_streaming_delta.cpp
// 功能描述：coding-agent-toolcall-streaming AC-1..AC-7, AC-13
//          能力位 / 请求前回落 / 装饰器条件转发 / SSE tool_calls 解析聚合 /
//          尾块 / 流内错误 / 协议完整性 / usage 估算
// 作者：AgenticDSL coding-agent-toolcall-streaming
// 最后修改日期：2026-12-16
#include "catch_amalgamated.hpp"

#include "common/llm/cloud_adapter.h"
#include "common/llm/cost_tracking_decorator.h"
#include "common/llm/llm_types.h"
#include "common/llm/mock_provider.h"
#include "common/llm/tool_call_stream.h"
#include "common/llm/turn_provider_adapter.h"
#include "core/engine.h"
#include "modules/budget/budget_controller.h"
#include "core/types/node.h"
#include "test_helpers/http_mock_server.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <stop_token>
#include <string>
#include <unordered_map>
#include <vector>

using namespace agenticdsl;
using agenticdsl::test::HttpMockServer;

namespace {

std::string sse_event(const nlohmann::json& j) {
  return "data: " + j.dump() + "\n\n";
}

std::string sse_content_event(const std::string& text) {
  return sse_event({{"choices", nlohmann::json::array(
                                   {{{"index", 0}, {"delta", {{"content", text}}}}})}});
}

std::string sse_tool_event(const nlohmann::json& tool_calls) {
  return sse_event({{"choices", nlohmann::json::array(
      {{{"index", 0}, {"delta", {{"tool_calls", tool_calls}}}}})}});
}

std::string sse_finish_event(const std::string& reason) {
  return sse_event({{"choices", nlohmann::json::array(
      {{{"index", 0}, {"delta", nlohmann::json::object()}, {"finish_reason", reason}}})}});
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

nlohmann::json nonstream_tool_response() {
  return nlohmann::json{
      {"choices", nlohmann::json::array(
          {{{"index", 0},
            {"message", {{"role", "assistant"},
                         {"content", nullptr},
                         {"tool_calls", nlohmann::json::array(
                             {{{"id", "call_a"},
                               {"type", "function"},
                               {"function", {{"name", "lookup"}, {"arguments", "{\"q\":\"cat\"}"}}}}})}}},
            {"finish_reason", "tool_calls"}}})},
      {"usage", {{"prompt_tokens", 3}, {"completion_tokens", 5}}}};
}

struct CountingProvider : public ILLMProvider {
  MockLLMProvider inner;
  mutable std::atomic<int> available_models_calls{0};

  std::expected<GenerationResult, LLMError> generate(
      const GenerationRequest& req, std::stop_token token) override {
    return inner.generate(req, token);
  }
  std::unique_ptr<IGenerationStream> generate_stream(
      const GenerationRequest& req, std::stop_token token) override {
    return inner.generate_stream(req, token);
  }
  std::vector<ModelInfo> available_models() const override {
    available_models_calls.fetch_add(1);
    return inner.available_models();
  }
};

/// 能力表过滤装饰器：从 available_models() 结果剔除 ToolUseStreaming（其余直通）。
class CapabilityStrippingDecorator : public ILLMProvider {
 public:
  explicit CapabilityStrippingDecorator(std::unique_ptr<ILLMProvider> inner)
      : inner_(std::move(inner)) {}
  std::expected<GenerationResult, LLMError> generate(
      const GenerationRequest& req, std::stop_token token) override {
    return inner_->generate(req, token);
  }
  std::unique_ptr<IGenerationStream> generate_stream(
      const GenerationRequest& req, std::stop_token token) override {
    return inner_->generate_stream(req, token);
  }
  std::vector<ModelInfo> available_models() const override {
    auto models = inner_->available_models();
    for (auto& m : models) {
      auto& caps = m.capabilities;
      caps.erase(std::remove(caps.begin(), caps.end(),
                             ModelCapability::ToolUseStreaming),
                 caps.end());
    }
    return models;
  }

 private:
  std::unique_ptr<ILLMProvider> inner_;
};

/// 不转发 tool_call 片段 SPI 的流包装器（模拟「中间装饰器忘转发」）。
class NonForwardingStream : public IGenerationStream {
 public:
  explicit NonForwardingStream(std::unique_ptr<IGenerationStream> inner)
      : inner_(std::move(inner)) {}
  std::optional<std::string> next(std::stop_token token) override {
    return inner_->next(token);
  }
  bool is_active() const override { return inner_->is_active(); }
  std::optional<LLMError> error() const override { return inner_->error(); }

 private:
  std::unique_ptr<IGenerationStream> inner_;
};

class BrokenForwardProvider : public ILLMProvider {
 public:
  explicit BrokenForwardProvider(std::unique_ptr<ILLMProvider> inner)
      : inner_(std::move(inner)) {}
  std::expected<GenerationResult, LLMError> generate(
      const GenerationRequest& req, std::stop_token token) override {
    return inner_->generate(req, token);
  }
  std::unique_ptr<IGenerationStream> generate_stream(
      const GenerationRequest& req, std::stop_token token) override {
    auto inner_stream = inner_->generate_stream(req, token);
    if (!inner_stream) return nullptr;
    return std::make_unique<NonForwardingStream>(std::move(inner_stream));
  }
  std::vector<ModelInfo> available_models() const override {
    return inner_->available_models();
  }

 private:
  std::unique_ptr<ILLMProvider> inner_;
};

class RecordingBudget : public IBudgetController {
 public:
  bool try_consume_node() override { return true; }
  bool try_consume_llm_call() override { return true; }
  bool try_consume_subgraph_depth() override { return true; }
  bool exceeded() const override { return false; }
  void set_termination_target(const NodePath&) override {}
  std::optional<NodePath> get_termination_target() const override {
    return std::nullopt;
  }
  const std::optional<ExecutionBudget>& get_budget() const override {
    static std::optional<ExecutionBudget> empty;
    return empty;
  }
  void set_budget(std::optional<ExecutionBudget>) override {}
  void record_llm_call(int tokens, const std::string& model) override {
    std::lock_guard<std::mutex> lk(mu_);
    tokens_.push_back(tokens);
    models_.push_back(model);
  }
  double get_total_cost_usd() const override { return 0.0; }
  void reset() override {}
  bool try_consume_evolution_llm_call() override { return true; }
  bool evolution_budget_exceeded() const override { return false; }
  void begin_evolution_cycle(const std::string&) override {}
  void end_evolution_cycle(const std::string&, bool) override {}
  void reset_evolution_cycle_counter() override {}

  std::vector<int> tokens() const {
    std::lock_guard<std::mutex> lk(mu_);
    return tokens_;
  }

 private:
  mutable std::mutex mu_;
  std::vector<int> tokens_;
  std::vector<std::string> models_;
};

}  // namespace

TEST_CASE("AC-1 capability bit and constructor-time caching", "[toolcall_streaming]") {
  LLMConfig cfg;
  cfg.api_key = "k";
  cfg.provider = "openai";
  cfg.model = "m";
  CloudLLMAdapter cloud(cfg);
  REQUIRE(native_tool_streaming_capability(cloud.available_models()));

  MockLLMProvider mock;
  REQUIRE(native_tool_capability(mock.available_models()));
  REQUIRE_FALSE(native_tool_streaming_capability(mock.available_models()));

  CountingProvider provider;
  provider.inner.set_fixed_response("ok");
  TurnProviderAdapter adapter(provider, /*enable_streaming=*/true);
  REQUIRE(provider.available_models_calls.load() == 1);
  TurnRequest req;
  req.messages.push_back(ChatMessage("user", "hi"));
  auto r = adapter.generate(req, std::stop_token{});
  REQUIRE(r.ok);
  REQUIRE(provider.available_models_calls.load() == 1);
}

TEST_CASE("AC-2 capability false falls back before any streaming request",
          "[toolcall_streaming]") {
  HttpMockServer mock;
  std::mutex mu;
  std::vector<nlohmann::json> bodies;
  mock.server().Post("/v1/chat/completions",
                     [&](const httplib::Request& req, httplib::Response& res) {
                       std::lock_guard<std::mutex> lk(mu);
                       bodies.push_back(nlohmann::json::parse(req.body));
                       res.set_content(nonstream_tool_response().dump(),
                                       "application/json");
                     });

  auto cloud = std::make_unique<CloudLLMAdapter>(config_for(mock));
  auto stripped = std::make_unique<CapabilityStrippingDecorator>(std::move(cloud));
  TurnProviderAdapter adapter(*stripped, /*enable_streaming=*/true);

  TurnResponse out;
  auto req = req_with_tools();
  const bool streamed = adapter.generate_stream(
      req, std::stop_token{}, [](const std::string&) {}, out);
  REQUIRE_FALSE(streamed);

  out = adapter.generate(req, std::stop_token{});
  REQUIRE(out.ok);
  REQUIRE(!out.tool_calls.empty());

  std::lock_guard<std::mutex> lk(mu);
  REQUIRE(bodies.size() == 1);
  REQUIRE(bodies[0].value("stream", true) == false);
}

TEST_CASE("AC-3 guard (a): real decorator chain does not break the chunk SPI",
          "[toolcall_streaming]") {
  HttpMockServer mock;
  std::string sse;
  sse += sse_content_event("hello ");
  sse += sse_tool_event(nlohmann::json::array(
      {{{"index", 0},
        {"id", "call_a"},
        {"type", "function"},
        {"function", {{"name", "lookup"}, {"arguments", "{\"q\":\"cat\"}"}}}}}));
  sse += sse_finish_event("tool_calls");
  sse += kDone;
  mock.server().Post("/v1/chat/completions",
                     [&](const httplib::Request&, httplib::Response& res) {
                       res.set_content(sse, "text/event-stream");
                     });

  // DSLEngine::decorate_provider 装配的真实链（含 CostTrackingDecorator）。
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
  auto req = req_with_tools();
  std::string deltas;
  TurnResponse out;
  const bool streamed = adapter.generate_stream(
      req, std::stop_token{}, [&](const std::string& d) { deltas += d; }, out);
  REQUIRE(streamed);
  REQUIRE(out.ok);
  REQUIRE(deltas == "hello ");
  REQUIRE(out.tool_calls.size() == 1);
  REQUIRE(out.tool_calls[0].id == "call_a");
  REQUIRE(out.tool_calls[0].name == "lookup");
  REQUIRE(out.tool_calls[0].arguments == "{\"q\":\"cat\"}");
  REQUIRE(out.finish_reason == "tool_calls");
}

TEST_CASE("AC-3 guard (b): broken middle chain falls back without losing tool_calls",
          "[toolcall_streaming]") {
  HttpMockServer mock;
  std::mutex mu;
  std::vector<nlohmann::json> bodies;
  mock.server().Post("/v1/chat/completions",
                     [&](const httplib::Request& req, httplib::Response& res) {
                       auto body = nlohmann::json::parse(req.body);
                       {
                         std::lock_guard<std::mutex> lk(mu);
                         bodies.push_back(body);
                       }
                       if (body.value("stream", false)) {
                         std::string sse;
                         sse += sse_tool_event(nlohmann::json::array(
                             {{{"index", 0},
                               {"id", "call_a"},
                               {"type", "function"},
                               {"function", {{"name", "lookup"}, {"arguments", "{}"}}}}}));
                         sse += sse_finish_event("tool_calls");
                         sse += kDone;
                         res.set_content(sse, "text/event-stream");
                       } else {
                         res.set_content(nonstream_tool_response().dump(),
                                         "application/json");
                       }
                     });

  auto budget = std::make_shared<RecordingBudget>();
  auto cloud = std::make_unique<CloudLLMAdapter>(config_for(mock));
  auto broken = std::make_unique<BrokenForwardProvider>(std::move(cloud));
  auto chain = std::make_unique<CostTrackingDecorator>(std::move(broken), budget);
  TurnProviderAdapter adapter(*chain, /*enable_streaming=*/true);

  auto req = req_with_tools();
  req.messages[0].content = "hi";
  TurnResponse out;
  std::string deltas;
  const bool streamed = adapter.generate_stream(
      req, std::stop_token{}, [&](const std::string& d) { deltas += d; }, out);
  REQUIRE_FALSE(streamed);  // 探测到链断 ⇒ 回落
  REQUIRE(deltas.empty());

  out = adapter.generate(req, std::stop_token{});
  REQUIRE(out.ok);
  REQUIRE(out.tool_calls.size() == 1);
  REQUIRE(out.tool_calls[0].id == "call_a");
  REQUIRE(out.tool_calls[0].name == "lookup");

  // 兜底扣费：丢流时按 max_tokens 记一次（测试里默认 2048）。
  auto tokens = budget->tokens();
  REQUIRE(std::count(tokens.begin(), tokens.end(), 2048) == 1);
  std::lock_guard<std::mutex> lk(mu);
  int stream_true = 0;
  int stream_false = 0;
  for (const auto& b : bodies) {
    if (b.value("stream", false)) ++stream_true;
    else ++stream_false;
  }
  REQUIRE(stream_false == 1);
  REQUIRE(stream_true <= 1);
}

TEST_CASE("AC-4/AC-5: SSE tool_calls aggregation, interleaved indexes, tail blocks",
          "[toolcall_streaming]") {
  HttpMockServer mock;
  std::string sse;
  sse += sse_content_event("intro");
  nlohmann::json tc_a = {{"index", 0},
                         {"id", "call_a"},
                         {"type", "function"},
                         {"function",
                          {{"name", "lookup"}, {"arguments", "{\"q\":"}}}};
  sse += sse_tool_event(nlohmann::json::array({tc_a}));
  sse += sse_tool_event(nlohmann::json::array(
      {{{"index", 1},
        {"id", "call_b"},
        {"type", "function"},
        {"function", {{"name", "ping"}, {"arguments", "{}"}}}}}));
  sse += sse_tool_event(nlohmann::json::array(
      {{{"index", 0},
        {"function", {{"name", "lookup"}, {"arguments", "\"cat\"}"}}}}}));
  sse += sse_finish_event("tool_calls");
  sse += sse_event({{"usage", {{"prompt_tokens", 1}, {"completion_tokens", 2}}}});
  sse += kDone;
  mock.server().Post("/v1/chat/completions",
                     [&](const httplib::Request&, httplib::Response& res) {
                       res.set_content(sse, "text/event-stream");
                     });

  CloudLLMAdapter cloud(config_for(mock));
  TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
  auto req = req_with_tools();
  TurnResponse out;
  std::string deltas;
  REQUIRE(adapter.generate_stream(
      req, std::stop_token{}, [&](const std::string& d) { deltas += d; }, out));
  REQUIRE(out.ok);
  REQUIRE(deltas == "intro");
  REQUIRE(out.tool_calls.size() == 2);
  REQUIRE(out.tool_calls[0].id == "call_a");
  REQUIRE(out.tool_calls[0].name == "lookup");
  REQUIRE(out.tool_calls[0].arguments == "{\"q\":\"cat\"}");
  REQUIRE(out.tool_calls[1].id == "call_b");
  REQUIRE(out.tool_calls[1].name == "ping");
  REQUIRE(out.finish_reason == "tool_calls");
  REQUIRE(out.usage.estimated);
  REQUIRE(out.usage.completion_tokens > 0);  // AC-13 工具参数计入完成估算
}

TEST_CASE("AC-5 finish_reason length tail is preserved", "[toolcall_streaming]") {
  HttpMockServer mock;
  std::string sse;
  sse += sse_content_event("part");
  sse += sse_finish_event("length");
  sse += kDone;
  mock.server().Post("/v1/chat/completions",
                     [&](const httplib::Request&, httplib::Response& res) {
                       res.set_content(sse, "text/event-stream");
                     });
  CloudLLMAdapter cloud(config_for(mock));
  TurnRequest req;
  req.messages.push_back(ChatMessage("user", "hi"));
  TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
  TurnResponse out;
  REQUIRE(adapter.generate_stream(req, std::stop_token{},
                                  [](const std::string&) {}, out));
  REQUIRE(out.ok);
  REQUIRE(out.finish_reason == "length");
}

TEST_CASE("AC-6 stream error and unavailable provider set ok=false",
          "[toolcall_streaming]") {
  {
    HttpMockServer mock;
    mock.server().Post("/v1/chat/completions",
                       [&](const httplib::Request&, httplib::Response& res) {
                         res.set_content(
                             "data: {\"error\":{\"message\":\"boom\"}}\n\n",
                             "text/event-stream");
                       });
    CloudLLMAdapter cloud(config_for(mock));
    TurnRequest req;
    req.messages.push_back(ChatMessage("user", "hi"));
    TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
    TurnResponse out;
    REQUIRE(adapter.generate_stream(req, std::stop_token{},
                                    [](const std::string&) {}, out));
    REQUIRE_FALSE(out.ok);
  }
  {
    LLMConfig cfg;
    cfg.provider = "openai";
    cfg.model = "m";
    cfg.api_key = "";  // unavailable
    CloudLLMAdapter cloud(cfg);
    TurnRequest req;
    req.messages.push_back(ChatMessage("user", "hi"));
    TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
    TurnResponse out;
    REQUIRE(adapter.generate_stream(req, std::stop_token{},
                                    [](const std::string&) {}, out));
    REQUIRE_FALSE(out.ok);
  }
}

TEST_CASE("AC-7 protocol integrity failures set ok=false", "[toolcall_streaming]") {
  auto run_sse = [](const std::string& sse) {
    HttpMockServer mock;
    mock.server().Post("/v1/chat/completions",
                       [&](const httplib::Request&, httplib::Response& res) {
                         res.set_content(sse, "text/event-stream");
                       });
    CloudLLMAdapter cloud(config_for(mock));
    TurnProviderAdapter adapter(cloud, /*enable_streaming=*/true);
    auto req = req_with_tools();
    TurnResponse out;
    (void)adapter.generate_stream(req, std::stop_token{},
                                  [](const std::string&) {}, out);
    return out;
  };

  SECTION("finish_reason tool_calls but empty aggregate") {
    std::string sse = sse_finish_event("tool_calls");
    sse += kDone;
    auto out = run_sse(sse);
    REQUIRE_FALSE(out.ok);
  }
  SECTION("missing name") {
    std::string sse;
    sse += sse_tool_event(nlohmann::json::array(
        {{{"index", 0},
          {"id", "call_a"},
          {"type", "function"},
          {"function", {{"arguments", "{}"}}}}}));
    sse += sse_finish_event("tool_calls");
    sse += kDone;
    auto out = run_sse(sse);
    REQUIRE_FALSE(out.ok);
  }
  SECTION("invalid arguments JSON") {
    std::string sse;
    sse += sse_tool_event(nlohmann::json::array(
        {{{"index", 0},
          {"id", "call_a"},
          {"type", "function"},
          {"function", {{"name", "lookup"}, {"arguments", "not-json"}}}}}));
    sse += sse_finish_event("tool_calls");
    sse += kDone;
    auto out = run_sse(sse);
    REQUIRE_FALSE(out.ok);
  }
  SECTION("missing index collides with existing slot id") {
    std::string sse;
    sse += sse_tool_event(nlohmann::json::array(
        {{{"index", 0},
          {"id", "call_a"},
          {"type", "function"},
          {"function", {{"name", "lookup"}, {"arguments", "{}"}}}}}));
    sse += sse_tool_event(nlohmann::json::array(
        {{{"id", "call_b"},
          {"type", "function"},
          {"function", {{"name", "other"}, {"arguments", "{}"}}}}}));
    sse += sse_finish_event("tool_calls");
    sse += kDone;
    auto out = run_sse(sse);
    REQUIRE_FALSE(out.ok);
  }
}

TEST_CASE("AC-13 non-streaming tool rounds also estimate completion tokens",
          "[toolcall_streaming]") {
  MockLLMProvider mock;
  std::vector<ToolCall> calls{{"call_a", "lookup", "{\"q\":\"cat\"}"}};
  mock.enqueue_tool_calls(calls);
  TurnProviderAdapter adapter(mock, /*enable_streaming=*/false);
  TurnRequest req;
  req.messages.push_back(ChatMessage("user", "hi"));
  TurnResponse out = adapter.generate(req, std::stop_token{});
  REQUIRE(out.ok);
  REQUIRE(out.usage.estimated);
  REQUIRE(out.usage.completion_tokens > 0);
}
