// src/common/tools/hook_wiring.h
// 功能描述：hook 装配自检（ADR-0069 §8.1 的「可观测性」条款）。
//
// 背景：hook 是治理扩展点（可 Deny / ModifyArgs / 改结果）。宿主必须把**同一个**
//       IToolHookRegistry 注入它拥有的每一个 ToolCoordinator；漏注入任一路径时
//       治理意图会**静默作废**（「某个插件悄悄装了 fail-open hook」无人知晓）。
//       本文件把「装配是否完整」做成纯函数，便于宿主在启动期打 WARN，也便于测试。
//
// 边界：纯逻辑，不做 I/O；调用方决定怎么呈现（demo 打到 stderr）。
#pragma once

#include <string>
#include <vector>

namespace agenticdsl {

/// 装配状态快照（由宿主填写）。
struct HookWiringState {
  /// 宿主是否构造并向 loader / coordinator 注入了 hook registry。
  bool has_host_registry = false;
  /// 已加载插件中是否有导出 `pdk_register_hooks` 的（PluginLoader 查询）。
  bool loaded_plugin_exports_hooks = false;
  /// chat 主路径是否注入了工具执行后端（`ChatSession::set_tool_backend`）。
  bool chat_path_has_tool_backend = false;
  /// command / DSL 路径是否有 coordinator（`DSLEngine::set_tool_coordinator`）。
  bool command_path_has_coordinator = false;
};

/// 返回装配告警（空 = 装配完整）。每条消息可直接打到 stderr。
///
/// 覆盖两种治理倒置：
///  ① 插件导出 hook 符号但宿主没注入 registry（插件的治理意图静默作废）；
///  ② registry 已注入，但 chat / command 某一路径没有 coordinator
///     （该路径的 hook 静默不触发 —— 只查 ① 发现不了）。
std::vector<std::string> check_hook_wiring(const HookWiringState& state);

}  // namespace agenticdsl
