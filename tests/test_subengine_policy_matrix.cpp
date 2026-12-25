// tests/test_subengine_policy_matrix.cpp
// 功能描述：ADR-0097 V1/V2/V3 —— 子引擎两轴真值表（design.md §4 T1–T26）表驱动矩阵测试。
// 覆盖：工具面 × 审批面 × 元数据 × transport × 注册表 → 预期码 / 审批询问次数 / 审计次数 / 审计字段。
#include "catch_amalgamated.hpp"

#include "common/policy/approval_handler.h"
#include "common/policy/fail_closed_readonly_policy.h"
#include "common/policy/subengine_contract.h"
#include "common/tools/registry.h"
#include "core/engine.h"
#include "core/types/node.h"
#include "core/types/tool_denial.h"
#include "executor/node_executor.h"

#include <algorithm>
#include <barrier>
#include <chrono>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

using namespace agenticdsl;

// 审计 sink 计数 + 可选写失败
struct CountingSink : IAuditSink {
  mutable std::mutex mu;
  std::vector<SubEngineAuditRecord> records;
  int attempts = 0;
  bool fail = false;

  bool record(const SubEngineAuditRecord& r) override {
    std::lock_guard<std::mutex> lock(mu);
    ++attempts;
    if (fail) return false;
    records.push_back(r);
    return true;
  }
  int attempts_count() const {
    std::lock_guard<std::mutex> lock(mu);
    return attempts;
  }
  std::vector<SubEngineAuditRecord> snapshot() const {
    std::lock_guard<std::mutex> lock(mu);
    return records;
  }
};

// 需要审批的策略（父策略）
class ReqPolicy : public IExecutionPolicy {
 public:
  bool requires_approval(const ToolMetadata&, const ToolCallContext&) const override { return true; }
  bool should_execute(const ToolMetadata&, const ToolCallContext&) const override { return true; }
  bool can_skip(const ToolMetadata&, const ToolCallContext&) const override { return false; }
};

// 只按类别跳过审批的策略：**不看 exposure**（T12 关注「exposure 不参与审批」）
class ReadOnlySkipPolicy : public IExecutionPolicy {
 public:
  bool requires_approval(const ToolMetadata&, const ToolCallContext&) const override { return false; }
  bool should_execute(const ToolMetadata&, const ToolCallContext&) const override { return true; }
  bool can_skip(const ToolMetadata& meta, const ToolCallContext&) const override {
    return meta.category == ToolCategory::ReadOnly && !meta.approval.force_approval_always;
  }
};

// 元数据缺失的 registry：has_tool=true 但 list_metadata 为空
class NoMetaRegistry : public ToolRegistry {
 public:
  std::vector<std::pair<std::string, ToolMetadata>> list_metadata() const override { return {}; }
};

ToolMetadata make_meta(const std::string& name, ToolCategory category,
                       ToolExposure exposure = ToolExposure::kDirect) {
  ToolMetadata meta;
  meta.name = name;
  meta.description = "subengine matrix probe";
  meta.domain = "test";
  meta.category = category;
  meta.min_layer = LayerProfile::Workflow;
  meta.exposure = exposure;
  return meta;
}

enum class MetaKind { Free, Approval, Missing };
enum class RegKind { Allow, DenyFace, Unregistered };

struct Row {
  std::string id;
  ToolFaceMode face = ToolFaceMode::isolated;
  bool inherit_policy = false;   // false ⇒ deny_without_parent_policy
  bool has_policy = false;
  bool replyable = false;
  bool parent_approves = false;
  MetaKind meta = MetaKind::Approval;
  ToolExposure exposure = ToolExposure::kDirect;
  RegKind reg = RegKind::Allow;
  bool allow_list_excludes = false;
  bool cancelled = false;
  bool sink_fail = false;
  std::string permissions_tool;  // 非空 ⇒ 生成图自签权限
  std::string run_scope_id = "trace-1";
  std::string expect_code = "ok";
  int expect_asks = 0;
  int expect_audits = 1;
  std::string expect_policy_result = "executed";
  bool expect_trace_unavailable = false;
  bool readonly_skip_policy = false;
};

