// tests/test_loop_parent_policy_propagation.cpp
// 功能描述：ADR-0099 V1–V8 / AC-A1..A10 —— 生产 loop/* 子引擎父审批传播通道守卫。
// 覆盖：两轴真值表（真实需审批工具 calculate）、归因与错误码单点映射、默认不变 + 零基线、
//   request_id 唯一化、传播载荷填充与完整 caller chain、协作式 deadline、
//   生产 loop/execute_plan 创建期 max_nesting_depth / no_policy 拒绝。
#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/inmemory_bus.h>
#include "common/llm/mock_provider.h"
#include "common/policy/agent_mode_policy.h"
#include "common/policy/approval_handler.h"
#include "common/policy/fail_closed_readonly_policy.h"
#include "common/policy/subengine_contract.h"
#include "common/tools/registry.h"
#include "common/tools/tool_coordinator.h"
#include "core/engine.h"
#include "core/types/node.h"
#include "core/types/tool_denial.h"
#include "core/types/tool_result.h"
#include "executor/node_executor.h"

#include <dlfcn.h>

#include <algorithm>
#include <atomic>
#include <barrier>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

using namespace agenticdsl;

class ReqPolicy : public IExecutionPolicy {
 public:
  bool requires_approval(const ToolMetadata&, const ToolCallContext&) const override {
    return true;
  }
  bool should_execute(const ToolMetadata&, const ToolCallContext&) const override {
    return true;
  }
  bool can_skip(const ToolMetadata&, const ToolCallContext&) const override {
    return false;
  }
};

class DenyExecutePolicy : public IExecutionPolicy {
 public:
  bool requires_approval(const ToolMetadata&, const ToolCallContext&) const override {
    return true;
  }
  bool should_execute(const ToolMetadata&, const ToolCallContext&) const override {
    return false;
  }
  bool can_skip(const ToolMetadata&, const ToolCallContext&) const override {
    return false;
  }
};

class FreePolicy : public IExecutionPolicy {
 public:
  bool requires_approval(const ToolMetadata&, const ToolCallContext&) const override {
    return false;
  }
  bool should_execute(const ToolMetadata&, const ToolCallContext&) const override {
    return true;
  }
  bool can_skip(const ToolMetadata&, const ToolCallContext&) const override {
    return false;
  }
};

struct CountingSink : IAuditSink {
  mutable std::mutex mu;
  std::vector<SubEngineAuditRecord> records;
  bool record(const SubEngineAuditRecord& r) override {
    std::lock_guard<std::mutex> lock(mu);
    records.push_back(r);
    return true;
  }
  std::vector<SubEngineAuditRecord> snapshot() const {
    std::lock_guard<std::mutex> lock(mu);
    return records;
  }
};

ToolMetadata req_meta(const std::string& name) {
  ToolMetadata m;
  m.name = name;
  m.description = "ADR-0099 probe";
  m.domain = "test";
  m.category = ToolCategory::Execute;
  m.min_layer = LayerProfile::Workflow;
  m.exposure = ToolExposure::kDirect;
  m.approval = ApprovalPolicy{false, true, false, false};
  return m;
}

std::string graph(const std::string& nodes) {
  return "### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\n"
         "graph_type: subgraph\nnodes:\n" +
         nodes +
         "\n# --- END AgenticDSL ---\n```\n";
}

std::string tool_graph(const std::string& tool) {
  return graph("  - {id: start, type: start, next: [\"/main/tc\"]}\n"
               "  - {id: tc, type: tool_call, tool: \"" +
               tool + "\", arguments: {}, output_keys: [out]}");
}

int count_lines_containing(const std::filesystem::path& root,
                           const std::string& needle) {
  int hits = 0;
  if (!std::filesystem::exists(root)) return 0;
  for (auto it = std::filesystem::recursive_directory_iterator(root);
       it != std::filesystem::recursive_directory_iterator(); ++it) {
    if (!it->is_regular_file()) continue;
    const auto ext = it->path().extension().string();
    if (ext != ".h" && ext != ".hpp" && ext != ".cpp" && ext != ".cc") continue;
    std::ifstream f(it->path());
    std::string line;
    while (std::getline(f, line)) {
      if (line.find(needle) != std::string::npos) ++hits;
    }
  }
  return hits;
}

