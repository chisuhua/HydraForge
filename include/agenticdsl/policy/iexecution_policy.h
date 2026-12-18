// agenticdsl/policy/iexecution_policy.h
// 功能描述：执行策略抽象接口 (Oracle 5-method 版, C3 ship)
// 设计依据：ADR-0031 §决策 1 (Oracle 推荐, 2026-06-26)
// Oracle session: ses_0faa4dabeffeHGFoLdXE7AqwH7
// 取代 8-method stub (should_auto_execute / should_show_plan / 等移入 ModeConfig)
// 配套值类型 (ToolMetadata / ToolCallContext / ToolCategory / LayerProfile)
// 规范定义位于 src/common/policy/execution_policy.h, 本头文件通过 #include 引入。
// 作者：AgenticDSL Pre-Phase / Sprint 13
// 最后修改日期：2026-06-26
#pragma once

#include <string>

#include "approval_types.h"
#include "common/policy/execution_policy.h"  // value types: ToolMetadata, ToolCallContext, ToolCategory, LayerProfile

namespace agenticdsl {

/**
 * @brief 执行策略抽象接口 — Oracle 5-method 版 (C3 ship)
 *
 * 设计依据：ADR-0031 §决策 1 (Oracle 推荐, 2026-06-26)
 * 取代 8-method stub (should_auto_execute / should_show_plan / 等移入 ModeConfig)
 */
class IExecutionPolicy {
 public:
  virtual ~IExecutionPolicy() = default;

  // ===== 3 per-call 决策 (核心，ApprovalHandler 实际消费的三个) =====
  //
  // ⚠️ `ApprovalHandler::process_request` 的调用顺序是
  //   `should_execute` → `can_skip` → `requires_approval` → callback
  // 它**不调用** `request_approval` / `get_layer`（见下）。

  /// @brief 此工具调用是否需要用户审批？
  virtual bool requires_approval(const ToolMetadata& meta,
                                 const ToolCallContext& ctx) const = 0;

  /// @brief 是否应执行 (Plan 模式返回 false 让用户确认)
  virtual bool should_execute(const ToolMetadata& meta,
                              const ToolCallContext& ctx) const = 0;

  /// @brief 是否可跳过 (ReadOnly 工具可跳过审批直接执行)
  virtual bool can_skip(const ToolMetadata& meta,
                        const ToolCallContext& ctx) const = 0;

  // ===== 2 兼容保留 (deprecated，生产路径无调用点) =====

  /// @brief 工具所属的 Layer Profile
  ///
  /// @deprecated 生产路径无调用点（ADR-0031 §8 已 defer）；保留仅作兼容。
  /// 默认实现返回 `LayerProfile::Workflow` ⇒ 新策略无需覆盖。需要时仍可 override。
  virtual LayerProfile get_layer(const ToolMetadata& meta) const {
    (void)meta;
    return LayerProfile::Workflow;
  }

  /// @brief 同步请求用户审批 (callback 由 executor 层注入, transport 可插拔)
  /// @return true=approved, false=denied (含 timeout)
  ///
  /// @deprecated `ApprovalHandler::process_request` 不调用本方法（它走前三步判定后
  /// 直接调用自己的 callback）⇒ 生产路径无调用点。默认实现恒拒绝（fail-closed）⇒
  /// 新策略无需覆盖，也不必为死代码写实现。
  virtual bool request_approval(const ToolMetadata& meta,
                                const ToolCallContext& ctx,
                                const ToolPreview& preview,
                                ApprovalCallback callback) const {
    (void)meta;
    (void)ctx;
    (void)preview;
    (void)callback;
    return false;
  }
};

}  // namespace agenticdsl