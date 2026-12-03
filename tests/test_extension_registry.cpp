// tests/test_extension_registry.cpp
// 文件头注释
// 功能描述：扩展注册对象（Pi #53「完整生命周期事件面」+ #54「门控语义」）的单元守卫。
//
//          锁定 5 件事：
//          1. **目录是单一真源**：主题唯一、7 个类别齐备、通知/门控分类存在；
//          2. **不在目录里的主题订阅被拒**（返回 token 0）⇒ 插件不会订阅到沉默主题；
//          3. **门控可拒绝**（dispatch 返回 false + cancelled + reason）；
//          4. **通知类忽略取消请求**（dispatch 仍返回 true）；
//          5. **失败策略**：通知类异常 ⇒ fail-open（不中断）；门控类异常 ⇒ fail-closed
//             （事件被拒）—— 门控扩展点不存在「插件抛异常就放行」的窗口。
//          另：`transform_context` 能剔除指定消息；退订后 handler 不再被调用。
//
// 设计依据：include/agenticdsl/contract/iextension_registry.h（契约）
// 作者：AgenticDSL / pi-alignment phase 3.2b
// 最后修改日期：2026-12-03

#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/iextension_registry.h"
#include "common/extensions/extension_registry.h"
#include "common/tools/command_registry.h"
#include "common/tools/registry.h"

#include <algorithm>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

using namespace agenticdsl;

namespace {

ExtensionEvent make_event(const std::string& topic) {
  ExtensionEvent event;
  event.topic = topic;
  event.payload = nlohmann::json::object();
  return event;
}

}  // namespace

TEST_CASE("extension event catalog is the single source of truth", "[extension][pi53]") {
  const auto& catalog = extension_event_catalog();
  REQUIRE_FALSE(catalog.empty());

  // 主题唯一。
  std::set<std::string> topics;
  for (const auto& d : catalog) {
    REQUIRE(topics.insert(d.topic).second);
  }

  // 7 个类别齐备（roadmap 3.2b：session / turn / message / tool / model / compact / input）。
  std::set<int> classes;
  for (const auto& d : catalog) {
    classes.insert(static_cast<int>(d.event_class));
  }
  REQUIRE(classes.size() == 7);

  // 通知类与门控类都存在（#53 的两类语义）。
  bool has_notification = false;
  bool has_gating = false;
  for (const auto& d : catalog) {
    if (d.kind == ExtensionEventKind::kNotification) has_notification = true;
    if (d.kind == ExtensionEventKind::kGating) has_gating = true;
  }
  REQUIRE(has_notification);
  REQUIRE(has_gating);

  // 按名查找：目录内命中、目录外落空。
  REQUIRE(find_extension_event("turn.decision") != nullptr);
  REQUIRE(find_extension_event("turn.decision")->kind == ExtensionEventKind::kGating);
  REQUIRE(find_extension_event("no.such.topic") == nullptr);
}

TEST_CASE("subscribing to an unknown topic is rejected", "[extension][pi53]") {
  ExtensionRegistry registry;
  const size_t token = registry.subscribe_extension_event(
      "no.such.topic", [](ExtensionEvent&) {});
  REQUIRE(token == 0);
  REQUIRE(registry.event_subscription_count() == 0);
}

TEST_CASE("notification handler cannot cancel the event", "[extension][pi53][pi54]") {
  ExtensionRegistry registry;
  int hits = 0;
  const size_t token = registry.subscribe_extension_event(
      "turn.start", [&hits](ExtensionEvent& event) {
        ++hits;
        event.cancelled = true;  // 通知类：取消请求被忽略
      });
  REQUIRE(token != 0);

  auto event = make_event("turn.start");
  const bool allowed = registry.dispatch_extension_event(event);
  REQUIRE(allowed);            // 通知类 ⇒ 永远放行
  REQUIRE(hits == 1);
  REQUIRE_FALSE(event.cancelled);  // 取消请求被丢弃
}

TEST_CASE("gating handler can reject the event with a reason", "[extension][pi53][pi54]") {
  ExtensionRegistry registry;
  const size_t token = registry.subscribe_extension_event(
      "tool.before_call", [](ExtensionEvent& event) {
        event.cancelled = true;
        event.cancel_reason = "dangerous tool";
      });
  REQUIRE(token != 0);

  auto event = make_event("tool.before_call");
  const bool allowed = registry.dispatch_extension_event(event);
  REQUIRE_FALSE(allowed);
  REQUIRE(event.cancelled);
  REQUIRE(event.cancel_reason == "dangerous tool");
}