// 用真实需审批子注册工具（calculate）跑单条 NodeExecutor 真值表行。
struct RowResult {
  bool invoked = false;
  std::optional<DenialReason> reason;
  int asks = 0;
  std::vector<SubEngineAuditRecord> audits;
};

RowResult run_row(std::shared_ptr<IExecutionPolicy> policy,
                  SubEngineApprovalMode mode,
                  int cb_behavior /* 0=无 transport, 1=允许, 2=拒绝, 3=抛异常 */,
                  const std::string& chain = "") {
  RowResult out;
  auto reg = std::make_unique<ToolRegistry>();
  reg->unregister_tool_function("calculate");  // 清掉 constructor 内置的 calculate
  reg->register_tool_function(
      "calculate", req_meta("calculate"),
      [&out](const std::unordered_map<std::string, std::string>&) {
        out.invoked = true;
        return nlohmann::json{{"ok", true}};
      });
  auto sink = std::make_shared<CountingSink>();
  ApprovalCallback cb;
  if (cb_behavior > 0) {
    cb = [&out, cb_behavior](const ApprovalRequest&, int) -> bool {
      ++out.asks;
      if (cb_behavior == 3) throw std::runtime_error("transport failure");
      return cb_behavior == 1;
    };
  }
  auto ctx = std::make_shared<SubEngineRuntimeContext>();
  ctx->tool_face = ToolFaceMode::isolated;
  ctx->approval_mode = mode;
  ctx->origin.parent_tool = "loop/run";
  ctx->origin.subengine_kind = "run";
  ctx->origin.run_scope_id = "trace-v1";
  ctx->origin.chain = chain;
  ctx->audit_sink = sink;
  ctx->has_policy = static_cast<bool>(policy);
  ctx->has_transport = static_cast<bool>(cb);

  ApprovalHandler handler(
      policy ? policy : std::make_shared<FailClosedReadonlyPolicy>(), cb, 1000);
  NodeExecutor exec(*reg, nullptr);
  exec.set_approval_handler(&handler);
  exec.set_subengine_context(ctx);
  try {
    exec.dispatch_to_tool_for_test("calculate", "/main/tc", {});
  } catch (const ToolCallDeniedError& e) {
    out.reason = e.reason();
  }
  out.audits = sink->snapshot();
  return out;
}

}  // namespace

