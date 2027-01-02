// tests/test_llm_tool_protocol.cpp
// ADR-0091 §二.1 的落地守卫：provider 抽象必须能承载 messages 数组 / tools 声明集 /
// tool_calls 响应（这是原生 function calling 的**协议必需**承载，不是可选增强）。
//
// 用 HttpMockServer 捕获真实请求体（不经私有 build_request_body），确保「实际发出去的
// HTTP 请求」符合协议，而不只是结构体能构造。
//
// 本文件同时 include httplib.h（HttpMockServer）并链接 cloud_adapter —— 这是曾经触发
// ODR 崩溃（ClientImpl 析构 SIGSEGV）的组合。2026-11-28 已把 CPPHTTPLIB_OPENSSL_SUPPORT
// 改为**全局编译定义**（根 CMakeLists + scripts/check-httplib-macro.sh 守卫），
// 下面的 "cloud adapter" 用例就是该修复的回归守卫。
#include "catch_amalgamated.hpp"
#include "test_helpers/http_mock_server.h"

#include "common/llm/cloud_adapter.h"
#include "common/llm/http_adapter.h"
#include "common/llm/llm_types.h"
#include "common/llm/mock_provider.h"
#include "common/llm/turn_provider_adapter.h"
#include "common/tools/registry.h"
#include "agenticdsl/tools/secure_tool_registry.h"
#include "agenticdsl/contract/itool_registry.h"
#include "agenticdsl/tools/tool_specs.h"
#include "agenticdsl/tools/tool_activity_set.h"
#include "agenticdsl/tools/tool_call_executor.h"
#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/contract/model_catalog.h"

#include <atomic>
#include <mutex>
#include <string>

using agenticdsl::ChatMessage;
using agenticdsl::GenerationRequest;
using agenticdsl::ToolCall;
using agenticdsl::ToolSpec;
using agenticdsl::test::HttpMockServer;

namespace {

agenticdsl::LLMConfig make_cfg(int port) {
  agenticdsl::LLMConfig cfg;
  cfg.api_url = "127.0.0.1:" + std::to_string(port);  // httplib 期望 host:port（scheme 由 SSL 开关决定）
  cfg.api_endpoint = "/chat/completions";
  cfg.api_key = "test-key";
  cfg.model = "test-model";
  cfg.provider = "openai";
  return cfg;
}

// 捕获最后一次请求体
struct Captured {
  std::mutex mu;
  std::string body;
  void set(const std::string& b) {
    std::lock_guard<std::mutex> lk(mu);
    body = b;
  }
  std::string get() {
    std::lock_guard<std::mutex> lk(mu);
    return body;
  }
};

}  // namespace

TEST_CASE("request carries messages array and tools declaration set",
          "[llm][tool-protocol]") {
  HttpMockServer mock;
  Captured cap;
  mock.server().Post("/chat/completions", [&cap](const httplib::Request& req,
                                                 httplib::Response& res) {
    cap.set(req.body);
    res.set_content(
        R"({"choices":[{"message":{"role":"assistant","content":"ok"},"finish_reason":"stop"}],)"
        R"("usage":{"prompt_tokens":3,"completion_tokens":1}})",
        "application/json");
  });

  agenticdsl::HttpLLMAdapter adapter(make_cfg(mock.port()));

  GenerationRequest req;
  req.prompt = "SHOULD_BE_IGNORED";  // messages 非空 ⇒ prompt 不参与组装
  req.messages = {
      ChatMessage{"system", "you are a coding agent"},
      ChatMessage{"user", "read a.txt"},
      ChatMessage{"assistant", ""},
      ChatMessage{"tool", "file content", "call_1", "fs/read"},
  };
  req.tools.push_back(ToolSpec{
      "fs/read", "Read file content",
      nlohmann::json{{"type", "object"},
                     {"properties", {{"path", {{"type", "string"}}}}},
                     {"required", nlohmann::json::array({"path"})}}});

  auto result = adapter.generate(req, std::stop_token{});
  if (!result.has_value()) INFO("llm error: " << result.error().message);
  REQUIRE(result.has_value());

  auto body = nlohmann::json::parse(cap.get());
  REQUIRE(body.contains("messages"));
  REQUIRE(body["messages"].is_array());
  REQUIRE(body["messages"].size() == 4);
  REQUIRE(body["messages"][0]["role"] == "system");
  REQUIRE(body["messages"][1]["role"] == "user");
  // role:"tool" 回填必须带 tool_call_id（协议闭环）
  REQUIRE(body["messages"][3]["role"] == "tool");
  REQUIRE(body["messages"][3]["tool_call_id"] == "call_1");
  // prompt 不应在 messages 模式下被当成第二条 user 消息注入
  for (const auto& m : body["messages"]) {
    REQUIRE(m["content"].get<std::string>().find("SHOULD_BE_IGNORED") ==
            std::string::npos);
  }
  // tools 声明集：OpenAI/DeepSeek 兼容格式
  REQUIRE(body.contains("tools"));
  REQUIRE(body["tools"].is_array());
  REQUIRE(body["tools"].size() == 1);
  REQUIRE(body["tools"][0]["type"] == "function");
  REQUIRE(body["tools"][0]["function"]["name"] == "fs/read");
  // V-F1 / V6 要求每项含 name / description / input_schema —— description 也必须真的下发
  REQUIRE(body["tools"][0]["function"]["description"] == "Read file content");
  REQUIRE(body["tools"][0]["function"]["parameters"]["required"][0] == "path");
}

