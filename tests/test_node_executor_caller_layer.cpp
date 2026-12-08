// tests/test_node_executor_caller_layer.cpp
// 功能描述：`NodeExecutor` 分发工具时 MUST 携带合法的 `caller_layer`。
//
// 缺陷（既有，非本轮引入）：
//   `NodeExecutor::dispatch_to_tool` 构造 `ToolCallContext` 时只填
//   `call_count_this_session` / `target_path`，**从不设 `caller_layer`**（空串）
//   ⇒ `ToolCoordinator::execute` 的第一步 `parse_layer(ctx.caller_layer)` 抛
//     `std::invalid_argument`（`layer_profile.cpp:32`）
//   ⇒ 被 `tool_coordinator.cpp:703` 捕获 ⇒ 返回 `ErrorCode::Unknown`
//   ⇒ **在审批判定（Step 2）之前**返回 ⇒ 工具**根本没被执行**。
//
// 影响面（现场核实）：本仓 in-house host 都不踩
//   （`DSLEngine` 恒注入 `ApprovalHandler` ⇒ 走另一分支；demo 的 DSL 在 child engine 里跑）
//   ⇒ 准确表述是「库使用者可能踩」。但它让 ADR-0092 **B2** 的
//   「coordinator 路径也能看到注册元数据」至今无守卫。
//
// 本文件钉住三件事（见 design D3）：
//   1. 工具**真的被调用**了（修好之前 handler 计数 = 0）；
//   2. `caller_layer` 的**值**确实是 `"workflow"`（从运行时事件取，不是从实现里读 ——
//      后者是同义反复，改了实现断言也一起变，永远绿）；
//   3. **审批门真的被触达**（修复没有把审批判定绕过去）。
#include "catch_amalgamated.hpp"

#include "executor/node_executor.h"

#include "agenticdsl/contract/bus_event.h"
#include "agenticdsl/contract/inmemory_bus.h"

#include "common/policy/agent_mode_policy.h"
#include "common/tools/registry.h"
#include "common/tools/tool_coordinator.h"

#include <nlohmann/json.hpp>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

agenticdsl::ToolMetadata make_meta(const std::string& name,
                                    agenticdsl::ToolCategory category,
                                    bool force_approval_always = false,
                                    bool requires_approval_in_agent = true) {
  agenticdsl::ToolMetadata meta;
  meta.name = name;
  meta.description = "caller_layer probe";
  meta.domain = "test";
  meta.category = category;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.allowed_layers = {agenticdsl::LayerProfile::Workflow};
  meta.approval.force_approval_always = force_approval_always;
  meta.approval.requires_approval_in_agent = requires_approval_in_agent;
  return meta;
}

}  // namespace

TEST_CASE("caller_layer: coordinator path really executes the tool",
          "[caller-layer][node-executor]") {
  agenticdsl::ToolRegistry registry;
  int invoked = 0;
  registry.register_tool(
      "probe/read", make_meta("probe/read", agenticdsl::ToolCategory::ReadOnly,
                               /*force_approval_always=*/false,
                               /*requires_approval_in_agent=*/false),
      [&invoked](const std::unordered_map<std::string, std::string>&) {
        ++invoked;
        return nlohmann::json{{"ok", true}};
      });

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto policy = std::make_shared<agenticdsl::AgentModePolicy>();
  int approval_calls = 0;
  agenticdsl::ToolCoordinator coordinator(
      registry, policy,
      [&approval_calls](const agenticdsl::ApprovalRequest&, int) {
        ++approval_calls;
        return false;  // 恒拒绝 —— 本用例走免审批格，不该被问到
      },
      bus);

  agenticdsl::NodeExecutor executor(registry, nullptr);
  executor.set_tool_coordinator(&coordinator);

  auto [result, _ctx] =
      executor.dispatch_to_tool_for_test("probe/read", "/main/probe", {}, {});

  // 修复前：ok=false / error_code=Unknown(0) / invoked=0
  CHECK(result.ok == true);
  CHECK(result.error_code == std::nullopt);
  CHECK(invoked == 1);
  // ReadOnly + 非强制 ⇒ `AgentModePolicy::can_skip` 命中 ⇒ 不该走审批回调
  CHECK(approval_calls == 0);
}

