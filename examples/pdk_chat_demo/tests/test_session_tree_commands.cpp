#include <catch_amalgamated.hpp>

#include <common/tools/command_registry.h>
#include <common/tools/tool_coordinator.h>
#include <common/tools/registry.h>
#include <common/policy/agent_mode_policy.h>
#include <common/policy/approval_callbacks.h>
#include <core/session_manager.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <vector>
#include "agenticdsl/contract/illm_turn.h"
#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/pdk/chat_session.h"
#include "core/engine.h"
#include "commands/command_globals.h"
#include "commands/tree_command.h"
#include "commands/fork_command.h"
#include "commands/branch_command.h"
#include "commands/clone_command.h"
#include "tools/session_fork.h"
#include "tools/session_branch.h"
#include "tools/session_clone.h"

#include <memory>
#include <string>

namespace fs = std::filesystem;

using agenticdsl::AgentModePolicy;
using agenticdsl::ApprovalCallback;
using agenticdsl::CommandRegistry;
using agenticdsl::IExecutionPolicy;
using agenticdsl::SessionManager;
using agenticdsl::make_test_auto_callback;
using agenticdsl::ToolCoordinator;
using agenticdsl::ToolRegistry;

namespace {

/// 读一个会话文件的所有 entry（每行一个 JSON）。
std::vector<nlohmann::json> read_session_entries(const fs::path& file) {
  std::vector<nlohmann::json> entries;
  std::ifstream in(file);
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    auto j = nlohmann::json::parse(line, nullptr, /*allow_exceptions=*/false);
    if (!j.is_discarded()) entries.push_back(j);
  }
  return entries;
}

/// 从命令输出里取「`session <id>`」的 id（`/fork` 与 `/clone` 的输出都是这个形态）。
std::string extract_session_id(const std::string& out) {
  const std::string marker = "session ";
  auto pos = out.find(marker);
  if (pos == std::string::npos) return "";
  pos += marker.size();
  auto end = out.find(' ', pos);
  return out.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
}

/// 摘要 provider：`switch_branch_with_summary()` 会用它生成**分支摘要**。
/// 返回固定文本 ⇒ 摘要路径可测且**不依赖真实 LLM**。
class SummaryProvider : public agenticdsl::ITurnProvider {
 public:
  int calls = 0;
  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&,
                                    std::stop_token) override {
    ++calls;
    agenticdsl::TurnResponse resp;
    resp.ok = true;
    resp.text = "SUMMARY OF ABANDONED BRANCH";
    resp.finish_reason = "stop";
    return resp;
  }
};

/// 一个带 2 条分支的会话（main + fork）。
struct TreeFixture {
  fs::path dir;
  std::unique_ptr<SessionManager> sm;
  std::unique_ptr<agenticdsl::DSLEngine> engine;
  std::shared_ptr<agenticdsl::InMemoryBus> bus;
  ToolRegistry registry;
  std::unique_ptr<hydraforge::pdk::ChatSession> session;
  std::shared_ptr<SummaryProvider> provider;
  std::string fork_branch_id;
  std::string fork_node_id;
  std::string assistant_node_id;   // assistant 角色节点（非 user ⇒ 走「切枝」路径）

