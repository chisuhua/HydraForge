# run-ledger-subengine-wiring

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: RunLedger 子引擎/generate_subgraph/ProviderLLMTool 接线（含流式 + release 早退 + cost_callback 防双写）
**Baseline items**: （无）
**架构依据**: [ADR-0096](../../docs/adr/adr-0096-loop-execution-scope-authority.md) D4（`:59` 单账本多投影；2027-01-01 现行口径订正：已接面 = harness 自身 `llm_call` 的次数准入 + token 维投影；未接面 = 子引擎 / `generate_subgraph` / `ProviderLLMTool`）+ D3（`:47`/`:50` 父子预算真值表 / 准入结算）+ D5（适用范围）+ [`.rddf/reviews/adr-0096-d4-ruling.md`](../reviews/adr-0096-d4-ruling.md)（architect 2027-01-01 裁决 Q1=C：先 B 后另案 A → 本提案 = A 段 H1）+ [`.rddf/reviews/adr-0096-d4-wiring-gap-audit.md`](../reviews/adr-0096-d4-wiring-gap-audit.md)（核查报告，as-of `51caccbc`）
**delta**: added run-ledger-subengine-wiring
**语义要求**: 挂载 run ledger 的 run 内，每次真实 provider 响应 MUST 只记一次账（同一 run ledger，`issue_call_id()` 签发 + `submit` 幂等） | 子引擎 / `generate_subgraph` / `ProviderLLMTool`（非流式 + 流式）MUST 经 `RunLedger::admit`/`submit` 入账 | `admit` 与 `submit` 之间的失败/取消/异常早退路径 MUST 调 `release`（已 `submit` 后 MUST NOT `release`） | 账本投影 MUST 只读账本，MUST NOT 与 `CostTracker` / `ToolRegistry::cost_callback_` / `TrackingStream` 双计 | 未挂账本路径（legacy / 无 ledger）行为 MUST 逐字不变

<!-- ledger-required -->

## Status: ✅ SHIPPED（2027-01-02 归档：`openspec/changes/archive/2027-01-02-run-ledger-subengine-wiring/`；实现 commit `09dd2f99`；验收报告 `.rddf/reviews/run-ledger-subengine-wiring-verify.md`；全量 `ctest -LE must_realllm` 405/405；新 capability spec `openspec/specs/run-ledger-subengine-wiring/spec.md`；**architect 待办（AC-12）**：ADR-0096 D4 注记末尾追加已立项指针括注（候选名→实名），不改已有注记句；**不宣称「D4 已闭合 / V4 判据全证」**）

## metis 结论（2027-01-01 · 立项 gap 分析，预算 1 轮 · 批量三份之一）

