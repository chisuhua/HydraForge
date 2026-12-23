# loop-runtime-execution-scope-e2 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use skill_use("execute") to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 落地 ADR-0096 D3/D4（V3/V4/V5-c/V6-c/V6-d）：run 级单账本 + 父子预算真值表（两阶段 admit/settle）+ 四态精度 + 不双写负向断言 + ABI 判定 + ADR-0094 D4/usage 迁移。

**Architecture:** 新内部头 `src/common/runtime/run_ledger.h`（`RunLedger`：run_id/call_id 签发、幂等 submit、四态 Precision、admit/settle、close）；
`ChatSession::Impl` 每 run 一个 `shared_ptr<RunLedger>`；经 `RunScopeProvider` / `ToolCallContext` 末尾 additive 字段透传到子引擎与工具；
harness / ChatResult / CostTracker / ToolUsage / 事件均为只读投影。规范真值表只在 design.md §4 定义一次（T1–T16）。

**Tech Stack:** C++20, Catch2 amalgamated, 既有 CMake 目标，`tests/` 新增表驱动测试。

---

## File Structure

### Production Code

| File | Responsibility |
|---|---|
| `src/common/runtime/run_ledger.h` | 新内部头：`RunLedger`、`Precision` 四态、`issue_call_id`、`submit`（幂等）、`admit`/`settle`、`close` |
| `src/common/runtime/run_ledger.cpp` | `RunLedger` 实现（mutex 保护、int64 微 USD、单调 call_id） |
| `include/agenticdsl/pdk/chat_session.h` | `AgentConfig` 追加 `max_cost_usd` 等（默认关闭）；`ChatResult` 追加 `constraint_scope/kind/also`（additive） |
| `src/common/policy/execution_policy.h` | `ToolCallContext` 末尾 additive `std::shared_ptr<RunLedger> run_ledger`（前向声明） |
| `src/common/llm/run_scope_provider.h` | 可选 ledger 透传（不改 `ITurnProvider` 虚表） |
| `pdk/chat_session/src/agent_harness.*` | 每 turn：admit → 调用 → settle；四态 usage；`stop_reason` 与三员组 |
| `pdk/chat_session/src/chat_session.cpp` | 创建/关闭 ledger；ChatResult 投影；`budget_limit_usd` 保持告警语义 |
| `src/modules/budget/budget_controller.{h,cpp}` | `record_llm_call` 投影到 ledger（不新增纯虚） |
| `src/modules/executor/node_executor.cpp` | `ToolUsage` 聚合 = ledger 只读视图（不改写账本） |
| `src/core/engine.cpp` | `get_session_cost()` 语义对齐（doc + 投影） |
| `pdk/loop_agent/src/pdk_entry.cpp` | `tokens_used: 0` → 四态表达（AC-E2-7） |

### Tests

| File | Coverage |
|---|---|
| `tests/test_run_ledger_truth_table.cpp` | 表驱动 T1–T16（AC-E2-1/2/3） |
| `tests/test_run_ledger_single_ledger.cpp` | 三独立来源等式 + 不双写负向断言 + 重复投递（AC-E2-4/5/6） |
| `tests/test_run_ledger_precision.cpp` | 四态精度（AC-E2-7） |
| `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` | :271-276 改写不删（AC-E2-8） |

---

### Task 1: `RunLedger` 骨架 + 四态 + call_id 幂等提交

**Files:** `src/common/runtime/run_ledger.h`, `src/common/runtime/run_ledger.cpp`, `tests/test_run_ledger_truth_table.cpp`

- [ ] 写红测试：`issue_call_id` 单调唯一；`submit` 同 `call_id` 重复提交后读数与 `commit_count` 不变；`close()` 后拒绝；`estimated→exact` 修订一次（不加 commit_count）
- [ ] 实现 `Precision { exact, estimated, unavailable, not_applicable }` 逐维度（input_tokens/output_tokens/cost_usd）
- [ ] 实现 int64 微 USD 口径 + 饱和加法（T10 超大不溢出）
- [ ] 跑 `ctest --test-dir build-test -R test_run_ledger_truth_table --output-on-failure` 绿

### Task 2: 发布头 additive 字段 + 限额字段（默认关闭）

**Files:** `include/agenticdsl/pdk/chat_session.h`, `src/common/policy/execution_policy.h`, `src/common/llm/run_scope_provider.h`

- [ ] `AgentConfig` 追加 `max_cost_usd` / `max_llm_calls` / `max_nodes` / `max_duration_sec`（默认关闭：`<=0`/nullopt = 不限）；不动 `budget_limit_usd`（仍 1.0 仅告警）；`timeout_ms` 不映射 `max_duration_sec`
- [ ] `ChatResult` 追加 `constraint_scope` / `constraint_kind` / `constraint_also`（additive）
- [ ] `ToolCallContext` 末尾 additive `std::shared_ptr<RunLedger> run_ledger`（前向声明，不 include 内部头）
- [ ] 编译通过 + 既有测试全绿（无行为变化）

### Task 3: 两阶段 admit/settle + 原子预留

**Files:** `src/common/runtime/run_ledger.{h,cpp}`, `tests/test_run_ledger_truth_table.cpp`

- [ ] `admit(kind, amount)` 原子预留（`used < limit` 才放行，否则返回三元组）
- [ ] `settle(call_id, usage)` 响应后写入；`used >= limit` 后下一次 admit 被拒；已发生不反悔
- [ ] cost 维度前置门 `committed < limit`；并发上界 = 在飞调用数 × 单次最大成本（测试声明并断言）
- [ ] 取消释放未消费预约（T14）；并发分支共享额度原子准入（T15，用 barrier，禁 sleep）
- [ ] 跑真值表用例 T1–T16 绿（含 T10/T11/T12 边界）

