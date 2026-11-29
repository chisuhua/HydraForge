// include/agenticdsl/tools/tool_call_executor.h
// 原生工具调用的执行回路（ADR-0091 §二.2 / §二.4；harness turn 体的「工具执行」段）。
//
// 职责：把模型返回的 `tool_calls` 按**调用顺序**执行，产出：
//   1. 每个调用的 `ToolResult`（未知工具 / 抛异常都变成失败结果，**不向外抛**）；
//   2. `role:"tool"` 的回填消息（顺序 = 调用顺序，携带 tool_call_id）；
//   3. 可选：`tool.execution.start` / `tool.execution.end` 事件（**失败也发 end**）。
//
// 不做的事（刻意留给上层）：
//  - 参数 schema 校验的执行点归 ADR-0073 D3 / ToolCoordinator（本层只负责把执行结果
//    变成可回给模型的错误）；
//  - 「一次重试」的决策在 harness：本层只保证失败可诊断、可回填；
//  - 并行执行：ADR 允许并行但要求回填顺序 = 调用顺序；本实现先串行（顺序天然正确），
//    并行作为后续优化（改这里即可，接口不变）。
#pragma once

#include "agenticdsl/contract/event_builder.h"
#include "agenticdsl/contract/iinteraction_bus.h"
#include "agenticdsl/contract/itool_registry.h"
#include "agenticdsl/contract/tool_approval.h"   // ToolApprovalGate（1.4b3）
#include "agenticdsl/tools/tool_specs.h"   // ChatMessage 经 llm_types 引入
#include "core/types/tool_result.h"

#include <chrono>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace agenticdsl {

struct ToolExecutionOutcome {
  ToolCall call;
  ToolResult result;
  bool ok() const { return result.ok; }
};

struct ToolExecutionBatch {
  std::vector<ToolExecutionOutcome> outcomes;
  /// 与 outcomes 一一对应的 `role:"tool"` 回填消息（顺序 = 调用顺序）。
  std::vector<ChatMessage> tool_messages;

  bool all_ok() const {
    for (const auto& o : outcomes) {
      if (!o.ok()) return false;
    }
    return true;
  }
};

namespace detail {
inline void emit_tool_event(IInteractionBus* bus, const std::string& topic,
                            const std::string& session_id, const std::string& tool,
                            bool ok, std::uint64_t duration_ms,
                            const std::optional<ErrorCode>& error_code) {
  if (bus == nullptr) return;
  nlohmann::json args{{"tool", tool}, {"ok", ok}, {"duration_ms", duration_ms}};
  if (error_code.has_value()) {
    args["error_code"] = static_cast<int>(error_code.value());
  }
  if (!session_id.empty()) args["session_id"] = session_id;
  bus->emit(EventBuilder(topic).args(std::move(args)).build());
}
}  // namespace detail