| metis 面 | 结论（要点） | 本提案处置 |
|---|---|---|
| 隐藏意图 | 真正不变量 = 「一处物理 provider 响应 = 一条账本条目」（`issue_call_id()` + `submit` 幂等；不双写也不静默丢）+ token/USD 各自唯一权威源 + 不得以注记收窄规范 | 新增「共享不变量与接口」段；三份统一负向 AC（不得写「D4 已闭合 / V4 全判据已证」）；范围锁拒绝规则 |
| 歧义（P0） | ① AC-2 grep 与目标文件不自洽（`loop_phases.h` 在 `include/`）；② 「调用面 = loop 名」与物理调用点错配；③ `call_id` 须由 `issue_call_id()` 签发；④ ledger 传递载体未定义（`execution_policy.h:324` `cx.run_ledger` 无生产赋值点；`LoopScopeBinding` 无 ledger 字段；`execute_generate_subgraph` 只有 `Context`）；⑤ `SubengineBudget` 从 `/__meta__ execution_budget` 映射/生命周期未定；⑥ AC-1 范围锁漏文件；⑦ AC-10 把未裁定的合并语义写成「对拍」；⑧ 语义要求未限定挂载口径 | 按建议重写 AC-2（4 个物理调用点行为断言）、补全 AC-1 文件清单、补「ledger 传递载体」design 要求、`SubengineBudget` 适配器要求、AC-10 改「design 定合并规则 + 三轴增量测试」、语义要求加「挂载 run ledger 的 run 内」限定 |
| AI slop 风险 | AC-9 把裸 mock chain（`test_meta_loop_bridge.cpp:394`，无装饰器）与「装饰链验不双写」混成同一夹具；grep 计数当行为 AC；H4 附录「同上」/「待定」无主；「`min(父剩余,子剩余)` 有表驱动测试」把既有测试当新证据 | AC-9 拆 (a)(b) 两条夹具；AC 改行为断言；H4 表填全「处置 + 归属人」；AC-5 要求生产调用 + 三轴增量断言 |
| 缺失的验收标准 | 防双写负向断言（`entry_count()==1 && commit_count()==1`；重复 `submit` 同 id 仍 1）；每调用点「条目+数值」断言；`call_id` 来源断言；早退 `release` 断言（`inflight_calls()==0`）；空文本异常路径（`pdk_entry.cpp:136-142` throw）token 仍入账；流式精度枚举（`:118` → `estimated`/`unavailable`，不得 0 伪装）；H4 附录完整性 AC | 全部写入 AC（AC-2/4/5/7/8/9/11/12/13/14） |
| 边界情况 | `submit` 在 `:620` 早于 `!resp.ok` 判断（失败响应也产生 item）；`admit→submit` 间早退点 = 仅 `agent_harness.cpp:560-568`（其余在 submit 后，误 release 会扣别人）；`release` 无 call_id 粒度；`generate_subgraph` 重试 2 次均入账（`node_executor.cpp:654`）；嵌套深度 admission；ledger `close` 后提交被静默拒；`llm_call_consumer_` 挂账本时被跳过（`agent_harness.cpp:429`）/ 仅 `attempt>0` 调（`node_executor.cpp:657`）；行号 as-of HEAD `ef27f48e`（代码 `51caccbc..HEAD` 零 diff；ADR 行号只引 `:47/:50/:59`） | 写入「边界与夹具约束」；AC-9 定义失败响应计数口径；AC-10 三轴；AC-7 只要求 admit→submit 间早退 |
| 建议修改 | P0 12 条 + P1 3 条（按 metis 逐条采纳） | 见上；P2（估时/重叠文件/实施顺序）写入 Impact |

## 共享不变量与接口（与 `run-ledger-token-silent-loss`、`run-ledger-usd-cost-wiring` 共用）

- **一处物理 provider 响应 = 一条账本条目**：`submit` 的 `call_id` 必须由 `RunLedger::issue_call_id()` 签发（`src/common/runtime/run_ledger.h:80/:93`；`run_ledger.cpp:165` 校验 `issued_`）；同 `call_id` 重复 `submit` 幂等（`run_ledger.cpp:169-171`）；同 `call_id` 不同 usage 的 `submit` **静默返回 false**（不得当正确路径）。
- **token / USD 各自唯一权威源**：本提案不改 USD 维（见 H3）；token 维账本为权威（挂载窗口内），`projected_tokens_consumed()` 只读账本。
- **本地 USD 双加（`CostTrackingDecorator` `cost_tracking_decorator.cpp:42` + `ToolRegistry::cost_callback_` `engine.cpp:130`/`registry.cpp:355/:368/:407` 对同一非流式 LLM tool 响应各加一次 `total_cost_usd`）→ 本提案（H1）「防双写对拍」条款承接**（统一指派，不无主）。
- **负向 AC（三份共同）**：验收报告/commit 不得写「D4 已闭合 / V4 判据全证」类结论；ADR 注记回填仅留待办（architect 写集）。
- **范围锁拒绝规则**：若实施需要触碰 AC-1 白名单外文件 ⇒ 停手报用户/planner，不做静默扩围。
- **行号口径**：代码行号 as-of HEAD `ef27f48e`（`git diff --name-only 51caccbc..HEAD -- src pdk include tests examples lib` 为空）；ADR 行号只引 `:47`/`:50`/`:59`（定位按锚短语）。

## Why

