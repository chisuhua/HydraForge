// src/common/extensions/extension_registry.cpp
// 文件头注释
// 功能描述：`IExtensionRegistry` 参考实现（派发语义 + 上下文变换）。
//
//          派发语义（本文件实现的范围 = Pi #53）：
//          - 通知类（kNotification）：全部 handler 按注册顺序执行；取消请求被忽略；
//            handler 抛异常 ⇒ **fail-open**（记 warning，继续下一个 handler，agent 不中断）。
//          - 门控类（kGating）：handler 设置 `cancelled` ⇒ 事件被拒（后续 handler 仍会跑，
//            便于多个插件叠加各自的否决理由）；handler 抛异常 ⇒ **fail-closed**
//            （事件被拒，reason 记录异常信息）—— 门控扩展点不存在
//            「插件抛异常就放行」的窗口。
//          - 主题不在目录里 ⇒ 派发为 no-op（放行）+ 记一条 warning（防御：
//            调用方拼错了主题名时至少可观测）。
//
// 设计依据：include/agenticdsl/contract/iextension_registry.h + ADR-0069 §8.1
// 作者：AgenticDSL / pi-alignment phase 3.2b
// 最后修改日期：2026-12-03

#include "common/extensions/extension_registry.h"

#include <exception>
#include <utility>