TEST_CASE("assistant tool_calls are serialized so tool messages can be traced back",
          "[llm][tool-protocol][roundtrip]") {
  // 2026-11-30 真实 LLM 验收发现的协议 bug：assistant 消息只带文本、丢了 tool_calls
  // ⇒ 请求里出现「回答了不存在调用」的 tool 消息（DashScope 容忍，但模型看不到自己请求过什么，
  //   于是反复重做同一件事直到 max_turns）。
  HttpMockServer mock;
  Captured cap;
  mock.server().Post("/chat/completions", [&cap](const httplib::Request& req,
                                                 httplib::Response& res) {
    cap.set(req.body);
    res.set_content(
        R"({"choices":[{"message":{"role":"assistant","content":"ok"},"finish_reason":"stop"}],)"
        R"("usage":{"prompt_tokens":2,"completion_tokens":1}})",
        "application/json");
  });

  agenticdsl::HttpLLMAdapter adapter(make_cfg(mock.port()));

  agenticdsl::ChatMessage assistant{"assistant", ""};
  assistant.tool_calls = {agenticdsl::ToolCall{"call_9", "fs/read", R"({"path":"a.txt"})"}};

  GenerationRequest req;
  req.messages = {
      ChatMessage{"user", "read a.txt"},
      assistant,
      ChatMessage{"tool", "file body", "call_9", "fs/read"},
  };
  req.tools.push_back(ToolSpec{"fs/read", "Read file content",
                               nlohmann::json{{"type", "object"}}});

  auto result = adapter.generate(req, std::stop_token{});
  REQUIRE(result.has_value());

  auto body = nlohmann::json::parse(cap.get());
  REQUIRE(body["messages"].size() == 3);
  const auto& asst = body["messages"][1];
  REQUIRE(asst["role"] == "assistant");
  REQUIRE(asst.contains("tool_calls"));
  REQUIRE(asst["tool_calls"].size() == 1);
  REQUIRE(asst["tool_calls"][0]["id"] == "call_9");
  REQUIRE(asst["tool_calls"][0]["type"] == "function");
  REQUIRE(asst["tool_calls"][0]["function"]["name"] == "fs/read");
  REQUIRE(asst["tool_calls"][0]["function"]["arguments"] == R"({"path":"a.txt"})");
  // 空 content 必须显式为 null（OpenAI 兼容：tool_calls 消息的 content 可为 null）
  REQUIRE(asst["content"].is_null());
  // tool 消息仍带 tool_call_id（与上面 id 对应）
  REQUIRE(body["messages"][2]["tool_call_id"] == "call_9");
}

TEST_CASE("request without messages keeps the legacy single-user-message shape",
          "[llm][tool-protocol]") {
  HttpMockServer mock;
  Captured cap;
  mock.server().Post("/chat/completions", [&cap](const httplib::Request& req,
                                                 httplib::Response& res) {
    cap.set(req.body);
    res.set_content(
        R"({"choices":[{"message":{"content":"ok"},"finish_reason":"stop"}]})",
        "application/json");
  });

  agenticdsl::HttpLLMAdapter adapter(make_cfg(mock.port()));
  GenerationRequest req;
  req.prompt = "legacy prompt";

  auto result = adapter.generate(req, std::stop_token{});
  REQUIRE(result.has_value());

  auto body = nlohmann::json::parse(cap.get());
  REQUIRE(body["messages"].size() == 1);
  REQUIRE(body["messages"][0]["role"] == "user");
  REQUIRE(body["messages"][0]["content"] == "legacy prompt");
  REQUIRE_FALSE(body.contains("tools"));  // 无声明集 ⇒ 不下发
}