TEST_CASE("caller_layer: audit event carries caller_layer=workflow",
          "[caller-layer][node-executor]") {
  agenticdsl::ToolRegistry registry;
  registry.register_tool(
      "probe/read", make_meta("probe/read", agenticdsl::ToolCategory::ReadOnly,
                               /*force_approval_always=*/false,
                               /*requires_approval_in_agent=*/false),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"ok", true}};
      });

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto policy = std::make_shared<agenticdsl::AgentModePolicy>();
  agenticdsl::ToolCoordinator coordinator(
      registry, policy,
      [](const agenticdsl::ApprovalRequest&, int) { return true; }, bus);

  std::vector<agenticdsl::BusEvent> events;
  bus->subscribe("tool.audit.invoked",
                 [&events](const agenticdsl::BusEvent& ev) { events.push_back(ev); });

  agenticdsl::NodeExecutor executor(registry, nullptr);
  executor.set_tool_coordinator(&coordinator);

  auto [result, _ctx] =
      executor.dispatch_to_tool_for_test("probe/read", "/main/probe", {}, {});
  bus->wait_for_drain();

  CHECK(result.ok == true);
  // `>= 1` 而非 `== 1`：将来 coordinator 若为重试/嵌套再发一条 `tool.audit.invoked`，
  // 严格相等会**假红**。本用例要断言的是「事件存在且 `caller_layer` 的值对」，不是「恰好一条」。
  REQUIRE(events.size() >= 1);
  // 值从**运行时事件**取（`audit_meta` 由 ToolCoordinator 自己写）⇒ 有判别力。
  // 修复前该事件根本不存在（失败发生在 Step 1 之前）。
  REQUIRE(events[0].payload.meta.contains("caller_layer"));
  CHECK(events[0].payload.meta["caller_layer"] == "workflow");
}

TEST_CASE("caller_layer: coordinator path reaches the approval gate",
          "[caller-layer][node-executor]") {
  agenticdsl::ToolRegistry registry;
  int invoked = 0;
  // force_approval_always ⇒ `can_skip` 不命中、`requires_approval` 为真 ⇒ 必须问
  registry.register_tool(
      "probe/write", make_meta("probe/write", agenticdsl::ToolCategory::WriteFile,
                                /*force_approval_always=*/true),
      [&invoked](const std::unordered_map<std::string, std::string>&) {
        ++invoked;
        return nlohmann::json{{"ok", true}};
      });

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto policy = std::make_shared<agenticdsl::AgentModePolicy>();
  int approval_calls = 0;
  agenticdsl::ToolCoordinator coordinator(
      registry, policy,
      [&approval_calls](const agenticdsl::ApprovalRequest&, int) {
        ++approval_calls;
        return false;  // 拒绝
      },
      bus);

  agenticdsl::NodeExecutor executor(registry, nullptr);
  executor.set_tool_coordinator(&coordinator);

  auto [result, _ctx] =
      executor.dispatch_to_tool_for_test("probe/write", "/main/probe", {}, {});

  // 审批**真的被触达**（修复前这一步走不到 —— 失败在 Step 1）
  CHECK(approval_calls == 1);
  CHECK(invoked == 0);
  CHECK(result.ok == false);
  REQUIRE(result.error_code.has_value());
  // `Unknown` 意味着失败发生在审批判定**之前**（那是本缺陷的症状）
  CHECK(*result.error_code == agenticdsl::ErrorCode::PermissionDenied);
}

TEST_CASE("caller_layer: empty caller_layer still fails closed (no consumer-side defaulting)",
          "[caller-layer][node-executor]") {
  // ⚠️ 这条守卫的是**修复的位置**：修在**生产侧**（`node_executor` 填值），
  //    不是在**消费侧**（`parse_layer` 对空串默认化）。
  // ⇒ 空串 MUST 仍然**响亮失败**，且错误信息 MUST 点名 `caller_layer`。
  //    若有人把 `parse_layer` 改成对空串默认返回某个层 ⇒ 本条红。
  // （`test_layer_profile.cpp` 已守「空串抛 `std::invalid_argument`」；
  //   本条守的是**经 coordinator 走一遍**时的可观测形态 + 文案。）
  agenticdsl::ToolRegistry registry;
  int invoked = 0;
  registry.register_tool(
      "probe/read", make_meta("probe/read", agenticdsl::ToolCategory::ReadOnly,
                               /*force_approval_always=*/false,
                               /*requires_approval_in_agent=*/false),
      [&invoked](const std::unordered_map<std::string, std::string>&) {
        ++invoked;
        return nlohmann::json{{"ok", true}};
      });

  auto policy = std::make_shared<agenticdsl::AgentModePolicy>();
  agenticdsl::ToolCoordinator coordinator(
      registry, policy, [](const agenticdsl::ApprovalRequest&, int) { return true; });

  agenticdsl::ToolMetadata meta =
      make_meta("probe/read", agenticdsl::ToolCategory::ReadOnly,
                /*force_approval_always=*/false,
                /*requires_approval_in_agent=*/false);
  agenticdsl::ToolCallContext ctx;  // `caller_layer` 故意留空
  ctx.session_id = "sess_empty_layer";

  auto result = coordinator.execute(meta, ctx, {});

  CHECK(result.ok == false);
  REQUIRE(result.error_code.has_value());
  CHECK(*result.error_code == agenticdsl::ErrorCode::Unknown);
  CHECK(invoked == 0);
  // 错误信息 MUST 点名 `caller_layer`（可读，不是空串或泛化文案）
  // ⇒ `ToolResult::error` 把消息双写进 `meta["error_message"]`（`tool_result.cpp:91`）
  REQUIRE(result.meta.contains("error_message"));
  CHECK(result.meta["error_message"].get<std::string>().find("caller_layer") != std::string::npos);
}