- **核查报告（as-of `51caccbc`，`.rddf/reviews/adr-0096-d4-wiring-gap-audit.md`）实测**：D4 `:59` 四类调用面中，生产 `admit`/`submit` **仅** `pdk/chat_session/src/agent_harness.cpp:449/:620`（harness 自身 `llm_call`）；`pdk/loop_agent` 对 `run_ledger`/`RunLedger`/`admit(`/`submit(` 引用 **0**；`generate_subgraph`（`src/modules/executor/node_executor.cpp:682`）/`ProviderLLMTool`（`pdk/loop_agent/src/pdk_entry.cpp:127` 非流式 + `:78` 流式）未接；`SubengineBudget` 生产调用方 **0**；`ToolCallContext.run_ledger` 仅透传（`include/agenticdsl/tools/tool_call_executor.h:221/:403/:435/:634/:653`，消费 0）；`RunLedger::release`（`run_ledger.h:90`）生产调用方 **0**（harness `agent_harness.cpp:560-568` `ExtensionDenied` 早退未 `release` 未 `submit`）。
- **oracle 复核补充（2027-01-01）**：`ProviderLLMTool` 流式成员 `generate_stream_delta` 已实现（`pdk_entry.cpp:71-119`，`:78` `provider_.generate_stream`、`:118` `tokens_generated=0`）经 `registry.cpp:351-352` 被流式 `llm_call` 调用；`src/common/tools/registry.cpp:352/:363/:397` 是 `ILLMTool` 包装入口且触发 `cost_callback_`（`registry.cpp:353-370,405-407` → `engine.cpp:128-131` `record_llm_call`）；`SubengineBudget` 父子真值表 API 已有单测（`tests/test_run_ledger_truth_table.cpp`），缺生产调用方。
- **architect 裁决（2027-01-01，`.rddf/reviews/adr-0096-d4-ruling.md`）**：Q1=C —— 先 B（as-built 口径订正，commit `ef27f48e`），后另案 A（**本提案**）。
- **不做的后果**：混合 run 下 `sum(provider_usage) != run_ledger`（`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:417-424` 内层 7 token 未入投影、`tokens_used == 14`），V4 原文等式未成立；跨层 Q6 未闭合（ADR-0094 `:109`）；D4 `:59` 规范仍要求四类调用面入同一账本。
- **为什么现在做**：D4 订正注已把缺口具名化（候选名 = 本提案）；后续 loop 切片一律引用 D4 口径。

## What Changes

**In Scope（按**物理调用点**枚举，不用 loop 名代称）**：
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

**Out of Scope**：
- token 静默丢失独立小切片 → `run-ledger-token-silent-loss`（H2）。
- L1 USD 入账 / 成本准入缺口 → `run-ledger-usd-cost-wiring`（H3）。
- Q5 名单外 provider 调用面（H4）：只在本提案附录「分类输入」，**不扩本提案范围**；扩范围先报用户确认。
- ADR 正文 / 勾选改写（architect 写集）；不改 ADR-0096 D4 决策句（指针回填由 architect 另 commit）。
- 不改 `enable_turn_loop` 默认、不改 Gate 3/4 条件。

## 关键场景

- **混合 run 等式（夹具 a：裸 mock chain，`test_meta_loop_bridge.cpp:394` 型）**：harness turn 调 `loop/meta_loop` → `generate_subgraph` → 内层 provider 响应 ⇒ `sum(provider_usage) == run_ledger == HarnessRunResult/ChatResult`（token 维）、`entry_count == 物理响应数`。
- **不双写（夹具 b：`set_llm_provider` + `CostTrackingDecorator` 链）**：一次响应 ⇒ 账本 1 条 + 本地 USD 只增一次（当前 `cost_callback_` + decorator 会双加，见「共享不变量」）；`commit_count == 1`；重复 `submit(same_call_id)` 仍 1。
- **并行 tool call 批次**：`run_process_task`（`pdk_entry.cpp:571`）在并行 worker 上拿得到 ledger。
- **流式 `llm_call`**：`ProviderLLMTool.generate_stream_delta` 的响应入账（`tokens_generated` 不再恒 0；精度枚举写死）。
- **空文本异常**：`ProviderLLMTool::generate` 在 provider 成功但文本为空/空白时 **throw**（`pdk_entry.cpp:136-142`）⇒ 该路径 token 仍入账。
- **早退泄漏**：`admit` 后 `ExtensionDenied` 早退（`agent_harness.cpp:560-568`）⇒ `release`；`inflight_calls() == 0`。
- **父子限额**：`SubengineBudget` child 与父 run 限额同时存在 ⇒ `min(父剩余, 子剩余)`（D3 真值表）。
- **失败响应**：`submit` 在 `:620` 早于 `!resp.ok` 判断 ⇒ 失败响应也产生 `unavailable` 条目（口径在 AC-9 写死）。