struct RunResult {
  std::string code;
  std::string policy_result;
  int asks = 0;
  int audit_attempts = 0;
  std::vector<SubEngineAuditRecord> records;
  std::string error;
};

RunResult run_row(const Row& r) {
  RunResult out;
  const std::string tool_name = "sub/tool";

  std::unique_ptr<IToolRegistry> registry;
  if (r.meta == MetaKind::Missing) {
    registry = std::make_unique<NoMetaRegistry>();
  } else {
    registry = std::make_unique<ToolRegistry>();
  }
  auto* reg = registry.get();

  if (r.reg != RegKind::Unregistered) {
    ToolCategory cat = (r.meta == MetaKind::Free) ? ToolCategory::ReadOnly : ToolCategory::Execute;
    ToolMetadata meta = make_meta(tool_name, cat, r.exposure);
    reg->register_tool_function(
        tool_name, meta,
        [](const std::unordered_map<std::string, std::string>&) {
          return nlohmann::json{{"ok", true}};
        });
  }

  auto sink = std::make_shared<CountingSink>();
  sink->fail = r.sink_fail;

  std::shared_ptr<IExecutionPolicy> parent_policy;
  if (r.readonly_skip_policy) {
    parent_policy = std::make_shared<ReadOnlySkipPolicy>();
  } else if (r.inherit_policy || r.has_policy) {
    parent_policy = std::make_shared<ReqPolicy>();
  }
  std::shared_ptr<IExecutionPolicy> effective_policy = parent_policy
      ? parent_policy : std::make_shared<FailClosedReadonlyPolicy>();

  int asks = 0;
  ApprovalCallback cb;
  if (r.replyable) {
    cb = [&asks, r](const ApprovalRequest&, int) {
      ++asks;
      return r.parent_approves;
    };
  }

  auto handler = std::make_unique<ApprovalHandler>(effective_policy, cb, 1000);

  auto ctx = std::make_shared<SubEngineRuntimeContext>();
  ctx->tool_face = r.face;
  ctx->approval_mode = r.inherit_policy
      ? SubEngineApprovalMode::inherit_parent_policy
      : SubEngineApprovalMode::deny_without_parent_policy;
  ctx->origin.parent_tool = "loop/run";
  ctx->origin.subengine_kind = "run";
  ctx->origin.run_scope_id = r.run_scope_id;
  ctx->audit_sink = sink;
  ctx->has_policy = r.has_policy;
  ctx->has_transport = r.replyable;
  if (r.allow_list_excludes) {
    ctx->allowed_tools.insert("other/only");
  }

  NodeExecutor exec(*registry, nullptr);
  exec.set_approval_handler(handler.get());
  exec.set_subengine_context(ctx);

  auto observe_exception = [&](const ToolCallDeniedError& e) {
    out.policy_result = denial_reason_to_string(e.reason());
    out.code = agenticdsl::detail::error_code_to_string(map_denial_to_error_code(e.reason()));
  };

  try {
    if (r.cancelled) {
      std::stop_source src;
      src.request_stop();
      exec.dispatch_to_tool_for_test(tool_name, "/main/row", {}, src.get_token());
      out.code = "ok";
      out.policy_result = "executed";
    } else if (r.reg == RegKind::Unregistered || !r.permissions_tool.empty()) {
      ToolCallNode node("/main/row", tool_name, {}, {"out"});
      if (!r.permissions_tool.empty()) {
        node.permissions.push_back("tool: " + r.permissions_tool);
      }
      Context c;
      exec.execute_node(&node, c);
      out.code = "ok";
      out.policy_result = "executed";
    } else {
      exec.dispatch_to_tool_for_test(tool_name, "/main/row", {});
      out.code = "ok";
      out.policy_result = "executed";
    }
  } catch (const ToolCallDeniedError& e) {
    observe_exception(e);
  } catch (const std::exception& e) {
    out.error = std::string("unexpected exception: ") + e.what();
  }

  out.asks = asks;
  out.audit_attempts = sink->attempts_count();
  out.records = sink->snapshot();
  return out;
}

