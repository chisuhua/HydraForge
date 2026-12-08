// tests/test_session_compaction_entries.cpp
// 功能描述：压缩 v2 的会话层契约（ADR-0079 v1.3 D11/D12/D13）
//          - entry 类型与载荷分离（消息行逐字节不变 / 老文件零迁移）
//          - 表驱动投影（摘要置顶、跳过被压缩区、context_edit 只改投影、非消息类型不进上下文）
//          - 压缩只追加（V1 / V4）
// 设计依据：openspec/changes/2026-12-01-compaction-v2-adr0079/specs/compaction-v2/spec.md
// 作者：HydraForge compaction-v2 change
// 最后修改日期：2026-12-01
#include <catch_amalgamated.hpp>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include <core/compaction.h>
#include <core/session_manager.h>
#include <agenticdsl/contract/model_catalog.h>
#include "test_helpers/mock_bus.h"

namespace fs = std::filesystem;
using agenticdsl::CompactionSpec;
using agenticdsl::SessionManager;
using agenticdsl::SessionNode;

namespace {

struct TempDir {
  fs::path path;
  explicit TempDir(const std::string& tag) {
    static std::atomic<int> counter{0};
    path = fs::temp_directory_path() /
           ("hydra_compaction_" + tag + "_" + std::to_string(counter.fetch_add(1)) +
            "_" + std::to_string(std::rand()));
    fs::remove_all(path);
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

std::string append_msg(SessionManager& mgr, const std::string& parent,
                       const std::string& role, const std::string& text) {
  SessionNode n;
  n.id = mgr.next_node_id();
  n.parent_id = parent;
  n.branch_id = "main";
  n.content = {{"role", role}, {"content", text}};
  mgr.flush_append(n);
  return n.id;
}

std::size_t count_lines(const fs::path& file) {
  std::ifstream in(file);
  std::size_t n = 0;
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty()) ++n;
  }
  return n;
}

std::vector<std::string> contents(const std::vector<nlohmann::json>& msgs) {
  std::vector<std::string> out;
  for (const auto& m : msgs) {
    out.push_back(m.is_object() && m.contains("content") && m["content"].is_string()
                      ? m["content"].get<std::string>()
                      : std::string{"<non-string>"});
  }
  return out;
}

}  // namespace

// ==================== D11：entry 类型与载荷分离 ====================

TEST_CASE("message entry serializes without type/meta keys",
          "[compaction][d11][serialization]") {
  SessionNode n;
  n.id = "node_1";
  n.parent_id = "";
  n.branch_id = "main";
  n.content = {{"role", "user"}, {"content", "hi"}};
  const auto j = n.to_json();
  REQUIRE(j.size() == 4);
  REQUIRE_FALSE(j.contains("type"));
  REQUIRE_FALSE(j.contains("meta"));
}

TEST_CASE("non-message entry round-trips type and meta",
          "[compaction][d11][serialization]") {
  TempDir tmp("roundtrip");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto id = mgr.append_usage_entry(
      nlohmann::json{{"kind", "compaction"}, {"usage", {{"prompt_tokens", 12}}}});
  REQUIRE_FALSE(id.empty());

  SessionManager mgr2(tmp.path);
  mgr2.open("s");
  const auto loaded = mgr2.load_jsonl();
  REQUIRE(loaded.size() == 1);
  REQUIRE(loaded[0].type == "usage");
  REQUIRE(loaded[0].content.is_null());
  REQUIRE(loaded[0].meta["usage"]["prompt_tokens"].get<int>() == 12);
}

TEST_CASE("legacy file without type is read as message",
          "[compaction][d11][compat][v13]") {
  TempDir tmp("legacy");
  const auto file = tmp.path / "s.jsonl";
  {
    std::ofstream out(file);
    out << R"({"id":"node_1","parent_id":"","branch_id":"main","content":{"role":"user","content":"a"}})" << "\n";
    out << R"({"id":"node_2","parent_id":"node_1","branch_id":"main","content":{"role":"assistant","content":"b"}})" << "\n";
  }
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto loaded = mgr.load_jsonl();
  REQUIRE(loaded.size() == 2);
  for (const auto& n : loaded) {
    REQUIRE(n.type == "message");
    REQUIRE(n.meta.is_null());
  }
}

// ==================== D12：表驱动投影 ====================