TEST_CASE("ADR-0099 V1/D1: 两轴真值表（真实需审批工具 calculate）",
          "[adr-0099][v1][propagation]") {
  SECTION("两轴显式 + callback true ⇒ 执行成功") {
    auto r = run_row(std::make_shared<ReqPolicy>(),
                     SubEngineApprovalMode::inherit_parent_policy, 1);
    CHECK(r.invoked);
    CHECK_FALSE(r.reason.has_value());
    CHECK(r.asks == 1);
    REQUIRE(r.audits.size() == 1);
    CHECK(r.audits[0].policy_result == "executed");
  }
  SECTION("两轴显式 + callback false ⇒ denied_by_approval、invoked==0") {
    auto r = run_row(std::make_shared<ReqPolicy>(),
                     SubEngineApprovalMode::inherit_parent_policy, 2);
    CHECK_FALSE(r.invoked);
    REQUIRE(r.reason.has_value());
    CHECK(*r.reason == DenialReason::denied_by_approval);
    CHECK(r.asks == 1);
    REQUIRE(r.audits.size() == 1);
    CHECK(r.audits[0].policy_result == "denied_by_approval");
  }
  SECTION("两轴显式 + callback 抛异常 ⇒ denied_by_approval（不崩溃）") {
    auto r = run_row(std::make_shared<ReqPolicy>(),
                     SubEngineApprovalMode::inherit_parent_policy, 3);
    CHECK_FALSE(r.invoked);
    REQUIRE(r.reason.has_value());
    CHECK(*r.reason == DenialReason::denied_by_approval);
    REQUIRE(r.audits.size() == 1);
    CHECK(r.audits[0].policy_result == "denied_by_approval");
  }
  SECTION("只显式策略轴（transport 缺）+ 需审批 ⇒ no_transport") {
    auto r = run_row(std::make_shared<ReqPolicy>(),
                     SubEngineApprovalMode::inherit_parent_policy, 0);
    CHECK_FALSE(r.invoked);
    REQUIRE(r.reason.has_value());
    CHECK(*r.reason == DenialReason::no_transport);
    CHECK(r.asks == 0);
    REQUIRE(r.audits.size() == 1);
    CHECK(r.audits[0].policy_result == "no_transport");
  }
  SECTION("只显式策略轴 + requires_approval=false ⇒ 放行") {
    auto r = run_row(std::make_shared<FreePolicy>(),
                     SubEngineApprovalMode::inherit_parent_policy, 0);
    CHECK(r.invoked);
    CHECK_FALSE(r.reason.has_value());
    CHECK(r.asks == 0);
  }
  SECTION("两轴显式 + 策略 should_execute=false ⇒ denied_by_policy、invoked==0") {
    auto r = run_row(std::make_shared<DenyExecutePolicy>(),
                     SubEngineApprovalMode::inherit_parent_policy, 1);
    CHECK_FALSE(r.invoked);
    REQUIRE(r.reason.has_value());
    CHECK(*r.reason == DenialReason::denied_by_policy);
    CHECK(r.asks == 0);
    REQUIRE(r.audits.size() == 1);
    CHECK(r.audits[0].policy_result == "denied_by_policy");
  }
  SECTION("两轴都未注入（默认 deny_without_parent_policy）⇒ no_transport") {
    auto r = run_row(nullptr,
                     SubEngineApprovalMode::deny_without_parent_policy, 0);
    CHECK_FALSE(r.invoked);
    REQUIRE(r.reason.has_value());
    CHECK(*r.reason == DenialReason::no_transport);
    CHECK(r.asks == 0);
    REQUIRE(r.audits.size() == 1);
    CHECK(r.audits[0].policy_result == "no_transport");
  }
}

TEST_CASE("ADR-0099 V2/D4: 归因与 canonical 错误信封单点映射",
          "[adr-0099][v2][error-code]") {
  CHECK(detail::error_code_to_string(map_denial_to_error_code(
            DenialReason::no_transport)) == "PermissionDenied");
  CHECK(detail::error_code_to_string(map_denial_to_error_code(
            DenialReason::denied_by_approval)) == "PermissionDenied");
  CHECK(detail::error_code_to_string(map_denial_to_error_code(
            DenialReason::denied_by_policy)) == "PermissionDenied");
  CHECK(detail::error_code_to_string(map_denial_to_error_code(
            DenialReason::no_policy)) == "PermissionDenied");

  // 完整传播链进 caller_source（非零基线：仅两段字符串不构成完整链）
  const std::string chain = "loop/run:run#1 -> loop/execute_plan:execute_plan#2";
  auto r = run_row(std::make_shared<ReqPolicy>(),
                   SubEngineApprovalMode::inherit_parent_policy, 2, chain);
  REQUIRE(r.reason.has_value());
  CHECK(*r.reason == DenialReason::denied_by_approval);
  REQUIRE(r.audits.size() == 1);
  CHECK(r.audits[0].caller_source == chain);
  CHECK(r.audits[0].policy_result == "denied_by_approval");
  CHECK(r.audits[0].trace_id == "trace-v1");
  CHECK(r.audits[0].tool_call_id == "/main/tc");
}

