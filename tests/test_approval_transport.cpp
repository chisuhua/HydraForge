// tests/test_approval_transport.cpp
// 功能描述：审批 transport（Pi 对齐 Phase 4.3 / AC-6 / AC-7 / AC-8）
//
// 判据来源：`openspec/changes/2026-12-07-phase4-session-ux-trust/proposal.md`
//   AC-6（`--yolo` 存在且默认关）/ AC-7（审批不裸读 stdin）/ AC-8（无交互通道立即失败）
//   与 ADR-0092 §D1（三档矩阵）/ §D4（独立 transport）/ §后果 1（yolo 对 MCP 也要批）。
//
// 本文件钉住的四件事：
//   ① **fail-closed 默认**：ask 为空 / 返回 nullopt ⇒ 一律**拒绝**（不是放行）
//   ② **不等待**：回调本身从不 sleep ⇒ "拿不到答复立即失败"是**结构性**保证
//   ③ **`--yolo` 只放开没有安全底线的工具**：`force_approval_always`（含全部 MCP）
//      仍走 ask —— 否则 `--yolo` 会同时绕过 ADR-0004 §7 与 ADR-0092 的两条底线
//   ④ `timeout_ms` **下传**给 ask（实现据此给自己的等待封顶），不被翻译层吞掉
//
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-08

#include "catch_amalgamated.hpp"

#include <chrono>
#include <optional>
#include <string>

#include "common/policy/approval_transport.h"

using agenticdsl::ApprovalCallback;
using agenticdsl::ApprovalRequest;
using agenticdsl::make_approval_callback;
using agenticdsl::make_rejecting_approval_callback;
using agenticdsl::needs_floor_approval;

namespace {

/// 构造一个审批请求。`floor` = 是否带**安全底线**（`force_approval_always`）。
ApprovalRequest make_request(const std::string& tool = "probe/dangerous", bool floor = false) {
  ApprovalRequest req;
  req.tool_name = tool;
  req.request_id = "req-1";
  req.meta.name = tool;
  req.meta.approval.force_approval_always = floor;
  return req;
}

}  // namespace

// ==================== AC-8：无交互通道 ⇒ 立即拒绝（不是等超时） ====================

TEST_CASE("AC-8: no answer means immediate reject, not a 300s wait", "[approval][ac8]") {
  SECTION("ask 为空（无 transport）⇒ 拒绝，且耗时在**亚秒级**") {
    const ApprovalCallback cb = make_rejecting_approval_callback();
    const auto start = std::chrono::steady_clock::now();
    // 传一个**巨大**的 timeout_ms：若实现真去等超时，这里会卡 300 秒。
    const bool allowed = cb(make_request(), /*timeout_ms=*/300000);
    const auto elapsed = std::chrono::steady_clock::now() - start;

    REQUIRE_FALSE(allowed);  // fail-closed
    // 判据是 wall-clock 上界（AC-8 要求"秒级"；这里取更严的 1s）
    REQUIRE(elapsed < std::chrono::seconds(1));
  }

  SECTION("ask 返回 nullopt（transport 拿不到答复）⇒ 拒绝，亚秒级") {
    int asked = 0;
    const ApprovalCallback cb = make_approval_callback(
        /*yolo=*/false, [&asked](const ApprovalRequest&, int) -> std::optional<bool> {
          ++asked;
          return std::nullopt;  // "打不开 /dev/tty" 的等价物
        });

    const auto start = std::chrono::steady_clock::now();
    const bool allowed = cb(make_request(), /*timeout_ms=*/300000);
    const auto elapsed = std::chrono::steady_clock::now() - start;

    REQUIRE(asked == 1);
    REQUIRE_FALSE(allowed);
    REQUIRE(elapsed < std::chrono::seconds(1));
  }
}

// ==================== fail-closed 的两个分支 ====================

TEST_CASE("approval: missing ask defaults to DENY, not allow", "[approval][fail-closed]") {
  const ApprovalCallback cb = make_approval_callback(/*yolo=*/false, /*ask=*/nullptr);
  REQUIRE_FALSE(cb(make_request(), 300000));
}

TEST_CASE("approval: answers are honoured in both directions", "[approval]") {
  const ApprovalCallback allow = make_approval_callback(
      false, [](const ApprovalRequest&, int) -> std::optional<bool> { return true; });
  const ApprovalCallback deny = make_approval_callback(
      false, [](const ApprovalRequest&, int) -> std::optional<bool> { return false; });

  REQUIRE(allow(make_request(), 300000));
  REQUIRE_FALSE(deny(make_request(), 300000));
}

// ==================== `timeout_ms` 必须下传给 transport ====================

TEST_CASE("approval: timeout_ms is forwarded to the transport (not swallowed)",
          "[approval][timeout]") {
  // 翻译层**不再自己等超时**，但要把它交给 ask 当等待上界 ——
  // 否则实现无法给 `/dev/tty` 的读封顶，会出现"比 300s 更久"的等待。
  int seen_timeout = -1;
  const ApprovalCallback cb = make_approval_callback(
      false, [&seen_timeout](const ApprovalRequest&, int timeout_ms) -> std::optional<bool> {
        seen_timeout = timeout_ms;
        return true;
      });
  REQUIRE(cb(make_request(), /*timeout_ms=*/12345));
  REQUIRE(seen_timeout == 12345);
}