/// @brief 按调用顺序执行 tool_calls，产出结果与回填消息。
///
/// 失败语义（ADR-0091 §二.4）：
///  - 未注册的工具 ⇒ `ToolResult{ok=false, error_code=ToolNotRegistered}`，**不抛**；
///  - 工具执行抛异常 ⇒ `ok=false` + `error_code=Unknown`（或异常自带语义），**不抛**；
///  - 两种情况都会发 `tool.execution.end`，模型都能看到可读错误。
///
/// 审批缝（1.4b3 / `ToolExposure::kModelOnly`，签名见 `contract/tool_approval.h`）：
///   返回 true = 放行；false = 拒绝（`ErrorCode::PermissionDenied` + 可读 message + 仍发 end 事件）；
///   **未注入 ⇒ 默认拒绝**（安全默认）。
/// @param is_model_hidden 可选闸口：返回 true 的工具按「未注册」处理（1.4a / kHidden）。
///        错误码刻意与「未注册」相同 —— 模型不得借错误信息区分「被隐藏」与「不存在」，
///        否则 hidden 的语义（不可枚举）不成立。审计区分靠事件 payload 的内部字段。
inline ToolExecutionBatch execute_tool_calls(
    IToolRegistry& registry, const std::vector<ToolCall>& calls,
    const std::string& session_id = "", IInteractionBus* bus = nullptr,
    const std::function<bool(const std::string&)>& is_model_hidden = {},
    const ToolApprovalGate& approval_gate = {}) {
  ToolExecutionBatch batch;
  batch.outcomes.reserve(calls.size());
  batch.tool_messages.reserve(calls.size());

  // 1.4b3：一次性收集 `kModelOnly` 工具的元数据（`list_metadata()` 返回整表副本，
  // 逐次调用扫描会让热路径变成 O(N·K) 深拷贝）。每批次一次即可。
  std::unordered_map<std::string, ToolMetadata> model_only_meta;
  for (const auto& [name, meta] : registry.list_metadata()) {
    if (meta.exposure == ToolExposure::kModelOnly) model_only_meta.emplace(name, meta);
  }

  for (const auto& call : calls) {
    ToolExecutionOutcome outcome;
    outcome.call = call;

    detail::emit_tool_event(bus, "tool.execution.start", session_id, call.name,
                            true, 0, std::nullopt);
    const auto started = std::chrono::steady_clock::now();

    // 审批门控（1.4b3）：`kModelOnly` 工具执行前必须过审批；未注入 gate ⇒ 默认拒绝。
    // 判定顺序 hidden → 未注册 → 审批 ⇒ hidden 工具不暴露「它需要审批」这一信息。
    bool approval_denied = false;
    if (const auto it = model_only_meta.find(call.name); it != model_only_meta.end()) {
      approval_denied = !(approval_gate && approval_gate(call, it->second));
    }

    const bool hidden = is_model_hidden && is_model_hidden(call.name);
    if (hidden || approval_denied || !registry.has_tool(call.name)) {
      outcome.result.ok = false;
      outcome.result.error_code =
          approval_denied ? ErrorCode::PermissionDenied : ErrorCode::ToolNotRegistered;
      outcome.result.meta = nlohmann::json{
          {"error_code", approval_denied ? "PermissionDenied" : "ToolNotRegistered"},
          {"error_message", approval_denied
                                ? "Tool '" + call.name + "' requires approval and was denied"
                                : "Tool '" + call.name + "' is not registered"}};
      outcome.result.data = nlohmann::json::object();
    } else {
      try {
        // 参数以 JSON 字符串透传；registry 负责 stringify 前的校验（ADR-0073 D3 执行点）
        std::unordered_map<std::string, std::string> args;
        args["input"] = call.arguments;
        auto json_result = registry.call_tool(call.name, args);
        // ToolRegistry::call_tool 失败时返回 {"error": "..."}（**不抛**）⇒
        // 不能只看 "ok" 键（缺失时 value() 默认 true 会把失败当成功）。
        const bool has_error_key =
            json_result.contains("error") && !json_result["error"].is_null();
        outcome.result.ok = json_result.value("ok", !has_error_key);
        if (!outcome.result.ok) {
          outcome.result.error_code = ErrorCode::Unknown;
          std::string err_text = has_error_key
                                     ? (json_result["error"].is_string()
                                            ? json_result["error"].get<std::string>()
                                            : json_result["error"].dump())
                                     : std::string("tool returned ok=false");
          outcome.result.meta = nlohmann::json{{"error_code", "Unknown"},
                                               {"error_message", err_text}};
        }
        outcome.result.data = std::move(json_result);
      } catch (const std::exception& e) {
        outcome.result.ok = false;
        outcome.result.error_code = ErrorCode::Unknown;
        outcome.result.meta = nlohmann::json{
            {"error_code", "Unknown"}, {"error_message", e.what()}};
        outcome.result.data = nlohmann::json::object();
      }
    }

    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    outcome.result.latency_ms = static_cast<std::uint64_t>(elapsed);
    detail::emit_tool_event(bus, "tool.execution.end", session_id, call.name,
                            outcome.result.ok,
                            static_cast<std::uint64_t>(elapsed),
                            outcome.result.error_code);

    // 回填消息：内容 = 结果 JSON（含错误），tool_call_id 原样带回（协议闭环）
    ChatMessage msg;
    msg.role = "tool";
    msg.tool_call_id = call.id;
    msg.tool_name = call.name;
    msg.content = nlohmann::json{{"ok", outcome.result.ok},
                                 {"data", outcome.result.data},
                                 {"meta", outcome.result.meta}}
                      .dump();
    batch.tool_messages.push_back(std::move(msg));
    batch.outcomes.push_back(std::move(outcome));
  }

  return batch;
}

}  // namespace agenticdsl
