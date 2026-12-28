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
