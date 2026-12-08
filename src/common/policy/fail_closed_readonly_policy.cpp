// src/common/policy/fail_closed_readonly_policy.cpp
// 功能描述：ADR-0092 §D6 的默认策略实现（逐格对应 D6 的 5 行判定表）。
// 作者：HydraForge（ADR-0092 组 B 实施）
// 最后修改日期：2026-12-08
#include "common/policy/fail_closed_readonly_policy.h"

#include <string>

namespace agenticdsl {
namespace {

/// `domain` 是否以 `mcp:` 开头（ADR-0092 D1 的 A5 来源判据）。
bool is_external_source(const ToolMetadata& meta) {
  constexpr const char* kMcpPrefix = "mcp:";
  const std::string& domain = meta.domain;
  return domain.rfind(kMcpPrefix, 0) == 0;
}

}  // namespace

bool is_internal_readonly(const ToolMetadata& meta) {
  // 逐个条件对应 D6 的 row 1 / row 2 / row 3 / row 4（row 5 是「其余 ⇒ 拒绝」）。
  if (is_external_source(meta)) return false;                    // row 1
  if (meta.approval.force_approval_always) return false;         // row 2
  if (meta.exposure == ToolExposure::kModelOnly) return false;   // row 3
  // row 5 的显式成员：kHidden 不得放行（ADR-0092 §后果 8 —— stream 分支缺 kHidden 闸口，
  // 本策略不替它兜底）。
  if (meta.exposure == ToolExposure::kHidden) return false;
  return meta.category == ToolCategory::ReadOnly;                // row 4
}

bool FailClosedReadonlyPolicy::requires_approval(const ToolMetadata& meta,
                                                 const ToolCallContext& /*ctx*/) const {
  // 放行格的补集 ⇒ 需审批；而本策略的 request_approval 恒拒绝 ⇒ 需审批的都被拒。
  return !is_internal_readonly(meta);
}

bool FailClosedReadonlyPolicy::can_skip(const ToolMetadata& meta,
                                        const ToolCallContext& /*ctx*/) const {
  return is_internal_readonly(meta);
}

}  // namespace agenticdsl
