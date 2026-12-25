// tests/test_default_approval_surface.cpp
// 功能描述：ADR-0098（全局审批默认面收紧）——
//   AC-B1 默认无审批通道 ⇒ fail-closed（ReadOnly 未误伤）
//   AC-B2 结构化 outcome 归因 + typed 拒绝信封（canonical PermissionDenied）
//   AC-B3 唯一显式 opt-in API + 组合规则
//   AC-B4/V4 无逃生口静态守卫
#include "catch_amalgamated.hpp"

#include "agenticdsl/policy/approval_types.h"
#include "common/policy/approval_handler.h"
#include "common/policy/policy_factory.h"
#include "common/policy/subengine_contract.h"
#include "common/tools/registry.h"
#include "common/tools/tool_coordinator.h"
#include "core/engine.h"
#include "core/types/node.h"
#include "core/types/tool_denial.h"
#include "test_helpers/mock_bus.h"

#include <atomic>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace {

using namespace agenticdsl;

ToolMetadata make_meta(const std::string& name, ToolCategory cat) {
  ToolMetadata m;
  m.name = name;
  m.description = "default approval surface probe";
  m.domain = "test";
  m.category = cat;
  m.min_layer = LayerProfile::Workflow;
  m.exposure = ToolExposure::kDirect;
  // 默认 requires_approval_in_agent = true ⇒ 非 ReadOnly 工具需审批
  m.approval.requires_approval_in_agent = true;
  return m;
}

std::string graph(const std::string& nodes) {
  return "### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\nnodes:\n" +
         nodes + "\n# --- END AgenticDSL ---\n```\n";
}

std::string tool_graph(const std::string& tool) {
  return graph(
      "    - {id: start, type: start, next: [\"/main/tc\"]}\n"
      "    - {id: tc, type: tool_call, tool: \"" + tool + "\", arguments: {}, output_keys: [out]}\n");
}

// 注册一个需审批的工具（调用计数由 lambda 捕获）
void register_approval_tool(DSLEngine* engine,
                             const std::string& name,
                             std::atomic<int>& invoked) {
  engine->get_tool_registry().register_tool_function(
      name, make_meta(name, ToolCategory::Execute),
      [&invoked](const std::unordered_map<std::string, std::string>&) {
        invoked.fetch_add(1);
        return nlohmann::json{{"ok", true}};
      });
}

}  // namespace

// ============ AC-B1 / ADR-0098 D1 / V1：默认无审批通道 ⇒ fail-closed ============

TEST_CASE("ADR-0098 D1/V1: 默认无审批通道 ⇒ 需审批调用 fail-closed", "[adr-0098][approval][defaults]") {
  auto engine = DSLEngine::from_markdown(tool_graph("danger/tool"));
  REQUIRE(engine != nullptr);
  std::atomic<int> invoked{0};
  register_approval_tool(engine.get(), "danger/tool", invoked);

  auto result = engine->run(LayeredContext{});

  CHECK(result.success == false);
  REQUIRE(result.error_code.has_value());
  CHECK(*result.error_code == ErrorCode::PermissionDenied);
  CHECK(invoked.load() == 0);  // 未执行
}

TEST_CASE("ADR-0098 D1/V1: ReadOnly 工具未被误伤（默认面收紧只影响需审批路径）",
          "[adr-0098][approval][defaults]") {
  auto engine = DSLEngine::from_markdown(tool_graph("safe/read"));
  REQUIRE(engine != nullptr);
  std::atomic<int> invoked{0};
  engine->get_tool_registry().register_tool_function(
      "safe/read", make_meta("safe/read", ToolCategory::ReadOnly),
      [&invoked](const std::unordered_map<std::string, std::string>&) {
        invoked.fetch_add(1);
        return nlohmann::json{{"ok", true}};
      });

  auto result = engine->run(LayeredContext{});

  CHECK(result.success == true);
  CHECK(invoked.load() == 1);  // 放行（can_skip ⇒ Step2）
}

