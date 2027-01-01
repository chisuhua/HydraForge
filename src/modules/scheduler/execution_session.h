// modules/scheduler/include/scheduler/execution_session.h
#ifndef AGENTICDSL_MODULES_SCHEDULER_EXECUTION_SESSION_H
#define AGENTICDSL_MODULES_SCHEDULER_EXECUTION_SESSION_H

// Sprint 19 D-8: PIMPL-lite 解耦 — 移除 6 个 `modules/` include + 1 个同模块
// `resource_manager.h`, 完整类型移到 execution_session.cpp。前向声明 + unique_ptr
// 模式与 Sprint 18 D.7 (library_loader.h) / Sprint 17 C.4 (topo_scheduler.h) 一致。
#include "core/types/context.h"
#include "core/types/node.h"
#include "core/types/budget.h"
#include "core/types/tool_result.h" // ADR-0094 D3: 嵌套 ExecutionResult 的 error_code（additive）
// P1.T4: 改为 IToolRegistry 抽象 (不再拖入 common/tools/registry.h)
#include "agenticdsl/contract/itool_registry.h" // P1.T2: IToolRegistry 抽象接口
// Sprint 19 (OpenSpec pimpl-node-executor-h): 改用 IApprovalHandler 抽象
// (与 NodeExecutor::set_approval_handler(IApprovalHandler*) 对齐)
#include "agenticdsl/policy/iapproval_handler.h"
#include <optional>
#include <vector>
#include <memory>
#include <functional> // For std::function (callback)
#include <unordered_map>
#include <unordered_set>
#include <map> // C10 Phase 5 Stage 1 Step 0: module_states_ per-module json persistence
#include <mutex> // C12 Phase 5 Stage 1 Step 2: yield_mutex_ 字段级锁
#include <string>

namespace agenticdsl {

class DSLEngine; // Forward declaration
class ILLMProvider; // C₁.3: 前向声明 ILLMProvider
class ToolCoordinator; // C4 Sprint 14 (ADR-0031 P3-P4): 前向声明
// ADR-0096 D4（run-ledger-subengine-wiring）：ledger 与 per-invocation 子引擎预算适配器
class RunLedger;          // 定义见 common/runtime/run_ledger.h
struct SubengineBudget;   // 定义见 common/runtime/run_ledger.h

// C12 Phase 5 Stage 1 Step 2: YieldNode 暂停状态结构
// (OpenSpec change 2026-07-03-phase5-stage1-step2-yield-stream §4)
struct YieldState {
    std::string module_path;          // 模块路径 (YieldNode 触发暂停时所在)
    nlohmann::json resume_context;    // DAG state 快照 (ready_queue + in_degree, Oracle Risk 8 mitigation)

    YieldState() = default;
    YieldState(std::string path, nlohmann::json ctx)
        : module_path(std::move(path)), resume_context(std::move(ctx)) {}
};

// C12 Phase 5 Stage 1 Step 2 §6.0: CONTINUE 模式超预算异常类型
// 携带已消费 token 片段 (Oracle Risk 11 mitigation, 避免空结果丢弃)
struct BudgetExceededException : public std::exception {
    std::vector<std::string> consumed_tokens;  // 已消费 token 片段 (Oracle Risk 11)
    std::string message;

    explicit BudgetExceededException(std::string msg, std::vector<std::string> tokens = {})
        : consumed_tokens(std::move(tokens)), message(std::move(msg)) {}

    [[nodiscard]] const char* what() const noexcept override {
        return message.c_str();
    }
};

// Sprint 19 D-8: PIMPL-lite 前向声明 7 类 (完整类型在 execution_session.cpp)
class ContextEngine;
class BudgetController;
class TraceExporter;
class NodeExecutor;
class MarkdownParser;
class StandardLibraryLoader;
class ResourceManager;
class IStreamHandle;  // ADR-0072 D1 生产接线（change tool-execution-update-streaming）

//
// ExecutionSession 封装了单次执行的所有状态和逻辑
class ExecutionSession {
public:

    using AppendGraphsCallback = std::function<void(std::vector<ParsedGraph>)>;

