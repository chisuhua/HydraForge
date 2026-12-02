// src/common/tools/hook_wiring.cpp
#include "common/tools/hook_wiring.h"

namespace agenticdsl {

std::vector<std::string> check_hook_wiring(const HookWiringState& state) {
  std::vector<std::string> warnings;

  // ① registry 未注入：插件声明的 hook 治理意图被静默丢弃。
  if (state.loaded_plugin_exports_hooks && !state.has_host_registry) {
    warnings.emplace_back(
        "hook-wiring: loaded plugin(s) export pdk_register_hooks but no IToolHookRegistry "
        "was injected — their hooks are silently dropped (ADR-0069 §8.1)");
  }

  // ② registry 已注入但某条执行路径没有 coordinator：
  //    chat 路径靠 CoordinatorBackend 内部的 coordinator，command/DSL 路径靠 engine 的。
  //    只查 ① 会把这一种静默治理倒置漏掉。
  if (state.has_host_registry && !state.chat_path_has_tool_backend) {
    warnings.emplace_back(
        "hook-wiring: IToolHookRegistry injected but the chat path has no tool backend "
        "(ChatSession::set_tool_backend) — hooks silently skip on the chat path "
        "(ADR-0069 §8.1)");
  }
  if (state.has_host_registry && !state.command_path_has_coordinator) {
    warnings.emplace_back(
        "hook-wiring: IToolHookRegistry injected but the command/DSL path has no "
        "ToolCoordinator (DSLEngine::set_tool_coordinator) — hooks silently skip on that "
        "path (ADR-0069 §8.1)");
  }

  return warnings;
}

}  // namespace agenticdsl