// ============ AC-B3 / ADR-0098 D3：唯一显式 opt-in ============

TEST_CASE("ADR-0098 D3: 唯一显式 opt-in API 生效", "[adr-0098][approval][defaults]") {
  auto engine = DSLEngine::from_markdown(tool_graph("danger/tool"));
  REQUIRE(engine != nullptr);
  std::atomic<int> invoked{0};
  register_approval_tool(engine.get(), "danger/tool", invoked);

  SECTION("注入 allow-all callback ⇒ 工具执行成功，callback 恰好调用 1 次") {
    std::atomic<int> asks{0};
    REQUIRE(engine->set_approval_callback([&asks](const ApprovalRequest&, int) {
      asks.fetch_add(1);
      return true;
    }));

    auto result = engine->run(LayeredContext{});
    CHECK(result.success == true);
    CHECK(asks.load() == 1);
    CHECK(invoked.load() == 1);
  }

  SECTION("注入 deny callback ⇒ 拒绝且工具未执行") {
    std::atomic<int> asks{0};
    REQUIRE(engine->set_approval_callback([&asks](const ApprovalRequest&, int) {
      asks.fetch_add(1);
      return false;
    }));

    auto result = engine->run(LayeredContext{});
    CHECK(result.success == false);
    REQUIRE(result.error_code.has_value());
    CHECK(*result.error_code == ErrorCode::PermissionDenied);
    CHECK(asks.load() == 1);
    CHECK(invoked.load() == 0);
  }

  SECTION("未注入 ⇒ 拒绝（AC-B1 的同一路径）") {
    auto result = engine->run(LayeredContext{});
    CHECK(result.success == false);
    CHECK(invoked.load() == 0);
  }
}

TEST_CASE("ADR-0098 D3: set_execution_policy 保留已注入的显式 callback",
          "[adr-0098][approval][defaults]") {
  auto engine = DSLEngine::from_markdown(tool_graph("danger/tool"));
  REQUIRE(engine != nullptr);
  std::atomic<int> invoked{0};
  register_approval_tool(engine.get(), "danger/tool", invoked);
  std::atomic<int> asks{0};

  REQUIRE(engine->set_approval_callback([&asks](const ApprovalRequest&, int) {
    asks.fetch_add(1);
    return true;
  }));

  // 规则 2：set_execution_policy 在已有显式 callback 时**保持**该 callback
  engine->set_execution_policy(PolicyMode::Agent);

  auto result = engine->run(LayeredContext{});
  CHECK(result.success == true);
  CHECK(asks.load() == 1);     // 仍走显式 callback
  CHECK(invoked.load() == 1);
}

TEST_CASE("ADR-0098 D3: 组合规则 —— 空 callback 重置 / 契约绑定引擎拒绝改状态",
          "[adr-0098][approval][defaults]") {
  auto engine = DSLEngine::from_markdown(tool_graph("danger/tool"));
  REQUIRE(engine != nullptr);
  std::atomic<int> invoked{0};
  register_approval_tool(engine.get(), "danger/tool", invoked);

  SECTION("注入空 callback ⇒ 重置为「无通道」") {
    std::atomic<int> asks{0};
    REQUIRE(engine->set_approval_callback([&asks](const ApprovalRequest&, int) {
      asks.fetch_add(1);
      return true;
    }));
    REQUIRE(engine->set_approval_callback(ApprovalCallback{}));  // 重置

    auto result = engine->run(LayeredContext{});
    CHECK(result.success == false);
    CHECK(asks.load() == 0);
    CHECK(invoked.load() == 0);
  }

  SECTION("契约绑定的引擎上注入 ⇒ 失败且不改状态") {
    SubEngineContract contract;
    contract.tool_face = ToolFaceMode::isolated;
    contract.approval_mode = SubEngineApprovalMode::deny_without_parent_policy;
    contract.audit_sink = std::make_shared<InMemoryAuditSink>();
    contract.origin.parent_tool = "loop/run";
    contract.origin.subengine_kind = "run";
    REQUIRE(engine->apply_subengine_contract(contract));

    std::atomic<int> asks{0};
    CHECK(engine->set_approval_callback([&asks](const ApprovalRequest&, int) {
          asks.fetch_add(1);
          return true;
        }) == false);  // 拒绝且不改状态
    CHECK(asks.load() == 0);
  }
}

