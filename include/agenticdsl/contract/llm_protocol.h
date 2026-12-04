// include/agenticdsl/contract/llm_protocol.h
// 原生工具协议的**数据形状**（L3 契约层）：ChatMessage / ToolCall / ToolSpec。
//
// 为什么放在 contract/：
//  - ADR-0090 §二.4 要求「PDK 公开头不得直接 include common/llm/*」，而 harness turn 体
//    需要同时持有「消息序列」与「工具声明集」（ADR-0091 §二.1 / §二.6）。
//  - 把这三个**纯数据结构**下沉到契约层后，L3/L4 头文件可自足，不必反向依赖 L1。
//  - `src/common/llm/llm_types.h` 反向 include 本头 ⇒ 既有 includer（92 个 TU）零改动。
//
// 定义逐字搬迁（不改字段、不改默认值、不改构造函数），以保证零行为变化。
//
// ⚠️ **Phase 4.2 追加（additive）**：本头除工具协议数据形状外，另承载
//   ① `RoutingOutcome`（虚拟模型路由结果；`GenerationResult` 与 `TurnResponse` 共用同一类型）
//   ② `ChatMessage::model`（该消息由哪个**物理模型**产出）
//   —— 两者都是**新增字段/新结构体**，不改既有字段与默认值。
#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <utility>
#include <vector>

namespace agenticdsl {

// 模型返回的一次工具调用。
struct ToolCall {
  std::string id;         // provider 给的调用 ID（回填 role:"tool" 时必须原样带回）
  std::string name;       // 工具名
  std::string arguments;  // JSON 字符串（provider 原样返回，不做二次编码）
};

// 一条对话消息。role ∈ {system, user, assistant, tool}。
//
// ⚠️ `tool_calls` 是**协议必需**：`role:"tool"` 的消息必须能被回溯到「某个 assistant 消息请求过它」。
// 2026-11-30 真实 LLM 验收发现：此前 assistant 消息只带文本、丢掉 `tool_calls` ⇒ 发出去的
// transcript 里出现「回答了不存在的调用」的 tool 消息（DashScope 容忍、但模型看不到自己请求过什么，
// 于是反复重做同一件事直到 max_turns）。OpenAI 兼容协议要求：tool_calls 消息的 `content` 可为 null。
/// 一次请求的路由结果（Phase 4.2 / #48 #50）。
///
/// ⚠️ **一个子结构体**承载全部路由字段：`GenerationResult` 与 `TurnResponse` 用**同一个类型**
/// ⇒ adapter 里一行整体拷贝 ⇒ 部分字段漏拷在结构上不可能（design D5.1）。
/// ⚠️ 未装配路由时：`physical_model = 请求模型`、`reason = "direct"`（D5.4 的口径：
/// direct 调用也记录）；**未经过 `TurnResponse` 的 legacy 路径不写 model 字段**。
struct RoutingOutcome {
  std::string physical_model;  ///< 实际派发的物理模型 id
  std::string virtual_model;   ///< 虚拟模型 id（空 = 直接调用物理模型）
  std::string reason;          ///< "direct" / "user"（continuation/retry 未实现，见 design D4.3）
  /// **当期生效的路由策略名**（`IModelRouter::name()`，如 "cost"）；未装配路由 ⇒ 空。
  /// ⚠️ 与 `reason` 正交：`reason` = **谁**触发路由（用户显式选虚拟模型 / 直连物理模型）；
  ///    `state` = **哪个策略**在当期生效。#50 的载体在 usage entry（Phase 4 的 T4.3）。
  std::string state;
};

/// 一条消息的内容块（Phase 4.2 / Pi #13）。
///
/// ⚠️ `ChatMessage::content_blocks` **非空**时以 provider 的多模态形态下发（OpenAI 兼容
///    `content: [...]`）；为空时走既有**字符串**路径 ⇒ 请求体**逐字节不变**。
/// ⚠️ 图片只表达「URL」：`data:` URL（本地内联）或 `http(s)` URL（远程）。字节上限只对
///    `data:` URL 生效（远程 URL 本地无可计字节 ⇒ 豁免）。
struct ContentBlock {
  enum class Type { kText, kImage };
  Type type = Type::kText;
  std::string text;       ///< `kText` 的文本
  std::string image_url;  ///< `kImage`：`data:` URL 或 `http(s)` URL
};

struct ChatMessage {
  std::string role;
  std::string content;
  std::string tool_call_id;  // role == "tool" 时必填（回填对应调用）
  std::string tool_name;     // role == "tool" 时可选（部分 provider 需要）
  std::vector<ToolCall> tool_calls;  // role == "assistant" 时：本响应请求的调用（可空）
  /// 该消息由哪个**物理模型**产出（空 = 未知 / 未记录）。Phase 4.2 / #48。
  std::string model;
  /// 内容块（文本 / 图片）。**非空 ⇒ 以多模态形态下发**；空 ⇒ 既有字符串路径（逐字节不变）。
  std::vector<ContentBlock> content_blocks;

  ChatMessage() = default;
  ChatMessage(std::string r, std::string c)
      : role(std::move(r)), content(std::move(c)) {}
  // 工具回填便捷构造：role="tool", content, tool_call_id, (可选) tool_name
  ChatMessage(std::string r, std::string c, std::string call_id, std::string name)
      : role(std::move(r)), content(std::move(c)),
        tool_call_id(std::move(call_id)), tool_name(std::move(name)) {}
};

// 下发给模型的工具声明（声明集条目）。
struct ToolSpec {
  std::string name;
  std::string description;
  nlohmann::json input_schema = nlohmann::json::object();  // JSON Schema object
};

}  // namespace agenticdsl