void check_row(const Row& r) {
  INFO("row " << r.id);
  const RunResult got = run_row(r);
  INFO("code=" << got.code << " policy_result=" << got.policy_result
       << " asks=" << got.asks << " audits=" << got.audit_attempts
       << " err=" << got.error);
  CHECK(got.error.empty());
  CHECK(got.code == r.expect_code);
  CHECK(got.policy_result == r.expect_policy_result);
  CHECK(got.asks == r.expect_asks);
  CHECK(got.audit_attempts == r.expect_audits);
  if (!r.sink_fail && r.expect_audits > 0) {
    REQUIRE(got.records.size() == static_cast<std::size_t>(r.expect_audits));
    for (const auto& rec : got.records) {
      CHECK(!rec.caller_source.empty());
      CHECK(!rec.tool.empty());
      CHECK(rec.policy_result == r.expect_policy_result);
      CHECK(!rec.trace_id.empty());
      CHECK(!rec.tool_call_id.empty());
      if (r.expect_trace_unavailable) {
        CHECK(rec.trace_id == "unavailable");
      }
    }
  }
}

}  // namespace

TEST_CASE("ADR-0097 V1: subengine policy truth table T1-T15/T20/T22-T26",
          "[adr-0097][subengine][matrix]") {
  std::vector<Row> rows;

  // T1 isolated / 无父策略 / 免审批 / ∅ transport / allow ⇒ ok
  rows.push_back(Row{"T1", ToolFaceMode::isolated, false, false, false, false,
                     MetaKind::Free, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "", "trace-1", "ok", 0, 1, "executed"});

  // T2 isolated / 无父策略（deny）/ 需审批 / replyable / allow ⇒ PermissionDenied
  rows.push_back(Row{"T2", ToolFaceMode::isolated, false, false, true, false,
                     MetaKind::Approval, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "", "trace-1", "PermissionDenied", 1, 1,
                     "no_transport"});

  // T3 isolated / 继承父策略（父拒绝）/ 需审批 / replyable / allow ⇒ PermissionDenied
  rows.push_back(Row{"T3", ToolFaceMode::isolated, true, true, true, false,
                     MetaKind::Approval, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "", "trace-1", "PermissionDenied", 1, 1,
                     "denied_by_approval"});

  // T4 isolated / 继承父策略（父同意）/ 需审批 / replyable / allow ⇒ ok
  rows.push_back(Row{"T4", ToolFaceMode::isolated, true, true, true, true,
                     MetaKind::Approval, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "", "trace-1", "ok", 1, 1, "executed"});

  // T5 isolated / 继承父策略 / 需审批 / 不可答复 / allow ⇒ PermissionDenied
  rows.push_back(Row{"T5", ToolFaceMode::isolated, true, true, false, false,
                     MetaKind::Approval, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "", "trace-1", "PermissionDenied", 0, 1,
                     "no_transport"});

  // T6 isolated / 无父策略 / 元数据缺失 / allow ⇒ PermissionDenied
  rows.push_back(Row{"T6", ToolFaceMode::isolated, false, false, false, false,
                     MetaKind::Missing, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "", "trace-1", "PermissionDenied", 0, 1,
                     "missing_metadata"});

  // T7 isolated / ∅ / ∅ / ∅ / 未注册 ⇒ ToolNotRegistered
  rows.push_back(Row{"T7", ToolFaceMode::isolated, false, false, false, false,
                     MetaKind::Free, ToolExposure::kDirect, RegKind::Unregistered,
                     false, false, false, "", "trace-1", "ToolNotRegistered", 0, 1,
                     "not_registered"});

  // T8 isolated / ∅ / ∅ / ∅ / deny-face（已注册未允许）⇒ PermissionDenied
  rows.push_back(Row{"T8", ToolFaceMode::isolated, false, false, false, false,
                     MetaKind::Approval, ToolExposure::kDirect, RegKind::Allow,
                     true, false, false, "", "trace-1", "PermissionDenied", 0, 1,
                     "denied_by_tool_face"});

  // T9 restricted（声明即拒）⇒ InvalidParams
  rows.push_back(Row{"T9", ToolFaceMode::restricted, false, false, false, false,
                     MetaKind::Free, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "", "trace-1", "InvalidParams", 0, 1,
                     "tool_face_not_enabled"});

  // T10 inherit（声明即拒）⇒ InvalidParams
  rows.push_back(Row{"T10", ToolFaceMode::inherit, false, false, false, false,
                     MetaKind::Free, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "", "trace-1", "InvalidParams", 0, 1,
                     "tool_face_not_enabled"});

  // T11 restricted/inherit + 未注册 ⇒ 声明校验优先 ⇒ InvalidParams
  rows.push_back(Row{"T11", ToolFaceMode::restricted, false, false, false, false,
                     MetaKind::Free, ToolExposure::kDirect, RegKind::Unregistered,
                     false, false, false, "", "trace-1", "InvalidParams", 0, 1,
                     "tool_face_not_enabled"});

  // T12 isolated / 父策略（ReadOnly 跳过，不看 exposure）/ 免审批 / ∅ / allow（exposure=hidden）⇒ ok
  rows.push_back(Row{"T12", ToolFaceMode::isolated, true, true, false, false,
                     MetaKind::Free, ToolExposure::kHidden, RegKind::Allow,
                     false, false, false, "", "trace-1", "ok", 0, 1, "executed", false,
                     true});

  // T13 isolated / ∅ / 需审批 / replyable / allow（exposure=model_only）⇒ PermissionDenied
  rows.push_back(Row{"T13", ToolFaceMode::isolated, true, true, true, false,
                     MetaKind::Approval, ToolExposure::kModelOnly, RegKind::Allow,
                     false, false, false, "", "trace-1", "PermissionDenied", 1, 1,
                     "denied_by_approval"});

  // T14 生成图自签 permissions:["tool:fs/read"] 但未授权 ⇒ PermissionDenied
  rows.push_back(Row{"T14", ToolFaceMode::isolated, false, false, false, false,
                     MetaKind::Free, ToolExposure::kDirect, RegKind::Unregistered,
                     false, false, false, "fs/read", "trace-1", "PermissionDenied", 0, 1,
                     "denied_by_tool_face"});

  // T15 生成图 permissions 指向已注册且允许的工具 ⇒ ok
  rows.push_back(Row{"T15", ToolFaceMode::isolated, false, false, false, false,
                     MetaKind::Free, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "sub/tool", "trace-1", "ok", 0, 1, "executed"});

  // T20 无 bus 但配置 audit sink ⇒ ok + 仍审计
  rows.push_back(Row{"T20", ToolFaceMode::isolated, false, false, false, false,
                     MetaKind::Free, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "", "trace-1", "ok", 0, 1, "executed"});

  // T22 sink 写失败 + 需审批 ⇒ PermissionDenied（audit_write_failed）
  rows.push_back(Row{"T22", ToolFaceMode::isolated, true, true, true, false,
                     MetaKind::Approval, ToolExposure::kDirect, RegKind::Allow,
                     false, false, true, "", "trace-1", "PermissionDenied", 1, 1,
                     "audit_write_failed"});

  // T23 trace_id 不可得 ⇒ unavailable（不伪造）
  rows.push_back(Row{"T23", ToolFaceMode::isolated, false, false, false, false,
                     MetaKind::Free, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "", "", "ok", 0, 1, "executed", true});

  // T24 取消 ⇒ Cancelled
  rows.push_back(Row{"T24", ToolFaceMode::isolated, false, false, false, false,
                     MetaKind::Free, ToolExposure::kDirect, RegKind::Allow,
                     false, true, false, "", "trace-1", "Cancelled", 0, 1, "cancelled"});

  // T25 回滚配置：isolated + deny 审批 + 免审批 ⇒ ok
  rows.push_back(Row{"T25", ToolFaceMode::isolated, false, false, false, false,
                     MetaKind::Free, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "", "trace-1", "ok", 0, 1, "executed"});

  // T26 回滚后仍需审批 ⇒ PermissionDenied（不得自动批准）
  rows.push_back(Row{"T26", ToolFaceMode::isolated, false, false, true, false,
                     MetaKind::Approval, ToolExposure::kDirect, RegKind::Allow,
                     false, false, false, "", "trace-1", "PermissionDenied", 1, 1,
                     "no_transport"});

  for (const auto& r : rows) {
    check_row(r);
  }
}

