// src/common/runtime/run_ledger.h
// 功能描述：ADR-0096 D3/D4 的 run 级用量单账本（RunLedger）。
//          - 每 run 一个权威账本（无 static / 无 TLS / 无跨 run 共享）
//          - run_id / call_id 由账本签发，提交按 call_id 幂等
//          - 四态精度（exact / estimated / unavailable / not_applicable）
//          - 两阶段准入（admit）+ 结算（settle）：计数型原子预留，cost 前置门
// 设计依据：openspec/changes/loop-runtime-execution-scope-e2/design.md §3 D1–D5
// 作者：HydraForge loop-runtime-execution-scope-e2
// 最后修改日期：2026-12-23
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace agenticdsl {

/// 用量维度精度（四态；见 design.md §D4）。
enum class Precision { exact, estimated, unavailable, not_applicable };

/// 单一维度读数（value 单位 = token 计数，或 micro-USD）。
struct LedgerDim {
  std::int64_t value = 0;
  Precision precision = Precision::unavailable;
};

/// 一次响应的逐维度用量（**逐维度比较，不跨维度相加**）。
struct LedgerUsage {
  LedgerDim input_tokens;
  LedgerDim output_tokens;
  LedgerDim cost_usd;
};

struct LedgerEntry {
  std::string call_id;
  LedgerUsage usage;
  bool refined = false;  // 仅允许 estimated → exact 修订一次
};

/// 约束三元组（真值表列；见 design.md §D5）。
struct LedgerConstraint {
  std::string scope = "none";  // run | subengine | turn | none
  std::string kind = "none";   // max_cost_usd | max_llm_calls | max_nodes | ...
  std::string also;            // "" 或 "<scope>:<kind>"
  bool hit = false;
};

/// 父 run 限额（<=0 表示不限）。
struct RunLimits {
  std::int64_t max_turns = -1;
  std::int64_t max_llm_calls = -1;
  std::int64_t max_nodes = -1;
  std::int64_t max_duration_sec = -1;
  std::int64_t max_cost_usd_micro = -1;
};

/// 子引擎（/__meta__）per-invocation 限额与计数（调用方持有）。
struct SubengineBudget {
  std::int64_t max_llm_calls = -1;
  std::int64_t max_nodes = -1;
  std::int64_t max_subgraph_depth = -1;
  std::int64_t llm_calls_used = 0;
  std::int64_t nodes_used = 0;
  std::int64_t subgraph_depth_used = 0;
};

/// ADR-0096 D4 的 run 级单账本。
///
/// ⚠ 投影（HarnessRunResult / ChatResult / CostTracker / ToolUsage / 事件）只读本账本，
///    **不得**向账本 `+=` 写入，也**不得**把多个投影相加当作总用量。
class RunLedger {
 public:
  explicit RunLedger(std::string session_id);

  std::string run_id() const { return run_id_; }
  std::string issue_call_id();

  void set_run_limits(const RunLimits& limits);
  RunLimits run_limits() const;

  /// 准入（调用前，原子）。kind ∈ {"llm_call","node","turn","subgraph_depth"}。
  /// 返回约束三元组（hit=false ⇒ 允许并已预留；hit=true ⇒ 拒绝）。
  LedgerConstraint admit(const std::string& kind, SubengineBudget* child = nullptr);

  /// 取消：释放**未消费**的预约（已结算不反悔）。
  void release(const std::string& kind, SubengineBudget* child = nullptr);

  /// 结算 / 幂等提交。同一 call_id 重复提交 ⇒ 读数与 commit_count 均不变。
  bool submit(const std::string& call_id, const LedgerUsage& usage);

  /// 仅 open 状态允许 estimated → exact 修订一次（不增加 commit_count）。
  bool refine(const std::string& call_id, const LedgerUsage& usage);

  void close();
  bool closed() const;

  int commit_count() const;
  std::size_t entry_count() const;
  bool has_entry(const std::string& call_id) const;
  LedgerUsage entry(const std::string& call_id) const;
  LedgerUsage total() const;

  /// 已提交条目的 call_id 列表（**只读快照**；按 call_id 字典序）。
  /// 用途：投影/测试按 call_id 定位条目（ADR-0096 D4 的只读投影契约）。
  std::vector<std::string> call_ids() const;

  std::int64_t llm_calls_used() const;
  std::int64_t turns_used() const;
  std::int64_t cost_micro() const;
  std::int64_t inflight_calls() const;

 private:
  mutable std::mutex mu_;
  std::string session_id_;
  std::string run_id_;
  std::int64_t next_call_seq_ = 0;
  RunLimits limits_;
  bool closed_ = false;
  std::set<std::string> issued_;
  std::map<std::string, LedgerEntry> entries_;
  int commit_count_ = 0;
  std::int64_t turns_used_ = 0;
  std::int64_t llm_calls_used_ = 0;
  std::int64_t nodes_used_ = 0;
  std::int64_t inflight_calls_ = 0;
  std::int64_t cost_micro_ = 0;
};

}  // namespace agenticdsl
