// src/common/policy/approval_handler.cpp
// 功能描述：ApprovalHandler 实现
// 作者：AgenticDSL Phase3 / Sprint 13 C3 ship
// 最后修改日期：2026-07-31
#include "common/policy/approval_handler.h"

#include <atomic>
#include <chrono>
#include <string>

namespace agenticdsl {

namespace {

// request_id 生成器 (简单自增, 测试可 mock)
std::atomic<std::uint64_t> request_counter{0};

std::string generate_request_id(const std::string& prefix) {
  auto now = std::chrono::steady_clock::now().time_since_epoch().count();
  return prefix + "-" + std::to_string(now) + "-" +
         std::to_string(request_counter++);
}

}  // namespace

ApprovalHandler::ApprovalHandler(
    std::shared_ptr<IExecutionPolicy> policy,
    ApprovalCallback callback,
    int default_timeout_ms)
    : policy_(std::move(policy)),
      callback_(std::move(callback)),
      default_timeout_ms_(default_timeout_ms) {}

ApprovalOutcome ApprovalHandler::process_request(const ToolMetadata& meta,
                                                 const ToolCallContext& ctx,
                                                 const ToolPreview& preview) {
  if (!policy_) {
    return ApprovalOutcome::denied_by_policy;  // 防御: 无 policy 拒绝
  }

  // Step 1: 检查 should_execute (Plan 模式可能 false)
  if (!policy_->should_execute(meta, ctx)) {
    return ApprovalOutcome::denied_by_policy;  // Plan 模式不自动执行
  }

  // Step 2: 检查 can_skip (ReadOnly 工具可跳过审批)
  if (policy_->can_skip(meta, ctx)) {
    return ApprovalOutcome::approved;  // 跳过审批直接放行
  }

  // Step 3: 检查 requires_approval
  if (!policy_->requires_approval(meta, ctx)) {
    return ApprovalOutcome::approved;  // 不需要审批直接放行
  }

  // Step 4: 需要审批, 构造 ApprovalRequest + 调用 callback
  // ⚠ ADR-0098 D2：**无 callback ⇒ no_transport**（与「callback 明确拒绝」区分开；
  //   执行器据此归因，不猜）。
  if (!callback_) {
    return ApprovalOutcome::no_transport;  // 防御: 无审批通道拒绝 (fail-closed)
  }

  // ADR-0099 D6：request_id 全路径一律用进程内唯一生成器（steady_clock + 原子计数）；
  // **废止** `session_id + "-" + call_count_this_session` 分支（跨子引擎会撞号）。
  // session_id / run_scope_id / 传播链只作独立归因字段，不作唯一性来源。
  std::string request_id = generate_request_id("req");

  ApprovalRequest req{
    meta.name,
    meta,
    ctx,
    preview,
    request_id,
    std::chrono::steady_clock::now()
  };

  // ADR-0099 D4：父回调抛异常 ⇒ 捕获并视同拒绝（子引擎不得崩溃）。
  // ⚠ 本期不区分「拒绝 / 超时 / 不可答复」⇒ 一律 denied_by_approval（ADR-0098 D2 残余）。
  try {
    return callback_(req, default_timeout_ms_) ? ApprovalOutcome::approved
                                               : ApprovalOutcome::denied_by_approval;
  } catch (...) {
    return ApprovalOutcome::denied_by_approval;
  }
}

}  // namespace agenticdsl
