// src/common/policy/approval_transport.h
// 功能描述：审批交互的 **transport 抽象**（Pi 对齐 Phase 4.3 / ADR-0092 §D4）
//
// 为什么需要这一层（两条硬约束，都来自实际事故面）：
//
//   1. **审批不得裸读进程 stdin**。demo 的 `StdinInputSource` 已经
//      `poll([STDIN_FILENO, pipe_read_fd_])` 占用该 fd（`stdin_input_source.cpp`）
//      ⇒ 审批若也读 `cin`，用户的聊天输入会被当审批答案吃掉，反之亦然。
//      所以真实 transport 必须用**独立通道**（demo 用 `/dev/tty`），而**不是** stdin。
//
//   2. **拿不到答复必须立即失败，不能等超时**。`ApprovalCallback` 的 `timeout_ms`
//      默认 300000ms（5 分钟）—— 在 headless（`--print` / 管道 / CI）下若照等，
//      每次 MCP 调用会阻塞 5 分钟再拒。⇒ 判据是"该 transport 能否拿到答复"，
//      不是"等够时间"。
//
// 设计取舍：本模块**只做翻译**，不自己读任何 fd。
//   - `ApprovalAskFn` 由调用方注入：返回 `std::optional<bool>`；
//     `std::nullopt` = **该 transport 拿不到答复**（无 TTY / 打不开 / 读不到）。
//   - `yolo` = 显式逃生口：直接放行（ADR-0092 的"三档矩阵"里 yolo 档的语义）。
//   - 这样"立即失败"是**结构性保证**：回调本身从不 sleep、从不等待。
//
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07
#pragma once

#include <functional>
#include <optional>

#include "agenticdsl/policy/approval_types.h"

namespace agenticdsl {

/// 询问实现：返回 `true`/`false` = 用户答复；`std::nullopt` = **拿不到答复**。
///
/// ⚠️ 实现 MUST NOT 读进程 stdin（见文件头约束 1）。
/// ⚠️ 实现 SHOULD 有界等待（无 TTY / 无输入时尽快返回 `nullopt`）。
using ApprovalAskFn = std::function<std::optional<bool>(const ApprovalRequest& req)>;

/// @brief 构造审批回调：`yolo` ⇒ 放行；否则按 `ask` 翻译，`nullopt` ⇒ **拒绝**。
///
/// **不睡眠、不等待** ⇒ "拿不到答复立即失败" 由类型保证，不靠超时。
/// @param yolo 显式逃生口（`--yolo`）。`true` ⇒ 一律放行，**不调用** `ask`
/// @param ask  询问实现（可为空 ⇒ 等价于"永远拿不到答复"⇒ 一律拒绝）
///
/// 安全语义：`ask` 为空 ⇒ **默认拒绝**（fail-closed），不是默认放行。
ApprovalCallback make_approval_callback(bool yolo, ApprovalAskFn ask);

/// @brief 无 TTY / 开关关闭时的**确定性拒绝** transport（测试与 headless 用）。
/// 等价于 `make_approval_callback(false, nullptr)`。
ApprovalCallback make_rejecting_approval_callback();

}  // namespace agenticdsl
