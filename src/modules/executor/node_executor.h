// modules/executor/include/executor/node_executor.h
// P1.T4 (2026-06-18): ToolRegistry& → IToolRegistry& (依赖倒置, ADR-0019 §1.4 解耦)
// Sprint 19 (OpenSpec change pimpl-node-executor-h):
//   ApprovalHandler* → IApprovalHandler* (依赖抽象, ADR-0019 §1.4 + ADR-0031 §决策 5)
#ifndef AGENTICDSL_MODULES_EXECUTOR_NODE_EXECUTOR_H
#define AGENTICDSL_MODULES_EXECUTOR_NODE_EXECUTOR_H

#include "core/types/context.h" // 引入 Context
#include "core/types/node.h"    // 引入 NodePath, Node, NodeType, StartNode, EndNode, etc.
#include "common/runtime/run_ledger.h" // ADR-0096 D4: RunLedger / SubengineBudget（run-ledger-subengine-wiring）
#include "core/types/resource.h" // 引入 ResourceType
#include "common/utils/template_renderer.h" // 引入 InjaTemplateRenderer
// P1.T4: 改为 IToolRegistry 抽象 (不再拖入 common/tools/registry.h)
#include "agenticdsl/contract/itool_registry.h" // P1.T2: IToolRegistry 抽象接口
#include "agenticdsl/contract/itool_registry_streaming.h" // 2026-12-11: 流式扩展（探测用）

#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include "agenticdsl/contract/iparser.h" // ADR-0019 §1.4: 仅依赖解析器抽象接口
#include "agenticdsl/contract/iinteraction_bus.h" // Phase 1 Sprint 1b (S1b.T3): IInteractionBus 事件推送契约 (ADR-0019 P2)
#include "agenticdsl/contract/i_stream_handle.h" // ADR-0072 D1 阶段 B: IStreamHandle L1 契约层
// Sprint 19: 改为 IApprovalHandler 抽象 (不再拖入 common/policy/approval_handler.h)
#include "agenticdsl/policy/iapproval_handler.h" // Sprint 19: 审批处理器抽象 (ADR-0019 §1.4 解耦)
// ADR-0097 D1/D3（E3）：子引擎契约（工具面 + 审批面 + 审计 sink）与拒绝原因枚举
#include "common/policy/subengine_contract.h" // 内部头（不进发布面）
#include "core/types/tool_denial.h"           // DenialReason + 单点错误码映射
#include <nlohmann/json.hpp>
#include <atomic>
#include <stop_token>
#include <string>
#include <unordered_map>
#include <vector>
#include <memory>
#include <functional>

namespace agenticdsl {

// C₁.2: 前向声明 ILLMProvider（避免 llm_tool.h 的 LLMParams struct 与 llm_types.h 的 alias 冲突）
class ILLMProvider;

using BudgetChecker = std::function<bool()>;
inline BudgetChecker default_budget_checker() { return []() { return true; }; }

// C4 Sprint 14 (ADR-0031 P3-P4, Oracle ses_0ed4408faffeLv8VfrC0s5PzW7): 前向声明 ToolCoordinator
class ToolCoordinator;

// C10 Phase 5 Stage 1 Step 0: 前向声明 ExecutionSession (module_state 持久化)
class ExecutionSession;

using AppendGraphsCallback = std::function<void(std::vector<ParsedGraph>)>;

// ADR-0094 D3（2026-12-19）：typed 异常 —— 供 ExecutionSession 分类填
// error_code=ToolNotRegistered（不做 message 字符串嗅探）。
//
// ADR-0097 D3（E3）：typed 拒绝异常 —— 携带 `DenialReason` ⇒ 错误码由**单点映射**
// （`core/types/tool_denial.h::map_denial_to_error_code`）决定，DSL 路径与
// ToolCallExecutor 路径不再各自判定（ADR-0097 V2 的可机判前提）。
class ToolCallDeniedError : public std::runtime_error {
public:
    ToolCallDeniedError(const std::string& message, DenialReason reason)
        : std::runtime_error(message), reason_(reason) {}
    DenialReason reason() const noexcept { return reason_; }

private:
    DenialReason reason_;
};

// 未注册工具（既有类型；**派生**自 ToolCallDeniedError ⇒ 既有 dynamic_cast 兼容）
class ToolNotRegisteredError : public ToolCallDeniedError {
public:
    explicit ToolNotRegisteredError(const std::string& message)
        : ToolCallDeniedError(message, DenialReason::not_registered) {}
};

// ADR-0023 v1.1 V1：携带 wire error_code 的工具失败异常（不嗅探 message）。
// ExecutionSession 捕获后只写 wire_error_code（(b) wire-only），不写 typed。
class ToolFailureWireError : public std::runtime_error {
public:
    ToolFailureWireError(const std::string& message, std::string wire)
        : std::runtime_error(message), wire_(std::move(wire)) {}
    const std::string& wire_error_code() const noexcept { return wire_; }

private:
    std::string wire_;
};

class NodeExecutor {
public:
    // C₁.2 迁移：构造函数从 LlamaAdapter* 改为 ILLMProvider*（向后兼容：仍可传 nullptr）
    // Phase 1 Sprint 1b (S1b.T3): 新增 IInteractionBus* 可选注入参数（默认 nullptr 保持现有 11 测试零修改）
    // P1.T4 (2026-06-18): ToolRegistry& → IToolRegistry& (依赖倒置)
    NodeExecutor(IToolRegistry& tool_registry, ILLMProvider* llm_provider = nullptr,
                 IInteractionBus* bus = nullptr);

