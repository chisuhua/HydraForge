// examples/pdk_chat_demo/console_approval.h
// 功能描述：demo 的**独立通道**审批询问实现（Pi 对齐 Phase 4.3 / ADR-0092 §D4）
//
// 为什么不是直接读 `std::cin`：
//   demo 在 interactive 模式下已把 `StdinInputSource` 注入 ChatSession，它
//   `poll([STDIN_FILENO, pipe_read_fd_])` 占用该 fd（`stdin_input_source.cpp:66-86`）。
//   审批若也读 stdin，用户的聊天输入会被当审批答案吃掉，反之亦然。
//   ⇒ 用**独立打开的 `/dev/tty`**，与 stdin 完全解耦。
//
// 为什么"打不开就返回 nullopt"而不是抛/等：
//   `make_approval_callback` 把 nullopt 翻成**拒绝**（fail-closed），且回调本身不 sleep
//   ⇒ headless（无 TTY）下是**立即**拒绝，不是等 300s 超时（AC-8）。
//
// 为什么之后还要 `poll` 上界：
//   "有 TTY 但人不回答"时，无界的 `read` 会比原来的 300s **更久**。
//   `ApprovalAskFn` 把 `timeout_ms` 传下来 ⇒ 这里用 `poll(2)` 给它封顶，
//   超时按 **拿不到答复**（`nullopt`）处理 ⇒ 拒绝。这样"最长等待"只有一个来源
//   （调用方传来的上界），实现不会自己发明一个更长的等待。
//
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-08
#pragma once

#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <utility>

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include "agenticdsl/contract/tool_approval.h"   // ToolApprovalGate
#include "common/policy/approval_transport.h"

namespace pdk_chat_demo {

/// 构造一个走 `/dev/tty` 的询问实现。
///
/// @param out 提示输出流（默认 stderr —— **不能是 stdout**：`--mode json` 的 stdout 是协议面）
///
/// 行为：
///   - `/dev/tty` 打不开（无控制终端 / CI / 管道）⇒ `std::nullopt` ⇒ 调用方**立即拒绝**；
///   - 打得开 ⇒ 打印提示，`poll` 等到 `timeout_ms` 为止；**超时 / EOF ⇒ `nullopt`**；
///   - 读到一行 ⇒ `y`/`Y` 开头放行，**空行 = 明确拒绝**（`false`），其余拒绝。
///
/// 三种结果的区分是刻意的：**读到了字节**才算"用户答复过"。
/// 超时与 EOF 都意味着"没拿到答复"（`nullopt`）—— 那**不是**用户说"不"。
inline agenticdsl::ApprovalAskFn make_console_ask(std::ostream* out = &std::cerr) {
  return [out](const agenticdsl::ApprovalRequest& req,
               int timeout_ms) -> std::optional<bool> {
    const int fd = ::open("/dev/tty", O_RDONLY);
    if (fd < 0) return std::nullopt;  // 无控制终端 ⇒ 拿不到答复

    if (out != nullptr) {
      (*out) << "\n[approval] tool: " << req.tool_name;
      if (!req.preview.command_line.empty()) {
        (*out) << "\n  command: " << req.preview.command_line;
      }
      if (!req.preview.risk_summary.empty()) {
        (*out) << "\n  risk: " << req.preview.risk_summary;
      }
      // 底线工具（`--yolo` 下**仍然**要问的）显式标出来 —— 否则用户会以为
      // "开了 --yolo 就不该看到这个提示"，把真正的安全底线当成 bug。
      if (agenticdsl::needs_floor_approval(req.meta)) {
        (*out) << "\n  (always requires approval — even with --yolo)";
      }
      (*out) << "\n  allow? [y/N]: " << std::flush;
    }

    std::string line;
    bool got_bytes = false;
    while (true) {
      struct pollfd pfd{fd, POLLIN, 0};
      // `timeout_ms <= 0` ⇒ 不做有界等待（由 TTY 输入驱动）；> 0 ⇒ 用它封顶。
      if (::poll(&pfd, 1, timeout_ms > 0 ? timeout_ms : -1) <= 0) {
        ::close(fd);
        return std::nullopt;  // 超时 / 出错 ⇒ 没拿到答复
      }
      char ch = '\0';
      if (::read(fd, &ch, 1) <= 0) {
        ::close(fd);
        return std::nullopt;  // EOF ⇒ 没拿到答复
      }
      got_bytes = true;
      if (ch == '\n') break;
      if (line.size() < 64) line.push_back(ch);
    }
    ::close(fd);

    if (!got_bytes) return std::nullopt;   // 理论不可达（read 已保证），保守兜底
    if (line.empty()) return false;        // 用户回车 = 明确拒绝
    return line[0] == 'y' || line[0] == 'Y';
  };
}

/// 构造 demo 的审批门（`ToolApprovalGate`，`CoordinatorBackend` 在 `host_callback` 为空时的兜底）。
///
/// 语义（与 Phase 4.3 抽取前 `main.cpp` 里的 `gate` lambda **逐字一致**）：
///   - `yolo && !needs_floor_approval(meta)` ⇒ 直接放行（不询问）；
///   - 否则构造 `ApprovalRequest` 并交给 `ask`；`nullopt`（拿不到答复）⇒ **拒绝**。
///
/// 生产（`main.cpp`）与 e2e 测试**共用**本函数 ⇒ 测试跑的是 demo 的真接线，不是复制品。
///
/// 实现直接**委托** `make_approval_callback`（而不是再写一份 yolo/floor 判定）：
/// 两条分支（`gate_` 与 `host_callback_`）的判定逻辑因此只有一个真源 ——
/// 两处若各写一份，任何一边漂移都会让「底线不被 `--yolo` 绕过」只在一半路径上成立。
/// 门控只多一次 `ApprovalRequest` 的构造（把模型给的调用塞进 preview），不引入语义差异。
inline agenticdsl::ToolApprovalGate make_demo_approval_gate(bool yolo,
                                                            agenticdsl::ApprovalAskFn ask) {
  auto callback = agenticdsl::make_approval_callback(yolo, std::move(ask));
  return [callback = std::move(callback)](const agenticdsl::ToolCall& call,
                                          const agenticdsl::ToolMetadata& meta) {
    agenticdsl::ApprovalRequest req;
    req.tool_name = call.name;
    req.meta = meta;
    // 与 ToolCoordinator 审批路径同口径：preview 带真实参数（issue #28）
    req.preview.arguments_json = call.arguments;
    req.preview.command_line =
        call.arguments.empty() || call.arguments == "{}"
            ? call.name
            : call.name + " " + call.arguments;
    // 与 `ApprovalCallback` 同一个上界来源（backend 内部也传 300000）。
    return callback(req, /*timeout_ms=*/300000);
  };
}

/// 构造 demo 的审批回调（`CoordinatorBackend::host_callback`，优先于 `gate`）。
///
/// 直接委托 `make_approval_callback`：同一份「`yolo && !force_approval_always` 才放行，
/// 否则询问；拿不到答复即拒」语义。生产与 e2e 共用本函数。
inline agenticdsl::ApprovalCallback make_demo_host_callback(bool yolo,
                                                            agenticdsl::ApprovalAskFn ask) {
  return agenticdsl::make_approval_callback(yolo, std::move(ask));
}

}  // namespace pdk_chat_demo
