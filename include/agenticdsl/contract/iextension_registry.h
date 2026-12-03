// include/agenticdsl/contract/iextension_registry.h
// 文件头注释
// 功能描述：**扩展注册对象**（Pi 对齐 #53「完整生命周期事件面」+ #54「handler 组合语义」
//          + #55「扩展可持久化自定义状态」+ #52「进程内扩展模型」的统一入口）的 L3 契约。
//
//          设计要点：
//          - **registry 由宿主拥有**（ADR-0069 §8.1）：loader 只 dlsym 并转发，
//            不自建 registry；未注入 ⇒ 零行为变化。
//          - **目录是单一真源**：`extension_event_catalog()` 是「插件能订阅哪些主题」
//            的唯一事实源；不在目录里的主题 ⇒ 订阅被拒（返回 token 0）⇒
//            插件不会订阅到一个**永远不派发**的主题（假绿的主要来源）。
//          - **两类语义**（#53）：`kNotification`（通知类，结果被忽略）与
//            `kGating`（门控类，可取消事件）。五类组合语义（通知/变更/链式/门控/覆盖）
//            与**失败策略**是 #54 的增量（per-subscription `kind` / `policy`）。
//          - **失败策略的缺省**（本头已实现的部分）：通知类异常 ⇒ fail-open
//            （记 warning，不中断 agent）；门控类异常 ⇒ **fail-closed**
//            （事件被取消，附 reason）。⇒ 门控扩展点**不存在**「插件抛异常就放行」的窗口。
//
//          设计依据：ADR-0069 §8.1/§8.3（归属规则 + canonical ABI 必须在 contract 头）
//          + ADR-0068 Appendix A（既有事件主题清单）+ roadmap 3.2b（#52–#55 的落点）。
// 作者：AgenticDSL / pi-alignment phase 3.2b
// 最后修改日期：2026-12-03
#pragma once

#include "agenticdsl/contract/llm_protocol.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace agenticdsl {

/// 扩展事件的**类别**（roadmap 3.2b 的 7 类：session / turn / message / tool / model /
/// compact / input）。
enum class ExtensionEventClass {
  kSession = 0,
  kTurn,
  kMessage,
  kTool,
  kModel,
  kCompact,
  kInput,
};

/// 扩展事件的**门控属性**（#53 的两类语义）。
enum class ExtensionEventKind {
  /// 通知类：handler 的取消请求被忽略；异常 ⇒ fail-open（记 warning，agent 不中断）。
  kNotification = 0,
  /// 门控类：任一 handler 取消 ⇒ 事件被拒（`cancelled=true`）；异常 ⇒ fail-closed。
  kGating,
};

/// 目录条目：插件能订阅的**唯一**合法主题。
struct ExtensionEventDescriptor {
  std::string topic;                    ///< 主题名（三段式：`<class>.<entity>.<verb>`）
  ExtensionEventClass event_class;      ///< 所属类别
  ExtensionEventKind kind;              ///< 通知类 / 门控类
  const char* description = "";         ///< 一句话说明（给插件作者看）
};

/// 扩展事件目录（**单一真源**，header-only）。
///
/// ⚠️ 目录里**只列已接线的主题** —— 每个条目都有真实的派发点。
/// 「计划中但未接线」的主题不进目录（否则插件会订阅到一个永远沉默的主题）。
inline const std::vector<ExtensionEventDescriptor>& extension_event_catalog() {
  static const std::vector<ExtensionEventDescriptor> catalog = {
      // ── session ──
      {"session.start", ExtensionEventClass::kSession, ExtensionEventKind::kNotification,
       "一次 run 开始"},
      {"session.end", ExtensionEventClass::kSession, ExtensionEventKind::kNotification,
       "一次 run 结束"},
      {"session.before_compact", ExtensionEventClass::kSession, ExtensionEventKind::kGating,
       "压缩之前（可拒绝压缩）"},
      // ── turn ──
      {"turn.start", ExtensionEventClass::kTurn, ExtensionEventKind::kNotification,
       "一轮 provider 请求开始"},
      {"turn.decision", ExtensionEventClass::kTurn, ExtensionEventKind::kGating,
       "决策点（可改写决策 / 拒绝本轮）"},
      {"turn.end", ExtensionEventClass::kTurn, ExtensionEventKind::kNotification,
       "一轮结束"},
      // ── message ──
      {"message.input", ExtensionEventClass::kMessage, ExtensionEventKind::kNotification,
       "用户输入进入本轮"},
      {"message.assembled", ExtensionEventClass::kMessage, ExtensionEventKind::kGating,
       "请求消息组装完成（transform_context 的落点；可拒绝本次请求）"},
      // ── tool ──
      {"tool.before_call", ExtensionEventClass::kTool, ExtensionEventKind::kGating,
       "工具调用之前（可阻断这一次调用）"},
      {"tool.after_call", ExtensionEventClass::kTool, ExtensionEventKind::kNotification,
       "工具调用之后"},
      // ── model ──
      {"model.selected", ExtensionEventClass::kModel, ExtensionEventKind::kNotification,
       "本轮选用的模型"},
      {"model.response", ExtensionEventClass::kModel, ExtensionEventKind::kNotification,
       "provider 响应到达"},
      // ── compact ──
      {"compact.before", ExtensionEventClass::kCompact, ExtensionEventKind::kGating,
       "压缩执行之前（可拒绝压缩）"},
      {"compact.after", ExtensionEventClass::kCompact, ExtensionEventKind::kNotification,
       "压缩执行之后"},
      // ── input ──
      {"input.received", ExtensionEventClass::kInput, ExtensionEventKind::kNotification,
       "宿主收到一条输入"},
  };
  return catalog;
}