TEST_CASE("response with content:null and tool_calls parses without error",
          "[llm][tool-protocol]") {
  // ADR-0091 §一.1：原生 tool-calling 响应的 content 是 null。旧实现无条件
  // get<std::string>() → type_error → 误报 InvalidRequest（真机实测的断点）。
  HttpMockServer mock;
  mock.server().Post("/chat/completions", [](const httplib::Request&,
                                             httplib::Response& res) {
    res.set_content(
        R"({"choices":[{"message":{"role":"assistant","content":null,)"
        R"("tool_calls":[{"id":"call_a","type":"function",)"
        R"("function":{"name":"fs/read","arguments":"{\"path\":\"a.txt\"}"}},)"
        R"({"id":"call_b","type":"function",)"
        R"("function":{"name":"fs/list","arguments":"{}"}}]},)"
        R"("finish_reason":"tool_calls"}],)"
        R"("usage":{"prompt_tokens":10,"completion_tokens":5}})",
        "application/json");
  });

  agenticdsl::HttpLLMAdapter adapter(make_cfg(mock.port()));
  GenerationRequest req;
  req.prompt = "read a.txt";

  auto result = adapter.generate(req, std::stop_token{});
  if (!result.has_value()) INFO("llm error: " << result.error().message);
  REQUIRE(result.has_value());

  const auto& r = result.value();
  REQUIRE(r.text.empty());  // 模型选择调工具 ⇒ 空 text 是正常情况
  REQUIRE(r.tool_calls.size() == 2);
  REQUIRE(r.tool_calls[0].id == "call_a");
  REQUIRE(r.tool_calls[0].name == "fs/read");
  REQUIRE(nlohmann::json::parse(r.tool_calls[0].arguments)["path"] == "a.txt");
  REQUIRE(r.tool_calls[1].name == "fs/list");
  REQUIRE(r.finish_reason == "tool_calls");
}

TEST_CASE("cloud adapter works when the test TU also includes httplib.h (ODR guard)",
          "[llm][tool-protocol][odr-guard]") {
  // 回归守卫：CPPHTTPLIB_OPENSSL_SUPPORT 曾是 TU 内 define ⇒ 本组合（测试 TU include
  // httplib.h + 链接 cloud_adapter）在 ClientImpl 析构里 SIGSEGV。
  HttpMockServer mock;
  Captured cap;
  mock.server().Post("/chat/completions", [&cap](const httplib::Request& req,
                                                 httplib::Response& res) {
    cap.set(req.body);
    res.set_content(
        R"({"choices":[{"message":{"content":null,)"
        R"("tool_calls":[{"id":"c1","type":"function","function":{"name":"fs/read","arguments":"{}"}}]},)"
        R"("finish_reason":"tool_calls"}]})",
        "application/json");
  });

  agenticdsl::CloudLLMAdapter adapter(make_cfg(mock.port()));
  GenerationRequest req;
  req.messages = {ChatMessage{"user", "read a.txt"}};
  req.tools.push_back(ToolSpec{"fs/read", "Read file content", nlohmann::json::object()});

  auto result = adapter.generate(req, std::stop_token{});
  if (!result.has_value()) INFO("llm error: " << result.error().message);
  REQUIRE(result.has_value());
  REQUIRE(result->tool_calls.size() == 1);
  REQUIRE(result->tool_calls[0].name == "fs/read");
  // 请求体确实带上了 messages + tools（与 HTTP 层一致）
  auto body = nlohmann::json::parse(cap.get());
  REQUIRE(body["messages"][0]["role"] == "user");
  REQUIRE(body["tools"][0]["function"]["name"] == "fs/read");
}

TEST_CASE("mock provider can emit tool_calls (protocol shape without a real LLM)",
          "[llm][tool-protocol][mock]") {
  // V-F1 / V1 类判据的前置：无 key 的 CI 上也要能测「模型返回 tool_calls」。
  agenticdsl::MockLLMProvider mock;
  mock.enqueue_tool_calls({
      ToolCall{"call_1", "fs/read", R"({"path":"a.txt"})"},
      ToolCall{"call_2", "fs/list", R"({"path":"."})"},
  });

  GenerationRequest req;
  req.prompt = "read a.txt and list .";
  auto result = mock.generate(req, std::stop_token{});

  REQUIRE(result.has_value());
  REQUIRE(result->text.empty());
  REQUIRE(result->tool_calls.size() == 2);
  REQUIRE(result->tool_calls[0].id == "call_1");
  REQUIRE(result->tool_calls[1].name == "fs/list");
  REQUIRE(result->finish_reason == "tool_calls");
  REQUIRE(mock.call_count() == 1);
}

