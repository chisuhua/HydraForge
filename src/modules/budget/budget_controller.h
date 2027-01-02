// modules/budget/include/budget/budget_controller.h
// 文件头注释
// 功能描述：预算控制器 —— 封装预算管理与检查逻辑，
//          并聚合 LLM 调用的成本跟踪（CostTracker）
// 设计依据：tech-debt-and-doc-cleanup 阶段 4 任务 4.1 (REQ-cost-tracker-integration)
// 作者：tech-debt-and-doc-cleanup change
// 最后修改日期：2026-06-10

#ifndef AGENTICDSL_MODULES_BUDGET_BUDGET_CONTROLLER_H
#define AGENTICDSL_MODULES_BUDGET_BUDGET_CONTROLLER_H

#include "core/types/budget.h" // 引入 ExecutionBudget (已包含 atomic 计数器)
#include "core/types/node.h" // 引入 NodePath
#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <chrono> // For steady_clock used in ExecutionBudget
#include <mutex>  // Potentially needed if ExecutionBudget needs external protection beyond atomics

namespace agenticdsl {

// ADR-0096 D4：run 级单账本（前向声明；定义在 src/common/runtime/run_ledger.h）。
class RunLedger;

// IBudgetController 抽象接口
class IBudgetController {
public:
    virtual ~IBudgetController() = default;

    virtual bool try_consume_node() = 0;
    virtual bool try_consume_llm_call() = 0;
    virtual bool try_consume_subgraph_depth() = 0;
    virtual bool exceeded() const = 0;

    /// ADR-0096 D4：挂上本次 run 的**唯一权威用量账本**（非拥有；共享控制块）。
    ///
    /// ⚠️ **默认实现为空**（design §D6：`IBudgetController` 不新增纯虚 ⇒ 仓内测试替身
    ///    不必改）。挂上后本控制器**不再独立累加 token**（token 的唯一权威是账本），
    ///    避免同一 provider 响应被计两次（双写）。
    virtual void set_run_ledger(std::shared_ptr<RunLedger> ledger) { (void)ledger; }

    /// ADR-0096 D4/H2：harness 提交路径的归因绑定（默认 no-op；BudgetController 用 thread-local 实现）。
    virtual void bind_ledger_call_id(const std::string& call_id) { (void)call_id; }
    virtual void clear_ledger_call_id() {}

    virtual void set_termination_target(const NodePath& target) = 0;
    virtual std::optional<NodePath> get_termination_target() const = 0;

    virtual const std::optional<ExecutionBudget>& get_budget() const = 0;
    virtual void set_budget(std::optional<ExecutionBudget> budget) = 0;

    virtual void record_llm_call(int tokens, const std::string& model) = 0;
    virtual double get_total_cost_usd() const = 0;
    virtual void reset() = 0;

    // Evolution cycle budget (T3 evolution-budget-cap, 2026-08-31)
    virtual bool try_consume_evolution_llm_call() = 0;
    virtual bool evolution_budget_exceeded() const = 0;
    virtual void begin_evolution_cycle(const std::string& cycle_id) = 0;
    virtual void end_evolution_cycle(const std::string& cycle_id, bool success) = 0;
    virtual void reset_evolution_cycle_counter() = 0;
};

/// LLM 计价结果（ADR-0096 D4/H3：USD 权威入账需要精度判定）。
struct LlmCostQuote {
    double usd = 0.0;          // tokens * unit_price
    bool known_model = false;  // 命中显式价目表（含 local/0 价）
    bool zero_price = false;   // local/gguf/llama ⇒ 正确的 0 价（not_applicable）
};

/// 按既有 `cost_per_token_for` 口径计价（单一来源）。
LlmCostQuote quote_llm_cost_usd(const std::string& model, int tokens);

// BudgetController 类封装了预算的管理和检查逻辑
class BudgetController : public IBudgetController {
public:
    // CostTracker 嵌套结构：累计 LLM 调用的成本与 token 消耗
    struct CostTracker {
        double total_cost_usd = 0.0;
        std::atomic<int> tokens_consumed{0};
        double last_call_cost_usd = 0.0;
    };

    explicit BudgetController(std::optional<ExecutionBudget> initial_budget = std::nullopt);

    bool try_consume_node() override;
    bool try_consume_llm_call() override;
    bool try_consume_subgraph_depth() override;
    bool exceeded() const override;

    void set_termination_target(const NodePath& target) override;
    std::optional<NodePath> get_termination_target() const override;

    /// ADR-0096 D4：挂上本次 run 的唯一权威用量账本（见 `IBudgetController::set_run_ledger`）。
    void set_run_ledger(std::shared_ptr<RunLedger> ledger) override;
    void bind_ledger_call_id(const std::string& call_id) override;
    void clear_ledger_call_id() override;

    const std::optional<ExecutionBudget>& get_budget() const override;
    void set_budget(std::optional<ExecutionBudget> budget) override;

    void record_llm_call(int tokens, const std::string& model) override;
    double get_total_cost_usd() const override;
    void reset() override;

    /// ADR-0096 D4：token 用量的**只读投影**（挂账本 ⇒ 账本为唯一权威；未挂 ⇒ 旧累计值）。
    int projected_tokens_consumed() const;

    // T3 evolution-budget-cap
    bool try_consume_evolution_llm_call() override;
    bool evolution_budget_exceeded() const override;
    void begin_evolution_cycle(const std::string& cycle_id) override;
    void end_evolution_cycle(const std::string& cycle_id, bool success) override;
    void reset_evolution_cycle_counter() override;

    const CostTracker& cost_tracker() const { return cost_tracker_; }

    /// ADR-0096 D4/H2：当前线程绑定的“将由 harness submit”的 call_id（thread-local 存储）。
    static std::string pending_ledger_call_id();
    static void bind_pending_ledger_call_id(const std::string& call_id);
    static void clear_pending_ledger_call_id();

private:
    std::optional<ExecutionBudget> budget_opt_;
    NodePath termination_target_ = "/__system__/budget_exceeded";
    CostTracker cost_tracker_;
    mutable std::mutex cost_mutex_;
    /// ADR-0096 D4：本次 run 的唯一权威用量账本（非拥有；空 = 未挂 ⇒ 旧语义）。
    std::shared_ptr<RunLedger> run_ledger_;
};

} // namespace agenticdsl

#endif // AGENTICDSL_MODULES_BUDGET_BUDGET_CONTROLLER_H
