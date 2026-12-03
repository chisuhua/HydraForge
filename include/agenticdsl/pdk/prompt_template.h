// include/agenticdsl/pdk/prompt_template.h
// 功能描述：prompt 模板的**参数切分与占位符规范**（Pi #58 / 3.2b）。
//
// 为什么是「规范」而不只是「又一个展开函数」：
//   Phase 2.1 落的 #12 只有一个 `$ARGUMENTS`（整段原始参数串替换）。
//   Pi 的模板规范是 **shell 风格的位置参数**：`$1` / `$2` / `$@` / `${1:-default}`
//   + **引号语义** ⇒ 模板作者才能写 `/review src/a.cpp` 并在正文里引用 `$1`。
//
// 占位符规范：
//   - `$1` / `$2` / …（**多位**数字）⇒ 位置参数；未提供 ⇒ **空串**（不报错、不留占位符）
//   - `$@` ⇒ **全部**参数（以单空格连接）
//   - `${1}` ⇒ 同 `$1`
//   - `${1:-default}` ⇒ `$1` **缺失或为空**时用 `default`（shell 的 `:-` 语义）
//   - `$$` ⇒ 字面 `$`
//   - 其它 `$x` ⇒ **原样保留**（未知占位符不吞掉，便于诊断）
//   - `$N` / `$@` / `${…}` 在**所有**出现处替换
//
// 参数切分（shell 风格，在**展开之前**完成）：
//   - 引号外的空白分隔参数
//   - `"…"` 内保留空白；`\` 转义下一个字符
//   - `'…'` 内**全字面**（连 `\` 也不转义）
//   - 未闭合的引号 ⇒ 其余内容整体作为该参数（不报错）
//
// ⚠️ **历史兼容**（Phase 2.1 的 #12 语义，**行为不变**）：
//   `$ARGUMENTS` = **原始**参数串（未经切分），且**仅首个**出现处被替换。
//   ⇒ 既有模板（`$ARGUMENTS`）的展开结果与本规范引入前**逐字节相同**。
//
// 纯函数、**header-only**（无 .cpp、无链接依赖）⇒ core / PDK / 插件任一层都能直接用。
//
// 作者：AgenticDSL Pi 对齐 Phase 3（3.2b / baseline #58）
// 最后修改日期：2026-12-03
#pragma once

#include <cctype>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hydraforge::pdk {

/// 模板参数（按位置；`$1` ⇒ `positional[0]`）。
struct TemplateArgs {
  std::vector<std::string> positional;

  bool empty() const { return positional.empty(); }
  std::size_t size() const { return positional.size(); }
};

namespace detail {

inline bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
inline bool is_digit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }

/// 位置参数取值（1 基；越界 ⇒ 空串）。
inline std::string positional_at(const TemplateArgs& args, std::size_t index_1based) {
  if (index_1based == 0) return {};
  const std::size_t idx = index_1based - 1;
  return idx < args.positional.size() ? args.positional[idx] : std::string{};
}

/// 全部参数（`$@`）⇒ 以单空格连接。
inline std::string join_all(const TemplateArgs& args) {
  std::string out;
  for (std::size_t i = 0; i < args.positional.size(); ++i) {
    if (i != 0) out.push_back(' ');
    out += args.positional[i];
  }
  return out;
}

/// `${…}` 的内容解析；未知形态 ⇒ `nullopt`（调用方保留原文）。
inline std::optional<std::string> expand_braced(std::string_view inner,
                                                const TemplateArgs& args) {
  if (inner == "@") return join_all(args);
  std::size_t i = 0;
  while (i < inner.size() && is_digit(inner[i])) ++i;
  if (i == 0) return std::nullopt;                    // 不是数字 ⇒ 未知形态
  std::size_t index = 0;
  for (std::size_t k = 0; k < i; ++k) index = index * 10 + static_cast<std::size_t>(inner[k] - '0');
  const std::string_view rest = inner.substr(i);
  if (rest.empty()) return positional_at(args, index);
  if (rest == ":-") {
    // shell 的 `:-` ⇒ 未设置**或为空**时用默认值。
    const std::string value = positional_at(args, index);
    return value.empty() ? std::string{} : value;
  }
  if (rest.size() > 2 && rest.compare(0, 2, ":-") == 0) {
    const std::string value = positional_at(args, index);
    return value.empty() ? std::string(rest.substr(2)) : value;
  }
  return std::nullopt;
}

}  // namespace detail

