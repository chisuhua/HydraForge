# loop-runtime-execution-scope-e2 — Design

- **change**: `loop-runtime-execution-scope-e2`（ADR-0096 D3/D4 · V3/V4/V5-c/V6-c/V6-d）
- **日期**: 2026-12-23
- **角色**: builder（rdd-builder P1）
- **上游**: `.rddf/improvements/loop-runtime-execution-scope-e2.md`（5 段 + metis 结论）

## 1. 目标与范围

run 级单账本 + 父子预算真值表 + 不双写负向断言 + 四态精度 + ABI 判定 + ADR-0094 D4/usage 迁移。
本设计**只定义本切片**（ADR-0096 V3/V4 + V5-c + V6-c/V6-d）；V1/V2 归 E1.5（已归档）。

## 2. 现状（as-built，2026-12-23）

- `AgentConfig.budget_limit_usd`（默认 1.0）只在 chat 结束后告警（`chat_session.cpp:1034/1069`），非硬上限。
- `harness` 累加 `tokens_used`（`agent_harness.cpp:544`）；ChatResult 投影（`chat_session.cpp:937/1009`）；
  `CostTracker`（`budget_controller.cpp:100-105`）；`ToolUsage` 聚合（`node_executor.cpp:896`）；
  `DSLEngine::get_session_cost()`（`engine.cpp:175`）→ 四处可相加。
- `ExecutionBudget` move 构造/赋值重置计数器（`budget.h:41-74`）；子引擎新建即重置。
- `pdk/loop_agent/src/pdk_entry.cpp:949/959` 无 usage 时写 `tokens_used: 0`（0 伪装）。
- 契约层无 response id（`illm_turn.h:44-52`、`ChatSession.h:289-302`）。

## 3. 架构决策

### D1 — 账本载体：`RunLedger`（新内部头 `src/common/runtime/run_ledger.h`，不进发布面）

- **每 run 单权威**：`ChatSession::Impl` 在每次 `chat()` 起一个 `std::shared_ptr<RunLedger>`（`run_ledger_`），
  run 结束时 `close()` 并清空；ledger 无 `static` / 无 TLS / 无跨 run 共享可变状态。
- **生命周期**：child / 工具持有 `std::shared_ptr` 副本 ⇒ 存活 ≥ 所有已 join 子调用（不引入裸指针悬垂）。
- **透传路径**：
  - harness 直接持有（`AgentHarness::run` 增参数逐字透传；不改 `ITurnProvider` 虚表）；
  - 子引擎 / `loop_agent` 经 `RunScopeProvider` 包裹时带上 ledger；同时 `ToolCallContext` **末尾 additive** 字段
    `std::shared_ptr<RunLedger> run_ledger`（前向声明 `class RunLedger;`，不 include 内部头）。
  - `llm_provider_resolver` 形状不变（ADR-0096 D2 约束）。
- **不进发布面**：`run_ledger.h` 不进 `PDK_HEADER_DEPS` / `PDK_CONTRACT_DEPS` / `PDK_EXTRA_PUBLIC_HEADERS`。
  ⚠ `execution_policy.h` 在 `PDK_HEADER_DEPS` 中 ⇒ 其 additive 字段落入 AC-E2-9（ABI 判定）。

### D2 — `run_id` / `call_id` 签发 + 幂等提交

- `run_id`：`RunLedger` 构造时签发（`"run:" + <session_id> + ":" + <单调序号>`）。
- `call_id`：**账本签发**、run 内单调唯一（`"<run_id>:c<n>"`）；在 provider 调用**前** `issue_call_id()`，
  响应后以同一 `call_id` 提交（禁止用 provider 返回值 / 时间戳充当关联键）。
- `submit(call_id, Usage)`：**幂等** —— 同一 `call_id` 重复提交 ⇒ 账本读数与 `commit_count` **均不变**。
  未知 `call_id` ⇒ 拒绝（不新增条目）。