// ── 元数据通路（ADR-0091 §二.6）：模型侧声明集的唯一来源 ────────────────────
TEST_CASE("ToolRegistry exposes metadata with input_schema through the contract",
          "[llm][tool-protocol][metadata]") {
  agenticdsl::ToolRegistry registry;
  agenticdsl::ToolMetadata meta{
      .name = "fs/read",
      .description = "Read file content",
      .domain = "fs",
      .category = agenticdsl::ToolCategory::ReadOnly,
      .min_layer = agenticdsl::LayerProfile::Workflow,
      .approval = agenticdsl::ApprovalPolicy{},
  };
  meta.input_schema = nlohmann::json{
      {"type", "object"},
      {"properties", {{"path", {{"type", "string"}}}}},
      {"required", nlohmann::json::array({"path"})}};
  registry.register_tool_function(
      "fs/read", meta,
      [](const std::unordered_map<std::string, std::string>&) { return nlohmann::json{{"ok", true}}; });

  // 通过**契约接口**取（模型侧拿到的就是 IToolRegistry&）
  agenticdsl::IToolRegistry& iface = registry;
  // ToolRegistry 构造时会注册默认工具 ⇒ 按名字查找，不断言总量
  auto metas = iface.list_metadata();
  const agenticdsl::ToolMetadata* found = nullptr;
  for (const auto& [name, m] : metas) {
    if (name == "fs/read") found = &m;
  }
  REQUIRE(found != nullptr);
  REQUIRE(found->input_schema.has_value());
  REQUIRE(found->input_schema->at("required")[0] == "path");
  REQUIRE(found->description == "Read file content");
}

TEST_CASE("SecureToolRegistry delegates metadata to the wrapped registry",
          "[llm][tool-protocol][metadata]") {
  agenticdsl::ToolRegistry inner;
  agenticdsl::ToolMetadata meta{
      .name = "shell/exec",
      .description = "Run a command",
      .domain = "shell",
      .category = agenticdsl::ToolCategory::Execute,
      .min_layer = agenticdsl::LayerProfile::Workflow,
      .approval = agenticdsl::ApprovalPolicy{},
  };
  meta.input_schema = nlohmann::json{{"type", "object"}};
  inner.register_tool_function(
      "shell/exec", meta,
      [](const std::unordered_map<std::string, std::string>&) { return nlohmann::json{{"ok", true}}; });

  agenticdsl::SecureToolRegistry secure(inner);
  agenticdsl::IToolRegistry& iface = secure;
  auto metas = iface.list_metadata();
  const agenticdsl::ToolMetadata* found = nullptr;
  for (const auto& [name, m] : metas) {
    if (name == "shell/exec") found = &m;
  }
  REQUIRE(found != nullptr);
  REQUIRE(found->input_schema.has_value());
}

// ── 声明集组装（ADR-0091 §二.6 / V10）──────────────────────────────────────
TEST_CASE("build_tool_specs assembles declaration set from registry metadata",
          "[llm][tool-protocol][declaration]") {
  agenticdsl::ToolRegistry registry;
  auto add = [&registry](const std::string& name, const std::string& desc,
                         bool with_schema) {
    agenticdsl::ToolMetadata meta{
        .name = name, .description = desc, .domain = "test",
        .category = agenticdsl::ToolCategory::ReadOnly,
        .min_layer = agenticdsl::LayerProfile::Workflow,
        .approval = agenticdsl::ApprovalPolicy{}};
    if (with_schema) {
      meta.input_schema = nlohmann::json{{"type", "object"},
                                         {"properties", {{"path", {{"type", "string"}}}}},
                                         {"required", nlohmann::json::array({"path"})}};
    }
    registry.register_tool_function(
        name, meta, [](const std::unordered_map<std::string, std::string>&) {
          return nlohmann::json{{"ok", true}};
        });
  };
  add("t/with_schema", "has schema", true);
  add("t/no_schema", "no schema", false);

  SECTION("按名字取：有 schema 的直传，无 schema 的显式降级") {
    auto r = agenticdsl::build_tool_specs(registry, {"t/with_schema", "t/no_schema"});
    REQUIRE(r.specs.size() == 2);
    REQUIRE(r.specs[0].name == "t/with_schema");
    REQUIRE(r.specs[0].input_schema.at("required")[0] == "path");
    REQUIRE(r.degraded == std::vector<std::string>{"t/no_schema"});
    REQUIRE(r.specs[1].description.find("no schema available") != std::string::npos);
    REQUIRE(r.specs[1].input_schema.at("type") == "object");
  }

  SECTION("请求名不存在：进 missing，不伪造 spec") {
    auto r = agenticdsl::build_tool_specs(registry, {"t/does_not_exist"});
    REQUIRE(r.specs.empty());
    REQUIRE(r.missing == std::vector<std::string>{"t/does_not_exist"});
  }

  SECTION("空名字列表 = 全部工具（含 registry 默认工具）") {
    auto r = agenticdsl::build_tool_specs(registry, {});
    REQUIRE(r.specs.size() >= 2);
    bool has_with = false, has_no = false;
    for (const auto& s : r.specs) {
      if (s.name == "t/with_schema") has_with = true;
      if (s.name == "t/no_schema") has_no = true;
    }
    REQUIRE(has_with);
    REQUIRE(has_no);
  }
}

