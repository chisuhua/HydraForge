// include/agenticdsl/contract/tool_approval.h
// 工具审批契约（1.4b3）—— 本地执行回路（未注入 `set_tool_backend`）的审批门控签名。
//
// 语义：
//   - 返回 true  = 放行（工具按正常路径执行）；
//   - 返回 false = 拒绝（结果 `ok=false` + `ErrorCode::PermissionDenied`，`tool.execution.end` 照发）；
//   - **未注入（空 function）⇒ 默认拒绝** —— 安全默认：没有审批人就不该执行「需审批」的工具。
//
// ⚠️ 调用面：仅在**未注入 tool backend** 时由本地执行回路调用（该回路只对
// `ToolExposure::kModelOnly` 的工具调用它）。注入 backend 后审批归 backend 的审批链
// （`CoordinatorBackend` 构造时传入的 gate 作为 `host_callback` 缺席时的兜底）。
// 审批判据与 `ToolExposure` 无关（ADR-0092 §D2 解耦）。
//
// 为什么在 contract 层：`ChatSession::set_approval_gate` 是 PDK 公开 API，其参数类型必须
// 对 PDK 可见（ADR-0021 §3.5：PDK 公开头只允许依赖 `agenticdsl/contract/*.h`）。
// `ToolCall` 来自 `llm_protocol.h`，`ToolMetadata` 来自 `common/policy/execution_policy.h`
// （与 `contract/tool_exposure_policy.h` 同一依赖形态）。
//
// 设计依据：ADR-0091 §二.2.4（单点发射纪律 ⇒ 不把 ToolCoordinator 接进 harness）；
//          ADR-0031（工具执行策略 / 审批语义）。
#pragma once

#include "agenticdsl/contract/llm_protocol.h"      // ToolCall
#include "common/policy/execution_policy.h"       // ToolMetadata

#include <functional>

namespace agenticdsl {

/// 审批门控：`ToolCall` 是模型请求的调用本身（含参数），`ToolMetadata` 是该工具声明的元数据。
using ToolApprovalGate = std::function<bool(const ToolCall&, const ToolMetadata&)>;

}  // namespace agenticdsl
