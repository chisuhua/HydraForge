// include/agenticdsl/tools/tool_output_truncation.h
// 工具输出截断契约（ADR-0091 §二.2.5；Pi 基线 #39）。
//
// 契约：
//   - 阈值 = **50KB 或 2000 行（先到者）**，均可配；
//   - 超限 ⇒ 截断（按完整行切，单行超长才硬切）+ 在末尾追加一行**标记**；
//   - 完整输出落盘（可选），落盘根受 ADR-0004 `IPathPolicy` 约束；
//   - 文件名规则：`<dump_root>/<session_id>/tool-<seq>-<tool_name>.txt`
//     （`session_id` / `tool_name` 中的非 `[A-Za-z0-9_-]` 字符替换为 `_` —— 否则
//       `fs/read` 这类工具名会被当成子目录，且 `..` 会构成路径穿越）。
//
// 为什么是「先段 + 标记」而不是「结构化摘要」：ADR-0091 §二.2.5 的措辞是「截断」，
// 即模型看到的是被截断的**原文前段**（与 Pi 的 `truncate + path` 语义一致）；
// 结构化信息（原始字节/行数/落盘路径）另由调用方写进 `ToolResult.meta`，两者互补。
#pragma once

#include "agenticdsl/policy/path_policy.h"   // IPathPolicy（ADR-0004）

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace agenticdsl {

/// 输出截断配置（ADR-0091 §二.2.5 的可配阈值 + 落盘参数）。
struct ToolOutputLimit {
  std::size_t max_bytes = 50 * 1024;   ///< 50KB（先到者之一）
  std::size_t max_lines = 2000;        ///< 2000 行（先到者之二）
  /// 落盘根目录；空 = **只截断、不落盘**（`dump_path` 为空）。
  std::string dump_root;
  /// 落盘路径校验（可为 nullptr —— 空时不额外校验；文件名已净化，无穿越风险）。
  const IPathPolicy* policy = nullptr;
};

/// 一次截断的结果。
struct ToolOutputTruncation {
  bool truncated = false;
  std::string text;                   ///< 交给模型/调用方的文本（超限时 = 前段 + 标记行）
  std::string dump_path;              ///< 完整输出的落盘路径（空 = 未落盘）
  std::size_t original_bytes = 0;
  std::size_t original_lines = 0;
  std::size_t kept_bytes = 0;         ///< 前段保留的字节数（未截断时 = original_bytes）
  std::size_t kept_lines = 0;
  /// 未落盘的原因（`dump_root` 为空 / PathPolicy 拒绝 / 写文件失败）；已落盘时为空。
  std::string dump_skipped_reason;
};

namespace detail {

inline std::size_t count_lines(const std::string& text) {
  if (text.empty()) return 0;
  std::size_t lines = 1;
  for (const char c : text) {
    if (c == '\n') ++lines;
  }
  // 末尾 '\n' 不额外计一行（"a\n" 是 1 行）
  if (text.back() == '\n') --lines;
  return lines;
}

/// 把文件名组件净化到 `[A-Za-z0-9_-]`：去掉路径分隔符与 `.` ⇒ 不可能构成 `..` 穿越。
inline std::string sanitize_component(const std::string& raw) {
  std::string out;
  out.reserve(raw.size());
  for (const char c : raw) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '_';
    out.push_back(ok ? c : '_');
  }
  return out.empty() ? std::string("_") : out;
}

}  // namespace detail

/// 判定 + 截断 +（可选）落盘。
/// @param seq        本批次内的调用序号（1 起）—— 只用于文件名，保证可排序。
/// @param tool_name  工具名（会净化后进文件名）。
/// @param session_id 会话 id（会净化后作子目录名）。
inline ToolOutputTruncation truncate_tool_output(const std::string& text,
                                                const ToolOutputLimit& limit,
                                                std::size_t seq,
                                                const std::string& tool_name,
                                                const std::string& session_id) {
  ToolOutputTruncation out;
  out.original_bytes = text.size();
  out.original_lines = detail::count_lines(text);
  out.text = text;
  out.kept_bytes = out.original_bytes;
  out.kept_lines = out.original_lines;

  const bool over_bytes = out.original_bytes > limit.max_bytes;
  const bool over_lines = out.original_lines > limit.max_lines;
  if (!over_bytes && !over_lines) return out;   // 未超限 ⇒ 原样返回

  out.truncated = true;

  // 切点：按**完整行**累计，任一到限即停（先到者）；单行本身超限才硬切。
  std::size_t cut = 0;
  std::size_t lines = 0;
  while (cut < text.size() && lines < limit.max_lines) {
    const std::size_t nl = text.find('\n', cut);
    const std::size_t line_end = (nl == std::string::npos) ? text.size() : nl + 1;
    if (line_end > limit.max_bytes) break;   // 再加这一行就超字节
    cut = line_end;
    ++lines;
  }
  if (cut == 0) {
    cut = std::min(limit.max_bytes, text.size());   // 单行超长 ⇒ 硬切
  }
  out.kept_bytes = cut;
  out.kept_lines = detail::count_lines(text.substr(0, cut));

  // 落盘（可选）—— 必须在校验通过后才写
  if (limit.dump_root.empty()) {
    out.dump_skipped_reason = "dump_root not configured";
  } else {
    const std::filesystem::path dir =
        std::filesystem::path(limit.dump_root) / detail::sanitize_component(session_id);
    char name_buf[64];
    std::snprintf(name_buf, sizeof(name_buf), "tool-%03zu-", seq);
    const std::filesystem::path path =
        dir / (std::string(name_buf) + detail::sanitize_component(tool_name) + ".txt");

    bool allowed = true;
    if (limit.policy != nullptr) {
      const auto check = limit.policy->check(path.string());
      allowed = check.allowed;
      if (!allowed) out.dump_skipped_reason = "path policy rejected: " + check.reason;
    }
    if (allowed) {
      std::error_code ec;
      std::filesystem::create_directories(dir, ec);
      if (ec) {
        out.dump_skipped_reason = "create_directories failed: " + ec.message();
      } else {
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) {
          out.dump_skipped_reason = "cannot open dump file";
        } else {
          f.write(text.data(), static_cast<std::streamsize>(text.size()));
          f.close();
          out.dump_path = path.string();
        }
      }
    }
  }

  // 标记行：模型能读到的唯一「被截断」信号（结构化信息同时进 ToolResult.meta）
  std::string marker = "\n\n[TRUNCATED: original=" + std::to_string(out.original_bytes) +
                       "B/" + std::to_string(out.original_lines) + "L, kept=" +
                       std::to_string(out.kept_bytes) + "B/" +
                       std::to_string(out.kept_lines) + "L";
  if (!out.dump_path.empty()) {
    marker += ", full=" + out.dump_path;
  } else {
    marker += ", full=not dumped (" + out.dump_skipped_reason + ")";
  }
  marker += "]";

  out.text = text.substr(0, cut) + marker;
  return out;
}

}  // namespace agenticdsl
