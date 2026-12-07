// src/common/policy/approval_transport.h
// 功能描述：审批交互的 **transport 抽象**（Pi 对齐 Phase 4.3 / ADR-0092 §D4）
//
// 为什么需要这一层（三条硬约束，都来自实际事故面）：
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
//   3. **`--yolo` 不是"绕过审批系统"，只放开"安全工具"**。ADR-0092 §D1 的 yolo 档写的是
//      「除 `force_approval_always` 全放行」，且 §后果 1 明写「**yolo 用户对 MCP 工具也要
//      逐次批**」（MCP 的 `ApprovalPolicy` 第 4 位即 `force_approval_always = true`）。
//      ⇒ `--yolo` 只对**没有安全底线**的工具省掉询问；有底线的仍走 `ask`（拿不到答复 ⇒ 拒）。
//      否则 `--yolo` 会同时绕过 ADR-0004 §7 的危险度底线与 ADR-0092 的外部来源底线。
//
// 设计取舍：本模块**只做翻译**，不自己读任何 fd。
//   - `ApprovalAskFn` 由调用方注入：返回 `std::optional<bool>`；
//     `std::nullopt` = **该 transport 拿不到答复**（无 TTY / 打不开 / 读不到）。
//   - `yolo` = 显式逃生口：**只**对无底线工具放行（见上）。
//   - 这样"立即失败"是**结构性保证**：回调本身从不 sleep、从不等待。
//
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-08
#pragma once

#include <functional>
#include <optional>

#include "agenticdsl/policy/approval_types.h"

namespace agenticdsl {

/// 询问实现：返回 `true`/`false` = 用户答复；`std::nullopt` = **拿不到答复**。
///
/// `timeout_ms` 是 `ApprovalCallback` 传下来的**上界**。实现 MUST 用它给自己的等待封顶
/// （demo 的 `/dev/tty` 用 `poll(2)`；无 TTY 时直接 `nullopt`，不等）。
///
/// ⚠️ 实现 MUST NOT 读进程 stdin（见文件头约束 1）。
using ApprovalAskFn =
    std::function<std::optional<bool>(const ApprovalRequest& req, int timeout_ms)>;

/// @brief 构造审批回调。
///
/// 行为矩阵（**与 ADR-0092 §D1 的三档矩阵对齐**）：
///
/// | `yolo` | 工具是否 `force_approval_always` | 结果 |
/// |---|---|---|
/// | `false` | 任意 | 走 `ask`；`nullopt` ⇒ **拒绝** |
/// | `true`  | **是**（含 MCP：`mcp_registry.cpp` 的第 4 位为 `true`） | **仍走 `ask`**；`nullopt` ⇒ 拒绝 |
/// | `true`  | 否 | **直接放行**（不调用 `ask`） |
///
/// **不睡眠、不等待** ⇒ "拿不到答复立即失败" 由类型保证，不靠超时。
/// @param yolo 显式逃生口（`--yolo`）
/// @param ask  询问实现（可为空 ⇒ 等价于"永远拿不到答复"⇒ 一律拒绝）
///
/// 安全语义：`ask` 为空 ⇒ **默认拒绝**（fail-closed），不是默认放行。
ApprovalCallback make_approval_callback(bool yolo, ApprovalAskFn ask);

/// @brief 无 TTY / 开关关闭时的**确定性拒绝** transport（测试与 headless 用）。
/// 等价于 `make_approval_callback(false, nullptr)`。
ApprovalCallback make_rejecting_approval_callback();

/// @brief 工具是否带**安全底线**（即使 `--yolo` 也必须问）。
///
/// 判据 = `meta.approval.force_approval_always`。这一位同时覆盖两类工具：
///   - ADR-0004 §7 的「危险度底线」（如 `shell/exec`、`fs/write`）；
///   - ADR-0092 §D1 的「外部来源底线」（MCP 的 `ApprovalPolicy{true,true,false,true}`，
///     第 4 位即 `true` ⇒ 外部工具在 yolo 档仍要逐次批）。
///
/// ⚠️ 本函数**不**看 `exposure`（ADR-0092 §D2：exposure 不得承担审批语义）。
inline bool needs_floor_approval(const ToolMetadata& meta) {
  return meta.approval.force_approval_always;
}

}  // namespace agenticdsl
