// src/common/mcp/mcp_transport.h
// 功能描述：MCP transport 抽象 —— 一条 JSON-RPC 消息进、一条 JSON-RPC 消息出。
//          `McpClient` 只依赖本抽象（design D3.1），stdio / Streamable HTTP 各自实现。
// 帧格式约定（硬约束 3 / 4）：
//   - stdio = **换行分隔**，每条消息一行、消息内不得含换行；**不是**长度头分帧
//     ⇒ 实现**不得**套用 `src/modules/skill_interpreter/` 的 Content-Length 头分帧。
//   - stderr **只当日志**，不得当错误信号；stdout **只允许** MCP 消息。
// 作者：Phase 4.1 T1.3
// 最后修改日期：2026-12-05
#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

#include <nlohmann/json.hpp>

namespace agenticdsl {
namespace mcp {

/// `receive()` 的五种结局。**必须可区分**：
/// 「该请求本就没有响应体」（HTTP 通知回 202）与「超时」「流已关闭」「传输错误」
/// 的处置完全不同 —— 把 204/202 当错误会让通知路径必红，把 EOF 当超时会白等 deadline。
enum class McpReceive {
  kMessage,   ///< out 已填入一条 JSON-RPC 消息
  kEmpty,     ///< 该请求按协议**没有**响应体（HTTP 202/204）
  kTimeout,   ///< 在给定时间内没有消息（连接仍可用）
  kClosed,    ///< 对端已结束（stdio EOF / 进程退出）
  kError,     ///< 传输层失败，error 非空
};

/// JSON-RPC 消息的抽象通道。实现负责**帧格式**，不负责 id 匹配（那是 client 的事）。
class McpTransport {
 public:
  virtual ~McpTransport() = default;

  /// 建立通道（stdio ⇒ spawn 子进程；http ⇒ 记录端点，惰性请求）。
  /// 失败 ⇒ false + 可读原因（不抛）。
  virtual bool open(std::string& error) = 0;

  /// 写出一条消息。实现负责加帧（stdio ⇒ 追加单个换行）。
  virtual bool send(const nlohmann::json& message, std::string& error) = 0;

  /// 取回**下一条**消息。`deadline_ms` 是绝对截止（steady_clock 毫秒），由调用方按
  /// 全局 deadline 推进；实现不得自行放宽。
  virtual McpReceive receive(nlohmann::json& out, std::int64_t deadline_ms,
                             std::string& error) = 0;

  /// 释放资源（stdio ⇒ 关管道 + 回收子进程；http ⇒ 无长连接需释放）。幂等。
  virtual void close() = 0;

  /// 调用方给出的**本次操作**时间上限（0 = 用实现自己的默认）。
  /// 为什么需要：`McpClient::request(method, params, timeout_ms)` 的超时值来自调用方，
  /// 若 transport 只认自己配置里的值，`request(..., 200)` 实际会等到 server 级 timeout
  /// （HTTP 尤其明显：它整个请求都在 transport 内部阻塞）。
  virtual void set_op_timeout(std::int64_t timeout_ms) { (void)timeout_ms; }

  /// transport 是否要求 client **重新握手**（Streamable HTTP 收到 404：会话已终止）。
  /// **读取即清除** —— 重新握手是「每个失效会话至多触发一次重试」的语义，
  /// 不清就会让后续每个请求都再握手一遍。
  /// 判定放 transport 侧（只有它看得见 HTTP 状态码），执行放 client 侧
  /// （只有它知道握手怎么发、重建之后要通知谁）。
  virtual bool take_rehandshake() { return false; }
};

/// 以 steady_clock 计算的绝对截止毫秒（steady_clock epoch，只用于同进程内比较）。
inline std::int64_t steady_now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

/// 剩余毫秒；<=0 表示已到期。
inline std::int64_t remaining_ms(std::int64_t deadline_ms) {
  const std::int64_t left = deadline_ms - steady_now_ms();
  return left > 0 ? left : 0;
}

}  // namespace mcp
}  // namespace agenticdsl
