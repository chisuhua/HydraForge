// examples/pdk_chat_demo/tools/session_clone.cpp
// 功能描述：`session/clone` 工具 —— 把**一个分支**导出为新会话（`/clone`）。
//
// 设计依据：Pi #71（会话树 UX，Phase 4.3 子项）—— `/clone` 只拷 **active branch**，
// 不是整文件复制（旧实现 `fs::copy_file` 会把**所有分支**的 entry 一起带过去）。
// 导出走 `SessionManager::export_branch_to_session()`（与 `/fork` 同一能力，
// 差别只在起点：`/fork` 从某条 user message 起，`/clone` 是整条分支）。
//
// 作者：HydraForge / pi-alignment Phase 4.3
// 最后修改日期：2026-12-04

#include "tools/session_clone.h"
#include "commands/command_globals.h"

#include <core/session_manager.h>
#include <common/policy/execution_policy.h>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>

namespace pdk_chat_demo {

// ADR-0092 B1 的单一真源（注册与命令侧共用同一份，不各造一份）。
agenticdsl::ToolMetadata session_clone_metadata() {
  agenticdsl::ToolMetadata meta;
  meta.name = "session/clone";
  meta.description = "Clone ONE branch of the current session into a new session file";
  meta.category = agenticdsl::ToolCategory::StateModify;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.approval.requires_approval_in_plan = true;
  meta.approval.requires_approval_in_agent = true;
  meta.approval.requires_approval_in_yolo = false;
  meta.approval.force_approval_always = false;
  meta.allowed_layers = {agenticdsl::LayerProfile::Workflow};
  return meta;
}

void register_session_clone_tool(agenticdsl::IToolRegistry& registry) {
  const agenticdsl::ToolMetadata meta = session_clone_metadata();

  registry.register_tool_function(meta.name, meta,
    [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
      if (g_session_manager == nullptr) {
        return nlohmann::json{{"ok", false}, {"error", "SessionManager not injected"}};
      }
      auto branch_it = args.find("branch_id");
      const std::string branch_id =
          (branch_it != args.end() && !branch_it->second.empty())
              ? branch_it->second
              : g_session_manager->current_branch();
      try {
        const std::string new_session_id =
            agenticdsl::SessionManager::make_exported_session_id(branch_id);
        const std::size_t entries =
            g_session_manager->export_branch_to_session(branch_id, new_session_id);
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
