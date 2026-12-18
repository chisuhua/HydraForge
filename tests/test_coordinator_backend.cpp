// tests/test_coordinator_backend.cpp
// #34 接线：把 ToolCoordinator 作为 chat 主路径的工具执行后端。
//
// 覆盖（每条都对应 ADR-0091 的一条裁决）：
//  - §二.2.3 校验执行点：schema 不合法 ⇒ `InvalidParams` 回模型，且**工具未被调用**
//  - §二.3 / coercion：Warn 模式下可转换的字符串被接受
//  - §二.2.4 单点发射：注入后端后，执行回路**不再**发 tool.execution.*（只有 Coordinator 发）
//  - 1.4b3 语义保持：`kModelOnly` 在 gate 为空时**默认拒绝**，注入 gate 后由它决定
#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/tools/tool_call_executor.h"
#include "common/policy/policy_factory.h"
#include "common/tools/coordinator_backend.h"
#include "common/tools/registry.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace {

struct Captured {
  int calls = 0;
  std::unordered_map<std::string, std::string> args;
};

agenticdsl::ToolMetadata make_meta(const std::string& name,
                                   agenticdsl::ToolExposure exposure) {
  agenticdsl::ToolMetadata meta{};
  meta.name = name;
  meta.description = "backend test tool";
  meta.domain = "test";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.exposure = exposure;
  meta.input_schema = nlohmann::json{
      {"type", "object"},
      {"properties", {{"path", {{"type", "string"}}}}},
      {"required", nlohmann::json::array({"path"})}};
  return meta;
}

void add_tool(agenticdsl::ToolRegistry& registry, const std::string& name,
              agenticdsl::ToolExposure exposure, Captured& cap) {
  registry.register_tool_function(
      name, make_meta(name, exposure),
      [&cap](const std::unordered_map<std::string, std::string>& args) {
        cap.calls++;
        cap.args = args;
        return nlohmann::json{{"ok", true}, {"path", args.count("path") ? args.at("path") : ""}};
      });
}

}  // namespace

TEST_CASE("coordinator backend: schema violation is rejected before the tool runs",
          "[coordinator-backend][validation][pi-34]") {
  Captured cap;
  agenticdsl::ToolRegistry registry;
  add_tool(registry, "demo/needs_path", agenticdsl::ToolExposure::kDirect, cap);

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto policy = std::shared_ptr<agenticdsl::IExecutionPolicy>(
      agenticdsl::PolicyFactory::create(agenticdsl::PolicyMode::Yolo));
  agenticdsl::CoordinatorBackend backend(registry, policy, {}, bus, "sess-be");

  // 缺必填字段 path
  const auto batch = agenticdsl::execute_tool_calls(
      registry, {agenticdsl::ToolCall{"c1", "demo/needs_path", R"({"other":"x"})"}},
      "sess-be", bus.get(), {}, {}, {}, &backend);
  bus->wait_for_drain();

  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE_FALSE(batch.outcomes[0].ok());
  REQUIRE(batch.outcomes[0].result.error_code == agenticdsl::ErrorCode::InvalidParams);
  REQUIRE(cap.calls == 0);   // 校验拦在工具之前（ADR-0091 §二.2.3 的执行点）
  // 可诊断信息回给模型
  REQUIRE(batch.tool_messages[0].content.find("InvalidParams") != std::string::npos);
}

TEST_CASE("coordinator backend: valid args are flattened and reach the tool",
          "[coordinator-backend][args][pi-34]") {
  Captured cap;
  agenticdsl::ToolRegistry registry;
  add_tool(registry, "demo/needs_path", agenticdsl::ToolExposure::kDirect, cap);

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto policy = std::shared_ptr<agenticdsl::IExecutionPolicy>(
      agenticdsl::PolicyFactory::create(agenticdsl::PolicyMode::Yolo));
  agenticdsl::CoordinatorBackend backend(registry, policy, {}, bus, "sess-be2");

  const auto batch = agenticdsl::execute_tool_calls(
      registry, {agenticdsl::ToolCall{"c1", "demo/needs_path", R"({"path":"a.txt"})"}},
      "sess-be2", bus.get(), {}, {}, {}, &backend);
  bus->wait_for_drain();

  REQUIRE(batch.outcomes[0].ok());
  REQUIRE(cap.calls == 1);
  REQUIRE(cap.args.at("path") == "a.txt");
}

