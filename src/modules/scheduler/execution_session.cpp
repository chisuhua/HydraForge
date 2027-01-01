// modules/scheduler/src/execution_session.cpp
#include "scheduler/execution_session.h"
// Sprint 19 D-8: PIMPL-lite — 完整类型移至 .cpp (header 仅前向声明)
#include "modules/context/context_engine.h"
#include "modules/budget/budget_controller.h"
#include "modules/trace/trace_exporter.h"
#include "modules/executor/node_executor.h"
#include "modules/parser/markdown_parser.h"
#include "modules/library/library_loader.h"
#include "resource_manager.h"
#include "common/llm/llm_types.h" // C₁.3: 需要完整 ILLMProvider 定义
#include "common/llm/run_scope_provider.h" // ADR-0096 D4: ledger 载体（RunScopeProvider::run_ledger）
#include "common/runtime/run_ledger.h"     // ADR-0096 D4: RunLedger / SubengineBudget
#include "common/utils/template_renderer.h" // 引入 InjaTemplateRenderer (for Trace context delta)
// Wave 2 P0: has_autonomous_flag helper
#include "agenticdsl/core/types/execution_flag.h"
//#include "agenticdsl/llm/prompt_builder.h" // 引入 PromptBuilder
#include <stdexcept>
#include <algorithm> // For std::find