// ── 工具执行回路（ADR-0091 §二.4）──────────────────────────────────────────
TEST_CASE("execute_tool_calls: order preserved, failures are results not exceptions",
          "[llm][tool-protocol][execution]") {
  agenticdsl::ToolRegistry registry;
  registry.register_tool_function(
      "t/ok", agenticdsl::ToolMetadata{.name = "t/ok", .description = "ok", .domain = "t",
                                       .category = agenticdsl::ToolCategory::ReadOnly,
                                       .min_layer = agenticdsl::LayerProfile::Workflow,
                                       .approval = agenticdsl::ApprovalPolicy{}},
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"value", 42}};
      });
  registry.register_tool_function(
      "t/throws", agenticdsl::ToolMetadata{.name = "t/throws", .description = "throws", .domain = "t",
                                           .category = agenticdsl::ToolCategory::ReadOnly,
                                           .min_layer = agenticdsl::LayerProfile::Workflow,
                                           .approval = agenticdsl::ApprovalPolicy{}},
      [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
        throw std::runtime_error("boom");
      });

  std::vector<ToolCall> calls = {
      ToolCall{"c1", "t/ok", R"({"x":1})"},
      ToolCall{"c2", "t/not_registered", "{}"},
      ToolCall{"c3", "t/throws", "{}"},
  };

  auto batch = agenticdsl::execute_tool_calls(registry, calls);

  REQUIRE(batch.outcomes.size() == 3);
  REQUIRE(batch.outcomes[0].ok());
  REQUIRE(batch.outcomes[1].result.error_code == agenticdsl::ErrorCode::ToolNotRegistered);
  REQUIRE(batch.outcomes[2].result.error_code == agenticdsl::ErrorCode::Unknown);
  REQUIRE(batch.outcomes[2].result.meta["error_message"].get<std::string>().find("boom") !=
          std::string::npos);
  REQUIRE_FALSE(batch.all_ok());

  // 回填消息：顺序 = 调用顺序，tool_call_id 原样带回（协议闭环）
  REQUIRE(batch.tool_messages.size() == 3);
  for (size_t i = 0; i < 3; ++i) {
    REQUIRE(batch.tool_messages[i].role == "tool");
    REQUIRE(batch.tool_messages[i].tool_call_id == calls[i].id);
    REQUIRE(batch.tool_messages[i].tool_name == calls[i].name);
  }
  // 错误也要能回给模型（可读）
  auto err_msg = nlohmann::json::parse(batch.tool_messages[1].content);
  REQUIRE(err_msg["ok"] == false);
  REQUIRE(err_msg["meta"]["error_message"].get<std::string>().find("not registered") !=
          std::string::npos);
}

TEST_CASE("execute_tool_calls emits tool.execution events including failures",
          "[llm][tool-protocol][execution][events]") {
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  std::vector<std::pair<std::string, nlohmann::json>> seen;
  std::mutex seen_mu;
  bus->subscribe("tool.execution.start", [&](const agenticdsl::BusEvent& e) {
    std::lock_guard<std::mutex> lk(seen_mu);
    seen.push_back({e.topic, e.payload.data});
  });
  bus->subscribe("tool.execution.end", [&](const agenticdsl::BusEvent& e) {
    std::lock_guard<std::mutex> lk(seen_mu);
    seen.push_back({e.topic, e.payload.data});
  });

  agenticdsl::ToolRegistry registry;  // 默认工具集；未注册名走失败路径
  std::vector<ToolCall> calls = {ToolCall{"c1", "t/nope", "{}"}};
  auto batch = agenticdsl::execute_tool_calls(registry, calls, "sess-1", bus.get());
  REQUIRE_FALSE(batch.all_ok());

  bus->wait_for_drain();
  std::lock_guard<std::mutex> lk(seen_mu);
  REQUIRE(seen.size() == 2);  // start + end（失败也发 end）
  REQUIRE(seen[0].first == "tool.execution.start");
  REQUIRE(seen[1].first == "tool.execution.end");
  REQUIRE(seen[1].second["ok"] == false);
}

// ── harness turn 契约适配（ADR-0090 §二.4 / §二.5）─────────────────────────
namespace {

/// 极简 recording provider：记录最后一次请求，返回脚本化响应。
class TurnRecordingProvider : public agenticdsl::ILLMProvider {
 public:
  agenticdsl::GenerationRequest last_request;
  int call_count = 0;
  agenticdsl::GenerationResult canned;
  bool fail = false;