### Task 4: 真值表表驱动测试 T1–T16（AC-E2-1/2/3）

**Files:** `tests/test_run_ledger_truth_table.cpp`

- [ ] 逐行读 design.md §4 表：每行断言行号 + 三元组 + 可观测输出（ChatResult / meta_loop JSON / ledger）
- [ ] 覆盖：父子共存（T1）、取 min（T2/T3）、预留（T4）、同时触顶归父（T5）、also（T6）、优雅收尾（T7/T16）、全局失败（T8）、max_turns 非错误（T9）、零/负/超大（T10）、恰好等于（T11）、超 1（T12）、重试（T13）、取消后释放（T14）、并发竞争（T15）
- [ ] 跑 `ctest --test-dir build-test -R test_run_ledger_truth_table --output-on-failure` 绿

### Task 5: 单账本投影接线 + 不双写负向断言（AC-E2-4/5/6）

**Files:** `pdk/chat_session/src/{agent_harness.*,chat_session.cpp}`, `src/modules/budget/budget_controller.*`, `src/modules/executor/node_executor.cpp`, `src/core/engine.cpp`, `tests/test_run_ledger_single_ledger.cpp`

- [ ] `ChatSession::Impl` 每 run 创建/关闭 `RunLedger`；harness 每 turn admit→调用→settle（call_id 签发）
- [ ] 投影只读：`HarnessRunResult`/`ChatResult`、`CostTracker`、`ToolUsage` 聚合、事件从 ledger 读（禁 `+=`）
- [ ] 测试：`U_d` 取自测试替身 provider 自记（每维度 > 0）；断言账本读数 == U_d、每投影 == U_d（逐维度，不跨维度相加）、扣费提交次数 == 1；加「求和必错」守卫
- [ ] 重复投递（AC-E2-6）：同一 usage 再投递 ⇒ 读数与 commit_count 均不变
- [ ] 不双写负向断言（AC-E2-5，按 amendment D3.3 逐维度逐投影）：不适用标 `not_applicable`、应存在却缺失 ⇒ FAIL
- [ ] 跑 `ctest --test-dir build-test -R 'test_run_ledger_single_ledger|test_meta_loop_bridge' --output-on-failure` 绿

### Task 6: 四态精度 + 禁 0 填充静态守卫（AC-E2-7）

**Files:** `pdk/loop_agent/src/pdk_entry.cpp`, `tests/test_run_ledger_precision.cpp`, 静态守卫（ctest）

- [ ] `pdk_entry.cpp:949/959` 的 `tokens_used: 0` 改为四态表达（无 usage ⇒ `unavailable`，不是 0）
- [ ] 四态各一行用例：`exact` / `estimated` / `unavailable` / `not_applicable`；`unavailable` 断言 precision 枚举（不是数值 == 0）；`estimated` 不与精确混算
- [ ] 静态守卫：不得新增 `tokens_used = 0` 类硬编码 0 填充（grep-based ctest）
- [ ] 跑相关用例绿

### Task 7: ADR-0094 D4/usage 迁移闭合（AC-E2-8 / V6-d）

**Files:** `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`

- [ ] `:271-276` 两行（`tokens_used == 14` / `get_session_cost()` 增长）改写不删（旧断言正文逐字保留）
- [ ] 新断言指向单账本等式
- [ ] `git diff --numstat examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 只增不减
- [ ] 跑 `test_meta_loop_bridge` 绿

### Task 8: 独立 ABI 判定（AC-E2-9 / V6-c）

**Files:** `.rddf/reviews/loop-runtime-execution-scope-e2-abi.md`

- [ ] 记录基线 ref（`2851bed2`）+ 工具/命令（发布面头 diff + 独立仓构建）+ 报告路径 + `compatible`/`breaking` 结论
- [ ] 列明本轮触及的发布头（`execution_policy.h` / `chat_session.h` additive 字段等）
- [ ] 独立仓重构建仅作 build/source 证据，**不替代** ABI 判定

### Task 9: 构建与依赖验证 + 治理回填登记（AC-E2-10/11）

**Files:** 验证运行 + `generated` 报告/登记

- [ ] `bash tests/test_sync_pdk_contract.sh` 4/4
- [ ] `ctest --test-dir build-test -LE must_realllm` 全绿（新用例无 `must_realllm`）
- [ ] `PDK_SYNC_WORK_DIR=<tmp> PDK_SYNC_NO_GIT=1 bash scripts/sync-pdk.sh`（不 commit/push）
- [ ] 登记 AC-E2-11 治理回填待办（architect 回填 ADR-0096 V3/V4 + AC 映射；objective §11 台账）

---

## Self-Review Checklist (before execute)

- [ ] 真值表只在 design.md §4 定义一次（别处只放指针）
- [ ] 三独立来源等式（U_d 非账本派生）、求和必错守卫
- [ ] 不双计最强断言 = 扣费提交次数 == 1（重复投递后仍 == 1）
- [ ] 并发用确定性 barrier（禁 sleep）
- [ ] `budget_limit_usd` 未升硬上限；`ExecutionBudget` move 语义未改
- [ ] 旧断言改写不删（numstat 只增不减）

## TDD Discipline

- 每个 Task 先写红测试（断言存在且会 FAIL 的判别力）→ 实现 → 绿 → 回归。
- 变异实验（可选但推荐）：移除「幂等去重」⇒ AC-E2-6 必 FAIL；移除「原子预留」⇒ T15 必 FAIL。
