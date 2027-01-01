# run-ledger-subengine-wiring

**ac_sharing**: full
**source_improvement**: run-ledger-subengine-wiring
**siblings**: []

## Why

- **核查报告（as-of `51caccbc`，`.rddf/reviews/adr-0096-d4-wiring-gap-audit.md`）实测**：D4 `:59` 四类调用面中，生产 `admit`/`submit` **仅** `pdk/chat_session/src/agent_harness.cpp:449/:620`（harness 自身 `llm_call`）；`pdk/loop_agent` 对 `run_ledger`/`RunLedger`/`admit(`/`submit(` 引用 **0**；`generate_subgraph`（`src/modules/executor/node_executor.cpp:682`）/`ProviderLLMTool`（`pdk/loop_agent/src/pdk_entry.cpp:127` 非流式 + `:78` 流式）未接；`SubengineBudget` 生产调用方 **0**；`ToolCallContext.run_ledger` 仅透传（`include/agenticdsl/tools/tool_call_executor.h:221/:403/:435/:634/:653`，消费 0）；`RunLedger::release`（`run_ledger.h:90`）生产调用方 **0**（harness `agent_harness.cpp:560-568` `ExtensionDenied` 早退未 `release` 未 `submit`）。
…

> 完整 Why 见 `.rddf/improvements/run-ledger-subengine-wiring.md`

## What Changes

**In Scope**:

- `pdk/loop_agent/src/pdk_entry.cpp:571` `run_process_task`（`loop/process_task` 工具）→ 取 ledger，`issue_call_id` + `admit`/`submit`。
- `include/agenticdsl/pdk/agent_loops/loop_phases.h:59`/`:126` `run_plan_phase` / `run_verify_phase`（`loop/run_plan` / `loop/run_verify`）→ 需先把 ledger 传入签名。
- `src/modules/executor/node_executor.cpp:682` `execute_generate_subgraph` → 从 `Context`/`ToolCallContext` 的 ledger 做 `admit`/`submit`。
- `pdk/loop_agent/src/pdk_entry.cpp:127` `ProviderLLMTool::generate`（非流式）+ `:78` `generate_stream_delta`（流式；`:118` `tokens_generated=0` 的精度问题一并处理）。
- `SubengineBudget` 父子真值表生产接线：`admit(kind, SubengineBudget* child)`（`run_ledger.h:87`）生产调用方 0 → 接入；`min(父剩余, 子剩余)` 原子预留；**需 per-invocation 适配器**（从 `/__meta__ execution_budget`（`lib/loop/meta_loop.agent.md:4-8`，产 `ExecutionBudget` 非 `SubengineBudget`）映射；owner/生命周期由 design 定）；**三轴**（`llm_calls` / `nodes` / `subgraph_depth`）是否全接由 design 写死。
- `ToolCallContext.run_ledger` 消费点：`tool_call_executor.h:221/:403/:435/:634/:653` 透传 → 消费（谁负责填充 `cx.run_ledger` 由 design 定）。
- **ledger 传递载体**：`execution_policy.h:324` 的 `ctx.run_ledger` 全仓**无生产赋值点**；`LoopScopeBinding`（`pdk_entry.cpp:212-223`）**无 ledger 字段**；`execute_generate_subgraph` 拿到的是 `Context` 不是 `ToolCallContext` ⇒ design 必须选一个载体（扩 `LoopScopeBinding` / 扩 `DispatchContext` / 经 `RunScopeProvider`），并附「未挂账本时逐字不变」负向断言。
- `release` 早退路径：**`admit` 与 `submit` 之间**的失败/取消/异常早退 ⇒ `release`（先例 = `agent_harness.cpp:560-568` `ExtensionDenied`；同批纳入修复或明确交叉归属，不无主）。
- 防双写 / 去重对拍：`CostTrackingDecorator`、`ToolRegistry::cost_callback_`（`engine.cpp:128-131`）与 `RunLedger::submit` 三方记账；**含上面「本地 USD 双加」**；含 `TrackingStream` 估算调用。
- 局部 `max_llm_calls` 与账本真值表：**design 先定义合并规则**（`execution_session.cpp:46` + `node_executor.cpp:657`；注意 `agent_harness.cpp:429` 挂账本时跳过 `llm_call_consumer_`；`node_executor.cpp:657` 仅 `attempt > 0` 调）→ 三轴增量测试（`llm_call` / `node` / `subgraph_depth`）。

### 关键场景

