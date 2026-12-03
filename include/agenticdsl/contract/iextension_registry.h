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
#include "agenticdsl/contract/icommand_registry.h"   // CommandSpec（命令注册面）
#include "agenticdsl/contract/itool_registry.h"      // ToolFunc / ToolMetadata（工具注册面）

#include <nlohmann/json.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace agenticdsl {

class ILLMProvider;  // 前向声明（contract 层不反向依赖 L1 的 llm_types.h）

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
///
/// ⚠️ 这是**主题级**属性（由目录固定）：只有**门控类主题**的取消请求才有否决效力；
/// 通知类主题的取消请求一律丢弃。单个订阅的**组合语义**见 `ExtensionHandlerKind`。
enum class ExtensionEventKind {
  /// 通知类：handler 的取消请求被忽略；异常 ⇒ fail-open（记 warning，agent 不中断）。
  kNotification = 0,
  /// 门控类：任一 handler 取消 ⇒ 事件被拒（`cancelled=true`）；异常 ⇒ fail-closed。
  kGating,
};

/// 单个订阅的**组合语义**（#54 的五类）—— 决定**同一主题上多个 handler 如何叠加**。
///
/// 与 `ExtensionEventKind` 的关系：主题级属性决定「取消请求有没有否决效力」；
/// 订阅级语义决定「多个 handler 怎么叠加」。两者**正交**。
enum class ExtensionHandlerKind {
  /// 通知：全部执行；本 handler 对 payload 的改写被**回滚**（知情不改）。
  kNotify = 0,
  /// 就地变更：全部执行；payload 改写**累积**（链式传递）。
  kTransform,
  /// 链式：按序执行；**首个把 `chain_resolved` 置真**的 handler 认领链条 ⇒
  /// 后续 handler **不再执行**。
  kChain,
  /// 门控：全部执行（便于叠加否决理由）；任一 handler 取消 ⇒ 事件被拒。
  kGate,
  /// 覆盖：按序执行；**最后一个实际改写了 payload 的** handler 的版本生效
  /// （其余改写被丢弃）。
  kOverride,
};

/// 单个订阅的**失败策略**（#54）。
enum class ExtensionFailurePolicy {
  /// fail-open：handler 抛异常 ⇒ 记 warning、跳过该 handler、事件结果不受影响。
  kFailOpen = 0,
  /// fail-closed：handler 抛异常 ⇒ **门控类主题**上事件被拒（拒绝理由记录异常信息）；
  /// 通知类主题上退化为「该 handler 的效果被丢弃 + 记 warning」（主题不允许否决）。
  kFailClosed,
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
      // ⚠️ 语义区分（2026-12-04，Phase 4.2 复审）：`model.selected` = 本轮**请求**的模型名
      // （可能是**虚拟模型**名）；**实际派发到的物理模型**见 `model.response` 的
      // `physical_model` 载荷（路由发生在 provider 调用内部 ⇒ 选型事件早于事实）。
      {"model.selected", ExtensionEventClass::kModel, ExtensionEventKind::kNotification,
       "本轮请求的模型名（可能是虚拟模型）；实际派发见 model.response 的 physical_model"},
      {"model.response", ExtensionEventClass::kModel, ExtensionEventKind::kNotification,
       "provider 响应到达（含实际派发的物理模型 physical_model）"},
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

/// 主题的**默认组合语义**（门控类主题 ⇒ kGate；通知类主题 ⇒ kNotify）。
inline ExtensionHandlerKind default_handler_kind(const ExtensionEventDescriptor& d) {
  return d.kind == ExtensionEventKind::kGating ? ExtensionHandlerKind::kGate
                                                : ExtensionHandlerKind::kNotify;
}

/// 主题的**默认失败策略**（门控类 ⇒ fail-closed；通知类 ⇒ fail-open）。
inline ExtensionFailurePolicy default_failure_policy(const ExtensionEventDescriptor& d) {
  return d.kind == ExtensionEventKind::kGating ? ExtensionFailurePolicy::kFailClosed
                                                : ExtensionFailurePolicy::kFailOpen;
}

/// 一次扩展事件。
///
/// - `payload`：事件的业务数据；handler 可以改写它
///   （例：`turn.decision` 改 `decision` 字段；`kTransform` 订阅的改写**累积**，
///   `kOverride` 订阅的改写**最后一个写入者胜**）。
/// - `cancelled` / `cancel_reason`：门控类的拒绝结果。
/// - `chain_resolved`：`kChain` 订阅用它**认领链条**（首个认领者 ⇒ 后续 handler 不再执行）。
/// - `warnings`：handler 抛出的异常诊断（**不抛给调用方**，也不中断 agent）。
struct ExtensionEvent {
  std::string topic;
  ExtensionEventClass event_class = ExtensionEventClass::kSession;
  ExtensionEventKind kind = ExtensionEventKind::kNotification;
  nlohmann::json payload = nlohmann::json::object();
  bool cancelled = false;
  std::string cancel_reason;
  bool chain_resolved = false;
  std::vector<std::string> warnings;
};

/// 扩展事件 handler：可读可改 `event`（payload 改写 / 设置 cancelled）。
using ExtensionEventHandler = std::function<void(ExtensionEvent&)>;

/// 上下文变换器（`transform_context`）：**就地**修剪 / 改写即将下发的消息列表。
///
/// 例：剔除某条消息（`messages.erase(...)`）⇒ 该消息**不出现在**发给 provider 的请求里。
using ExtensionContextTransform = std::function<void(std::vector<ChatMessage>&)>;

/// 扩展自定义状态的读写（Pi #55）。
///
/// 落点 = **会话 entry 层**（ADR-0079 v1.3 D18 的 append-only + 表驱动投影已 ship）
/// ⇒ 本接口只补「扩展写 + 恢复读」：
/// - 写：追加一条 `type: "custom"` 的 entry（`meta` = `{extension_id, payload}`）
///   ⇒ **不进模型上下文**（投影跳过非消息类型，与 `usage` / `compaction` 同口径）；
/// - 读：沿当前分支的 entry 链过滤 `type == "custom"` 且 `extension_id` 匹配
///   ⇒ **重启后读回**（会话文件重开即可见）。
class IExtensionStateStore {
 public:
  virtual ~IExtensionStateStore() = default;