// ============ AC-B2 / ADR-0098 D2：结构化 outcome + typed 信封 ============

TEST_CASE("ADR-0098 D2: outcome 四值与 DenialReason::denied_by_policy 为 additive",
          "[adr-0098][approval][outcome]") {
  CHECK(static_cast<int>(ApprovalOutcome::approved) == 0);
  CHECK(static_cast<int>(ApprovalOutcome::denied_by_policy) == 1);
  CHECK(static_cast<int>(ApprovalOutcome::no_transport) == 2);
  CHECK(static_cast<int>(ApprovalOutcome::denied_by_approval) == 3);

  // additive：既有枚举值不变，新值追加在末尾
  CHECK(static_cast<int>(DenialReason::not_registered) == 0);
  CHECK(static_cast<int>(DenialReason::audit_write_failed) == 8);
  CHECK(static_cast<int>(DenialReason::denied_by_policy) == 9);

  // 错误码单点映射：策略拒绝 ⇒ PermissionDenied
  CHECK(map_denial_to_error_code(DenialReason::denied_by_policy) == ErrorCode::PermissionDenied);
  CHECK(denial_reason_to_string(DenialReason::denied_by_policy) == "denied_by_policy");
}

TEST_CASE("ADR-0098 D2: ApprovalHandler 四步判定映射为结构化 outcome",
          "[adr-0098][approval][outcome]") {
  std::shared_ptr<IExecutionPolicy> policy(PolicyFactory::create(PolicyMode::Agent).release());
  ToolMetadata meta = make_meta("probe/tool", ToolCategory::Execute);
  ToolCallContext ctx;

  SECTION("无 callback ⇒ no_transport（不是 denied_by_approval）") {
    ApprovalHandler h(policy, /*callback=*/ApprovalCallback{}, /*default_timeout_ms=*/0);
    CHECK(h.process_request(meta, ctx, ToolPreview{}) == ApprovalOutcome::no_transport);
  }

  SECTION("callback 返回 false ⇒ denied_by_approval") {
    ApprovalHandler h(policy, [](const ApprovalRequest&, int) { return false; }, 0);
    CHECK(h.process_request(meta, ctx, ToolPreview{}) == ApprovalOutcome::denied_by_approval);
  }

  SECTION("callback 返回 true ⇒ approved") {
    ApprovalHandler h(policy, [](const ApprovalRequest&, int) { return true; }, 0);
    CHECK(h.process_request(meta, ctx, ToolPreview{}) == ApprovalOutcome::approved);
  }

  SECTION("ReadOnly ⇒ approved（Step2 can_skip，callback 不被调用）") {
    std::atomic<int> asks{0};
    ApprovalHandler h(policy, [&asks](const ApprovalRequest&, int) {
      asks.fetch_add(1);
      return false;
    }, 0);
    CHECK(h.process_request(make_meta("probe/ro", ToolCategory::ReadOnly), ctx, ToolPreview{}) ==
          ApprovalOutcome::approved);
    CHECK(asks.load() == 0);
  }

  SECTION("Plan 模式（should_execute=false）⇒ denied_by_policy") {
    std::shared_ptr<IExecutionPolicy> plan(PolicyFactory::create(PolicyMode::Plan).release());
    ApprovalHandler h(plan, [](const ApprovalRequest&, int) { return true; }, 0);
    CHECK(h.process_request(meta, ctx, ToolPreview{}) == ApprovalOutcome::denied_by_policy);
  }
}