// ==================== AC-6：`--yolo` 的**范围** ====================
//
// ⚠️ 这一组是 critic B1 的回归守卫：
//    早先的实现是 `--yolo ⇒ return true`（无条件放行）⇒ 会同时绕过
//    ADR-0004 §7 的「危险度底线」（`force_approval_always`，如 `shell/exec`、`fs/write`）
//    与 ADR-0092 §D1/§后果 1 的「外部来源底线」（MCP 在 yolo 档**仍要逐次批**）。

TEST_CASE("AC-6: yolo skips only tools WITHOUT a safety floor", "[approval][ac6][yolo]") {
  SECTION("无底线的工具 ⇒ 放行，且**不调用** ask") {
    int asked = 0;
    const ApprovalCallback cb = make_approval_callback(
        /*yolo=*/true, [&asked](const ApprovalRequest&, int) -> std::optional<bool> {
          ++asked;
          return false;  // 即使 transport 会说"不"
        });
    REQUIRE(cb(make_request("fs/read", /*floor=*/false), 300000));
    REQUIRE(asked == 0);
  }

  SECTION("**有底线**的工具（force_approval_always）⇒ **仍走 ask**，用户答 N 就拒") {
    int asked = 0;
    const ApprovalCallback cb = make_approval_callback(
        /*yolo=*/true, [&asked](const ApprovalRequest&, int) -> std::optional<bool> {
          ++asked;
          return false;
        });
    REQUIRE_FALSE(cb(make_request("shell/exec", /*floor=*/true), 300000));
    REQUIRE(asked == 1);  // ← 关键：yolo 没有跳过它
  }

  SECTION("有底线 + 用户答 Y ⇒ 放行") {
    const ApprovalCallback cb = make_approval_callback(
        /*yolo=*/true, [](const ApprovalRequest&, int) -> std::optional<bool> { return true; });
    REQUIRE(cb(make_request("shell/exec", /*floor=*/true), 300000));
  }

  SECTION("有底线 + 拿不到答复（nullopt）⇒ **拒绝**（yolo 不是 fail-open）") {
    const ApprovalCallback cb = make_approval_callback(
        /*yolo=*/true, [](const ApprovalRequest&, int) -> std::optional<bool> {
          return std::nullopt;
        });
    REQUIRE_FALSE(cb(make_request("mcp__srv__tool", /*floor=*/true), 300000));
  }
}

TEST_CASE("AC-6/ADR-0092: MCP tools carry the floor bit", "[approval][ac6][mcp]") {
  // MCP 的 `ApprovalPolicy{true,true,false,true}` ⇒ 第 4 位 `force_approval_always = true`
  // ⇒ `needs_floor_approval` 认得出它 ⇒ `--yolo` 下**仍然**要问（ADR-0092 §后果 1）。
  // 这里用真实元数据形状锁住"依赖的是哪一个位"，而不是靠工具名字符串。
  ApprovalRequest req = make_request("mcp__srv__do");
  req.meta.domain = "mcp:srv";
  req.meta.approval = agenticdsl::ApprovalPolicy{true, true, false, true};
  REQUIRE(needs_floor_approval(req.meta));

  const ApprovalCallback yolo_cb = make_approval_callback(
      /*yolo=*/true, [](const ApprovalRequest&, int) -> std::optional<bool> {
        return std::nullopt;  // headless
      });
  REQUIRE_FALSE(yolo_cb(req, 300000));  // ⇒ 拒绝，不是放行
}

// ==================== AC-7：审批不裸读 stdin ====================

TEST_CASE("AC-7: the transport callback never touches process stdin", "[approval][ac7]") {
  // 判据是**结构性**的：`make_approval_callback` 只接受注入的 `ask`，
  // 本实现（approval_transport.cpp）里没有任何 fd / cin / getline 读取。
  //
  // 这里做一次可执行的验证：把 stdin 换成管道并写入哨兵串，
  // 跑一次审批后 stdin 里必须**原样还在**（证明没被偷读）。
  //
  // ⚠️ 不用 `freopen`（不可移植且会污染其它用例）—— 直接 dup2 到临时管道。
  int saved_stdin = ::dup(STDIN_FILENO);
  REQUIRE(saved_stdin >= 0);

  int fds[2];
#ifdef _WIN32
  // 本仓目标是 Linux；Windows 下跳过（本项目不支持）
  REQUIRE(true);
#else
  REQUIRE(::pipe(fds) == 0);
  REQUIRE(::write(fds[1], "sentinel\n", 9) == 9);
  REQUIRE(::dup2(fds[0], STDIN_FILENO) >= 0);

  const ApprovalCallback cb = make_approval_callback(
      false, [](const ApprovalRequest&, int) -> std::optional<bool> { return true; });
  REQUIRE(cb(make_request(), 300000));

  // stdin 里必须还能读到哨兵串（审批没消费它）
  char buf[16] = {0};
  const ssize_t n = ::read(STDIN_FILENO, buf, sizeof(buf) - 1);
  REQUIRE(n == 9);
  REQUIRE(std::string(buf, static_cast<std::size_t>(n)) == "sentinel\n");

  // 复原 stdin
  REQUIRE(::dup2(saved_stdin, STDIN_FILENO) >= 0);
  ::close(fds[0]);
  ::close(fds[1]);
#endif
  ::close(saved_stdin);
}
