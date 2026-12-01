// tests/test_utf8_chunk.cpp
// 功能描述：UTF-8 码点边界切片（Phase 2.3 / 接管 fix-stream-handle-utf8-chunk-boundary）
// 设计依据：openspec/changes/2026-12-01-streaming-real/{design.md,specs/}
// 判据：每块 <= max_bytes 且**不切断码点**；拼回去必须逐字节等于原文（CJK/emoji 不乱码）；
//       非法/截断字节不崩溃、不吞掉后续合法文本。
// 作者：HydraForge pi-alignment Phase 2.3
// 最后修改日期：2026-12-01

#include "catch_amalgamated.hpp"

#include "agenticdsl/stream/utf8_chunk.h"

#include <string>
#include <vector>

using namespace agenticdsl;

namespace {

std::string join(const std::vector<std::string>& parts) {
  std::string out;
  for (const auto& p : parts) out += p;
  return out;
}

/// 这个块是否**完整**地由若干完整码点组成（即块尾没有截断任何码点）。
///
/// ⚠️ 不能用「最后一个字节不是续字节」来判断 —— 多字节码点的**最后一个字节**
/// 本身就是 `10xxxxxx`（续字节模式）。正确做法是从头按码点长度铺一遍。
bool ends_on_boundary(const std::string& chunk) {
  std::size_t pos = 0;
  while (pos < chunk.size()) {
    const unsigned char c = static_cast<unsigned char>(chunk[pos]);
    std::size_t n = 0;
    if ((c & 0x80u) == 0x00u) {
      n = 1;
    } else if ((c & 0xE0u) == 0xC0u) {
      n = 2;
    } else if ((c & 0xF0u) == 0xE0u) {
      n = 3;
    } else if ((c & 0xF8u) == 0xF0u) {
      n = 4;
    } else {
      return false;  // 非法前导
    }
    if (pos + n > chunk.size()) return false;  // 块尾截断了码点
    pos += n;
  }
  return true;
}

}  // namespace

TEST_CASE("utf8_codepoint_len: ASCII / 2 / 3 / 4 byte leads",
          "[stream][utf8][pi-23]") {
  REQUIRE(utf8_codepoint_len("A", 0) == 1);
  REQUIRE(utf8_codepoint_len("\xC3\xA9", 0) == 2);          // é
  REQUIRE(utf8_codepoint_len("\xE4\xB8\xAD", 0) == 3);      // 中
  REQUIRE(utf8_codepoint_len("\xF0\x9F\x98\x80", 0) == 4);  // 😀
  REQUIRE(utf8_codepoint_len("", 0) == 0);
  REQUIRE(utf8_codepoint_len("A", 5) == 0);
}

TEST_CASE("utf8_codepoint_len: truncated and invalid sequences degrade to 1",
          "[stream][utf8][pi-23]") {
  // 截断的 3 字节序列 ⇒ 返回剩余字节数（不越界）
  REQUIRE(utf8_codepoint_len("\xE4\xB8", 0) == 2);
  // 孤立续字节 / 非法前导 ⇒ 1 字节推进（不吞掉后续合法文本）
  REQUIRE(utf8_codepoint_len("\x80", 0) == 1);
  REQUIRE(utf8_codepoint_len("\xFF", 0) == 1);
  REQUIRE(utf8_codepoint_len("\xF8\x80\x80\x80", 0) == 1);
}

TEST_CASE("utf8_chunks: ASCII splits at max_bytes without loss",
          "[stream][utf8][pi-23]") {
  const std::string s(200, 'a');
  const auto chunks = utf8_chunks(s, 64);

  REQUIRE(chunks.size() == 4);  // 64 + 64 + 64 + 8
  for (const auto& c : chunks) REQUIRE(c.size() <= 64);
  REQUIRE(join(chunks) == s);
}

TEST_CASE("utf8_chunks: CJK never splits a 3-byte code point",
          "[stream][utf8][pi-23]") {
  std::string s;
  for (int i = 0; i < 100; ++i) s += "\xE4\xB8\xAD";  // 100 × '中'

  const auto chunks = utf8_chunks(s, 64);  // 64 不是 3 的倍数 ⇒ 必然踩到边界

  REQUIRE(join(chunks) == s);  // 拼回去逐字节一致 ⇒ 没有半个字符
  for (const auto& c : chunks) {
    REQUIRE(c.size() <= 64);
    REQUIRE(ends_on_boundary(c));
    REQUIRE(c.size() % 3 == 0);  // 全是 3 字节码点 ⇒ 块长必为 3 的倍数
  }
}

TEST_CASE("utf8_chunks: emoji (4-byte) 与 CJK 混排不乱码",
          "[stream][utf8][pi-23]") {
  std::string s;
  for (int i = 0; i < 20; ++i) s += "\xF0\x9F\x98\x80";  // 😀
  for (int i = 0; i < 20; ++i) s += "\xE4\xB8\xAD";      // 中
  s += "ascii-tail";

  const auto chunks = utf8_chunks(s, 7);  // 刻意取一个与 3/4 都不对齐的块长

  REQUIRE(join(chunks) == s);
  for (const auto& c : chunks) REQUIRE(ends_on_boundary(c));
}

TEST_CASE("utf8_chunks: max_bytes=1 advances one code point at a time",
          "[stream][utf8][pi-23]") {
  const std::string s = "\xE4\xB8\xAD" "A";  // 中 + A
  const auto chunks = utf8_chunks(s, 1);

  // 单个码点长于 max_bytes 时允许该块超过 max_bytes（否则永远推进不了）
  REQUIRE(chunks.size() == 2);
  REQUIRE(chunks[0] == "\xE4\xB8\xAD");
  REQUIRE(chunks[1] == "A");
  REQUIRE(join(chunks) == s);
}

TEST_CASE("utf8_chunks: invalid bytes do not crash and do not swallow text",
          "[stream][utf8][pi-23]") {
  const std::string s = "A" "\xFF" "\x80" "\xE4\xB8\xAD" "B";

  const auto chunks = utf8_chunks(s, 2);

  REQUIRE(join(chunks) == s);  // 逐字节还原（脏数据原样透传，不吞不改）
}

TEST_CASE("utf8_chunks: empty input and zero max_bytes", "[stream][utf8][pi-23]") {
  REQUIRE(utf8_chunks("", 64).empty());
  REQUIRE(utf8_chunks("abc", 0).empty());  // 显式返回空，不进入无限循环
}
