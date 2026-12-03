// tests/test_pdk_chat_session_extension_events.cpp
// 文件头注释
// 功能描述：扩展面（Pi #53）在 **harness turn 体**上的接线守卫。
//
//          单元测试（test_extension_registry.cpp）锁定 registry 的语义；
//          E2E（test_extension_registry_e2e.cpp）锁定「插件经 loader 注册进宿主 registry」；
//          **本文件**锁定第三段：harness 真的在正确的点位派发扩展事件，且
//          `transform_context` 真的作用在**发给 provider 的请求**上。
//
//          锁定 4 件事：
//          1. **5 类事件都被派发**（session / turn / message / tool / model）；
//          2. **`transform_context` 剔除的消息不出现在 provider 请求里**（不是「调用了变换器」
//             而是「模型真的看不到那条消息」）；
//          3. **门控类可拒绝一次工具调用**（`tool.before_call`）⇒ 工具**未执行**且
//             回填的是一条错误结果（模型每个 tool_call 都必须有回填）；
//          4. **未注入扩展注册对象 ⇒ 零行为变化**（既有路径逐字不动）。
//
// 设计依据：include/agenticdsl/contract/iextension_registry.h + pdk/chat_session/src/agent_harness.h
// 作者：AgenticDSL / pi-alignment phase 3.2b
// 最后修改日期：2026-12-03

#include "catch_amalgamated.hpp"

#include "agent_harness.h"

#include "agenticdsl/contract/iextension_registry.h"
#include "agenticdsl/contract/llm_protocol.h"
#include "common/extensions/extension_registry.h"
#include "common/tools/registry.h"

#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace agenticdsl;
using hydraforge::pdk::AgentHarness;
using hydraforge::pdk::HarnessConfig;

namespace {

/// 记录请求的 provider（spy）：第一轮回一个工具调用，第二轮直接回答。
class SpyTurnProvider : public ITurnProvider {
 public:
  std::vector<TurnRequest> requests;

  TurnResponse generate(const TurnRequest& request, std::stop_token) override {
    requests.push_back(request);
    TurnResponse resp;
    if (requests.size() == 1) {
      resp.ok = true;
      resp.text = "calling a tool";
      ToolCall call;
      call.id = "call-1";
      call.name = "demo/echo";
      call.arguments = "{\"text\":\"hi\"}";
      resp.tool_calls.push_back(call);
    } else {
      resp.ok = true;
      resp.text = "done";
    }
    resp.finish_reason = "stop";
    return resp;
  }
};

/// 注册一个会记录命中主题的订阅，返回命中集合的引用。
std::set<std::string>& subscribe_all(ExtensionRegistry& registry,
                                     const std::vector<std::string>& topics) {
  static std::set<std::string> hits;
  hits.clear();
  for (const auto& topic : topics) {
    registry.subscribe_extension_event(topic, [&hits](ExtensionEvent& event) {
      hits.insert(event.topic);
    });
  }
  return hits;
}

}  // namespace

TEST_CASE("harness dispatches five event classes to the extension registry", "[extension][pi53]") {
  ToolRegistry registry;
  ExtensionRegistry ext;
  auto& hits = subscribe_all(ext, {"session.start", "turn.start", "message.assembled",
                                    "tool.before_call", "model.selected"});

  auto provider = std::make_shared<SpyTurnProvider>();
  AgentHarness harness(registry, nullptr);
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.max_turns = 3;
  cfg.supports_native_tool_calls = true;
  cfg.extension_registry = &ext;
  harness.set_config(cfg);

  // 注册一个会被调用的工具（否则 tool.before_call 不会被派发）。
  registry.register_tool_function(
      "demo/echo",
      ToolMetadata{.name = "demo/echo", .description = "echo", .domain = "demo",
                   .category = ToolCategory::ReadOnly, .min_layer = LayerProfile::Workflow},
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"echoed", true}};
      });

  const auto result = harness.run("hello", {}, "sess-1");
  REQUIRE(result.ok);

  // 5 类事件全部命中。
  REQUIRE(hits.count("session.start") == 1);
  REQUIRE(hits.count("turn.start") == 1);
  REQUIRE(hits.count("message.assembled") == 1);
  REQUIRE(hits.count("tool.before_call") == 1);
  REQUIRE(hits.count("model.selected") == 1);
}

