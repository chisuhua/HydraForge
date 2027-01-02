// src/common/runtime/run_ledger.cpp
// 功能描述：RunLedger 实现（ADR-0096 D3/D4；见 design.md §3 D1–D5）。
// 作者：HydraForge loop-runtime-execution-scope-e2
// 最后修改日期：2026-12-23

#include "run_ledger.h"

#include <limits>
#include <utility>

namespace agenticdsl {

namespace {

std::int64_t sat_add(std::int64_t a, std::int64_t b) {
  constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
  constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
  if (b > 0 && a > kMax - b) return kMax;
  if (b < 0 && a < kMin - b) return kMin;
  return a + b;
}

bool same_dim(const LedgerDim& a, const LedgerDim& b) {
  return a.value == b.value && a.precision == b.precision;
}

bool same_usage(const LedgerUsage& a, const LedgerUsage& b) {
  return same_dim(a.input_tokens, b.input_tokens) &&
         same_dim(a.output_tokens, b.output_tokens) &&
         same_dim(a.cost_usd, b.cost_usd);
}

LedgerDim add_dim(const LedgerDim& acc, const LedgerDim& v) {
  LedgerDim out;
  out.value = sat_add(acc.value, v.value);
  // Order-independent merge (H3 AC-6): not_applicable is identity; otherwise
  // exact+exact=>exact, any estimated=>estimated, else unavailable.
  const auto p1 = acc.precision;
  const auto p2 = v.precision;
  if (p1 == Precision::not_applicable && p2 == Precision::not_applicable) {
    out.precision = Precision::not_applicable;
  } else if (p1 == Precision::not_applicable) {
    out.precision = p2;
  } else if (p2 == Precision::not_applicable) {
    out.precision = p1;
  } else if (p1 == Precision::exact && p2 == Precision::exact) {
    out.precision = Precision::exact;
  } else if (p1 == Precision::estimated || p2 == Precision::estimated) {
    out.precision = Precision::estimated;
  } else if (p1 == Precision::unavailable || p2 == Precision::unavailable) {
    out.precision = Precision::unavailable;
  } else {
    out.precision = p1;
  }
  return out;
}

LedgerConstraint deny(std::string scope, std::string kind, std::string also = "") {
  LedgerConstraint c;
  c.scope = std::move(scope);
  c.kind = std::move(kind);
  c.also = std::move(also);
  c.hit = true;
  return c;
}

}  // namespace

RunLedger::RunLedger(std::string session_id)
    : session_id_(std::move(session_id)) {
  run_id_ = "run:" + session_id_ + ":0";
}

std::string RunLedger::issue_call_id() {
  std::lock_guard<std::mutex> lock(mu_);
  const std::string id = run_id_ + ":c" + std::to_string(++next_call_seq_);
  issued_.insert(id);
  return id;
}

void RunLedger::set_run_limits(const RunLimits& limits) {
  std::lock_guard<std::mutex> lock(mu_);
  limits_ = limits;
}

RunLimits RunLedger::run_limits() const {
  std::lock_guard<std::mutex> lock(mu_);
  return limits_;
}

LedgerConstraint RunLedger::admit(const std::string& kind,
                                  SubengineBudget* child) {
  std::lock_guard<std::mutex> lock(mu_);

  if (kind == "llm_call") {
    // 主耗尽项固定优先序：max_cost_usd > max_llm_calls > max_nodes。
    const bool cost_hit = limits_.max_cost_usd_micro > 0 &&
                          cost_micro_ >= limits_.max_cost_usd_micro;
    const bool calls_hit = limits_.max_llm_calls > 0 &&
                           llm_calls_used_ >= limits_.max_llm_calls;
    const bool child_hit = child != nullptr && child->max_llm_calls > 0 &&
                           child->llm_calls_used >= child->max_llm_calls;
    if (cost_hit || calls_hit || child_hit) {
      if (cost_hit || calls_hit) {
        const std::string kind_name = cost_hit ? "max_cost_usd" : "max_llm_calls";
        return deny("run", kind_name,
                    child_hit ? "subengine:max_llm_calls" : "");
      }
      return deny("subengine", "max_llm_calls");
    }
    ++llm_calls_used_;
    ++inflight_calls_;
    if (child != nullptr) ++child->llm_calls_used;
    return LedgerConstraint{};
  }

  if (kind == "node") {
    const bool parent_hit =
        limits_.max_nodes > 0 && nodes_used_ >= limits_.max_nodes;
    const bool child_hit = child != nullptr && child->max_nodes > 0 &&
                           child->nodes_used >= child->max_nodes;
    if (parent_hit || child_hit) {
      if (parent_hit) {
        return deny("run", "max_nodes", child_hit ? "subengine:max_nodes" : "");
      }
      return deny("subengine", "max_nodes");
    }
    ++nodes_used_;
    if (child != nullptr) ++child->nodes_used;
    return LedgerConstraint{};
  }

  if (kind == "turn") {
    if (limits_.max_turns > 0 && turns_used_ >= limits_.max_turns) {
      return deny("turn", "max_turns");
    }
    ++turns_used_;
    return LedgerConstraint{};
  }

  if (kind == "subgraph_depth") {
    if (child != nullptr && child->max_subgraph_depth > 0 &&
        child->subgraph_depth_used >= child->max_subgraph_depth) {
      return deny("subengine", "max_subgraph_depth");
    }
    if (child != nullptr) ++child->subgraph_depth_used;
    return LedgerConstraint{};
  }

  return LedgerConstraint{};
}

void RunLedger::release(const std::string& kind, SubengineBudget* child) {
  std::lock_guard<std::mutex> lock(mu_);
  if (kind == "llm_call") {
    if (llm_calls_used_ > 0) --llm_calls_used_;
    if (inflight_calls_ > 0) --inflight_calls_;
    if (child != nullptr && child->llm_calls_used > 0) --child->llm_calls_used;
  } else if (kind == "node") {
    if (nodes_used_ > 0) --nodes_used_;
    if (child != nullptr && child->nodes_used > 0) --child->nodes_used;
  } else if (kind == "turn") {
    if (turns_used_ > 0) --turns_used_;
  } else if (kind == "subgraph_depth") {
    if (child != nullptr && child->subgraph_depth_used > 0)
      --child->subgraph_depth_used;
  }
}

bool RunLedger::submit(const std::string& call_id, const LedgerUsage& usage) {
  std::lock_guard<std::mutex> lock(mu_);
  if (closed_) return false;
  if (issued_.find(call_id) == issued_.end()) return false;

  auto it = entries_.find(call_id);
  if (it != entries_.end()) {
    // 幂等：同一 call_id 重复提交（同值）⇒ 读数与 commit_count 均不变。
    if (same_usage(it->second.usage, usage)) return true;
    return false;  // 不同值不允许覆盖（除 refine 外）
  }

  LedgerEntry e;
  e.call_id = call_id;
  e.usage = usage;
  entries_.emplace(call_id, e);
  ++commit_count_;
  if (inflight_calls_ > 0) --inflight_calls_;
  if (usage.cost_usd.precision == Precision::exact ||
      usage.cost_usd.precision == Precision::estimated) {
    cost_micro_ = sat_add(cost_micro_, usage.cost_usd.value);
  }
  return true;
}

bool RunLedger::refine(const std::string& call_id, const LedgerUsage& usage) {
  std::lock_guard<std::mutex> lock(mu_);
  if (closed_) return false;
  auto it = entries_.find(call_id);
  if (it == entries_.end()) return false;
  if (it->second.refined) return false;
  // 仅允许 estimated → exact 修订（版本状态从估计改精确）。
  const bool was_estimated =
      it->second.usage.input_tokens.precision == Precision::estimated ||
      it->second.usage.output_tokens.precision == Precision::estimated ||
      it->second.usage.cost_usd.precision == Precision::estimated;
  if (!was_estimated) return false;
  if (usage.input_tokens.precision != Precision::exact &&
      usage.output_tokens.precision != Precision::exact &&
      usage.cost_usd.precision != Precision::exact) {
    return false;
  }
  const std::int64_t old_cost =
      (it->second.usage.cost_usd.precision == Precision::exact ||
       it->second.usage.cost_usd.precision == Precision::estimated)
          ? it->second.usage.cost_usd.value
          : 0;
  it->second.usage = usage;
  it->second.refined = true;
  if (usage.cost_usd.precision == Precision::exact ||
      usage.cost_usd.precision == Precision::estimated) {
    cost_micro_ = sat_add(cost_micro_, usage.cost_usd.value - old_cost);
  }
  return true;
}

void RunLedger::close() {
  std::lock_guard<std::mutex> lock(mu_);
  closed_ = true;
}

bool RunLedger::closed() const {
  std::lock_guard<std::mutex> lock(mu_);
  return closed_;
}

int RunLedger::commit_count() const {
  std::lock_guard<std::mutex> lock(mu_);
  return commit_count_;
}

std::size_t RunLedger::entry_count() const {
  std::lock_guard<std::mutex> lock(mu_);
  return entries_.size();
}

bool RunLedger::has_entry(const std::string& call_id) const {
  std::lock_guard<std::mutex> lock(mu_);
  return entries_.find(call_id) != entries_.end();
}

LedgerUsage RunLedger::entry(const std::string& call_id) const {
  std::lock_guard<std::mutex> lock(mu_);
  auto it = entries_.find(call_id);
  if (it == entries_.end()) return LedgerUsage{};
  return it->second.usage;
}

LedgerUsage RunLedger::total() const {
  std::lock_guard<std::mutex> lock(mu_);
  LedgerUsage out;
  bool any = false;
  for (const auto& kv : entries_) {
    const auto& u = kv.second.usage;
    if (!any) {
      out = u;
      any = true;
    } else {
      out.input_tokens = add_dim(out.input_tokens, u.input_tokens);
      out.output_tokens = add_dim(out.output_tokens, u.output_tokens);
      out.cost_usd = add_dim(out.cost_usd, u.cost_usd);
    }
  }
  return out;
}

std::vector<std::string> RunLedger::call_ids() const {
  std::lock_guard<std::mutex> lock(mu_);
  std::vector<std::string> ids;
  ids.reserve(entries_.size());
  for (const auto& kv : entries_) ids.push_back(kv.first);
  return ids;
}

std::int64_t RunLedger::llm_calls_used() const {
  std::lock_guard<std::mutex> lock(mu_);
  return llm_calls_used_;
}

std::int64_t RunLedger::turns_used() const {
  std::lock_guard<std::mutex> lock(mu_);
  return turns_used_;
}

std::int64_t RunLedger::cost_micro() const {
  std::lock_guard<std::mutex> lock(mu_);
  return cost_micro_;
}

std::int64_t RunLedger::inflight_calls() const {
  std::lock_guard<std::mutex> lock(mu_);
  return inflight_calls_;
}

}  // namespace agenticdsl
