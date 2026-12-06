// src/common/mcp/mcp_stdio_transport.h
// 功能描述：MCP 的 stdio transport —— 拉起子进程，换行分隔的 JSON-RPC 走 stdin/stdout。
// 帧格式（硬约束 3）：**newline-delimited**，每条消息一行、消息内不得含换行。
//   行终止符：**CR / LF / CRLF 三种都算**（SSE 规范三种都合法；CR-only 的 server
//   在只认 '\n' 的实现里会被看成「一条巨行」⇒ 直接撞上单行上限）。
//   分帧逻辑见 `mcp_line_framer.h`（stdio 与 SSE 解析共用同一个口径）。
//   ⚠️ **不是** Content-Length 头分帧 ⇒ 有意**不**复用 `src/modules/skill_interpreter/`
//   的长度头实现（那套是 LSP 式分帧，与 MCP 规范不同；照抄会帧错位）。
// stderr（硬约束 4）：子进程**继承**宿主 stderr ⇒ 日志直接进宿主日志面。
//   为什么不用第三条管道：管道必须有人排空，否则 server 写满 64KB 就把自己堵死
//   —— 那需要一个读线程，正是 AGENTS.md 模式 #6 / Wave 4.5–4.7 烧过三轮的那一类
//   （jthread + detach + 悬垂栈引用 + 析构丢唤醒）。stderr 当日志不需要回传内容，
//   继承即可，零线程零死锁面。
// 单行上限（硬约束 15）：超过 `kMaxStdioLineBytes` ⇒ 判帧错误并**置死**通道，
//   不静默截断 —— 半条 JSON 交给解析器的症状比直接断开更难诊断。
// 设计依据：design D3.1 / D3.2；作者：Phase 4.1 T2.1–T2.4
// 最后修改日期：2026-12-06
#pragma once

#include <sys/types.h>

#include <cstdint>
#include <string>
#include <vector>

#include "common/mcp/mcp_line_framer.h"
#include "common/mcp/mcp_transport.h"
#include "common/mcp/mcp_types.h"

namespace agenticdsl {
namespace mcp {

class McpStdioTransport : public McpTransport {
 public:
  explicit McpStdioTransport(McpServerConfig config);
  ~McpStdioTransport() override;

  McpStdioTransport(const McpStdioTransport&) = delete;
  McpStdioTransport& operator=(const McpStdioTransport&) = delete;

  bool open(std::string& error) override;
  bool send(const nlohmann::json& message, std::string& error) override;
  McpReceive receive(nlohmann::json& out, std::int64_t deadline_ms, std::string& error) override;
  void close() override;

  /// 写路径用调用方给的上限（若 >0）；读路径的 deadline 本来就来自 receive() 参数。
  void set_op_timeout(std::int64_t timeout_ms) override { op_timeout_ms_ = timeout_ms; }

  /// 子进程是否仍在运行（测试与诊断用；已 close ⇒ false）。
  bool child_alive() const { return child_pid_ > 0; }

 private:
  /// 收尸：SIGTERM → 宽限 → SIGKILL → waitpid 回收（不留僵尸、不无限 join）。
  void reap_child();

  McpServerConfig config_;
  int to_child_fd_ = -1;    ///< 父→子（写端）
  int from_child_fd_ = -1;  ///< 子→父（读端）
  pid_t child_pid_ = -1;
  McpLineFramer framer_;        ///< 收缓冲 + 分帧（CR/LF/CRLF，线性扫描）
  std::int64_t op_timeout_ms_ = 0;  ///< 0 ⇒ 用 config_.timeout_ms
  bool dead_ = false;  ///< 帧错误 / EOF 后置死，不再复用
};

}  // namespace mcp
}  // namespace agenticdsl