## Acceptance Criteria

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

## 边界与夹具约束（必须遵守）

- **`RunLedger::admit(kind, SubengineBudget* child)` 是公共头 API**（`run_ledger.h:87`）+ 真值表单测（`tests/test_run_ledger_truth_table.cpp`）⇒ **不得删 / 不得改签名**（`SubengineBudget` 生产 0 调用方 ≠ 可删）。
- **不得把「透传」当「消费」**：`ToolCallContext.run_ledger` 5 处是透传，消费须新添。
- **`submit` 在 `:620` 早于 `!resp.ok` 判断**（`agent_harness.cpp:620` vs `:657`）⇒ 失败响应也产生 `unavailable` 条目、`commit_count` +1；`admit→submit` 间早退点只有 `:560-568`（`ExtensionDenied`）；`:467` 在 admit 命中时返回（无预留）；`:660-682/:730-737/:796-803` 都在 `submit` 之后 ⇒ 不需 `release`。
- **`generate_subgraph` 重试**：`node_executor.cpp:654` 循环最多 2 次，每次都是真实 provider 响应 ⇒ 两次都应入账。
- **嵌套 / 递归子引擎**：`generate_subgraph` 可再调 `generate_subgraph`；`admit` 深度、child 预算嵌套计数不得线性膨胀；`max_subgraph_depth` 是否入 `admit("subgraph_depth", child)` 由 design 定。
- **`close` 后仍有调用收尾**：`chat()` 在 `chat_session.cpp:982` close；若子调用在 close 后完成，`submit` 静默拒（`run_ledger.cpp:164`）⇒ 断言「close 前已全部入账」或定义行为。
- **四态精度**：`estimated` / `unavailable` / `not_applicable` 不可用 0 伪装（D4）。
- **`max_turns` 用尽非错误**（ADR-0090 §2.10）。
- **与 H2/H3 的边界**：`record_llm_call` 的 token 归因/去重（H2）、USD 入账（H3）不在本提案内；本提案做 `admit`/`submit`/`release` 接线 + 防双写对拍（含本地 USD 双加）。
- **不碰**：`docs/adr/**`；`enable_turn_loop` 默认值；Gate 3/4 条件。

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

## 附：H4 — Q5 名单外 provider 调用面分类输入（design 输入，不扩本提案范围）

> 来源：`.rddf/reviews/adr-0096-d4-wiring-gap-audit.md` §「D4 `:59` 四类是否穷尽」+ oracle 2027-01-01 复核。**只作分类裁决输入**；每行必须给「处置 + 归属人」；**禁止无去向的「均不计入」**；归档时不得留「待设计定」空行。