  explicit TreeFixture(const std::string& tag) {
    dir = fs::temp_directory_path() / ("session_tree_switch_" + tag);
    fs::remove_all(dir);
    sm = std::make_unique<SessionManager>(dir);
    sm->open("test");
    // 主分支一条消息 → 从它 fork 出第二条分支 → **在 fork 分支上**再写一条
    // （fork 出的分支初始**没有**自己的 entry ⇒ 叶为空 ⇒ 必须追加才有叶）。
    const std::string main_node = sm->append_to_branch("hello from the main branch");
    fork_branch_id = sm->fork(main_node, "explore");
    fork_node_id = sm->append_to_branch("hello from the explore branch");
    // 一条 **assistant** 角色节点（生产形态 `{"role":"assistant",…}`）⇒ 走「切枝」路径。
    {
      agenticdsl::SessionNode node;
      node.id = sm->next_node_id();
      node.parent_id = fork_node_id;
      node.branch_id = fork_branch_id;
      node.content = nlohmann::json{{"role", "assistant"},
                                    {"content", "assistant reply on the explore branch"}};
      sm->flush_append(node);
      assistant_node_id = node.id;
    }
    sm->switch_branch("main");

    engine = std::make_unique<agenticdsl::DSLEngine>(
        std::vector<agenticdsl::ParsedGraph>{});
    bus = std::make_shared<agenticdsl::InMemoryBus>();
    engine->set_interaction_bus(bus);

    hydraforge::pdk::AgentConfig agent_cfg;
    agent_cfg.enable_turn_loop = true;
    hydraforge::pdk::SessionConfig session_cfg;
    session_cfg.persist_dir = "";
    session = std::make_unique<hydraforge::pdk::ChatSession>(
        engine.get(), bus, &registry, agent_cfg, session_cfg,
        nullptr,   // cancellation registry
        nullptr,   // timer
        nullptr,   // input
        nullptr,   // logger
        sm.get());  // session manager（观察者指针）
    provider = std::make_shared<SummaryProvider>();
    session->set_provider(provider);
    // ADR-0091 §二.7.4：能力位（否则 harness run 启动即 fail-fast）。
    session->set_model_capabilities(true);

    pdk_chat_demo::g_session_manager = sm.get();
    pdk_chat_demo::g_command_session = session.get();
  }

  ~TreeFixture() {
    pdk_chat_demo::g_session_manager = nullptr;
    pdk_chat_demo::g_command_session = nullptr;
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
};

}  // namespace

TEST_CASE("/tree /fork /clone commands are registered", "[session-tree]") {
  ToolRegistry registry;
  fs::path dir = fs::temp_directory_path() / "session_tree_test_cmds";
  fs::remove_all(dir);
  SessionManager sm(dir);
  sm.open("test");
  pdk_chat_demo::g_session_manager = &sm;

  pdk_chat_demo::register_session_fork_tool(registry);
  pdk_chat_demo::register_session_branch_tool(registry);
  pdk_chat_demo::register_session_clone_tool(registry);

  auto policy = std::make_shared<AgentModePolicy>();
  ApprovalCallback cb = make_test_auto_callback(true);
  ToolCoordinator coord(registry, policy, cb);
  pdk_chat_demo::g_command_coordinator = &coord;
  // ADR-0092 B1：命令侧真查注册表 ⇒ 测试必须像宿主一样注入它。
  pdk_chat_demo::g_command_tool_registry = &registry;
  CommandRegistry reg(&coord);

  REQUIRE(reg.register_command(pdk_chat_demo::make_tree_command_spec()));
  REQUIRE(reg.register_command(pdk_chat_demo::make_fork_command_spec()));
  REQUIRE(reg.register_command(pdk_chat_demo::make_branch_command_spec()));
  REQUIRE(reg.register_command(pdk_chat_demo::make_clone_command_spec()));

  auto help = reg.render_help();
  REQUIRE(help.find("/tree") != std::string::npos);
  REQUIRE(help.find("/fork") != std::string::npos);
  REQUIRE(help.find("/branch") != std::string::npos);
  REQUIRE(help.find("/clone") != std::string::npos);
  pdk_chat_demo::g_command_coordinator = nullptr;
  pdk_chat_demo::g_command_tool_registry = nullptr;
  pdk_chat_demo::g_session_manager = nullptr;
}

TEST_CASE("/tree renders session tree", "[session-tree]") {
  fs::path dir = fs::temp_directory_path() / "session_tree_test_render";
  fs::remove_all(dir);
  SessionManager sm(dir);
  sm.open("test");
  pdk_chat_demo::g_session_manager = &sm;
  auto spec = pdk_chat_demo::make_tree_command_spec();
  agenticdsl::ToolCallContext tctx;
  pdk_chat_demo::g_current_command_input = "/tree";
  auto out = spec.handler(tctx);
  REQUIRE_FALSE(out.empty());
  REQUIRE(out.find("main") != std::string::npos);
  pdk_chat_demo::g_session_manager = nullptr;
}

// ── Pi #71 批次 1：切枝可达（输出与事实一致） ──────────────────────────────