  /// 追加一条扩展自定义状态（append-only）。
  /// @param extension_id 扩展标识（同一扩展的多条状态用同一 id；空 ⇒ 拒绝）
  /// @param payload 状态载荷（JSON）
  /// @return true = 已追加；false = 未追加（无存储 / 扩展 id 为空）
  virtual bool append_extension_state(const std::string& extension_id,
                                      const nlohmann::json& payload) = 0;

  /// 读回某扩展的全部自定义状态（**按追加顺序**）。
  virtual std::vector<nlohmann::json> read_extension_state(
      const std::string& extension_id) const = 0;

  /// 读回全部扩展的自定义状态（扩展 id → 状态列表，按扩展 id 字典序）。
  virtual std::vector<std::pair<std::string, std::vector<nlohmann::json>>>
      read_all_extension_state() const = 0;
};

/// 扩展注册的 provider 工厂（与既有 `pdk_create_llm_provider` 同形态：
/// 吃一个**不透明**配置指针，返回 provider 实例；配置的解释权归插件自己）。
using ExtensionProviderFactory =
    std::function<std::shared_ptr<ILLMProvider>(const void* config)>;

/// 扩展注册对象（**宿主拥有**，ADR-0069 §8.1）。
///
/// 生命周期约束：handler 是插件 `.so` 内的可调用体 ⇒ 宿主在 `dlclose` 插件**之前**
/// 必须 `unsubscribe_*` 或销毁整个 registry（同 `IToolHookRegistry::clear()` 的理由）。
class IExtensionRegistry {
 public:
  virtual ~IExtensionRegistry() = default;

  /// 订阅一个扩展事件（**默认组合语义**：kind 由主题的目录属性推导，
  /// policy 由主题的目录属性推导 —— 与 #53 的行为逐字一致）。
  ///
  /// @param topic 目录里的主题名；**不在目录里 ⇒ 返回 0（订阅被拒）**。
  /// @param handler 事件 handler
  /// @return 订阅 token（0 = 失败）
  virtual size_t subscribe_extension_event(const std::string& topic,
                                           ExtensionEventHandler handler) = 0;

