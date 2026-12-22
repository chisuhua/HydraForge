// include/agenticdsl/tools/tool_execution_backend.h
// 工具执行的**可替换后端**（#34 接线点）。
//
// 背景（ADR-0091 §二.2.3 / §二.2.4）：
//   - 校验执行点 = `ToolCoordinator` 的 4 步 pipeline（SchemaValidate → Coercion → RequiredField →
//     BusinessRules，ADR-0073 D3）；
//   - 事件单点发射：`ToolCoordinator` 被接进主路径后**由它发** `tool.execution.*`，执行回路不再发。
//
// 为什么要有这层接口：`tool_call_executor.h` 是**公开头**，而 `ToolCoordinator` 在 `src/common/tools/`
// （内部）。公开头不能反向依赖内部实现（ADR-0019 的跨模块 include 约束）⇒ 用这个窄接口隔开，
// 具体实现（`src/common/tools/coordinator_backend.{h,cpp}`）由宿主注入。
#pragma once

#include "agenticdsl/contract/llm_protocol.h"        // ToolCall
#include "common/policy/execution_policy.h"        // ToolMetadata
#include "core/types/tool_result.h"                 // ToolResult

namespace agenticdsl {

/// 一次工具调用的执行后端。
///
/// 契约：
///   - 实现方**负责发** `tool.execution.start/end`（单点发射；执行回路在注入后端时不再发）；
///   - 实现方**负责**参数校验与拒绝（校验失败成 `ToolResult{ok=false, error_code=InvalidParams}`
///     并让模型看到可读原因，**不抛**）；
///   - 返回的 `ToolResult` 由执行回路原样作为 `outcome.result`（含 `error_code` / `meta` / `data`）。
class IToolExecutionBackend {
 public:
  virtual ~IToolExecutionBackend() = default;

  virtual ToolResult execute(const ToolCall& call, const ToolMetadata& meta) = 0;

  /// ADR-0096 D2：带 run scope 的执行入口。
  /// 默认实现委托旧的 execute(call, meta) ⇒ **既有实现零改动**（additive）。
  /// scope 为 nullptr ⇒ 与旧路径逐字节等价。
  virtual ToolResult execute(const ToolCall& call, const ToolMetadata& meta,
                             const ToolCallContext* scope) {
    (void)scope;
    return execute(call, meta);
  }
};

}  // namespace agenticdsl
