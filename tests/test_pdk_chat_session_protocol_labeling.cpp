// tests/test_pdk_chat_session_protocol_labeling.cpp
// ADR-0091 §二.7.3 + §五 V7：协议标注键（`ToolResult.meta["protocol"]`）。
//
// 覆盖 V7 的可机判判据：
//  - V7-1 native 路径（能力位 = true）：执行回路产出的结果 —— **含失败与本地拒绝**
//         （未注册 / 审批拒绝 / hidden）—— 全部标 `native_tool_call`；
//  - V7-2 free_text 路径（能力位 = false）：标 `free_text`；
//  - V7-3 回路之外（DSL / `loop_agent` 路径）：**键缺席**（读作「不适用」，**不是** native）；
//  - V7-4 provider 支持但调用失败（`InvalidRequest`）：错误照上报，且**自由文本解析器未被调用**
//         （= ADR-0091 §二.6「不得静默降级」的可观测形式）；
//  - V7-5 阶段 F：**不适用** —— 阶段 A 已落地 ⇒ 按 ADR §三「阶段 F 的退出条件 = 阶段 A 落地」，
//         F 的序列化分支从未实现 ⇒ 结果不含 `protocol_stage` 键（两键互斥天然成立）。
//
// 打标位置（ADR-0091 §二.7.3）：执行回路**收尾处统一打标**（backend 返回后、截断前）。
#include "catch_amalgamated.hpp"

#include "agent_harness.h"  // hydraforge::pdk::AgentHarness / HarnessConfig

#include "agenticdsl/contract/illm_turn.h"
#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/tools/free_text_tool_call.h"
#include "agenticdsl/tools/tool_call_executor.h"
#include "common/tools/registry.h"

#include <memory>
#include <string>
#include <vector>

using hydraforge::pdk::AgentHarness;
using hydraforge::pdk::HarnessConfig;

namespace {

/// 脚本化 provider：按序返回预设响应，并记录每次请求。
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

agenticdsl::TurnResponse tool_response(const std::string& id, const std::string& name,
                                        const std::string& args = "{}") {
  agenticdsl::TurnResponse r;
  r.ok = true;
  r.tool_calls = {agenticdsl::ToolCall{id, name, args}};
  return r;
}

agenticdsl::TurnResponse error_response(const std::string& message) {
  agenticdsl::TurnResponse r;
  r.ok = false;
  r.error_message = message;
  return r;
}

/// 注册三个工具：普通（可执行）/ 需审批（kModelOnly）/ 隐藏（kHidden）。
agenticdsl::ToolRegistry make_registry() {
  agenticdsl::ToolRegistry registry;

  agenticdsl::ToolMetadata echo{
      .name = "demo/echo",
      .description = "Echo the input back",
      .domain = "demo",
      .category = agenticdsl::ToolCategory::ReadOnly,
      .min_layer = agenticdsl::LayerProfile::Workflow,
      .approval = agenticdsl::ApprovalPolicy{}};
  echo.input_schema = nlohmann::json{{"type", "object"},
                                     {"properties", {{"input", {{"type", "string"}}}}},
                                     {"required", nlohmann::json::array({"input"})}};
  registry.register_tool_function(
      "demo/echo", echo,
      [](const std::unordered_map<std::string, std::string>& args) {
        auto it = args.find("input");
        return nlohmann::json{{"echo", it == args.end() ? std::string() : it->second}};
      });

  agenticdsl::ToolMetadata guarded{
      .name = "demo/guarded",
      .description = "Needs approval",
      .domain = "demo",
      .category = agenticdsl::ToolCategory::Execute,
      .min_layer = agenticdsl::LayerProfile::Workflow,
      .approval = agenticdsl::ApprovalPolicy{}};
  guarded.exposure = agenticdsl::ToolExposure::kModelOnly;
  registry.register_tool_function(
      "demo/guarded", guarded,
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"ok", true}};
      });

  agenticdsl::ToolMetadata hidden{
      .name = "demo/hidden",
      .description = "Not visible to the model",
      .domain = "demo",
      .category = agenticdsl::ToolCategory::ReadOnly,
      .min_layer = agenticdsl::LayerProfile::Workflow,
      .approval = agenticdsl::ApprovalPolicy{}};
  hidden.exposure = agenticdsl::ToolExposure::kHidden;
  registry.register_tool_function(
      "demo/hidden", hidden,
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"ok", true}};
      });

  return registry;
}

