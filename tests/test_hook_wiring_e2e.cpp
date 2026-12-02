// tests/test_hook_wiring_e2e.cpp
// ADR-0069 §决策 7 条件 6 的 E2E 腿：hook 通路的**生产形态**接通。
//
// 与 `test_budget_agent_hooks.cpp` 的区别（后者不计入本条件）：
//   本文件走 **PluginLoader 真实加载** + **宿主注入 registry** 的路径，
//   而不是测试自己 dlopen + 自备 registry/coordinator 的私有接线。
//
// 断言要点（防假绿）：
//   - Deny 与「工具未注册」必须用 `error_code` 区分（两者都让「调用计数不变」成立）；
//   - `tool.audit.denied` 的 payload 必须可归因到 hook 名 + deny_reason；
//   - 同一个宿主 registry 必须让 chat 路径（CoordinatorBackend）与 command/DSL 路径
//     （engine 风格的 ToolCoordinator）**各拒绝一次** —— 各 new 一个 registry 也能骗过其它断言；
//   - 未注入 registry 时零行为变化；`clear()` 后 hook 不再触发。
//
// 生命周期注意：hook 与工具回调都是插件 `.so` 内的代码 ⇒ 局部变量的声明顺序必须是
//   bus → loader → registry → hooks，使 registry/hooks 先于 loader 析构（dlclose 前销毁可调用体）。
#include "catch_amalgamated.hpp"

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "agenticdsl/contract/iinteraction_bus.h"
#include "agenticdsl/contract/llm_protocol.h"
#include "agenticdsl/plugin/plugin_loader.h"
#include "agenticdsl/tools/tool_execution_backend.h"
#include "common/policy/agent_mode_policy.h"
#include "common/policy/approval_callbacks.h"
#include "common/tools/coordinator_backend.h"
#include "common/tools/registry.h"
#include "common/tools/tool_coordinator.h"
#include "common/tools/tool_hook_registry.h"
#include "test_helpers/mock_bus.h"

using namespace agenticdsl;

namespace {

/// PluginLoader 的路径白名单要求插件位于 `HYDRAFORGE_PLUGIN_PATH`（或少数固定目录）下。
/// 直接从 .so 路径推导 pdk 根目录并注入（与 examples 树测试同模式）。
void ensure_plugin_path_env() {
  static const bool initialized = [] {
    const std::filesystem::path so(TEST_BUDGET_AGENT_SO_PATH);
    // <build>/pdk/budget_agent/libBudgetAgent.so → <build>/pdk
    const std::string pdk_dir = so.parent_path().parent_path().string();
    setenv("HYDRAFORGE_PLUGIN_PATH", pdk_dir.c_str(), 1);
    return true;
  }();
  (void)initialized;
}

ToolMetadata make_meta(const std::string& name, ToolCategory category) {
  ToolMetadata m;
  m.name = name;
  m.description = "hook-wiring test tool";
  m.domain = "test";
  m.category = category;
  m.min_layer = LayerProfile::Workflow;
  return m;
}

ToolCallContext make_ctx() {
  ToolCallContext ctx;
  ctx.session_id = "sess-hook-wiring";
  ctx.caller_layer = "workflow";
  return ctx;
}

ToolCall make_call(const std::string& id, const std::string& name,
                   const std::string& args_json) {
  ToolCall call;
  call.id = id;
  call.name = name;
  call.arguments = args_json;
  return call;
}

std::shared_ptr<IInteractionBus> alias(test::MockBus& bus) {
  return std::shared_ptr<IInteractionBus>(&bus, [](IInteractionBus*) {});
}

/// 无 hook 的 coordinator，用于在测试内重置预算到已知状态。
/// （预算耗尽后连 `budget/set_limit` 都会被 `*` hook 拒绝，所以重置必须走无 hook 的实例。）
void set_budget_limit(ToolRegistry& registry, const std::string& limit) {
  ToolCoordinator setup(registry, std::make_shared<AgentModePolicy>(),
                        make_test_auto_callback(true));
  const auto result = setup.execute(make_meta("budget/set_limit", ToolCategory::Execute),
                                    make_ctx(), {{"limit_usd", limit}});
  REQUIRE(result.ok);
}

std::string deny_reason(const BusEvent* ev) {
  if (ev == nullptr) return "";
  return ev->payload.meta.value("reason", std::string{});
}

}  // namespace

