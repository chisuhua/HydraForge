// include/agenticdsl/stream/utf8_chunk.h
// UTF-8 边界安全的切片（Phase 2.3 / 接管 fix-stream-handle-utf8-chunk-boundary）。
//
// 问题：流式路径按**固定字节数**切片（`kStreamChunkSize = 64`），会切断 UTF-8 多字节码点
//      ⇒ CJK / emoji 在消费端拼出来是乱码（半个字符）。
//
// 解法：按**码点边界**切 —— 每块不超过 max_bytes，且块尾一定落在码点边界上。
//      单个码点本身就长于 max_bytes 时（max_bytes < 4），该块允许超过 max_bytes，
//      否则会卡死（永远推进不了）。
//
// 非法 / 截断的字节序列按 1 字节推进：不吞掉后续合法文本，也不抛异常
// （流式路径遇到上游脏数据时应尽量继续，而不是把整条流打断）。
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace agenticdsl {

/// 从 pos 开始的下一个 UTF-8 码点的字节长度。
/// - 合法码点：1/2/3/4；
/// - 续字节（10xxxxxx）或非法前导（11111xxx）：1（按 1 字节推进）；
/// - 声明长度超过剩余字节（截断）：返回剩余字节数；
/// - pos 越界：0。
inline std::size_t utf8_codepoint_len(std::string_view s, std::size_t pos) {
  if (pos >= s.size()) return 0;
  const unsigned char c = static_cast<unsigned char>(s[pos]);
  std::size_t expect = 0;
  if ((c & 0x80u) == 0x00u) {
    expect = 1;  // 0xxxxxxx
  } else if ((c & 0xE0u) == 0xC0u) {
    expect = 2;  // 110xxxxx
  } else if ((c & 0xF0u) == 0xE0u) {
    expect = 3;  // 1110xxxx
  } else if ((c & 0xF8u) == 0xF0u) {
    expect = 4;  // 11110xxx
  } else {
    return 1;  // 续字节 / 非法前导 ⇒ 按 1 字节推进
  }
  if (pos + expect > s.size()) return s.size() - pos;  // 截断
  return expect;
}

/// 把 s 切成若干块：每块 <= max_bytes，且**不切断 UTF-8 码点**。
/// max_bytes == 0 ⇒ 返回空（调用方不该这样用；显式失败比无限循环好）。
inline std::vector<std::string> utf8_chunks(std::string_view s,
                                            std::size_t max_bytes) {
  std::vector<std::string> out;
  if (max_bytes == 0) return out;
  std::size_t pos = 0;
  while (pos < s.size()) {
    const std::size_t start = pos;
    while (pos < s.size()) {
      const std::size_t len = utf8_codepoint_len(s, pos);
      if (len == 0) break;
      // 已经至少推进了一个码点后，再加一个就会超限 ⇒ 在此断开。
      if (pos > start && (pos - start) + len > max_bytes) break;
      pos += len;
    }
    out.emplace_back(s.substr(start, pos - start));
  }
  return out;
}

}  // namespace agenticdsl
