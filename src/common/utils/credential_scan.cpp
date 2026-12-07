// src/common/utils/credential_scan.cpp
// 功能描述：凭证形态扫描实现（只告警，不改内容）—— Pi 对齐 Phase 4.3 / baseline #64。
//
// 设计取舍（写在这里，免得后来人「顺手」放宽）：
//   1. **不用正则**：本仓已有 regex 依赖，但这类"前缀 + 定长/不定长 run"用线性扫描更可读，
//      也不会因为回溯在长行上退化（会话单行可达 MiB 级）。
//   2. **前缀边界**：`sk-` 会出现在 `task-` / `risk-` 这类词里 ⇒ 必须要求前一字符不是
//      [A-Za-z0-9_-]；否则误报率高到告警会被无视。`AKIA` 同样要求前界。
//   3. **不做模糊匹配**：只认 `Kind` 那几类明确形态。Bearer / 口令 / 自研格式不猜 ——
//      猜错的代价是用户学会忽略告警。
//
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07
#include "common/utils/credential_scan.h"

#include <iostream>

namespace agenticdsl {
namespace credential {
namespace {

bool is_key_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
         c == '_' || c == '-';
}

bool is_alnum(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

bool is_upper_alnum(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

/// 词边界：位置 `pos` 的前一字符不能是"标识符字符"（否则是词内出现，如 task-）。
bool at_word_boundary(std::string_view text, std::size_t pos) {
  if (pos == 0) return true;
  const char prev = text[pos - 1];
  return !is_key_char(prev);
}

bool starts_with_at(std::string_view text, std::size_t pos, std::string_view prefix) {
  return text.size() >= pos + prefix.size() && text.compare(pos, prefix.size(), prefix) == 0;
}

/// 从 `from` 起连续满足 `pred` 的字符数。
template <typename Pred>
std::size_t run_length(std::string_view text, std::size_t from, Pred pred) {
  std::size_t n = 0;
  while (from + n < text.size() && pred(text[from + n])) ++n;
  return n;
}

void add(std::vector<Finding>& out, Kind kind, std::size_t offset, std::size_t length) {
  Finding f;
  f.kind = kind;
  f.offset = offset;
  f.length = length;
  out.push_back(f);
}

}  // namespace

const char* kind_name(Kind kind) {
  switch (kind) {
    case Kind::kOpenAiStyleKey: return "sk- 风格 API key";
    case Kind::kGitHubToken: return "GitHub token";
    case Kind::kAwsAccessKeyId: return "AWS access key id";
    case Kind::kSlackToken: return "Slack token";
    case Kind::kPrivateKeyBlock: return "PEM 私钥块";
  }
  return "unknown";
}

std::vector<Finding> scan(std::string_view text) {
  std::vector<Finding> out;

  for (std::size_t i = 0; i < text.size(); ++i) {
    if (!at_word_boundary(text, i)) continue;
    const std::string_view rest = text.substr(i);

    // 1) sk- + ≥16 位 key 字符（含 Anthropic 的 sk-ant-...）
    if (starts_with_at(text, i, "sk-")) {
      const std::size_t n = run_length(text, i + 3, is_key_char);
      if (n >= 16) {
        add(out, Kind::kOpenAiStyleKey, i, 3 + n);
        i += 3 + n - 1;
        continue;
      }
    }

    // 2) GitHub token
    {
      static constexpr std::string_view kGitHubPrefixes[] = {"ghp_", "gho_", "ghu_",
                                                             "ghs_", "ghr_"};
      bool matched = false;
      for (const auto prefix : kGitHubPrefixes) {
        if (!starts_with_at(text, i, prefix)) continue;
        const std::size_t n = run_length(text, i + prefix.size(), is_alnum);
        if (n >= 16) {
          add(out, Kind::kGitHubToken, i, prefix.size() + n);
          i += prefix.size() + n - 1;
          matched = true;
        }
        break;
      }
      if (matched) continue;
      if (starts_with_at(text, i, "github_pat_")) {
        const std::size_t n = run_length(text, i + 11, is_key_char);
        if (n >= 16) {
          add(out, Kind::kGitHubToken, i, 11 + n);
          i += 11 + n - 1;
          continue;
        }
      }
    }

    // 3) AWS access key id：AKIA + 16 位大写字母数字
    if (starts_with_at(text, i, "AKIA")) {
      const std::size_t n = run_length(text, i + 4, is_upper_alnum);
      if (n == 16) {
        add(out, Kind::kAwsAccessKeyId, i, 4 + n);
        i += 4 + n - 1;
        continue;
      }
    }

    // 4) Slack：xox?- + ≥10 位（"xox" 3 字符 → 变体字母 → '-'，故前缀长 5）
    if (text.size() > i + 4 && text.compare(i, 3, "xox") == 0 && text[i + 3] >= 'a' &&
        text[i + 3] <= 's' && text[i + 4] == '-') {
      const std::size_t n = run_length(text, i + 5, is_key_char);
      if (n >= 10) {
        add(out, Kind::kSlackToken, i, 5 + n);
        i += 5 + n - 1;
        continue;
      }
    }

    // 5) PEM 私钥块：`-----BEGIN ...` 之后 80 字符内出现 `PRIVATE KEY-----`
    if (starts_with_at(text, i, "-----BEGIN ")) {
      constexpr std::size_t kMaxHeaderWindow = 80;
      const std::size_t window_end = std::min(text.size(), i + kMaxHeaderWindow);
      const auto window = text.substr(i, window_end - i);
      const auto private_key_pos = window.find("PRIVATE KEY-----");
      if (private_key_pos != std::string_view::npos) {
        add(out, Kind::kPrivateKeyBlock, i, private_key_pos + std::string_view("PRIVATE KEY-----").size());
        i += private_key_pos + 13;
        continue;
      }
    }
  }

  return out;
}

WarningSink::WarningSink() : out_(&std::cerr) {}
WarningSink::WarningSink(std::ostream& out) : out_(&out) {}

void WarningSink::set_stream(std::ostream* out) {
  std::lock_guard<std::mutex> lock(mutex_);
  out_ = out;
}

std::size_t WarningSink::observe(const std::vector<Finding>& findings,
                                 const std::string& where) {
  if (findings.empty()) return 0;
  std::lock_guard<std::mutex> lock(mutex_);
  std::size_t reported = 0;
  for (const auto& f : findings) {
    if (!reported_.insert({f.kind, where}).second) continue;
    ++reported;
    if (out_ == nullptr) continue;
    // ⚠️ 只报「种类 + 偏移 + 位置」，**不回显命中内容** —— 否则告警日志自身成为泄漏面。
    (*out_) << "[credential-warning] 会话内容疑似含" << kind_name(f.kind)
            << "（偏移 " << f.offset << "，位置 " << where << "）。"
            << "落盘内容未被修改；分享该文件前请自行脱敏。\n";
    out_->flush();
  }
  return reported;
}

}  // namespace credential
}  // namespace agenticdsl
