// src/common/mcp/mcp_line_framer.h
// 功能描述：MCP 的换行分帧器 —— 把字节流切成「行」。stdio transport 与 SSE 解析共用。
//
// 帧终止符：**CR / LF / CRLF 三种都算**（SSE 规范三种都合法）。
//   为什么不能只认 '\n'：CR-only 的 server 会把多条消息连成一条巨行 ⇒ 撞上
//   响应体/单行上限（表现为「莫名其妙超限」），而不是「正常收到多条消息」。
//
// 为什么**不等下一个字节**再决定 CR 还是 CRLF（流式场景的取舍）：
//   stdio 是**流式**的。CR-only 的 server 写完一条消息就停下等下一个请求 ⇒
//   若把 CR 挂起等下一个字节，那条消息永远收不到 ⇒ 只能等到超时。
//   ⇒ 采取「见到 CR 立即断帧」。代价：跨块到达的 CRLF 会多出一个**空行**
//   （空行按「跳过」处理 —— stdio 侧本来就跳过空行）⇒ 不会产生空消息，
//   也不会把一条消息劈成两条。数据**已经在缓冲里**时（内存里的 SSE 响应体）
//   能看出 CRLF ⇒ 按**一个**终止符处理，不会多出空行。
//
// 复杂度：每个字节只被扫描一次（扫描位置单调前进）⇒ 总代价 O(总字节数)；
//   不是「每来一块就从头 find 一次」的 O(n²)。
//   已消费前缀用**偏移量**记账 + 阈值压缩 ⇒ 多行场景也不会退化成 O(n²) 的 memmove。
//
// 头文件 only（inline）：纯值逻辑、无外部依赖 ⇒ 单测可直接 include 本头驱动。
// 作者：Phase 4.2 后续（MCP transport 加固：CR/LF/CRLF + 线性扫描）
// 最后修改日期：2026-12-06
#pragma once

#include <algorithm>
#include <cstddef>
#include <string>

namespace agenticdsl {
namespace mcp {

/// 换行分帧器（见文件头注释）。
class McpLineFramer {
 public:
  /// 追加一段收到的字节。
  void append(const char* data, std::size_t len) { buffer_.append(data, len); }
  void append(const std::string& data) { buffer_.append(data); }

  /// 取下一条完整行（**不含**终止符）。没有完整行 ⇒ false。
  /// 返回的行**可能为空**（空行）：调用方按自己的语义决定跳过还是当事件边界。
  bool next_line(std::string& out);

  /// 流结束（EOF）时，把**未终止**的残余当作最后一行交出去。
  /// 没有残余 ⇒ false。stdio 侧**不用**这个（半截消息是帧错误，见 transport）；
  /// SSE 侧用（server 直接关连接时最后一条事件没有结尾换行）。
  bool flush_line(std::string& out);

  /// 尚未构成完整行的字节数（上限判定与诊断用）。
  std::size_t pending_bytes() const { return buffer_.size() - consumed_; }

  /// 取「尚未成行」区域的**前 max_bytes 字节**（诊断用：超限/帧错位时给调用方看内容形态）。
  /// 该区域按构造不含行终止符（有终止符就该成行了）⇒ 样本不会把一行日志撑成多行。
  std::string head_sample(std::size_t max_bytes) const;

  void clear();

 private:
  /// 丢掉已消费前缀（只在「搬一次能省下足够多」时才搬 ⇒ 摊还 O(n)）。
  void compact();

  std::string buffer_;
  std::size_t consumed_ = 0;  ///< 已消费的字节数（buffer_ 的前缀）
  std::size_t scanned_ = 0;   ///< 已扫描到的位置（≥ consumed_）
};

inline void McpLineFramer::clear() {
  buffer_.clear();
  consumed_ = 0;
  scanned_ = 0;
}

inline void McpLineFramer::compact() {
  if (consumed_ == 0) return;
  // 每行一次 erase(0, k) 是 O(剩余长度) 的 memmove ⇒ 多行场景会退化成 O(n²)。
  // ⇒ 只在「已消费部分」已经大到搬得动时才搬，且要搬得划算（≥ 一半）。
  constexpr std::size_t kCompactThreshold = 64u * 1024u;
  if (consumed_ < kCompactThreshold) return;
  if (consumed_ * 2 < buffer_.size()) return;
  buffer_.erase(0, consumed_);
  scanned_ -= consumed_;
  consumed_ = 0;
}

inline bool McpLineFramer::next_line(std::string& out) {
  if (scanned_ >= buffer_.size()) return false;
  // 两次 memchr 风格的 find，各扫一遍 [scanned_, end) ⇒ 每块数据最多被扫两遍，
  // 但**不会**从头重扫 ⇒ 总体线性。
  const std::size_t cr = buffer_.find('\r', scanned_);
  const std::size_t lf = buffer_.find('\n', scanned_);
  std::size_t eol;
  if (cr == std::string::npos && lf == std::string::npos) {
    scanned_ = buffer_.size();  // 没有终止符 ⇒ 剩下的都还没成行
    return false;
  }
  if (cr == std::string::npos) {
    eol = lf;
  } else if (lf == std::string::npos) {
    eol = cr;
  } else {
    eol = cr < lf ? cr : lf;
  }

  out.assign(buffer_, consumed_, eol - consumed_);
  std::size_t next = eol + 1;
  // CRLF = **一个**终止符（前提是 '\n' 已经在缓冲里；跨块时看不到 ⇒ 见文件头注释）。
  if (buffer_[eol] == '\r' && next < buffer_.size() && buffer_[next] == '\n') ++next;
  consumed_ = next;
  scanned_ = next;
  compact();
  return true;
}

inline std::string McpLineFramer::head_sample(std::size_t max_bytes) const {
  const std::size_t available = buffer_.size() - consumed_;
  return buffer_.substr(consumed_, std::min(max_bytes, available));
}

inline bool McpLineFramer::flush_line(std::string& out) {
  if (consumed_ >= buffer_.size()) return false;
  out.assign(buffer_, consumed_, buffer_.size() - consumed_);
  consumed_ = buffer_.size();
  scanned_ = consumed_;
  compact();
  return true;
}

}  // namespace mcp
}  // namespace agenticdsl
