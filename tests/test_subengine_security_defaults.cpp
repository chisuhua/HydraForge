// tests/test_subengine_security_defaults.cpp
// 功能描述：ADR-0097 V4/V5/V6（AC-E3-4 / AC-E3-7 / AC-E3-8）——
//   子引擎默认安全 / 无逃生口 / 审计写失败 fail-closed / 回滚边界 / 静态守卫。
#include "catch_amalgamated.hpp"

#include "common/policy/approval_handler.h"
#include "common/policy/fail_closed_readonly_policy.h"
#include "common/policy/subengine_contract.h"
#include "common/tools/registry.h"
#include "core/engine.h"
#include "core/types/node.h"
#include "core/types/tool_denial.h"
#include "executor/node_executor.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unordered_map>

namespace {

using namespace agenticdsl;

class FailingSink : public IAuditSink {
 public:
  int attempts = 0;
  bool record(const SubEngineAuditRecord&) override {
    ++attempts;
    return false;
  }
};

ToolMetadata make_meta(const std::string& name, ToolCategory cat) {
  ToolMetadata m;
  m.name = name;
  m.description = "subengine security probe";
  m.domain = "test";
  m.category = cat;
  m.min_layer = LayerProfile::Workflow;
  m.exposure = ToolExposure::kDirect;
  return m;
}

std::string graph(const std::string& nodes) {
  return "### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\nnodes:\n" +
         nodes + "\n# --- END AgenticDSL ---\n```\n";
}

std::string dangerous_graph() {
  return graph(
      "    - {id: start, type: start, next: [\"/main/tc\"]}\n"
      "    - {id: tc, type: tool_call, tool: \"danger/tool\", arguments: {}, output_keys: [out]}\n");
}

// 统计目录树里匹配子串的行数（源码静态守卫）
int count_lines_containing(const std::filesystem::path& root, const std::string& needle) {
  int hits = 0;
  if (!std::filesystem::exists(root)) return 0;
  for (auto it = std::filesystem::recursive_directory_iterator(root);
       it != std::filesystem::recursive_directory_iterator(); ++it) {
    if (!it->is_regular_file()) continue;
    const auto ext = it->path().extension().string();
    if (ext != ".h" && ext != ".hpp" && ext != ".cpp" && ext != ".cc" && ext != ".md") continue;
    std::ifstream f(it->path());
    std::string line;
    while (std::getline(f, line)) {
      if (line.find(needle) != std::string::npos) ++hits;
    }
  }
  return hits;
}

}  // namespace

TEST_CASE("ADR-0097 V4: subengine contract seam disables inherited auto-approve",
          "[adr-0097][subengine][defaults]") {
  SECTION("without contract: global DSLEngine default is fail-closed (ADR-0098 D1)") {
    auto engine = DSLEngine::from_markdown(dangerous_graph());
    REQUIRE(engine != nullptr);
    std::atomic<int> invoked{0};
    engine->get_tool_registry().register_tool_function(
        "danger/tool", make_meta("danger/tool", ToolCategory::Execute),
        [&invoked](const std::unordered_map<std::string, std::string>&) {
          invoked.fetch_add(1);
          return nlohmann::json{{"ok", true}};
        });
    auto result = engine->run(LayeredContext{});
    // ADR-0098 D1：默认面**无审批通道** ⇒ 需审批调用 fail-closed（工具未执行）。
    // （D6：原「默认自动批准仍可用」的断言由本条新安全断言替换。）
    CHECK(result.success == false);
    CHECK(invoked.load() == 0);
    REQUIRE(result.error_code.has_value());
    CHECK(*result.error_code == ErrorCode::PermissionDenied);
  }

  SECTION("after contract injection: dangerous call without transport is denied (not auto-approved)") {
    auto engine = DSLEngine::from_markdown(dangerous_graph());
    REQUIRE(engine != nullptr);
    std::atomic<int> invoked{0};
    engine->get_tool_registry().register_tool_function(
        "danger/tool", make_meta("danger/tool", ToolCategory::Execute),
        [&invoked](const std::unordered_map<std::string, std::string>&) {
          invoked.fetch_add(1);
          return nlohmann::json{{"ok", true}};
        });

    auto sink = std::make_shared<InMemoryAuditSink>();
    SubEngineContract contract;
    contract.tool_face = ToolFaceMode::isolated;
    contract.approval_mode = SubEngineApprovalMode::deny_without_parent_policy;
    contract.audit_sink = sink;
    contract.origin.parent_tool = "loop/run";
    contract.origin.subengine_kind = "run";
    REQUIRE(engine->apply_subengine_contract(contract));

    auto result = engine->run(LayeredContext{});
    CHECK_FALSE(result.success);
    CHECK(invoked.load() == 0);
    REQUIRE(result.error_code.has_value());
    CHECK(*result.error_code == ErrorCode::PermissionDenied);
    REQUIRE(sink->count() >= 1);
    const auto recs = sink->records();
    CHECK(recs.back().policy_result == "no_transport");
    CHECK(recs.back().caller_source == "loop/run:run");
  }

  SECTION("missing audit sink: contract injection rejected (no engine creation)") {
    auto engine = DSLEngine::from_markdown(dangerous_graph());
    REQUIRE(engine != nullptr);
    SubEngineContract contract;
    contract.tool_face = ToolFaceMode::isolated;
    contract.audit_sink = nullptr;
    CHECK_FALSE(engine->apply_subengine_contract(contract));
    std::string reason;
    CHECK_FALSE(validate_subengine_contract(contract, &reason));
    CHECK(reason == "missing_audit_sink");
  }

  SECTION("restricted/inherit tool face accepted at injection but denied deterministically at call") {
    auto engine = DSLEngine::from_markdown(dangerous_graph());
    REQUIRE(engine != nullptr);
    engine->get_tool_registry().register_tool_function(
        "danger/tool", make_meta("danger/tool", ToolCategory::ReadOnly),
        [](const std::unordered_map<std::string, std::string>&) {
          return nlohmann::json{{"ok", true}};
        });
    auto sink = std::make_shared<InMemoryAuditSink>();
    SubEngineContract contract;
    contract.tool_face = ToolFaceMode::inherit;
    contract.audit_sink = sink;
    contract.origin.parent_tool = "loop/run";
    contract.origin.subengine_kind = "run";
    REQUIRE(engine->apply_subengine_contract(contract));
    auto result = engine->run(LayeredContext{});
    CHECK_FALSE(result.success);
    REQUIRE(result.error_code.has_value());
    CHECK(*result.error_code == ErrorCode::InvalidParams);
    REQUIRE(sink->count() >= 1);
    CHECK(sink->records().back().policy_result == "tool_face_not_enabled");
  }
}

