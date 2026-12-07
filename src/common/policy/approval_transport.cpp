// src/common/policy/approval_transport.cpp
// 功能描述：审批 transport 的翻译层实现（Pi 对齐 Phase 4.3 / ADR-0092 §D4）
//
// 实现刻意**极短**：本文件不读任何 fd、不 sleep。
// 唯一职责是把 `ApprovalAskFn` 的三态（true / false / nullopt）翻成 `ApprovalCallback`
// 的布尔结果，其中 nullopt ⇒ **拒绝**（fail-closed），并按 `--yolo` 的语义决定
// 是否**跳过询问**（只对无安全底线的工具跳过，见头文件的矩阵）。
//
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-08
#include "common/policy/approval_transport.h"

#include <utility>

namespace agenticdsl {

ApprovalCallback make_approval_callback(bool yolo, ApprovalAskFn ask) {
  // ask 为空 ⇒ 永远拿不到答复 ⇒ 一律拒绝（fail-closed，不是放行）。
  if (!ask) {
    return [](const ApprovalRequest&, int /*timeout_ms*/) { return false; };
  }

  // ⚠️ 关键：**忽略的是"等超时"这个策略，不是 `timeout_ms` 本身** ——
  // `timeout_ms` 原样下传给 `ask` 当等待上界（实现据此 `poll`）。
  // 等满 300s 是"拿不到答复"的**错误处置方式**：headless 下会把每次 MCP 调用
  // 阻塞 5 分钟再拒。真正的判据是"该 transport 能否拿到答复"。
  return [yolo, ask = std::move(ask)](const ApprovalRequest& req, int timeout_ms) {
    // `--yolo` 只对**没有安全底线**的工具省掉询问。
    // 有底线的（`force_approval_always`，含全部 MCP 工具）仍必须问 ——
    // 否则 `--yolo` 会同时绕过 ADR-0004 §7 的危险度底线与 ADR-0092 §1 的外部来源底线。
    if (yolo && !needs_floor_approval(req.meta)) return true;
    const auto answer = ask(req, timeout_ms);
    return answer.value_or(false);
  };
}

ApprovalCallback make_rejecting_approval_callback() {
  return make_approval_callback(/*yolo=*/false, /*ask=*/nullptr);
}

}  // namespace agenticdsl