TEST_CASE("transform_context removes the message from the provider request", "[extension][pi53]") {
  ToolRegistry registry;
  ExtensionRegistry ext;
  int transform_hits = 0;
  ext.subscribe_context_transform([&transform_hits](std::vector<ChatMessage>& messages) {
    ++transform_hits;
    for (auto it = messages.begin(); it != messages.end();) {
      if (it->role == "system") {
        it = messages.erase(it);
      } else {
        ++it;
      }
    }
  });

  auto provider = std::make_shared<SpyTurnProvider>();
  AgentHarness harness(registry, nullptr);
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.max_turns = 1;
  cfg.supports_native_tool_calls = true;
  cfg.extension_registry = &ext;
  harness.set_config(cfg);

  std::vector<ChatMessage> history;
  history.emplace_back("system", "SECRET-SYSTEM-PROMPT");
  const auto result = harness.run("hello", history, "sess-2");
  REQUIRE(result.ok);
  REQUIRE(transform_hits == 1);

  // provider 收到的请求里**没有**那条 system 消息（模型真的看不到）。
  REQUIRE(provider->requests.size() == 1);
  bool saw_system = false;
  for (const auto& m : provider->requests[0].messages) {
    if (m.role == "system") saw_system = true;
    REQUIRE(m.content.find("SECRET-SYSTEM-PROMPT") == std::string::npos);
  }
  REQUIRE_FALSE(saw_system);
}

TEST_CASE("gating extension can block one tool call", "[extension][pi53]") {
  ToolRegistry registry;
  ExtensionRegistry ext;
  int tool_calls = 0;
  ext.subscribe_extension_event("tool.before_call", [&tool_calls](ExtensionEvent& event) {
    ++tool_calls;
    event.cancelled = true;
    event.cancel_reason = "blocked by test";
  });

  auto provider = std::make_shared<SpyTurnProvider>();
  AgentHarness harness(registry, nullptr);
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.max_turns = 3;
  cfg.supports_native_tool_calls = true;
  cfg.extension_registry = &ext;
  harness.set_config(cfg);

  int executed = 0;
  registry.register_tool_function(
      "demo/echo",
      ToolMetadata{.name = "demo/echo", .description = "echo", .domain = "demo",
                   .category = ToolCategory::ReadOnly, .min_layer = LayerProfile::Workflow},
      [&executed](const std::unordered_map<std::string, std::string>&) {
        ++executed;
        return nlohmann::json{{"echoed", true}};
      });

  const auto result = harness.run("hello", {}, "sess-3");
  REQUIRE(result.ok);
  REQUIRE(tool_calls == 1);
  // 工具**未执行**，但调用计数仍然是 1（回填了错误结果 ⇒ 模型每个 tool_call 都有回填）。
  REQUIRE(executed == 0);
  REQUIRE(result.tool_calls == 1);
}

TEST_CASE("no extension registry means zero behavior change", "[extension][pi53]") {
  ToolRegistry registry;
  auto provider = std::make_shared<SpyTurnProvider>();
  AgentHarness harness(registry, nullptr);
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.max_turns = 1;
  cfg.supports_native_tool_calls = true;
  // cfg.extension_registry 保持 nullptr（默认）。
  harness.set_config(cfg);

  std::vector<ChatMessage> history;
  history.emplace_back("system", "SYSTEM");
  const auto result = harness.run("hello", history, "sess-4");
  REQUIRE(result.ok);
  REQUIRE(provider->requests.size() == 1);
  // system 消息**仍在**（没有 transform_context ⇒ 不该被剔除）。
  bool saw_system = false;
  for (const auto& m : provider->requests[0].messages) {
    if (m.role == "system") saw_system = true;
  }
  REQUIRE(saw_system);
}
