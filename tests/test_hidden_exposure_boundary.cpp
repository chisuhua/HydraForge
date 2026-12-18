// tests/test_hidden_exposure_boundary.cpp
// 功能描述：`ToolExposure::kHidden` 的**执行面**事实守卫（ADR-0092 §Verification A2/A4）
//
// 为什么需要这个文件：ADR-0092 的 §后果 3 与 A2/A4 断言「`hidden` 不比 `direct` 更安全」——
// 它的执行闸口只有 harness 的**可选谓词** `is_model_hidden`，默认为空 = 不启用。
// 那是**当前实现的事実**，不是"应该如此"。若只写在 ADR 里，将来有人顺手启用该谓词，
// 事实就变了而没人发现 ⇒ 用两条断言把"当前如此"钉住；改动时这里会红，从而指向
// ADR-0092 的 A2/A4/C1 需要重写。
//
// ⚠️ 本文件**不**为 `hidden` 背书安全属性：它证明的恰恰是"hidden 不带审批属性"。
// 作者：HydraForge Pi 对齐 Phase 4.3（D4 前置取证）
// 最后修改日期：2026-12-07

#include "catch_amalgamated.hpp"

#include <memory>
#include <string>
#include <unordered_map>

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/tools/tool_call_executor.h"
#include "common/policy/policy_factory.h"
#include "common/tools/coordinator_backend.h"
#include "common/tools/registry.h"

using namespace agenticdsl;

namespace {

struct HiddenFixture {
  ToolRegistry registry;
  int handler_calls = 0;
  ToolMetadata meta{};

  HiddenFixture() {
    meta.name = "probe/hidden";
    meta.category = ToolCategory::Network;
    meta.min_layer = LayerProfile::Workflow;
    meta.exposure = ToolExposure::kHidden;
    // 非 force（Yolo 策略可跳过审批）：证明「hidden 被执行」与审批无关，只因没有审批要求。
    meta.approval = ApprovalPolicy{true, true, false, false};
    meta.input_schema = nlohmann::json{{"type", "object"}};
    registry.register_tool_function(
        meta.name, meta, [this](const std::unordered_map<std::string, std::string>&) {
          ++handler_calls;
          return nlohmann::json{{"ok", true}};
        });
  }
};

}  // namespace

TEST_CASE("kHidden is a visibility property, not an approval property (ADR-0092 A2/A4)",
          "[hidden][exposure][adr0092]") {
  // 用 Yolo 策略：最宽松的一档 ⇒ 若 hidden 真带审批属性，这里就该被拦。
  auto policy = std::shared_ptr<IExecutionPolicy>(PolicyFactory::create(PolicyMode::Yolo));

  SECTION("A2: 路径 1（CoordinatorBackend + 空 gate + 空 host_callback）放行 hidden 工具") {
    // 取证：`exposure` 不参与审批（ADR-0092 §D2 解耦后 coordinator_backend.cpp 不再读它），
    // 且该工具无审批底线（force=false）⇒ Yolo 策略 can_skip ⇒ 不需要任何审批回调。
    HiddenFixture fx;
    auto bus = std::make_shared<InMemoryBus>();
    CoordinatorBackend backend(fx.registry, policy, /*gate=*/{}, bus, "sess-hidden-1");
    const auto batch = execute_tool_calls(
        fx.registry, {ToolCall{"c1", fx.meta.name, "{}"}}, "sess-hidden-1", bus.get(),
        /*is_model_hidden=*/{}, /*approval_gate=*/{}, /*output_limit=*/{}, &backend);
    bus->wait_for_drain();
    // 当前事实：**被执行**。若将来改成拒绝，这里会红 ⇒ 回到 ADR-0092 重写 A2。
    CHECK(batch.outcomes[0].ok());
    CHECK(fx.handler_calls == 1);
  }

  SECTION("A4: 路径 2（无 backend + 空 is_model_hidden + 空 gate）同样执行 hidden 工具") {
    // 取证：`tool_call_executor.h:305-309` 的闸口是**可选谓词**，`:507-508` 默认 `{}`
    // ⇒ `is_model_hidden != nullptr` 为假 ⇒ `hidden=false` ⇒ 不进 `local_reject`。
    HiddenFixture fx;
    auto bus = std::make_shared<InMemoryBus>();
    const auto batch = execute_tool_calls(
        fx.registry, {ToolCall{"c2", fx.meta.name, "{}"}}, "sess-hidden-2", bus.get(),
        /*is_model_hidden=*/{}, /*approval_gate=*/{}, /*output_limit=*/{}, nullptr);
    bus->wait_for_drain();
    CHECK(batch.outcomes[0].ok());
    CHECK(fx.handler_calls == 1);
  }

  SECTION("对照：把 is_model_hidden 谓词**真的启用**后，路径 2 会拒绝 hidden 工具") {
    // 这条是对照面：证明"执行"不是隐藏工具的本质，而是**谓词未启用**的结果。
    HiddenFixture fx;
    auto bus = std::make_shared<InMemoryBus>();
    const auto batch = execute_tool_calls(
        fx.registry, {ToolCall{"c3", fx.meta.name, "{}"}}, "sess-hidden-3", bus.get(),
        [](const std::string& name) { return name == "probe/hidden"; },
        /*approval_gate=*/{}, /*output_limit=*/{}, nullptr);
    bus->wait_for_drain();
    CHECK_FALSE(batch.outcomes[0].ok());
    CHECK(fx.handler_calls == 0);  // 未执行
  }
}
