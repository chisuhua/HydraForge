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
#include "agenticdsl/tools/tool_execution_backend.h"   // 可替换执行后端（#34 接线点）
#include "agenticdsl/tools/tool_output_truncation.h"   // 输出截断契约（ADR-0091 §二.2.5 / #39）
#include "agenticdsl/tools/tool_chain.h"   // 链 ID 传播 + 嵌套用量累加（#37/#38）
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

/// ADR-0091 §二.7.3：执行回路的**协议标注**（值域二选一，**不得混用**）。
///
/// - `kNativeToolCall` ⇒ 原生 function calling 协议（provider 的 `tools` / `tool_calls`）。
/// - `kFreeText`       ⇒ 自由文本 fallback 协议（能力表判定 provider 不支持时）。
/// - `kUnset`          ⇒ **不适用**（默认）⇒ 结果**不带** `protocol` 键。
///   回路之外产生的 `ToolResult`（DSL / `loop_agent` 路径）走这个口径 ——
///   消费者 MUST 把**键缺席**读作「不适用」，**不是** native（ADR-0091 §二.7.3）。
enum class ToolCallProtocol {
  kUnset = 0,
  kNativeToolCall,
  kFreeText,
};

/// 标注键名（ADR-0091 §二.7.3：`ToolResult.meta["protocol"]`）。
inline constexpr const char* kToolProtocolKey = "protocol";

/// 标注取值（`kUnset` ⇒ 空串 = 不打标）。
inline const char* tool_call_protocol_value(ToolCallProtocol protocol) {
  switch (protocol) {
    case ToolCallProtocol::kNativeToolCall:
      return "native_tool_call";
    case ToolCallProtocol::kFreeText:
      return "free_text";
    case ToolCallProtocol::kUnset:
      break;
  }
  return "";
}

namespace detail {
inline void emit_tool_event(IInteractionBus* bus, const std::string& topic,
                            const std::string& session_id, const std::string& tool,
                            bool ok, std::uint64_t duration_ms,
                            const std::optional<ErrorCode>& error_code,
                            const ToolMetadata* annotations = nullptr) {
  if (bus == nullptr) return;
  nlohmann::json args{{"tool", tool}, {"ok", ok}, {"duration_ms", duration_ms}};
  if (error_code.has_value()) {
    args["error_code"] = static_cast<int>(error_code.value());
  }
  if (!session_id.empty()) args["session_id"] = session_id;
  // #43：注解进审计 payload（read_only / destructive / idempotent / open_world）。
  // 审计侧可据此筛「哪些破坏性调用发生过」，无需回查 registry。
  if (annotations != nullptr) {
    args["annotations"] = nlohmann::json{{"read_only", annotations->read_only},
                                         {"destructive", annotations->destructive},
                                         {"idempotent", annotations->idempotent},
                                         {"open_world", annotations->open_world}};
  }
  bus->emit(EventBuilder(topic).args(std::move(args)).build());
}
}  // namespace detail

