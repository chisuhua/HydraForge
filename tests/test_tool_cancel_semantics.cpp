// tests/test_tool_cancel_semantics.cpp
// 功能描述：ADR-0072 D4.2 的守卫 —— 入口取消 MUST 返回 `Cancelled` 且 `start`/`end` 成对。
//
// 覆盖映射（change 2026-12-12-adr0072-post-hook-stream-impl 的 AC-1）：
//   - 入口取消（token 已 stop）⇒ `ToolResult.ok == false` + `error_code == Cancelled`；
//   - `tool.execution.start` 1 条 + `tool.execution.end` 1 条（`end.ok=false`、`error_code=="Cancelled"`）；
//   - `tool.audit.denied` 保留（1 条）；
//   - 正常路径零回归：`start`/`end` 各 1 条且 `end.ok=true`。
#include "catch_amalgamated.hpp"

#include <memory>
#include <stop_token>
#include <unordered_map>

#include "agenticdsl/contract/iinteraction_bus.h"
#include "agenticdsl/contract/itool_registry.h"
#include "common/policy/agent_mode_policy.h"
#include "common/policy/approval_callbacks.h"
#include "common/tools/tool_coordinator.h"
#include "test_helpers/mock_bus.h"

using namespace agenticdsl;

namespace {

class MockToolRegistry : public IToolRegistry {
 public:
  nlohmann::json call_tool(const std::string&,
                           const std::unordered_map<std::string, std::string>&) override {
    return {{"mock_result", "ok"}};
  }
  bool has_tool(const std::string&) const override { return true; }
  std::vector<std::string> list_tools() const override { return {"mock_tool"}; }
  std::vector<std::pair<std::string, ToolMetadata>> list_metadata() const override { return {}; }
  void register_tool_function(std::string, ToolMetadata, ToolFunc) override {}
  void unregister_tool_function(const std::string&) override {}
  void register_llm_tool(std::string, std::unique_ptr<ILLMTool>, const LLMParams&) override {}
  bool is_llm_tool(const std::string&) const override { return false; }
  const LLMParams& get_llm_params(const std::string&) const override {
    static LLMParams p;
    return p;
  }
  nlohmann::json call_llm_tool(const std::string&, const std::string&,
                               const LLMParams&) override {
    return nullptr;
  }
  void set_cost_callback(CostCallback) override {}
};

ToolMetadata make_meta(const std::string& name) {
  ToolMetadata m;
  m.name = name;
  m.description = "test tool";
  m.domain = "test";
  m.category = ToolCategory::ReadOnly;
  m.min_layer = LayerProfile::Workflow;
  return m;
}

ToolCallContext make_ctx() {
  ToolCallContext ctx;
  ctx.session_id = "test_session";
  ctx.caller_layer = "workflow";
  ctx.target_path = "/tmp/test";
  return ctx;
}

}  // namespace

TEST_CASE("entry cancellation returns Cancelled and emits paired start/end",
          "[tool_cancel][d4.2]") {
  MockToolRegistry registry;
  test::MockBus bus;
  auto policy = std::make_shared<AgentModePolicy>();
  ToolCoordinator coordinator(registry, policy, make_test_auto_callback(true),
                              std::shared_ptr<IInteractionBus>(&bus, [](IInteractionBus*) {}));

  std::stop_source src;
  src.request_stop();
  const auto result = coordinator.execute(make_meta("probe"), make_ctx(), {}, src.get_token());

  CHECK_FALSE(result.ok);
  REQUIRE(result.error_code.has_value());
  CHECK(*result.error_code == ErrorCode::Cancelled);

  // ADR-0091 §二.2.4：每个调用都有终态事件 ⇒ 取消也必须 start/end 成对
  CHECK(bus.count("tool.execution.start") == 1);
  CHECK(bus.count("tool.execution.end") == 1);
  CHECK(bus.count("tool.audit.denied") == 1);

  auto end = bus.last("tool.execution.end");
  REQUIRE(end != nullptr);
  CHECK(end->payload.data["ok"] == false);
  REQUIRE(end->payload.data.contains("error_code"));
  CHECK(end->payload.data["error_code"] == "Cancelled");
}

TEST_CASE("normal path keeps start/end pairing unchanged",
          "[tool_cancel][regression]") {
  MockToolRegistry registry;
  test::MockBus bus;
  auto policy = std::make_shared<AgentModePolicy>();
  ToolCoordinator coordinator(registry, policy, make_test_auto_callback(true),
                              std::shared_ptr<IInteractionBus>(&bus, [](IInteractionBus*) {}));

  const auto result = coordinator.execute(make_meta("probe"), make_ctx(), {});

  CHECK(result.ok);
  CHECK(bus.count("tool.execution.start") == 1);
  CHECK(bus.count("tool.execution.end") == 1);
  auto end = bus.last("tool.execution.end");
  REQUIRE(end != nullptr);
  CHECK(end->payload.data["ok"] == true);
  CHECK_FALSE(end->payload.data.contains("error_code"));
}