TEST_CASE("ADR-0098 D2: 宿主路径拒绝产出 canonical PermissionDenied（typed 信封）",
          "[adr-0098][approval][outcome]") {
  auto engine = DSLEngine::from_markdown(tool_graph("danger/tool"));
  REQUIRE(engine != nullptr);
  std::atomic<int> invoked{0};
  register_approval_tool(engine.get(), "danger/tool", invoked);

  auto result = engine->run(LayeredContext{});

  CHECK(result.success == false);
  REQUIRE(result.error_code.has_value());
  CHECK(*result.error_code == ErrorCode::PermissionDenied);
  // 拒绝不是可重试故障（ADR-0098 D2：is_retryable 由 nullopt 翻为不可重试）
  CHECK(result.is_retryable() == false);
  CHECK(invoked.load() == 0);
}

// AC-B2 ② 另一投影点：ToolCoordinator 路径（`ToolResult.meta.error_code` + 事件侧），
// **不与**引擎层 `ExecutionResult.error_code` 混写。
TEST_CASE("ADR-0098 D2: ToolCoordinator 投影点拒绝 ⇒ ToolResult.meta.error_code == PermissionDenied",
          "[adr-0098][approval][outcome]") {
  auto engine = DSLEngine::from_markdown(tool_graph("probe/coord-deny"));
  REQUIRE(engine != nullptr);
  std::atomic<int> invoked{0};
  register_approval_tool(engine.get(), "probe/coord-deny", invoked);

  auto bus = std::make_shared<test::MockBus>();
  std::shared_ptr<IExecutionPolicy> policy(
      PolicyFactory::create(PolicyMode::Agent).release());
  auto coordinator = std::make_unique<ToolCoordinator>(
      engine->get_tool_registry(), policy,
      [](const ApprovalRequest&, int) { return false; },  // 显式 deny
      bus);

  ToolCallContext ctx;
  ctx.caller_layer = "workflow";
  auto result = coordinator->execute(make_meta("probe/coord-deny", ToolCategory::Execute), ctx, {});

  CHECK_FALSE(result.ok);
  REQUIRE(result.error_code.has_value());
  CHECK(*result.error_code == ErrorCode::PermissionDenied);
  CHECK(result.meta.value("error_code", std::string{}) == "PermissionDenied");
  CHECK(invoked.load() == 0);

  // 事件侧同一投影点（wire code 来自 ToolResult::error 单点）
  const auto* ev = bus->last("tool.audit.denied");
  REQUIRE(ev != nullptr);
  CHECK(ev->payload.ok == false);
  REQUIRE(ev->payload.error_code.has_value());
  CHECK(*ev->payload.error_code == ErrorCode::PermissionDenied);
  CHECK(ev->payload.meta.value("error_code", std::string{}) == "PermissionDenied");
}

// ============ AC-B1 / ADR-0098 V1：完整路径矩阵（构造器与 set_execution_policy 各跑一遍） ============

namespace {

ToolMetadata meta_with(const std::string& name, ToolCategory cat, bool requires_in_agent,
                       bool force_always) {
  ToolMetadata m = make_meta(name, cat);
  m.approval.requires_approval_in_agent = requires_in_agent;
  m.approval.force_approval_always = force_always;
  return m;
}

struct MatrixFixture {
  std::unique_ptr<DSLEngine> engine;
  std::atomic<int> invoked{0};
  std::atomic<int> asks{0};

  MatrixFixture(bool via_set_policy, const ToolMetadata& meta) {
    engine = DSLEngine::from_markdown(tool_graph(meta.name));
    if (via_set_policy) engine->set_execution_policy(PolicyMode::Agent);
    engine->get_tool_registry().register_tool_function(
        meta.name, meta,
        [this](const std::unordered_map<std::string, std::string>&) {
          invoked.fetch_add(1);
          return nlohmann::json{{"ok", true}};
        });
  }