TEST_CASE("coordinator backend: no double tool.execution events (single emitter)",
          "[coordinator-backend][events][pi-34]") {
  Captured cap;
  agenticdsl::ToolRegistry registry;
  add_tool(registry, "demo/needs_path", agenticdsl::ToolExposure::kDirect, cap);

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  std::vector<std::string> topics;
  bus->subscribe("tool.execution.start", [&](const agenticdsl::BusEvent&) { topics.push_back("start"); });
  bus->subscribe("tool.execution.end", [&](const agenticdsl::BusEvent&) { topics.push_back("end"); });

  auto policy = std::shared_ptr<agenticdsl::IExecutionPolicy>(
      agenticdsl::PolicyFactory::create(agenticdsl::PolicyMode::Yolo));
  agenticdsl::CoordinatorBackend backend(registry, policy, {}, bus, "sess-be3");

  const auto batch = agenticdsl::execute_tool_calls(
      registry, {agenticdsl::ToolCall{"c1", "demo/needs_path", R"({"path":"a"})"}},
      "sess-be3", bus.get(), {}, {}, {}, &backend);
  bus->wait_for_drain();

  REQUIRE(batch.outcomes[0].ok());
  // 恰好一对（Coordinator 发的那一对）—— 执行回路不得再发
  REQUIRE(topics.size() == 2);
  REQUIRE(topics[0] == "start");
  REQUIRE(topics[1] == "end");
}

TEST_CASE("coordinator backend: exposure is not an approval switch (ADR-0092 D2)",
          "[coordinator-backend][exposure][approval]") {
  // ADR-0092 §D2：`exposure` 只回答「模型看不看得见」，不回答「执行前问不问人」。
  // `kModelOnly` 工具在 Yolo 策略 + 默认 ApprovalPolicy（ReadOnly + force=false）下
  // 由内层策略的 can_skip 直接放行 —— 不再被 ExposureAwarePolicy 强行要求审批。
  Captured cap;
  agenticdsl::ToolRegistry registry;
  add_tool(registry, "demo/gated", agenticdsl::ToolExposure::kModelOnly, cap);

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto policy = std::shared_ptr<agenticdsl::IExecutionPolicy>(
      agenticdsl::PolicyFactory::create(agenticdsl::PolicyMode::Yolo));
  agenticdsl::CoordinatorBackend backend(registry, policy, /*gate=*/{}, bus, "sess-be4");
  const auto batch = agenticdsl::execute_tool_calls(
      registry, {agenticdsl::ToolCall{"c1", "demo/gated", R"({"path":"a"})"}},
      "sess-be4", bus.get(), {}, {}, {}, &backend);
  bus->wait_for_drain();
  REQUIRE(batch.outcomes[0].ok());
  REQUIRE(cap.calls == 1);
}