TEST_CASE("gating handler can rewrite the payload", "[extension][pi53]") {
  ExtensionRegistry registry;
  registry.subscribe_extension_event("turn.decision", [](ExtensionEvent& event) {
    event.payload["decision"] = "respond";
  });

  auto event = make_event("turn.decision");
  event.payload["decision"] = "tool_call";
  REQUIRE(registry.dispatch_extension_event(event));
  REQUIRE(event.payload["decision"] == "respond");
}

TEST_CASE("notification handler failure is fail-open", "[extension][pi53][pi54]") {
  ExtensionRegistry registry;
  registry.subscribe_extension_event("turn.start", [](ExtensionEvent&) {
    throw std::runtime_error("boom");
  });

  auto event = make_event("turn.start");
  const bool allowed = registry.dispatch_extension_event(event);
  REQUIRE(allowed);                      // fail-open：agent 不中断
  REQUIRE_FALSE(event.cancelled);
  REQUIRE(event.warnings.size() == 1);   // 异常被记录（可观测）
}

TEST_CASE("gating handler failure is fail-closed", "[extension][pi53][pi54]") {
  ExtensionRegistry registry;
  registry.subscribe_extension_event("tool.before_call", [](ExtensionEvent&) {
    throw std::runtime_error("boom");
  });

  auto event = make_event("tool.before_call");
  const bool allowed = registry.dispatch_extension_event(event);
  REQUIRE_FALSE(allowed);                // fail-closed：门控点不放行
  REQUIRE(event.cancelled);
  REQUIRE(event.cancel_reason.find("boom") != std::string::npos);
  REQUIRE(event.warnings.size() == 1);
}

TEST_CASE("transform_context can remove a specific message", "[extension][pi53]") {
  ExtensionRegistry registry;
  registry.subscribe_context_transform(
      [](std::vector<ChatMessage>& messages) {
        messages.erase(std::remove_if(messages.begin(), messages.end(),
                                      [](const ChatMessage& m) { return m.role == "system"; }),
                       messages.end());
      });

  std::vector<ChatMessage> messages;
  messages.emplace_back("system", "you are a helpful assistant");
  messages.emplace_back("user", "hello");
  messages.emplace_back("assistant", "hi");

  registry.transform_context(messages);
  REQUIRE(messages.size() == 2);
  REQUIRE(messages[0].role == "user");
  REQUIRE(messages[1].role == "assistant");
}

TEST_CASE("transform handler failure keeps the messages", "[extension][pi53][pi54]") {
  ExtensionRegistry registry;
  registry.subscribe_context_transform([](std::vector<ChatMessage>&) {
    throw std::runtime_error("boom");
  });

  std::vector<ChatMessage> messages;
  messages.emplace_back("user", "hello");
  registry.transform_context(messages);
  REQUIRE(messages.size() == 1);  // fail-open：消息未被破坏
}

TEST_CASE("unsubscribe stops the handler from being called", "[extension][pi53]") {
  ExtensionRegistry registry;
  int hits = 0;
  const size_t token = registry.subscribe_extension_event(
      "turn.end", [&hits](ExtensionEvent&) { ++hits; });

  auto first = make_event("turn.end");
  registry.dispatch_extension_event(first);
  REQUIRE(hits == 1);

  registry.unsubscribe_extension_event(token);
  auto second = make_event("turn.end");
  registry.dispatch_extension_event(second);
  REQUIRE(hits == 1);
  REQUIRE(registry.event_subscription_count() == 0);
}

TEST_CASE("handlers receive events in registration order", "[extension][pi53][pi54]") {
  ExtensionRegistry registry;
  std::vector<int> order;
  registry.subscribe_extension_event("turn.start",
                                     [&order](ExtensionEvent&) { order.push_back(1); });
  registry.subscribe_extension_event("turn.start",
                                     [&order](ExtensionEvent&) { order.push_back(2); });
  registry.subscribe_extension_event("turn.start",
                                     [&order](ExtensionEvent&) { order.push_back(3); });

  auto event = make_event("turn.start");
  registry.dispatch_extension_event(event);
  REQUIRE(order == std::vector<int>{1, 2, 3});
}

TEST_CASE("dispatching an unknown topic is a no-op with a warning", "[extension][pi53]") {
  ExtensionRegistry registry;
  auto event = make_event("no.such.topic");
  const bool allowed = registry.dispatch_extension_event(event);
  REQUIRE(allowed);
  REQUIRE(event.warnings.size() == 1);
}

// ================= Pi #54：组合语义 + 失败策略 =================

TEST_CASE("notify handler changes are rolled back", "[extension][pi54]") {
  ExtensionRegistry registry;
  registry.subscribe_extension_event(
      "turn.start", ExtensionHandlerKind::kNotify, ExtensionFailurePolicy::kFailOpen,
      [](ExtensionEvent& event) { event.payload["injected"] = true; });

  auto event = make_event("turn.start");
  registry.dispatch_extension_event(event);
  // 通知 = 知情不改 ⇒ payload 不被改写。
  REQUIRE_FALSE(event.payload.contains("injected"));
}