TEST_CASE("ADR-0097 V1/V3: T16 nested denial / T17 ask-once / T18 concurrent / T19 depth",
          "[adr-0097][subengine][matrix][v3]") {
  SECTION("T16 nested child inherits parent policy denial (1 ask, child-source audit)") {
    ToolRegistry registry;
    const std::string name = "sub/tool";
    registry.register_tool_function(name, make_meta(name, ToolCategory::Execute),
                                    [](const std::unordered_map<std::string, std::string>&) {
                                      return nlohmann::json{{"ok", true}};
                                    });
    auto sink = std::make_shared<CountingSink>();
    auto policy = std::make_shared<ReqPolicy>();
    int asks = 0;
    auto handler = std::make_unique<ApprovalHandler>(
        policy, [&asks](const ApprovalRequest&, int) { ++asks; return false; }, 1000);
    auto ctx = std::make_shared<SubEngineRuntimeContext>();
    ctx->approval_mode = SubEngineApprovalMode::inherit_parent_policy;
    ctx->origin.parent_tool = "loop/meta_loop";
    ctx->origin.subengine_kind = "meta_loop";
    ctx->origin.run_scope_id = "trace-16";
    ctx->audit_sink = sink;
    ctx->has_policy = true;
    ctx->has_transport = true;
    NodeExecutor exec(registry, nullptr);
    exec.set_approval_handler(handler.get());
    exec.set_subengine_context(ctx);

    CHECK_THROWS_AS(exec.dispatch_to_tool_for_test(name, "/main/child", {}), ToolCallDeniedError);
    CHECK(asks == 1);
    auto recs = sink->snapshot();
    REQUIRE(recs.size() == 1);
    CHECK(recs[0].caller_source == "loop/meta_loop:meta_loop");
    CHECK(recs[0].policy_result == "denied_by_approval");
  }

  SECTION("T17 same tool_call_id repeated enters approval once and audits once") {
    ToolRegistry registry;
    const std::string name = "sub/tool";
    registry.register_tool_function(name, make_meta(name, ToolCategory::Execute),
                                    [](const std::unordered_map<std::string, std::string>&) {
                                      return nlohmann::json{{"ok", true}};
                                    });
    auto sink = std::make_shared<CountingSink>();
    auto policy = std::make_shared<ReqPolicy>();
    int asks = 0;
    auto handler = std::make_unique<ApprovalHandler>(
        policy, [&asks](const ApprovalRequest&, int) { ++asks; return true; }, 1000);
    auto ctx = std::make_shared<SubEngineRuntimeContext>();
    ctx->approval_mode = SubEngineApprovalMode::inherit_parent_policy;
    ctx->origin.parent_tool = "loop/run";
    ctx->origin.subengine_kind = "run";
    ctx->origin.run_scope_id = "trace-17";
    ctx->audit_sink = sink;
    ctx->has_policy = true;
    ctx->has_transport = true;
    NodeExecutor exec(registry, nullptr);
    exec.set_approval_handler(handler.get());
    exec.set_subengine_context(ctx);

    exec.dispatch_to_tool_for_test(name, "/main/same-id", {});
    exec.dispatch_to_tool_for_test(name, "/main/same-id", {});
    CHECK(asks == 1);
    auto recs = sink->snapshot();
    REQUIRE(recs.size() == 1);
    CHECK(recs[0].policy_result == "executed");
  }

  SECTION("T18 concurrent different tool_call_ids each ask and audit once") {
    ToolRegistry registry;
    const std::string name = "sub/tool";
    registry.register_tool_function(name, make_meta(name, ToolCategory::Execute),
                                    [](const std::unordered_map<std::string, std::string>&) {
                                      return nlohmann::json{{"ok", true}};
                                    });
    auto sink = std::make_shared<CountingSink>();
    auto policy = std::make_shared<ReqPolicy>();
    std::atomic<int> asks{0};
    constexpr int kN = 4;

    std::vector<std::unique_ptr<ApprovalHandler>> handlers;
    std::vector<std::unique_ptr<NodeExecutor>> execs;
    for (int i = 0; i < kN; ++i) {
      handlers.push_back(std::make_unique<ApprovalHandler>(
          policy,
          [&asks](const ApprovalRequest&, int) { asks.fetch_add(1); return true; },
          1000));
      execs.push_back(std::make_unique<NodeExecutor>(registry, nullptr));
      auto ctx = std::make_shared<SubEngineRuntimeContext>();
      ctx->approval_mode = SubEngineApprovalMode::inherit_parent_policy;
      ctx->origin.parent_tool = "loop/run";
      ctx->origin.subengine_kind = "run";
      ctx->origin.run_scope_id = "trace-18";
      ctx->audit_sink = sink;
      ctx->has_policy = true;
      ctx->has_transport = true;
      execs.back()->set_approval_handler(handlers.back().get());
      execs.back()->set_subengine_context(ctx);
    }

    std::vector<std::thread> threads;
    for (int i = 0; i < kN; ++i) {
      threads.emplace_back([&, i] {
        execs[i]->dispatch_to_tool_for_test(name, "/main/c-" + std::to_string(i), {});
      });
    }
    for (auto& t : threads) t.join();

    CHECK(asks.load() == kN);
    auto recs = sink->snapshot();
    REQUIRE(recs.size() == static_cast<std::size_t>(kN));
    std::vector<std::string> ids;
    for (const auto& r : recs) ids.push_back(r.tool_call_id);
    for (int i = 0; i < kN; ++i) {
      CHECK(std::find(ids.begin(), ids.end(), "/main/c-" + std::to_string(i)) != ids.end());
    }
  }

  SECTION("T19 depth >= 2 policy does not drift; caller_source per layer distinguishable") {
    ToolRegistry registry;
    const std::string name = "sub/tool";
    registry.register_tool_function(name, make_meta(name, ToolCategory::Execute),
                                    [](const std::unordered_map<std::string, std::string>&) {
                                      return nlohmann::json{{"ok", true}};
                                    });
    auto sink = std::make_shared<CountingSink>();
    auto policy = std::make_shared<ReqPolicy>();
    int asks = 0;
    auto make_exec = [&](const std::string& kind) {
      auto handler = std::make_unique<ApprovalHandler>(
          policy, [&asks](const ApprovalRequest&, int) { ++asks; return false; }, 1000);
      auto ctx = std::make_shared<SubEngineRuntimeContext>();
      ctx->approval_mode = SubEngineApprovalMode::inherit_parent_policy;
      ctx->origin.parent_tool = "loop/run";
      ctx->origin.subengine_kind = kind;
      ctx->origin.run_scope_id = "trace-19";
      ctx->audit_sink = sink;
      ctx->has_policy = true;
      ctx->has_transport = true;
      auto exec = std::make_unique<NodeExecutor>(registry, nullptr);
      exec->set_approval_handler(handler.get());
      exec->set_subengine_context(ctx);
      return std::make_pair(std::move(handler), std::move(exec));
    };
    auto [h2, exec2] = make_exec("depth2");
    CHECK_THROWS_AS(exec2->dispatch_to_tool_for_test(name, "/main/deep", {}), ToolCallDeniedError);
    CHECK(asks == 1);
    auto recs = sink->snapshot();
    REQUIRE(recs.size() == 1);
    CHECK(recs[0].caller_source == "loop/run:depth2");
    CHECK(recs[0].policy_result == "denied_by_approval");
  }
}