TEST_CASE("/tree <node> really switches the current branch",
          "[session-tree][pi71]") {
  TreeFixture fx("switch");
  auto spec = pdk_chat_demo::make_tree_command_spec();
  agenticdsl::ToolCallContext tctx;

  REQUIRE(fx.sm->current_branch() == "main");
  REQUIRE(fx.fork_branch_id != "main");

  pdk_chat_demo::g_current_command_input = "/tree " + fx.fork_branch_id;
  const auto out = spec.handler(tctx);

  // 输出必须**与事实一致**：声称切了 ⇒ 分支确实变了。
  REQUIRE(out.find("switched to branch") != std::string::npos);
  REQUIRE(out.find("error") == std::string::npos);
  REQUIRE(fx.sm->current_branch() == fx.fork_branch_id);
  // 摘要 provider 被调用过（分支摘要确实生成了）。
  REQUIRE(fx.provider->calls >= 1);
}

TEST_CASE("/tree <non-user node> switches to the branch continuing after that node",
          "[session-tree][pi71]") {
  TreeFixture fx("switch-by-node");
  auto spec = pdk_chat_demo::make_tree_command_spec();
  agenticdsl::ToolCallContext tctx;

  // assistant 节点 ⇒ 只有它所属的分支以它为祖先 ⇒ 解析**无歧义** ⇒ 切枝。
  pdk_chat_demo::g_current_command_input = "/tree " + fx.assistant_node_id.substr(0, 8);
  const auto out = spec.handler(tctx);

  REQUIRE(out.find("switched to branch") != std::string::npos);
  REQUIRE(fx.sm->current_branch() == fx.fork_branch_id);
}

TEST_CASE("/tree <node> writes a branch summary entry", "[session-tree][pi71]") {
  TreeFixture fx("summary");
  auto spec = pdk_chat_demo::make_tree_command_spec();
  agenticdsl::ToolCallContext tctx;

  pdk_chat_demo::g_current_command_input = "/tree " + fx.fork_branch_id;
  const auto out = spec.handler(tctx);
  REQUIRE(out.find("switched to branch") != std::string::npos);

  // 会话文件里出现 `branch_summary` entry（Pi #28 的交互触发点终于**可达**）。
  bool found_summary = false;
  for (const auto& node : fx.sm->list_all_nodes()) {
    if (node.type == "branch_summary") found_summary = true;
  }
  REQUIRE(found_summary);
}

TEST_CASE("/tree <unknown> fails readably and leaves the branch unchanged",
          "[session-tree][pi71]") {
  TreeFixture fx("unknown");
  auto spec = pdk_chat_demo::make_tree_command_spec();
  agenticdsl::ToolCallContext tctx;

  pdk_chat_demo::g_current_command_input = "/tree deadbeef";
  const auto out = spec.handler(tctx);

  REQUIRE(out.find("error") != std::string::npos);
  REQUIRE(out.find("switched") == std::string::npos);   // 不得声称已切
  REQUIRE(fx.sm->current_branch() == "main");            // 分支未变
}

// ── Pi #71 批次 2：选中 user message ⇒ 文本回填输入侧 + 提交后落新分支 ──

TEST_CASE("/tree <user message> places its text back into the input side",
          "[session-tree][pi71]") {
  TreeFixture fx("backfill");
  auto spec = pdk_chat_demo::make_tree_command_spec();
  agenticdsl::ToolCallContext tctx;

  pdk_chat_demo::g_current_command_input = "/tree " + fx.fork_node_id.substr(0, 8);
  const auto out = spec.handler(tctx);

  REQUIRE(out.find("text placed in the input") != std::string::npos);
  REQUIRE(out.find("error") == std::string::npos);
  // 文本进了**输入侧**（follow-up 队列）。
  REQUIRE(fx.session->queue_size(hydraforge::pdk::QueueKind::FollowUp) == 1);
  // 并且「从该节点开新分支」的预备已生效。
  REQUIRE(fx.session->pending_branch_from() == fx.fork_node_id);
  // ⚠️ **未提交** ⇒ 分支未变（还没建新分支）。
  REQUIRE(fx.sm->current_branch() == "main");
}