/// 把模型给的 `tool_calls[].arguments`（JSON 字符串）转换成工具期望的**扁平参数表**。
///
/// 工具的注册签名是 `ToolFunc = unordered_map<string,string>` 且按**扁平键**取值
/// （如 `fs/read` 读 `args["path"]`，见 `pdk/fs_tools/src/pdk_entry.cpp`），
/// 而模型发来的是一个 **JSON 对象**（`{"path":"a.txt"}`）。
///
/// 历史 bug（2026-11-30 真实 LLM 验收发现）：这里曾把整个 JSON 串塞进 `args["input"]`
/// ⇒ `fs/read` / `fs/write` / `shell/exec` 等**所有按具体参数取值的工具**都拿不到参数
/// （`fs/list` 因为 path 可缺省才「看起来成功」）。mock 测试没抓到是因为 stub 工具忽略参数。
///
/// 语义：
///   - 合法 JSON **对象** ⇒ 逐键展平（字符串原样；数字/布尔用 dump；嵌套对象/数组用 dump）；
///   - 合法 JSON **非对象**（如裸字符串）⇒ 退化为 `input`（兼容早期单值约定）；
///   - **非法 JSON** ⇒ 返回 false + 可读原因（协议路径固定 Strict：让模型看到可诊断错误，
///     而不是让工具收到一个畸形参数后报出误导性的业务错误）。
inline bool apply_tool_arguments(const std::string& raw_arguments,
                                 std::unordered_map<std::string, std::string>& args,
                                 std::string& parse_error) {
  args.clear();
  parse_error.clear();
  if (raw_arguments.empty()) return true;   // 无参数（合法）

  nlohmann::json parsed = nlohmann::json::parse(raw_arguments, nullptr, /*allow_exceptions=*/false);
  if (parsed.is_discarded()) {
    parse_error = "tool arguments is not valid JSON: " + raw_arguments.substr(0, 200);
    return false;
  }
  if (parsed.is_object()) {
    for (const auto& [key, value] : parsed.items()) {
      args[key] = value.is_string() ? value.get<std::string>() : value.dump();
    }
    return true;
  }
  args["input"] = parsed.is_string() ? parsed.get<std::string>() : parsed.dump();
  return true;
}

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
/// @param protocol 协议标注（ADR-0091 §二.7.3）：在**收尾处统一打标**
///        （backend 返回后、截断前）⇒ 成功 / 失败 / 本地拒绝（hidden、审批拒绝、未注册）
///        **全覆盖**。`kUnset`（默认）⇒ 结果**不带** `protocol` 键（回路之外的 ToolResult）。
inline ToolExecutionBatch execute_tool_calls(
    IToolRegistry& registry, const std::vector<ToolCall>& calls,
    const std::string& session_id = "", IInteractionBus* bus = nullptr,
    const std::function<bool(const std::string&)>& is_model_hidden = {},
    const ToolApprovalGate& approval_gate = {},
    const ToolOutputLimit& output_limit = {},
    IToolExecutionBackend* backend = nullptr,
    ToolCallProtocol protocol = ToolCallProtocol::kUnset) {
  ToolExecutionBatch batch;
  batch.outcomes.reserve(calls.size());
  batch.tool_messages.reserve(calls.size());

  // 元数据快照：**每批次一次**（`list_metadata()` 按值返回整表 ⇒ 逐次调用扫描是 O(N·K) 深拷贝）。
  // 同时供两处消费：1.4b3 的 `kModelOnly` 审批判定、#43 的注解审计。
  // ⚠️ 必须持有**副本**：直接对 `list_metadata()` 的返回值取元素地址会悬垂（临时对象）。
  std::unordered_map<std::string, ToolMetadata> meta_by_name;
  for (const auto& [name, meta] : registry.list_metadata()) meta_by_name.emplace(name, meta);

  for (const auto& call : calls) {
    ToolExecutionOutcome outcome;
    outcome.call = call;

    // #38 链作用域：顶层调用开一条链（`<session>:<tool_call_id>`）；同线程的嵌套调用
    // （工具内部再调用工具 / 子引擎）**继承**父链 ID，不另起一条链。
    const std::string inherited_chain = agenticdsl::tool_chain::current_id();
    const std::string chain =
        inherited_chain.empty()
            ? (session_id.empty() ? call.id : session_id + ":" + call.id)
            : inherited_chain;
    agenticdsl::tool_chain::Scope chain_scope(chain);

    // 该工具的元数据（取自批次快照 ⇒ 指针生命周期覆盖整个循环；未知工具为 nullptr）
    const ToolMetadata* tool_meta = nullptr;
    if (const auto it = meta_by_name.find(call.name); it != meta_by_name.end()) {
      tool_meta = &it->second;
    }
    // 审批门控（1.4b3）：`kModelOnly` 工具执行前必须过审批；未注入 gate ⇒ 默认拒绝。
    // 判定顺序 hidden → 未注册 → 审批 ⇒ hidden 工具不暴露「它需要审批」这一信息。
    bool approval_denied = false;
    // 注入后端时，`kModelOnly` 的审批由后端的执行策略承担（同一份 gate 会被适配成 ApprovalCallback）
    // ⇒ 这里不再重复调用 gate（否则同一个工具会被问两次）。
    if (backend == nullptr && tool_meta != nullptr &&
        tool_meta->exposure == ToolExposure::kModelOnly) {
      approval_denied = !(approval_gate && approval_gate(call, *tool_meta));
    }

    const bool hidden = is_model_hidden && is_model_hidden(call.name);
    // 本地拒绝（hidden / 审批拒绝 / 未注册）的调用**不会**进入后端 ⇒ 事件必须由本回路发，
    // 否则「每条定论调用必有 end」（§五 V3/V9）在这些路径上失守。
    const bool local_reject = hidden || approval_denied || !registry.has_tool(call.name);
    // 单点发射（ADR-0091 §二.2.4）：注入后端且**交给后端执行**时由后端发 start/end，这里不发。
    const bool emit_here = (backend == nullptr) || local_reject;
    // #43：注解随 start 事件进审计 payload（未知工具则不带）
    if (emit_here) {
      detail::emit_tool_event(bus, "tool.execution.start", session_id, call.name,
                              true, 0, std::nullopt, tool_meta);
    }
    const auto started = std::chrono::steady_clock::now();

    if (local_reject) {
      outcome.result.ok = false;
      outcome.result.error_code =
          approval_denied ? ErrorCode::PermissionDenied : ErrorCode::ToolNotRegistered;
      outcome.result.meta = nlohmann::json{
          {"error_code", approval_denied ? "PermissionDenied" : "ToolNotRegistered"},
          {"error_message", approval_denied
                                ? "Tool '" + call.name + "' requires approval and was denied"
                                : "Tool '" + call.name + "' is not registered"}};
      outcome.result.data = nlohmann::json::object();
    } else if (backend != nullptr) {
      // 注入后端：校验 / 审批 / 审计 / 事件全部由它负责（ADR-0091 §二.2.3/§二.2.4）
      try {
        outcome.result = backend->execute(call, *tool_meta);
      } catch (const std::exception& e) {
        outcome.result.ok = false;
        outcome.result.error_code = ErrorCode::Unknown;
        outcome.result.meta = nlohmann::json{
            {"error_code", "Unknown"}, {"error_message", e.what()}};
        outcome.result.data = nlohmann::json::object();
      }
    } else {
      try {
        // 参数展平：模型给的是 JSON 对象，工具要的是扁平 string map（见 apply_tool_arguments）
        std::unordered_map<std::string, std::string> args;
        std::string arg_error;
        if (!agenticdsl::apply_tool_arguments(call.arguments, args, arg_error)) {
          // 协议路径固定 Strict（ADR-0091 §二.2.2/V2）：非法参数 ⇒ 可读错误回模型，不抛
          outcome.result.ok = false;
          outcome.result.error_code = ErrorCode::InvalidParams;
          outcome.result.meta = nlohmann::json{{"error_code", "InvalidParams"},
                                               {"error_message", arg_error}};
          outcome.result.data = nlohmann::json::object();
        } else {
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
          // Pi #37：工具可在返回 JSON 里用 `usage` / `details` 键自带用量与结构化附加信息
          // （回填给模型的 `data` 仍整体保留 —— 不改消息形状，provider 的 tool 消息只接受字符串）。
          if (json_result.is_object()) {
            if (json_result.contains("usage")) {
              outcome.result.usage = ToolUsage{};
              const auto& u = json_result["usage"];
              if (u.is_object()) {
                outcome.result.usage->tokens_in =
                    u.value("tokens_in", u.value("prompt_tokens", 0));
                outcome.result.usage->tokens_out =
                    u.value("tokens_out", u.value("completion_tokens", 0));
              }
            }
            if (json_result.contains("details")) {
              outcome.result.details = json_result["details"];
            }
          }
          outcome.result.data = std::move(json_result);
        }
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

    // ADR-0091 §二.7.3：协议标注在**收尾处统一打标**（backend 返回后、截断前）
    // ⇒ 成功 / 失败 / 本地拒绝（hidden / 审批拒绝 / 未注册）**全覆盖**。
    // ⚠️ 只给成功路径打标 = 违反本条（失败结果同样要能被归因到协议）。
    // ⚠️ 只打一次（收尾处）—— 避免重标覆盖（metis 命中的风险）。
    if (protocol != ToolCallProtocol::kUnset) {
      outcome.result.meta[kToolProtocolKey] = tool_call_protocol_value(protocol);
    }

    // Pi #38：链 ID 落到结果（顶层 = 新链；嵌套/子引擎调用 = 继承的父链 ID）。
    if (!outcome.result.chain_id.has_value()) outcome.result.chain_id = chain;

    // Pi #37 / #38：用量合并 —— 自身（工具自报）先计入当前帧，再把「自身 + 已合并的子调用」
    // 写回结果；Scope 析构时同一份用量再合并进父帧 ⇒ 嵌套调用的用量向父级累加。
    if (outcome.result.usage) {
      agenticdsl::tool_chain::add_usage(outcome.result.usage->tokens_in,
                                        outcome.result.usage->tokens_out);
    }
    const auto chain_usage = chain_scope.accumulated();
    if (!chain_usage.empty()) {
      outcome.result.usage = ToolUsage{chain_usage.tokens_in, chain_usage.tokens_out};
    }
    if (emit_here) {
      detail::emit_tool_event(bus, "tool.execution.end", session_id, call.name,
                              outcome.result.ok,
                              static_cast<std::uint64_t>(elapsed),
                              outcome.result.error_code);
    }

    // 回填消息：内容 = 结果 JSON（含错误），tool_call_id 原样带回（协议闭环）
    ChatMessage msg;
    msg.role = "tool";
    msg.tool_call_id = call.id;
    msg.tool_name = call.name;
    msg.content = nlohmann::json{{"ok", outcome.result.ok},
                                 {"data", outcome.result.data},
                                 {"meta", outcome.result.meta}}
                      .dump();

    // #39 / ADR-0091 §二.2.5：输出截断（50KB / 2000 行先到者；可配 + 可落盘）。
    // 截断的是**回填给模型的文本**（原始 data 仍完整留在 outcome.result.data，供调用方审计）。
    const auto trunc = agenticdsl::truncate_tool_output(
        msg.content, output_limit, batch.outcomes.size() + 1, call.name, session_id);
    if (trunc.truncated) {
      msg.content = trunc.text;
      // 结构化信息进 meta（模型看到的是标记行；调用方/审计看到的是字段）
      outcome.result.meta["truncated"] = true;
      outcome.result.meta["original_bytes"] = trunc.original_bytes;
      outcome.result.meta["original_lines"] = trunc.original_lines;
      outcome.result.meta["kept_bytes"] = trunc.kept_bytes;
      if (!trunc.dump_path.empty()) {
        outcome.result.meta["dump_path"] = trunc.dump_path;
      } else {
        outcome.result.meta["dump_skipped_reason"] = trunc.dump_skipped_reason;
      }
    }
    batch.tool_messages.push_back(std::move(msg));
    batch.outcomes.push_back(std::move(outcome));
  }

  return batch;
}

}  // namespace agenticdsl