- **修订窗口**：仅 `open` 状态允许 `estimated → exact` **修订一次**（不增加 `commit_count`）；
  `close()` 之后提交 / 修订一律拒绝。
- 重试 = 一次新 provider 响应 = 新 `call_id` = 新条目（不重复计上一条）。

### D3 — 两阶段：准入（admit）+ 结算（settle）

- **admit（调用前，原子）**：计数型维度（`max_llm_calls` / `max_nodes` / `max_turns`）原子预留
  （`used < limit` 才允许；否则拒绝并给三元组）。cost 维度只有前置门 `committed < max_cost_usd`（金额未知）。
- **settle（响应后）**：写入条目；`used ≥ limit` 后**下一次** admit 被拒；**已发生费用不反悔**。
- **并发上界**（声明并断言）：cost 维度并发超额上界 = **在飞调用数 × 单次最大成本**（测试替身给定并断言）；
  计数型因原子预留 ⇒ 无超额（准入数 == 额度）。
- **取消**：只释放**未消费**的预约；已 settle 不反悔。四窗口：预约后未响应 / 已响应未结算 / 结算后 / 取消后。

### D4 — 四态精度 + 投影契约

- 枚举 `Precision { exact, estimated, unavailable, not_applicable }`，**逐维度**
  （`input_tokens` / `output_tokens` / `cost_usd`）标注。
- `unavailable` 不得参与等式（断言 precision 枚举，不是断言 == 0）；`estimated` 不与精确值混算；
  投影不适用显式标 `not_applicable`；按契约应存在却缺失 ⇒ FAIL。
- `TurnUsage.cost_usd`（恒 0）→ cost 维度 `not_applicable`；
  宿主传未装饰 provider ⇒ cost `unavailable`；
  `pdk_entry.cpp:949/959` 的 `tokens_used: 0` 改为四态表达（静态守卫禁止新增硬编码 0 填充）。
- **投影只读**（不得 `+=`）：`HarnessRunResult`/`ChatResult`、`CostTracker`、`ToolUsage` 聚合、事件。
  `ToolUsage(call_id)` = 账本中以该调用为祖先的条目聚合（只读视图）；再投递 ⇒ 值不变 **且** 提交计数不变。
- 扣费提交侧：cost 由持有真实金额的那一层提交（L1 `CostTrackingDecorator`）＋ 幂等键 `call_id`。

### D5 — 约束三元组值域（真值表用）

- `constraint_scope` ∈ `run` | `subengine` | `turn` | `none`
- `constraint_kind` ∈ `max_cost_usd` | `max_llm_calls` | `max_nodes` | `max_duration_sec` |
  `max_subgraph_depth` | `max_turns` | `none`
- `constraint_also` = `""` 或 `"<scope>:<kind>"`（附记被同时触顶/并行触顶的次项）
- **主耗尽项优先序**（同时多个 ⇒ 取最前为主，次项进 `constraint_also`）：`max_cost_usd` > `max_llm_calls` >
  `max_nodes` > `max_duration_sec` > `max_subgraph_depth`
- 阈值口径：`≤0` / 未设 = 不限；准入条件 = `used < limit`（`used == limit` 时下一次准入被拒）。
- 可观测载体：run 级 = `ChatResult`（additive 字段 `constraint_scope`/`constraint_kind`/`constraint_also` +
  harness `stop_reason` + error_code）；子引擎 = `loop/meta_loop` 返回 JSON
  （`ok` / `error_code` / `terminated_by_budget` / 三元组）。
- **优先级**：父 run 限额为全局硬上限，**优先判定 / 归因**；父不足本次预留 ⇒ 全局失败（`scope=run`）；
  仅父有余额且子先到 ⇒ `max_subgraph_depth` 优雅收尾、`max_llm_calls`/`max_nodes` 局部硬失败；
  同时触顶归父 `run`，次项进 `constraint_also`；**全局失败优先于优雅收尾**。

### D6 — 兼容、ABI 判定与迁移（V6-c / V6-d）