- **混合 run 等式（夹具 a：裸 mock chain，`test_meta_loop_bridge.cpp:394` 型）**：harness turn 调 `loop/meta_loop` → `generate_subgraph` → 内层 provider 响应 ⇒ `sum(provider_usage) == run_ledger == HarnessRunResult/ChatResult`（token 维）、`entry_count == 物理响应数`。
- **不双写（夹具 b：`set_llm_provider` + `CostTrackingDecorator` 链）**：一次响应 ⇒ 账本 1 条 + 本地 USD 只增一次（当前 `cost_callback_` + decorator 会双加，见「共享不变量」）；`commit_count == 1`；重复 `submit(same_call_id)` 仍 1。
- **并行 tool call 批次**：`run_process_task`（`pdk_entry.cpp:571`）在并行 worker 上拿得到 ledger。
- **流式 `llm_call`**：`ProviderLLMTool.generate_stream_delta` 的响应入账（`tokens_generated` 不再恒 0；精度枚举写死）。
- **空文本异常**：`ProviderLLMTool::generate` 在 provider 成功但文本为空/空白时 **throw**（`pdk_entry.cpp:136-142`）⇒ 该路径 token 仍入账。
- **早退泄漏**：`admit` 后 `ExtensionDenied` 早退（`agent_harness.cpp:560-568`）⇒ `release`；`inflight_calls() == 0`。
- **父子限额**：`SubengineBudget` child 与父 run 限额同时存在 ⇒ `min(父剩余, 子剩余)`（D3 真值表）。
- **失败响应**：`submit` 在 `:620` 早于 `!resp.ok` 判断 ⇒ 失败响应也产生 `unavailable` 条目（口径在 AC-9 写死）。

**Out of Scope**:

- token 静默丢失独立小切片 → `run-ledger-token-silent-loss`（H2）。
- L1 USD 入账 / 成本准入缺口 → `run-ledger-usd-cost-wiring`（H3）。
- Q5 名单外 provider 调用面（H4）：只在本提案附录「分类输入」，**不扩本提案范围**；扩范围先报用户确认。
- ADR 正文 / 勾选改写（architect 写集）；不改 ADR-0096 D4 决策句（指针回填由 architect 另 commit）。
- 不改 `enable_turn_loop` 默认、不改 Gate 3/4 条件。

## Capabilities

- D4 `:59` 四类调用面全部入同一 run ledger（token 维）；混合 run `sum(provider_usage) == run_ledger == 投影` 成立。
- `SubengineBudget` 父子真值表生产接线（`min(父剩余, 子剩余)`）。
- `admit` 早退 `release` 不泄漏。
- `CostTrackingDecorator` / `cost_callback_` / `RunLedger` 三方防双写。

## Impact

- **改动面**：`pdk/loop_agent/src/pdk_entry.cpp`、`include/agenticdsl/pdk/agent_loops/loop_phases.h`、`src/modules/executor/node_executor.{h,cpp}`、`src/modules/scheduler/execution_session.cpp`、`src/common/policy/execution_policy.h`、`include/agenticdsl/tools/tool_call_executor.h`、`src/common/runtime/run_ledger.*`、`src/common/tools/registry.cpp`、`src/core/engine.cpp`（防双写需要时）、`pdk/chat_session/src/agent_harness.{h,cpp}`（早退 release）；测试 + 验收报告。
- **风险**：① 跨模块大改（pdk/executor/runtime/policy）⇒ 回归面大；② 与 `CostTrackingDecorator` / `cost_callback_` 双写冲突；③ `SubengineBudget` 真值表并发原子性；④ 旧断言需改写不删；⑤ 混合精度 `add_dim` 缺陷（H3 范围，本提案需知悉）。
- **估时**：中～大（跨 5 个模块的接线 + 表驱动测试）。
- **依赖**：architect 裁决已出（`.rddf/reviews/adr-0096-d4-ruling.md`，commit `ef27f48e`）；H2（token 静默丢失）与 H3（USD 入账）共享「单账本不双写」不变量；**重叠文件**（`cost_tracking_decorator.*`、`budget_controller.*`、`agent_harness.*`、`run_ledger.*`）→ 建议实施顺序：H2 的 call_id 归因契约先于 H3（若 H3 选装饰器/预算回填候选）；H1 可并行。

## Acceptance

