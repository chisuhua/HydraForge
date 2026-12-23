# loop-runtime-execution-scope-e2

**ac_sharing**: full
**source_improvement**: loop-runtime-execution-scope-e2
**siblings**: []

## Why

**现状事实（可复核，2026-12-22）**：

- **无 run 级成本上限**：`max_cost_usd` **全库不存在**；`AgentConfig.budget_limit_usd`（`include/agenticdsl/pdk/chat_session.h:192`，默认 1.0）当前**只在 chat 结束后告警**（`pdk/chat_session/src/chat_session.cpp:1034/1069`）⇒ 不是硬上限 ⇒ 一次 run 的真实成本**无界**。
- **父子预算各自为政**：子引擎 `/__meta__` 的 `execution_budget` 是 **per-invocation** 语义（`ExecutionBudget` 的移动构造 / 移动赋值**重置计数器**，`src/core/types/budget.h:41-74`）⇒ 子引擎新建即重置总预算；父 `BudgetController` **只记账不拦截**（`record_llm_call` 只累加 CostTracker，不增 `llm_calls_used`、无前置拦截）⇒ 「`max_turns × per-invocation`」下总成本无界（ADR-0096 选项 F 已否决这种现状）。
- **四处 usage 记账可相加**（ADR-0096 D4 的反面）：harness 累加 `tokens_used`（`pdk/chat_session/src/agent_harness.cpp:544`）、ChatResult 投影（`pdk/chat_session/src/chat_session.cpp:937/1009`）、CostTracker（`src/modules/budget/budget_controller.cpp:100-105`）、`ToolUsage` 聚合（`src/modules/executor/node_executor.cpp:896`），另有第三套读源 `get_session_cost()`（`src/core/engine.cpp:175`）⇒ 同一 provider 响应可能被多处计入。
- **缺失 usage 被伪装成精确 0**：`pdk/loop_agent/src/pdk_entry.cpp:949/959` 在 provider 无 usage 时写 `tokens_used: 0` ⇒ 违反 ADR-0096 D4「不能用 0 或默认价格伪装精确值」。
- **没有关联键**：as-built 契约层**没有** response id（`TurnUsage`（`include/agenticdsl/contract/illm_turn.h:44-52`）、`ChatResult`（`include/agenticdsl/pdk/chat_session.h:289-302`）、`include/` 全域均无 `provider_response_id`）⇒ 「一次响应只记一次」当前**无法被断言**。
- **为什么现在做**：Gate 3（`enable_turn_loop` 默认翻转）与 Gate 4（默认暴露 `loop/meta_loop`）都需要「成本有界 + 取消可靠」作安全前置；E3（ADR-0097）的审计断言要读用量投影 ⇒ E2 是这两道门与 E3 的共同地基。**前置**：`loop-runtime-execution-scope-e1-5` 必须先闭合 provider 权威与取消域（否则账本跑在 provider 权威不唯一的基线上）。

## What Changes

**In Scope**:

