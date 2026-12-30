// tests/test_pdk_chat_session_cancel_domain.cpp
// 功能描述：ADR-0095 V4 取消域证据（**根 `tests/` 树** ⇒ 默认 CI 门禁可判定）
//   用例① provider 调用中 request_stop() 取消
//   用例② 外部 chat(token) 取消
//   用例③ dispose() 在途取消 + 幂等
//   用例④ 取消后 CancellationRegistry 注册项零残留（正常段 + 取消段）
// 设计依据：.rddf/improvements/loop-harness-cancel-domain-evidence.md（AC-V4-1..AC-V4-13）
//          + docs/adr/adr-0095-default-loop-path-convergence.md V4（取消 / `L-C9` 前置）
// 最后修改日期：2026-12-27
#include "catch_amalgamated.hpp"

#include "tests/test_helpers/lc9_cancel_domain.h"

using hydraforge::pdk::testing::CancelTrigger;

TEST_CASE("V4: request_stop() cancels an in-flight harness provider call",
          "[lc9][v4][cancel]") {
  const auto obs = hydraforge::pdk::testing::run_cancel_case(CancelTrigger::RequestStop);
  hydraforge::pdk::testing::assert_cancel_case(obs, CancelTrigger::RequestStop);
}

TEST_CASE("V4: external stop_token cancels an in-flight harness provider call",
          "[lc9][v4][cancel]") {
  const auto obs = hydraforge::pdk::testing::run_cancel_case(CancelTrigger::ExternalToken);
  hydraforge::pdk::testing::assert_cancel_case(obs, CancelTrigger::ExternalToken);
}

TEST_CASE("V4: dispose() cancels an in-flight harness provider call and is idempotent",
          "[lc9][v4][cancel]") {
  const auto obs = hydraforge::pdk::testing::run_cancel_case(CancelTrigger::Dispose);
  hydraforge::pdk::testing::assert_cancel_case(obs, CancelTrigger::Dispose);
}

TEST_CASE("V4: cancellation leaves no residual cancellation registration",
          "[lc9][v4][cancel]") {
  // 段① 正常路径：先跑一次不取消的 chat()（成功 + 零残留）
  const auto normal = hydraforge::pdk::testing::run_no_cancel_case();
  hydraforge::pdk::testing::assert_zero_residual(normal, /*expect_success=*/true);

  // 段② 取消路径：取消后同样零残留
  const auto cancelled = hydraforge::pdk::testing::run_cancel_case(CancelTrigger::RequestStop);
  hydraforge::pdk::testing::assert_cancel_case(cancelled, CancelTrigger::RequestStop);
  hydraforge::pdk::testing::assert_zero_residual(cancelled, /*expect_success=*/false);
}


// ---------------------------------------------------------------------------
// ADR-0095 V4 · 「工具执行中停止 run」补证（切片 `loop-harness-tool-cancel-evidence`）
//
// ⚠ 上方 4 条用例与共享断言体**逐字节不动**（AC-9：仅追加）—— 本组用例用**并列**的
//   `run_tool_cancel_case` / `assert_tool_cancel_case`（共享头 `tests/test_helpers/lc9_cancel_domain.h`）。
// ⚠ 覆盖 ADR-0095 V4 的第 5 项「工具执行中」：① `request_stop()` 取消、② 外部 `chat(token)` 取消；
//   两条用例各断言工具侧（进入 / 观测到取消 / 取消域可得）与 run 级（`cancelled` + 事件计数 +
//   provider 不进第 2 轮 + 注册项零残留）。
// ⚠ 协作式语义：不承诺抢占不配合 `ctx.cancel_token` 的工具线程；`max_turns` 留一 turn 余量
//   （`agent_harness.cpp:387` 的 `max_turns` 判定先于 `:399` 的取消检查）。
// ---------------------------------------------------------------------------

TEST_CASE("V4: request_stop() cancels a tool that is executing",
          "[lc9][v4][cancel][tool]") {
  const auto obs = hydraforge::pdk::testing::run_tool_cancel_case(CancelTrigger::RequestStop);
  hydraforge::pdk::testing::assert_tool_cancel_case(obs, CancelTrigger::RequestStop);
}

TEST_CASE("V4: external stop_token cancels a tool that is executing",
          "[lc9][v4][cancel][tool]") {
  const auto obs = hydraforge::pdk::testing::run_tool_cancel_case(CancelTrigger::ExternalToken);
  hydraforge::pdk::testing::assert_tool_cancel_case(obs, CancelTrigger::ExternalToken);
}