  void install(bool allow) {
    engine->set_approval_callback([this, allow](const ApprovalRequest&, int) {
      asks.fetch_add(1);
      return allow;
    });
  }
};

}  // namespace

TEST_CASE("ADR-0098 V1: 完整路径矩阵（构造器 / set_execution_policy(Agent) 各跑一遍）",
          "[adr-0098][approval][matrix]") {
  for (bool via_policy : {false, true}) {
    DYNAMIC_SECTION("entry=" << (via_policy ? "set_execution_policy(Agent)" : "constructor")) {
      SECTION("① 普通 ReadOnly 放行且 callback 0 次") {
        MatrixFixture f(via_policy, meta_with("probe/ro", ToolCategory::ReadOnly, true, false));
        CHECK(f.engine->run(LayeredContext{}).success);
        CHECK(f.invoked.load() == 1);
        CHECK(f.asks.load() == 0);
      }
      SECTION("② forced ReadOnly 拒绝且 invoked == 0") {
        MatrixFixture f(via_policy,
                        meta_with("probe/ro-force", ToolCategory::ReadOnly, true, true));
        CHECK_FALSE(f.engine->run(LayeredContext{}).success);
        CHECK(f.invoked.load() == 0);
      }
      SECTION("③ 非 ReadOnly 免批放行") {
        MatrixFixture f(via_policy,
                        meta_with("probe/exempt", ToolCategory::Execute, false, false));
        CHECK(f.engine->run(LayeredContext{}).success);
        CHECK(f.invoked.load() == 1);
      }
      SECTION("④ 需审批工具拒绝且 invoked == 0") {
        MatrixFixture f(via_policy, meta_with("probe/needs", ToolCategory::Execute, true, false));
        CHECK_FALSE(f.engine->run(LayeredContext{}).success);
        CHECK(f.invoked.load() == 0);
      }
      SECTION("⑤ 显式 allow / deny 各一次且 callback 恰好 1 次") {
        MatrixFixture allow_f(via_policy,
                              meta_with("probe/allow", ToolCategory::Execute, true, false));
        allow_f.install(true);
        CHECK(allow_f.engine->run(LayeredContext{}).success);
        CHECK(allow_f.asks.load() == 1);
        CHECK(allow_f.invoked.load() == 1);

        MatrixFixture deny_f(via_policy,
                             meta_with("probe/deny", ToolCategory::Execute, true, false));
        deny_f.install(false);
        CHECK_FALSE(deny_f.engine->run(LayeredContext{}).success);
        CHECK(deny_f.asks.load() == 1);
        CHECK(deny_f.invoked.load() == 0);
      }
    }
  }
}

// ============ AC-B1 ⑥：四条对照路径行为不变 ============