    // ADR-0019 §1.4 + Stage 4 Task 20: 依赖反转，注入 IParser 抽象
    // Phase 1 Sprint 1b (S1b.T3): 新增 IInteractionBus* 可选注入参数（默认 nullptr）
    // P1.T4: ToolRegistry& → IToolRegistry&
    NodeExecutor(IToolRegistry& tool_registry, ILLMProvider* llm_provider,
                 std::unique_ptr<IParser> parser,
                 IInteractionBus* bus = nullptr);

    // 执行一个节点，返回新的上下文
    // C12 §6: budget_checker 默认 noop，仅 YIELD CONTINUE 模式真正使用
    Context execute_node(Node* node, const Context& ctx, BudgetChecker budget_checker = default_budget_checker(),
                        std::stop_token token = {});
    void set_append_graphs_callback(AppendGraphsCallback cb) {
        append_graphs_callback_ = std::move(cb);
    }

    // Phase 3 (on_invalid: retry)：消费一次 LLM 调用预算（成功返回 true）。
    // 由 ExecutionSession 注入（→ budget_controller_->try_consume_llm_call()）；
    // 未注入时（独立 NodeExecutor）不做预算记账。
    using LlmCallConsumer = std::function<bool()>;
    void set_llm_call_consumer(LlmCallConsumer consumer) {
        llm_call_consumer_ = std::move(consumer);
    }

    // ADR-0031 (2026-07-31): 注入审批处理器（nullptr 跳过审批）
    // C4 Sprint 14 (Oracle ses_0ed4408faffeLv8VfrC0s5PzW7): 已废弃 — C4 起改用 set_tool_coordinator
    // Sprint 19: 参数类型 ApprovalHandler* → IApprovalHandler* (依赖抽象, ADR-0019 §1.4)
    [[deprecated("use set_tool_coordinator(ToolCoordinator*)")]]
    void set_approval_handler(IApprovalHandler* handler) { approval_handler_ = handler; }

    void set_session(ExecutionSession* session) { session_ = session; }

    // C4 Sprint 14 (Oracle ses_0ed4408faffeLv8VfrC0s5PzW7): 设置 ToolCoordinator
    // 优先级: tool_coordinator_ > approval_handler_ > direct call_tool()
    void set_tool_coordinator(ToolCoordinator* coordinator) {
      tool_coordinator_ = coordinator;
    }

    // ADR-0072 D1 阶段 B: stream 注入点 (raw pointer, no ownership, 与 set_tool_coordinator 一致)
    //
    // ⚠️ **所有权契约（Phase 2.3 明确化，接管 fix-stream-handle-sink-lifecycle）**：
    //   - NodeExecutor **不拥有** sink，也**不延长**其生命周期；
    //   - 调用方 MUST 保证 sink 在「含 `stream: true` 节点的整次执行」期间存活
    //     （典型做法：sink 是调用方栈上的对象，`execute_*` 返回后才析构）；
    //   - 执行结束后 MUST 调用 `set_stream_sink(nullptr)` 或确保 sink 不再被使用 ——
    //     否则下一次执行会写到已析构的对象（UAF）。
    //   - 当前**无生产调用方**（只有 `tests/test_stream_runtime.cpp` 注入栈对象）；
    //     若将来有跨执行的长生命周期消费者，应改为 `shared_ptr` 持有（届时再改签名）。
    void set_stream_sink(IStreamHandle* sink) { stream_sink_ = sink; }
    // 2026-12-10（stream-redaction-gate）：脱敏闸口。非拥有；默认 nullptr。
    void set_stream_redactor(IStreamRedactor* redactor) { stream_redactor_ = redactor; }

