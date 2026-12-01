// tests/test_compaction_cut_point.cpp
// 功能描述：压缩 v2 的纯函数契约（ADR-0079 v1.3 D12/D13 + Pi #22 / #24 / #25）
//          - 切点：尾部累计到 keepRecentTokens；白名单；不切在 tool result 上
//          - 摘要模板：固定前后缀 + 固定分段 prompt
// 设计依据：openspec/changes/2026-12-01-compaction-v2-adr0079/specs/compaction-v2/spec.md
// 作者：HydraForge compaction-v2 change
// 最后修改日期：2026-12-01
#include <catch_amalgamated.hpp>

#include <string>
#include <vector>

#include <core/compaction.h>
#include <core/session_manager.h>

using agenticdsl::SessionNode;
namespace cp = agenticdsl::compaction;

namespace {

SessionNode msg(const std::string& id, const std::string& role,
                std::size_t chars, const std::string& parent = "") {
  SessionNode n;
  n.id = id;
  n.parent_id = parent;
  n.branch_id = "main";
  n.content = {{"role", role}, {"content", std::string(chars, 'x')}};
  return n;
}

}  // namespace

TEST_CASE("estimate_tokens uses 4 chars per token (ceil)",
          "[compaction][estimate]") {
  REQUIRE(cp::estimate_tokens(nlohmann::json(std::string(4, 'a'))) == 1);
  REQUIRE(cp::estimate_tokens(nlohmann::json(std::string(5, 'a'))) == 2);
  REQUIRE(cp::estimate_tokens(nlohmann::json(std::string(8, 'a'))) == 2);
}

TEST_CASE("summary message renders with the fixed prefix and suffix",
          "[compaction][template]") {
  const std::string rendered = cp::render_summary_message("BODY");
  REQUIRE(rendered.rfind(std::string(cp::kCompactionSummaryPrefix), 0) == 0);
  REQUIRE(rendered.find("BODY") != std::string::npos);
  REQUIRE(rendered.size() >
          cp::kCompactionSummaryPrefix.size() + cp::kCompactionSummarySuffix.size());
  REQUIRE(rendered.compare(rendered.size() - cp::kCompactionSummarySuffix.size(),
                           cp::kCompactionSummarySuffix.size(),
                           cp::kCompactionSummarySuffix) == 0);
}

TEST_CASE("branch summary uses its own prefix",
          "[compaction][template][branch]") {
  const std::string rendered = cp::render_branch_summary_message("BODY");
  REQUIRE(rendered.rfind(std::string(cp::kBranchSummaryPrefix), 0) == 0);
  REQUIRE(rendered.compare(rendered.size() - cp::kBranchSummarySuffix.size(),
                           cp::kBranchSummarySuffix.size(),
                           cp::kBranchSummarySuffix) == 0);
}

TEST_CASE("summary prompt uses the fixed section template",
          "[compaction][template][prompt]") {
  std::vector<nlohmann::json> proj = {
      {{"role", "user"}, {"content", "hello"}},
      {{"role", "assistant"}, {"content", "world"}}};
  const std::string prompt = cp::build_summary_prompt(proj);
  for (const char* section :
       {"Goal:", "Constraints:", "Progress:", "Decisions:", "Next Steps:",
        "Files read:", "Files modified:"}) {
    REQUIRE(prompt.find(section) != std::string::npos);
  }
  REQUIRE(prompt.find("user: hello") != std::string::npos);
  REQUIRE(prompt.find("assistant: world") != std::string::npos);
}

TEST_CASE("cut point accumulates from the tail to keepRecentTokens",
          "[compaction][cut][tail]") {
  // 三条消息各 10000 token（40000 chars），keep = 20000 ⇒ 切点在倒数第三条
  std::vector<SessionNode> path = {
      msg("m1", "user", 40000), msg("m2", "assistant", 40000),
      msg("m3", "user", 40000), msg("m4", "assistant", 40000),
      msg("m5", "user", 40000)};
  // 尾部累计：m5=10000 <20000；m4=20000 ⇒ 切点 = m4
  const auto cut = cp::select_cut_point(path, 20000);
  REQUIRE(cut.first_kept_entry_id == "m4");
}

TEST_CASE("cut point never lands on a tool result",
          "[compaction][cut][tool-boundary]") {
  std::vector<SessionNode> path = {
      msg("u1", "user", 4000),
      msg("a1", "assistant", 4000),  // 带 tool_calls 的 assistant
      msg("t1", "tool", 40000),      // 超大 tool result
      msg("a2", "assistant", 4000)};
  path[1].content["tool_calls"] = nlohmann::json::array({{{"id", "call_1"}}});
  path[2].content["tool_call_id"] = "call_1";

  // keep = 8000：尾部 a2(1000) + t1(10000) 已过阈值 ⇒ 但 t1 是 tool ⇒ 前移到 a1
  const auto cut = cp::select_cut_point(path, 8000);
  REQUIRE(cut.first_kept_entry_id == "a1");
}

TEST_CASE("cut point is abandoned when it would be the first entry",
          "[compaction][cut][noop]") {
  std::vector<SessionNode> path = {msg("m1", "user", 40000)};
  const auto cut = cp::select_cut_point(path, 1000);
  REQUIRE(cut.first_kept_entry_id.empty());
}

TEST_CASE("cut point ignores non-message entries when accumulating",
          "[compaction][cut][non-message]") {
  SessionNode usage;
  usage.id = "u1";
  usage.branch_id = "main";
  usage.type = "usage";
  usage.content = nullptr;
  usage.meta = {{"usage", {{"prompt_tokens", 9999}}}};

  std::vector<SessionNode> path = {
      msg("m1", "user", 4000), msg("m2", "assistant", 4000), usage,
      msg("m3", "user", 4000)};
  // keep = 4000：尾部 m3(1000) + usage(不计) + m2(1000) + m1(1000) ⇒ 累计 3000 < 4000
  // ⇒ 无合法切点（m1 是第一条）⇒ 放弃
  const auto cut = cp::select_cut_point(path, 4000);
  REQUIRE(cut.first_kept_entry_id.empty());

  // keep = 2000 ⇒ 切点 = m2（累计 m3+m2 = 2000）
  const auto cut2 = cp::select_cut_point(path, 2000);
  REQUIRE(cut2.first_kept_entry_id == "m2");
}

TEST_CASE("iterative compaction moves the cut point forward",
          "[compaction][cut][iterative]") {
  std::vector<SessionNode> path = {
      msg("m1", "user", 4000), msg("m2", "assistant", 4000),
      msg("m3", "user", 4000), msg("m4", "assistant", 4000)};
  // 第一次压缩：keep = 1000（每条消息 1000 token）⇒ 切点在 m4
  const auto first = cp::select_cut_point(path, 1000);
  REQUIRE(first.first_kept_entry_id == "m4");

  // 第二次压缩的输入是「上一轮保留区起」的切片 ⇒ 切点只会更靠后（或放弃）
  std::vector<SessionNode> retained;
  for (const auto& n : path) {
    if (n.id == first.first_kept_entry_id) retained.push_back(n);
  }
  retained.push_back(msg("m5", "user", 4000));
  const auto second = cp::select_cut_point(retained, 1000);
  REQUIRE(second.first_kept_entry_id == "m5");
}