TEST_CASE("ADR-0098 V1 ⑥: Plan / Yolo / ToolCoordinator / 子引擎契约对照路径行为不变",
          "[adr-0098][approval][matrix]") {
  SECTION("Plan：should_execute=false ⇒ 拒绝（策略语义不变）") {
    auto engine = DSLEngine::from_markdown(tool_graph("probe/plan"));
    REQUIRE(engine != nullptr);
    std::atomic<int> invoked{0};
    engine->get_tool_registry().register_tool_function(
        "probe/plan", meta_with("probe/plan", ToolCategory::ReadOnly, true, false),
        [&invoked](const std::unordered_map<std::string, std::string>&) {
          invoked.fetch_add(1);
          return nlohmann::json{{"ok", true}};
        });
    engine->set_execution_policy(PolicyMode::Plan);
    auto r = engine->run(LayeredContext{});
    CHECK_FALSE(r.success);
    CHECK(invoked.load() == 0);
    REQUIRE(r.error_code.has_value());
    CHECK(*r.error_code == ErrorCode::PermissionDenied);
  }

  SECTION("Yolo：非 force 工具放行（can_skip）") {
    auto engine = DSLEngine::from_markdown(tool_graph("probe/yolo"));
    REQUIRE(engine != nullptr);
    std::atomic<int> invoked{0};
    engine->get_tool_registry().register_tool_function(
        "probe/yolo", meta_with("probe/yolo", ToolCategory::Execute, true, false),
        [&invoked](const std::unordered_map<std::string, std::string>&) {
          invoked.fetch_add(1);
          return nlohmann::json{{"ok", true}};
        });
    engine->set_execution_policy(PolicyMode::Yolo);
    CHECK(engine->run(LayeredContext{}).success);
    CHECK(invoked.load() == 1);
  }

  SECTION("Yolo + force_approval_always：拒绝（无通道，force floor 不变）") {
    auto engine = DSLEngine::from_markdown(tool_graph("probe/yolo-force"));
    REQUIRE(engine != nullptr);
    std::atomic<int> invoked{0};
    engine->get_tool_registry().register_tool_function(
        "probe/yolo-force", meta_with("probe/yolo-force", ToolCategory::Execute, true, true),
        [&invoked](const std::unordered_map<std::string, std::string>&) {
          invoked.fetch_add(1);
          return nlohmann::json{{"ok", true}};
        });
    engine->set_execution_policy(PolicyMode::Yolo);
    CHECK_FALSE(engine->run(LayeredContext{}).success);
    CHECK(invoked.load() == 0);
  }

  SECTION("ToolCoordinator 路径：coordinator 自有 callback 决定（不受宿主默认面影响）") {
    auto engine = DSLEngine::from_markdown(tool_graph("probe/coord"));
    REQUIRE(engine != nullptr);
    std::atomic<int> invoked{0};
    engine->get_tool_registry().register_tool_function(
        "probe/coord", meta_with("probe/coord", ToolCategory::Execute, true, false),
        [&invoked](const std::unordered_map<std::string, std::string>&) {
          invoked.fetch_add(1);
          return nlohmann::json{{"ok", true}};
        });
    std::shared_ptr<IExecutionPolicy> policy(
        PolicyFactory::create(PolicyMode::Agent).release());
    auto coordinator = std::make_unique<ToolCoordinator>(
        engine->get_tool_registry(), policy,
        [](const ApprovalRequest&, int) { return true; });
    engine->set_tool_coordinator(std::move(coordinator));

    CHECK(engine->run(LayeredContext{}).success);
    CHECK(invoked.load() == 1);
  }

  SECTION("子引擎契约路径：契约自带 transport 决定（宿主 setter 不得改动）") {
    auto engine = DSLEngine::from_markdown(tool_graph("probe/sub"));
    REQUIRE(engine != nullptr);
    std::atomic<int> invoked{0};
    engine->get_tool_registry().register_tool_function(
        "probe/sub", meta_with("probe/sub", ToolCategory::Execute, true, false),
        [&invoked](const std::unordered_map<std::string, std::string>&) {
          invoked.fetch_add(1);
          return nlohmann::json{{"ok", true}};
        });
    SubEngineContract contract;
    contract.tool_face = ToolFaceMode::isolated;
    contract.approval_mode = SubEngineApprovalMode::deny_without_parent_policy;
    contract.audit_sink = std::make_shared<InMemoryAuditSink>();
    contract.origin.parent_tool = "loop/run";
    contract.origin.subengine_kind = "run";
    REQUIRE(engine->apply_subengine_contract(contract));
    CHECK_FALSE(engine->run(LayeredContext{}).success);
    CHECK(invoked.load() == 0);
  }
}

// ============ AC-B3 / ADR-0098 D3：在途 run() 与重复注入 ============

