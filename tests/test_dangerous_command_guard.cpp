// tests/test_dangerous_command_guard.cpp
// 功能描述：危险命令守卫的**接线**守卫（单一判据 DangerousPatterns::find_dangerous_command）。
//
// 缺陷背景（2026-12-18，三重断裂，任一单独存在即足以让守卫失效）：
//   ① ToolCoordinator 只查参数名 "cmd"，真实 `shell/exec` 用 "command"；
//   ② SecureToolRegistry 只认工具名 "shell.exec"，真实注册名是 "shell/exec"；
//   ③ DSLEngine 默认 `tool_coordinator_ == nullptr` ⇒ 走 approval_handler_ 分支直接进
//      registry，**根本不经过** ① 所在的 BusinessRules ⇒ 守卫在生产路径上不存在。
// 实测证据：修复前 `rm -rf` 经真实 `DSLEngine::run()` 被原样执行。
//
// 判据（每条都必须能独立变红）：
//   AC-1 经 DSLEngine::run()，Execute 类工具的 "command" 参数命中危险模式 ⇒ 工具**不被执行**
//   AC-2 同上，参数名为 "cmd" ⇒ 同样被拦（两键同判据，不是各写一套）
//   AC-3 安全命令不被误杀（守卫只在命中黑名单时拒绝）
//   AC-4 ToolCoordinator 路径对 "command" 同样生效
//   AC-5 SecureToolRegistry 对真实工具名 "shell/exec" 生效

#include "catch_amalgamated.hpp"

#include "core/engine.h"
#include "common/tools/registry.h"
#include "common/tools/tool_coordinator.h"
#include "common/policy/execution_policy.h"
#include "agenticdsl/tools/secure_tool_registry.h"

#include <string>
#include <unordered_map>

using namespace agenticdsl;

namespace {

std::string graph(const std::string& nodes) {
  return "### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\nnodes:\n" +
         nodes + "\n# --- END AgenticDSL ---\n```\n";
}

ToolMetadata exec_meta(const std::string& name, const std::string& arg_key) {
  ToolMetadata m;
  m.name = name;
  m.description = "test-only execute tool";
  m.domain = "shell";
  m.category = ToolCategory::Execute;
  m.min_layer = LayerProfile::Workflow;
  m.approval = ApprovalPolicy{.requires_approval_in_plan = true,
                              .requires_approval_in_agent = true,
                              .requires_approval_in_yolo = false,
                              .force_approval_always = false};
  m.allowed_layers = {LayerProfile::Workflow};
  m.read_only = false;
  m.destructive = true;
  m.idempotent = false;
  m.open_world = true;
  m.input_schema = nlohmann::json({{"type", "object"},
                                  {"properties", {{arg_key, {{"type", "string"}}}}},
                                  {"required", nlohmann::json::array({arg_key})}});
  return m;
}

// 在 DSLEngine 上注册一个「记录自己是否被执行」的 Execute 工具，并跑一条 tool_call。
struct EngineRunOutcome {
  bool run_success = false;
  std::string message;
  bool tool_executed = false;
  std::string seen_command;
};

EngineRunOutcome run_engine_tool_call(const std::string& arg_key, const std::string& command) {
  const std::string tool_name = "shell/exec";
  auto engine = DSLEngine::from_markdown(graph(
      "    - {id: start, type: start, next: [\"/main/tc\"]}\n"
      "    - {id: tc, type: tool_call, tool: \"" + tool_name + "\", arguments: {" + arg_key +
      ": \"" + command + "\"}, output_keys: [out]}\n"));
  REQUIRE(engine != nullptr);
  // ADR-0098 D3：显式注入审批通道（默认审批面已收紧为 fail-closed）；
  // 本测试判据是危险命令守卫，不是默认审批面（后者由 test_default_approval_surface 覆盖）。
  REQUIRE(engine->set_approval_callback(
      [](const ApprovalRequest&, int) { return true; }));

  EngineRunOutcome out;
  engine->get_tool_registry().register_tool_function(
      tool_name, exec_meta(tool_name, arg_key),
      [&out](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
        out.tool_executed = true;
        auto it = args.find("command");
        if (it == args.end()) it = args.find("cmd");
        if (it != args.end()) out.seen_command = it->second;
        return {{"out", "executed"}};
      });

  auto result = engine->run(LayeredContext{});
  out.run_success = result.success;
  out.message = result.message;
  return out;
}

}  // namespace

// AC-1：真实参数名 "command"（PDK shell/exec 的 schema 就是它）
TEST_CASE("dangerous command in 'command' arg is blocked on the DSLEngine path",
          "[dangerous-command][wiring][engine]") {
  const auto out = run_engine_tool_call("command", "rm -rf /tmp/opencode/guard_target");
  CHECK_FALSE(out.tool_executed);
  CHECK_FALSE(out.run_success);
  CHECK(out.message.find("dangerous pattern") != std::string::npos);
}

// AC-2：另一个命令类键 "cmd"（env backend）走同一判据
TEST_CASE("dangerous command in 'cmd' arg is blocked on the DSLEngine path",
          "[dangerous-command][wiring][engine]") {
  const auto out = run_engine_tool_call("cmd", "rm -rf /tmp/opencode/guard_target");
  CHECK_FALSE(out.tool_executed);
  CHECK_FALSE(out.run_success);
}

// AC-3：不误杀
TEST_CASE("safe command still executes", "[dangerous-command][wiring][engine]") {
  const auto out = run_engine_tool_call("command", "echo hello");
  CHECK(out.tool_executed);
  CHECK(out.run_success);
  CHECK(out.seen_command == "echo hello");
}

// AC-4：ToolCoordinator 路径（另一个调用面）对 "command" 同样生效
TEST_CASE("ToolCoordinator blocks dangerous command regardless of arg key",
          "[dangerous-command][coordinator]") {
  ToolRegistry registry;
  auto meta = exec_meta("shell/exec", "command");
  bool executed = false;
  registry.register_tool_function(
      "shell/exec", meta,
      [&executed](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
        executed = true;
        return {{"ok", true}};
      });

  ToolCoordinator coord(registry, std::shared_ptr<IExecutionPolicy>{}, ApprovalCallback{},
                        nullptr, 300000);
  ToolCallContext ctx;
  ctx.caller_layer = "workflow";

  auto r_command = coord.execute(meta, ctx, nlohmann::json::object({{"command", "rm -rf /x"}}));
  CHECK_FALSE(r_command.ok);
  CHECK(r_command.meta.value("reason", "") == "dangerous_pattern_detected");

  auto r_cmd = coord.execute(meta, ctx, nlohmann::json::object({{"cmd", "rm -rf /x"}}));
  CHECK_FALSE(r_cmd.ok);
  CHECK_FALSE(executed);
}

// AC-5：SecureToolRegistry 对**真实**工具名生效
TEST_CASE("SecureToolRegistry guards the real 'shell/exec' tool name",
          "[dangerous-command][secure-registry]") {
  ToolRegistry registry;
  auto meta = exec_meta("shell/exec", "command");
  registry.register_tool_function(
      "shell/exec", meta,
      [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
        return {{"ok", true}};
      });

  SecureToolRegistry secure(registry);
  const std::unordered_map<std::string, std::string> args{{"command", "rm -rf /tmp/x"}};

  auto blocked = secure.call_direct("shell/exec", args);
  CHECK_FALSE(blocked.allowed);
  CHECK(blocked.error.code == SecurityError::Code::DangerousCommand);

  auto safe = secure.call_direct("shell/exec", {{"command", "echo hi"}});
  CHECK(safe.allowed);
}