  std::expected<agenticdsl::GenerationResult, agenticdsl::LLMError>
  generate(const agenticdsl::GenerationRequest& req, std::stop_token) override {
    last_request = req;
    ++call_count;
    if (fail) {
      return std::unexpected(agenticdsl::LLMError(
          agenticdsl::LLMError::Code::ServerError, "upstream 500"));
    }
    return canned;
  }

  std::unique_ptr<agenticdsl::IGenerationStream> generate_stream(
      const agenticdsl::GenerationRequest&, std::stop_token) override {
    return nullptr;
  }

  std::vector<ModelInfo> available_models() const override { return {}; }
};

}  // namespace

TEST_CASE("TurnProviderAdapter forwards messages/tools and maps tool_calls + usage back",
          "[llm][tool-protocol][turn-contract]") {
  TurnRecordingProvider provider;
  provider.canned.text = "";
  provider.canned.prompt_tokens = 120;
  provider.canned.completion_tokens = 30;
  provider.canned.tool_calls = {agenticdsl::ToolCall{"call-1", "fs/read", R"({"path":"a.txt"})"}};

  agenticdsl::TurnProviderAdapter adapter(provider);

  agenticdsl::TurnRequest req;
  req.model = "deepseek-chat";
  req.messages = {agenticdsl::ChatMessage{"system", "be brief"},
                  agenticdsl::ChatMessage{"user", "read a.txt"}};
  agenticdsl::ToolSpec spec;
  spec.name = "fs/read";
  spec.description = "Read a file";
  spec.input_schema = nlohmann::json{{"type", "object"}};
  req.tools = {spec};

  auto resp = adapter.generate(req, {});

  // 请求侧：messages / tools / model 真的进了 GenerationRequest
  REQUIRE(provider.call_count == 1);
  REQUIRE(provider.last_request.messages.size() == 2);
  REQUIRE(provider.last_request.messages[0].role == "system");
  REQUIRE(provider.last_request.messages[1].content == "read a.txt");
  REQUIRE(provider.last_request.tools.size() == 1);
  REQUIRE(provider.last_request.tools[0].name == "fs/read");
  REQUIRE(provider.last_request.params.model == "deepseek-chat");

  // 响应侧：text 为空 + tool_calls 非空 = 正常（不是错误）
  REQUIRE(resp.ok);
  REQUIRE(resp.text.empty());
  REQUIRE(resp.tool_calls.size() == 1);
  REQUIRE(resp.tool_calls[0].id == "call-1");
  REQUIRE(resp.tool_calls[0].name == "fs/read");
  REQUIRE(resp.usage.prompt_tokens == 120);
  REQUIRE(resp.usage.completion_tokens == 30);
  REQUIRE_FALSE(resp.usage.estimated);
  // ADR-0096 D4/H3：USD 由适配器按价目表填入（ledger 为唯一权威源）；
  // deepseek-chat 不命中已知价目表 ⇒ 默认价 => estimated（cost_known=false）。
  REQUIRE(resp.usage.cost_usd == Catch::Approx(150 * 0.000001));
  REQUIRE_FALSE(resp.usage.cost_known);
}

TEST_CASE("TurnProviderAdapter forwards the thinking level and leaves it unset otherwise",
          "[llm][tool-protocol][turn-contract][pi-17]") {
  // Pi #17：思考级别的**传播**环节。`TurnRequest` 携带 → `GenerationRequest::params` 消费
  // （provider 侧 `resolve_request_options` 读的就是 `in.params.thinking_level`）。
  TurnRecordingProvider provider;
  agenticdsl::TurnProviderAdapter adapter(provider);

  SECTION("显式设置 ⇒ params 带上该级别") {
    agenticdsl::TurnRequest req;
    req.messages = {agenticdsl::ChatMessage{"user", "hi"}};
    req.thinking_level = agenticdsl::ThinkingLevel::high;

    auto resp = adapter.generate(req, {});
    REQUIRE(resp.ok);
    REQUIRE(provider.call_count == 1);
    REQUIRE(provider.last_request.params.thinking_level.has_value());
    REQUIRE(*provider.last_request.params.thinking_level ==
            agenticdsl::ThinkingLevel::high);
  }

  SECTION("未设置 ⇒ params 不带级别（不请求）") {
    agenticdsl::TurnRequest req;
    req.messages = {agenticdsl::ChatMessage{"user", "hi"}};

    auto resp = adapter.generate(req, {});
    REQUIRE(resp.ok);
    REQUIRE(provider.call_count == 1);
    REQUIRE_FALSE(provider.last_request.params.thinking_level.has_value());
  }
  // ⚠️ **没有**「覆盖 provider 侧既有配置」这一条：实测本仓 provider 侧
  //    **没有** thinking_level 的配置路径（`config_.thinking_level` 零读点、
  //    `llm_config.json` 无该键、adapter 的 `effective` 只从 `config_` 覆盖
  //    `provider`/`top_p`）⇒ 那个 GIVEN **不可构造** ⇒ 该断言是重言式。
  //    （critic 2026-12-09 指出：把适配器改成无条件赋值后本文件仍全绿 ⇒ 无判别力。）
}