- **run 级单账本（ADR-0096 D4 / V4）**：每 run 一个账本对象；一次真实 provider 响应 = 一条条目；harness / ChatResult / CostTracker / ToolUsage 聚合 / 事件 = 该账本的**只读投影**。
- **父子预算真值表（ADR-0096 D3 / V3）**：准入 + 结算两阶段；有效额度 = `min(父剩余, 子剩余)`；父 run 限额为全局硬上限且**优先判定 / 归因**；`constraint_scope` / `constraint_kind` / `constraint_also` 可机判；`max_turns` 用尽不是错误。
- **「不双写权威账本」负向断言（ADR-0096 V5-c）**：按 [v1.1 amendment 的 D3.3](../../docs/adr/adr-0096-v1-1-amendment-verification-testability.md) 定义落地（逐投影逐维度分别相等 + 扣费提交次数 == 1 + 重复投递不变 + 四态精度）。
- **独立 ABI 判定（V6-c）**：基线 ref + 方法 + 报告路径 + `compatible`/`breaking` 结论。
- **ADR-0094 D4 / D6 迁移闭合（V6-d）**：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:271-276`（`tokens_used == 14` / `get_session_cost()` 增长）两行**改写不删**，按 E1 迁移矩阵归 E2。
### 账本的 6 条硬约束（本提案锁定；**布局留 design.md**）
- **每 run 单权威**：账本无 `static` / 无 TLS / 无跨 run 共享可变状态（同一 `ChatSession` 并发 `chat()` 本就不支持 ⇒ 不得引入竞态）。
- **投影只读**：harness / ChatResult / CostTracker / ToolUsage / 事件**不得**向账本 `+=` 写入；**禁止**把多个投影相加当作总用量。
- **一次提交**：`call_id`（账本签发，run 内单调唯一）↔ 一次真实 provider 响应；扣费提交次数 == 1；重复投递 usage ⇒ 账本值与提交计数**均不变**；仅 **open 状态可修订一次**（`estimated → exact`），关闭后拒绝。
- **cost 维度由 L1 装饰器提交**：`TurnUsage.cost_usd`（恒 0）一律 `not_applicable`；宿主传未装饰 provider ⇒ cost `unavailable`。
- **四态精度**：每维度 `exact | estimated | unavailable | not_applicable`；**禁止 0 填充**伪装精确值；`unavailable` 不得参与等式；投影不适用标 `not_applicable`；**按契约应存在却缺失 ⇒ FAIL**。
- **不改契约虚表**：不给 `ITurnProvider` 加虚函数；`IBudgetController` **不新增纯虚**；发布头改动（若动 `AgentConfig` / `execution_policy.h`）**必须**落入 AC-E2-9 的 ABI 判定。
### 预算字段口径（design 前置约束）
- **新增默认关闭的 run 限额**：`max_cost_usd` 等（`≤0` / `nullopt` = 不限）；**不得**把 `budget_limit_usd`（默认 1.0）升级为硬上限（会静默截断既有行为）；`timeout_ms`（默认 300000ms）**不**自动映射 `max_duration_sec`。
- **`ExecutionBudget`**：不改 move 语义（`src/core/engine.cpp:397-407` 可能依赖）⇒ 子引擎**引用父账本**取额度；加一条**钉住当前 move-reset 行为**的回归测试。
- **边界差 1**：`exceeded()`（`>`）与 `try_consume_*`（`>=`）统一时，列出依赖旧语义的既有测试并**改写不删**。

**Out of Scope**:

- **ADR-0096 V1/V2 的 9 个可测子项**（V1-a/c/d/e/f、V2-c/d/e、V5-b）⇒ 归 **`loop-runtime-execution-scope-e1-5`**（本提案的 Out of Scope **逐行引用**该具名 change；该 change 未批准前，本提案**不得进入实施** —— ADR-0096 v1.1 amendment D3.1 的失败条件）。
- **V3/V4 之外**：`max_turns`/事件/重放改造、结构化并发 / `DomainWorkerPool` 行为变更、宿主工具转发开放（ADR-0097）、硬实时取消 / 强杀 provider。
- **不改**：ADR 决策正文、`loop/meta_loop` 入参 schema、`enable_turn_loop` 默认值、事件族（`loop.*` 已退役）、`ErrorCode` 枚举集合、`IBudgetController` 既有虚函数签名；**不引入** `uncensored` 逃生口、**不新增**第二套预算上下文载体（ADR-0096 选项 C 已否决）。
- **不删旧断言**：`test_meta_loop_bridge.cpp:271-276` 等改写时原文保留。
- 不自动执行 `scripts/sync-pdk.sh` 的 commit/push 分支（独立仓发布需用户确认）。

## Capabilities

- **run 级成本有硬上限**：父 run 限额（token / 调用数 / 时长 / 金额）可配置且**前置拦截**，不再只是事后告警。
- **父子预算一套真值表**：并发分支原子预留、无重复扣费、超额可归因（`constraint_scope` / `kind` / `also`）。
- **单一权威账本 + 多投影**：harness / ChatResult / CostTracker / ToolUsage / 事件读同一账本；「不双写」有**可机判的反向指标基线**（提交计数 == 1）。
- **用量精度可区分**：`exact / estimated / unavailable / not_applicable` 四态，不再用 0 伪装。
- **回滚与兼容可演练**：legacy per-invocation 预算模式保留为显式兼容选项，且回滚不依赖 TLS 权威路径。
- **为 Gate 3 / Gate 4 / E3 提供地基**：成本有界 + 审计可读投影。

## Impact

- **改动面**：`src/core/types/budget.h`（**不在** PDK 发布面）+ `src/modules/budget/budget_controller.{h,cpp}`（`IBudgetController` 不在发布面 ⇒ 加虚函数安全，但**不新增纯虚**）+ `pdk/chat_session/src/{chat_session.cpp,agent_harness.*}` + `pdk/loop_agent/src/pdk_entry.cpp`（`tokens_used` 四态）+ `src/modules/executor/node_executor.cpp`（`ToolUsage` 只读聚合）+ `src/core/engine.cpp`（`get_session_cost()` 语义）+ 可能新增账本类型头（**若进发布面 ⇒ AC-E2-9**）；测试：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（改写 :271-276）+ 新增定向用例文件（真值表表驱动 + 账本等式）。
- **风险**：① 账本载体若放进已发布头 ⇒ ABI 风险 ⇒ 必须走 AC-E2-9 判定 ② 预算语义变更影响既有 per-invocation 行为 ⇒ legacy 路径保留为显式兼容选项 + 旧断言改写不删 ③ `budget_limit_usd` 若误升级为硬上限 ⇒ 静默截断既有行为 ⇒ 显式 Out of Scope + 新字段默认关闭 ④ 浮点「恰好等于」歧义 ⇒ 整数微 USD 或显式 epsilon ⑤ `ExecutionBudget` move 语义若被改 ⇒ 依赖 `engine.cpp:397-407` 的路径可能静默失效 ⇒ 改写不删 + 回归钉住 ⑥ `IBudgetController` 若加纯虚 ⇒ 仓内测试替身编译破坏 ⇒ 不新增纯虚。
- **估时**：**5–8 天**（账本载体 + 两阶段准入/结算 + 真值表实现 + AC-E2-4/5/6/7 断言 + V6-c/V6-d + 全量回归 + 独立仓本地验证）。与 E1.5（2.5–3.5 天）合计 **7.5–11.5 天**；两段各自独立 commit（objective Gate 5）。
- **依赖**：**`loop-runtime-execution-scope-e1-5` 先完成**（provider 权威 + 取消域闭合）；[ADR-0096 v1.1 amendment](../../docs/adr/adr-0096-v1-1-amendment-verification-testability.md) 须先获作者批准（判据口径来源）；[ADR-0023 v1.1](../../docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md) 的 wire code 已落地（C3）。
- **后续**：E2 验收通过 ⇒ objective Gate 2 打开 ⇒ 可立项 E3（ADR-0097 V1–V6）。

## Acceptance

- [ ] **AC-E2-1 预算真值表（交付物本身）**：design.md 存在**一张**规范表（真值表只在此处定义一次），覆盖 ADR-0096 V3 的全部子项；每行 = 输入元组（父限额集合 × 子限额集合）+ 预期三元组（`constraint_scope` / `constraint_kind` / `constraint_also`）+ 预期可观测输出（成功/优雅收尾/全局失败 + 错误码）+ 读取位置；表行数 ≥ **12**（含：父子共存、取 min、预留、同时触顶归因父 run、`constraint_also`、优雅收尾 vs 全局失败、`max_turns` 用尽非错误、零/负/超大、恰好等于、超 1、重试、取消后释放、并发分支竞争）。
- [ ] **AC-E2-2 两阶段准入/结算 + 原子预留**：计数型在调用前原子准入（失败即拒）；用量型响应后结算且**已发生费用不反悔**；并发分支共享剩余额度 ⇒ **无重复扣费**（断言准入数 == 剩余额度、总扣费 == 额度而非 N 倍）；声明并断言并发超额上界（在飞调用数 × 单次上限）。
- [ ] **AC-E2-3 边界表驱动**：零 / 负 / 超大 / 恰好等于 / 超 1 / 重试 / 取消后释放 / 并发竞争各有**具名表行**；「恰好等于」用整数微 USD 或显式 epsilon 口径（浮点不得歧义）；取消只释放**未消费**预约，已结算不反悔；重试 = 新响应 = 新条目，不重复计上一条。
- [ ] **AC-E2-4 单账本等式（三独立来源）**：给定一次 provider 响应，`U_d` 取自**测试替身 provider 自己记录**的响应内容（非账本派生）；断言 ① 账本读数 == `U_d` ② 每个适用投影 `project(p, call_id, d) == U_d`（逐维度 `input_tokens` / `output_tokens` / `cost_usd` 分别比较，**不跨维度相加**）③ **扣费提交次数 == 1**；并加**「求和必错」守卫**：对非零 `U_d`，投影求和 ≠ 账本读数（若实现把投影当总量则该用例必须 FAIL）；用例的 `U_d` **每维度 > 0**（杜绝零用量假绿）。
- [ ] **AC-E2-5 不双写负向断言（V5-c）**：按 ADR-0096 v1.1 amendment D3.3 逐维度逐投影落地；不适用投影标 `not_applicable`、按契约应存在却缺失 ⇒ FAIL。
- [ ] **AC-E2-6 重复投递不二次扣费**：同一 usage 经工具链再次投递 ⇒ 账本读数**与**扣费提交计数**均不变**（两个断言）。
- [ ] **AC-E2-7 四态精度**：`exact` / `estimated` / `unavailable` / `not_applicable` 各一行；`unavailable` 不得参与等式（断言 precision 枚举值，**不是**断言数值 == 0）；`estimated` 不与精确值混算；**静态守卫**：不得新增 `tokens_used = 0` 类硬编码 0 填充（现存反面样本 `pdk/loop_agent/src/pdk_entry.cpp:949/959` 须改为四态表达）。
- [ ] **AC-E2-8 D4 / usage 迁移闭合（V6-d）**：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:271-276` 两行**改写不删**（旧断言正文逐字保留）；新断言指向单账本等式；`git diff --numstat` 对该文件只增不减。
- [ ] **AC-E2-9 独立 ABI 判定（V6-c）**：记录基线 ref、所用工具 / 命令、报告路径、`compatible` / `breaking` 结论；**独立仓重构建不得替代** ABI 判定；若本轮改动触及发布头（`src/common/policy/execution_policy.h`、`include/agenticdsl/pdk/chat_session.h`、新增 `AgentConfig` 字段等）⇒ 必须在判定清单内。
- [ ] **AC-E2-10 构建与依赖**：`bash tests/test_sync_pdk_contract.sh` 通过；`ctest --test-dir build-test -LE must_realllm` 全绿且新增用例**无** `must_realllm` 标签；独立仓本地构建 + ctest + examples 通过（`PDK_SYNC_NO_GIT=1`，**不** commit/push 独立仓）。
- [ ] **AC-E2-11 治理回填**：ADR-0096 的 V3/V4 勾选与「AC 映射」按本提案 AC 回填（architect 侧动作；builder 只登记待办）；objective §11 台账追加归档条目。

