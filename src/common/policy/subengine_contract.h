// src/common/policy/subengine_contract.h
// 功能描述：子引擎安全契约 —— 工具面（第一轴）+ 审批面（第二轴）+ 审计 sink + 来源标识
// 设计依据：ADR-0097 D1（两轴分开）/ D2（生成图不自签）/ D3（默认安全 · 无逃生口 · 无 bus
//   仍需审计）/ D4（宿主工具转发默认关闭）/ D5（范围与回滚）；ADR-0092 D1（审批判据归属）
//
// ⚠️ **发布面约束**：本头是**内部**头（不进 PDK_HEADER_DEPS / PDK_CONTRACT_DEPS /
//   PDK_EXTRA_PUBLIC_HEADERS）⇒ 发布面零变更，`tests/test_sync_pdk_contract.sh` 无需改。
//   契约类型的注入入口在 `DSLEngine::apply_subengine_contract()`（`src/core/engine.h`，同样非发布面）。
//
// ⚠️ **禁 TLS / 全局作权威**（ADR-0096 D5 已否决 TLS 权威路径）：契约**显式**随子引擎创建传入。
// ⚠️ **禁把 ILLMProvider* / 预算字段塞进本契约**（那是 ADR-0096 / E1 / E2 的域）。
//
// 作者：HydraForge Solo Dev（build agent，E3 = loop-subengine-policy-audit）
// 最后修改日期：2026-12-24
#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "agenticdsl/policy/approval_types.h"   // ApprovalCallback / ApprovalRequest
#include "agenticdsl/policy/iexecution_policy.h"  // IExecutionPolicy

namespace agenticdsl {

/// 工具面（ADR-0097 D1 轴 1）—— child 可看到 / 可调用哪些工具
///
/// - `isolated`：**本轮唯一可用** = 仅子引擎显式注册的本地工具（ADR-0097 D1「当前默认」）
/// - `restricted` / `inherit`：本轮**存在但一律确定性拒绝**（固定错误码 `InvalidParams`），
///   **不得**静默回落 `isolated`（静默回落 = 假安全）。
enum class ToolFaceMode {
  isolated,
  restricted,
  inherit,
};

/// 审批面（ADR-0097 D1 轴 2）—— 是否继承父审批策略与交互 transport
///
/// 审批面**不能**用工具面三态代替（ADR-0097 D1 选项 B 已否决）。
enum class SubEngineApprovalMode {
  /// 继承父 `IExecutionPolicy`（父策略缺失 ⇒ fail-closed）
  inherit_parent_policy,
  /// 不继承父策略：需要审批的调用一律 fail-closed（本轮 `loop_agent` 的默认：拿不到父策略）
  deny_without_parent_policy,
};

/// 子引擎来源标识（审计记录 `caller_source` 的来源；**禁**从线程名 / TLS 猜）
struct SubEngineOrigin {
  /// 父工具名（`loop/meta_loop` / `loop/run` / `loop/execute_plan`）
  std::string parent_tool;
  /// 子引擎种类（如 `meta_loop` / `run` / `execute_plan`）
  std::string subengine_kind;
  /// 关联的 run scope 标识（可空；用于与 run 级事件对齐）
  std::string run_scope_id;
  /// ADR-0099 D5：嵌套深度（宿主 = 0；每创建一层 +1；契约注入时写入）
  int depth = 0;
  /// ADR-0099 D6：完整传播链（`loop/run:run#1 -> loop/execute_plan:execute_plan#2`；
  /// 契约注入时写入；空 ⇒ 旧 `parent_tool:subengine_kind` 形态）
  std::string chain;
};

/// 子引擎审计记录（ADR-0097 D3：可断言字段至少含 调用方/来源、工具名、策略结果、trace_id、tool_call_id）
struct SubEngineAuditRecord {
  /// 调用方 / 来源（`parent_tool` + `subengine_kind`）
  std::string caller_source;
  /// 实际工具名
  std::string tool;
  /// 策略结果（`DenialReason` 文本或 `executed`）
  std::string policy_result;
  /// trace id；不可得 ⇒ `unavailable`（**不得**伪造）
  std::string trace_id;
  /// tool_call_id / request id；不可得 ⇒ `unavailable`（**不得**伪造）
  std::string tool_call_id;
};

/// 审计 sink（ADR-0097 D3：「无 bus 不等于免审计」；bus 只是 sink 的一种适配器）
///
/// `record()` 返回 false ⇒ **写失败** ⇒ 调用方 MUST fail-closed（危险操作拒绝执行）。
class IAuditSink {
 public:
  virtual ~IAuditSink() = default;
  virtual bool record(const SubEngineAuditRecord& record) = 0;
};

/// 子引擎契约（ADR-0097 D1/D3/D4 的载体；**显式**注入，禁 TLS / 全局）
struct SubEngineContract {
  /// 工具面；默认 `isolated`
  ToolFaceMode tool_face = ToolFaceMode::isolated;
  /// 审批面；默认 `deny_without_parent_policy`（无父策略即 fail-closed）
  SubEngineApprovalMode approval_mode = SubEngineApprovalMode::deny_without_parent_policy;
  /// 父策略（非拥有；`inherit_parent_policy` 且非空时才使用）
  std::shared_ptr<IExecutionPolicy> policy;
  /// 可答复 transport（审批回调）；**空 ⇒ 不可答复 ⇒ 需审批调用 fail-closed**
  ApprovalCallback transport;
  /// 审计 sink；**缺 sink ⇒ 子引擎不创建**（固定错误码，杜绝「静默丢弃审计」）
  std::shared_ptr<IAuditSink> audit_sink;
  /// 来源标识
  SubEngineOrigin origin;
  /// 审批回调超时（ms）
  int approval_timeout_ms = 300000;
  /// ADR-0099 D7：父侧绝对截止时间（可选；`apply_subengine_contract` 取
  /// `min(parent_deadline, now + approval_timeout_ms)` 作为本层 deadline）。
  std::optional<std::chrono::steady_clock::time_point> approval_deadline;
  /// 工具面白名单（可选；空 = 全部已注册工具可见）。
  /// 非空且工具已注册但不在集合内 ⇒ 按 `denied_by_tool_face` 拒绝（ADR-0097 D1 isolated 子集语义）。
  std::unordered_set<std::string> allowed_tools;
};

/// 内存审计 sink（进程内记录器；父侧持有 ⇒ 事后可断言 ADR-0097 D3 的 5 项字段）
///
/// 线程安全：并发子调用可能同时写（ADR-0097 V3「并行审批无死锁」）⇒ 内部互斥。
class InMemoryAuditSink : public IAuditSink {
 public:
  bool record(const SubEngineAuditRecord& record) override {
    std::lock_guard<std::mutex> lock(mutex_);
    records_.push_back(record);
    return true;
  }

