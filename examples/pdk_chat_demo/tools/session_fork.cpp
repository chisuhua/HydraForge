// examples/pdk_chat_demo/tools/session_fork.cpp
// 功能描述：`session/fork` 工具 —— 从某条 user message **派生一个新会话**（Pi 语义）。
//
// 设计依据：Pi #71（会话树 UX，Phase 4.3 子项）+ Pi `sessions.md:43`
// （`/fork` = *"Creates a new session from an earlier user message"*）。
//
// ⚠️ **破坏性语义变更**（2026-12-04，作者已裁定「`/fork` 对齐 Pi」）：
// 本工具此前是「**当前会话内**新开分支」⇒ 现改为「**创建新会话**」。
// 原能力**保留但改名** ⇒ `session/branch`（见 `session_branch.cpp`）。
// ⇒ 调用方（RPC `fork` 方法等）语义随之改变，见命令帮助与 RPC 文档。
//
// 作者：HydraForge / pi-alignment Phase 4.3
// 最后修改日期：2026-12-04

#include "tools/session_fork.h"
#include "commands/command_globals.h"

#include <core/session_manager.h>

#include <exception>
#include <string>

namespace pdk_chat_demo {

// ADR-0092 B1 的单一真源：注册与命令侧 MUST 用**同一份**元数据。
// （命令 handler 没有 registry 句柄；把这份定义为函数 ⇒ 两侧共用，不各造一份。）
agenticdsl::ToolMetadata session_fork_metadata() {
  agenticdsl::ToolMetadata meta;
  meta.name = "session/fork";
  meta.description = "Fork a new SESSION from a node (Pi semantics); the current session is unchanged";
  meta.category = agenticdsl::ToolCategory::StateModify;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.approval.requires_approval_in_plan = true;
  meta.approval.requires_approval_in_agent = true;
  meta.approval.requires_approval_in_yolo = false;
  meta.approval.force_approval_always = false;
  meta.allowed_layers = {agenticdsl::LayerProfile::Workflow};
  return meta;
}

void register_session_fork_tool(agenticdsl::IToolRegistry& registry) {
  const agenticdsl::ToolMetadata meta = session_fork_metadata();

  registry.register_tool_function(meta.name, meta,
    [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
      if (g_session_manager == nullptr) {
        return nlohmann::json{{"ok", false}, {"error", "SessionManager not injected"}};
      }
      auto node_it = args.find("node_id");
      std::string node_id = (node_it != args.end()) ? node_it->second : std::string("");
      // 未指定 ⇒ 从**当前分支的叶**派生（= 复制当前进度到一个新会话）。
      if (node_id.empty()) {
        node_id = g_session_manager->get_branch_leaf(g_session_manager->current_branch());
      }
      // 目标分支 = 该节点所属的分支（节点不在任何分支 ⇒ 报错）。
      const auto* node = g_session_manager->find_node(node_id);
      if (node == nullptr) {
        return nlohmann::json{{"ok", false},
                              {"error", "node not found: " + node_id}};
      }
      const std::string branch_id = node->branch_id;
      if (branch_id.empty()) {
        return nlohmann::json{{"ok", false},
                              {"error", "node does not belong to any branch: " + node_id}};
      }
      try {
        const std::string new_session_id =
            agenticdsl::SessionManager::make_exported_session_id(branch_id);
        const std::size_t entries =
            g_session_manager->export_branch_from(branch_id, node_id, new_session_id);
        return nlohmann::json{{"ok", true},
                              {"data", {{"session_id", new_session_id},
                                        {"entries", entries},
                                        {"branch_id", branch_id}}}};
      } catch (const std::exception& e) {
        return nlohmann::json{{"ok", false}, {"error", e.what()}};
      }
    });
}

}  // namespace pdk_chat_demo
