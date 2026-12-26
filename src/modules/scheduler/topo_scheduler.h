// modules/scheduler/include/scheduler/topo_scheduler.h
// P1.T4 (2026-06-18): ToolRegistry& → IToolRegistry& (依赖倒置, ADR-0019 §1.4)
#ifndef AGENTICDSL_MODULES_SCHEDULER_TOPO_SCHEDULER_H
#define AGENTICDSL_MODULES_SCHEDULER_TOPO_SCHEDULER_H

#include "core/types/context.h" // 引入 Context
#include "core/types/node.h"    // 引入 NodePath, Node
#include "core/types/budget.h"  // 引入 ExecutionBudget
#include "scheduler/execution_session.h" // 引入 ExecutionSession
// P1.T4: 改为 IToolRegistry 抽象 (不再拖入 common/tools/registry.h)
#include "agenticdsl/contract/itool_registry.h" // P1.T2: IToolRegistry 抽象接口
#include "modules/parser/markdown_parser.h" // 引入 ParsedGraph (std::vector<ParsedGraph> 需要完整类型)
// Sprint 19 D-8: PIMPL-lite — execution_session.h 不再拖入 trace_exporter.h, 但 get_last_traces() 内联
// 函数调用 TraceExporter::get_traces, 需在头文件可见完整类型
#include "modules/trace/trace_exporter.h"
// ResourceManager 前向声明 (Sprint 17 C.4: PIMPL-lite 解耦)
#include "agenticdsl/contract/ischeduler.h"  // ADR-0019 §1.4：实现 IScheduler 抽象接口
#include "common/policy/execution_policy.h" // ADR-0099 D2: ParentApprovalPropagation
#include <vector>
#include <memory> // For unique_ptr<Node>
#include <unordered_map>
#include <unordered_set>
#include <set>
#include <queue>
#include <optional>

namespace tf { class Executor; class Taskflow; class Task; }

namespace agenticdsl {

// C₁.3: 前向声明 ILLMProvider（避免循环 include）
class ILLMProvider;

// Sprint 19 (OpenSpec pimpl-node-executor-h): 改为 IApprovalHandler 抽象 (替代 ApprovalHandler)
class IApprovalHandler; // Sprint 19: 前向声明
class ToolCoordinator; // C4 Sprint 14 (ADR-0031 P3-P4): 前向声明
class ResourceManager; // Sprint 17 C.4: PIMPL-lite 解耦 (替代 include modules/scheduler/resource_manager.h)
class IStreamHandle;   // ADR-0072 D1 生产接线（change tool-execution-update-streaming）
class IStreamRedactor;  // 2026-12-10: 流式脱敏闸口

class TopoScheduler : public IScheduler {
public:
    struct Config {
        std::optional<ExecutionBudget> initial_budget;
        // Sprint 19: 改用 IApprovalHandler 抽象 (依赖倒置, ADR-0019 §1.4)
        IApprovalHandler* approval_handler{nullptr}; // ADR-0031 (2026-07-31): 审批处理器
        ToolCoordinator* tool_coordinator{nullptr}; // C4 Sprint 14 (ADR-0031 P3-P4): ToolCoordinator
        // tf-integration-coverage: tf::Executor worker 数注入
        // 0 = std::max(1u, std::thread::hardware_concurrency()) (与 Sprint 12 C2 现状一致)
        // 非 0 时作为 tf::Executor 确切线程数,使并发度测试可确定性
        size_t num_workers = 0;
        // Wave 2 P0 (2026-09-17): DSLEngine::run flag 透传
        int execution_flags{0};
        // ADR-0072 D1 生产接线：非 owning 可选流式出口（默认 nullptr = 关闭）
        IStreamHandle* stream_sink{nullptr};
        // 2026-12-10（stream-redaction-gate）：脱敏闸口（非拥有，默认 nullptr）
        IStreamRedactor* stream_redactor{nullptr};
        // ADR-0097 D1/D3: 子引擎契约上下文（共享所有权；nullptr = 未注入 ⇒ 宿主路径行为不变）
        std::shared_ptr<struct SubEngineRuntimeContext> subengine_ctx{nullptr};
        // ADR-0099 D2/D3: 宿主侧父审批传播载荷（空载荷 = 不传播）
        ::agenticdsl::ParentApprovalPropagation parent_approval{};
        // Add other config options if needed
        Config() = default;
    };

    // C₁.3 迁移：从 LlamaAdapter* 改为 ILLMProvider*
    // P1.T4 (2026-06-18): ToolRegistry& → IToolRegistry& (依赖倒置, ADR-0019 §1.4)
    TopoScheduler(Config config, IToolRegistry& tool_registry, ILLMProvider* llm_provider, const std::vector<ParsedGraph>* full_graphs_ = nullptr);

    void register_node(std::unique_ptr<Node> node) override;
    void build_dag() override;
    ExecutionResult execute(const Context& initial_context) override;

