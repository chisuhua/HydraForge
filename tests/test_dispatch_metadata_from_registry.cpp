// tests/test_dispatch_metadata_from_registry.cpp
// 功能描述：ADR-0092 组 B 的 B2 + B7 守卫 —— `node_executor` 的元数据来源与无策略路径判定。
//
// 修的是什么（ADR-0092 §背景）：
//   `node_executor.cpp:528-530` 此前**现造** `ToolMetadata{name, category=Execute}`，
//   丢掉注册表里的 `approval` / `exposure` / `domain`
//   ⇒ 一个 `force_approval_always = true` 的工具经 DSL `tool_call` 节点执行时
//     **不会被审批门拦住**（策略看到的是现造的那份）。
//
// 本文件钉住两件事：
//   1. **B2**：元数据来自注册表 ⇒ `force_approval_always` 能被策略看到；
//   2. **B7**：无 coordinator / 无 approval_handler 时按 D6 判定（默认策略）。
#include "catch_amalgamated.hpp"

#include "executor/node_executor.h"
#include "common/policy/agent_mode_policy.h"
#include "common/policy/approval_handler.h"
#include "common/tools/registry.h"
#include "common/tools/tool_coordinator.h"

#include <nlohmann/json.hpp>

#include <memory>
#include <string>
#include <unordered_map>

namespace {

agenticdsl::ToolMetadata make_meta(const std::string& name,
                                   agenticdsl::ToolCategory category,
                                   bool force_approval_always = false,
                                   const std::string& domain = "test") {
  agenticdsl::ToolMetadata meta;
  meta.name = name;
  meta.description = "dispatch metadata probe";
  meta.domain = domain;
  meta.category = category;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.approval.force_approval_always = force_approval_always;
  return meta;
}

/// 直接构造执行器（= 无策略路径）并跑一次工具分发。

}  // namespace

TEST_CASE("B2: dispatch sees registry approval metadata (force_approval_always)",
          "[adr-0092][b2][node-executor]") {
  agenticdsl::ToolRegistry registry;
  int invoked = 0;
  registry.register_tool("probe/floor",
                         make_meta("probe/floor", agenticdsl::ToolCategory::WriteFile,
                                   /*force_approval_always=*/true),
                         [&invoked](const std::unordered_map<std::string, std::string>&) {
                           ++invoked;
                           return nlohmann::json{{"ok", true}};
                         });
  // 判别力补充（review 后加）：一个 ReadOnly + requires_approval_in_agent=false 的工具。
  // **现造** meta 给的是 `category=Execute` + 默认 `requires_approval_in_agent=true`
  // ⇒ 会被拦；只有「真读到注册表」才会放行 ⇒ 这条能区分「meta 换源」前后。
  registry.register_tool("probe/readonly_noapproval",
                         [&] {
                           auto m = make_meta("probe/readonly_noapproval",
                                              agenticdsl::ToolCategory::ReadOnly);
                           m.approval.requires_approval_in_agent = false;
                           return m;
                         }(),
                         [&invoked](const std::unordered_map<std::string, std::string>&) {
                           ++invoked;
                           return nlohmann::json{{"ok", true}};
                         });

  // 注入一个「恒拒绝」的审批处理器。
  auto policy = std::make_shared<agenticdsl::AgentModePolicy>();
  agenticdsl::ApprovalHandler handler(
      policy, [](const agenticdsl::ApprovalRequest&, int) { return false; }, 1000);

  agenticdsl::NodeExecutor executor(registry, nullptr);
  executor.set_approval_handler(&handler);

  agenticdsl::Context ctx;
  // ① 有底线的工具 ⇒ 被拦，且 handler 未被调用（元数据来自注册表 ⇒ force 可见）
  CHECK_THROWS(executor.dispatch_to_tool_for_test("probe/floor", "/main/probe", {}, {}));
  CHECK(invoked == 0);
  // ② 注册表说「ReadOnly 且 agent 档免批」⇒ can_skip 命中 ⇒ 放行
  //    （若 meta 是现造的 Execute + agent 默认 true，这一条会红）
  CHECK_NOTHROW(executor.dispatch_to_tool_for_test("probe/readonly_noapproval", "/main/probe", {}, {}));
  CHECK(invoked == 1);
}