TEST_CASE("/tree <assistant message> does not backfill (only user messages do)",
          "[session-tree][pi71]") {
  TreeFixture fx("backfill-assistant");
  auto spec = pdk_chat_demo::make_tree_command_spec();
  agenticdsl::ToolCallContext tctx;

  pdk_chat_demo::g_current_command_input = "/tree " + fx.assistant_node_id.substr(0, 8);
  const auto out = spec.handler(tctx);

  // assistant 节点 ⇒ **切枝**路径（不是回填）⇒ 输入侧保持为空、无预备态。
  REQUIRE(out.find("text placed in the input") == std::string::npos);
  REQUIRE(fx.session->queue_size(hydraforge::pdk::QueueKind::FollowUp) == 0);
  REQUIRE(fx.session->pending_branch_from().empty());
}

TEST_CASE("submitting after /tree backfill creates a new branch and leaves the old one intact",
          "[session-tree][pi71]") {
  TreeFixture fx("fork-on-submit");
  auto spec = pdk_chat_demo::make_tree_command_spec();
  agenticdsl::ToolCallContext tctx;

  // 记录原分支的 entry 链（提交前）。
  std::vector<std::string> main_chain_before;
  {
    std::string cur = fx.sm->get_branch_leaf("main");
    while (!cur.empty()) {
      main_chain_before.push_back(cur);
      const auto* n = fx.sm->find_node(cur);
      if (n == nullptr) break;
      cur = n->parent_id;
    }
  }
  const size_t branches_before = fx.sm->list_branches().size();

  pdk_chat_demo::g_current_command_input = "/tree " + fx.fork_node_id.substr(0, 8);
  REQUIRE(spec.handler(tctx).find("text placed in the input") != std::string::npos);

  // 用户编辑后提交 ⇒ 走 chat 路径（harness + provider）。
  REQUIRE(fx.session->chat("edited and submitted").success);

  // **新分支**出现；原分支的 entry 链**不变**。
  REQUIRE(fx.sm->list_branches().size() == branches_before + 1);
  std::vector<std::string> main_chain_after;
  {
    std::string cur = fx.sm->get_branch_leaf("main");
    while (!cur.empty()) {
      main_chain_after.push_back(cur);
      const auto* n = fx.sm->find_node(cur);
      if (n == nullptr) break;
      cur = n->parent_id;
    }
  }
  REQUIRE(main_chain_after == main_chain_before);
  // 提交的消息落在**新分支**上。
  REQUIRE(fx.sm->current_branch() != "main");
}

TEST_CASE("/tree <node> on the current branch says so instead of pretending",
          "[session-tree][pi71]") {
  TreeFixture fx("same-branch");
  auto spec = pdk_chat_demo::make_tree_command_spec();
  agenticdsl::ToolCallContext tctx;

  // 当前分支 ⇒ 无需换枝 ⇒ 必须如实说明（不得输出「switched」）。
  pdk_chat_demo::g_current_command_input = "/tree main";
  const auto out = spec.handler(tctx);

  REQUIRE(out.find("already on branch") != std::string::npos);
  REQUIRE(out.find("switched to branch") == std::string::npos);
  REQUIRE(fx.sm->current_branch() == "main");
}

// ── Pi #71 批次 3：`/fork` = 新会话（Pi 语义）/ `/branch` = 会话内开分支 ──