TEST_CASE("ADR-0098 D3: 在途 run() 期间注入 ⇒ 失败且状态不改", "[adr-0098][approval][defaults]") {
  // 第一个节点（ReadOnly 工具，免审批）在 run 途中尝试注入/改策略；
  // 第二个节点（需审批）用于确认回调未被装上。
  auto engine = DSLEngine::from_markdown(graph(
      "    - {id: start, type: start, next: [\"/main/probe\"]}\n"
      "    - {id: probe, type: tool_call, tool: \"probe/ro\", arguments: {}, output_keys: [o1]"
      ", next: [\"/main/danger\"]}\n"
      "    - {id: danger, type: tool_call, tool: \"danger/tool\", arguments: {}, "
      "output_keys: [o2]}\n"));
  REQUIRE(engine != nullptr);
  std::atomic<int> ro_invoked{0};
  std::atomic<int> danger_invoked{0};
  std::atomic<int> setter_ok{1};
  std::atomic<int> policy_threw{0};

  auto* raw_engine = engine.get();
  engine->get_tool_registry().register_tool_function(
      "probe/ro", meta_with("probe/ro", ToolCategory::ReadOnly, true, false),
      [&](const std::unordered_map<std::string, std::string>&) {
        ro_invoked.fetch_add(1);
        // 在途 run() 期间：宿主 setter 必须失败且不改状态
        const bool ok = raw_engine->set_approval_callback(
            [](const ApprovalRequest&, int) { return true; });
        setter_ok.store(ok ? 1 : 0);
        // 在途 run() 期间：set_execution_policy 抛 logic_error（fail-loud）
        try {
          raw_engine->set_execution_policy(PolicyMode::Yolo);
        } catch (const std::logic_error&) {
          policy_threw.store(1);
        }
        return nlohmann::json{{"ok", true}};
      });
  engine->get_tool_registry().register_tool_function(
      "danger/tool", meta_with("danger/tool", ToolCategory::Execute, true, false),
      [&danger_invoked](const std::unordered_map<std::string, std::string>&) {
        danger_invoked.fetch_add(1);
        return nlohmann::json{{"ok", true}};
      });

  auto result = engine->run(LayeredContext{});
  CHECK(ro_invoked.load() == 1);
  CHECK(setter_ok.load() == 0);        // 注入被拒
  CHECK(policy_threw.load() == 1);     // 策略变更 fail-loud
  CHECK(danger_invoked.load() == 0);   // 回调未被装上（仍无通道）
  CHECK_FALSE(result.success);
}

TEST_CASE("ADR-0098 D3: 重复注入 = 覆盖（后注入者生效）", "[adr-0098][approval][defaults]") {
  auto engine = DSLEngine::from_markdown(tool_graph("danger/tool"));
  REQUIRE(engine != nullptr);
  std::atomic<int> invoked{0};
  register_approval_tool(engine.get(), "danger/tool", invoked);
  std::atomic<int> first_calls{0};
  std::atomic<int> second_calls{0};

  REQUIRE(engine->set_approval_callback([&first_calls](const ApprovalRequest&, int) {
    first_calls.fetch_add(1);
    return true;
  }));
  REQUIRE(engine->set_approval_callback([&second_calls](const ApprovalRequest&, int) {
    second_calls.fetch_add(1);
    return false;
  }));

  CHECK_FALSE(engine->run(LayeredContext{}).success);
  CHECK(first_calls.load() == 0);   // 被覆盖，不再调用
  CHECK(second_calls.load() == 1);
  CHECK(invoked.load() == 0);
}

// ============ AC-B4 / ADR-0098 V4：静态守卫 ============

TEST_CASE("ADR-0098 V4: 静态守卫脚本判定非测试面无自动批准入口", "[adr-0098][approval][guard]") {
  const std::string script =
      std::string(HYDRAFORGE_SOURCE_DIR) + "/scripts/check-no-auto-approve.sh";
  const int rc = std::system(("bash \"" + script + "\"").c_str());
  CHECK(rc == 0);
}