TEST_CASE("projection puts summary first and skips the compacted region",
          "[compaction][d12][v5]") {
  TempDir tmp("v5");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "m1");
  const auto m2 = append_msg(mgr, m1, "assistant", "m2");
  const auto m3 = append_msg(mgr, m2, "user", "m3");
  const auto m4 = append_msg(mgr, m3, "assistant", "m4");

  CompactionSpec spec;
  spec.summary = "S";
  spec.first_kept_entry_id = m3;
  spec.tokens_before = 100;
  const auto comp = mgr.append_compaction_entry(spec);
  const auto m5 = append_msg(mgr, comp, "user", "m5");

  const auto proj = mgr.project_context(m5);
  REQUIRE(proj.size() == 4);
  // 摘要置顶（user 角色，带固定前后缀）
  REQUIRE(proj[0]["role"].get<std::string>() == "user");
  REQUIRE(proj[0]["content"].get<std::string>().find("m3") == std::string::npos);
  REQUIRE(proj[1]["content"].get<std::string>() == "m3");
  REQUIRE(proj[2]["content"].get<std::string>() == "m4");
  REQUIRE(proj[3]["content"].get<std::string>() == "m5");

  // 原始链仍完整（/tree 与回放用）
  const auto raw = mgr.build_context_entries(m5);
  // 链：m1 → m2 → m3 → m4 → compaction → m5 ⇒ 6 条
  REQUIRE(raw.size() == 6);
  REQUIRE(raw[0].id == m1);
}

TEST_CASE("summary message is user role with fixed prefix and suffix",
          "[compaction][d12][v5a]") {
  TempDir tmp("v5a");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "hello");
  CompactionSpec spec;
  spec.summary = "SUMMARY-BODY";
  spec.first_kept_entry_id = m1;
  const auto comp = mgr.append_compaction_entry(spec);

  const auto proj = mgr.project_context(comp);
  REQUIRE(proj.size() == 2);
  REQUIRE(proj[0]["role"].get<std::string>() == "user");
  const std::string text = proj[0]["content"].get<std::string>();
  REQUIRE(text.rfind(std::string(agenticdsl::compaction::kCompactionSummaryPrefix), 0) == 0);
  REQUIRE(text.size() >= agenticdsl::compaction::kCompactionSummarySuffix.size());
  REQUIRE(text.compare(text.size() - agenticdsl::compaction::kCompactionSummarySuffix.size(),
                       agenticdsl::compaction::kCompactionSummarySuffix.size(),
                       agenticdsl::compaction::kCompactionSummarySuffix) == 0);
  REQUIRE(text.find("SUMMARY-BODY") != std::string::npos);
}

TEST_CASE("system snapshot precedes the summary",
          "[compaction][d12][v5b]") {
  TempDir tmp("v5b");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "hello");
  CompactionSpec spec;
  spec.summary = "S";
  spec.first_kept_entry_id = m1;
  spec.system_message = "SYS-SNAPSHOT";
  const auto comp = mgr.append_compaction_entry(spec);

  const auto proj = mgr.project_context(comp);
  REQUIRE(proj.size() == 3);
  REQUIRE(proj[0]["role"].get<std::string>() == "system");
  REQUIRE(proj[0]["content"].get<std::string>() == "SYS-SNAPSHOT");
  REQUIRE(proj[1]["role"].get<std::string>() == "user");
}

TEST_CASE("usage / model_change / session_meta do not enter the context",
          "[compaction][d12][v6]") {
  TempDir tmp("v6");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "hello");
  const auto u = mgr.append_usage_entry(nlohmann::json{{"usage", {{"prompt_tokens", 7}}}});
  const auto mc = mgr.append_model_change_entry("deepseek", "deepseek-chat");
  SessionNode meta;
  meta.id = mgr.next_node_id();
  meta.parent_id = mc;
  meta.branch_id = "main";
  meta.content = {{"type", "session_meta"}, {"name", "my-session"}};
  mgr.flush_append(meta);
  const auto m2 = append_msg(mgr, meta.id, "assistant", "world");

  const auto proj = mgr.project_context(m2);
  REQUIRE(contents(proj) == std::vector<std::string>{"hello", "world"});
  (void)u;
}

TEST_CASE("context_edit rewrites the projection only",
          "[compaction][d12][v7a]") {
  TempDir tmp("v7a");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "original");
  const auto edit = mgr.append_context_edit_entry(
      m1, nlohmann::json{{"content", "EDITED"}});
  const auto m2 = append_msg(mgr, edit, "assistant", "reply");

  const auto proj = mgr.project_context(m2);
  REQUIRE(contents(proj) == std::vector<std::string>{"EDITED", "reply"});

  // 原始 entry 不变（INV-3）
  const auto raw = mgr.build_context_entries(m2);
  bool found_original = false;
  for (const auto& n : raw) {
    if (n.id == m1) {
      REQUIRE(n.content["content"].get<std::string>() == "original");
      found_original = true;
    }
  }
  REQUIRE(found_original);
}