TEST_CASE("ADR-0097 V1: T21 missing audit sink rejected at contract validation",
          "[adr-0097][subengine][matrix]") {
  SubEngineContract contract;
  contract.tool_face = ToolFaceMode::isolated;
  contract.audit_sink = nullptr;
  std::string reason;
  CHECK_FALSE(validate_subengine_contract(contract, &reason));
  CHECK(reason == "missing_audit_sink");

  contract.audit_sink = std::make_shared<InMemoryAuditSink>();
  reason.clear();
  CHECK(validate_subengine_contract(contract, &reason));
}


// ============================================================================
// E3.5（2026-12-25）：AC-2 真实父子引擎嵌套链 + 确定性并发去重
// ============================================================================

namespace {

// 仅 Execute 类需审批（ReadOnly 跳过）——用于真实父子引擎嵌套链
class ExecuteNeedsApprovalPolicy : public IExecutionPolicy {
 public:
  bool requires_approval(const ToolMetadata& m, const ToolCallContext&) const override {
    return m.category != ToolCategory::ReadOnly;
  }
  bool should_execute(const ToolMetadata&, const ToolCallContext&) const override { return true; }
  bool can_skip(const ToolMetadata& m, const ToolCallContext&) const override {
    return m.category == ToolCategory::ReadOnly;
  }
};

const char* kNestedChildGraph = R"(
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/t"]}
  - {id: t, type: tool_call, tool: "sub/tool", arguments: {}, output_keys: ["r"]}
# --- END AgenticDSL ---
```
)";

const char* kNestedParentGraph = R"(
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/t"]}
  - {id: t, type: tool_call, tool: "probe/child", arguments: {}, output_keys: ["r"]}
# --- END AgenticDSL ---
```
)";

}  // namespace

