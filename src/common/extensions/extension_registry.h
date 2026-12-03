// src/common/extensions/extension_registry.h
// 文件头注释
// 功能描述：`IExtensionRegistry` 的**参考实现**（宿主侧持有；ADR-0069 §8.1 归属规则）。
//
//          为什么需要参考实现：扩展事件目录 + 派发 + 上下文变换的**语义**必须只有一份，
//          否则每个宿主各写一遍 ⇒ 门控语义漂移（这正是 ADR-0069 §8.1 立归属规则的原因）。
//
//          线程模型：订阅表与派发**加锁**；handler 在**锁外**调用
//          ⇒ handler 内部可以再订阅 / 退订（不会自锁），
//          但也意味着 handler **可能并发执行**（并行工具批次，ADR-0091 §二.3）
//          ⇒ handler 实现必须自身线程安全。
//
// 设计依据：ADR-0069 §8.1（registry 归属）+ include/agenticdsl/contract/iextension_registry.h
// 作者：AgenticDSL / pi-alignment phase 3.2b
// 最后修改日期：2026-12-03
#pragma once

#include "agenticdsl/contract/iextension_registry.h"

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace agenticdsl {

/// 扩展注册对象的参考实现（线程安全）。
class ExtensionRegistry : public IExtensionRegistry {
 public:
  ExtensionRegistry() = default;
  ~ExtensionRegistry() override = default;

  ExtensionRegistry(const ExtensionRegistry&) = delete;
  ExtensionRegistry& operator=(const ExtensionRegistry&) = delete;

  size_t subscribe_extension_event(const std::string& topic,
                                    ExtensionEventHandler handler) override;
  size_t subscribe_extension_event(const std::string& topic,
                                    ExtensionHandlerKind handler_kind,
                                    ExtensionFailurePolicy policy,
                                    ExtensionEventHandler handler) override;
  void unsubscribe_extension_event(size_t token) override;
  bool dispatch_extension_event(ExtensionEvent& event) override;

  size_t subscribe_context_transform(ExtensionContextTransform handler) override;
  void unsubscribe_context_transform(size_t token) override;
  void transform_context(std::vector<ChatMessage>& messages) const override;

  /// 注入扩展自定义状态的读写器（Pi #55；**非拥有**）。
  /// 未注入 ⇒ `extension_state()` 返回 nullptr（扩展面无状态能力）。
  void set_extension_state_store(IExtensionStateStore* store) {
    state_store_ = store;
  }

  /// 扩展自定义状态的读写器（Pi #55）；未注入 ⇒ nullptr。
  IExtensionStateStore* extension_state() override { return state_store_; }

  // ==================== 统一注册面（Pi #52） ====================

  /// 注入宿主的工具注册表（**非拥有**）⇒ `register_extension_tool` 转发到它。
  /// 未注入 ⇒ 工具注册返回 false（不静默丢）。
  void set_tool_registry(IToolRegistry* registry) { tool_registry_ = registry; }

  /// 注入宿主的命令注册表（**非拥有**）⇒ `register_extension_command` 转发到它。
  void set_command_registry(ICommandRegistry* registry) { command_registry_ = registry; }

  bool register_extension_tool(const std::string& name,
                               const ToolMetadata& metadata,
                               IToolRegistry::ToolFunc handler) override;
  bool register_extension_command(const hydraforge::pdk::CommandSpec& spec) override;
  bool register_extension_provider(const std::string& name,
                                   ExtensionProviderFactory factory) override;
  ExtensionProviderFactory extension_provider_factory(
      const std::string& name) const override;

  /// 清空全部订阅（handler 多为插件 `.so` 内的可调用体 ⇒ 卸载前必须调用）。
  void clear();

  /// 已注册的事件订阅数（测试/自检用）。
  size_t event_subscription_count() const;
  /// 已注册的上下文变换器数（测试/自检用）。
  size_t context_transform_count() const;

 private:
  struct EventSubscription {
    size_t token = 0;
    std::string topic;
    ExtensionHandlerKind handler_kind = ExtensionHandlerKind::kNotify;
    ExtensionFailurePolicy policy = ExtensionFailurePolicy::kFailOpen;
    ExtensionEventHandler handler;
  };

  mutable std::mutex mtx_;
  std::vector<EventSubscription> event_subs_;
  std::vector<std::pair<size_t, ExtensionContextTransform>> transforms_;
  size_t next_token_ = 1;
  /// Pi #55：扩展自定义状态的读写器（**非拥有**；宿主注入）。
  IExtensionStateStore* state_store_ = nullptr;
  /// Pi #52：宿主的工具 / 命令注册表（**非拥有**；宿主注入 ⇒ 统一注册面转发到它们）。
  IToolRegistry* tool_registry_ = nullptr;
  ICommandRegistry* command_registry_ = nullptr;
  /// Pi #52：已注册的 provider 工厂（名字 → 工厂）。
  std::map<std::string, ExtensionProviderFactory> provider_factories_;
};

/// 工厂函数：创建扩展注册对象（与 `make_in_memory_agent_registry()` 同模式）。
std::unique_ptr<IExtensionRegistry> make_extension_registry();

}  // namespace agenticdsl
