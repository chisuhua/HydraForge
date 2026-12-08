// src/common/policy/fail_closed_readonly_policy.h
// 功能描述：**无策略路径**的默认审批策略（ADR-0092 §D6 的落地形态）。
//
// 为什么需要它（ADR-0092 D6）：`node_executor.cpp` 的「无 coordinator / 无 approval_handler」
// 分支此前**连判定都不发生**（直接 `call_tool`）。D6 把这一格定义为 5 行闭合判定，并要求
// 「本表 MUST 以实现为**默认 `IExecutionPolicy`（fail-closed）或与之逐格等价**的形式落地，
// MUST NOT 在 `node_executor` 里另写一套审批分支」⇒ 这里是那份默认策略。
//
// 判定（与 D6 表逐格对应，自上而下取首个命中，无命中即拒绝）：
//   row 1 `domain` 前缀 `mcp:`        ⇒ 拒绝
//   row 2 `force_approval_always`     ⇒ 拒绝
//   row 3 `exposure == kModelOnly`    ⇒ 拒绝
//   row 4 `category == ReadOnly` 且非 1/2/3 ⇒ 放行
//   row 5 其余（WriteFile / StateModify / Execute / Network / 未知 category / kHidden）⇒ 拒绝
//
// 与有策略路径的关系：row 4 与 Agent 档的 `AgentModePolicy::can_skip`
// （`ReadOnly && !force_approval_always`）**同宽**，另多两道收紧（非 `mcp:`、非 `kModelOnly`）
// ⇒ 不会「无策略更宽松」。⚠️ plan 档不适用：无策略路径没有 mode 输入，不承载
// `PlanModePolicy::should_execute` 的否决（D6 已把这一点写成已知代价）。
//
// 作者：HydraForge（ADR-0092 组 B 实施）
// 最后修改日期：2026-12-08
#pragma once

#include "agenticdsl/policy/iexecution_policy.h"

namespace agenticdsl {

class FailClosedReadonlyPolicy : public IExecutionPolicy {
 public:
  bool requires_approval(const ToolMetadata& meta, const ToolCallContext& ctx) const override;

  /// 无 mode 输入 ⇒ 不承载 plan 档的 `should_execute` 否决（D6 已知代价）。
  bool should_execute(const ToolMetadata& /*meta*/,
                      const ToolCallContext& /*ctx*/) const override {
    return true;
  }

  /// 只有 D6 row 4 的放行格返回 true。
  bool can_skip(const ToolMetadata& meta, const ToolCallContext& ctx) const override;

  /// 与其余三个策略一致：返回常量 `Workflow`。
  /// ⚠️ **不**读 `meta.min_layer`（review 后改）：`ToolMetadata::min_layer` 无默认初始化
  /// （`execution_policy.h:91`）⇒ 读它是读未定义值，而 `get_layer` 在 ADR-0031 §8 里 defer、
  /// 今天无生产消费者 ⇒ 取常量最安全（与 agent/plan/yolo 三个策略同形）。
  LayerProfile get_layer(const ToolMetadata& /*meta*/) const override {
    return LayerProfile::Workflow;
  }

  /// 恒拒绝：本策略代表「没有审批人」的场景。
  ///
  /// ⚠️ **真实保证边界（review 后订正）**：`ApprovalHandler::process_request` **不调用**
  /// 本方法（`approval_handler.cpp:57-75` 直接调用它自己的 `callback_`）⇒ 「恒拒绝」只在
  /// **两处同时成立**时生效：① 调用方传的 callback 为空（`node_executor.cpp` 就是这么做的），
  /// ② `ApprovalHandler` 的 `!callback_` 防御返回 false（`approval_handler.cpp:57-59`）。
  /// ⇒ 若有人把本策略配上**非空 callback**，需要审批的工具会被那个 callback 决定，
  /// **不受本方法约束**。复用本类时 MUST 保证 callback 为空。
  bool request_approval(const ToolMetadata& /*meta*/, const ToolCallContext& /*ctx*/,
                        const ToolPreview& /*preview*/,
                        ApprovalCallback /*callback*/) const override {
    return false;
  }
};

/// D6 row 4 的判据（**单一真源** —— `can_skip` 与 `requires_approval` 都由它派生）。
///
/// 条件：`category == ReadOnly` **且** `!force_approval_always` **且** `domain` 非 `mcp:` 前缀
/// **且** `exposure != kModelOnly`。
///
/// ⚠️ `kHidden` **不在**放行集合内（落 row 5）—— ADR-0092 §后果 8 登记了
/// `node_executor.cpp` stream 分支缺 `kHidden` 闸口的既有缺陷，本策略不能替它兜底。
bool is_internal_readonly(const ToolMetadata& meta);

}  // namespace agenticdsl