TEST_CASE("ADR-0099 V3/D8: 默认不变 + 默认夹具不可传播（静态守卫零基线）",
          "[adr-0099][v3][defaults]") {
  const std::string src = std::string(HYDRAFORGE_SOURCE_DIR) + "/src";
  const std::string pdk = std::string(HYDRAFORGE_SOURCE_DIR) + "/pdk";
  const std::string inc = std::string(HYDRAFORGE_SOURCE_DIR) + "/include";
  CHECK(count_lines_containing(src, "make_test_auto_callback(true)") == 0);
  CHECK(count_lines_containing(pdk, "make_test_auto_callback(true)") == 0);
  CHECK(count_lines_containing(inc, "make_test_auto_callback(true)") == 0);

  // 默认构造的宿主：需审批子工具调用被拒且 invoked == 0（无自动批准传播源）
  std::atomic<int> invoked{0};
  auto engine = DSLEngine::from_markdown(tool_graph("danger/tool"));
  REQUIRE(engine != nullptr);
  engine->get_tool_registry().register_tool_function(
      "danger/tool", req_meta("danger/tool"),
      [&invoked](const std::unordered_map<std::string, std::string>&) {
        invoked.fetch_add(1);
        return nlohmann::json{{"ok", true}};
      });
  auto result = engine->run(LayeredContext{});
  CHECK_FALSE(result.success);
  CHECK(invoked.load() == 0);
  REQUIRE(result.error_code.has_value());
  CHECK(*result.error_code == ErrorCode::PermissionDenied);

  // 默认传播载荷为空
  ToolCallContext empty_ctx;
  CHECK_FALSE(empty_ctx.parent_approval.policy_explicit);
  CHECK_FALSE(empty_ctx.parent_approval.transport_explicit);
  CHECK(empty_ctx.parent_approval.policy == nullptr);
  CHECK_FALSE(static_cast<bool>(empty_ctx.parent_approval.transport));
  CHECK(empty_ctx.parent_approval.depth == 0);
  CHECK(empty_ctx.parent_approval.chain.empty());
  CHECK_FALSE(empty_ctx.parent_approval.deadline.has_value());
}

TEST_CASE("ADR-0099 V5/D6: request_id 全路径唯一化",
          "[adr-0099][v5][request-id]") {
  std::mutex mu;
  std::vector<std::string> ids;
  ApprovalCallback cb = [&](const ApprovalRequest& req, int) {
    std::lock_guard<std::mutex> lock(mu);
    ids.push_back(req.request_id);
    return true;
  };
  ApprovalHandler handler(std::make_shared<ReqPolicy>(), cb, 1000);
  ToolMetadata meta = req_meta("calculate");
  ToolCallContext ctx;
  ctx.session_id = "session-1";
  ctx.call_count_this_session = 0;  // 连续两次相同 count（旧实现会撞号）
  ToolPreview preview;
  REQUIRE(handler.process_request(meta, ctx, preview) == ApprovalOutcome::approved);
  REQUIRE(handler.process_request(meta, ctx, preview) == ApprovalOutcome::approved);
  REQUIRE(ids.size() == 2);
  CHECK(ids[0] != ids[1]);

  // 两个独立 handler 并行（同 ctx 字段）⇒ request_id 互不相同
  std::vector<std::string> parallel_ids(2);
  std::barrier sync(2);
  std::thread t0([&] {
    ApprovalHandler h(std::make_shared<ReqPolicy>(),
                      [&](const ApprovalRequest& r, int) {
                        parallel_ids[0] = r.request_id;
                        return true;
                      }, 1000);
    sync.arrive_and_wait();
    h.process_request(meta, ctx, preview);
  });
  std::thread t1([&] {
    ApprovalHandler h(std::make_shared<ReqPolicy>(),
                      [&](const ApprovalRequest& r, int) {
                        parallel_ids[1] = r.request_id;
                        return true;
                      }, 1000);
    sync.arrive_and_wait();
    h.process_request(meta, ctx, preview);
  });
  t0.join();
  t1.join();
  CHECK(parallel_ids[0] != parallel_ids[1]);
}