  std::vector<SubEngineAuditRecord> records() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return records_;
  }

  std::size_t count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return records_.size();
  }

  void clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    records_.clear();
  }

 private:
  mutable std::mutex mutex_;
  std::vector<SubEngineAuditRecord> records_;
};

/// 运行时上下文（契约注入后的**运行期**载体；沿调用链透传给执行层）
///
/// - `audit_sink`：**共享所有权**（创建方与引擎各持一份 ⇒ 生命周期安全；引擎不延长也无须延长）
/// - `has_policy` / `has_transport`：供执行层区分拒绝原因
///   （`no_policy` vs `no_transport` vs `denied_by_approval` —— ADR-0097 V3 的可归因要求）
struct SubEngineRuntimeContext {
  ToolFaceMode tool_face = ToolFaceMode::isolated;
  SubEngineApprovalMode approval_mode = SubEngineApprovalMode::deny_without_parent_policy;
  SubEngineOrigin origin;
  std::shared_ptr<IAuditSink> audit_sink;
  bool has_policy = false;
  bool has_transport = false;
  std::unordered_set<std::string> allowed_tools;
  // ADR-0099 D2/D3：注入契约时记录的父审批传播载荷（子 `NodeExecutor` 据此填
  // `ToolCallContext.parent_approval` 沿嵌套链复制）。
  std::shared_ptr<IExecutionPolicy> propagation_policy;  // == contract.policy（仅显式注入时非空）
  ApprovalCallback propagation_transport;                // == contract.transport（完整保真）
  bool policy_explicit = false;   // 策略轴 provenance（contract.policy 非空）
  bool transport_explicit = false;  // transport 轴 provenance（contract.transport 非空）
  std::optional<std::chrono::steady_clock::time_point> approval_deadline;  // D7
};

/// 契约自检（注入前一次性校验；失败 ⇒ 拒绝创建子引擎，**不得**带病创建）
///
/// - 缺审计 sink ⇒ `missing_audit_sink`（无 sink 即无审计通道 ⇒ fail-closed）
/// - `approval_mode = inherit_parent_policy` 但 `policy` 为空 ⇒ `no_policy`
/// - 工具面非 `isolated` **不在此处拒绝**：契约仍被接受并记录 tool_face，调用时
///   按 `tool_face_not_enabled` 确定性拒绝并落审计（ADR-0097 V1 T9–T11；不得静默回落）。
///
/// @param out_reason 失败原因（成功时不改）
inline bool validate_subengine_contract(const SubEngineContract& contract,
                                         std::string* out_reason) {
  if (!contract.audit_sink) {
    if (out_reason) *out_reason = "missing_audit_sink";
    return false;
  }
  if (contract.approval_mode == SubEngineApprovalMode::inherit_parent_policy &&
      !contract.policy) {
    if (out_reason) *out_reason = "no_policy";
    return false;
  }
  return true;
}

}  // namespace agenticdsl