/// 按 shell 风格切分模板参数（引号 + 转义）。
inline TemplateArgs parse_template_args(std::string_view raw) {
  TemplateArgs out;
  std::string cur;
  bool started = false;   // 「已开始」⇒ 允许产出**空**参数（如 `""`）
  char quote = '\0';
  for (std::size_t i = 0; i < raw.size(); ++i) {
    const char c = raw[i];
    if (quote != '\0') {
      if (c == quote) {
        quote = '\0';
        continue;
      }
      if (quote == '"' && c == '\\' && i + 1 < raw.size()) {
        cur.push_back(raw[++i]);
        continue;
      }
      cur.push_back(c);
      continue;
    }
    if (c == '"' || c == '\'') {
      quote = c;
      started = true;
      continue;
    }
    if (c == '\\' && i + 1 < raw.size()) {
      cur.push_back(raw[++i]);
      started = true;
      continue;
    }
    if (detail::is_space(c)) {
      if (started || !cur.empty()) {
        out.positional.push_back(cur);
        cur.clear();
        started = false;
      }
      continue;
    }
    cur.push_back(c);
    started = true;
  }
  if (started || !cur.empty()) out.positional.push_back(cur);
  return out;
}

/// 正文是否含**任一**模板占位符（`$N` / `$@` / `${…}` / `$ARGUMENTS`）。
inline bool has_template_placeholder(std::string_view body) {
  for (std::size_t i = 0; i + 1 < body.size(); ++i) {
    if (body[i] != '$') continue;
    const char c = body[i + 1];
    if (c == '$') {
      ++i;                       // `$$` 是转义 ⇒ 不是占位符
      continue;
    }
    if (c == '@' || detail::is_digit(c)) return true;
    if (c == '{') {
      if (body.find('}', i + 2) != std::string_view::npos) return true;
      continue;
    }
    if (body.compare(i, 10, "$ARGUMENTS") == 0) return true;
  }
  return false;
}

/// 展开模板正文里的占位符。
///
/// @param body     模板正文
/// @param args     已切分的参数（`parse_template_args`）
/// @param raw_args **原始**参数串（`$ARGUMENTS` 用；见文件头的历史兼容说明）
inline std::string expand_template_placeholders(std::string_view body,
                                                 const TemplateArgs& args,
                                                 std::string_view raw_args = {}) {
  std::string out;
  out.reserve(body.size() + 32);
  bool legacy_replaced = false;
  for (std::size_t i = 0; i < body.size();) {
    if (body[i] != '$') {
      out.push_back(body[i]);
      ++i;
      continue;
    }
    if (i + 1 >= body.size()) {          // 结尾的 `$` ⇒ 字面
      out.push_back('$');
      ++i;
      continue;
    }
    const char c = body[i + 1];
    if (c == '$') {
      out.push_back('$');
      i += 2;
      continue;
    }
    if (c == '{') {
      const std::size_t close = body.find('}', i + 2);
      if (close == std::string_view::npos) {   // 未闭合 ⇒ 原样保留
        out.push_back('$');
        ++i;
        continue;
      }
      const auto repl = detail::expand_braced(body.substr(i + 2, close - i - 2), args);
      if (!repl.has_value()) {                // 未知形态 ⇒ 原样保留
        out.append(body.substr(i, close - i + 1));
        i = close + 1;
        continue;
      }
      out.append(*repl);
      i = close + 1;
      continue;
    }
    if (c == '@') {
      out.append(detail::join_all(args));
      i += 2;
      continue;
    }
    if (detail::is_digit(c)) {
      std::size_t j = i + 1;
      std::size_t index = 0;
      while (j < body.size() && detail::is_digit(body[j])) {
        index = index * 10 + static_cast<std::size_t>(body[j] - '0');
        ++j;
      }
      out.append(detail::positional_at(args, index));
      i = j;
      continue;
    }
    if (body.compare(i, 10, "$ARGUMENTS") == 0) {
      if (!legacy_replaced) {                  // 历史语义：**仅首个**替换
        out.append(raw_args);
        legacy_replaced = true;
      } else {
        out.append("$ARGUMENTS");
      }
      i += 10;
      continue;
    }
    out.push_back('$');                       // 未知占位符 ⇒ 字面保留
    ++i;
  }
  return out;
}

}  // namespace hydraforge::pdk