| 调用点 | 形态 / 上下文 | 处置 | 归属人 |
|---|---|---|---|
| `src/core/context_compactor.cpp:104`（调用方 `src/core/engine.cpp:625`） | `DSLEngine` 级上下文压缩摘要（`ContextCompactorImpl::compact` → `llm.generate`） | **明确非本 run 账本面**（无 run scope / 无 ledger 句柄；`engine.cpp:625` 走 `get_llm_provider()`，属 `DSLEngine` 自身 Budget 面） | 不纳入 run ledger；如需要另立 DSLEngine 预算案（owner: planner） |
| `src/modules/cognitive/gepa_loop.cpp:123` | GEPA 反射生成 `llm_->generate(...)` | **明确非本 run 账本面**（独立反思循环，无 run scope） | 不纳入 run ledger（owner: planner） |
| `src/modules/cognitive/simple_orchestrator.cpp:127` | 认知编排 `llm_->generate(req, token)` | **明确非本 run 账本面**（独立编排入口，无 run scope） | 不纳入 run ledger（owner: planner） |
| `src/modules/skill_interpreter/skill_interpreter.cpp:862` | Skill 子进程经 IPC 调父进程 `llm_provider->generate` | **明确非本 run 账本面**（契约理由：`SkillInterpreter` 由宿主构造注入裸 `ILLMProvider`，其公开 API 无 run scope / `RunLedger` 句柄；当前生产链路 `grep -rn 'SkillInterpreter' src pdk --include=*.cpp` 仅模块自身，未接入 ChatSession/harness 的 `run_ledger` 挂载窗口） | 不纳入 run ledger；若未来接入 run 内执行 ⇒ 随该接入 change（owner: planner） |
| `pdk/chat_session/src/chat_session.cpp:2087`（`Impl::maybe_compact` 定义 `:2023`；`:860` 与 `:963` overflow 调用；`:963` 在 `run_ledger` 挂载窗口 `:939-984` 内） | 现行 `maybe_compact` 摘要调用（**非 legacy**） | **挂载窗口内可达 ⇒ 归属 `run-ledger-token-silent-loss`（H2）** 覆盖（由 H2 AC-3 处理） | H2（`run-ledger-token-silent-loss`） |
| `pdk/chat_session/src/chat_session.cpp:2256`（`switch_branch_with_summary` 定义 `:2227`） | 现行公开 API 分支摘要（**非 legacy**） | **明确非本 run 账本面**（契约理由：该 `ChatSession` 公开 API 不在 `chat()` 的 `run_ledger` 挂载窗口内 —— `run_ledger` 是 `chat()` 内局部对象，调用期外无 ledger 句柄；它直接走 `impl_->turn_provider_->generate`，不建 run scope） | 不纳入 run ledger（owner: planner；若未来纳入某 run 再由该 change 接） |
| `src/modules/executor/node_executor.cpp` `execute_yield`（YIELD 节点 `llm_provider_->generate_stream(req, token)`；锚 `YieldMode::NEXT/CONTINUE` 分支，不引行号） | YIELD 节点 `generate_stream(req, token)`（流式） | **应纳入 run 账本（归属另案，非本 H1）**：YIELD 在 `ExecutionSession` 内执行，其 `llm_provider_->generate_stream` 属 run 作用域内物理 provider 响应，按「一处物理响应 = 一条账本条目」应经 `RunLedger::admit/submit`；本 H1 不静默捞入（AC-13 明禁） | planner 另案立项（owner: planner） |
| `src/common/tools/registry.cpp:352` + `pdk/loop_agent/src/pdk_entry.cpp:78` | `ProviderLLMTool` 流式（`ILLMToolStreaming::generate_stream_delta`）经 `registry.cpp:351-352` | **纳入 H1**（已并入本提案 In Scope） | H1 |
| `pdk/chat_session/src/agent_harness.cpp:609` | harness 自身 `generate_stream`（已接面 `:620` `submit`） | **已接面**（token 维；USD 维未入，见 H3） | — |
| `src/common/llm/*` 6 处（`illmprovider_decorator.cpp:53`、`orchestration_illm_provider.cpp:75`、`routing_provider.cpp:255`、`run_scope_provider.h:37`、`serializing_decorator.cpp:76`、`turn_provider_adapter.cpp:134`） | 装饰器 / 适配器链透传 | **非独立响应面**（透传，不独立记账） | — |
| 其余全局 `generate_stream(` 调用面（H1 归档前逐点核查） | `grep -rn -- "->generate_stream(\|\.generate_stream(" src pdk include examples` 生产调用面全集：`src/common/llm/illmprovider_decorator.cpp:53`、`orchestration_illm_provider.cpp:75`、`routing_provider.cpp:255`、`run_scope_provider.h:44`、`serializing_decorator.cpp:76`、`turn_provider_adapter.cpp:134`（装饰器/适配器链透传，非独立响应面）、`pdk/chat_session/src/agent_harness.cpp:620`（已接面，见上）、`pdk/loop_agent/src/pdk_entry.cpp:131`（ProviderLLMTool 流式 = 纳入 H1，见上）、`src/modules/executor/node_executor.cpp` `execute_yield`（YIELD ⇒ 另案，见上）、`examples/turn_loop/turn_loop.cpp:95`（示例透传装饰器，非生产响应面） | **本轮已逐点归类完成（无剩余未分类点）**：无新增需纳入 H1 的调用面 | planner（H4 定稿完成） |
