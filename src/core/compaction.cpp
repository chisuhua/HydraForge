// src/core/compaction.cpp
// 功能描述：压缩 v2 纯函数实现（切点 / 摘要模板 / token 估算）
// 设计依据：docs/adr/adr-0079-v1-3-amendment-append-only-compaction.md §二 D12/D13
// 作者：HydraForge compaction-v2 change
// 最后修改日期：2026-12-01

#include "core/compaction.h"

#include <algorithm>
#include <cstdint>

namespace agenticdsl::compaction {
namespace {

/// 该 entry 在投影里是否产出一条**消息**（切点只允许落在这里）。
bool is_message_entry(const SessionNode& n) {
  return n.type.empty() || n.type == "message";
}

/// entry 的 role（非消息 entry 返回空串）。
std::string entry_role(const SessionNode& n) {
  if (!n.content.is_object()) return {};
  if (!n.content.contains("role") || !n.content["role"].is_string()) return {};
  return n.content["role"].get<std::string>();
}

bool has_tool_call_id(const SessionNode& n) {
  return n.content.is_object() && n.content.contains("tool_call_id");
}

}  // namespace

std::size_t estimate_tokens(const nlohmann::json& payload) {
  // 与 ContextCompactorImpl::count_tokens 同口径（4 chars ≈ 1 token，向上取整）。
  const std::string text = payload.is_string() ? payload.get<std::string>() : payload.dump();
  return (text.size() + 3) / 4;
}

std::string render_summary_message(const std::string& summary) {
  std::string out;
  out.reserve(kCompactionSummaryPrefix.size() + summary.size() +
              kCompactionSummarySuffix.size());
  out.append(kCompactionSummaryPrefix);
  out.append(summary);
  out.append(kCompactionSummarySuffix);
  return out;
}

std::string render_branch_summary_message(const std::string& summary) {
  std::string out;
  out.reserve(kBranchSummaryPrefix.size() + summary.size() +
              kBranchSummarySuffix.size());
  out.append(kBranchSummaryPrefix);
  out.append(summary);
  out.append(kBranchSummarySuffix);
  return out;
}

std::string build_summary_prompt(const std::vector<nlohmann::json>& projection) {
  std::string prompt =
      "Summarize the conversation above for continuation. Use these sections:\n"
      "Goal:\n"
      "Constraints:\n"
      "Progress:\n"
      "Decisions:\n"
      "Next Steps:\n"
      "Files read:\n"
      "Files modified:\n"
      "Keep it under 2000 characters. Do not invent facts.\n\n"
      "--- conversation ---\n";
  for (const auto& m : projection) {
    const std::string role = m.is_object() && m.contains("role") && m["role"].is_string()
                                 ? m["role"].get<std::string>()
                                 : std::string{"unknown"};
    const std::string content =
        m.is_object() && m.contains("content")
            ? (m["content"].is_string() ? m["content"].get<std::string>()
                                        : m["content"].dump())
            : std::string{};
    prompt += role + ": " + content + "\n";
  }
  return prompt;
}

CutPoint select_cut_point(const std::vector<SessionNode>& path,
                          std::size_t keep_recent_tokens) {
  if (path.empty()) return {};
  if (keep_recent_tokens == 0) return {};

  std::size_t accumulated = 0;
  for (std::size_t i = path.size(); i-- > 0;) {
    const SessionNode& n = path[i];
    if (!is_message_entry(n)) continue;

    accumulated += estimate_tokens(n.content);
    if (accumulated < keep_recent_tokens) continue;

    // 已达保留量 ⇒ 从当前位置向前找**合法切点**（白名单 + tool 边界）。
    if (i == 0) return {};  // 切点 = 第一条 ⇒ 等于没压缩
    const std::string role = entry_role(n);
    if (role != "user" && role != "assistant") continue;  // tool result 不可切
    if (has_tool_call_id(n)) continue;                    // 同上（防御）
    // 带 tool_calls 的 assistant 可切：它的 result 紧随其后，会一起保留。
    return CutPoint{n.id};
  }
  return {};
}

}  // namespace agenticdsl::compaction