    // ADR-0097 D1/D3（E3）：子引擎契约上下文（**共享所有权**；nullptr = 未注入 ⇒ 宿主路径行为不变）
    //
    // 注入后本执行器承担三件事：
    // ① 工具面判定（非 `isolated` ⇒ 确定性拒绝，不静默回落）；
    // ② 拒绝原因归类（`no_policy` / `no_transport` / `denied_by_approval` / `denied_by_tool_face`）；
    // ③ 审计记录（拒绝与执行两个出口都写 ⇒ 「无 bus 不等于免审计」）。
    void set_subengine_context(std::shared_ptr<SubEngineRuntimeContext> ctx) {
        subengine_ctx_ = std::move(ctx);
    }

    // ADR-0099 D2/D3：宿主侧父审批传播载荷（空载荷 = 两轴都未显式注入 ⇒ 不传播）。
    // 由 `DSLEngine` → `SchedulerConfig` → `ExecutionSession` 透传（load-time 一次）。
    void set_parent_approval(const ParentApprovalPropagation& pp) {
        parent_approval_ = pp;
    }

    // ADR-0096 D4（run-ledger-subengine-wiring）：run 级单账本 + per-invocation 子引擎预算。
    // 未设置（nullptr）⇒ 旧 path 逐字不变。
    void set_run_ledger(std::shared_ptr<RunLedger> ledger) {
        run_ledger_ = std::move(ledger);
    }
    std::shared_ptr<RunLedger> run_ledger() const { return run_ledger_; }
    void set_subengine_budget(SubengineBudget* budget) { subengine_budget_ = budget; }
    SubengineBudget* subengine_budget() const { return subengine_budget_; }
private:
    // P1.T4: IToolRegistry& (依赖倒置, 通过 has_tool/call_tool/call_llm_tool 多态分派)
    IToolRegistry& tool_registry_;
    // C₁.2: ILLMProvider 接口注入点（可为 nullptr）
    ILLMProvider* llm_provider_;
    AppendGraphsCallback append_graphs_callback_;
    LlmCallConsumer llm_call_consumer_; // Phase 3: on_invalid retry 的额外 LLM 调用计入预算
    // ADR-0019 §1.4 + Stage 4 Task 20: 通过 IParser 抽象持有具体解析器
    std::unique_ptr<IParser> parser_;

    // Phase 1 Sprint 1b (S1b.T3): 非 owning 指针（生命周期短于 DSLEngine）；
    // 默认 nullptr 走原有静默路径，保持现有 11+ 测试零回归。
    IInteractionBus* bus_;

    ExecutionSession* session_{nullptr};

    // ADR-0031 (2026-07-31): 可选审批处理器（nullptr 表示跳过审批）
    // Sprint 19: ApprovalHandler* → IApprovalHandler* (依赖抽象, ADR-0019 §1.4)
    IApprovalHandler* approval_handler_{nullptr};
    std::atomic<size_t> tool_call_count_{0}; // 本 session 工具调用计数 (TSan: atomic 防 data race)

    // C4 Sprint 14 (Oracle ses_0ed4408faffeLv8VfrC0s5PzW7): ToolCoordinator 优先于 approval_handler_
    ToolCoordinator* tool_coordinator_{nullptr};

    // ADR-0072 D1 阶段 B: stream 注入点 (raw pointer, no ownership)
    IStreamHandle* stream_sink_{nullptr};
    // 2026-12-11（Q4①）：**同一 sink 同时只允许一个活动流** —— 消除「并行流式节点交错 +
    // 先结束者 close() 让后一节点后续 push 失效」。流式节点进入时独占，结束时释放（RAII）。
    std::mutex stream_gate_mu_;
    std::condition_variable stream_gate_cv_;
    bool stream_active_{false};
    IStreamRedactor* stream_redactor_{nullptr};  // 非拥有（2026-12-10）
    static constexpr size_t kStreamChunkSize = 64;

    // ADR-0097 D1/D3（E3）：子引擎契约上下文（共享所有权；nullptr = 宿主路径）
    std::shared_ptr<SubEngineRuntimeContext> subengine_ctx_;

    // ADR-0099 D2/D3：宿主侧父审批传播载荷（默认空 = 两轴都未显式注入 ⇒ 不传播）
    ParentApprovalPropagation parent_approval_;

    // ADR-0096 D4（run-ledger-subengine-wiring）：run 级单账本（经 ExecutionSession 注入；
    // 空 = 未挂账本 ⇒ 旧语义）。subengine_budget_ 非拥有（owner = ExecutionSession，per invocation）。
    std::shared_ptr<RunLedger> run_ledger_;
    SubengineBudget* subengine_budget_{nullptr};

