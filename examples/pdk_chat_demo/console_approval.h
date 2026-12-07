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
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07
#pragma once

#include <iostream>
#include <string>

#include <fcntl.h>
#include <unistd.h>

#include "common/policy/approval_transport.h"

namespace pdk_chat_demo {

/// 构造一个走 `/dev/tty` 的询问实现。
///
/// @param out 提示输出流（默认 stderr —— **不能是 stdout**：`--mode json` 的 stdout 是协议面）
///
/// 行为：
///   - `/dev/tty` 打不开（无控制终端 / CI / 管道）⇒ 返回 `std::nullopt` ⇒ 调用方**立即拒绝**；
///   - 打得开 ⇒ 打印一行提示，读一行；`y`/`Y` 开头 ⇒ 放行，其余（含空行 / EOF）⇒ 拒绝。
///
/// ⚠️ 这是**阻塞读**（`/dev/tty` 有界于用户输入）。它只在"确实有终端"时发生，
///    这是人类交互的固有语义；headless 路径不会走到这里（打不开 ⇒ nullopt）。
inline agenticdsl::ApprovalAskFn make_console_ask(std::ostream* out = &std::cerr) {
  return [out](const agenticdsl::ApprovalRequest& req) -> std::optional<bool> {
    const int fd = ::open("/dev/tty", O_RDONLY);
    if (fd < 0) return std::nullopt;  // 无控制终端 ⇒ 拿不到答复（调用方立即拒绝）

    if (out != nullptr) {
      (*out) << "\n[approval] tool: " << req.tool_name;
      if (!req.preview.command_line.empty()) {
        (*out) << "\n  command: " << req.preview.command_line;
      }
      if (!req.preview.risk_summary.empty()) {
        (*out) << "\n  risk: " << req.preview.risk_summary;
      }
      (*out) << "\n  allow? [y/N]: " << std::flush;
    }

    std::string line;
    char ch = '\0';
    while (true) {
      const ssize_t n = ::read(fd, &ch, 1);
      if (n <= 0) break;         // EOF / 错误 ⇒ 视为未答复
      if (ch == '\n') break;     // 一行结束
      if (line.size() < 64) line.push_back(ch);
    }
    ::close(fd);

    if (line.empty()) return false;  // 空答复 ⇒ 明确拒绝（不是"拿不到"）
    return line[0] == 'y' || line[0] == 'Y';
  };
}

}  // namespace pdk_chat_demo