TEST_CASE("/fork creates a NEW session and leaves the current session unchanged",
          "[session-tree][pi71]") {
  TreeFixture fx("fork-new-session");
  ToolRegistry registry;
  pdk_chat_demo::register_session_fork_tool(registry);

  auto policy = std::make_shared<AgentModePolicy>();
  ApprovalCallback cb = make_test_auto_callback(true);
  ToolCoordinator coord(registry, policy, cb);
  pdk_chat_demo::g_command_coordinator = &coord;
  // ADR-0092 B1：命令侧真查注册表 ⇒ 测试必须像宿主一样注入它。
  pdk_chat_demo::g_command_tool_registry = &registry;
  CommandRegistry reg(&coord);
  REQUIRE(reg.register_command(pdk_chat_demo::make_fork_command_spec()));

  const std::string main_file =
      (fx.dir / ("test" + std::string(agenticdsl::kSessionFileExt))).string();
  const auto main_before = fs::file_size(main_file);

  agenticdsl::ToolCallContext tctx;
  pdk_chat_demo::g_current_command_input = "/fork";
  const auto out = pdk_chat_demo::make_fork_command_spec().handler(tctx);

  REQUIRE(out.find("Forked to new session") != std::string::npos);
  REQUIRE(out.find("error") == std::string::npos);
  // **原会话文件未被改动**。
  REQUIRE(fs::file_size(main_file) == main_before);
  // 新会话文件存在且**只含该分支的 entry**（main 分支只有 1 条 ⇒ 导出 1 条）。
  const std::string exported_id = extract_session_id(out);
  REQUIRE_FALSE(exported_id.empty());
  const auto exported = read_session_entries(
      fx.dir / (exported_id + std::string(agenticdsl::kSessionFileExt)));
  REQUIRE(exported.size() == 1);
  REQUIRE(exported[0].value("branch_id", std::string{}) == "main");
  // 根节点 parent 置空 ⇒ 新会话自洽（不引用原会话里的 entry）。
  REQUIRE(exported[0].value("parent_id", std::string{}).empty());
  pdk_chat_demo::g_command_coordinator = nullptr;
  pdk_chat_demo::g_command_tool_registry = nullptr;
}

TEST_CASE("/branch creates a branch inside the CURRENT session",
          "[session-tree][pi71]") {
  TreeFixture fx("branch-in-session");
  ToolRegistry registry;
  pdk_chat_demo::register_session_branch_tool(registry);

  auto policy = std::make_shared<AgentModePolicy>();
  ApprovalCallback cb = make_test_auto_callback(true);
  ToolCoordinator coord(registry, policy, cb);
  pdk_chat_demo::g_command_coordinator = &coord;
  // ADR-0092 B1：命令侧真查注册表 ⇒ 测试必须像宿主一样注入它。
  pdk_chat_demo::g_command_tool_registry = &registry;
  CommandRegistry reg(&coord);
  REQUIRE(reg.register_command(pdk_chat_demo::make_branch_command_spec()));

  const size_t branches_before = fx.sm->list_branches().size();
  const auto count_files = [](const fs::path& dir) {
    size_t n = 0;
    for (auto it = fs::directory_iterator(dir); it != fs::directory_iterator(); ++it) ++n;
    return n;
  };
  const size_t files_before = count_files(fx.dir);

  agenticdsl::ToolCallContext tctx;
  pdk_chat_demo::g_current_command_input = "/branch";
  const auto out = pdk_chat_demo::make_branch_command_spec().handler(tctx);

  REQUIRE(out.find("Created branch branch_") == 0);  // 真实分支 id（不是空串）
  REQUIRE(out.find("error") == std::string::npos);
  // **同一会话内**多了一条分支。
  REQUIRE(fx.sm->list_branches().size() == branches_before + 1);
  // **没有新会话文件**。
  const size_t files_after = count_files(fx.dir);
  REQUIRE(files_after == files_before);
  pdk_chat_demo::g_command_coordinator = nullptr;
  pdk_chat_demo::g_command_tool_registry = nullptr;
}

TEST_CASE("/fork and /branch are distinct commands", "[session-tree][pi71]") {
  ToolRegistry registry;
  fs::path dir = fs::temp_directory_path() / "session_tree_test_distinct";
  fs::remove_all(dir);
  SessionManager sm(dir);
  sm.open("test");
  pdk_chat_demo::g_session_manager = &sm;

  auto policy = std::make_shared<AgentModePolicy>();
  ApprovalCallback cb = make_test_auto_callback(true);
  ToolCoordinator coord(registry, policy, cb);
  pdk_chat_demo::g_command_coordinator = &coord;
  // ADR-0092 B1：命令侧真查注册表 ⇒ 测试必须像宿主一样注入它。
  pdk_chat_demo::g_command_tool_registry = &registry;
  CommandRegistry reg(&coord);
  REQUIRE(reg.register_command(pdk_chat_demo::make_fork_command_spec()));
  REQUIRE(reg.register_command(pdk_chat_demo::make_branch_command_spec()));

  REQUIRE(pdk_chat_demo::make_fork_command_spec().name == "/fork");
  REQUIRE(pdk_chat_demo::make_branch_command_spec().name == "/branch");
  // 两个命令的**描述**必须点明不同语义（避免同名不同义的复发）。
  REQUIRE(pdk_chat_demo::make_fork_command_spec().description.find("NEW SESSION") !=
          std::string::npos);
  REQUIRE(pdk_chat_demo::make_branch_command_spec().description.find("branch") !=
          std::string::npos);
  pdk_chat_demo::g_command_coordinator = nullptr;
  pdk_chat_demo::g_command_tool_registry = nullptr;
  pdk_chat_demo::g_session_manager = nullptr;
}

