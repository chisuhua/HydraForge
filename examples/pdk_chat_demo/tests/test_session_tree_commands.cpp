#include <catch_amalgamated.hpp>

#include <common/tools/command_registry.h>
#include <common/tools/tool_coordinator.h>
#include <common/tools/registry.h>
#include <common/policy/agent_mode_policy.h>
#include <common/policy/approval_callbacks.h>
#include <core/session_manager.h>
#include <filesystem>
#include "agenticdsl/contract/illm_turn.h"
#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/pdk/chat_session.h"
#include "core/engine.h"
#include "commands/command_globals.h"
#include "commands/tree_command.h"
#include "commands/fork_command.h"
#include "commands/clone_command.h"
#include "tools/session_fork.h"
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
  pdk_chat_demo::register_session_clone_tool(registry);

  auto policy = std::make_shared<AgentModePolicy>();
  ApprovalCallback cb = make_test_auto_callback(true);
  ToolCoordinator coord(registry, policy, cb);
  pdk_chat_demo::g_command_coordinator = &coord;
  CommandRegistry reg(&coord);

  REQUIRE(reg.register_command(pdk_chat_demo::make_tree_command_spec()));
  REQUIRE(reg.register_command(pdk_chat_demo::make_fork_command_spec()));
  REQUIRE(reg.register_command(pdk_chat_demo::make_clone_command_spec()));

  auto help = reg.render_help();
  REQUIRE(help.find("/tree") != std::string::npos);
  REQUIRE(help.find("/fork") != std::string::npos);
  REQUIRE(help.find("/clone") != std::string::npos);
  pdk_chat_demo::g_command_coordinator = nullptr;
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

TEST_CASE("/tree <node> switches to the branch continuing after that node",
          "[session-tree][pi71]") {
  TreeFixture fx("switch-by-node");
  auto spec = pdk_chat_demo::make_tree_command_spec();
  agenticdsl::ToolCallContext tctx;

  // fork 分支上的那条消息 ⇒ 只有它所属的分支以它为祖先 ⇒ 解析**无歧义**。
  pdk_chat_demo::g_current_command_input = "/tree " + fx.fork_node_id.substr(0, 8);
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