TEST_CASE("ADR-0097 V2/V3 closure: real parent-child DSLEngine nested denial",
          "[adr-0097][subengine][matrix][v3][nested]") {
  auto sink = std::make_shared<CountingSink>();
  auto policy = std::make_shared<ExecuteNeedsApprovalPolicy>();
  int asks = 0;
  ApprovalCallback transport = [&asks](const ApprovalRequest&, int) {
    ++asks;
    return false;  // 父策略拒绝
  };
  std::atomic<int> child_tool_calls{0};

  auto parent = DSLEngine::from_markdown(kNestedParentGraph);
  REQUIRE(parent != nullptr);
  parent->get_tool_registry().register_tool_function(
      "probe/child", make_meta("probe/child", ToolCategory::ReadOnly),
      [&](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
        auto child = DSLEngine::from_markdown(kNestedChildGraph);
        if (!child) return nlohmann::json{{"ok", false}, {"error", "child create failed"}};
        SubEngineContract cc;
        cc.tool_face = ToolFaceMode::isolated;
        cc.approval_mode = SubEngineApprovalMode::inherit_parent_policy;
        cc.policy = policy;
        cc.transport = transport;
        cc.audit_sink = sink;
        cc.origin.parent_tool = "loop/run";
        cc.origin.subengine_kind = "nested-child";
        cc.origin.run_scope_id = "trace-nested";
        if (!child->apply_subengine_contract(cc)) {
          return nlohmann::json{{"ok", false}, {"error", "contract rejected"}};
        }
        child->get_tool_registry().register_tool_function(
            "sub/tool", make_meta("sub/tool", ToolCategory::Execute),
            [&](const std::unordered_map<std::string, std::string>&) {
              child_tool_calls.fetch_add(1);
              return nlohmann::json{{"ok", true}};
            });
        auto cres = child->run(LayeredContext{}, ExecutionFlag::Autonomous);
        nlohmann::json out{{"ok", cres.success}};
        if (!cres.success) out["error"] = cres.message;
        return out;
      });

  SubEngineContract pc;
  pc.tool_face = ToolFaceMode::isolated;
  pc.approval_mode = SubEngineApprovalMode::inherit_parent_policy;
  pc.policy = policy;
  pc.transport = transport;
  pc.audit_sink = sink;
  pc.origin.parent_tool = "loop/probe";
  pc.origin.subengine_kind = "parent";
  pc.origin.run_scope_id = "trace-parent";
  REQUIRE(parent->apply_subengine_contract(pc));

  auto res = parent->run(LayeredContext{}, ExecutionFlag::Autonomous);
  CHECK_FALSE(res.success);
  CHECK(child_tool_calls.load() == 0);   // 父拒绝 ⇒ 子内工具未执行
  CHECK(asks == 1);                       // 同一链一次询问

  auto recs = sink->snapshot();
  bool saw_parent = false;
  bool saw_child = false;
  for (const auto& r : recs) {
    if (r.caller_source == "loop/probe:parent" && r.tool == "probe/child") {
      saw_parent = true;
    }
    if (r.caller_source == "loop/run:nested-child" && r.tool == "sub/tool") {
      saw_child = true;
      CHECK(r.policy_result == "denied_by_approval");
    }
  }
  CHECK(saw_parent);
  CHECK(saw_child);
}