TEST_CASE("transform handler changes accumulate", "[extension][pi54]") {
  ExtensionRegistry registry;
  registry.subscribe_extension_event(
      "turn.start", ExtensionHandlerKind::kTransform, ExtensionFailurePolicy::kFailOpen,
      [](ExtensionEvent& event) { event.payload["first"] = 1; });
  registry.subscribe_extension_event(
      "turn.start", ExtensionHandlerKind::kTransform, ExtensionFailurePolicy::kFailOpen,
      [](ExtensionEvent& event) {
        // 第二个 handler 看到第一个的改写（链式传递）。
        REQUIRE(event.payload.contains("first"));
        event.payload["second"] = 2;
      });

  auto event = make_event("turn.start");
  registry.dispatch_extension_event(event);
  REQUIRE(event.payload["first"] == 1);
  REQUIRE(event.payload["second"] == 2);
}

TEST_CASE("chain handler that claims the chain stops later handlers", "[extension][pi54]") {
  ExtensionRegistry registry;
  int later_hits = 0;
  registry.subscribe_extension_event(
      "turn.decision", ExtensionHandlerKind::kChain, ExtensionFailurePolicy::kFailOpen,
      [](ExtensionEvent& event) {
        event.chain_resolved = true;
        event.payload["claimed_by"] = "first";
      });
  registry.subscribe_extension_event(
      "turn.decision", ExtensionHandlerKind::kChain, ExtensionFailurePolicy::kFailOpen,
      [&later_hits](ExtensionEvent&) { ++later_hits; });

  auto event = make_event("turn.decision");
  registry.dispatch_extension_event(event);
  REQUIRE(later_hits == 0);          // 链条已被认领 ⇒ 后续 handler 不执行
  REQUIRE(event.payload["claimed_by"] == "first");
}

TEST_CASE("override handler: the last writer wins", "[extension][pi54]") {
  ExtensionRegistry registry;
  registry.subscribe_extension_event(
      "turn.start", ExtensionHandlerKind::kOverride, ExtensionFailurePolicy::kFailOpen,
      [](ExtensionEvent& event) { event.payload["who"] = "first"; });
  registry.subscribe_extension_event(
      "turn.start", ExtensionHandlerKind::kOverride, ExtensionFailurePolicy::kFailOpen,
      [](ExtensionEvent& event) { event.payload["who"] = "second"; });
  registry.subscribe_extension_event(
      "turn.start", ExtensionHandlerKind::kOverride, ExtensionFailurePolicy::kFailOpen,
      [](ExtensionEvent&) { /* 不写入 ⇒ 不构成覆盖 */ });

  auto event = make_event("turn.start");
  registry.dispatch_extension_event(event);
  REQUIRE(event.payload["who"] == "second");
}

TEST_CASE("gate handlers: first reason wins and later reasons are recorded", "[extension][pi54]") {
  ExtensionRegistry registry;
  registry.subscribe_extension_event(
      "tool.before_call", ExtensionHandlerKind::kGate, ExtensionFailurePolicy::kFailOpen,
      [](ExtensionEvent& event) {
        event.cancelled = true;
        event.cancel_reason = "first reason";
      });
  registry.subscribe_extension_event(
      "tool.before_call", ExtensionHandlerKind::kGate, ExtensionFailurePolicy::kFailOpen,
      [](ExtensionEvent& event) {
        event.cancelled = true;
        event.cancel_reason = "second reason";
      });

  auto event = make_event("tool.before_call");
  const bool allowed = registry.dispatch_extension_event(event);
  REQUIRE_FALSE(allowed);
  REQUIRE(event.cancel_reason == "first reason");
  REQUIRE(event.warnings.size() == 1);
  REQUIRE(event.warnings[0].find("second reason") != std::string::npos);
}

TEST_CASE("per subscription failure policy is honored on a gating topic", "[extension][pi54]") {
  ExtensionRegistry fail_open;
  fail_open.subscribe_extension_event(
      "tool.before_call", ExtensionHandlerKind::kGate, ExtensionFailurePolicy::kFailOpen,
      [](ExtensionEvent&) { throw std::runtime_error("boom"); });
  auto open_event = make_event("tool.before_call");
  REQUIRE(fail_open.dispatch_extension_event(open_event));
  REQUIRE_FALSE(open_event.cancelled);

  ExtensionRegistry fail_closed;
  fail_closed.subscribe_extension_event(
      "tool.before_call", ExtensionHandlerKind::kGate, ExtensionFailurePolicy::kFailClosed,
      [](ExtensionEvent&) { throw std::runtime_error("boom"); });
  auto closed_event = make_event("tool.before_call");
  REQUIRE_FALSE(fail_closed.dispatch_extension_event(closed_event));
  REQUIRE(closed_event.cancelled);
  REQUIRE(closed_event.cancel_reason.find("boom") != std::string::npos);
}