    enum class SchedulerState { RUNNING, YIELDED, COMPLETED, FAILED };
    SchedulerState get_scheduler_state() const { return scheduler_state_; }
    bool is_yielded() const { return scheduler_state_ == SchedulerState::YIELDED; }
    ExecutionResult resume_yield(const Context& updated_context);

    // Method for DSLEngine to call to add new graphs dynamically
    void append_dynamic_graphs(std::vector<ParsedGraph> new_graphs) override;

    // tf-integration-coverage: 测试用访问器 — 返回 parallel_executor_ 指针地址
    // 用于验证跨调用复用契约 (2.2 多调用复用)
    const void* get_parallel_executor_address_for_test() const {
        return parallel_executor_.get();
    }

    // C2 Day 1-2 (ADR-0030 V2): 并行 DAG 执行 — Taskflow tf::Executor 集成
    // 行为: 复用已构建的 DAG, 用 tf::Executor 并行派发无依赖节点
    // 兼容: 当前 execute() 仍串行执行, execute_parallel() 为可选优化
    ExecutionResult execute_parallel(const Context& initial_context);

    std::vector<TraceRecord> get_last_traces() const override {
        return session_.get_trace_exporter().get_traces();
    }

private:
    const std::vector<ParsedGraph>* full_graphs_ = nullptr;
    std::unique_ptr<ResourceManager> resource_manager_;
    ExecutionSession session_;
    std::vector<std::unique_ptr<Node>> all_nodes_;
    std::unordered_map<NodePath, Node*> node_map_;
    std::unordered_map<NodePath, std::vector<NodePath>> reverse_edges_;
    std::unordered_map<NodePath, std::vector<NodePath>> wait_for_dependents_;
    std::unordered_map<NodePath, int> in_degree_;
    std::queue<NodePath> ready_queue_;
    std::unordered_set<NodePath> executed_;
    // change 2026-12-09-fix-dsl-assert-jump-target：控制流明确绕过的节点。
    // finalize 判定用 `all − (executed ∪ skipped)`；未覆盖的未执行节点仍报 Unmet（不掩盖真实断链）。
    std::set<NodePath> skipped_;
    // 「仅经 on_failure 可达」的节点（hard in_degree == 0 且是某 assert 的 on_failure 目标）。
    // 它们 MUST NOT 作为初始根节点被 seed；assert 通过时整条分支被短路（design D3/D10）。
    std::set<NodePath> conditional_only_;
    std::vector<NodePath> call_stack_;
    SchedulerState scheduler_state_ = SchedulerState::RUNNING;
    Context yielded_context_;
    NodePath yielded_node_path_;
    //

    void register_resources();
    // Sprint 18 D-2: build_dag() 拆分 - wait_for 依赖解析 + ready_queue 填充
    void parse_node_wait_for_deps();
    void seed_initial_ready_queue();
    // Sprint 18 D-2.1: parse_node_wait_for_deps 内联 wait_for JSON 解析再拆分 (满足 ≤50 行)
    void collect_wait_for_deps(const nlohmann::json& wf, std::vector<NodePath>& deps) const;

    // Phase 5（5.2）：待注册的新动态图队列（append 入队；rebuild 增量注册后清空）。
    // 旧语义是「历史全量 + rebuild 里 assign(move) 不清空」⇒ 每次节点完成都触发全量重建。
    std::vector<ParsedGraph> dynamic_graphs_;
    // D5: 已注册动态图路径（永不清空 —— dynamic_graphs_ 注册后会清空，去重靠本集合）
    std::unordered_set<NodePath> registered_dynamic_paths_;
    //
    void load_graphs(const std::vector<std::unique_ptr<Node>>& nodes); // Helper for registration/building
    // Sprint 18 D-3: load_graphs 单节点处理 helper (注: 当前 load_graphs 仅 clone+register,
    // 无 JSON 解析; 实际 JSON → Node 解析由 MarkdownParser::create_node_from_json 处理。
    // 本 helper 适配当前数据结构签名, 未来若引入 JSON spec 可平滑迁移)
    std::unique_ptr<Node> parse_single_node_spec(const Node& node_spec, const std::string& graph_id);
    //
    std::optional<NodePath> current_fork_node_path_; // Path of the ForkNode currently being processed
    std::vector<NodePath> current_fork_branches_; // List of branches from the ForkNode
    std::vector<Context> current_fork_branch_results_; // Results from each executed branch
    size_t current_fork_branch_index_ = 0; // Index of the branch currently being executed
    bool is_executing_fork_branches_ = false; // Flag indicating if in branch execution mode
    std::string join_merge_strategy_ = "error_on_conflict"; // Strategy for the corresponding JoinNode
    std::vector<NodePath> join_wait_for_; // Dependencies for the JoinNode (if needed for complex scenarios, but basic impl uses all fork branches)
    std::optional<NodePath> current_join_node_path_; // Path of the JoinNode currently being processed
    // --- END v3.1 ---

    std::unique_ptr<tf::Executor> parallel_executor_;
    std::unique_ptr<tf::Taskflow> parallel_taskflow_;
    // tf-integration-coverage: 缓存 Config::num_workers 避免构造后丢失
    size_t config_num_workers_ = 0;