// `session/branch` 已被 legacy `infra.session` 插件占用（它操作自己的 `SessionStore`）。
// 同名注册会让 `ToolRegistry` 抛 `already registered` ⇒ demo 启动即 terminate（2026-12-04 实测过）。
TEST_CASE("branch tool name does not collide with the legacy infra.session plugin",
          "[session-tree][pi71]") {
  ToolRegistry registry;
  // 模拟 `infra.session` 插件先注册同名工具。
  agenticdsl::ToolMetadata legacy;
  legacy.name = "session/branch";
  legacy.category = agenticdsl::ToolCategory::Execute;
  registry.register_tool_function(
      legacy.name, legacy,
      [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
        return nlohmann::json{{"ok", true}};
      });

  REQUIRE_NOTHROW(pdk_chat_demo::register_session_branch_tool(registry));
  const auto names = registry.list_tools();
  REQUIRE(std::find(names.begin(), names.end(), "session/new_branch") != names.end());
  // 插件那个仍在（我们没覆盖它）。
  REQUIRE(std::find(names.begin(), names.end(), "session/branch") != names.end());
}

// ── Pi #71 批次 4：`/clone` 只拷 **active branch**（旧实现是整文件复制）──

TEST_CASE("/clone exports ONLY the active branch into the new session file",
          "[session-tree][pi71]") {
  TreeFixture fx("clone-active-branch");
  ToolRegistry registry;
  pdk_chat_demo::register_session_clone_tool(registry);

  auto policy = std::make_shared<AgentModePolicy>();
  ApprovalCallback cb = make_test_auto_callback(true);
  ToolCoordinator coord(registry, policy, cb);
  pdk_chat_demo::g_command_coordinator = &coord;
  // ADR-0092 B1：命令侧真查注册表 ⇒ 测试必须像宿主一样注入它。
  pdk_chat_demo::g_command_tool_registry = &registry;
  CommandRegistry reg(&coord);
  REQUIRE(reg.register_command(pdk_chat_demo::make_clone_command_spec()));

  // active branch = explore（2 条 entry：一条 user + 一条 assistant）。
  fx.sm->switch_branch(fx.fork_branch_id);
  REQUIRE(fx.sm->current_branch() == fx.fork_branch_id);

  agenticdsl::ToolCallContext tctx;
  pdk_chat_demo::g_current_command_input = "/clone";
  const auto out = pdk_chat_demo::make_clone_command_spec().handler(tctx);
  pdk_chat_demo::g_command_coordinator = nullptr;
  pdk_chat_demo::g_command_tool_registry = nullptr;

  REQUIRE(out.find("error") == std::string::npos);
  REQUIRE(out.find("Cloned branch " + fx.fork_branch_id) != std::string::npos);
  REQUIRE(out.find("(2 entries)") != std::string::npos);  // 载荷读取口径正确（非空串/0）

  const std::string cloned_id = extract_session_id(out);
  REQUIRE_FALSE(cloned_id.empty());
  const auto cloned = read_session_entries(
      fx.dir / (cloned_id + std::string(agenticdsl::kSessionFileExt)));

  // ① **只含** active branch 的 entry（main 分支那条 user message 不在）。
  REQUIRE(cloned.size() == 2);
  std::set<std::string> ids;
  for (const auto& e : cloned) {
    REQUIRE(e.value("branch_id", std::string{}) == fx.fork_branch_id);
    ids.insert(e.value("id", std::string{}));
    const auto content = e.value("content", nlohmann::json::object()).dump();
    REQUIRE(content.find("hello from the main branch") == std::string::npos);
  }
  REQUIRE(ids.count(fx.fork_node_id) == 1);
  REQUIRE(ids.count(fx.assistant_node_id) == 1);

  // ② 父子关系保持：每条 entry 的 parent 要么为空、要么在本文件内；
  //    且**链真的存在**（防「把 parent 全清空」也能过）。
  bool has_link = false;
  for (const auto& e : cloned) {
    const auto parent = e.value("parent_id", std::string{});
    if (parent.empty()) continue;
    has_link = true;
    REQUIRE(ids.count(parent) == 1);
    if (e.value("id", std::string{}) == fx.assistant_node_id) {
      REQUIRE(parent == fx.fork_node_id);
    }
  }
  REQUIRE(has_link);
}