TEST_CASE("hook wiring: PluginLoader forwards host registry; pre-hook denies with attribution",
          "[hook-wiring][e2e]") {
  ensure_plugin_path_env();
  test::MockBus bus;
  hydraforge::PluginLoader loader;
  ToolRegistry registry;
  ToolHookRegistry hooks;  // 宿主拥有

  loader.set_hook_registry(&hooks);
  REQUIRE(loader.load_so(TEST_BUDGET_AGENT_SO_PATH, registry));
  REQUIRE(loader.any_loaded_plugin_exports_hooks());

  // 预算置零：budget_agent 的 FailClosed pre-hook 从此拒绝一切工具调用。
  set_budget_limit(registry, "0");

  // chat 主路径的 coordinator 在 backend 内部 ⇒ 必须经这个入口注入。
  CoordinatorBackend backend(registry, std::make_shared<AgentModePolicy>(),
                             /*gate=*/{}, alias(bus), "sess-hook-wiring",
                             /*caller_layer=*/"workflow");
  backend.set_hook_registry(&hooks);

  const auto result = backend.execute(
      make_call("call-1", "budget/query", "{}"),
      make_meta("budget/query", ToolCategory::ReadOnly));

  REQUIRE_FALSE(result.ok);
  REQUIRE(result.error_code.has_value());
  REQUIRE(*result.error_code == ErrorCode::PermissionDenied);  // 不是 ToolNotRegistered/Unknown

  const BusEvent* ev = bus.last("tool.audit.denied");
  REQUIRE(ev != nullptr);
  const std::string reason = deny_reason(ev);
  // payload 必须能归因到「哪个 hook + 为什么」。
  REQUIRE(reason.find("pre_hook_") != std::string::npos);
  REQUIRE(reason.find("budget exceeded") != std::string::npos);
}

TEST_CASE("hook wiring: one host registry denies on both chat and command paths",
          "[hook-wiring][e2e]") {
  ensure_plugin_path_env();
  test::MockBus bus;
  hydraforge::PluginLoader loader;
  ToolRegistry registry;
  ToolHookRegistry hooks;

  loader.set_hook_registry(&hooks);
  REQUIRE(loader.load_so(TEST_BUDGET_AGENT_SO_PATH, registry));
  set_budget_limit(registry, "0");

  // 两个**独立的** coordinator 实例，注入**同一个** registry。
  // 若实现各自 new 一个 registry，第二次 Deny 不会发生 —— 这条用例就是为识别它而存在。
  CoordinatorBackend backend(registry, std::make_shared<AgentModePolicy>(), {},
                             alias(bus), "sess-shared-registry");
  backend.set_hook_registry(&hooks);

  ToolCoordinator command_coordinator(registry, std::make_shared<AgentModePolicy>(),
                                      make_test_auto_callback(true), alias(bus));
  command_coordinator.set_hook_registry(&hooks);

  bus.clear();
  const auto chat_result = backend.execute(
      make_call("call-chat", "budget/query", "{}"),
      make_meta("budget/query", ToolCategory::ReadOnly));
  const auto command_result = command_coordinator.execute(
      make_meta("budget/query", ToolCategory::ReadOnly), make_ctx(), {});

  REQUIRE_FALSE(chat_result.ok);
  REQUIRE_FALSE(command_result.ok);
  REQUIRE(bus.count("tool.audit.denied") == 2);
}