    // --- v3.1: Helper methods for Fork/Join ---
    void start_fork_simulation(const ForkNode* fork_node, const Context& fork_context_snapshot);
    void execute_fork_branches();
    // 2026-10-12-fork-join-dsl-completion-feedback D3: 返回值从 Context 扩展为
    // std::pair<Context, NodePath> (final_ctx + 分支最后执行节点路径), 供 execute_fork_branches
    // 调 update_successors 推进主调度器 consumer in_degree (branch→main completion feedback).
    std::pair<Context, NodePath> execute_single_branch(const NodePath& branch_path, const Context& initial_context);
    void finish_fork_simulation();
    void start_join_simulation(const JoinNode* join_node);
    void finish_join_simulation(Context& main_context);
    // Sprint 17 C.3: execute_single_branch helper methods
    NodePath find_branch_start_node(const NodePath& branch_path) const;
    auto init_branch_state(const NodePath& branch_path)
        -> std::tuple<std::queue<NodePath>, std::unordered_set<NodePath>,
                      std::unordered_map<NodePath, int>,
                      std::unordered_map<NodePath, std::vector<NodePath>>>;
    bool process_branch_end_node(Node* node, const NodePath& current_path,
                                  const NodePath& branch_path, const Context& current_ctx);

    // Sprint 7 Day 5: DagState (Oracle A + 4 纠正, 7 字段契约). nodes 是非拥有视图, 不要改 unique_ptr.
    struct DagState {
        std::unordered_map<NodePath, Node*> nodes;
        std::unordered_map<NodePath, std::vector<NodePath>> reverse_edges;
        std::unordered_map<NodePath, std::vector<NodePath>> wait_for_dependents;
        std::unordered_map<NodePath, int> in_degree;
        std::queue<NodePath> ready_queue;
        std::unordered_set<NodePath> executed;
        std::vector<ParsedGraph> dynamic_graphs;
    };

    std::optional<ExecutionResult> prepare_dag_state(DagState& state);
    // Sprint 18 D-4: execute_parallel 拆分 - tf::Executor 派发核心循环 (拆自 execute_parallel)
    ExecutionResult execute_dag_loop(DagState& state, const Context& context);
    nlohmann::json serialize_dag_state() const;
    void restore_dag_state(const nlohmann::json& j);
    // Sprint 18 D-5: DRY 化 execute() / execute_parallel() 重复的 7 行 state 迁移块
    void copy_dag_state_to(DagState& state) const;
    // Sprint 18 D-5.1: execute() 主 while 循环提取
    ExecutionResult run_main_loop(DagState& state, Context& context);
    // Sprint 18 reduce-topo-scheduler-complexity D-1: build_dag(DagState&) 重载已删除, 显式迁移到 execute_parallel()
    std::optional<ExecutionResult> resolve_dynamic_waits(
        Node* current_node, const NodePath& current_path, const Context& context, bool& can_execute);
    void process_fork_join(Node* current_node, Context& context);
    void rebuild_dynamic_graph(DagState& state);
    // Phase 5（5.2）增量注册 helpers：只处理新动态图节点的边/就绪队列
    void add_dynamic_edges_for_new_nodes(const std::vector<NodePath>& new_node_paths);
    void seed_incremental_ready_queue(const std::vector<NodePath>& new_node_paths,
                                      const std::vector<NodePath>& pending_old_queue);
    void handle_fork_branches_block();
    void handle_fork_node(Node* current_node, const Context& context);
    bool check_end_termination(Node* current_node, const NodePath& current_path);
    struct NodeLookupResult {
        NodePath path;
        Node* node;
    };
    std::variant<std::monostate, NodeLookupResult, ExecutionResult>
    dispatch_ready_nodes(DagState& state, const Context& context);
    ExecutionResult finalize_execution(DagState& state, const Context& context);
    std::optional<ExecutionResult> handle_node_completion(
        DagState& state, const NodeResult& result, Node* current_node, const NodePath& current_path);
    bool process_jump(const std::string& message, const NodePath& current_path);
    void update_successors(Node* current_node, const NodePath& current_path);
    // change 2026-12-09-fix-dsl-assert-jump-target（design D4/D5/D10）：
    //   跳转 = 分支短路。被短路节点记入 skipped_，其出边入度必须被消费，
    //   否则汇合点（a→merge / b→merge）永远不可达。
    std::set<NodePath> reachable_from(const NodePath& start) const;
    void release_out_edges(const NodePath& path);
    void expand_dead_closure(std::set<NodePath>& dead, const std::set<NodePath>& live) const;
    void add_conditional_targets(std::set<NodePath>& dead, const std::set<NodePath>& live) const;
    void expand_dead_fixpoint(std::set<NodePath>& dead, const std::set<NodePath>& live) const;
    void mark_skipped(const std::set<NodePath>& nodes);
    void skip_dead_on_failure_branch(const NodePath& root, const std::vector<NodePath>& live_roots);
};

} // namespace agenticdsl

#endif // AGENTICDSL_MODULES_SCHEDULER_TOPO_SCHEDULER_H