TEST_CASE("ADR-0099 D2/D5/D6/D7: 传播载荷填充、完整链与协作式 deadline",
          "[adr-0099][payload][deadline]") {
  auto engine = DSLEngine::from_markdown(tool_graph("probe/ctx"));
  REQUIRE(engine != nullptr);

  std::optional<ToolCallContext> captured;
  engine->get_tool_registry().register_tool_function_contextual(
      "probe/ctx", req_meta("probe/ctx"),
      [&](const std::unordered_map<std::string, std::string>&,
          const ToolCallContext& ctx) {
        captured = ctx;
        return nlohmann::json{{"ok", true}};
      });

  std::vector<int> timeouts;
  ApprovalCallback cb = [&](const ApprovalRequest&, int timeout_ms) {
    timeouts.push_back(timeout_ms);
    return true;
  };
  auto sink = std::make_shared<CountingSink>();
  SubEngineContract contract;
  contract.tool_face = ToolFaceMode::isolated;
  contract.approval_mode = SubEngineApprovalMode::inherit_parent_policy;
  contract.policy = std::make_shared<ReqPolicy>();
  contract.transport = cb;
  contract.audit_sink = sink;
  contract.approval_timeout_ms = 5000;
  contract.approval_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1200);
  contract.origin.parent_tool = "loop/run";
  contract.origin.subengine_kind = "run";
  contract.origin.run_scope_id = "trace-payload";
  contract.origin.depth = 1;
  contract.origin.chain = "loop/run:run#1";
  std::string reason;
  REQUIRE(engine->apply_subengine_contract(contract, &reason));
  CHECK(reason.empty());

  auto result = engine->run(LayeredContext{});
  CHECK(result.success);
  REQUIRE(captured.has_value());
  CHECK(captured->parent_approval.policy_explicit);
  CHECK(captured->parent_approval.transport_explicit);
  CHECK(captured->parent_approval.policy != nullptr);
  CHECK(static_cast<bool>(captured->parent_approval.transport));
  CHECK(captured->parent_approval.depth == 1);
  CHECK(captured->parent_approval.chain == "loop/run:run#1");
  CHECK(captured->parent_approval.deadline.has_value());
  REQUIRE(timeouts.size() == 1);
  // D7：timeout_ms == max(0, min(parent_remaining, child_limit)) ⇒ ≤ 1200ms
  CHECK(timeouts[0] > 0);
  CHECK(timeouts[0] <= 1200);
  REQUIRE(sink->snapshot().size() == 1);
  CHECK(sink->snapshot()[0].caller_source == "loop/run:run#1");
}

TEST_CASE("ADR-0099 V4/V6: 生产 loop/execute_plan 创建期 max_nesting_depth / no_policy",
          "[adr-0099][production][creation-reject]") {
  const std::string so = std::string(HYDRAFORGE_BUILD_DIR) + "/pdk/loop_agent/libLoopAgent.so";
  REQUIRE(std::filesystem::exists(so));
  void* handle = dlopen(so.c_str(), RTLD_NOW | RTLD_LOCAL);
  REQUIRE(handle != nullptr);
  using RegisterFn = void (*)(IToolRegistry&);
  auto reg_fn = reinterpret_cast<RegisterFn>(dlsym(handle, "pdk_register_tools"));
  REQUIRE(reg_fn != nullptr);

  ToolRegistry reg;
  reg_fn(reg);
  REQUIRE(reg.has_tool("loop/execute_plan"));

  const std::string plan = graph(
      "  - {id: start, type: start, next: [\"/main/end\"]}\n"
      "  - {id: end, type: end}");
  MockLLMProvider provider;
  auto resolver = [&provider]() -> ILLMProvider* { return &provider; };

  // ① 深度三态：宿主 depth=4 ⇒ 所求 depth 5 超上限，创建期拒绝 max_nesting_depth
  {
    ToolCallContext ctx;
    ctx.target_path = "/main/plan";
    ctx.llm_provider_resolver = resolver;
    ctx.parent_approval.depth = 4;
    auto out = reg.call_tool_with_context(
        "loop/execute_plan", {{"plan", plan}}, ctx);
    INFO("out=" << out.dump());
    CHECK(out["ok"] == false);
    CHECK(out["error_code"] == "PermissionDenied");
    CHECK(out["reason"] == "max_nesting_depth");
  }

  // ② 只显式 transport 轴（策略缺）⇒ 创建期拒绝 no_policy
  {
    ToolCallContext ctx;
    ctx.target_path = "/main/plan";
    ctx.llm_provider_resolver = resolver;
    ctx.parent_approval.transport_explicit = true;
    ctx.parent_approval.transport = [](const ApprovalRequest&, int) { return true; };
    auto out = reg.call_tool_with_context(
        "loop/execute_plan", {{"plan", plan}}, ctx);
    CHECK(out["ok"] == false);
    CHECK(out["error_code"] == "PermissionDenied");
    CHECK(out["reason"] == "no_policy");
  }

  // 刻意不 dlclose：插件含静态/线程局部对象，进程退出时由动态链接器统一清理
  // （与 PluginLoader 生命周期口径一致，避免跨 DSO 析构顺序问题）。
}