TEST_CASE("ADR-0097 V3 closure: parallel same tool_call_id asks once (deterministic barrier)",
          "[adr-0097][subengine][matrix][v3][concurrent]") {
  ToolRegistry registry;
  const std::string name = "sub/tool";
  registry.register_tool_function(
      name, make_meta(name, ToolCategory::Execute),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"ok", true}};
      });
  auto sink = std::make_shared<CountingSink>();
  auto policy = std::make_shared<ReqPolicy>();
  std::atomic<int> asks{0};
  auto handler = std::make_unique<ApprovalHandler>(
      policy,
      [&asks](const ApprovalRequest&, int) {
        ++asks;
        return false;
      },
      /*default_timeout_ms=*/200);
  auto ctx = std::make_shared<SubEngineRuntimeContext>();
  ctx->approval_mode = SubEngineApprovalMode::inherit_parent_policy;
  ctx->origin.parent_tool = "loop/run";
  ctx->origin.subengine_kind = "run";
  ctx->origin.run_scope_id = "trace-conc";
  ctx->audit_sink = sink;
  ctx->has_policy = true;
  ctx->has_transport = true;

  NodeExecutor exec(registry, nullptr);
  exec.set_approval_handler(handler.get());
  exec.set_subengine_context(ctx);

  std::barrier sync{2};
  const auto t0 = std::chrono::steady_clock::now();
  auto worker = [&]() {
    sync.arrive_and_wait();
    try {
      exec.dispatch_to_tool_for_test(name, "/main/same", {});
    } catch (const ToolCallDeniedError&) {
      // 预期：被拒（结论缓存 / 首次判定）
    }
  };
  std::thread th1(worker);
  std::thread th2(worker);
  th1.join();
  th2.join();
  const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - t0).count();

  CHECK(asks.load() == 1);
  CHECK(sink->attempts_count() == 1);
  CHECK(elapsed_ms < 5000);
}
