// src/common/policy/approval_transport.cpp
// 功能描述：审批 transport 的翻译层实现（Pi 对齐 Phase 4.3 / ADR-0092 §D4）
//
// 实现刻意**极短**：本文件不读任何 fd、不 sleep、不碰超时。
// 唯一职责是把 `ApprovalAskFn` 的三态（true / false / nullopt）翻成 `ApprovalCallback`
// 的布尔结果，其中 nullopt ⇒ **拒绝**（fail-closed）。
//
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07
#include "common/policy/approval_transport.h"

#include <utility>

namespace agenticdsl {

ApprovalCallback make_approval_callback(bool yolo, ApprovalAskFn ask) {
  // yolo 是显式逃生口 ⇒ 直接放行，**不调用** ask（否则仍会去要交互通道，
  // 在 headless 下反而变成拒绝 —— 那与"--yolo 应该能跑通自动化"矛盾）。
  if (yolo) {
    return [](const ApprovalRequest&, int /*timeout_ms*/) { return true; };
  }
  // ask 为空 ⇒ 永远拿不到答复 ⇒ 一律拒绝（fail-closed，不是放行）。
  if (!ask) {
    return [](const ApprovalRequest&, int /*timeout_ms*/) { return false; };
  }
  // 捕获 ask 的副本（std::function 可拷贝；调用方可能先销毁原对象）。
  return [ask = std::move(ask)](const ApprovalRequest& req, int /*timeout_ms*/) {
    // ⚠️ 关键：**忽略 timeout_ms**。等超时是"拿不到答复"的错误处置方式 ——
    // 在 headless 下会把 300s 的阻塞变成默认行为。ask 自己负责有界等待。
    const auto answer = ask(req);
    return answer.value_or(false);
  };
}

ApprovalCallback make_rejecting_approval_callback() {
  return make_approval_callback(/*yolo=*/false, /*ask=*/nullptr);
}

}  // namespace agenticdsl