TEST_CASE("ADR-0099 V2/D4: 创建期 PermissionDenied 四处一致（harness E2E）",
          "[adr-0099][v2][e2e]") {
  const std::string so = std::string(HYDRAFORGE_BUILD_DIR) + "/pdk/loop_agent/libLoopAgent.so";
  REQUIRE(std::filesystem::exists(so));
  void* handle = dlopen(so.c_str(), RTLD_NOW | RTLD_LOCAL);
  REQUIRE(handle != nullptr);
  auto reg_fn = reinterpret_cast<void (*)(IToolRegistry&)>(
      dlsym(handle, "pdk_register_tools"));
  REQUIRE(reg_fn != nullptr);

  ToolRegistry reg;
  reg_fn(reg);
  ToolMetadata meta;
  for (const auto& [name, m] : reg.list_metadata()) {
    if (name == "loop/execute_plan") meta = m;
  }
  REQUIRE_FALSE(meta.name.empty());

  auto bus = std::make_shared<InMemoryBus>();
  std::vector<BusEvent> exec_ends;
  std::vector<BusEvent> audit_completed;
  bus->subscribe("tool.execution.end", [&](const BusEvent& ev) { exec_ends.push_back(ev); });
  bus->subscribe("tool.audit.completed", [&](const BusEvent& ev) {
    audit_completed.push_back(ev);
  });

  ToolCoordinator coord(reg, std::make_shared<AgentModePolicy>(),
                        [](const ApprovalRequest&, int) { return true; }, bus);
  MockLLMProvider provider;
  ToolCallContext ctx;
  ctx.caller_layer = "workflow";
  ctx.session_id = "sess-v2";
  ctx.tool_call_id = "tc-v2";
  ctx.llm_provider_resolver = [&provider]() -> ILLMProvider* { return &provider; };
  // 只显式 transport 轴 ⇒ 子契约创建期 no_policy ⇒ PermissionDenied
  ctx.parent_approval.transport_explicit = true;
  ctx.parent_approval.transport = [](const ApprovalRequest&, int) { return true; };

  const std::string plan = graph(
      "  - {id: start, type: start, next: [\"/main/end\"]}\n"
      "  - {id: end, type: end}");
  auto result = coord.execute(meta, ctx, {{"plan", plan}});
  bus->wait_for_drain();

  CHECK_FALSE(result.ok);
  CHECK(result.meta.value("error_code", std::string()) == "PermissionDenied");
  REQUIRE(exec_ends.size() == 1);
  CHECK(exec_ends[0].payload.data.value("error_code", std::string()) == "PermissionDenied");
  REQUIRE(audit_completed.size() == 1);
  CHECK(audit_completed[0].payload.data.value("error_code", std::string()) ==
        "PermissionDenied");
  CHECK(audit_completed[0].payload.meta.value("error_code", std::string()) ==
        "PermissionDenied");
  // 刻意不 dlclose：插件含静态/线程局部对象，进程退出时由动态链接器统一清理
  // （与 PluginLoader 生命周期口径一致，避免跨 DSO 析构顺序问题）。
}