TEST_CASE("hook wiring: no registry injected means zero behavior change",
          "[hook-wiring][e2e]") {
  ensure_plugin_path_env();
  test::MockBus bus;
  hydraforge::PluginLoader loader;  // 不注入 hook registry
  ToolRegistry registry;

  REQUIRE(loader.load_so(TEST_BUDGET_AGENT_SO_PATH, registry));
  // 符号仍然被导出（loader 只是没注册），这正是宿主自检要报告的情形。
  REQUIRE(loader.any_loaded_plugin_exports_hooks());

  set_budget_limit(registry, "0");

  ToolCoordinator coordinator(registry, std::make_shared<AgentModePolicy>(),
                              make_test_auto_callback(true), alias(bus));
  const auto result = coordinator.execute(make_meta("budget/query", ToolCategory::ReadOnly),
                                          make_ctx(), {});

  REQUIRE(result.ok);                 // 没有 hook ⇒ 预算为 0 也照常执行
  REQUIRE(bus.count("tool.audit.denied") == 0);
}

TEST_CASE("hook wiring: unregistered tool is not a hook deny", "[hook-wiring][e2e]") {
  ensure_plugin_path_env();
  test::MockBus bus;
  hydraforge::PluginLoader loader;
  ToolRegistry registry;
  ToolHookRegistry hooks;

  loader.set_hook_registry(&hooks);
  REQUIRE(loader.load_so(TEST_BUDGET_AGENT_SO_PATH, registry));
  set_budget_limit(registry, "1000");  // 预算充足 ⇒ pre-hook 放行

  CoordinatorBackend backend(registry, std::make_shared<AgentModePolicy>(), {},
                             alias(bus), "sess-unregistered");
  backend.set_hook_registry(&hooks);

  const auto result = backend.execute(make_call("call-missing", "no/such_tool", "{}"),
                                      make_meta("no/such_tool", ToolCategory::ReadOnly));

  REQUIRE_FALSE(result.ok);
  REQUIRE(result.error_code.has_value());
  // 「工具没注册」绝不能被误当成「hook 拦住了」。
  REQUIRE(*result.error_code != ErrorCode::PermissionDenied);

  // 失败调用本身仍会发一条 `tool.audit.denied`（既有设计：失败也是定论），
  // 但它的 reason 不得带 hook 归因前缀 —— 这正是「只数事件条数」会误判的地方。
  const BusEvent* ev = bus.last("tool.audit.denied");
  if (ev != nullptr) {
    REQUIRE(deny_reason(ev).find("pre_hook_") == std::string::npos);
  }
}

TEST_CASE("hook wiring: clear() drops hooks before plugin unload", "[hook-wiring][e2e]") {
  ensure_plugin_path_env();
  test::MockBus bus;
  hydraforge::PluginLoader loader;
  ToolRegistry registry;
  ToolHookRegistry hooks;

  loader.set_hook_registry(&hooks);
  REQUIRE(loader.load_so(TEST_BUDGET_AGENT_SO_PATH, registry));
  set_budget_limit(registry, "0");

  CoordinatorBackend backend(registry, std::make_shared<AgentModePolicy>(), {},
                             alias(bus), "sess-clear");
  backend.set_hook_registry(&hooks);

  const auto denied = backend.execute(make_call("call-1", "budget/query", "{}"),
                                      make_meta("budget/query", ToolCategory::ReadOnly));
  REQUIRE_FALSE(denied.ok);

  // 卸载前清空：hook 是插件 .so 内的函数指针，clear 后不得再被调用。
  hooks.clear();
  const auto allowed = backend.execute(make_call("call-2", "budget/query", "{}"),
                                       make_meta("budget/query", ToolCategory::ReadOnly));
  REQUIRE(allowed.ok);  // 没有 hook 了 ⇒ 预算 0 也照常执行

  // 先清空工具回调（同样指向插件 .so），再 dlclose —— 这是宿主必须遵守的顺序。
  for (const auto& name : registry.list_tools()) {
    registry.unregister_tool_function(name);
  }
  REQUIRE(loader.unload_plugin("infra.budget"));
}