TEST_CASE("TurnProviderAdapter reports failures as ok=false without throwing",
          "[llm][tool-protocol][turn-contract]") {
  TurnRecordingProvider provider;
  agenticdsl::TurnProviderAdapter adapter(provider);

  SECTION("空 messages 直接拒绝（不发请求）") {
    agenticdsl::TurnRequest req;  // messages 为空
    auto resp = adapter.generate(req, {});
    REQUIRE_FALSE(resp.ok);
    REQUIRE(resp.error_message.find("must not be empty") != std::string::npos);
    REQUIRE(provider.call_count == 0);
  }

  SECTION("provider 返回 error ⇒ ok=false + 可读 message") {
    provider.fail = true;
    agenticdsl::TurnRequest req;
    req.messages = {agenticdsl::ChatMessage{"user", "hi"}};
    auto resp = adapter.generate(req, {});
    REQUIRE_FALSE(resp.ok);
    REQUIRE(resp.error_message == "upstream 500");
  }
}

TEST_CASE("TurnProviderAdapter estimates usage when provider reports zero tokens",
          "[llm][tool-protocol][turn-contract][usage]") {
  TurnRecordingProvider provider;
  provider.canned.text = std::string(40, 'x');  // 40 字符
  provider.canned.prompt_tokens = 0;
  provider.canned.completion_tokens = 0;
  agenticdsl::TurnProviderAdapter adapter(provider);

  agenticdsl::TurnRequest req;
  req.messages = {agenticdsl::ChatMessage{"user", std::string(80, 'y')}};
  auto resp = adapter.generate(req, {});

  REQUIRE(resp.ok);
  // ADR-0090 §二.5：provider 不给 usage ⇒ 估算并标 estimated=true，不得写死常量
  REQUIRE(resp.usage.estimated);
  REQUIRE(resp.usage.prompt_tokens == 20);      // 80 字符 / 4
  REQUIRE(resp.usage.completion_tokens == 10);  // 40 字符 / 4
}

// ── 工具活动集解析（B1.2：唯一入口 + 显式错误语义）──────────────────────────
TEST_CASE("resolve_tool_activity_set resolves the requested set and reports gaps explicitly",
          "[llm][tool-protocol][activity-set]") {
  agenticdsl::ToolRegistry registry;
  auto add = [&registry](const std::string& name, bool with_schema) {
    agenticdsl::ToolMetadata meta{
        .name = name, .description = "desc " + name, .domain = "t",
        .category = agenticdsl::ToolCategory::ReadOnly,
        .min_layer = agenticdsl::LayerProfile::Workflow,
        .approval = agenticdsl::ApprovalPolicy{}};
    if (with_schema) {
      meta.input_schema = nlohmann::json{{"type", "object"},
                                         {"properties", {{"path", {{"type", "string"}}}}},
                                         {"required", nlohmann::json::array({"path"})}};
    }
    registry.register_tool_function(
        name, meta, [](const std::unordered_map<std::string, std::string>&) {
          return nlohmann::json{{"ok", true}};
        });
  };
  add("t/a", true);
  add("t/b", true);
  add("t/no_schema", false);

  SECTION("按名取：声明集含 schema，且保持请求顺序") {
    auto set = agenticdsl::resolve_tool_activity_set(registry, {"t/b", "t/a"});
    REQUIRE(set.ok());
    REQUIRE(set.missing.empty());
    REQUIRE(set.specs.size() == 2);
    REQUIRE(set.specs[0].name == "t/b");
    REQUIRE(set.specs[1].name == "t/a");
    REQUIRE(set.specs[0].input_schema.at("required")[0] == "path");
  }

  SECTION("重复名去重（不重复下发）") {
    auto set = agenticdsl::resolve_tool_activity_set(registry, {"t/a", "t/a"});
    REQUIRE(set.ok());
    REQUIRE(set.specs.size() == 1);
  }

  SECTION("未注册工具名 ⇒ strict 下显式报错，缺失名可读") {
    auto set = agenticdsl::resolve_tool_activity_set(registry, {"t/a", "t/nope"});
    REQUIRE_FALSE(set.ok());
    REQUIRE(set.missing == std::vector<std::string>{"t/nope"});
    REQUIRE(set.error_message().find("t/nope") != std::string::npos);
    // 不伪造 spec：未注册的工具不进声明集
    REQUIRE(set.specs.size() == 1);
    REQUIRE(set.specs[0].name == "t/a");
  }

  SECTION("non-strict：缺失仍被回报，但不算失败（legacy 路径语义）") {
    auto set = agenticdsl::resolve_tool_activity_set(registry, {"t/nope"}, /*strict=*/false);
    REQUIRE(set.ok());
    REQUIRE(set.missing == std::vector<std::string>{"t/nope"});
    REQUIRE_FALSE(set.error_message().empty());
  }

  SECTION("无 schema 工具 ⇒ 显式降级（仍下发 + 标记）") {
    auto set = agenticdsl::resolve_tool_activity_set(registry, {"t/no_schema"});
    REQUIRE(set.ok());
    REQUIRE(set.degraded == std::vector<std::string>{"t/no_schema"});
    REQUIRE(set.specs.size() == 1);
    REQUIRE(set.specs[0].description.find("no schema available") != std::string::npos);
  }

  SECTION("空名单 = 全部工具") {
    auto set = agenticdsl::resolve_tool_activity_set(registry, {});
    REQUIRE(set.ok());
    REQUIRE(set.specs.size() >= 3);
  }
}

