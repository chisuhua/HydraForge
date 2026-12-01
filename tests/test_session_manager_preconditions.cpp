// tests/test_session_manager_preconditions.cpp
// 功能描述：压缩 v2 的前置修复包（ADR-0079 v1.3 D17 P1 / P2 + D15 退役）
//          - 跨进程重开同一 session 后 id 不重用（V16）
//          - 多叶分支时叶 = 文件序最后一条（V17）
//          - append_to_branch 支持显式 parent
//          - compact() 拒绝执行（D15）
// 设计依据：openspec/changes/2026-12-01-compaction-v2-adr0079/
// 作者：HydraForge compaction-v2 change
// 最后修改日期：2026-12-01
#include <catch_amalgamated.hpp>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include <core/session_manager.h>

namespace fs = std::filesystem;
using agenticdsl::SessionManager;
using agenticdsl::SessionNode;

namespace {
struct TempDir {
  fs::path path;
  explicit TempDir(const std::string& tag) {
    static std::atomic<int> counter{0};
    path = fs::temp_directory_path() /
           ("hydra_precond_" + tag + "_" + std::to_string(counter.fetch_add(1)) + "_" +
            std::to_string(std::rand()));
    fs::remove_all(path);
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

std::string append_msg(SessionManager& mgr, const std::string& parent,
                       const std::string& text, const std::string& branch = "main") {
  SessionNode n;
  n.id = mgr.next_node_id();
  n.parent_id = parent;
  n.branch_id = branch;
  n.content = {{"role", "user"}, {"content", text}};
  mgr.flush_append(n);
  return n.id;
}
}  // namespace

TEST_CASE("reopening a session never reuses node ids",
          "[session-manager][p1][v16]") {
  TempDir tmp("p1_node");
  std::string first_id;
  std::string second_id;
  {
    SessionManager mgr(tmp.path);
    mgr.open("s");
    first_id = append_msg(mgr, "", "a");
    second_id = append_msg(mgr, first_id, "b");
    REQUIRE(first_id == "node_1");
    REQUIRE(second_id == "node_2");
  }
  // 新进程视角
  SessionManager mgr2(tmp.path);
  mgr2.open("s");
  const auto loaded = mgr2.load_jsonl();
  REQUIRE(loaded.size() == 2);
  const std::string next = mgr2.next_node_id();
  REQUIRE(next != first_id);
  REQUIRE(next != second_id);
  REQUIRE(next == "node_3");
}

TEST_CASE("reopening a session never reuses branch ids",
          "[session-manager][p1][v16]") {
  TempDir tmp("p1_branch");
  std::string branch_id;
  {
    SessionManager mgr(tmp.path);
    mgr.open("s");
    const auto n1 = append_msg(mgr, "", "a");
    branch_id = mgr.fork(n1, "explore");
    REQUIRE(branch_id == "branch_1");
  }
  SessionManager mgr2(tmp.path);
  mgr2.open("s");
  mgr2.load_jsonl();
  const std::string next = mgr2.next_branch_id();
  REQUIRE(next != branch_id);
  REQUIRE(next == "branch_2");
}

TEST_CASE("branch leaf is the last entry in file order",
          "[session-manager][p2][v17]") {
  TempDir tmp("p2");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto root = append_msg(mgr, "", "root");
  // 同一分支上故意造两个「无子节点」的 entry：先 n_a 后 n_b，两者都是 root 的子节点
  const auto a = append_msg(mgr, root, "a");
  const auto b = append_msg(mgr, root, "b");
  // 文件序：root, a, b ⇒ 叶必须是 b（旧实现扫 unordered_map，结果不确定）
  REQUIRE(mgr.get_branch_leaf("main") == b);

  const auto leaf_node = mgr.get_branch_leaf_node("main");
  REQUIRE(leaf_node.has_value());
  REQUIRE(leaf_node->second.id == b);
  (void)a;
}

TEST_CASE("append_to_branch honours an explicit parent",
          "[session-manager][p2][explicit-parent]") {
  TempDir tmp("p2_explicit");
  SessionManager mgr(tmp.path);
  mgr.open("s");
  const auto root = append_msg(mgr, "", "root");
  const auto other = append_msg(mgr, root, "other");

  const auto child = mgr.append_to_branch("explicit", root);
  const auto loaded = mgr.load_jsonl();
  bool found = false;
  for (const auto& n : loaded) {
    if (n.id == child) {
      REQUIRE(n.parent_id == root);
      found = true;
    }
  }
  REQUIRE(found);
  (void)other;
}

TEST_CASE("compact() refuses to rewrite the file",
          "[session-manager][d15][deprecated]") {
  TempDir tmp("d15");
  const auto file = tmp.path / "s.jsonl";
  SessionManager mgr(tmp.path);
  mgr.open("s");
  append_msg(mgr, "", "a");

  std::ifstream in_before(file);
  const std::string before((std::istreambuf_iterator<char>(in_before)),
                           std::istreambuf_iterator<char>());
  in_before.close();

  REQUIRE_THROWS_AS(mgr.compact(), std::runtime_error);

  std::ifstream in_after(file);
  const std::string after((std::istreambuf_iterator<char>(in_after)),
                          std::istreambuf_iterator<char>());
  REQUIRE(after == before);
  REQUIRE_FALSE(fs::exists(tmp.path / "s.jsonl.backup"));
}
