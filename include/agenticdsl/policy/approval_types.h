// agenticdsl/policy/approval_types.h
// 功能描述：审批机制相关类型定义 — ApprovalRequest / ToolPreview / ApprovalCallback
// 设计依据：ADR-0031 §决策 1 + §决策 5 (Oracle session ses_0ee867023ffeaSqWQXET5ESbAo,
//          sync callback 接口, transport 可插拔)
// 作者：AgenticDSL Phase3 / Sprint 13 C3 ship
// 最后修改日期：2026-07-31
#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "common/policy/execution_policy.h"

namespace agenticdsl {

/**
 * @brief 工具预览 — 用户审批时看到的变更摘要
 *
 * 由 executor / ToolCoordinator 层在调用审批回调前构造.
 * 仅用于用户决策 (defense-in-depth), **不得**原样写入审计日志/事件
 * (审计侧另有 cmd_hash / args-only-keys 脱敏口径).
 */
struct ToolPreview {
  /// 完整命令 / 参数摘要 (如 `rm -rf /tmp/foo`, ToolCoordinator 填 `tool {"arg":"v"}`)
  std::string command_line;
  /// 文件变更 diff (Edit/Write 工具)
  std::string diff_text;
  /// 受影响的文件路径列表
  std::vector<std::string> affected_paths;
  /// 预估执行时间 (秒, 0=未知)
  std::chrono::seconds estimated_duration{0};
  /// 风险摘要 (人工填写, 如 "删除 5 个文件")
  std::string risk_summary;
  /// ToolMetadata JSON (C6: 用于 TUI 审批展示)
  std::string metadata_json;
  /// 工具实际参数 JSON 对象 (审批展示用; 由构造方填入, 如 ToolCoordinator 的
  /// post-coercion effective_args). 空串 = 未提供
  std::string arguments_json;
};

/**
 * @brief 审批请求 — 传给 ApprovalCallback 的唯一入参
 *
 * 包含工具元数据, 调用上下文, 预览信息和唯一 request_id.
 * request_id 由 ApprovalHandler 经进程内唯一生成器生成（`steady_clock` + 原子计数，
 * 见 ADR-0099 D6；`session_id` / `call_count_this_session` 只作归因字段，不再是唯一性来源）。
 */
struct ApprovalRequest {
  /// 工具名称 (与 ToolMetadata::name 一致)
  std::string tool_name;
  /// 工具元数据快照
  ToolMetadata meta;
  /// 工具调用上下文快照
  ToolCallContext ctx;
  /// 工具预览
  ToolPreview preview;
  /// 唯一 request_id (callback 用于关联响应)
  std::string request_id;
  /// 请求创建时间 (用于超时计算)
  std::chrono::steady_clock::time_point created_at{
    std::chrono::steady_clock::now()
  };
};

/**
 * @brief 结构化审批结果 — ADR-0098 D2 的**唯一**归因来源。
 *
 * 四值与 `DenialReason` 一一映射（`no_transport` / `denied_by_policy` /
 * `denied_by_approval`）；执行器**只消费**本枚举，MUST NOT 自行重算 policy
 * （避免出现 ADR-0092 D6 禁止的第三处审批判据）。
 *
 * ⚠ 本期**不区分**「拒绝 / 超时 / 不可答复」三种 callback 结果：
 *   非空 callback 返回 false 一律 `denied_by_approval`（登记为残余）。
 */
enum class ApprovalOutcome {
  /// 放行
  approved,
  /// 策略判定拒绝（should_execute == false）
  denied_by_policy,
  /// 无可答复 transport（callback 缺失）
  no_transport,
  /// callback 明确拒绝 / 超时 / 不可答复
  denied_by_approval,
};

/**
 * @brief 审批回调 — Oracle 决议 sync callback 接口
 *
 * 由 ApprovalHandler / CoordinatorBackend 等构造方在调用审批前注入此 callback.
 * callback 实现可选用不同 transport: stdin / IInteractionBus / 测试桩.
 *
 * **不实现 EventBus request_id 关联基础设施** (Oracle 决议):
 * 当前 IInteractionBus 只有 emit/subscribe, 无 request/response 关联原语.
 * 净造基础设施不优于 callback 接口. ADR-0030 协程落地后可包成协程 wrapper.
 *
 * @param req 审批请求 (含 tool_name, meta, ctx, preview, request_id)
 * @param timeout_ms 超时时间 (ms), callback 必须在超时前返回, 否则视为拒绝
 * @return true=approved, false=denied (含超时, defense-in-depth)
 *
 * ⚠️ `ApprovalCallback` 别名已上移至 `common/policy/execution_policy.h`（ADR-0099 D2 的
 *    发布头 C′ 形态：前向声明 `ApprovalRequest` + 别名定义在该发布头，本头复用之 ⇒
 *    单一定义）。本文件不再重复 `using ApprovalCallback = ...`。
 */

}  // namespace agenticdsl
