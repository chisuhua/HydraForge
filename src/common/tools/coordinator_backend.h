// src/common/tools/coordinator_backend.h
// `ToolCoordinator` 作为工具执行后端的适配器（#34 / ADR-0091 §二.2.3 + §二.2.4）。
//
// 职责：
//   1. 把协议层的 `(ToolCall, ToolMetadata)` 映射成 `ToolCoordinator::execute(meta, ctx, args)`；
//   2. 负责**参数展平**（协议 JSON 对象 → 工具期望的扁平 string map）；
//   3. **单点发射**：注入本后端时，`tool.execution.*` 由 Coordinator 发，执行回路不发；
//   4. 把 `kModelOnly` 的审批接回 harness 的 `ToolApprovalGate`（未注入 ⇒ 默认拒绝，1.4b3 语义不变）。
#pragma once

#include <memory>
#include <string>

#include "agenticdsl/contract/iinteraction_bus.h"
#include "agenticdsl/contract/tool_approval.h"   // ToolApprovalGate
#include "common/policy/execution_policy.h"
#include "agenticdsl/policy/iexecution_policy.h"
#include "agenticdsl/tools/tool_execution_backend.h"
#include "common/tools/tool_coordinator.h"

namespace agenticdsl {

class CoordinatorBackend : public IToolExecutionBackend {
 public:
  /// @param registry      工具注册表（Coordinator 直接调用它）
  /// @param policy        内层执行策略（AgentMode / Plan / Yolo…）
  /// @param gate          `kModelOnly` 的审批门（**空 ⇒ 默认拒绝**，1.4b3 语义）
  /// @param bus           事件总线（Coordinator 用它发 `tool.execution.*` / `tool.audit.*`）
  /// @param session_id    会话 id（写进事件 payload 与审计 meta）
  /// @param caller_layer  调用方层级（默认 workflow：harness 在 L4 编排层执行工具）
  /// @param host_callback **非** `kModelOnly` 工具的审批回调（默认放行 = 与接线前行为一致；
  ///                      宿主想收紧就传自己的实现）
  CoordinatorBackend(IToolRegistry& registry, std::shared_ptr<IExecutionPolicy> policy,
                     ToolApprovalGate gate, std::shared_ptr<IInteractionBus> bus,
                     std::string session_id, std::string caller_layer = "workflow",
                     ApprovalCallback host_callback = {});

  ToolResult execute(const ToolCall& call, const ToolMetadata& meta) override;

  /// ADR-0069 §8.1：把宿主拥有的 hook registry 透传给内部自构的 `coordinator_`。
  ///
  /// 为什么必须有这个入口：`coordinator_` 是本类内部构造的，外部不可达（见下）。
  /// 不注入 ⇒ chat 主路径永远没有 hook（治理倒置）。
  void set_hook_registry(IToolHookRegistry* registry);

 private:
  IToolRegistry& registry_;
  ToolApprovalGate gate_;
  std::shared_ptr<IInteractionBus> bus_;
  std::string session_id_;
  std::string caller_layer_;
  ApprovalCallback host_callback_;
  ToolCoordinator coordinator_;
  /// 执行期间指向「当前这次调用」—— `ApprovalCallback` 只收到 `ApprovalRequest`（含 meta，
  /// 但没有 ToolCall 的 id/args），而 `ToolApprovalGate` 需要完整 ToolCall ⇒ 用这个暂存。
  /// 安全性：执行回路按调用顺序**串行**执行（ADR-0091 §二.3「先串行」）⇒ 同一时刻只有一次调用。
  const ToolCall* current_call_ = nullptr;
};

}  // namespace agenticdsl