/// 按主题名查目录条目；**不在目录里返回 nullptr**（订阅会被拒）。
inline const ExtensionEventDescriptor* find_extension_event(const std::string& topic) {
  for (const auto& d : extension_event_catalog()) {
    if (d.topic == topic) return &d;
  }
  return nullptr;
}

/// 一次扩展事件。
///
/// - `payload`：事件的业务数据；**门控类 handler 可以改写它**
///   （例：`turn.decision` 改 `decision` 字段）。
/// - `cancelled` / `cancel_reason`：门控类的拒绝结果。
/// - `warnings`：handler 抛出的异常诊断（**不抛给调用方**，也不中断 agent）。
struct ExtensionEvent {
  std::string topic;
  ExtensionEventClass event_class = ExtensionEventClass::kSession;
  ExtensionEventKind kind = ExtensionEventKind::kNotification;
  nlohmann::json payload = nlohmann::json::object();
  bool cancelled = false;
  std::string cancel_reason;
  std::vector<std::string> warnings;
};

/// 扩展事件 handler：可读可改 `event`（payload 改写 / 设置 cancelled）。
using ExtensionEventHandler = std::function<void(ExtensionEvent&)>;

/// 上下文变换器（`transform_context`）：**就地**修剪 / 改写即将下发的消息列表。
///
/// 例：剔除某条消息（`messages.erase(...)`）⇒ 该消息**不出现在**发给 provider 的请求里。
using ExtensionContextTransform = std::function<void(std::vector<ChatMessage>&)>;

/// 扩展注册对象（**宿主拥有**，ADR-0069 §8.1）。
///
/// 生命周期约束：handler 是插件 `.so` 内的可调用体 ⇒ 宿主在 `dlclose` 插件**之前**
/// 必须 `unsubscribe_*` 或销毁整个 registry（同 `IToolHookRegistry::clear()` 的理由）。
class IExtensionRegistry {
 public:
  virtual ~IExtensionRegistry() = default;

  /// 订阅一个扩展事件。
  /// @param topic 目录里的主题名；**不在目录里 ⇒ 返回 0（订阅被拒）**。
  /// @param handler 事件 handler
  /// @return 订阅 token（0 = 失败）
  virtual size_t subscribe_extension_event(const std::string& topic,
                                           ExtensionEventHandler handler) = 0;

  /// 取消订阅（token 来自 subscribe）。
  virtual void unsubscribe_extension_event(size_t token) = 0;

  /// 派发一个扩展事件（**同步**）。
  ///
  /// 语义（本头实现的范围 = #53）：
  /// - 通知类：全部 handler 按注册顺序执行；返回值忽略；异常 ⇒ fail-open（记 warning）。
  /// - 门控类：任一 handler 设置 `cancelled` ⇒ 事件被拒；handler 异常 ⇒ **fail-closed**
  ///   （事件被拒，reason 记录异常）。
  /// @param event 事件（handler 可改写 payload）
  /// @return true = 放行；false = 被拒（`event.cancelled == true`）
  virtual bool dispatch_extension_event(ExtensionEvent& event) = 0;

  /// 注册上下文变换器（`transform_context`）。
  /// @return token（0 = 失败）
  virtual size_t subscribe_context_transform(ExtensionContextTransform handler) = 0;

  /// 取消上下文变换器订阅。
  virtual void unsubscribe_context_transform(size_t token) = 0;

  /// 按注册顺序应用全部上下文变换器（就地改写 `messages`）。
  virtual void transform_context(std::vector<ChatMessage>& messages) const = 0;
};

}  // namespace agenticdsl

// ADR-0069 §8.3：扩展面符号的 **canonical ABI 声明必须在 contract 头**。
//
// 插件 MUST include 本头并定义该符号（不再各自 `extern "C"` 声明）；
// registry 由**宿主**拥有并经 PluginLoader 转发（§8.1：loader 只负责加载，不自建 registry）。
extern "C" void pdk_register_extension(::agenticdsl::IExtensionRegistry& registry);
