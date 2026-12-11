// src/common/utils/json_string_stream_encoder.h
// 功能描述：把**增量**（delta）编码成可拼接回**合法 JSON 字符串**的分片
//           （change 2026-12-11-dsl-call-realtime-streaming，Q3①）
//
// 为什么需要它：`dsl_call` 的**回放**语义下，sink 收到的是 `output_key.dump()`
// （一个**完整的 JSON 字符串**，含首尾引号与转义）。改成真流式后，sink 收到的是**分片**
// ⇒ 若直接推原始文本，消费方拿到的字节与回放**不一致**（缺引号 / 转义形态不同）。
//
// Q3① 的裁决是「**继续收 JSON 字符串编码**」⇒ 本编码器保证：
//   · 首块前缀 = `"`；
//   · 中间 = 逐字符转义后的增量（转义**逐字符**⇒ 不会跨块）；
//   · 末块后缀 = `"`；
//   · 拼起来与 `nlohmann::json(full_text).dump()` **逐字节一致**（转义直接借用 nlohmann）。
//
// ⚠️ 多字节码点可能被 provider 的 delta 切断 ⇒ 保留**不完整尾部**（UTF-8 carry）到下一块。
#ifndef AGENTICDSL_COMMON_UTILS_JSON_STRING_STREAM_ENCODER_H
#define AGENTICDSL_COMMON_UTILS_JSON_STRING_STREAM_ENCODER_H

#include <cstddef>
#include <string>

#include <nlohmann/json.hpp>

namespace agenticdsl {

/// @brief JSON 字符串的**增量**编码器（把 delta 分片编码成可拼回合法 JSON 字符串的片段）
class JsonStringStreamEncoder {
 public:
  /// @brief 喂入一段原始增量 ⇒ 返回**可安全转义并立即推送**的片段（可能为空 —— 全部被 carry 住了）
  std::string feed(const std::string& raw) {
    carry_ += raw;
    const std::size_t safe = safe_prefix_len(carry_);
    if (safe == 0) return std::string();
    std::string ready = carry_.substr(0, safe);
    carry_.erase(0, safe);
    return escape_fragment(ready);
  }

  /// @brief 结束：返回剩余 carry（可能是残缺码点，按原样转义）的片段
  std::string finish() {
    if (carry_.empty()) return std::string();
    std::string rest;
    rest.swap(carry_);
    return escape_fragment(rest);
  }

  /// @brief 首块前缀（JSON 字符串的起始引号）
  static std::string prefix() { return std::string("\""); }
  /// @brief 末块后缀（JSON 字符串的结束引号）
  static std::string suffix() { return std::string("\""); }

 private:
  /// @brief 转义一段（**借用 nlohmann** ⇒ 与 `json(x).dump()` 逐字节一致）
  static std::string escape_fragment(const std::string& fragment) {
    if (fragment.empty()) return std::string();
    const std::string dumped = nlohmann::json(fragment).dump();   // "..."（含首尾引号）
    if (dumped.size() < 2) return std::string();
    return dumped.substr(1, dumped.size() - 2);                   // 去首尾引号
  }

  /// @brief 返回「可以安全处理的前缀长度」；末尾**可能不完整**的码点留在 carry
  static std::size_t safe_prefix_len(const std::string& s) {
    std::size_t i = s.size();
    while (i > 0) {
      const unsigned char c = static_cast<unsigned char>(s[i - 1]);
      if ((c & 0xC0) != 0x80) {
        // 非 continuation：要么是 ASCII（完整），要么是某个多字节序列的**起始字节**
        if (c < 0x80) return s.size();
        std::size_t need = 2;
        if ((c & 0xF0) == 0xE0) need = 3;
        else if ((c & 0xF8) == 0xF0) need = 4;
        if (s.size() - (i - 1) >= need) return s.size();   // 该码点完整
        return i - 1;                                      // 残缺 ⇒ 保留尾部
      }
      --i;  // continuation 字节 ⇒ 继续往前找它的起始字节
    }
    return 0;  // 全是 continuation 字节 ⇒ 全部保留（等下一个块补全）
  }

  std::string carry_;  // 未完整的尾部字节
};

}  // namespace agenticdsl

#endif  // AGENTICDSL_COMMON_UTILS_JSON_STRING_STREAM_ENCODER_H
