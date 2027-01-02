// modules/budget/src/budget_controller.cpp
// 文件头注释
// 功能描述：BudgetController 与 CostTracker 的实现 —— 提供 LLM 调用的成本累计
// 设计依据：tech-debt-and-doc-cleanup 阶段 4 任务 4.1 (REQ-cost-tracker-integration)
// 作者：tech-debt-and-doc-cleanup change
// 最后修改日期：2026-06-27 (C1 Day 6.2: override 标记 + set_termination_target 实现)
#include "budget/budget_controller.h"
#include "common/log/log.h"
#include "common/runtime/run_ledger.h"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <unordered_map>

namespace agenticdsl {

static double cost_per_token_for(const std::string& model) {
    auto contains = [](const std::string& s, const std::string& sub) {
        return s.find(sub) != std::string::npos;
    };
    if (contains(model, "llama") || contains(model, "gguf") || contains(model, "local")) {
        return 0.0;
    }
    if (contains(model, "gpt-4o-mini")) {
        return 0.00000015;
    }
    if (contains(model, "gpt-3.5") || contains(model, "gpt-3.5-turbo")) {
        return 0.000002;
    }
    if (contains(model, "gpt-4")) {
        return 0.00003;
    }
    return 0.000001;
}

LlmCostQuote quote_llm_cost_usd(const std::string& model, int tokens) {
    auto contains = [](const std::string& s, const std::string& sub) {
        return s.find(sub) != std::string::npos;
    };
    LlmCostQuote q;
    if (tokens <= 0) {
        // 0 token / 无消耗：本地 0 价模型仍属 known+zero；其它模型无成本可计
        if (contains(model, "llama") || contains(model, "gguf") || contains(model, "local")) {
            q.known_model = true;
            q.zero_price = true;
        }
        q.usd = 0.0;
        return q;
    }
    if (contains(model, "llama") || contains(model, "gguf") || contains(model, "local")) {
        q.usd = 0.0;
        q.known_model = true;
        q.zero_price = true;
        return q;
    }
    if (contains(model, "gpt-4o-mini")) {
        q.usd = 0.00000015 * static_cast<double>(tokens);
        q.known_model = true;
        return q;
    }
    if (contains(model, "gpt-3.5") || contains(model, "gpt-3.5-turbo")) {
        q.usd = 0.000002 * static_cast<double>(tokens);
        q.known_model = true;
        return q;
    }
    if (contains(model, "gpt-4")) {
        q.usd = 0.00003 * static_cast<double>(tokens);
        q.known_model = true;
        return q;
    }
    // 未命中价目表：默认价（不得标 exact）
    q.usd = 0.000001 * static_cast<double>(tokens);
    q.known_model = false;
    return q;
}

BudgetController::BudgetController(std::optional<ExecutionBudget> initial_budget)
    : budget_opt_(std::move(initial_budget)) {
    if (budget_opt_.has_value()) {
        budget_opt_->start_time = std::chrono::steady_clock::now();
    }
}

bool BudgetController::try_consume_node() {
    if (!budget_opt_.has_value()) {
        return true;
    }
    return budget_opt_->try_consume_node();
}

bool BudgetController::try_consume_llm_call() {
    if (!budget_opt_.has_value()) {
        return true;
    }
    return budget_opt_->try_consume_llm_call();
}

bool BudgetController::try_consume_subgraph_depth() {
    if (!budget_opt_.has_value()) {
        return true;
    }
    return budget_opt_->try_consume_subgraph_depth();
}

bool BudgetController::exceeded() const {
    if (!budget_opt_.has_value()) {
        return false;
    }
    return budget_opt_->exceeded();
}

void BudgetController::set_termination_target(const NodePath& target) {
    termination_target_ = target;
}

std::optional<NodePath> BudgetController::get_termination_target() const {
    if (exceeded()) {
        return termination_target_;
    }
    return std::nullopt;
}

const std::optional<ExecutionBudget>& BudgetController::get_budget() const {
    return budget_opt_;
}

void BudgetController::set_budget(std::optional<ExecutionBudget> budget) {
    budget_opt_ = std::move(budget);
    if (budget_opt_.has_value()) {
        budget_opt_->start_time = std::chrono::steady_clock::now();
    }
}

void BudgetController::record_llm_call(int tokens, const std::string& model) {
    if (tokens < 0) {
        LOG_WARN("record_llm_call 收到负数 tokens=" << tokens << "，已忽略");
        return;
    }
    const double unit_price = cost_per_token_for(model);
    const double call_cost = unit_price * static_cast<double>(tokens);

    // ADR-0096 D4：挂了 run 账本 ⇒ token/USD 的**唯一权威**是账本（由 harness 在 provider
    // 响应后结算）⇒ 此处**不再独立累加**（否则同一响应被计两次 = D4 反面）。
    // ⚠️ 未挂账本（legacy 路径）⇒ 行为逐字不变。
    if (!run_ledger_) {
        cost_tracker_.tokens_consumed.fetch_add(tokens, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(cost_mutex_);
        cost_tracker_.total_cost_usd += call_cost;
        cost_tracker_.last_call_cost_usd = call_cost;
    } else {
        // 挂账本：本地 USD 不累加（权威 = RunLedger::cost_micro()）；仅记录 last_call 供诊断。
        std::lock_guard<std::mutex> lock(cost_mutex_);
        cost_tracker_.last_call_cost_usd = call_cost;
    }
    LOG_DEBUG("record_llm_call: tokens=" << tokens
               << " model=" << model
               << " unit=" << unit_price
               << " call_cost=" << call_cost);
}

void BudgetController::set_run_ledger(std::shared_ptr<RunLedger> ledger) {
    run_ledger_ = std::move(ledger);
}

int BudgetController::projected_tokens_consumed() const {
    if (run_ledger_) {
        const auto total = run_ledger_->total();
        const std::int64_t tokens =
            (total.input_tokens.value > 0 ? total.input_tokens.value : 0) +
            (total.output_tokens.value > 0 ? total.output_tokens.value : 0);
        return static_cast<int>(tokens);
    }
    return cost_tracker_.tokens_consumed.load(std::memory_order_relaxed);
}

double BudgetController::get_total_cost_usd() const {
    // ADR-0096 D4/H3：挂账本 ⇒ USD 权威源 = RunLedger（micro-USD）。
    if (run_ledger_) {
        return static_cast<double>(run_ledger_->cost_micro()) / 1e6;
    }
    std::lock_guard<std::mutex> lock(cost_mutex_);
    return cost_tracker_.total_cost_usd;
}

void BudgetController::reset() {
    cost_tracker_.tokens_consumed.store(0, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(cost_mutex_);
    cost_tracker_.total_cost_usd = 0.0;
    cost_tracker_.last_call_cost_usd = 0.0;
}

// T3 evolution-budget-cap
bool BudgetController::try_consume_evolution_llm_call() {
    if (!budget_opt_.has_value()) return true;
    return budget_opt_->try_consume_evolution_llm_call();
}

bool BudgetController::evolution_budget_exceeded() const {
    if (!budget_opt_.has_value()) return false;
    return budget_opt_->evolution_budget_exceeded();
}

void BudgetController::begin_evolution_cycle(const std::string& cycle_id) {
    LOG_DEBUG("begin_evolution_cycle: id=" << cycle_id);
}

void BudgetController::end_evolution_cycle(const std::string& cycle_id, bool success) {
    LOG_DEBUG("end_evolution_cycle: id=" << cycle_id << " success=" << success);
}

void BudgetController::reset_evolution_cycle_counter() {
    if (budget_opt_.has_value()) {
        budget_opt_->reset_evolution_cycle_counter();
    }
}

} // namespace agenticdsl
