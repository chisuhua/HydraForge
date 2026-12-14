// examples/pdk_chat_demo/commands/branch_command.cpp
// 功能描述：`/branch` 命令 —— 在**当前会话内**新开一条分支（HF 既有能力，Pi 语义拆分后改名）。
//
// 设计依据：Pi #71（会话树 UX）—— Pi 的 `/fork` 是「创建新会话」（见 `fork_command.cpp`），
// 会话内开分支在 Pi 里没有同名命令 ⇒ HF 用 `/branch` 承载，避免同名不同义。
//
// 作者：HydraForge / pi-alignment Phase 4.3
// 最后修改日期：2026-12-04

#include <core/session_manager.h>
#include "commands/branch_command.h"
#include "commands/command_globals.h"

#include <common/tools/tool_coordinator.h>

#include <chrono>
#include <sstream>
#include <string>

namespace pdk_chat_demo {

hydraforge::pdk::CommandSpec make_branch_command_spec() {
  hydraforge::pdk::CommandSpec spec;
  spec.name = "/branch";
  spec.description = "create a new branch inside the current session";
  spec.usage = "/branch [node_id]";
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
    const auto now = std::chrono::system_clock::now().time_since_epoch().count();
    std::ostringstream ss;
    ss << "branch-" << now;
    // ADR-0092 B1 / D1.2：审批判据 MUST 来自**注册表**，不得在调用点现造。
    const auto meta_opt = lookup_tool_metadata("session/new_branch");
    if (!meta_opt.has_value()) {
      return "error: tool 'session/new_branch' has no registry metadata (refusing to execute)";
    }
    const auto& meta = *meta_opt;
    tctx.session_id = tctx.session_id.empty() ? "main" : tctx.session_id;
    tctx.caller_layer = "workflow";
    auto r = g_command_coordinator->execute(meta, tctx,
                                              {{"node_id", node_id},
                                               {"branch_name", ss.str()}});
    if (!r.ok) return "error: " + r.meta.dump();
    // `r.data` 是整个返回体 ⇒ 载荷在 `data` 子对象（见 fork_command.cpp 同名注记）。
    const auto payload = r.data.contains("data") ? r.data["data"] : r.data;
    const auto branch_id = payload.value("branch_id", std::string{});
    return "Created branch " + branch_id + " (auto-switched)";
  };
  return spec;
}

}  // namespace pdk_chat_demo