namespace agenticdsl {

// C₁.3 迁移：从 LlamaAdapter* 改为 ILLMProvider*
// P1.T4 (2026-06-18): ToolRegistry& → IToolRegistry& (依赖倒置)
// Sprint 19 D-8: PIMPL-lite — 4 个值成员改用 make_unique 构造
ExecutionSession::ExecutionSession(
    const std::string& session_id,
    std::optional<ExecutionBudget> initial_budget,
    IToolRegistry& tool_registry,
    ILLMProvider* llm_provider,
    ResourceManager& resource_manager, // ← 新增
    const std::vector<ParsedGraph>* full_graphs,
    int execution_flags,
    AppendGraphsCallback append_graphs_callback)
    : session_id_(session_id),
      resource_manager_(resource_manager), // ← 初始化 (引用)
      tool_registry_(tool_registry), // Phase 2: available_tools 注入来源
      execution_flags_(execution_flags), // Wave 2 P0: 存储 flag
      context_engine_(std::make_unique<ContextEngine>()),
      budget_controller_(std::make_unique<BudgetController>(std::move(initial_budget))),
      trace_exporter_(std::make_unique<TraceExporter>()),
      node_executor_(std::make_unique<NodeExecutor>(tool_registry, llm_provider)),
      full_graphs_(full_graphs),
      append_graphs_callback_(std::move(append_graphs_callback)) { // Store callback

    node_executor_->set_append_graphs_callback(append_graphs_callback_);
    // ADR-0096 D4（run-ledger-subengine-wiring）：ledger 载体 = RunScopeProvider（design D1）。
    // 挂账本时：三轴准入走 RunLedger::admit(kind, &subengine_budget_)（design D4 合并规则）；
    // 未挂账本 ⇒ 旧 path 逐字不变（局部 ExecutionBudget 计数器）。
    if (llm_provider != nullptr) {
        if (auto* rsp = dynamic_cast<RunScopeProvider*>(llm_provider)) {
            run_ledger_ = rsp->run_ledger();
        }
    }
    if (run_ledger_) {
        // 适配器：/__meta__ execution_budget（ExecutionBudget）→ SubengineBudget，三轴全部映射。
        // owner = ExecutionSession（per invocation）；生命周期 = 本 session。
        if (const auto& b = budget_controller_->get_budget(); b.has_value()) {
            subengine_budget_ = std::make_shared<SubengineBudget>();
            subengine_budget_->max_llm_calls = b->max_llm_calls;
            subengine_budget_->max_nodes = b->max_nodes;
            subengine_budget_->max_subgraph_depth = b->max_subgraph_depth;
        }
        node_executor_->set_run_ledger(run_ledger_);
        node_executor_->set_subengine_budget(subengine_budget_.get());
    }
    // Phase 3 (on_invalid: retry): 重试的额外 LLM 调用也计入 max_llm_calls。
    // ADR-0096 D4 合并规则：挂账本时 consumer 走 ledger->admit（局部计数器不再扣，避免双扣）；
    // 未挂账本 ⇒ 旧 path 逐字不变。
    node_executor_->set_llm_call_consumer([this]() {
        if (run_ledger_) {
            return !run_ledger_->admit("llm_call", subengine_budget_.get()).hit;
        }
        return budget_controller_->try_consume_llm_call();
    });
    if (initial_budget.has_value()) {
        size_t max_snapshots = (initial_budget->max_snapshots >= 0)
            ? static_cast<size_t>(initial_budget->max_snapshots) : 10;
        context_engine_->set_snapshot_limits(max_snapshots, initial_budget->snapshot_max_size_kb);
    } else {
        context_engine_->set_snapshot_limits(10, 512); // dev default
    }
}

// Sprint 19 D-8: PIMPL-lite — 析构 out-of-line (unique_ptr 不完整类型要求)
// 完整类型 (ContextEngine/BudgetController/TraceExporter/NodeExecutor) 在此翻译单元可见,
// 编译器可在 unique_ptr<X>::~unique_ptr() 完整实例化, 无 "incomplete type" 错误。
ExecutionSession::~ExecutionSession() = default;

// C10 Phase 5 Stage 1 Step 0: per-module lazy-init json state
nlohmann::json& ExecutionSession::ensure_module_state(const std::string& module_path) {
    auto it = module_states_.find(module_path);
    if (it == module_states_.end()) {
        it = module_states_.emplace(module_path, nlohmann::json::object()).first;
    }
    return it->second;
}

const nlohmann::json* ExecutionSession::get_module_state(const std::string& module_path) const {
    auto it = module_states_.find(module_path);
    return (it != module_states_.end()) ? &it->second : nullptr;
}

bool ExecutionSession::has_module_state(const std::string& module_path) const {
    return module_states_.find(module_path) != module_states_.end();
}

// C12 Phase 5 Stage 1 Step 2 §4 + §6b: pending_yield_ atomic accessors
// 跨线程安全: 字段级 yield_mutex_ (Oracle Risk 10 mitigation)
void ExecutionSession::set_pending_yield(YieldState state) {
    std::lock_guard<std::mutex> lock(yield_mutex_);
    pending_yield_ = std::move(state);
}

std::optional<YieldState> ExecutionSession::get_pending_yield() const {
    std::lock_guard<std::mutex> lock(yield_mutex_);
    return pending_yield_;
}

void ExecutionSession::clear_pending_yield() {
    std::lock_guard<std::mutex> lock(yield_mutex_);
    pending_yield_.reset();
}

// Sprint 19 D-8: PIMPL-lite — set_approval_handler / set_tool_coordinator 透传逻辑
// 移到 .cpp (header 中 node_executor_ 是 unique_ptr<不完整类型>, 不可在 header 解引用)。
void ExecutionSession::set_approval_handler(IApprovalHandler* handler) {
    if (node_executor_) {
        node_executor_->set_approval_handler(handler);
    }
}

void ExecutionSession::set_tool_coordinator(ToolCoordinator* coordinator) {
    if (node_executor_) {
        node_executor_->set_tool_coordinator(coordinator);
    }
}

void ExecutionSession::set_stream_redactor(IStreamRedactor* redactor) {
    if (node_executor_) {
        node_executor_->set_stream_redactor(redactor);
    }
}

void ExecutionSession::set_stream_sink(IStreamHandle* sink) {
    if (node_executor_) {
        node_executor_->set_stream_sink(sink);
    }
}

// ADR-0097 D1/D3（E3）：子引擎契约上下文 → NodeExecutor（工具面 / 审批面 / 审计 sink）
void ExecutionSession::set_subengine_context(std::shared_ptr<SubEngineRuntimeContext> ctx) {
    if (node_executor_) {
        node_executor_->set_subengine_context(std::move(ctx));
    }
}

// ADR-0099 D2/D3：宿主父审批传播载荷 → NodeExecutor
void ExecutionSession::set_parent_approval(const ParentApprovalPropagation& pp) {
    if (node_executor_) {
        node_executor_->set_parent_approval(pp);
    }
}

nlohmann::json ExecutionSession::build_available_subgraphs_context() const {
    nlohmann::json libs = nlohmann::json::array();

    // 1. 静态标准库（/lib/**）
    auto& loader = StandardLibraryLoader::instance();
    for (const auto& entry : loader.get_available_libraries()) {
        if (entry.is_subgraph) {
            nlohmann::json lib;
            lib["path"] = entry.path;
            if (entry.output_schema && !entry.output_schema->is_null()) {
                lib["signature"] = {
                    {"outputs", entry.output_schema}
                };
            }
            lib["permissions"] = entry.permissions;
            lib["stability"] = "stable";
            libs.push_back(std::move(lib));
        }
    }

    // 2. 动态生成子图（/dynamic/**）
    if (full_graphs_) {
        for (const auto& graph : *full_graphs_) {
            if (graph.path.rfind("/dynamic/", 0) == 0 && graph.output_schema && !graph.output_schema->is_null()) {
                nlohmann::json lib;
                lib["path"] = graph.path;
                lib["signature"] = {
                    {"outputs", graph.output_schema}
                };
                lib["permissions"] = graph.permissions;
                lib["stability"] = "dynamic";
                libs.push_back(std::move(lib));
            }
        }
    }

    return libs;
}

nlohmann::json ExecutionSession::build_available_tools_context() const {
    // Phase 2（design D5）：可用工具 = 既有 IToolRegistry 的函数工具面（不新造状态）。
    nlohmann::json tools = nlohmann::json::array();
    for (const auto& [name, meta] : tool_registry_.list_metadata()) {
        nlohmann::json entry;
        entry["name"] = name;
        entry["description"] = meta.description;
        if (meta.input_schema.has_value()) {
            entry["input_schema"] = *meta.input_schema;
        }
        tools.push_back(std::move(entry));
    }
    return tools;
}

nlohmann::json ExecutionSession::build_last_generated_context() const {
    // Phase 2（design D5）：上一轮生成结果 = TraceExporter 里最近一条已成功的
    // generate_subgraph 记录的 context_delta（即该节点写入的 output_keys[0] → 生成路径）。
    // 过滤 `__` 内部键（如 __rendered_prompt__）。无记录 ⇒ null。
    nlohmann::json last = nullptr;
    const std::string gen_type = std::to_string(static_cast<int>(NodeType::GENERATE_SUBGRAPH));
    for (const auto& rec : trace_exporter_->get_traces()) {
        if (rec.type != gen_type || rec.status != "success") continue;
        if (!rec.context_delta.is_object()) continue;
        nlohmann::json delta = nlohmann::json::object();
        for (auto it = rec.context_delta.begin(); it != rec.context_delta.end(); ++it) {
            if (it.key().rfind("__", 0) == 0) continue;
            delta[it.key()] = it.value();
        }
        if (!delta.empty()) last = std::move(delta);
    }
    return last;
}

nlohmann::json ExecutionSession::build_remaining_budget_context() const {
    // Phase 2（design D5）：剩余预算 = 既有 ExecutionBudget 的 max - used。
    // max < 0（无限制）或无预算 ⇒ null。
    nlohmann::json out = {
        {"subgraph_depth_left", nullptr},
        {"llm_calls_left", nullptr},
        {"nodes_left", nullptr},
    };
    const auto& budget = budget_controller_->get_budget();
    if (!budget.has_value()) return out;
    auto left = [](int max, int used) -> nlohmann::json {
        if (max < 0) return nullptr;
        int remaining = max - used;
        return remaining > 0 ? remaining : 0;
    };
    out["subgraph_depth_left"] = left(budget->max_subgraph_depth, budget->subgraph_depth_used.load());
    out["llm_calls_left"] = left(budget->max_llm_calls, budget->llm_calls_used.load());
    out["nodes_left"] = left(budget->max_nodes, budget->nodes_used.load());
    return out;
}

std::string ExecutionSession::inject_subgraphs_into_prompt(
    const std::string& base_prompt,
    const Context& context) const {
    Context ctx = context;
    ctx["available_subgraphs"] = build_available_subgraphs_context();
    ctx["available_tools"] = build_available_tools_context();
    ctx["last_generated"] = build_last_generated_context();
    ctx["remaining_budget"] = build_remaining_budget_context();
    return InjaTemplateRenderer::render(base_prompt, ctx);
}


ExecutionSession::ExecutionResult ExecutionSession::execute_node(Node* node, const Context& initial_context) {
    ExecutionResult result;
    result.success = true;
    result.message = "Node executed successfully";

    Context context_with_resources = initial_context;
    auto resources_ctx = resource_manager_.get_resources_context(); // ← 需要 ExecutionSession 持有 resource_manager_
    if (!resources_ctx.empty()) {
        context_with_resources["resources"] = std::move(resources_ctx);
    }

    // C10 Phase 5 Stage 1 Step 0: inject module_states_ for dsl_call access
    // 将 per-module 持久化状态序列化为 context 键, dsl_call 内部可引用/修改后由下方同步回
    nlohmann::json module_states_json = nlohmann::json::object();
    for (const auto& [path, state] : module_states_) {
        module_states_json[path] = state;
    }
    context_with_resources["__module_states__"] = std::move(module_states_json);

    // v3.1: Check for snapshot trigger BEFORE execution
    bool snapshot_needed = needs_snapshot(node);
    if (snapshot_needed) {
        context_engine_->save_snapshot(node->path, context_with_resources); // Snapshot *before* execution
        result.snapshot_key = node->path;
    }

    // 1. 检查预算
    // ADR-0096 D4（run-ledger-subengine-wiring）合并规则：
    //   挂账本 ⇒ RunLedger::admit(kind, &subengine_budget_) 为唯一准入（局部 ExecutionBudget
    //   计数器不再扣，避免双扣）；未挂账本 ⇒ 旧 path 逐字不变。
    if (node->type == NodeType::DSL_CALL) {
        // 挂账本时 llm_call 轴由真实响应点（ProviderLLMTool.admit/submit）记账 ⇒ 此处不重复扣；
        // 未挂账本 ⇒ 旧局部计数器。
        if (run_ledger_) {
            // no-op (admission at response point)
        } else if (!budget_controller_->try_consume_llm_call()) {
            result.success = false;
            result.message = "Budget exceeded: LLM call limit reached";
            result.error_code = ErrorCode::BudgetExhausted;
            return result;
        }
    }
    if (node->type == NodeType::GENERATE_SUBGRAPH) {
        // dsl-generator-loop-hardening 第一阶段第 4 项：生成调用也是 LLM 调用 ⇒ 计入 max_llm_calls。
        // 旧行为：GENERATE_SUBGRAPH 只消耗 subgraph depth，生成循环不受 max_llm_calls 约束（成本失控）。
        // 挂账本 ⇒ ledger->admit("llm_call", &sub) 为 attempt 0 的准入（重试 attempt>0 走
        // llm_call_consumer_ → admit）；未挂账本 ⇒ 旧局部计数器。
        if (!run_ledger_) {
            if (!budget_controller_->try_consume_llm_call()) {
                result.success = false;
                result.message = "Budget exceeded: LLM call limit reached (generate_subgraph)";
                result.error_code = ErrorCode::BudgetExhausted;
                return result;
            }
        } else if (run_ledger_->admit("llm_call", subengine_budget_.get()).hit) {
            result.success = false;
            result.message = "Budget exceeded: LLM call limit reached (generate_subgraph)";
            result.error_code = ErrorCode::BudgetExhausted;
            return result;
        }
        const bool depth_denied = run_ledger_
            ? run_ledger_->admit("subgraph_depth", subengine_budget_.get()).hit
            : !budget_controller_->try_consume_subgraph_depth();
        if (depth_denied) {
            // D3（dsl-generator-loop-hardening）：深度上限是「循环边界」，不是故障 ⇒
            // 优雅收尾（success=true + terminated_by_budget），让元循环以预算耗尽自然结束，
            // 而不是整个 run 失败（旧行为 = "Budget exceeded: Subgraph depth limit reached" + Unmet）。
            if (run_ledger_) {
                // admit→早退：释放未消费的 llm_call 预约（不双扣 / 不泄漏）。
                run_ledger_->release("llm_call", subengine_budget_.get());
            }
            result.success = true;
            result.terminated_by_budget = true;
            result.error_code = ErrorCode::BudgetExhausted;
            result.message = "Budget exhausted: subgraph depth limit reached (terminated_by_budget)";
            return result;
        }
    }
    const bool node_denied = run_ledger_
        ? run_ledger_->admit("node", subengine_budget_.get()).hit
        : !budget_controller_->try_consume_node();
    if (node_denied) {
        if (run_ledger_) {
            // admit→早退：释放本节点已占的未消费预约（llm_call / subgraph_depth）。
            if (node->type == NodeType::GENERATE_SUBGRAPH) {
                run_ledger_->release("llm_call", subengine_budget_.get());
                run_ledger_->release("subgraph_depth", subengine_budget_.get());
            }
        }
        result.success = false;
        result.message = "Budget exceeded: Node limit reached";
        result.error_code = ErrorCode::BudgetExhausted;
        return result;
    }

    // 2. 记录 Trace 开始
    nlohmann::json initial_ctx_json = context_with_resources;
    trace_exporter_->on_node_start(node->path, node->type, initial_ctx_json, budget_controller_->get_budget());

    // 3. 执行节点
    try {
        // 统一执行路径
        BudgetChecker yield_checker = [this]() { return !budget_controller_->exceeded(); };

        auto execution_result = context_engine_->execute_with_snapshot(
            [this, node, yield_checker](const Context& ctx) {
                if (node->type == NodeType::GENERATE_SUBGRAPH) {
                    const GenerateSubgraphNode* gsn = static_cast<const GenerateSubgraphNode*>(node);
                    std::string rendered_prompt = this->inject_subgraphs_into_prompt(gsn->prompt_template, ctx);
                    Context new_ctx = ctx;
                    new_ctx["__rendered_prompt__"] = rendered_prompt;
                    return node_executor_->execute_node(node, new_ctx, yield_checker);
                }
                return node_executor_->execute_node(node, ctx, yield_checker);
            },
            context_with_resources,
            snapshot_needed,
            node->path
        );

        result.new_context = std::move(execution_result.new_context);
        result.snapshot_key = execution_result.snapshot_key;

        // C10: sync module_states_ changes back from context after dsl_call
        if (result.new_context.contains("__module_states__") && result.new_context["__module_states__"].is_object()) {
            for (auto it = result.new_context["__module_states__"].begin();
                 it != result.new_context["__module_states__"].end(); ++it) {
                module_states_[it.key()] = it.value();
            }
        }

        // C12 §5: YIELD 后处理 — 标记 pending_yield_ + paused_at (TopoScheduler 据此挂起主循环)
        if (node->type == NodeType::YIELD && result.new_context.contains("__yield_mode__")) {
            YieldState ys;
            ys.module_path = node->path;
            ys.resume_context = nlohmann::json::object();
            set_pending_yield(std::move(ys));
            result.paused_at = node->path;
        }

        // --- v3.1: Check for LLM Call Pause ---
        // Wave 2 P0: Autonomous 模式跳过 paused_at, 让 loop 继续执行后续节点
        if (node->type == NodeType::DSL_CALL) {
             if (!has_autonomous_flag(execution_flags_)) {
                 result.paused_at = node->path;
             }
        }

    } catch (const std::exception& e) {
        result.success = false;
        result.message = std::string("Node execution failed: ") + e.what();
        // ADR-0094 D3：typed 异常分类（不嗅探 message）；其余失败保持 nullopt。
        // ADR-0097 D3：拒绝原因 → 错误码走**单点映射**（ToolNotRegisteredError 亦派生自
        // ToolCallDeniedError ⇒ 既有语义不变）。
        if (const auto* denied = dynamic_cast<const ToolCallDeniedError*>(&e)) {
            result.error_code = map_denial_to_error_code(denied->reason());
        } else if (const auto* wired = dynamic_cast<const ToolFailureWireError*>(&e)) {
            // ADR-0023 v1.1 V1 (b wire-only)：只写 wire_error_code，不写 typed error_code。
            // 保持 is_retryable() 语义不变（R2）；error_code.has_value()==false 是实现隔离断言。
            if (!wired->wire_error_code().empty()) {
                result.wire_error_code = wired->wire_error_code();
            }
        }
        // DSL_CALL nodes that fail (e.g., LLM unavailable) should pause so caller can supply content
        // Wave 2 P0 (Oracle M1): 同样 guard catch 块 — Autonomous 模式跳过暂停
        if (node->type == NodeType::DSL_CALL) {
            if (!has_autonomous_flag(execution_flags_)) {
                result.paused_at = node->path;
            }
        }
    }

    // 4. 记录 Trace 结束
    nlohmann::json final_ctx_json = result.new_context;
    trace_exporter_->on_node_end(
        node->path,
        result.success ? "success" : "failed",
        result.success ? std::nullopt : std::make_optional(result.message),
        initial_ctx_json,
        final_ctx_json,
        result.snapshot_key,
        budget_controller_->get_budget()
    );

    return result;
}
void ExecutionSession::check_and_requeue_dynamic_deps(const std::unordered_set<NodePath>& newly_executed_nodes) {
    std::vector<NodePath> satisfied_nodes;
    for (auto it = pending_dynamic_deps_.begin(); it != pending_dynamic_deps_.end();) {
        NodePath node_path = it->first;
        std::vector<NodePath>& deps = it->second;

        // Remove deps that were just executed
        deps.erase(std::remove_if(deps.begin(), deps.end(),
                                  [&newly_executed_nodes](const NodePath& dep) {
                                      return newly_executed_nodes.count(dep) > 0;
                                  }),
                   deps.end());

        if (deps.empty()) {
            // All dependencies for this node are now satisfied
            satisfied_nodes.push_back(node_path);
            it = pending_dynamic_deps_.erase(it); // Remove from pending list
        } else {
            ++it;
        }
    }

}

bool ExecutionSession::is_budget_exceeded() const {
    return budget_controller_->exceeded();
}

const TraceExporter& ExecutionSession::get_trace_exporter() const {
    return *trace_exporter_;
}

const BudgetController& ExecutionSession::get_budget_controller() const {
    return *budget_controller_;
}

const ContextEngine& ExecutionSession::get_context_engine() const {
    return *context_engine_;
}

bool ExecutionSession::needs_snapshot(Node* node) const {
    // v3.1: Automatic snapshot triggers
    if (node->metadata.contains("snapshot_before_execution") &&
        node->metadata["snapshot_before_execution"].get<bool>()) {
        return true;
    }

    // Check for a hypothetical 'assert' node type (requires enum update)
    // if (node->type == NodeType::ASSERT) { // Assuming this enum value exists
    //     return true;
    // }

    // Check for tool_call with rollback flag (requires metadata field)
    if (node->type == NodeType::TOOL_CALL) {
        if (node->metadata.contains("rollback_on_failure") && node->metadata["rollback_on_failure"].get<bool>()) {
            return true;
        }
    }

    // v3.1: Fork, GenerateSubgraph, Assert always trigger
    if (node->type == NodeType::FORK || node->type == NodeType::GENERATE_SUBGRAPH || node->type == NodeType::ASSERT /* Assume assert exists */) {
        return true;
    }
    return false;
}

std::vector<NodePath> ExecutionSession::parse_dynamic_wait_for(const nlohmann::json& expr, const Context& ctx) {
    std::vector<NodePath> result;
    if (expr.is_string()) {
        std::string rendered = InjaTemplateRenderer::render(expr.get<std::string>(), ctx);
        try {
            auto arr = nlohmann::json::parse(rendered);
            if (arr.is_array()) {
                for (const auto& item : arr) {
                    if (item.is_string()) result.push_back(item.get<std::string>());
                }
            } else if (arr.is_string()) {
                 result.push_back(arr.get<std::string>()); // Single path
            }
        } catch (...) {
            // If parsing fails, treat as single path
            result.push_back(rendered);
        }
    } else if (expr.is_array()) {
        for (const auto& item : expr) {
            if (item.is_string()) {
                result.push_back(InjaTemplateRenderer::render(item.get<std::string>(), ctx));
            }
        }
    }
    return result;
}


} // namespace agenticdsl