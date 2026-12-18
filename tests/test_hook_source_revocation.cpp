// tests/test_hook_source_revocation.cpp
// 功能描述：hook 的**来源可撤销**守卫（2026-12-18，ADR-0069 §7 条件 6 的机制化）。
//
// 缺陷背景：hook 是插件 `.so` 内的函数指针。此前只靠宿主手动 `clear()`，而
// `PluginLoader::unload_plugin()` 自身不撤销注册 ⇒ 任何遗漏 clear 的卸载路径都会在
// `dlclose` 之后留下悬垂可调用体（pdk_chat_demo 有三条早退路径即如此）。
//
// 判据：
//   AC-1 `ToolHookRegistry::unregister_source(s)` 只移除 s 的 hook，其他来源与宿主直注册不受影响
//   AC-2 空来源不可被撤销（防一次空参数调用清掉宿主 hook）
//   AC-3 经 PluginLoader 真实加载的插件，其 hook 在 `unload_plugin()` 后自动消失
//        （不需要宿主手动 clear）—— 撤销后继续 apply 不得崩溃

#include "catch_amalgamated.hpp"

#include <cstdlib>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "agenticdsl/plugin/plugin_loader.h"
#include "common/policy/agent_mode_policy.h"
#include "common/policy/approval_callbacks.h"
#include "common/tools/registry.h"
#include "common/tools/tool_coordinator.h"
#include "common/tools/tool_hook_registry.h"

using namespace agenticdsl;

namespace {

PreHook deny_hook(const std::string& reason) {
  return [reason](const ToolMetadata&, const ToolCallContext&,
                  const std::unordered_map<std::string, std::string>&) {
    PreHookResult r;
    r.action = PreHookResult::Deny;
    r.deny_reason = reason;
    return r;
  };
}

ToolMetadata make_meta(const std::string& name, ToolCategory category = ToolCategory::ReadOnly) {
  ToolMetadata m;
  m.name = name;
  m.description = "hook source test tool";
  m.domain = "test";
  m.category = category;
  m.min_layer = LayerProfile::Workflow;
  return m;
}

ToolCallContext make_ctx() {
  ToolCallContext ctx;
  ctx.session_id = "sess-hook-source";
  ctx.caller_layer = "workflow";
  return ctx;
}

/// PluginLoader 的路径白名单要求插件位于 `HYDRAFORGE_PLUGIN_PATH` 下（与既有 e2e 同模式）。
void ensure_plugin_path_env() {
  static const bool initialized = [] {
    const std::filesystem::path so(TEST_BUDGET_AGENT_SO_PATH);
    const std::string pdk_dir = so.parent_path().parent_path().string();
    setenv("HYDRAFORGE_PLUGIN_PATH", pdk_dir.c_str(), 1);
    return true;
  }();
  (void)initialized;
}

/// 经插件注册的 budget/set_limit 工具把预算置零（与 test_hook_wiring_e2e 同模式）。
void set_budget_limit(ToolRegistry& registry, const std::string& limit) {
  ToolCoordinator setup(registry, std::make_shared<AgentModePolicy>(),
                        make_test_auto_callback(true));
  const auto result = setup.execute(make_meta("budget/set_limit", ToolCategory::Execute),
                                    make_ctx(), {{"limit_usd", limit}});
  REQUIRE(result.ok);
}

}  // namespace

// AC-1 + AC-2：来源隔离
TEST_CASE("unregister_source removes only that source's hooks", "[hook-source][unit]") {
  ToolHookRegistry hooks;
  hooks.register_pre_hook_from("plugin.a", "*", deny_hook("from-a"), 0,
                               HookErrorPolicy::FailClosed);
  hooks.register_pre_hook_from("plugin.b", "*", deny_hook("from-b"), 0,
                               HookErrorPolicy::FailClosed);
  hooks.register_pre_hook("*", deny_hook("from-host"), 0, HookErrorPolicy::FailClosed);

  std::vector<std::string> warnings;
  const auto meta = make_meta("t/any");

  hooks.unregister_source("plugin.a");

  auto r = hooks.apply_pre_hooks(meta, make_ctx(), {}, warnings);
  REQUIRE(r.action == PreHookResult::Deny);
  // 剩下的最早 hook 是 plugin.b（host 的 seq 更大）⇒ 证明确实只删了 a
  CHECK(r.deny_reason.find("from-b") != std::string::npos);

  hooks.unregister_source("plugin.b");
  r = hooks.apply_pre_hooks(meta, make_ctx(), {}, warnings);
  REQUIRE(r.action == PreHookResult::Deny);
  CHECK(r.deny_reason.find("from-host") != std::string::npos);

  // AC-2：空来源不得撤销宿主直注册的 hook
  hooks.unregister_source("");
  r = hooks.apply_pre_hooks(meta, make_ctx(), {}, warnings);
  CHECK(r.action == PreHookResult::Deny);

  hooks.clear();
  r = hooks.apply_pre_hooks(meta, make_ctx(), {}, warnings);
  CHECK(r.action == PreHookResult::Continue);
}

// AC-3：真实插件卸载后 hook 自动撤销（无需宿主手动 clear）
TEST_CASE("unload_plugin revokes the plugin's hooks automatically", "[hook-source][e2e]") {
  ensure_plugin_path_env();

  // 声明顺序：loader 先于 hooks/registry ⇒ hooks/registry 先析构（dlclose 前销毁可调用体）。
  hydraforge::PluginLoader loader;
  ToolRegistry registry;
  ToolHookRegistry hooks;
  loader.set_hook_registry(&hooks);

  REQUIRE(loader.load_so(TEST_BUDGET_AGENT_SO_PATH, registry));

  // 预算置零 ⇒ budget_agent 的 FailClosed pre-hook 拒绝一切工具调用（证明 hook 确实在）。
  set_budget_limit(registry, "0");

  std::vector<std::string> warnings;
  const auto meta = make_meta("t/any");
  const auto before = hooks.apply_pre_hooks(meta, make_ctx(), {}, warnings);
  REQUIRE(before.action == PreHookResult::Deny);

  // 工具回调也是插件 .so 内的代码 ⇒ dlclose 前必须先从 registry 撤掉（既有宿主义务）。
  for (const auto& name : registry.list_tools()) {
    registry.unregister_tool_function(name);
  }

  REQUIRE(loader.unload_plugin("infra.budget"));

  // 关键断言：hook 已随插件撤销（修复前它会残留 ⇒ 下面的 apply 会跳进已卸载代码）。
  const auto after = hooks.apply_pre_hooks(meta, make_ctx(), {}, warnings);
  CHECK(after.action == PreHookResult::Continue);
}