TEST_CASE("context_edit with null replacement drops the target",
          "[compaction][d12][v7a][drop]") {
  TempDir tmp("v7a_drop");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "secret");
  const auto edit = mgr.append_context_edit_entry(m1, nullptr);
  const auto m2 = append_msg(mgr, edit, "assistant", "reply");

  const auto proj = mgr.project_context(m2);
  REQUIRE(contents(proj) == std::vector<std::string>{"reply"});
}

TEST_CASE("the later context_edit for the same target wins",
          "[compaction][d12][v12]") {
  TempDir tmp("v12");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "original");
  const auto e1 = mgr.append_context_edit_entry(m1, nlohmann::json{{"content", "FIRST"}});
  const auto e2 = mgr.append_context_edit_entry(m1, nlohmann::json{{"content", "SECOND"}});
  const auto m2 = append_msg(mgr, e2, "assistant", "reply");

  const auto proj = mgr.project_context(m2);
  REQUIRE(contents(proj) == std::vector<std::string>{"SECOND", "reply"});
  (void)e1;
}

TEST_CASE("unreachable first_kept_entry_id leaves an empty retention region",
          "[compaction][d12][v10]") {
  TempDir tmp("v10");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "m1");
  const auto m2 = append_msg(mgr, m1, "assistant", "m2");
  CompactionSpec spec;
  spec.summary = "S";
  spec.first_kept_entry_id = "node_does_not_exist";
  const auto comp = mgr.append_compaction_entry(spec);
  const auto m3 = append_msg(mgr, comp, "user", "m3");

  const auto proj = mgr.project_context(m3);
  // 摘要 + m3（保留区为空 ⇒ m1/m2 不进投影）
  REQUIRE(proj.size() == 2);
  REQUIRE(proj[1]["content"].get<std::string>() == "m3");
  (void)m2;
}

TEST_CASE("first_kept_entry_id pointing at a non-message entry keeps later messages",
          "[compaction][d12][v11]") {
  TempDir tmp("v11");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "m1");
  const auto u = mgr.append_usage_entry(nlohmann::json{{"usage", {{"prompt_tokens", 3}}}});
  const auto m2 = append_msg(mgr, u, "assistant", "m2");
  CompactionSpec spec;
  spec.summary = "S";
  spec.first_kept_entry_id = u;  // 指向 usage（非消息）
  const auto comp = mgr.append_compaction_entry(spec);
  const auto m3 = append_msg(mgr, comp, "user", "m3");

  const auto proj = mgr.project_context(m3);
  REQUIRE(contents(proj).size() == 3);  // 摘要 + m2 + m3
  REQUIRE(proj[1]["content"].get<std::string>() == "m2");
  REQUIRE(proj[2]["content"].get<std::string>() == "m3");
  (void)m1;
}

TEST_CASE("iterative compaction yields exactly one summary",
          "[compaction][d12][v9]") {
  TempDir tmp("v9");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "m1");
  CompactionSpec s1;
  s1.summary = "FIRST";
  s1.first_kept_entry_id = m1;
  const auto c1 = mgr.append_compaction_entry(s1);
  const auto m2 = append_msg(mgr, c1, "user", "m2");
  CompactionSpec s2;
  s2.summary = "SECOND";
  s2.first_kept_entry_id = m2;
  const auto c2 = mgr.append_compaction_entry(s2);
  const auto m3 = append_msg(mgr, c2, "assistant", "m3");

  const auto proj = mgr.project_context(m3);
  std::size_t summary_count = 0;
  for (const auto& msg : proj) {
    const std::string text = msg["content"].get<std::string>();
    if (text.find("<summary>") != std::string::npos) ++summary_count;
    REQUIRE(text.find("FIRST") == std::string::npos);
  }
  REQUIRE(summary_count == 1);
  REQUIRE(proj.front()["content"].get<std::string>().find("SECOND") != std::string::npos);
}