TEST_CASE("/clone refuses to overwrite an existing session file",
          "[session-tree][pi71]") {
  TreeFixture fx("clone-no-overwrite");
  const fs::path main_file =
      fx.dir / ("test" + std::string(agenticdsl::kSessionFileExt));
  const auto before = fs::file_size(main_file);

  // ③ 目标已存在 ⇒ 抛可读错误 + **不覆盖**（`O_EXCL`）。
  REQUIRE_THROWS(fx.sm->export_branch_to_session(fx.fork_branch_id, "test"));
  REQUIRE(fs::file_size(main_file) == before);
  // 原会话文件内容仍可解析（没被截断/半写）。
  REQUIRE(read_session_entries(main_file).size() >= 3);
}

// ADR-0092 B1 / D1.2：元数据 MUST 来自注册表；**查不到 ⇒ 拒绝执行**。
// 这是 BLOCKER-1 的第三子句 —— 此前会用现造的残缺 meta 继续走判定，直到 call_tool 才失败。
TEST_CASE("B1: command-side refuses when the tool is not in the registry",
          "[session-tree][adr-0092][b1]") {
  TreeFixture fx("b1-no-registry-meta");
  ToolRegistry registry;  // ⚠️ 故意**不**注册 session/fork
  auto policy = std::make_shared<AgentModePolicy>();
  ToolCoordinator coord(registry, policy, make_test_auto_callback(true));
  pdk_chat_demo::g_command_coordinator = &coord;
  pdk_chat_demo::g_command_tool_registry = &registry;  // 注入了，但表里没有该工具

  agenticdsl::ToolCallContext tctx;
  pdk_chat_demo::g_current_command_input = "/fork";
  const auto out = pdk_chat_demo::make_fork_command_spec().handler(tctx);

  CHECK(out.find("error") != std::string::npos);
  CHECK(out.find("session/fork") != std::string::npos);   // 点名该工具（可读）
  CHECK(out.find("registry metadata") != std::string::npos);

  pdk_chat_demo::g_command_coordinator = nullptr;
  pdk_chat_demo::g_command_tool_registry = nullptr;
  pdk_chat_demo::g_session_manager = nullptr;
}

// ADR-0092 B1：三个命令的「查不到注册元数据 ⇒ 拒绝」都必须成立（spec 覆盖三个命令）。
TEST_CASE("B1: branch/clone also refuse when the tool is not in the registry",
          "[session-tree][adr-0092][b1]") {
  TreeFixture fx("b1-no-registry-branch-clone");
  ToolRegistry registry;  // 故意都不注册
  auto policy = std::make_shared<AgentModePolicy>();
  ToolCoordinator coord(registry, policy, make_test_auto_callback(true));
  pdk_chat_demo::g_command_coordinator = &coord;
  pdk_chat_demo::g_command_tool_registry = &registry;

  agenticdsl::ToolCallContext tctx;
  {
    pdk_chat_demo::g_current_command_input = "/branch";
    const auto out = pdk_chat_demo::make_branch_command_spec().handler(tctx);
    CHECK(out.find("session/new_branch") != std::string::npos);
    CHECK(out.find("registry metadata") != std::string::npos);
  }
  {
    pdk_chat_demo::g_current_command_input = "/clone";
    const auto out = pdk_chat_demo::make_clone_command_spec().handler(tctx);
    CHECK(out.find("session/clone") != std::string::npos);
    CHECK(out.find("registry metadata") != std::string::npos);
  }

  pdk_chat_demo::g_command_coordinator = nullptr;
  pdk_chat_demo::g_command_tool_registry = nullptr;
  pdk_chat_demo::g_session_manager = nullptr;
}
