// tests/test_fail_closed_readonly_policy.cpp
// 功能描述：ADR-0092 D6 的默认策略守卫（无策略路径的闭合判定）。
//
// 为什么需要这条守卫：`node_executor.cpp` 的「无 coordinator / 无 approval_handler」分支
// 此前**连判定都不发生**（直接 call_tool）。D6 把这一格定义为 5 行闭合判定，并要求
// 「落地为默认 IExecutionPolicy 或逐格等价」⇒ 本文件把 5 行逐格钉住。
//
// ⚠️ 与有策略路径的关系：row 4（ReadOnly 放行）与 Agent 档的 `can_skip` **同宽**
// （`approval_handler.cpp` 先判 `can_skip`，`agent_mode_policy.cpp` 的
// `can_skip = ReadOnly && !force`）⇒ 不是「无策略更宽松」。
#include "catch_amalgamated.hpp"

#include "common/policy/fail_closed_readonly_policy.h"

#include <string>

namespace {

agenticdsl::ToolMetadata make_meta(agenticdsl::ToolCategory category,
                                   bool force_approval_always = false,
                                   const std::string& domain = "builtin",
                                   agenticdsl::ToolExposure exposure =
                                       agenticdsl::ToolExposure::kDirect) {
  agenticdsl::ToolMetadata meta;
  meta.name = "probe/tool";
  meta.description = "probe";
  meta.domain = domain;
  meta.category = category;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.approval.force_approval_always = force_approval_always;
  meta.exposure = exposure;
  return meta;
}

/// D6 的「放行」= should_execute && (can_skip || !requires_approval）。
/// 这是与 ApprovalHandler 判定顺序（should_execute → can_skip → requires_approval）同构的判据。
bool d6_allows(const agenticdsl::FailClosedReadonlyPolicy& policy,
               const agenticdsl::ToolMetadata& meta) {
  agenticdsl::ToolCallContext ctx;
  if (!policy.should_execute(meta, ctx)) return false;
  if (policy.can_skip(meta, ctx)) return true;
  if (!policy.requires_approval(meta, ctx)) return true;
  // 需要审批 ⇒ 无审批人 ⇒ fail-closed（callback 永不被调用 ⇒ 拒绝）
  return false;
}

}  // namespace

TEST_CASE("D6 row 4: internal read-only tool is allowed", "[policy][adr-0092][d6]") {
  const agenticdsl::FailClosedReadonlyPolicy policy;
  const auto meta = make_meta(agenticdsl::ToolCategory::ReadOnly);
  CHECK(policy.can_skip(meta, agenticdsl::ToolCallContext{}));
  CHECK_FALSE(policy.requires_approval(meta, agenticdsl::ToolCallContext{}));
  CHECK(d6_allows(policy, meta));
}

TEST_CASE("D6 row 1: mcp: source is denied even if read-only", "[policy][adr-0092][d6]") {
  const agenticdsl::FailClosedReadonlyPolicy policy;
  const auto meta = make_meta(agenticdsl::ToolCategory::ReadOnly,
                              /*force=*/false, /*domain=*/"mcp:some-server");
  CHECK_FALSE(policy.can_skip(meta, agenticdsl::ToolCallContext{}));
  CHECK(policy.requires_approval(meta, agenticdsl::ToolCallContext{}));
  CHECK_FALSE(d6_allows(policy, meta));
}

TEST_CASE("D6 row 2: force_approval_always is denied", "[policy][adr-0092][d6]") {
  const agenticdsl::FailClosedReadonlyPolicy policy;
  const auto meta = make_meta(agenticdsl::ToolCategory::ReadOnly, /*force=*/true);
  CHECK_FALSE(policy.can_skip(meta, agenticdsl::ToolCallContext{}));
  CHECK_FALSE(d6_allows(policy, meta));
}

TEST_CASE("D6 row 3: kModelOnly is denied even if read-only", "[policy][adr-0092][d6]") {
  const agenticdsl::FailClosedReadonlyPolicy policy;
  const auto meta = make_meta(agenticdsl::ToolCategory::ReadOnly, /*force=*/false,
                              /*domain=*/"builtin", agenticdsl::ToolExposure::kModelOnly);
  CHECK_FALSE(policy.can_skip(meta, agenticdsl::ToolCallContext{}));
  CHECK_FALSE(d6_allows(policy, meta));
}

TEST_CASE("D6 row 5: write/state/execute/kHidden are denied", "[policy][adr-0092][d6]") {
  const agenticdsl::FailClosedReadonlyPolicy policy;
  for (const auto category : {agenticdsl::ToolCategory::WriteFile,
                              agenticdsl::ToolCategory::Execute,
                              agenticdsl::ToolCategory::Network,
                              agenticdsl::ToolCategory::StateModify}) {
    INFO("category=" << static_cast<int>(category));
    CHECK_FALSE(d6_allows(policy, make_meta(category)));
  }
  // kHidden 归 row 5（ADR-0092 §后果 8：stream 分支缺 kHidden 闸口 ⇒ 不得在此放行）
  CHECK_FALSE(d6_allows(policy, make_meta(agenticdsl::ToolCategory::ReadOnly,
                                          /*force=*/false, "builtin",
                                          agenticdsl::ToolExposure::kHidden)));
}

TEST_CASE("D6: uninitialized category falls into the deny bucket", "[policy][adr-0092][d6]") {
  // ToolMetadata::category 的 fail-safe 默认（ADR-0092 D6 的 MUST）—— 默认不是 ReadOnly
  const agenticdsl::ToolMetadata unset{};
  CHECK(unset.category != agenticdsl::ToolCategory::ReadOnly);
  const agenticdsl::FailClosedReadonlyPolicy policy;
  CHECK_FALSE(d6_allows(policy, unset));
}

TEST_CASE("D6: request_approval is fail-closed regardless of callback",
          "[policy][adr-0092][d6]") {
  const agenticdsl::FailClosedReadonlyPolicy policy;
  const auto meta = make_meta(agenticdsl::ToolCategory::WriteFile);
  agenticdsl::ToolPreview preview;
  // 有 callback 也拒绝：本策略代表「没有审批人」的场景，不能把「有人愿意 auto-approve」
  // 当成授权（否则无策略路径会变成最宽松的那条）。
  CHECK_FALSE(policy.request_approval(
      meta, agenticdsl::ToolCallContext{}, preview,
      [](const agenticdsl::ApprovalRequest&, int) { return true; }));
  CHECK_FALSE(policy.request_approval(meta, agenticdsl::ToolCallContext{}, preview, nullptr));
}