    // C₁.3 迁移：从 LlamaAdapter* 改为 ILLMProvider*
    // P1.T4 (2026-06-18): ToolRegistry& → IToolRegistry& (依赖倒置)
    ExecutionSession(
        const std::string& session_id,  // C11: Session 标识
        std::optional<ExecutionBudget> initial_budget,
        IToolRegistry& tool_registry,
        ILLMProvider* llm_provider,
        ResourceManager& resource_manager, // ← 新增参数
        const std::vector<ParsedGraph>* full_graphs, // ← 新增：指向完整图集
        int execution_flags, // Wave 2 P0: ExecutionFlag 透传 (0 = None)
        AppendGraphsCallback append_graphs_callback = nullptr // New parameter
    );

    // Sprint 19 D-8: PIMPL-lite 要求 unique_ptr 不完整类型成员的析构 out-of-line
    ~ExecutionSession();

    // 执行一个节点，并处理预算、快照、Trace
    struct ExecutionResult {
        Context new_context;
        bool success;
        std::string message;
        std::optional<NodePath> snapshot_key; // 如果触发了快照
        std::optional<NodePath> paused_at; // 如果暂停在 LLM 调用
        bool terminated_by_budget = false; // D3: max_subgraph_depth 耗尽 → 优雅收尾
        std::optional<ErrorCode> error_code; // ADR-0094 D3: 仅预算耗尽 / 未注册工具（其余 nullopt）
        // ADR-0023 v1.1 V1：wire code 字符串载体（append-only；默认 nullopt）
        std::optional<std::string> wire_error_code = std::nullopt;
    };

    ExecutionResult execute_node(Node* node, const Context& initial_context);
    void check_and_requeue_dynamic_deps(const std::unordered_set<NodePath>& newly_executed_nodes);

    // 检查预算是否超限
    bool is_budget_exceeded() const;

    // 获取 Trace 导出器
    const TraceExporter& get_trace_exporter() const;

    // 获取预算控制器
    const BudgetController& get_budget_controller() const;

    // 获取上下文引擎
    const ContextEngine& get_context_engine() const;
    const std::unordered_map<NodePath, std::vector<NodePath>>& get_pending_dynamic_deps() const { return pending_dynamic_deps_; }
    const std::unordered_map<NodePath, nlohmann::json>& get_dynamic_wait_for_expressions() const { return dynamic_wait_for_expressions_; }

    // C10 Phase 5 Stage 1 Step 0: per-module lazy-init json persistence
    // dsl_call 调用间共享模块状态 (如 prefix_cache 累计 token 统计)
    nlohmann::json& ensure_module_state(const std::string& module_path);
    const nlohmann::json* get_module_state(const std::string& module_path) const;
    bool has_module_state(const std::string& module_path) const;

    // C11: Session 标识与 per-run 变量访问器
    const std::string& get_session_id() const { return session_id_; }
    nlohmann::json& get_session_vars() { return session_vars_; }
    const nlohmann::json& get_session_vars() const { return session_vars_; }

    // C12 Phase 5 Stage 1 Step 2 §4: pending_yield_ atomic accessors
    // 跨线程安全: 字段级 yield_mutex_ (Oracle Risk 10 mitigation, 非 ExecutionSession 整体锁)
    void set_pending_yield(YieldState state);
    [[nodiscard]] std::optional<YieldState> get_pending_yield() const;
    void clear_pending_yield();

    // ADR-0031 (2026-07-31): 注入审批处理器（透传到 NodeExecutor）
    // Sprint 19: 参数类型 ApprovalHandler* → IApprovalHandler* (依赖抽象, ADR-0019 §1.4)
    // Sprint 19 D-8: 透传逻辑移到 .cpp (node_executor_ 是 unique_ptr 不完整类型)
    void set_approval_handler(IApprovalHandler* handler);

    // C4 Sprint 14 (ADR-0031 P3-P4): 注入 ToolCoordinator（透传到 NodeExecutor）
    // Sprint 19 D-8: 透传逻辑移到 .cpp (node_executor_ 是 unique_ptr 不完整类型)
    void set_tool_coordinator(ToolCoordinator* coordinator);

