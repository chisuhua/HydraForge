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

size_t ExtensionRegistry::subscribe_extension_event(const std::string& topic,
                                                     ExtensionEventHandler handler) {
  // 不在目录里的主题 ⇒ 拒订阅（否则插件会订阅到一个永远沉默的主题 = 假绿）。
  if (find_extension_event(topic) == nullptr) return 0;
  if (!handler) return 0;

  std::lock_guard<std::mutex> lock(mtx_);
  const size_t token = next_token_++;
  event_subs_.push_back(EventSubscription{token, topic, std::move(handler)});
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

  for (const auto& sub : snapshot) {
    if (sub.topic != event.topic) continue;
    try {
      sub.handler(event);
    } catch (const std::exception& e) {
      event.warnings.push_back("extension handler threw: " + std::string(e.what()));
      if (event.kind == ExtensionEventKind::kGating) {
        // fail-closed：门控类 handler 崩溃 ⇒ 事件被拒（不放行）。
        event.cancelled = true;
        if (event.cancel_reason.empty()) {
          event.cancel_reason = std::string("extension handler failed: ") + e.what();
        }
      }
    } catch (...) {
      event.warnings.push_back("extension handler threw (unknown exception)");
      if (event.kind == ExtensionEventKind::kGating) {
        event.cancelled = true;
        if (event.cancel_reason.empty()) {
          event.cancel_reason = "extension handler failed (unknown exception)";
        }
      }
    }
  }
  // 通知类：**只有门控类能拒绝事件** ⇒ 通知类 handler 的取消请求被丢弃
  // （否则一个通知型订阅就能把整条链路卡住 —— 通知的语义是「知情」，不是「否决」）。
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

size_t ExtensionRegistry::context_transform_count() const {
  std::lock_guard<std::mutex> lock(mtx_);
  return transforms_.size();
}

std::unique_ptr<IExtensionRegistry> make_extension_registry() {
  return std::make_unique<ExtensionRegistry>();
}

}  // namespace agenticdsl