// ────────────────────────────────────────────────────────────────
// 参数展平：模型给的是 **JSON 对象**，工具要的是**扁平 string map**。
//
// 真实 LLM 验收（2026-11-30）发现的缺陷：执行回路曾把整个 arguments 串塞进 `args["input"]`
// ⇒ 所有按具体参数取值的工具（fs/read 取 path、fs/write 取 path+content、shell/exec 取 command）
// 在真实模型下**全部拿不到参数**；`fs/list`（path 可缺省）看起来「成功」，掩盖了问题。
// mock 测试没抓到是因为 stub 工具忽略参数 —— 这组用例就是补这个洞。
// ────────────────────────────────────────────────────────────────
namespace {

struct ArgCapture {
  std::unordered_map<std::string, std::string> last_args;
  int calls = 0;
};

}  // namespace

TEST_CASE("execute_tool_calls flattens JSON object arguments into the tool parameter map",
          "[llm][tool-protocol][args][flatten]") {
  ArgCapture cap;
  agenticdsl::ToolRegistry registry;
  agenticdsl::ToolMetadata meta{};
  meta.name = "demo/params";
  meta.description = "records its arguments";
  meta.domain = "demo";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  registry.register_tool_function(
      "demo/params", meta,
      [&cap](const std::unordered_map<std::string, std::string>& args) {
        cap.last_args = args;
        ++cap.calls;
        return nlohmann::json{{"ok", true}};
      });

  SECTION("JSON object is flattened key-by-key") {
    const auto batch = agenticdsl::execute_tool_calls(
        registry,
        {agenticdsl::ToolCall{"c1", "demo/params", R"({"path":"a.txt","max_bytes":10})"}},
        "s1");
    REQUIRE(batch.outcomes[0].ok());
    REQUIRE(cap.calls == 1);
    REQUIRE(cap.last_args.count("path") == 1);
    REQUIRE(cap.last_args["path"] == "a.txt");
    REQUIRE(cap.last_args["max_bytes"] == "10");     // 数字按 dump 变字符串
    REQUIRE(cap.last_args.count("input") == 0);      // 不再塞 input
  }

  SECTION("non-object JSON degrades to the legacy single input") {
    const auto batch = agenticdsl::execute_tool_calls(
        registry, {agenticdsl::ToolCall{"c1", "demo/params", R"("just text")"}}, "s1");
    REQUIRE(batch.outcomes[0].ok());
    REQUIRE(cap.last_args.count("input") == 1);
    REQUIRE(cap.last_args["input"] == "just text");
  }

  SECTION("invalid JSON is rejected with a readable InvalidParams error (tool not called)") {
    const auto batch = agenticdsl::execute_tool_calls(
        registry, {agenticdsl::ToolCall{"c1", "demo/params", "{not json"}}, "s1");
    REQUIRE_FALSE(batch.outcomes[0].ok());
    REQUIRE(batch.outcomes[0].result.error_code == agenticdsl::ErrorCode::InvalidParams);
    REQUIRE(batch.outcomes[0].result.meta["error_message"].get<std::string>().find(
                "not valid JSON") != std::string::npos);
    REQUIRE(cap.calls == 0);   // 非法参数不落到工具
    // 模型仍能看到可诊断错误（回填消息里带 error_message）
    REQUIRE(batch.tool_messages[0].content.find("InvalidParams") != std::string::npos);
  }
}