namespace agenticdsl {

namespace {

/// 失败策略落地（R3，#54）。
///
/// - fail-open：什么都不做（事件结果不受该 handler 影响）。
/// - fail-closed：**门控类主题**上事件被拒（拒绝理由记录异常）；通知类主题上退化为
///   「该 handler 的效果被丢弃」（主题不允许否决 ⇒ 无处可拒）。
void apply_failure_policy(ExtensionEvent& event, ExtensionEventKind topic_kind,
                           ExtensionFailurePolicy policy, const std::string& reason) {
  if (policy == ExtensionFailurePolicy::kFailOpen) return;
  if (topic_kind != ExtensionEventKind::kGating) return;
  event.cancelled = true;
  if (event.cancel_reason.empty()) {
    event.cancel_reason = "extension handler failed: " + reason;
  }
}

}  // namespace

size_t ExtensionRegistry::subscribe_extension_event(const std::string& topic,
                                                     ExtensionEventHandler handler) {
  // 不在目录里的主题 ⇒ 拒订阅（否则插件会订阅到一个永远沉默的主题 = 假绿）。
  const ExtensionEventDescriptor* desc = find_extension_event(topic);
  if (desc == nullptr) return 0;
  if (!handler) return 0;
  return subscribe_extension_event(topic, default_handler_kind(*desc),
                                   default_failure_policy(*desc), std::move(handler));
}

size_t ExtensionRegistry::subscribe_extension_event(const std::string& topic,
                                                     ExtensionHandlerKind handler_kind,
                                                     ExtensionFailurePolicy policy,
                                                     ExtensionEventHandler handler) {
  // 不在目录里的主题 ⇒ 拒订阅（否则插件会订阅到一个永远沉默的主题 = 假绿）。
  if (find_extension_event(topic) == nullptr) return 0;
  if (!handler) return 0;

  std::lock_guard<std::mutex> lock(mtx_);
  const size_t token = next_token_++;
  event_subs_.push_back(
      EventSubscription{token, topic, handler_kind, policy, std::move(handler)});
  return token;
}

void ExtensionRegistry::unsubscribe_extension_event(size_t token) {
  std::lock_guard<std::mutex> lock(mtx_);
  for (auto it = event_subs_.begin(); it != event_subs_.end(); ++it) {
    if (it->token == token) {
      event_subs_.erase(it);
      return;
    }
  }
}

bool ExtensionRegistry::dispatch_extension_event(ExtensionEvent& event) {
  const ExtensionEventDescriptor* desc = find_extension_event(event.topic);
  if (desc == nullptr) {
    event.warnings.push_back("extension event topic not in catalog: " + event.topic);
    return true;
  }
  event.event_class = desc->event_class;
  event.kind = desc->kind;

  // 复制订阅表后在锁外调用 handler（handler 可再订阅/退订 ⇒ 不能持锁调用）。
  std::vector<EventSubscription> snapshot;
  {
    std::lock_guard<std::mutex> lock(mtx_);
    snapshot = event_subs_;
  }

  // 「覆盖」语义的落地：最后一个**实际写入** payload 的 kOverride handler 胜出。
  bool override_written = false;
  nlohmann::json override_payload;

  for (const auto& sub : snapshot) {
    if (sub.topic != event.topic) continue;

    // 链式：链条已被前面的 handler 认领 ⇒ 后续 handler 不再执行。
    if (sub.handler_kind == ExtensionHandlerKind::kChain && event.chain_resolved) continue;

    const nlohmann::json payload_before = event.payload;
    const bool cancelled_before = event.cancelled;
    const std::string reason_before = event.cancel_reason;

    try {
      sub.handler(event);
    } catch (const std::exception& e) {
      event.warnings.push_back("extension handler threw: " + std::string(e.what()));
      // 失败的 handler 视为「没有效果」：回滚它可能已做的改写。
      event.payload = payload_before;
      event.cancelled = cancelled_before;
      apply_failure_policy(event, desc->kind, sub.policy, e.what());
      continue;
    } catch (...) {
      event.warnings.push_back("extension handler threw (unknown exception)");
      event.payload = payload_before;
      event.cancelled = cancelled_before;
      apply_failure_policy(event, desc->kind, sub.policy, "unknown exception");
      continue;
    }

    switch (sub.handler_kind) {
      case ExtensionHandlerKind::kNotify:
        // 通知：知情不改 ⇒ 回滚本 handler 对 payload 的改写。
        event.payload = payload_before;
        // R1：通知类订阅的取消请求一律丢弃（只有门控类订阅能否决）。
        if (!cancelled_before) event.cancelled = false;
        break;
      case ExtensionHandlerKind::kTransform:
        // 就地变更：payload 改写**累积**（天然链式传递）。
        break;
      case ExtensionHandlerKind::kChain:
        // 链式：本 handler 若置了 chain_resolved ⇒ 后续 handler 不再执行。
        break;
      case ExtensionHandlerKind::kGate:
        // 门控：取消即拒绝（后续 handler 仍执行 ⇒ 否决理由可叠加）。
        // **第一条理由保留**，后续理由追加进 warnings（诊断不丢信息）。
        if (event.cancelled && cancelled_before &&
            event.cancel_reason != reason_before) {
          event.warnings.push_back("additional rejection reason: " + event.cancel_reason);
          event.cancel_reason = reason_before;
        }
        break;
      case ExtensionHandlerKind::kOverride:
        // 覆盖：只有**实际写入**的 handler 才覆盖前一个的版本。
        if (event.payload != payload_before) {
          override_written = true;
          override_payload = event.payload;
        }
        break;
    }
  }

  if (override_written) {
    event.payload = std::move(override_payload);
  }

  // R1（主题级）：只有**门控类主题**的取消请求有否决效力。
  if (event.kind == ExtensionEventKind::kNotification) {
    event.cancelled = false;
    event.cancel_reason.clear();
  }
  return !event.cancelled;
}

size_t ExtensionRegistry::subscribe_context_transform(ExtensionContextTransform handler) {
  if (!handler) return 0;
  std::lock_guard<std::mutex> lock(mtx_);
  const size_t token = next_token_++;
  transforms_.emplace_back(token, std::move(handler));
  return token;
}

void ExtensionRegistry::unsubscribe_context_transform(size_t token) {
  std::lock_guard<std::mutex> lock(mtx_);
  for (auto it = transforms_.begin(); it != transforms_.end(); ++it) {
    if (it->first == token) {
      transforms_.erase(it);
      return;
    }
  }
}

void ExtensionRegistry::transform_context(std::vector<ChatMessage>& messages) const {
  std::vector<std::pair<size_t, ExtensionContextTransform>> snapshot;
  {
    std::lock_guard<std::mutex> lock(mtx_);
    snapshot = transforms_;
  }
  for (const auto& [token, fn] : snapshot) {
    (void)token;
    try {
      fn(messages);
    } catch (...) {
      // fail-open：变换器抛异常 ⇒ 保留当前消息列表（不中断 agent）。
      // ⚠️ 诊断信息不进返回值（transform_context 无返回值通道）⇒ 由调用方的
      // 扩展事件通道记录；此处刻意不吞掉「消息已被部分修改」的事实。
    }
  }
}

void ExtensionRegistry::clear() {
  std::lock_guard<std::mutex> lock(mtx_);
  event_subs_.clear();
  transforms_.clear();
}

size_t ExtensionRegistry::event_subscription_count() const {
  std::lock_guard<std::mutex> lock(mtx_);
  return event_subs_.size();
}

// ==================== 统一注册面（Pi #52） ====================

bool ExtensionRegistry::register_extension_tool(const std::string& name,
                                                const ToolMetadata& metadata,
                                                IToolRegistry::ToolFunc handler) {
  if (name.empty() || !handler) return false;
  IToolRegistry* registry = nullptr;
  {
    std::lock_guard<std::mutex> lock(mtx_);
    registry = tool_registry_;
  }
  // 宿主未注入工具注册表 ⇒ 无法注册（**不静默丢**）。
  if (registry == nullptr) return false;
  // ⚠️ 与既有 `pdk_register_tools` 写的是**同一份存储**（宿主的 IToolRegistry）。
  registry->register_tool_function(name, metadata, std::move(handler));
  return true;
}

bool ExtensionRegistry::register_extension_command(
    const hydraforge::pdk::CommandSpec& spec) {
  ICommandRegistry* registry = nullptr;
  {
    std::lock_guard<std::mutex> lock(mtx_);
    registry = command_registry_;
  }
  if (registry == nullptr) return false;
  return registry->register_command(spec);
}

bool ExtensionRegistry::register_extension_provider(const std::string& name,
                                                    ExtensionProviderFactory factory) {
  if (name.empty() || !factory) return false;
  std::lock_guard<std::mutex> lock(mtx_);
  provider_factories_[name] = std::move(factory);
  return true;
}

ExtensionProviderFactory ExtensionRegistry::extension_provider_factory(
    const std::string& name) const {
  std::lock_guard<std::mutex> lock(mtx_);
  const auto it = provider_factories_.find(name);
  if (it == provider_factories_.end()) return nullptr;
  return it->second;
}

size_t ExtensionRegistry::context_transform_count() const {
  std::lock_guard<std::mutex> lock(mtx_);
  return transforms_.size();
}

std::unique_ptr<IExtensionRegistry> make_extension_registry() {
  return std::make_unique<ExtensionRegistry>();
}

}  // namespace agenticdsl