- 新增默认关闭的 run 限额字段（`AgentConfig` 追加；`≤0` / `nullopt` = 不限）：
  `max_cost_usd`、`max_llm_calls`、`max_nodes`、`max_duration_sec`（`max_turns` 既有）。
  **不**把 `budget_limit_usd`（默认 1.0）升级成硬上限；`timeout_ms` 不映射 `max_duration_sec`。
- `ExecutionBudget` **不改 move 语义**（`engine.cpp:397-407` 可能依赖）⇒ 子引擎引用父账本取额度；
  加一条钉住当前 move-reset 行为的回归。
- 边界差 1：`exceeded()`（`>`）与 `try_consume_*`（`>=`）统一口径；依赖旧语义的既有测试**改写不删**。
- `IBudgetController` **不新增纯虚**（带默认实现 / 新接口）；不改 `ITurnProvider` 虚表。
- **ABI 判定（V6-c）**：基线 ref = `2851bed2`（E2 之前主线）；工具 = `git diff` 发布面头 + 独立仓重建
  （独立仓重构建**不替代** ABI 判定）；报告路径 `.rddf/reviews/loop-runtime-execution-scope-e2-abi.md`；
  结论 `compatible` / `breaking` 必须显式（additive 字段改发布头 struct ⇒ 如实记 `breaking` 二进制 / source 兼容）。
