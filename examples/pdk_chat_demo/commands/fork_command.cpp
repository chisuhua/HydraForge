#include "commands/fork_command.h"
#include "commands/command_globals.h"
#include <common/tools/tool_coordinator.h>
#include <core/session_manager.h>
#include <string>

namespace pdk_chat_demo {

hydraforge::pdk::CommandSpec make_fork_command_spec() {
  hydraforge::pdk::CommandSpec spec;
  spec.name = "/fork";
  spec.description = "fork a NEW SESSION from a node (Pi semantics); the current session is unchanged";
  // ⚠️ 2026-12-04（Pi #71）：`/fork` 语义改为「**创建新会话**」（对齐 Pi）；
  // 会话内开分支 ⇒ 改名 `/branch`（两个名字不再同义）。
  spec.usage = "/fork [node_id]";
  spec.plugin_origin = "pdk_chat_demo";
  spec.handler = [](agenticdsl::ToolCallContext& tctx) -> std::string {
    if (g_command_coordinator == nullptr || g_session_manager == nullptr) {
      return "error: not initialized";
    }
    std::string node_id;
    {
      auto pos = g_current_command_input.find(' ');
      if (pos != std::string::npos) {
        node_id = g_current_command_input.substr(pos + 1);
      }
    }
    if (node_id.empty()) {
      node_id = g_session_manager->get_branch_leaf(g_session_manager->current_branch());
    }
    // ADR-0092 B1 / D1.2：审批判据 MUST 来自**注册表**，不得在调用点现造。
    // 查不到 ⇒ 拒绝执行（此前会用现造的残缺 meta 继续走判定，直到 call_tool 才失败）。
    const auto meta_opt = lookup_tool_metadata("session/fork");
    if (!meta_opt.has_value()) {
      return "error: tool 'session/fork' has no registry metadata (refusing to execute)";
    }
    const auto& meta = *meta_opt;
    tctx.session_id = tctx.session_id.empty() ? "main" : tctx.session_id;
    tctx.caller_layer = "workflow";
    const auto r = g_command_coordinator->execute(meta, tctx, {{"node_id", node_id}});
    if (!r.ok) return "error: " + r.meta.dump();
    // ⚠️ `ToolCoordinator::execute` 的 `r.data` 是**整个**工具返回体
    // （`{"ok":true,"data":{…}}`）⇒ 载荷在 `data` 子对象里（顶层读会永远拿到空串）。
    const auto payload = r.data.contains("data") ? r.data["data"] : r.data;
    const auto session_id = payload.value("session_id", std::string{});
    return "Forked to new session " + session_id +
           " (the current session is unchanged; use /branch to branch inside it)";
  };
  return spec;
}

}  // namespace pdk_chat_demo