TEST_CASE("fail closed on a notification topic degrades to no effect", "[extension][pi54]") {
  ExtensionRegistry registry;
  registry.subscribe_extension_event(
      "turn.start", ExtensionHandlerKind::kNotify, ExtensionFailurePolicy::kFailClosed,
      [](ExtensionEvent&) { throw std::runtime_error("boom"); });

  auto event = make_event("turn.start");
  // 通知类主题不允许否决 ⇒ fail-closed 退化为「该 handler 无效果」。
  REQUIRE(registry.dispatch_extension_event(event));
  REQUIRE_FALSE(event.cancelled);
  REQUIRE(event.warnings.size() == 1);
}

TEST_CASE("default subscription semantics follow the topic kind", "[extension][pi54]") {
  const auto* gating = find_extension_event("tool.before_call");
  const auto* notification = find_extension_event("turn.start");
  REQUIRE(gating != nullptr);
  REQUIRE(notification != nullptr);
  // 门控类主题 ⇒ 默认 kGate + fail-closed；通知类主题 ⇒ 默认 kNotify + fail-open。
  REQUIRE(default_handler_kind(*gating) == ExtensionHandlerKind::kGate);
  REQUIRE(default_failure_policy(*gating) == ExtensionFailurePolicy::kFailClosed);
  REQUIRE(default_handler_kind(*notification) == ExtensionHandlerKind::kNotify);
  REQUIRE(default_failure_policy(*notification) == ExtensionFailurePolicy::kFailOpen);
}

// ================= Pi #52：统一注册面 =================

TEST_CASE("unified registration object forwards tools to the host registry", "[extension][pi52]") {
  ExtensionRegistry registry;
  ToolRegistry tools;
  registry.set_tool_registry(&tools);

  ToolMetadata meta;
  meta.name = "ext/echo";
  meta.description = "echo";
  meta.domain = "test";
  meta.category = ToolCategory::ReadOnly;
  meta.min_layer = LayerProfile::Workflow;

  REQUIRE(registry.register_extension_tool(
      "ext/echo", meta,
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"ok", true}};
      }));
  // 落进**宿主**的工具注册表（与既有 `pdk_register_tools` 同一份存储）。
  REQUIRE(tools.has_tool("ext/echo"));
  const auto called = tools.call_tool("ext/echo", {});
  REQUIRE(called["ok"] == true);
}

TEST_CASE("unified registration object refuses to register without the host registry",
          "[extension][pi52]") {
  ExtensionRegistry registry;   // 未注入工具 / 命令注册表
  ToolMetadata meta;
  meta.name = "ext/echo";
  REQUIRE_FALSE(registry.register_extension_tool(
      "ext/echo", meta, [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json::object();
      }));
  hydraforge::pdk::CommandSpec spec;
  spec.name = "/ext";
  spec.description = "ext";
  spec.handler = [](ToolCallContext&) { return std::string("ok"); };
  REQUIRE_FALSE(registry.register_extension_command(spec));
}

TEST_CASE("unified registration object forwards commands to the host registry", "[extension][pi52]") {
  ExtensionRegistry registry;
  CommandRegistry commands;
  registry.set_command_registry(&commands);

  hydraforge::pdk::CommandSpec spec;
  spec.name = "/ext-probe";
  spec.description = "probe";
  spec.usage = "/ext-probe";
  spec.plugin_origin = "test.ext";
  spec.handler = [](ToolCallContext&) { return std::string("probe"); };

  REQUIRE(registry.register_extension_command(spec));
  const auto resolved = commands.resolve_command("/ext-probe");
  REQUIRE(resolved.has_value());
  REQUIRE(resolved->description == "probe");
}

TEST_CASE("unified registration object stores provider factories by name", "[extension][pi52]") {
  ExtensionRegistry registry;
  REQUIRE(registry.extension_provider_factory("nope") == nullptr);
  REQUIRE_FALSE(registry.register_extension_provider("", nullptr));
  REQUIRE(registry.register_extension_provider(
      "my.provider", [](const void*) -> std::shared_ptr<ILLMProvider> { return nullptr; }));
  REQUIRE(registry.extension_provider_factory("my.provider") != nullptr);
  REQUIRE(registry.extension_provider_factory("other") == nullptr);
}
