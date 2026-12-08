#include "commands/clone_command.h"
#include "commands/command_globals.h"
#include <common/tools/tool_coordinator.h>
#include <core/session_manager.h>
#include <string>

namespace pdk_chat_demo {

hydraforge::pdk::CommandSpec make_clone_command_spec() {
  hydraforge::pdk::CommandSpec spec;
  spec.name = "/clone";
  spec.description =
      "clone the ACTIVE BRANCH into a new session file (other branches are NOT copied)";
  spec.usage = "/clone [branch_id]";
  spec.plugin_origin = "pdk_chat_demo";
  spec.handler = [](agenticdsl::ToolCallContext& tctx) -> std::string {
    if (g_command_coordinator == nullptr || g_session_manager == nullptr) {
      return "error: not initialized";
    }
    std::string branch_id;
    {
      auto pos = g_current_command_input.find(' ');
      if (pos != std::string::npos) {
        branch_id = g_current_command_input.substr(pos + 1);
      }
    }
    if (branch_id.empty()) {
      branch_id = g_session_manager->current_branch();
    }
    // ADR-0092 B1 / D1.2：审批判据 MUST 来自**注册表**，不得在调用点现造。
    const auto meta_opt = lookup_tool_metadata("session/clone");
    if (!meta_opt.has_value()) {
      return "error: tool 'session/clone' has no registry metadata (refusing to execute)";
    }
    const auto& meta = *meta_opt;
    tctx.session_id = tctx.session_id.empty() ? "main" : tctx.session_id;
    tctx.caller_layer = "workflow";
    const auto r = g_command_coordinator->execute(meta, tctx, {{"branch_id", branch_id}});
    if (!r.ok) return "error: " + r.meta.dump();
    // `r.data` 是整个返回体 ⇒ 载荷在 `data` 子对象（见 fork_command.cpp 同名注记）。
    const auto payload = r.data.contains("data") ? r.data["data"] : r.data;
    const auto new_session = payload.value("session_id", std::string{});
    const auto entries = payload.value("entries", 0);
    return "Cloned branch " + branch_id + " (" + std::to_string(entries) +
           " entries) to session " + new_session + " (use --session " + new_session +
           " to switch)";
  };
  return spec;
}

}  // namespace pdk_chat_demo