// examples/pdk_chat_demo/tests/test_agent_harness_capability.cpp
// ADR-0091 §二.7.4 + §五 V8：能力表驱动的 fallback（**装配期能力位**）。
//
// 覆盖 V8 的三条可机判判据：
//  1) capable stub provider 装配 ⇒ `TurnRequest.tools` **非空**；
//  2) incapable stub provider 装配 ⇒ `TurnRequest.tools` **为空** 且走 free_text 路径，
//     模型**仍能成功调用一次工具**（fallback 必须正向可用）；
//  3) 能力位**未填**（nullopt）⇒ run **启动即 fail-fast**，错误信息含 `available_models`。
//
// 背景（ADR-0091 §二.7.4 裁决）：
//  能力表（`available_models()`）是 fallback 的**唯一触发源**；harness 物理上拿不到能力表
//  （`ITurnProvider` 只有一个虚函数）⇒ 走**装配期布尔**：`optional<bool>`，未填即 fail-fast。
//  裸 `bool` 被否决：`= false` 会让「宿主忘装配」静默退化成 free_text（有能力却不用）。
#include "catch_amalgamated.hpp"

#include "agent_harness.h"

#include "agenticdsl/contract/inmemory_bus.h"
#include "common/llm/llm_types.h"
#include "common/tools/registry.h"

#include <memory>
#include <string>
#include <vector>

using hydraforge::pdk::AgentHarness;
using hydraforge::pdk::HarnessConfig;