/// 回填消息里 `role:"tool"` 的内容（JSON 串）解析后的 `meta`。
nlohmann::json tool_message_meta(const std::vector<agenticdsl::ChatMessage>& messages,
                                  std::size_t index) {
  std::size_t seen = 0;
  for (const auto& m : messages) {
    if (m.role != "tool") continue;
    if (seen++ != index) continue;
    auto j = nlohmann::json::parse(m.content, nullptr, /*allow_exceptions=*/false);
    return j.is_discarded() ? nlohmann::json() : j["meta"];
  }
  return nlohmann::json();
}

}  // namespace

TEST_CASE("V7-1 native path labels every result of the execution circuit",
          "[tool-protocol][v7][native]") {
  // 执行回路层：成功 / 未注册 / 审批拒绝 / hidden —— 四条路径全部标 native_tool_call。
  agenticdsl::ToolRegistry registry = make_registry();
  const std::vector<agenticdsl::ToolCall> calls{
      agenticdsl::ToolCall{"c1", "demo/echo", R"({"input":"x"})"},
      agenticdsl::ToolCall{"c2", "demo/missing", "{}"},
      agenticdsl::ToolCall{"c3", "demo/guarded", "{}"},
      agenticdsl::ToolCall{"c4", "demo/hidden", "{}"}};

  // 审批门空 ⇒ kModelOnly 工具默认拒绝；hidden 闸口按名拒绝。
  const auto batch = agenticdsl::execute_tool_calls(
      registry, calls, "sess-v7", nullptr,
      [](const std::string& name) { return name == "demo/hidden"; },
      agenticdsl::ToolApprovalGate{}, agenticdsl::ToolOutputLimit{}, nullptr,
      agenticdsl::ToolCallProtocol::kNativeToolCall);

  REQUIRE(batch.outcomes.size() == 4);
  for (const auto& outcome : batch.outcomes) {
    REQUIRE(outcome.result.meta.contains("protocol"));
    REQUIRE(outcome.result.meta["protocol"] == "native_tool_call");
  }
  // 四条路径的**结果**各不相同（避免「全都失败也算过」的假阳性）。
  REQUIRE(batch.outcomes[0].result.ok);
  REQUIRE(batch.outcomes[1].result.error_code == agenticdsl::ErrorCode::ToolNotRegistered);
  REQUIRE(batch.outcomes[2].result.error_code == agenticdsl::ErrorCode::PermissionDenied);
  REQUIRE(batch.outcomes[3].result.error_code == agenticdsl::ErrorCode::ToolNotRegistered);
  // 标注不得覆盖既有 meta 字段（error_code 仍在）。
  REQUIRE(batch.outcomes[1].result.meta["error_code"] == "ToolNotRegistered");
}

TEST_CASE("V7-2 free_text path labels results free_text", "[tool-protocol][v7][fallback]") {
  agenticdsl::ToolRegistry registry = make_registry();
  const std::vector<agenticdsl::ToolCall> calls{
      agenticdsl::ToolCall{"c1", "demo/echo", R"({"input":"x"})"}};

  const auto batch = agenticdsl::execute_tool_calls(
      registry, calls, "sess-v7", nullptr, {}, agenticdsl::ToolApprovalGate{},
      agenticdsl::ToolOutputLimit{}, nullptr, agenticdsl::ToolCallProtocol::kFreeText);

  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE(batch.outcomes[0].result.meta["protocol"] == "free_text");
}

TEST_CASE("V7-3 results produced outside the circuit carry no protocol key",
          "[tool-protocol][v7][unset]") {
  // 回路之外（DSL / `loop_agent` 路径）⇒ 键**缺席** ⇒ 消费者读作「不适用」，不是 native。
  agenticdsl::ToolRegistry registry = make_registry();
  const std::vector<agenticdsl::ToolCall> calls{
      agenticdsl::ToolCall{"c1", "demo/echo", R"({"input":"x"})"}};

  const auto batch = agenticdsl::execute_tool_calls(registry, calls);

  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE_FALSE(batch.outcomes[0].result.meta.contains("protocol"));
}