    // ADR-0072 D1 生产接线：可选流式出口（透传到 NodeExecutor；默认不注入 ⇒ 行为不变）
    void set_stream_sink(IStreamHandle* sink);
    // 2026-12-10：流式脱敏闸口（与 sink 并列；默认 nullptr ⇒ 行为不变，除 fail-closed 格）
    void set_stream_redactor(IStreamRedactor* redactor);

    // ADR-0097 D1/D3（E3）：子引擎契约上下文（**共享所有权**；透传到 NodeExecutor）
    // 未注入（nullptr）⇒ 执行层完全走宿主路径（行为不变）。
    void set_subengine_context(std::shared_ptr<struct SubEngineRuntimeContext> ctx);

    // ADR-0099 D2/D3：宿主侧父审批传播载荷（透传到 NodeExecutor；默认空 ⇒ 不传播）
    void set_parent_approval(const ParentApprovalPropagation& pp);

private:
    ResourceManager& resource_manager_; // ← 成员引用 (PIMPL-lite 后保持)
    IToolRegistry& tool_registry_; // Phase 2 prompt 注入: available_tools 来源（既有注册表，不拥有）
    // Sprint 19 D-8: PIMPL-lite 模式 — 4 个值成员改为 unique_ptr (PIMPL 间接持有)
    std::unique_ptr<ContextEngine> context_engine_;
    std::unique_ptr<BudgetController> budget_controller_;
    std::unique_ptr<TraceExporter> trace_exporter_;
    std::unique_ptr<NodeExecutor> node_executor_;
    // ADR-0096 D4（run-ledger-subengine-wiring）：run 级单账本（经 RunScopeProvider 载体取得）
    // 与 per-invocation 子引擎预算适配器（从 /__meta__ execution_budget 映射三轴）。
    std::shared_ptr<RunLedger> run_ledger_;
    std::shared_ptr<SubengineBudget> subengine_budget_;
    const std::vector<ParsedGraph>* full_graphs_; // ← 指向完整图集
    std::vector<NodePath> call_stack_; // 用于 soft end
    std::map<std::string, nlohmann::json> module_states_; // C10 Phase 5 Step 0: per-module lazy state
    // C12 Phase 5 Stage 1 Step 2 §4: pending yield state (YieldNode NEXT 模式触发)
    std::optional<YieldState> pending_yield_;
    // C12 Phase 5 Stage 1 Step 2 §6b.1: 字段级 mutex (mutable 用于 const accessor)
    mutable std::mutex yield_mutex_;
    std::string session_id_;              // C11: Session 标识
    nlohmann::json session_vars_;         // C11: per-run Session 变量 (json)
    int execution_flags_ = 0;             // Wave 2 P0: ExecutionFlag 值透传
    std::unordered_map<NodePath, std::vector<NodePath>> pending_dynamic_deps_; // NodePath -> [list of unresolved deps]
    std::unordered_map<NodePath, nlohmann::json> dynamic_wait_for_expressions_; // NodePath -> original wait_for expression
    AppendGraphsCallback append_graphs_callback_; // Callback for dynamic graphs

    //Context execute_generate_subgraph_with_callback(const GenerateSubgraphNode* node, const Context& ctx);
    nlohmann::json build_available_subgraphs_context() const;
    nlohmann::json build_available_tools_context() const;   // Phase 2: IToolRegistry::list_metadata()
    nlohmann::json build_last_generated_context() const;    // Phase 2: TraceExporter 最近成功的 generate_subgraph
    nlohmann::json build_remaining_budget_context() const;  // Phase 2: BudgetController 的 ExecutionBudget
    std::string inject_subgraphs_into_prompt(const std::string& base_prompt, const Context& context) const;

    // Helper to determine if snapshot is needed for a node type
    bool needs_snapshot(Node* node) const;
    std::vector<NodePath> parse_dynamic_wait_for(const nlohmann::json& expr, const Context& ctx);
friend class TopoScheduler; // Grant TopoScheduler access to private members
};

} // namespace agenticdsl

#endif // AGENTICDSL_MODULES_SCHEDULER_EXECUTION_SESSION_H