TEST_CASE("branch_summary enters the new branch context as a user message",
          "[compaction][d12][v21]") {
  TempDir tmp("v21");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "m1");
  // 换枝点 = m1；被弃路径的叶记为 m1（测试只关心形状与投影）
  const auto bs = mgr.append_branch_summary_entry(m1, "ABANDONED-BRANCH", nullptr, m1);
  const auto m2 = append_msg(mgr, bs, "user", "after-switch");

  const auto proj = mgr.project_context(m2);
  REQUIRE(proj.size() == 3);
  REQUIRE(proj[1]["role"].get<std::string>() == "user");
  REQUIRE(proj[1]["content"].get<std::string>().find("ABANDONED-BRANCH") != std::string::npos);
  REQUIRE(proj[2]["content"].get<std::string>() == "after-switch");
}

TEST_CASE("thinking_level entry does not enter the context and is a known type",
          "[compaction][d12][pi-17][thinking-level]") {
  // Pi #17：`thinking_level` MUST 是**已知**类型（不进「未知 type ⇒ 跳过 + 告警」分支）
  // 且不进模型上下文（与 `model_change` / `usage` 同口径）。
  TempDir tmp("thinklvl");
  SessionManager mgr(tmp.path);
  auto bus = std::make_shared<agenticdsl::test::MockBus>();
  mgr.set_bus(bus);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "hello");
  const auto tl = mgr.append_thinking_level_entry(agenticdsl::ThinkingLevel::high);
  const auto m2 = append_msg(mgr, tl, "assistant", "world");

  const auto proj = mgr.project_context(m2);
  // 不进上下文
  REQUIRE(contents(proj) == std::vector<std::string>{"hello", "world"});
  // 已知类型 ⇒ **不**产生 unknown_type 告警
  REQUIRE(bus->count("session.entry.unknown_type") == 0);
  (void)m1;
}

TEST_CASE("unknown entry type is skipped and reported",
          "[compaction][d12][unknown]") {
  TempDir tmp("unknown");
  SessionManager mgr(tmp.path);
  auto bus = std::make_shared<agenticdsl::test::MockBus>();
  mgr.set_bus(bus);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "hello");
  const auto weird = mgr.append_typed_entry("from_the_future", nlohmann::json{{"x", 1}});
  const auto m2 = append_msg(mgr, weird, "assistant", "world");

  const auto proj = mgr.project_context(m2);
  REQUIRE(contents(proj) == std::vector<std::string>{"hello", "world"});
  REQUIRE(bus->count("session.entry.unknown_type") == 1);
  (void)m1;
}

TEST_CASE("content-level session_meta (rename shape) never enters the context",
          "[compaction][d12][compat][rename]") {
  TempDir tmp("meta_compat");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "hello");
  mgr.rename_session("my-session");
  const auto leaf = mgr.last_entry_id();
  const auto proj = mgr.project_context(leaf);
  REQUIRE(contents(proj) == std::vector<std::string>{"hello"});
  (void)m1;
}

// ==================== V1 / V4：压缩只追加 ====================

TEST_CASE("compaction only appends and keeps every original entry",
          "[compaction][v1][v4]") {
  TempDir tmp("append_only");
  const auto file = tmp.path / "s.jsonl";
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "m1");
  const auto m2 = append_msg(mgr, m1, "assistant", "m2");
  const auto before = count_lines(file);

  CompactionSpec spec;
  spec.summary = "S";
  spec.first_kept_entry_id = m2;
  spec.tokens_before = 42;
  const auto comp = mgr.append_compaction_entry(spec);
  const auto after = count_lines(file);

  REQUIRE(after == before + 1);
  const auto loaded = mgr.load_jsonl();
  REQUIRE(loaded.size() == before + 1);
  bool found_m1 = false;
  for (const auto& n : loaded) {
    if (n.id == m1) found_m1 = true;
  }
  REQUIRE(found_m1);
  REQUIRE(comp == loaded.back().id);
}

TEST_CASE("old readers degrade to the full raw history",
          "[compaction][v14]") {
  TempDir tmp("v14");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto m1 = append_msg(mgr, "", "user", "m1");
  const auto m2 = append_msg(mgr, m1, "assistant", "m2");
  CompactionSpec spec;
  spec.summary = "S";
  spec.first_kept_entry_id = m2;
  mgr.append_compaction_entry(spec);

  // 模拟「老读取器」：只按 content.is_object() 过滤（chat_session.cpp 的旧逻辑）
  SessionManager mgr2(tmp.path);
  mgr2.open("s");
  std::vector<std::string> seen;
  for (const auto& n : mgr2.load_jsonl()) {
    if (n.content.is_object()) {
      seen.push_back(n.content["content"].get<std::string>());
    }
  }
  REQUIRE(seen == std::vector<std::string>{"m1", "m2"});
}