TEST_CASE("V7-4 harness labels native results and never degrades to free text",
          "[tool-protocol][v7][native]") {
  agenticdsl::ToolRegistry registry = make_registry();
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo", R"({"input":"ping"})"),
                      text_response("done")};

  AgentHarness harness(registry, bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  harness.set_config(cfg);

  const auto result = harness.run("hello", {}, "sess-v7");
  REQUIRE(result.ok);
  REQUIRE(result.tool_calls == 1);

  // 回填给模型的 tool 消息里带 protocol 标注（结果 meta 的透传）。
  // 第 2 次 provider 请求里含第 1 轮的 `role:"tool"` 回填消息。
  REQUIRE(provider->requests.size() == 2);
  const auto meta = tool_message_meta(provider->requests[1].messages, 0);
  REQUIRE(meta.contains("protocol"));
  REQUIRE(meta["protocol"] == "native_tool_call");
}

TEST_CASE("V7-5 capability true with a provider error reports it and never parses free text",
          "[tool-protocol][v7][native][no-degrade]") {
  agenticdsl::ToolRegistry registry = make_registry();
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {error_response("InvalidRequest: tools not supported by this model")};

  AgentHarness harness(registry, bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  harness.set_config(cfg);

  const auto before = agenticdsl::free_text_parse_count();
  const auto result = harness.run("hello", {}, "sess-v7");

  // 错误照上报（不吞、不降级）。
  REQUIRE_FALSE(result.ok);
  REQUIRE(result.stop_reason == "error");
  REQUIRE(result.error_message.find("InvalidRequest") != std::string::npos);
  // 自由文本解析器**未被调用**（= §二.6「不得静默降级」的可观测形式）。
  REQUIRE(agenticdsl::free_text_parse_count() == before);
  REQUIRE(result.tool_calls == 0);
}

TEST_CASE("V7-6 harness labels free_text results when the capability bit is false",
          "[tool-protocol][v7][fallback]") {
  agenticdsl::ToolRegistry registry = make_registry();
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto provider = std::make_shared<ScriptedTurnProvider>();
  // 自由文本形态的工具调用（L1 JSON）⇒ 能力位 false 时由解析器还原成调用。
  provider->script = {text_response(R"({"name": "demo/echo", "arguments": {"input": "ping"}})"),
                      text_response("done")};

  AgentHarness harness(registry, bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = false;
  harness.set_config(cfg);

  const auto result = harness.run("hello", {}, "sess-v7");
  REQUIRE(result.ok);
  REQUIRE(result.tool_calls == 1);

  REQUIRE(provider->requests.size() == 2);
  const auto meta = tool_message_meta(provider->requests[1].messages, 0);
  REQUIRE(meta.contains("protocol"));
  REQUIRE(meta["protocol"] == "free_text");
}

TEST_CASE("V7-7 stage F is not applicable: no result carries protocol_stage",
          "[tool-protocol][v7][stage-f]") {
  // 阶段 F（临时形态）的退出条件 = 阶段 A 落地（ADR-0091 §三）⇒ F 的序列化分支从未实现
  // ⇒ 结果不含 `protocol_stage` 键；`protocol` 与 `protocol_stage` 两键天然互斥。
  agenticdsl::ToolRegistry registry = make_registry();
  const std::vector<agenticdsl::ToolCall> calls{
      agenticdsl::ToolCall{"c1", "demo/echo", R"({"input":"x"})"}};

  const auto batch = agenticdsl::execute_tool_calls(
      registry, calls, "sess-v7", nullptr, {}, agenticdsl::ToolApprovalGate{},
      agenticdsl::ToolOutputLimit{}, nullptr, agenticdsl::ToolCallProtocol::kNativeToolCall);

  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE_FALSE(batch.outcomes[0].result.meta.contains("protocol_stage"));
  REQUIRE(batch.outcomes[0].result.meta.contains("protocol"));
}