- **V6-d 迁移**：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:271-276` 两行（`tokens_used == 14` /
  `get_session_cost()` 增长）**改写不删**（旧断言正文逐字保留），新断言指向单账本等式；
  `git diff --numstat` 对该文件只增不减。

### D7 — 测试落点

| AC | 载体 |
|---|---|
| AC-E2-1/2/3 | 新增 `tests/test_run_ledger_truth_table.cpp`（表驱动，逐行读 §4 真值表） |
| AC-E2-4/5/6 | 新增 `tests/test_run_ledger_single_ledger.cpp`（`U_d` 由测试替身 provider 自记） |
| AC-E2-7 | 同上四态用例 + 静态守卫（禁 `tokens_used = 0` 硬编码 0 填充） |
| AC-E2-8 | `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:271-276` 改写不删 |
| AC-E2-9 | `.rddf/reviews/loop-runtime-execution-scope-e2-abi.md` |
| AC-E2-10 | `bash tests/test_sync_pdk_contract.sh` + 全量 ctest + 独立仓（NO_GIT） |
| AC-E2-11 | architect 回填登记（builder 只登记待办）+ objective §11 台账 |

### D8 — 构建与验证

- `bash tests/test_sync_pdk_contract.sh`；`ctest --test-dir build-test -LE must_realllm` 全绿（新用例无 `must_realllm`）；
- 独立仓 `PDK_SYNC_NO_GIT=1 bash scripts/sync-pdk.sh`（不 commit/push）；
- 变异/回滚：`budget_limit_usd` 不升硬上限（负向断言）、legacy per-invocation 兼容可选。

## 4. 规范真值表（唯一一次定义；AC-E2-1 交付物）

> 输入元组 = 父 run 限额 × 子 `/__meta__` 限额。所有行均由表驱动测试断言行号 + 三元组 + 可观测输出。
> 符号：`P:<k>=<v>` 父限额；`S:<k>=<v>` 子限额；`→` 输入。

| # | 输入元组（父 × 子） | scope | kind | also | 预期可观测输出 | 读取位置 |
|---|---|---|---|---|---|---|
| T1 父子共存（均未触顶） | P:max_llm_calls=10 × S:max_llm_calls=3；调用 2 次 | none | none | "" | 成功；`error_code` 无；`terminated_by_budget=false` | ChatResult + meta_loop JSON |
| T2 取 min（父先到） | P:max_llm_calls=2 × S:max_llm_calls=5；第 3 次准入 | run | max_llm_calls | "" | 全局失败；`error_code=BudgetExhausted`；`success=false` | ChatResult |
| T3 取 min（子先到） | P:max_llm_calls=10 × S:max_llm_calls=1；第 2 次准入 | subengine | max_llm_calls | "" | 局部硬失败；`ok=false`；`terminated_by_budget=false` | meta_loop JSON |
| T4 预留（admit/settle） | P:max_cost_usd=1.0；admit 后 settle 实际成本 < 1.0 | none | none | "" | 成功；`commit_count==1`；下次 admit 仍允许 | ChatResult + ledger |
| T5 同时触顶归父 run | P:max_llm_calls=1 × S:max_llm_calls=1；第 2 次准入 | run | max_llm_calls | subengine:max_llm_calls | 全局失败（父归因优先） | ChatResult |
| T6 constraint_also | P:max_cost_usd 与 S:max_llm_calls 同请求同时到 | run | max_cost_usd | subengine:max_llm_calls | 全局失败；`also` 非空 | ChatResult |
| T7 优雅收尾（深度） | P 有余额 × S:max_subgraph_depth 耗尽 | subengine | max_subgraph_depth | "" | 优雅收尾；`terminated_by_budget=true`；`error_code=BudgetExhausted` | meta_loop JSON |
| T8 全局失败（父成本） | P:max_cost_usd 到限（settle 后）；下次准入 | run | max_cost_usd | "" | 全局失败；`error_code=BudgetExhausted`；已发生费不反悔 | ChatResult |
| T9 max_turns 非错误 | P:max_turns=2（turn 用尽） | turn | max_turns | "" | `success=true`；`stop_reason=max_turns`；无 error_code | ChatResult / HarnessRunResult |
| T10 零 / 负 / 超大 | P:max_cost_usd ∈ {0,-1}；以及 P:max_llm_calls=INT_MAX | none | none | "" | `≤0` = 不限；超大不溢出（int64 累加/饱和） | 成功路径 |
| T11 恰好等于 | P:max_cost_usd；累计微 USD 恰好 == limit | run | max_cost_usd | "" | 当前请求成功；下一次准入被拒（`used < limit` 判据；整数微 USD/epsilon） | ledger |
| T12 超 1 | 累计 = limit + 1 微 USD | run | max_cost_usd | "" | 下一次准入被拒 | ledger |
| T13 重试 | 一次响应一条目；重试产生新响应 | none | none | "" | 新 `call_id` = 新条目；不重复计上一条（entries=2） | ledger |
| T14 取消后释放 | admit 预留后取消（未响应） | none | none | "" | 未消费预约释放（可用额度恢复）；已 settle 保留 | ledger |
| T15 并发分支竞争 | P 剩余 1 × 2 并行分支各 admit | run | max_llm_calls | "" | 原子准入只 1 个成功；总扣费 == 1 额度（非 N 倍） | ledger + ChatResult |
| T16 局部 llm/node 失败 | P 有余额 × S:max_nodes 耗尽 | subengine | max_nodes | "" | 局部硬失败；`terminated_by_budget=false`；`error_code=BudgetExhausted` | meta_loop JSON |

（≥12 行：T1–T16 共 16 行；覆盖父子共存 / 取 min / 预留 / 同时触顶 / also / 优雅 vs 全局 / max_turns 非错误 /
零负超大 / 恰好等于 / 超 1 / 重试 / 取消后释放 / 并发竞争 / 子局部失败。）

## 5. 风险与回滚

- 风险：发布头 additive 字段 ⇒ 二进制 ABI breaking（AC-E2-9 如实记录）；`budget_limit_usd` 误升硬上限（显式禁止）；
  浮点「恰好等于」歧义（整数微 USD 或显式 epsilon）；`ExecutionBudget` move 语义（不改 + 回归钉住）；
  `IBudgetController` 加纯虚破坏测试替身（不新增纯虚）。
- 回滚：legacy per-invocation 预算模式保留为显式兼容选项；不退回 TLS 权威；不双写两个权威账本。
- **不删旧断言**：`test_meta_loop_bridge.cpp:271-276` 改写时原文逐字保留。
