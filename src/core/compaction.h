// src/core/compaction.h
// 功能描述：压缩 v2 的纯函数集合（ADR-0079 v1.3 D12/D13 + Pi #22 / #24 / #25）
//          - 摘要消息的前缀/后缀模板（照抄 Pi `messages.ts:11-24`，固定不可配）
//          - 摘要 prompt 模板（固定分段：Goal / Constraints / Progress / ...）
//          - token 估算（与 `ContextCompactorImpl::count_tokens` 同口径：4 chars ≈ 1 token）
//          - 切点选择（尾部累计到 keepRecentTokens + 白名单 + tool 边界保护）
// 设计依据：docs/adr/adr-0079-v1-3-amendment-append-only-compaction.md §二 D12/D13
// 作者：HydraForge compaction-v2 change
// 最后修改日期：2026-12-01
#pragma once

#include "core/session_manager.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "nlohmann/json.hpp"

namespace agenticdsl::compaction {

/// 摘要消息前缀（Pi `COMPACTION_SUMMARY_PREFIX`）。**固定**：改变它会让历史摘要不可比。
inline constexpr std::string_view kCompactionSummaryPrefix =
    "The conversation history before this point was compacted into the following summary:\n\n"
    "<summary>\n";
inline constexpr std::string_view kCompactionSummarySuffix = "\n</summary>";
inline constexpr std::string_view kBranchSummaryPrefix =
    "The following is a summary of a branch that this conversation came back from:\n\n"
    "<summary>\n";
inline constexpr std::string_view kBranchSummarySuffix = "</summary>";

/// 压缩阈值所需的 reserve（Pi 默认 16384）：`contextWindow - reserveTokens`。
inline constexpr std::int64_t kDefaultReserveTokens = 16384;
/// 保留区目标大小（Pi 默认 20000）：切点从尾部累计到此值。
inline constexpr std::size_t kDefaultKeepRecentTokens = 20000;
/// 摘要正文上限（ADR D16 S1）：保证单条 entry 远小于 `PIPE_BUF`。
inline constexpr std::size_t kMaxSummaryBytes = 2048;

/// 一条消息 / entry 载荷的 token 估算（chars / 4，向上取整）。
std::size_t estimate_tokens(const nlohmann::json& payload);

/// 把摘要正文渲染成**进入上下文的 user 消息正文**（带固定前后缀）。
std::string render_summary_message(const std::string& summary);
/// 分支摘要的同构渲染（不同的前缀/后缀）。
std::string render_branch_summary_message(const std::string& summary);

/// 摘要 prompt（固定分段模板；输入是**投影视图**的 JSON 序列，见 INV-2）。
std::string build_summary_prompt(const std::vector<nlohmann::json>& projection);

/// 切点选择结果：`first_kept_entry_id` 为空 = 放弃本次压缩。
struct CutPoint {
  std::string first_kept_entry_id;
};

/// 从链尾向前累计到 `keep_recent_tokens` 选择切点。
///
/// 合法性：`type == "message"` ∧ `role ∈ {user, assistant}` ∧ 不含 `tool_call_id`
/// ∧ 该 entry 不能是「tool result 的配对 call 之后」的断点（切点落在带 `tool_calls` 的
/// assistant **上**是合法的 —— 它的 result 紧随其后，会一起保留）。
/// 找不到合法切点、或切点就是 path 的第一条 ⇒ 返回空（放弃压缩，避免零收益）。
CutPoint select_cut_point(const std::vector<SessionNode>& path,
                          std::size_t keep_recent_tokens);

}  // namespace agenticdsl::compaction