    // ADR-0097 V3：同一 `tool_call_id`（调用点）重复进入审批只问一次、只审计一次；
    // 不同 key 互不去重（并发安全：互斥保护，不在持锁期间调审批回调）。
    // E3.5 AC-2（2026-12-25）：`in_flight` / `audit_in_flight` 占位 + cv 等待，
    // 消除 check-then-act 的 TOCTOU（并发同 key ⇒ 仍只问一次、只审计一次）。
    struct SubEngineCallMemo {
        bool decided = false;
        bool denied = false;
        DenialReason reason = DenialReason::not_registered;
        bool in_flight = false;         // 某线程正在做审批决定（decided 未定）
        bool audit_done = false;
        bool audit_failed = false;      // 某线程写审计失败（等待方同判 fail-closed，不重写）
        bool audit_in_flight = false;   // 某线程正在写审计记录
    };
    std::mutex subengine_memo_mu_;
    std::condition_variable subengine_memo_cv_;
    std::unordered_map<std::string, SubEngineCallMemo> subengine_memo_;

    // ADR-0097 D3：审计记录（拒绝 / 执行两个出口都写）
    // @return true = 写入成功；false = 写失败（调用方 MUST fail-closed）
    bool audit_tool_call(const std::string& tool_name, const char* policy_result,
                         const std::string& call_site_id);

    // ADR-0097 D3：拒绝出口 —— 写审计（写失败 ⇒ 审计写失败原因）+ 抛 typed 异常
    // （错误码由 `map_denial_to_error_code` 单点决定）
    [[noreturn]] void deny_tool_call(const std::string& tool_name, const std::string& node_path,
                                     DenialReason reason, const std::string& message);

    // 权限检查
    void check_permissions(const std::vector<std::string>& perms, const NodePath& node_path);

    // 内部执行方法，根据节点类型分发
    Context execute_start(const StartNode* node, const Context& ctx);
    Context execute_end(const EndNode* node, const Context& ctx);
    Context execute_assign(const AssignNode* node, const Context& ctx);
    // C₁.2: execute_llm_call 已删除（LLMCallNode 死代码，分发 switch 中无对应 case）
    // 2026-12-11：加 `token`（修「`execute_node` 收到 stop_token 却没传给 `execute_dsl_node`」的
    // **取消断链** —— `dsl_call` 的取消语义此前是断的）。
    Context execute_dsl_node(const DSLNode* node, const Context& ctx, std::stop_token token = {});
    Context execute_tool_call(const ToolCallNode* node, const Context& ctx);
    Context execute_resource(const ResourceNode* node, const Context& ctx);
    Context execute_generate_subgraph(const GenerateSubgraphNode* node, const Context& ctx);
    Context execute_assert(const AssertNode* node, const Context& ctx) ;
    // C12 Phase 5 Stage 1 Step 2 §3: YIELD/STREAM 节点执行 (NEXT/CONTINUE/STOP)
    Context execute_yield(const YieldNode* node, const Context& ctx, BudgetChecker budget_checker,
                         std::stop_token token = {});

    // Sprint 17 C.2: execute_tool_call helper methods
    bool handle_tool_errors(const ToolCallNode* node, const ToolResult& result);
    void process_output_keys(Context& new_context,
                              const std::vector<std::string>& output_keys,
                              const nlohmann::json& data);
    // 2026-12-10（stream-redaction-gate）：`counters` 由调用方建（回放决策需要读 offered/suppressed）。
    std::pair<ToolResult, Context> dispatch_to_tool(
        const std::string& tool_name, const std::string& node_path,
        const std::unordered_map<std::string, std::string>& args,
        std::stop_token token = {},
        // 2026-12-09：工具执行中的增量输出（空 = 不要增量）。只在调用线程上被调用。
        std::function<void(std::string)> stream_chunk = {},
        // 2026-12-10：闸口计数（调用方建 / 闸口写 / 调用方读 —— 回放决策在帧外依赖它）
        std::shared_ptr<StreamGateCounters> counters = nullptr);

public:
    // 工具分发入口（审计可见性）：`src/` 内部头，不是 `include/agenticdsl/` 的契约面。
    // 供 ADR-0092 组 B 的守卫直接驱动「元数据来源 + 无策略路径判定」两条路径。
    // 生产调用方仍只有 `execute_tool_call`（两条分支共用它）。
    std::pair<ToolResult, Context> dispatch_to_tool_for_test(
        const std::string& tool_name, const std::string& node_path,
        const std::unordered_map<std::string, std::string>& args,
        std::stop_token token = {}) {
      return dispatch_to_tool(tool_name, node_path, args, token);
    }

    // ADR-0023 v1.1 V1（AC-3 窄测试访问口）：直接驱动 handle_tool_errors 的权威源逻辑
    // （`handle_tool_errors` 是 private；不采用 private 成员宏提升手法 —— 见 AC-3）。
    bool handle_tool_errors_for_test(const ToolCallNode* node, const ToolResult& result) {
      return handle_tool_errors(node, result);
    }
};

} // namespace agenticdsl

#endif // AGENTICDSL_MODULES_EXECUTOR_NODE_EXECUTOR_H