TEST_CASE("coordinator backend: approval-required tool without callback is denied by default",
          "[coordinator-backend][approval][default-deny]") {
  Captured cap;
  agenticdsl::ToolRegistry registry;

  const std::string name = "demo/needs_approval";
  auto meta = make_meta(name, agenticdsl::ToolExposure::kDirect);
  meta.approval.force_approval_always = true;   // 策略说「需要审批」
  registry.register_tool_function(
      name, meta,
      [&cap](const std::unordered_map<std::string, std::string>& args) {
        cap.calls++;
        cap.args = args;
        return nlohmann::json{{"ok", true}};
      });

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto policy = std::shared_ptr<agenticdsl::IExecutionPolicy>(
      agenticdsl::PolicyFactory::create(agenticdsl::PolicyMode::Yolo));

  SECTION("no gate and no host_callback => denied (not allowed)") {
    agenticdsl::CoordinatorBackend backend(registry, policy, /*gate=*/{}, bus, "sess-be4a");
    const auto batch = agenticdsl::execute_tool_calls(
        registry, {agenticdsl::ToolCall{"c1", name, R"({"path":"a"})"}},
        "sess-be4a", bus.get(), {}, {}, {}, &backend);
    bus->wait_for_drain();
    REQUIRE_FALSE(batch.outcomes[0].ok());
    REQUIRE(batch.outcomes[0].result.error_code == agenticdsl::ErrorCode::PermissionDenied);
    REQUIRE(cap.calls == 0);
  }

  SECTION("gate is used as fallback when host_callback is absent") {
    auto gate = [](const agenticdsl::ToolCall& call, const agenticdsl::ToolMetadata& meta) {
      return call.name == meta.name;   // 放行
    };
    agenticdsl::CoordinatorBackend backend(registry, policy, gate, bus, "sess-be5");
    const auto batch = agenticdsl::execute_tool_calls(
        registry, {agenticdsl::ToolCall{"c1", name, R"({"path":"a"})"}},
        "sess-be5", bus.get(), {}, {}, {}, &backend);
    bus->wait_for_drain();
    REQUIRE(batch.outcomes[0].ok());
    REQUIRE(cap.calls == 1);
  }

  SECTION("host_callback decides approval (preferred over gate)") {
    int gate_calls = 0;
    auto gate = [&gate_calls](const agenticdsl::ToolCall&, const agenticdsl::ToolMetadata&) {
      ++gate_calls;
      return true;
    };
    auto host = [](const agenticdsl::ApprovalRequest&, int) { return true; };
    agenticdsl::CoordinatorBackend backend(registry, policy, gate, bus, "sess-be6",
                                           /*caller_layer=*/"workflow", host);
    const auto batch = agenticdsl::execute_tool_calls(
        registry, {agenticdsl::ToolCall{"c1", name, R"({"path":"a"})"}},
        "sess-be6", bus.get(), {}, {}, {}, &backend);
    bus->wait_for_drain();
    REQUIRE(batch.outcomes[0].ok());
    REQUIRE(cap.calls == 1);
    REQUIRE(gate_calls == 0);
  }

  SECTION("host_callback refuses => denied") {
    auto host = [](const agenticdsl::ApprovalRequest&, int) { return false; };
    agenticdsl::CoordinatorBackend backend(registry, policy, {}, bus, "sess-be7",
                                           /*caller_layer=*/"workflow", host);
    const auto batch = agenticdsl::execute_tool_calls(
        registry, {agenticdsl::ToolCall{"c1", name, R"({"path":"a"})"}},
        "sess-be7", bus.get(), {}, {}, {}, &backend);
    bus->wait_for_drain();
    REQUIRE_FALSE(batch.outcomes[0].ok());
    REQUIRE(batch.outcomes[0].result.error_code == agenticdsl::ErrorCode::PermissionDenied);
    REQUIRE(cap.calls == 0);
  }
}

TEST_CASE("coordinator backend: approval preview carries real tool arguments",
          "[coordinator-backend][approval][preview]") {
  // issue #28 (ADR-AF-006-U2): host_callback 收到的 ApprovalRequest.preview 必须带真实参数
  // （此前只有 `name(N args)` 占位）。
  Captured cap;
  agenticdsl::ToolRegistry registry;
  const std::string name = "demo/needs_approval";
  auto meta = make_meta(name, agenticdsl::ToolExposure::kDirect);
  meta.approval.force_approval_always = true;
  registry.register_tool_function(
      name, meta,
      [&cap](const std::unordered_map<std::string, std::string>& args) {
        cap.calls++;
        cap.args = args;
        return nlohmann::json{{"ok", true}};
      });

  agenticdsl::ApprovalRequest seen;
  bool called = false;
  auto host = [&](const agenticdsl::ApprovalRequest& req, int) {
    called = true;
    seen = req;
    return true;
  };
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto policy = std::shared_ptr<agenticdsl::IExecutionPolicy>(
      agenticdsl::PolicyFactory::create(agenticdsl::PolicyMode::Yolo));
  agenticdsl::CoordinatorBackend backend(registry, policy, {}, bus, "sess-preview",
                                         /*caller_layer=*/"workflow", host);
  const auto batch = agenticdsl::execute_tool_calls(
      registry, {agenticdsl::ToolCall{"c1", name, R"({"path":"a.txt"})"}},
      "sess-preview", bus.get(), {}, {}, {}, &backend);
  bus->wait_for_drain();

  REQUIRE(batch.outcomes[0].ok());
  REQUIRE(called);
  REQUIRE(seen.preview.arguments_json == R"({"path":"a.txt"})");
  REQUIRE(seen.preview.command_line == name + R"( {"path":"a.txt"})");
}

