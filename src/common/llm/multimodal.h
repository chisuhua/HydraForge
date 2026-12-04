// src/common/llm/multimodal.h
// 功能描述：多模态输入的内容块校验与编码（Phase 4.2 / Pi #13）。
//
// 设计依据：openspec/changes/2026-12-04-phase4-model-metadata-routing/
//          design.md D6（字节上限 / 不缩放 / 逐字节不变）+ spec「多模态输入 MUST 能构造图片内容块」。
//
// 为什么是**纯函数**：
//   - 字节上限与编码规则要在**构造请求体之前**判定（fail-fast，不发出去才被 provider 400 拒绝）；
//   - 纯函数可单测，不需要 HTTP mock；
//   - 「无内容块 ⇒ 请求体逐字节不变」可以直接在调用点用**是否调用**本函数来保证。
//
// 作者：HydraForge pi-alignment Phase 4.2
// 最后修改日期：2026-12-05

#pragma once

#include "agenticdsl/contract/llm_protocol.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace agenticdsl {

/// 单张图片的**解码后原始字节**上限（4.5 MiB）。
///
/// ⚠️ 判定口径：`data:` URL 按 base64 折算（**不是**直接比 base64 长度 —— 那会把
/// 4.5 MiB 的原始数据当成 6 MiB 的载荷）；`http(s)` URL 本地无可计字节 ⇒ **豁免**。
inline constexpr std::size_t kMaxImageBytes = 4'500'000;

namespace detail {

inline bool starts_with(const std::string& s, const char* prefix) {
  const std::size_t n = std::char_traits<char>::length(prefix);
  return s.size() >= n && s.compare(0, n, prefix) == 0;
}

}  // namespace detail

/// base64 字符串 → **解码后**字节数。
///
/// `(len * 3) / 4` **向下取整**，并减去 `=` 填充（`=` 不产生字节）。
/// ⇒ 4.5 MiB 原始数据（base64 后 ≈ 6 MiB，含填充）折算后 ≈ 4.5 MiB，不会被漏判。
inline std::size_t base64_decoded_bytes(const std::string& encoded) {
  std::size_t padding = 0;
  for (auto it = encoded.rbegin(); it != encoded.rend() && *it == '='; ++it) {
    ++padding;
  }
  const std::size_t decoded = (encoded.size() * 3) / 4;
  return decoded > padding ? decoded - padding : 0;
}

/// `data:` URL 的 base64 载荷解码后字节数；非 `data:` URL 返回 `nullopt`（无本地字节）。
inline std::optional<std::size_t> data_url_decoded_bytes(const std::string& url) {
  if (!detail::starts_with(url, "data:")) return std::nullopt;
  const auto comma = url.find(',');
  if (comma == std::string::npos) return std::nullopt;  // 形态非法 ⇒ 由校验单独报错
  // 只处理 base64 载荷；非 base64 的 data URL 不支持（明确拒绝，见 validate）。
  const std::string header = url.substr(5, comma - 5);
  if (header.find(";base64") == std::string::npos) return std::nullopt;
  return base64_decoded_bytes(url.substr(comma + 1));
}

/// 校验一条消息的内容块。返回 `nullopt` = 合法；否则是可读错误（含上限值）。
inline std::optional<std::string> validate_content_blocks(
    const std::vector<ContentBlock>& blocks) {
  for (const auto& block : blocks) {
    if (block.type == ContentBlock::Type::kText) {
      if (block.text.empty()) {
        return std::string("text content block is empty");
      }
      continue;
    }
    // kImage
    if (block.image_url.empty()) {
      return std::string("image content block has an empty image_url");
    }
    if (detail::starts_with(block.image_url, "data:")) {
      const auto comma = block.image_url.find(',');
      if (comma == std::string::npos) {
        return std::string("malformed data URL (missing ',')");
      }
      const std::string header = block.image_url.substr(5, comma - 5);
      if (header.find(";base64") == std::string::npos) {
        return std::string("unsupported data URL encoding: only base64 payloads are accepted");
      }
      const auto bytes = data_url_decoded_bytes(block.image_url).value_or(0);
      if (bytes > kMaxImageBytes) {
        return std::string("image too large: ") + std::to_string(bytes) +
               " bytes decoded (limit " + std::to_string(kMaxImageBytes) +
               " bytes = 4.5 MiB); resize it locally before attaching";
      }
      continue;
    }
    if (detail::starts_with(block.image_url, "http://") ||
        detail::starts_with(block.image_url, "https://")) {
      continue;  // 远程 URL ⇒ 本地字节校验豁免
    }
    return std::string("unsupported image URL scheme (expected data:, http:// or https://): ") +
           block.image_url.substr(0, 32);
  }
  return std::nullopt;
}

/// 内容块 → OpenAI 兼容的 `content` 数组。
/// ⚠️ 调用方**必须**先过 `validate_content_blocks()`（本函数不重复校验）。
inline nlohmann::json encode_content_blocks(const std::vector<ContentBlock>& blocks) {
  nlohmann::json out = nlohmann::json::array();
  for (const auto& block : blocks) {
    if (block.type == ContentBlock::Type::kText) {
      out.push_back(nlohmann::json{{"type", "text"}, {"text", block.text}});
    } else {
      out.push_back(nlohmann::json{{"type", "image_url"},
                                   {"image_url", nlohmann::json{{"url", block.image_url}}}});
    }
  }
  return out;
}

}  // namespace agenticdsl
