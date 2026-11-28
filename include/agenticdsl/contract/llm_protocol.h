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
#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <utility>

namespace agenticdsl {

// 一条对话消息。role ∈ {system, user, assistant, tool}。
struct ChatMessage {
  std::string role;
  std::string content;
  std::string tool_call_id;  // role == "tool" 时必填（回填对应调用）
  std::string tool_name;     // role == "tool" 时可选（部分 provider 需要）

  ChatMessage() = default;
  ChatMessage(std::string r, std::string c)
      : role(std::move(r)), content(std::move(c)) {}
  // 工具回填便捷构造：role="tool", content, tool_call_id, (可选) tool_name
  ChatMessage(std::string r, std::string c, std::string call_id, std::string name)
      : role(std::move(r)), content(std::move(c)),
        tool_call_id(std::move(call_id)), tool_name(std::move(name)) {}
};

// 模型返回的一次工具调用。
struct ToolCall {
  std::string id;         // provider 给的调用 ID（回填 role:"tool" 时必须原样带回）
  std::string name;       // 工具名
  std::string arguments;  // JSON 字符串（provider 原样返回，不做二次编码）
};

// 下发给模型的工具声明（声明集条目）。
struct ToolSpec {
  std::string name;
  std::string description;
  nlohmann::json input_schema = nlohmann::json::object();  // JSON Schema object
};

}  // namespace agenticdsl