namespace {

/// 记录每次请求的脚本化 provider（与 test_agent_harness.cpp 同款）。
class ScriptedTurnProvider : public agenticdsl::ITurnProvider {
 public:
  std::vector<agenticdsl::TurnResponse> script;
  std::vector<agenticdsl::TurnRequest> requests;

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest& req,
                                     std::stop_token) override {
    requests.push_back(req);
    if (script.empty()) {
      agenticdsl::TurnResponse fallback;
      fallback.ok = true;
      fallback.text = "(no more scripted responses)";
      return fallback;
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

/// 带一个可执行工具的 registry；`calls` 记录工具**实际被执行**的次数。
agenticdsl::ToolRegistry make_echo_registry(int* calls) {
  agenticdsl::ToolRegistry registry;
  agenticdsl::ToolMetadata meta{
      .name = "demo/echo",
      .description = "Echo the input back",
      .domain = "demo",
      .category = agenticdsl::ToolCategory::ReadOnly,
      .min_layer = agenticdsl::LayerProfile::Workflow,
      .approval = agenticdsl::ApprovalPolicy{}};
  meta.input_schema = nlohmann::json{{"type", "object"},
                                     {"properties", {{"input", {{"type", "string"}}}}},
                                     {"required", nlohmann::json::array({"input"})}};
  registry.register_tool_function(
      "demo/echo", meta,
      [calls](const std::unordered_map<std::string, std::string>& args) {
        ++(*calls);
        auto it = args.find("input");
        return nlohmann::json{{"echo", it == args.end() ? std::string() : it->second}};
      });
  return registry;
}

/// 消息里是否含指定 role 的条目。
bool has_role(const std::vector<agenticdsl::ChatMessage>& messages, const std::string& role) {
  for (const auto& m : messages) {
    if (m.role == role) return true;
  }
  return false;
}

/// 消息里是否有提到某工具名的 system 条目（free_text 路径的工具索引）。
bool system_mentions(const std::vector<agenticdsl::ChatMessage>& messages,
                     const std::string& tool_name) {
  for (const auto& m : messages) {
    if (m.role == "system" && m.content.find(tool_name) != std::string::npos) return true;
  }
  return false;
}

}  // namespace

TEST_CASE("V8-1 capable provider receives a non-empty tool declaration set",
          "[agent-harness][v8][capability]") {
  int calls = 0;
  agenticdsl::ToolRegistry registry = make_echo_registry(&calls);
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {text_response("done")};

  AgentHarness harness(registry, bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  // 能力表宣告 ToolUse ⇒ 装配期能力位 = true。
  cfg.supports_native_tool_calls = true;
  harness.set_config(cfg);

  const auto result = harness.run("hello", {}, "s1");

  REQUIRE(provider->requests.size() == 1);
  // 非空（判据 1）且含本用例注册的工具（registry 还带若干内建工具 ⇒ 不断言总数）。
  REQUIRE_FALSE(provider->requests[0].tools.empty());
  bool has_echo = false;
  for (const auto& spec : provider->requests[0].tools) {
    if (spec.name == "demo/echo") has_echo = true;
  }
  REQUIRE(has_echo);
  REQUIRE(result.ok);
}

TEST_CASE("V8-2 incapable provider gets an empty tool set but still calls a tool via free text",
          "[agent-harness][v8][capability][fallback]") {
  int calls = 0;
  agenticdsl::ToolRegistry registry = make_echo_registry(&calls);
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto provider = std::make_shared<ScriptedTurnProvider>();
  // 第 1 轮：模型用**自由文本**指定工具（L1 JSON 形态）；第 2 轮：最终回答。
  provider->script = {text_response(R"({"name": "demo/echo", "arguments": {"input": "ping"}})"),
                      text_response("final answer")};

  AgentHarness harness(registry, bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  // 能力表**未**宣告 ToolUse ⇒ 装配期能力位 = false ⇒ 走 free_text fallback。
  cfg.supports_native_tool_calls = false;
  harness.set_config(cfg);

  const auto result = harness.run("hello", {}, "s1");

  // 判据 2a：不下发 tools 字段（原生协议不可用）。
  REQUIRE(provider->requests.size() == 2);
  REQUIRE(provider->requests[0].tools.empty());
  REQUIRE(provider->requests[1].tools.empty());

  // 判据 2b：free_text 路径**确实执行了工具**（一次），且结果回填进下一轮上下文。
  REQUIRE(calls == 1);
  REQUIRE(result.tool_calls == 1);
  REQUIRE(has_role(provider->requests[1].messages, "tool"));
  REQUIRE(result.ok);
  REQUIRE(result.response == "final answer");

  // fallback 必须**正向可用**：模型要知道能调用什么 ⇒ system 消息列出工具名。
  REQUIRE(system_mentions(provider->requests[0].messages, "demo/echo"));
}

TEST_CASE("V8-3 unresolved capability fails fast before any provider call",
          "[agent-harness][v8][capability]") {
  int calls = 0;
  agenticdsl::ToolRegistry registry = make_echo_registry(&calls);
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {text_response("should never be reached")};

  std::vector<nlohmann::json> errors;
  bus->subscribe("harness.run.error",
                 [&errors](const agenticdsl::BusEvent& e) { errors.push_back(e.payload.data); });

  AgentHarness harness(registry, bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;  // 能力位**未填**（nullopt）⇒ 装配漏了一步。
  harness.set_config(cfg);

  const auto result = harness.run("hello", {}, "s1");

  REQUIRE_FALSE(result.ok);
  REQUIRE(result.stop_reason == "error");
  // 错误信息必须点名 available_models（ADR-0091 §五 V8 的机判要求）。
  REQUIRE(result.error_message.find("available_models") != std::string::npos);
  // fail-fast 发生在**装配期之后、任何 provider 调用之前**。
  REQUIRE(provider->requests.empty());
  REQUIRE(calls == 0);

  bus->wait_for_drain();
  REQUIRE(errors.size() == 1);
  REQUIRE(errors[0].value("error_code", "") == "CapabilityUnknown");
}

TEST_CASE("V8-4 the capability table is the only source of the capability bit",
          "[agent-harness][v8][capability]") {
  using agenticdsl::ILLMProvider;

  // 空能力表 ⇒ 不走原生协议（没有模型宣告支持）。
  REQUIRE_FALSE(agenticdsl::native_tool_capability({}));

  // 只宣告 Chat（llama / 本地 adapter 的口径）⇒ false ⇒ free_text 路径。
  const std::vector<ILLMProvider::ModelInfo> local_only{
      ILLMProvider::ModelInfo("llama-cpp-default",
                               {ILLMProvider::ModelCapability::Chat,
                                ILLMProvider::ModelCapability::Completion})};
  REQUIRE_FALSE(agenticdsl::native_tool_capability(local_only));

  // 宣告 ToolUse（cloud / mock adapter 的口径）⇒ true ⇒ 原生协议路径。
  const std::vector<ILLMProvider::ModelInfo> with_tool_use{
      ILLMProvider::ModelInfo("qwen-plus",
                               {ILLMProvider::ModelCapability::Chat,
                                ILLMProvider::ModelCapability::ToolUse})};
  REQUIRE(agenticdsl::native_tool_capability(with_tool_use));
}