TEST_CASE("ADR-0097 V4/V6: audit sink write failure fail-closed (no execution)",
          "[adr-0097][subengine][defaults][audit]") {
  ToolRegistry registry;
  const std::string name = "danger/tool";
  int invoked = 0;
  registry.register_tool_function(
      name, make_meta(name, ToolCategory::ReadOnly),
      [&invoked](const std::unordered_map<std::string, std::string>&) {
        ++invoked;
        return nlohmann::json{{"ok", true}};
      });

  auto sink = std::make_shared<FailingSink>();
  auto ctx = std::make_shared<SubEngineRuntimeContext>();
  ctx->tool_face = ToolFaceMode::isolated;
  ctx->approval_mode = SubEngineApprovalMode::deny_without_parent_policy;
  ctx->origin.parent_tool = "loop/run";
  ctx->origin.subengine_kind = "run";
  ctx->origin.run_scope_id = "trace-fail";
  ctx->audit_sink = sink;
  ctx->has_policy = false;
  ctx->has_transport = false;

  auto policy = std::make_shared<FailClosedReadonlyPolicy>();
  auto handler = std::make_unique<ApprovalHandler>(policy, ApprovalCallback{}, 1000);
  NodeExecutor exec(registry, nullptr);
  exec.set_approval_handler(handler.get());
  exec.set_subengine_context(ctx);

  bool caught = false;
  try {
    exec.dispatch_to_tool_for_test(name, "/main/fail", {});
  } catch (const ToolCallDeniedError& e) {
    caught = true;
    CHECK(e.reason() == DenialReason::audit_write_failed);
    CHECK(agenticdsl::detail::error_code_to_string(map_denial_to_error_code(e.reason())) == "PermissionDenied");
  }
  CHECK(caught);
  CHECK(sink->attempts == 1);
  CHECK(invoked == 0);  // sink 写失败 ⇒ 工具不得执行
}

TEST_CASE("ADR-0097 V4/V6: static guards (no escape hatch / no new auto-approve)",
          "[adr-0097][subengine][defaults][static]") {
  const std::filesystem::path root = HYDRAFORGE_SOURCE_DIR;
  // ① 仓内不存在 uncensored 逃生口
  CHECK(count_lines_containing(root / "src", "uncensored") == 0);
  CHECK(count_lines_containing(root / "pdk", "uncensored") == 0);
  CHECK(count_lines_containing(root / "include", "uncensored") == 0);

  // ② ADR-0098 D1/V4：非测试面审批测试夹具**调用点** = 0（定义处 src/common/policy/approval_callbacks.* 不计调用）
  CHECK(count_lines_containing(root / "src", "make_test_auto_callback(true)") == 0);
  CHECK(count_lines_containing(root / "pdk", "make_test_auto_callback(true)") == 0);
  CHECK(count_lines_containing(root / "include", "make_test_auto_callback(true)") == 0);
}
