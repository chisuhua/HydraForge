#include <catch_amalgamated.hpp>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <core/session_manager.h>
#include "test_helpers/mock_bus.h"

namespace fs = std::filesystem;

namespace {
fs::path make_temp_dir() {
  static std::atomic<int> counter{0};
  fs::path base = fs::temp_directory_path() /
                  ("hydra_session_rename_" + std::to_string(counter.fetch_add(1)) +
                   "_" + std::to_string(std::rand()));
  fs::remove_all(base);
  fs::create_directories(base);
  return base;
}

/// 追加一条消息节点（返回它的 id）。
std::string append_message(agenticdsl::SessionManager& mgr,
                            const std::string& parent,
                            const std::string& text) {
  agenticdsl::SessionNode node;
  node.id = mgr.next_node_id();
  node.parent_id = parent;
  node.branch_id = "main";
  node.content = nlohmann::json{{"role", "user"}, {"text", text}};
  mgr.flush_append(node);
  return node.id;
}

/// 找到改名节点（content.type == "session_meta"）。
const agenticdsl::SessionNode* find_meta_node(
    const std::vector<agenticdsl::SessionNode>& nodes) {
  for (const auto& n : nodes) {
    if (n.content.value("type", "") == "session_meta") return &n;
  }
  return nullptr;
}
}  // namespace

TEST_CASE("rename_session persists name to JSONL", "[session-manager][rename]") {
  const auto dir = make_temp_dir();
  agenticdsl::SessionManager mgr(dir);
  mgr.open("test-sess");
  mgr.rename_session("my-debug-session");
  mgr.flush_append(agenticdsl::SessionNode{
      mgr.next_node_id(), "", "main",
      nlohmann::json{{"role", "user"}, {"text", "hello"}}});

  agenticdsl::SessionManager mgr2(dir);
  mgr2.open("test-sess");
  auto nodes = mgr2.load_jsonl();
  bool found = false;
  for (const auto& n : nodes) {
    if (n.content.value("type", "") == "session_meta" &&
        n.content.value("name", "") == "my-debug-session") {
      found = true;
      break;
    }
  }
  REQUIRE(found);
  fs::remove_all(dir);
}

TEST_CASE("rename_session with empty name is a no-op", "[session-manager][rename]") {
  const auto dir = make_temp_dir();
  agenticdsl::SessionManager mgr(dir);
  mgr.open("test-sess");
  mgr.rename_session("");
  mgr.flush_append(agenticdsl::SessionNode{
      mgr.next_node_id(), "", "main",
      nlohmann::json{{"role", "user"}, {"text", "hello"}}});

  agenticdsl::SessionManager mgr2(dir);
  mgr2.open("test-sess");
  auto nodes = mgr2.load_jsonl();
  for (const auto& n : nodes) {
    REQUIRE(n.content.value("type", "") != "session_meta");
  }
  fs::remove_all(dir);
}

// ==== D17 P3：改名节点必须是链节点（否则整段历史在恢复时消失）====

TEST_CASE("rename_session keeps the message chain intact",
          "[session-manager][rename][chain]") {
  const auto dir = make_temp_dir();
  agenticdsl::SessionManager mgr(dir);
  mgr.open("test-sess");
  const std::string n1 = append_message(mgr, "", "first");
  const std::string n2 = append_message(mgr, n1, "second");

  mgr.rename_session("my-debug-session");

  // ⚠️ list_all_nodes() 按值返回 ⇒ 必须拷快照再取地址（对临时 vector 取元素地址会悬垂）
  const auto nodes = mgr.list_all_nodes();
  const auto* meta = find_meta_node(nodes);
  REQUIRE(meta != nullptr);
  // 改名节点必须挂在原叶上（parent_id 为空 = 独立根 ⇒ 链被截断）
  REQUIRE(meta->parent_id == n2);
  REQUIRE(meta->branch_id == "main");

  // 沿链回溯：原消息 MUST NOT 丢
  const auto ctx = mgr.build_context_entries(meta->id);
  REQUIRE(ctx.size() == 3);
  REQUIRE(ctx[0].content.value("text", "") == "first");
  REQUIRE(ctx[1].content.value("text", "") == "second");
  REQUIRE(ctx[2].content.value("type", "") == "session_meta");
  fs::remove_all(dir);
}

TEST_CASE("rename_session after reload still yields the original messages",
          "[session-manager][rename][chain]") {
  const auto dir = make_temp_dir();
  {
    agenticdsl::SessionManager mgr(dir);
    mgr.open("test-sess");
    const std::string n1 = append_message(mgr, "", "first");
    append_message(mgr, n1, "second");
    mgr.rename_session("my-debug-session");
  }

  // 新进程视角：恢复取「文件序最后一条」为叶 ⇒ 改名节点必须是链上的末端，
  // 否则恢复只得到一条 session_meta 假消息（messages.empty() 为假 ⇒ 误判「恢复成功」）
  agenticdsl::SessionManager mgr2(dir);
  mgr2.open("test-sess");
  const auto loaded = mgr2.load_jsonl();
  REQUIRE(loaded.size() == 3);
  const auto ctx = mgr2.build_context_entries(loaded.back().id);
  REQUIRE(ctx.size() == 3);
  REQUIRE(ctx[0].content.value("text", "") == "first");
  REQUIRE(ctx[1].content.value("text", "") == "second");
  fs::remove_all(dir);
}

TEST_CASE("rename_session emits session.persisted like any other append",
          "[session-manager][rename][event]") {
  const auto dir = make_temp_dir();
  agenticdsl::SessionManager mgr(dir);
  auto bus = std::make_shared<agenticdsl::test::MockBus>();
  mgr.set_bus(bus);
  mgr.open("test-sess");
  append_message(mgr, "", "first");
  REQUIRE(bus->count("session.persisted") == 1);

  mgr.rename_session("my-debug-session");
  REQUIRE(bus->count("session.persisted") == 2);
  const auto* ev = bus->last("session.persisted");
  REQUIRE(ev != nullptr);
  const auto nodes = mgr.list_all_nodes();
  const auto* meta = find_meta_node(nodes);
  REQUIRE(meta != nullptr);
  // args → payload.data；meta → payload.meta（见 EventBuilder）
  REQUIRE(ev->payload.data.value("node_id", std::string{}) == meta->id);
  fs::remove_all(dir);
}