- [ ] **AC-1（范围锁 / baseline）**：`<change-base>` = builder 开工基线（`git rev-parse HEAD` 实测）。允许改动文件（白名单，**必须含以下全部**，否则 design 必卡）：`pdk/loop_agent/src/pdk_entry.cpp`（含 `LoopScopeBinding` `:212-223`）、`include/agenticdsl/pdk/agent_loops/loop_phases.h`、`src/modules/executor/node_executor.{h,cpp}`、`src/modules/scheduler/execution_session.cpp`、`src/common/policy/execution_policy.h`、`include/agenticdsl/tools/tool_call_executor.h`、`src/common/runtime/run_ledger.*`、`src/common/tools/registry.cpp`、`src/core/engine.cpp`（若防双写需要）、`pdk/chat_session/src/agent_harness.{h,cpp}`（早退 release）；测试 + 验收报告 + 台账。触碰白名单外文件 ⇒ 停手报用户/planner。不碰 ADR / `lib/**` 语义文件 / Gate 条件。
- [ ] **AC-2（四个物理调用点行为断言，不用 grep 计数）**：对 `pdk_entry.cpp:571`、`loop_phases.h:59/:126`、`node_executor.cpp:682`、`pdk_entry.cpp:127` + `:78` **各有一条测试**：一次真实 provider 响应 ⇒ 账本 +1 条、`total()` 含该响应 token、`commit_count` +1。
- [ ] **AC-3（`call_id` 来源）**：`submit` 的 `call_id` 必须来自 `RunLedger::issue_call_id()`（`run_ledger.h:80/:93`）；反例：自造 id 提交 ⇒ `submit` 返回 false 且被测试捕获。
- [ ] **AC-4（`ProviderLLMTool` 非流式 + 流式 + 空文本异常）**：`pdk_entry.cpp:127` 与 `:78` 均经 `admit`/`submit`；`:118` `tokens_generated=0` 改为 `estimated`/`unavailable` 的明确枚举（不得 0 伪装，有断言）；空文本 throw 路径（`:136-142`）token 仍入账。
- [ ] **AC-5（`SubengineBudget` 父子真值表生产接线 + 三轴）**：`grep -rn 'SubengineBudget' src pdk include --include='*.cpp' --include='*.h' | grep -v run_ledger` 命中 > 0；`admit("llm_call", &child)` 由**生产代码**调用（非测试直调）；`child->llm_calls_used` 随真实响应增长；**三轴**（`llm_calls` / `nodes` / `subgraph_depth`）逐轴测试；`min(父剩余, 子剩余)` 并发原子预留无重复扣费；`/__meta__ execution_budget` → `SubengineBudget` 适配器（owner/生命周期）在 design 写出。
- [ ] **AC-6（`ToolCallContext.run_ledger` 消费点）**：`grep -n 'run_ledger' src/modules/executor/node_executor.cpp` 有新增命中；测试证明「挂账本时子调用入账、未挂时行为逐字不变」。
- [ ] **AC-7（`release` 早退路径）**：仅 `admit` 与 `submit` **之间**的早退路径须 `release`（先例 `agent_harness.cpp:560-568` `ExtensionDenied`）；**已 `submit` 后不得 `release`**（`release` 无条件减计数，`run_ledger.cpp:145-160`）；断言 `inflight_calls() == 0`；`release` 无 call_id 粒度 ⇒ 并发测试固定。
- [ ] **AC-8（防双写 / 去重对拍，含本地 USD 双加）**：一次响应断言 `ledger->entry_count() == 1 && commit_count() == 1`，再调一次 `submit(same_call_id, same_usage)` 后仍为 1（`run_ledger.cpp:169-171` 幂等）；装饰器 + `cost_callback_` 同一响应 → 本地 `total_cost_usd` 只增一次；`TrackingStream` 估算调用纳入。
- [ ] **AC-9（两条夹具分开）**：(a) 混合 run 等式用裸 mock chain（`test_meta_loop_bridge.cpp:394` 型）断言 `U_d == ledger == 投影`；`entry_count == 物理响应数`；(b) 不双写用 `set_llm_provider` + `CostTrackingDecorator` 链（`engine.cpp:284-288`）断言 `commit_count == 1` + 本地 USD 只增一次；**并写明「失败响应是否计入 `commit_count`」口径**（`submit` 在 `:620` 早于 `!resp.ok`）。
- [ ] **AC-10（局部 `max_llm_calls` × 账本真值表：design 先定义合并规则）**：design 给出「局部 `max_llm_calls`（`execution_session.cpp:46` + `node_executor.cpp:657`；注意 `agent_harness.cpp:429` 挂账本时跳过 `llm_call_consumer_`、`node_executor.cpp:657` 仅 `attempt > 0` 调）与 `admit(kind, SubengineBudget*)` 的合并规则」；增量测试覆盖「挂账本 + 局部限额 + 子限额」三轴（`llm_call` / `node` / `subgraph_depth`）；不双扣、不逃逸。
- [ ] **AC-11（旧断言按迁移改写不删）**：受影响断言按新契约改写并保留回归覆盖（不删用例、不加 `SKIP`/`[.]`/`must_realllm`）；`test_meta_loop_bridge.cpp:414-421` 的 `tokens_used == 14` 断言按迁移改写不删。
- [ ] **AC-12（ADR 指针回填 = 两段式，e1-5 AC-9 模式）**：builder 侧 done-when = 验收报告登记「architect 待办：ADR-0096 D4 注记末尾追加已立项指针括注（候选名→实名），不改已有注记句」；architect 侧另 commit 回填。**验收报告不得写「D4 已闭合 / V4 判据全证」类结论**。
- [ ] **AC-13（H4 附录完整性）**：附录 H4 表每行必须有「处置（纳入某 change / 明确非本 run 账本面 + 契约理由）+ 归属人」；**归档时不得存在「待设计定」空行**；不得因附录把 `node_executor.cpp:1283` 等静默捞进 H1。
- [ ] **AC-14（门禁 + 验收报告 + 台账）**：`ctest --test-dir build-test -LE must_realllm -j<budget>` rc=0；验收报告 `.rddf/reviews/run-ledger-subengine-wiring-verify.md` 含 AC 逐条命令与输出摘要；objective §11 台账行；`gen-improvement-index.py --check` / `check_improvement_ledger.py` rc=0。

