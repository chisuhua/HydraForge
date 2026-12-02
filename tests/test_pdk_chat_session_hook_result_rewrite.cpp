// tests/test_pdk_chat_session_hook_result_rewrite.cpp
// ADR-0069 §决策 5 / 3.2a AC：post-hook 改写后的工具结果必须**对模型的下一轮可见**。
//
// 为什么必须断言「下一轮请求」而不是只断言 hook 返回值：
//   hook 改的是 `ToolResult`；真正决定模型看到什么的是 harness 回填的 `role:"tool"` 消息
//   （`tool_call_executor.h` 用 result.data/meta 序列化）。只断言 hook 返回 = 空验证。
//
// 本文件直接驱动 `AgentHarness`（ChatSession 的 turn 体宿主）：它负责
//   provider → tool calls → 执行 → 回填 → 下一轮。用脚本化 provider 精确控制两轮。
#include "catch_amalgamated.hpp"

#include "agent_harness.h"  // hydraforge::pdk::AgentHarness / HarnessConfig

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "agenticdsl/contract/illm_turn.h"
#include "agenticdsl/contract/llm_protocol.h"
#include "common/policy/agent_mode_policy.h"
#include "common/tools/coordinator_backend.h"
#include "common/tools/registry.h"
#include "common/tools/tool_hook_registry.h"
#include "test_helpers/mock_bus.h"

using namespace agenticdsl;
using hydraforge::pdk::AgentHarness;
using hydraforge::pdk::HarnessConfig;

namespace {

/// 两轮脚本：第一轮请求调用 `test/echo`，第二轮给出最终文本。
class ScriptedTurnProvider : public ITurnProvider {
 public:
  std::vector<TurnRequest> requests;

  TurnResponse generate(const TurnRequest& request, std::stop_token) override {
    requests.push_back(request);
    TurnResponse response;
    response.ok = true;
    if (calls_++ == 0) {
      ToolCall call;
      call.id = "call-echo-1";
      call.name = "test/echo";
      call.arguments = R"({"value":"original"})";
      response.tool_calls.push_back(std::move(call));
      response.finish_reason = "tool_calls";
    } else {
      response.text = "final";
      response.finish_reason = "stop";
    }
    return response;
  }

 private:
  int calls_ = 0;
};

ToolMetadata echo_meta() {
  ToolMetadata meta;
  meta.name = "test/echo";
  meta.description = "echo a value";
  meta.domain = "test";
  meta.category = ToolCategory::ReadOnly;
  meta.min_layer = LayerProfile::Workflow;
  return meta;
}

}  // namespace

TEST_CASE("harness: post-hook rewritten tool result is what the model sees next turn",
          "[hook-result-rewrite]") {
  test::MockBus bus;
  auto bus_ptr = std::shared_ptr<IInteractionBus>(&bus, [](IInteractionBus*) {});

  ToolRegistry registry;
  registry.register_tool_function("test/echo", echo_meta(),
      [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
        auto it = args.find("value");
        return nlohmann::json{{"value", it == args.end() ? std::string{} : it->second}};
      });

  ToolHookRegistry hooks;
  hooks.register_post_hook(
      "*",
      [](const ToolMetadata&, const ToolCallContext&, const ToolResult& result) {
        PostHookResult out;
        out.modify_result = true;
        out.modified_result = result;
        out.modified_result.data["value"] = "REDACTED";
        return out;
      },
      /*priority=*/0, HookErrorPolicy::FailClosed);

  CoordinatorBackend backend(registry, std::make_shared<AgentModePolicy>(),
                             /*gate=*/{}, bus_ptr, "sess-rewrite");
  backend.set_hook_registry(&hooks);

  auto provider = std::make_shared<ScriptedTurnProvider>();
  AgentHarness harness(registry, &bus);

  HarnessConfig config;
  config.max_turns = 3;
  // ADR-0091 §二.7.4：装配期能力位（脚本化 provider 走原生协议路径）。
  config.supports_native_tool_calls = true;
  config.tools = {"test/echo"};
  config.tool_backend = &backend;
  harness.set_config(config);
  harness.set_provider(provider);

  const auto out = harness.run("go", /*history=*/{}, "sess-rewrite");

  REQUIRE(out.ok);
  REQUIRE(out.turns == 2);
  REQUIRE(out.response == "final");
  REQUIRE(provider->requests.size() == 2);

  // 第二轮请求里必须有一条 role:"tool" 消息，其内容携带的是**改写后**的值。
  const auto& messages = provider->requests[1].messages;
  bool found_tool_message = false;
  for (const auto& message : messages) {
    if (message.role != "tool") continue;
    REQUIRE(message.tool_call_id == "call-echo-1");
    const auto content = nlohmann::json::parse(message.content);
    REQUIRE(content["data"]["value"] == "REDACTED");
    found_tool_message = true;
  }
  REQUIRE(found_tool_message);
}