  /// 订阅一个扩展事件（**显式组合语义 + 失败策略**，#54）。
  ///
  /// @param topic 目录里的主题名；不在目录里 ⇒ 返回 0。
  /// @param handler_kind 该订阅的组合语义（五类）
  /// @param policy 该订阅的失败策略
  /// @param handler 事件 handler
  /// @return 订阅 token（0 = 失败）
  virtual size_t subscribe_extension_event(const std::string& topic,
                                           ExtensionHandlerKind handler_kind,
                                           ExtensionFailurePolicy policy,
                                           ExtensionEventHandler handler) = 0;

  /// 取消订阅（token 来自 subscribe）。
  virtual void unsubscribe_extension_event(size_t token) = 0;

  /// 派发一个扩展事件（**同步**）。
  ///
  /// 组合语义（#54；主题级 + 订阅级两层，详见 `docs/specs/extension-events.md`）：
  /// - **R1（主题级）**：只有**门控类主题**的取消请求有否决效力；通知类主题一律丢弃。
  /// - **R2（订阅级）**：同一主题上多个 handler 的叠加方式由各自的
  ///   `ExtensionHandlerKind` 决定（通知 / 就地变更 / 链式 / 门控 / 覆盖）。
  /// - **R3（失败策略）**：handler 抛异常 ⇒ 按该订阅的 `ExtensionFailurePolicy` 处理
  ///   （fail-open = 跳过该 handler；fail-closed = 门控类主题上拒绝事件）。
  ///
  /// @param event 事件（handler 可改写 payload / 设置 cancelled / chain_resolved）
  /// @return true = 放行；false = 被拒（`event.cancelled == true`）
  virtual bool dispatch_extension_event(ExtensionEvent& event) = 0;

  /// 注册上下文变换器（`transform_context`）。
  /// @return token（0 = 失败）
  virtual size_t subscribe_context_transform(ExtensionContextTransform handler) = 0;

  /// 取消上下文变换器订阅。
  virtual void unsubscribe_context_transform(size_t token) = 0;

  /// 按注册顺序应用全部上下文变换器（就地改写 `messages`）。
  virtual void transform_context(std::vector<ChatMessage>& messages) const = 0;

  /// 扩展自定义状态的读写器（Pi #55）；**未注入 ⇒ nullptr**（扩展面无状态能力）。
  virtual IExtensionStateStore* extension_state() { return nullptr; }

  // ==================== 统一注册面（Pi #52） ====================
  //
  // 插件经**同一个对象**注册它的各类扩展（tool / command / provider）⇒
  // 「进程内扩展模型」有了一个统一 API 对象（此前各面各有各的 ABI，插件要记好几套）。

  /// 注册一个工具 ⇒ **转发**给宿主的工具注册表。
  ///
  /// ⚠️ 与既有 `pdk_register_tools(IToolRegistry&)` 写的是**同一份存储**
  /// （宿主的 `IToolRegistry`）⇒ 不是第二套工具表。
  /// @return true = 已注册；false = 未注册（宿主未注入工具注册表 / 名为空）
  virtual bool register_extension_tool(const std::string& name,
                                       const ToolMetadata& metadata,
                                       IToolRegistry::ToolFunc handler) {
    (void)name;
    (void)metadata;
    (void)handler;
    return false;
  }

  /// 注册一个命令 ⇒ **转发**给宿主的命令注册表（`/xxx` 形式）。
  /// @return true = 已注册；false = 未注册（宿主未注入命令注册表 / 冲突）
  virtual bool register_extension_command(const hydraforge::pdk::CommandSpec& spec) {
    (void)spec;
    return false;
  }

  /// 注册一个 provider 工厂（宿主按名取用）。
  /// @return true = 已注册；false = 未注册（名为空 / 工厂为空）
  virtual bool register_extension_provider(const std::string& name,
                                           ExtensionProviderFactory factory) {
    (void)name;
    (void)factory;
    return false;
  }

  /// 取回已注册的 provider 工厂（宿主用；未注册 ⇒ nullptr）。
  virtual ExtensionProviderFactory extension_provider_factory(
      const std::string& name) const {
    (void)name;
    return nullptr;
  }
};

}  // namespace agenticdsl

// ADR-0069 §8.3：扩展面符号的 **canonical ABI 声明必须在 contract 头**。
//
// 插件 MUST include 本头并定义该符号（不再各自 `extern "C"` 声明）；
// registry 由**宿主**拥有并经 PluginLoader 转发（§8.1：loader 只负责加载，不自建 registry）。
extern "C" void pdk_register_extension(::agenticdsl::IExtensionRegistry& registry);
