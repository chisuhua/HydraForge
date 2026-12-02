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
#include <mutex>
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

  /// 审批回调的**串行化**锁（ADR-0091 §二.7.2 条款 1）。
  ///
  /// 为什么必须递归：嵌套调用在**同线程**（`tool_chain.h` 的 thread-local 前提），
  /// 且 `ToolCoordinatorNestingGuard` 允许 depth ≤ 2 ⇒ 「A 需审批 → A 内部触发 B 也需审批」
  /// 会在同一线程重入本回调；普通 `std::mutex` 在那里**自死锁**。
  ///
  /// 覆盖范围：`gate_` 与 `host_callback_` **两条**分支（都在同一把锁下）。
  /// 效果：并行批次里两个 worker 同时要审批时，提示/回调被**串行**给出（不会两个弹窗打架）。
  /// 条款 2（超时不含等锁时间）由回调内 `created_at` 刷新实现，见 cpp。
  mutable std::recursive_mutex approval_mutex_;
};

/// 当前线程正在执行的那次调用（ADR-0091 §二.7.2 条款：**namespace 作用域 thread_local**）。
///
/// 替代了原先是数据成员的 `current_call_` —— 并行后同一实例会被多个 worker 同时使用，
/// 成员指针必然被覆写（race）。**不得**写成「`thread_local` 修饰非静态数据成员」（非法 C++），
/// 也**不得**退化成普通 `static`（跨线程共享 ⇒ race 原样回来）。
///
/// 语义：执行期间指向本次调用；离开 `execute` 时由 RAII **恢复**进入前的值
/// （不是置 `nullptr` —— 嵌套返回后外层仍需看到自己的调用）。
const ToolCall* current_thread_tool_call();

}  // namespace agenticdsl