TEST_CASE("B2: dispatch sees registry approval metadata on the coordinator path too",
          "[adr-0092][b2][node-executor][caller-layer]") {
  // B2 的**第二条分支**：走 `ToolCoordinator`（不是 `approval_handler_`）。
  // 这条分支此前**无守卫** —— 因为 `dispatch_to_tool` 从不设 `caller_layer`
  // ⇒ `ToolCoordinator::execute` 的 Step 1 `parse_layer("")` 抛异常
  // ⇒ 恒返回 `ErrorCode::Unknown`，工具从未被执行。
  // 修复见 `openspec/changes/2026-12-08-fix-node-executor-caller-layer/`。
  agenticdsl::ToolRegistry registry;
  int invoked = 0;

  // ① 注册表说「ReadOnly + agent 档免批」⇒ 放行（证明 meta 来自注册表）
  registry.register_tool(
      "probe/readonly_noapproval",
      [&] {
        auto m = make_meta("probe/readonly_noapproval", agenticdsl::ToolCategory::ReadOnly);
        m.approval.requires_approval_in_agent = false;
        return m;
      }(),
      [&invoked](const std::unordered_map<std::string, std::string>&) {
        ++invoked;
        return nlohmann::json{{"ok", true}};
      });

  // ② 注册表说「force_approval_always」⇒ 被拦（若 meta 是现造的，这条会假绿）
  registry.register_tool(
      "probe/floor", make_meta("probe/floor", agenticdsl::ToolCategory::WriteFile,
                                /*force_approval_always=*/true),
      [&invoked](const std::unordered_map<std::string, std::string>&) {
        ++invoked;
        return nlohmann::json{{"ok", true}};
      });

  auto policy = std::make_shared<agenticdsl::AgentModePolicy>();
  int approval_calls = 0;
  agenticdsl::ToolCoordinator coordinator(
      registry, policy,
      [&approval_calls](const agenticdsl::ApprovalRequest&, int) {
        ++approval_calls;
        return false;  // 恒拒绝
      });

  agenticdsl::NodeExecutor executor(registry, nullptr);
  executor.set_tool_coordinator(&coordinator);

  agenticdsl::Context ctx;
  // ① 免批 ⇒ 放行
  {
    auto [res, _c] =
        executor.dispatch_to_tool_for_test("probe/readonly_noapproval", "/main/probe", {}, {});
    CHECK(res.ok == true);
  }
  CHECK(invoked == 1);
  // ② 有底线 ⇒ 审批被问 + 工具未执行。
  // ⚠️ coordinator 分支与 `approval_handler_` 分支的**拒绝形态不同**：
  //    coordinator 返回 `ToolResult{ok=false, error_code=PermissionDenied}`（不抛），
  //    `approval_handler_` 分支才 `throw std::runtime_error`。
  //    ⇒ 这里 MUST 断言返回值，**不可**照抄上面那条分支的 `CHECK_THROWS`。
  {
    auto [res, _c] =
        executor.dispatch_to_tool_for_test("probe/floor", "/main/probe", {}, {});
    CHECK(res.ok == false);
    REQUIRE(res.error_code.has_value());
    CHECK(*res.error_code == agenticdsl::ErrorCode::PermissionDenied);
  }
  CHECK(approval_calls == 1);
  CHECK(invoked == 1);
}

TEST_CASE("B7: no-policy path denies write tools (D6 row 5)", "[adr-0092][b7]") {
  agenticdsl::ToolRegistry registry;
  int invoked = 0;
  registry.register_tool("probe/write", make_meta("probe/write", agenticdsl::ToolCategory::WriteFile),
                         [&invoked](const std::unordered_map<std::string, std::string>&) {
                           ++invoked;
                           return nlohmann::json{{"ok", true}};
                         });

  agenticdsl::NodeExecutor executor(registry, nullptr);  // 无 coordinator / 无 handler
  agenticdsl::Context ctx;
  CHECK_THROWS(executor.dispatch_to_tool_for_test("probe/write", "/main/probe", {}, {}));
  CHECK(invoked == 0);
}

TEST_CASE("B7: no-policy path allows internal read-only tools (D6 row 4)",
          "[adr-0092][b7]") {
  agenticdsl::ToolRegistry registry;
  int invoked = 0;
  registry.register_tool("probe/read", make_meta("probe/read", agenticdsl::ToolCategory::ReadOnly),
                         [&invoked](const std::unordered_map<std::string, std::string>&) {
                           ++invoked;
                           return nlohmann::json{{"ok", true}};
                         });

  agenticdsl::NodeExecutor executor(registry, nullptr);
  agenticdsl::Context ctx;
  CHECK_NOTHROW(executor.dispatch_to_tool_for_test("probe/read", "/main/probe", {}, {}));
  CHECK(invoked == 1);
}

TEST_CASE("B7: no-policy path denies mcp: source even if read-only (D6 row 1)",
          "[adr-0092][b7]") {
  agenticdsl::ToolRegistry registry;
  int invoked = 0;
  registry.register_tool("probe/mcp",
                         make_meta("probe/mcp", agenticdsl::ToolCategory::ReadOnly,
                                   /*force=*/false, /*domain=*/"mcp:server"),
                         [&invoked](const std::unordered_map<std::string, std::string>&) {
                           ++invoked;
                           return nlohmann::json{{"ok", true}};
                         });

  agenticdsl::NodeExecutor executor(registry, nullptr);
  agenticdsl::Context ctx;
  CHECK_THROWS(executor.dispatch_to_tool_for_test("probe/mcp", "/main/probe", {}, {}));
  CHECK(invoked == 0);
}
