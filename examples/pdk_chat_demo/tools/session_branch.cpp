// examples/pdk_chat_demo/tools/session_branch.cpp
// 功能描述：`session/branch` 工具 —— 在**当前会话内**从某节点**新开一条分支**。
//
// 设计依据：Pi #71（会话树 UX，Phase 4.3 子项）—— Pi 的 `/fork` 语义是
// 「创建**新会话**」（见 `session_fork.cpp`）；HF 原有的「会话内开分支」能力
// **保留但改名**为 `/branch` / `session/branch` ⇒ 两个名字不再同义。
//
// 命名约束（2026-12-04）：工具名用 session/new_branch 而非 session/branch —— 后者已被
// legacy `infra.session` 插件占用（pdk/session_agent/src/pdk_entry.cpp:103，操作它自己的
// SessionStore，与本树的 SessionManager 不是一套）⇒ 同名注册会抛 already registered，
// 进程直接 terminate（实测：test_pdk_chat_demo_modes 红）。
//
// 这是**破坏性语义变更**的另一半 —— `session/fork` 的语义已改为「新会话」。
// 作者：HydraForge / pi-alignment Phase 4.3
// 最后修改日期：2026-12-04

#include "tools/session_branch.h"
#include "commands/command_globals.h"

#include <core/session_manager.h>

#include <exception>
#include <string>

namespace pdk_chat_demo {

// ADR-0092 B1 的单一真源（注册与命令侧共用同一份，不各造一份）。
agenticdsl::ToolMetadata session_branch_metadata() {
  agenticdsl::ToolMetadata meta;
  meta.name = "session/new_branch";
  meta.description = "Create a new branch inside the current session";
  meta.category = agenticdsl::ToolCategory::StateModify;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.approval.requires_approval_in_plan = true;
  meta.approval.requires_approval_in_agent = true;
  meta.approval.requires_approval_in_yolo = false;
  meta.approval.force_approval_always = false;
  meta.allowed_layers = {agenticdsl::LayerProfile::Workflow};
  return meta;
}

void register_session_branch_tool(agenticdsl::IToolRegistry& registry) {
  const agenticdsl::ToolMetadata meta = session_branch_metadata();

  registry.register_tool_function(meta.name, meta,
    [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
      if (g_session_manager == nullptr) {
        return nlohmann::json{{"ok", false}, {"error", "SessionManager not injected"}};
      }
      auto node_it = args.find("node_id");
      std::string node_id = (node_it != args.end()) ? node_it->second : std::string("");
      if (node_id.empty()) {
        node_id = g_session_manager->get_branch_leaf(g_session_manager->current_branch());
      }
      auto name_it = args.find("branch_name");
      std::string branch_name = (name_it != args.end()) ? name_it->second : std::string("branch");
      try {
        auto branch_id = g_session_manager->fork(node_id, branch_name);
        return nlohmann::json{{"ok", true}, {"data", {{"branch_id", branch_id}}}};
      } catch (const std::exception& e) {
        return nlohmann::json{{"ok", false}, {"error", e.what()}};
      }
    });
}

}  // namespace pdk_chat_demo