// ADR-0091 §五 V9：3 个调用（1 成功 + 1 未知工具 + 1 非法参数）⇒ 3 条 `tool.execution.end` 全发，
// 且回填顺序 = 调用顺序。注入后端后这条才真正可判（非法参数现在由 Coordinator 的 schema 校验产生）。
//
// ⚠️ ADR-0091 §二.7.1（V5）：并行执行后**跨调用的事件发射顺序不再是契约** —— 只保证
// 「每条定论调用恰好 1 start + 1 end」且按 `args["tool_call_id"]` 可配对。故这里按 call id
// 归组 + 计数断言，**不再**断言 `ends[0]/[1]/[2]` 的工具名顺序（那会把发射顺序偷偷变回契约）。
TEST_CASE("coordinator backend: mixed batch keeps one end per call and pairs by call id",
          "[coordinator-backend][events][pi-34][v9]") {
  Captured cap;
  agenticdsl::ToolRegistry registry;
  add_tool(registry, "demo/needs_path", agenticdsl::ToolExposure::kDirect, cap);

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  // 记录 end 事件里的 (tool_call_id, 工具名) —— 配对键是 provider 给的 ToolCall.id
  std::vector<std::pair<std::string, std::string>> ends;
  bus->subscribe("tool.execution.start", [](const agenticdsl::BusEvent&) {});
  bus->subscribe("tool.execution.end", [&](const agenticdsl::BusEvent& e) {
    ends.emplace_back(e.payload.data.value("tool_call_id", std::string{}),
                      e.payload.data.value("tool", std::string{}));
  });

  auto policy = std::shared_ptr<agenticdsl::IExecutionPolicy>(
      agenticdsl::PolicyFactory::create(agenticdsl::PolicyMode::Yolo));
  agenticdsl::CoordinatorBackend backend(registry, policy, {}, bus, "sess-v9");

  const std::vector<agenticdsl::ToolCall> calls = {
      {"c1", "demo/needs_path", R"({"path":"a.txt"})"},   // 成功
      {"c2", "demo/nope", "{}"},                          // 未注册
      {"c3", "demo/needs_path", R"({"other":1})"},        // 缺必填（schema 拒绝）
  };
  const auto batch = agenticdsl::execute_tool_calls(registry, calls, "sess-v9", bus.get(),
                                                    {}, {}, {}, &backend);
  bus->wait_for_drain();

  REQUIRE(batch.outcomes.size() == 3);
  REQUIRE(batch.outcomes[0].ok());
  REQUIRE_FALSE(batch.outcomes[1].ok());   // 未知工具
  REQUIRE_FALSE(batch.outcomes[2].ok());   // 非法参数
  REQUIRE(batch.outcomes[2].result.error_code == agenticdsl::ErrorCode::InvalidParams);
  // 每条调用都有 end，且按 tool_call_id 可配对（**不断言**跨调用发射顺序）
  REQUIRE(ends.size() == 3);
  const auto ends_for = [&ends](const std::string& id) {
    std::vector<std::string> tools;
    for (const auto& [call_id, tool] : ends) {
      if (call_id == id) tools.push_back(tool);
    }
    return tools;
  };
  REQUIRE(ends_for("c1") == std::vector<std::string>{"demo/needs_path"});
  REQUIRE(ends_for("c2") == std::vector<std::string>{"demo/nope"});
  REQUIRE(ends_for("c3") == std::vector<std::string>{"demo/needs_path"});
  // 回填消息顺序 = 调用顺序（协议闭环）
  REQUIRE(batch.tool_messages.size() == 3);
  REQUIRE(batch.tool_messages[0].tool_call_id == "c1");
  REQUIRE(batch.tool_messages[1].tool_call_id == "c2");
  REQUIRE(batch.tool_messages[2].tool_call_id == "c3");
}
