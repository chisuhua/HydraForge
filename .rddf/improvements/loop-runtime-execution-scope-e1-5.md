# loop-runtime-execution-scope-e1-5

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: loop run scope 残留子项闭合：provider/取消/生命周期补测 + fork 与嵌套路径的 provider 权威修复（ADR-0096 V1/V2）
**Baseline items**: （无）
**架构依据**: [ADR-0096](../../docs/adr/adr-0096-loop-execution-scope-authority.md)（V1/V2 判据；按 [ADR-0096 v1.1 amendment](../../docs/adr/adr-0096-v1-1-amendment-verification-testability.md) 的 D2 替换文本 + D3.2 原子归属矩阵收窄）、[ADR-0094](../../docs/adr/adr-0094-meta-loop-harness-bridge.md)（§五 V7 迁移后双态；D5 子引擎工具面白名单）、[ADR-0097](../../docs/adr/adr-0097-subengine-capability-approval-audit.md)（工具面/审批/审计边界；**provider 传播不归 0097**）、objective：[objective-loop-runtime-hardening](../roadmap/objectives/objective-loop-runtime-hardening.md)（Gate 1 条件性通过；§10 E1.5 候选）
**delta**: added loop-runtime-execution-scope-e1-5
**语义要求**: run 级执行作用域 MUST 是 provider 的**唯一**权威，在**所有可达子引擎路径**上成立 | scope 命中时 provider 取值唯一来源 = run scope resolver，MUST NOT 回退 TLS 权威路径 | 取消域 MUST 贯通到工具执行、调度器、子引擎、并行 worker 与 **DSL fork 分支内的 tool_call/dsl_call** | 取消或异常结束后 CancellationRegistry 活跃条目数 MUST 归零 | provider 生命周期 MUST 由宿主明确持有，MUST NOT 出现悬垂 | 旧测试断言 MUST 改写而非删除（保留回归覆盖） | 未支持路径（同一 session 并发 `chat()`、FT-1/FT-2 两个不可达窄组合）MUST NOT 被当作「已通过」

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-23：AC-E15-1..AC-E15-8 全部通过（verdict 8/8 pass，cache codebase_commit 3a72e3ad）；实现 commit 3a72e3ad（main 归档后 00f55fcd）；归档 openspec/changes/archive/2026-12-23-loop-runtime-execution-scope-e1-5/；守卫 ctest -LE must_realllm 390/390 PASS）

## metis 结论（2026-12-22 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | E2（预算/账本）的前置不是「先把账本做出来」，而是「**provider 权威与取消域在所有可达路径上成立**」——否则 E2 的单账本等式跑在一个 provider 权威不唯一、取消不贯通的基线上，归因不可信（同一 provider 调用可能经不同路径重复计入） | 本提案排在 E2 之前；AC 明确「provider 权威唯一性」为 E2 的前置前置 |
| 歧义（P0） | ① 残留子项的**归属**：9 个可测子项 + 2 处实现缺陷原无 change 覆盖（ADR-0096 头部「残留子项归属」行）② 「嵌套子引擎」到底指 `meta_loop → meta_loop`（不可达）还是 `loop/run → loop/execute_plan`（**可达**）③ 「fork 分支取消」是否被 L-C7 一并禁掉 | ① 归属见 [ADR-0096 v1.1 amendment](../../docs/adr/adr-0096-v1-1-amendment-verification-testability.md) D3.2 原子矩阵（本提案承接 V1-a/c/d/e/f、V2-c/d/e、V5-b 共 9 行，逐行落地）② **可达的是 `loop/run → loop/execute_plan`**（`pdk/loop_agent/src/pdk_entry.cpp:212` `register_react_support_tools_for_child` 向 child 注册子引擎工具，`:409-431` `run_execute_plan` 新建 child `DSLEngine`）；`meta_loop` 内递归因白名单不可达 ⇒ 归 FT-1 不测 ③ L-C7 只拒 fork 内 `GENERATE_SUBGRAPH`（`src/modules/parser/markdown_parser.cpp:45-86`），**不拒** fork 内 `tool_call` —— `lib/loop/fork_join.agent.md:19-42` 的 `task_a/b/c` 就是 fork 分支内 `tool_call loop/process_task` ⇒ 该取消子项**可达且带缺陷** |
| 歧义（P1） | ① 「不同 run 不串 provider」是否含同 session 并发 `chat()`（E1 已登记不支持）② 「无悬垂」与「provider 隔离」是否等价 ③ fork 内 provider 的**权威来源**该走 scope 还是保留 TLS | ① 同 session 并发 `chat()` = **未支持**路径，本提案**不覆盖、不宣称合规**（开放须另立 change）；只覆盖「同 session **串行**前后 `chat()`」② 不等价：隔离 = 不互串，悬垂 = 生命周期 ⇒ 拆成 V1-c（隔离）与 V1-f（生命周期）两条 ③ scope 命中时 resolver 是**唯一**来源，legacy 直调保留 TLS 兜底（与 ADR-0096 D2/D5 一致，不新增第二套上下文） |
| 缺失 AC | 原 ADR 判据是散文；未指明载体、未区分「补测试」与「需实现修复」、未要求判别力证据 | 每条 AC 点名 `测试文件:SECTION` + 预期 + **变异实验**要求（去掉修复 ⇒ 用例必须 FAIL） |
| AI slop 风险 | ① 「无 TLS 权威」用 `grep -c tls_parent_provider == 0` 当判据（legacy 直调分支**合法**保留命中）② 只断言值不断言次数 ③ 顺手改 fork/调度语义 ④ 引入第二套 provider 上下文（ADR-0096 选项 C 已否决）⑤ 顺手改 `enable_turn_loop` 默认值或默认暴露 `loop/meta_loop`（Gate 3/4 未到）⑥ 删旧断言 | ① 判据 = **命中行集合 ⊆ 白名单行集合**（不是计数为 0）② 「双计」类断言一律含**扣费/调用次数**断言 ③ fork 只做「把 scope/token 传进去」，不改 fork 行为 ④ 硬约束：不得新增第二套 provider 上下文载体 ⑤ 显式列入 Out of Scope ⑥ `git diff --numstat` 只增不减 + 旧 SECTION 标题逐字保留 |
| 边界情况 | 宿主中途换 provider、旧 run 析构顺序、provider 抛异常、取消落在 provider/工具/fork/并行 worker 四个窗口、fork 分支并发、嵌套子引擎 provider 缺失 | 逐条落 AC（provider 切换 + 析构顺序用例；四窗口取消用例；fork 分支并发用例；嵌套 provider 缺失 ⇒ `ProviderNotConfigured` 原文） |
| 建议修改 | 14 条（P0 7 / P1 5 / P2 2） | 全部处置：归属矩阵承接 / 嵌套与 fork 路径事实纠正 / 三层拆分（隔离 vs 生命周期）/ 变异实验判别力 / 命中集合判据 / 次数断言 / 不做项清单 |

## Why

**现状事实（可复核，2026-12-22）**：

- **E1 已落地但判据未闭合**：E1（实现 commit `e34a5c9a` / 主线 `533bf94f`，归档 `openspec/changes/archive/2026-12-22-loop-runtime-execution-scope-e1/`，验收 26/26 pass）建立并落地了 run 级作用域（provider resolver + 取消域 + `RunScopeProvider`）。但 ADR-0096 的 V1/V2 共有 **9 个可测子项**在 E1 中未闭合（ADR-0096 头部「残留子项归属」行 + v1.1 amendment D3.2 矩阵）。
- **其中 2 个是实现缺陷，不是缺断言**：
  - **`loop/process_task` 仍走 TLS provider + 空 token**（`pdk/loop_agent/src/pdk_entry.cpp:372-394`：`tls_parent_provider->generate(req, std::stop_token{})`）⇒ fork 分支内的 provider 调用**不经 run scope 权威**（违反 ADR-0096 D2/D5「不依赖 thread_local 全局指针」）**且取消不贯通**（空 token）。而 `lib/loop/fork_join.agent.md:19-42` 的 `task_a/b/c` 正是 fork 分支内的 `tool_call loop/process_task` ⇒ **这条路径在生产模板里真实可达**。
  - **嵌套子引擎的 provider 传播未按 scope**：`run_execute_plan`（`pdk/loop_agent/src/pdk_entry.cpp:409-431`）新建 child `DSLEngine`，并由 `register_react_support_tools_for_child`（`:212`）向 child 注册 `loop/process_task`（`:262-277`）与 `loop/execute_plan`（`:280-295`）⇒ `loop/run → loop/execute_plan` 嵌套对象**当前存在**，其 provider 取值与隔离尚未纳入 scope。
- **为什么现在做**：E2（父子预算真值表 + 单账本）的正确性依赖「provider 权威唯一 + 取消域贯通」在**所有可达路径**上成立。若先做账本，E2 的「每次真实 provider 响应只记一次」（ADR-0096 D4）就跑在「同一 provider 调用可能经 fork/嵌套路径重复计入」的基线上 ⇒ 单账本等式失去判别力，且「不双写权威账本」这条反向指标无法建立基线。
- **窗口事实**：ADR-0095 阶段 B（`enable_turn_loop` 默认翻转，Gate 3）与默认暴露 `loop/meta_loop`（Gate 4）都要求「成本有界 + 取消可靠」作安全前置 ⇒ 本提案与 E2 是这两道门的前置链。

## What Changes

### In Scope（9 个可测子项 + 2 处实现修复 —— 逐行对应 ADR-0096 v1.1 amendment 的 D3.2 原子矩阵）

| 矩阵行 | 子项 | 性质 | 本提案处置 |
|---|---|---|---|
| V1-a | 同 turn 并行 `loop/meta_loop` + `calculate` 均成功 | 补测试 | 新增并行批次用例（一条 meta_loop + 一条 calculate） |
| V1-c | 同一 session 内**串行**前后 `chat()` run 的 provider 切换不互串 | 补测试 | 同 session 串行两次 `chat()`，各自 provider，断言按调用归属 |
| V1-d | 嵌套子引擎（`loop/run` → `loop/execute_plan`）不串 provider，且不经 TLS 取 provider | **需实现修复** | child engine 注册的工具经**父 run scope resolver** 取 provider + 继承 scope cancel token；scope 命中时不读 TLS |
| V1-e | harness/chat 路径无 TLS 权威（legacy TLS 仅作显式 fallback） | 补测试（断言补强） | 判据 = `tls_parent_provider` **命中行集合 ⊆ 白名单行集合**（列白名单 file:line），不是计数为 0 |
| V1-f | provider 生命周期：宿主活到所有引用它的 run join；正常析构路径无悬垂 | 补测试 | provider 切换 + 析构顺序用例（换 provider 后旧 run 不读新 provider；会话析构后无 UAF） |
| V2-c | **外部 token → 工具中** | 补测试 | 外部 `stop_token` 抵达阻塞工具并取消（E1 只覆盖了 `request_stop()` → 工具） |
| V2-d | **DSL fork 分支内 `tool_call`/`dsl_call`（含 `loop/process_task` 内 provider 调用）的取消** | **需实现修复** | fork 内 `loop/process_task` 改经 scope resolver 取 provider + 传 scope cancel token（**不再传空 token**）；legacy 直调保留 TLS 兜底 |
| V2-e | 外部 token → 并行 tool worker 批次 | 补测试 | 外部 token 抵达并行批次内的在途 provider 调用 |
| V5-b | 实际回滚切换演练 | 补证 | 按归档 change `design.md` §5 的四步切换回滚路径，**重跑对照用例**并留输出对照（不是只核对步骤文本） |

**实现修复的硬约束**：

- **不得引入第二套 provider 上下文载体**（ADR-0096 选项 C 已否决：禁止把 `ILLMProvider*` 塞进 `ToolCallContext`）；scope 命中分支的 provider 取值来源唯一 = run scope resolver。
- **不改** `ITurnProvider` 虚表（`include/agenticdsl/contract/illm_turn.h` ∈ PDK_CONTRACT_DEPS）、`loop/meta_loop` 入参 schema、`enable_turn_loop` 默认值、事件族、`ErrorCode` 枚举集合。
- **fork 只做「把 scope/token 传进去」**，不改 fork 的调度语义；嵌套子引擎**不新建** child scope（child 的 run scope 生命周期挂在父 run 内）。
- 子引擎的**工具白名单与审批面不变**（ADR-0097 范围外，本提案只管 provider 传播与取消）。

### Out of Scope（明确不做）

- **ADR-0096 V3/V4**（父子预算真值表 / 单账本多投影）、**V5-c「不双写权威账本」负向断言**、**V6-c 独立 ABI 判定**、**V6-d D4·usage 两行迁移** ⇒ 归 `loop-runtime-execution-scope-e2`（本提案在 E2 的 `Out of Scope` 中被逐行引用）。
- **FT-1 / FT-2** 两个不可达窄组合（`meta_loop` 内递归创建子引擎 / fork 分支内的 `generate_subgraph`）⇒ **不测**；触发条件与重新裁决路径见 ADR-0096 v1.1 amendment 的 future tracker 段。
- **同一 session 并发 `chat()`** ⇒ E1 已登记为**未支持**路径（`current_token_` / `current_cancellation_id_` 单值无锁）⇒ 本提案不覆盖，**也不得据本提案宣称合规**；开放须另立 change 并补并发 run 隔离判据。
- 不做硬实时取消 / 强杀 provider；不改 ADR 决策正文；不删旧测试断言；不引入 `uncensored` 逃生口；不做结构化并发 / Replay / ContextProjection 改造；不复用事件族 `loop.*`。
- 不自动执行 `scripts/sync-pdk.sh` 的 commit/push 分支（独立仓发布需用户确认）。

## Acceptance Criteria

- [ ] **AC-E15-1 provider 权威矩阵**（V1-a / V1-c / V1-d / V1-e / V1-f）—— 载体：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（新增 SECTION）+ `tests/test_run_scope_provider.cpp`。五条子项各一条断言：(a) 同 turn 并行 `loop/meta_loop` + `calculate` 两条均 `ok=true`；(b) 同 session 串行两次 `chat()` 各自 provider 按调用归属；(c) 嵌套子引擎（`loop/run` → `loop/execute_plan`）取到 scope provider 且不读 TLS；(d) `tls_parent_provider` 命中行集合 ⊆ 白名单行集合（白名单以 file:line 列出，与 `design.md` §D4 分支清单同源）；(e) 换 provider 后旧 run 不读新 provider + 会话析构后无 UAF。
- [ ] **AC-E15-2 取消域覆盖**（V2-c / V2-d / V2-e）—— 载体同上 + 新增 fork 模板用例（构造 `lib/loop/fork_join.agent.md` 形态的 fork 图）。三条断言：(a) 外部 token 抵达阻塞工具并取消；(b) fork 分支内 `tool_call` 的 provider 调用被 scope token 取消（错误码 `Cancelled`）；(c) 外部 token 抵达并行批次内在途 provider 调用。
- [ ] **AC-E15-3 修复的判别力（变异实验）**：临时移除「fork 内 scope provider 传递」后 AC-E15-2(b) 必须 FAIL；临时移除「scope cancel token 传递」后 AC-E15-2(b)/(c) 必须 FAIL；临时移除「child engine 继承父 scope」后 AC-E15-1(c) 必须 FAIL。三个变异实验的失败输出记入验收报告后**恢复实现**。
- [ ] **AC-E15-4 生命周期与残留**：取消 / provider 抛异常 / 嵌套 provider 缺失 四条路径后 `CancellationRegistry` 活跃条目数 == 0（复用 `tests/test_chat_session_llm_scope.cpp` 的既有断言口径）；嵌套 provider 缺失时错误码为 `ProviderNotConfigured` 原文（不得降级为 `Unknown`）。
- [ ] **AC-E15-5 回滚演练（V5-b）**：按归档 change `design.md` §5 的四步切换回滚路径（单点回滚开关 / 取消域回滚 / 库内对照组 / 不得回退项），重跑对照用例并留**输出对照**（切换前 vs 切换后）。
- [ ] **AC-E15-6 旧断言保留**：`git diff --numstat examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 只增不减；被改写的旧 SECTION 标题逐字仍存在（如 `no TLS provider and no run scope -> ProviderNotConfigured (V7)`、`legacy direct call: no scope token -> an in-flight provider call is not interrupted (V7)`）。
- [ ] **AC-E15-7 构建与依赖**：`bash tests/test_sync_pdk_contract.sh` 4/4 通过；`ctest --test-dir build-test -LE must_realllm` 全绿且新增用例**无** `must_realllm` 标签；独立仓本地构建 + ctest + examples 通过（`PDK_SYNC_WORK_DIR=... PDK_SYNC_NO_GIT=1 bash scripts/sync-pdk.sh`，**不** commit/push 独立仓）。
- [ ] **AC-E15-8 治理回填**：ADR-0096 的 V1/V2 勾选状态与「AC 映射」按本提案 AC 回填（architect 侧动作，builder 不得单方面改已签批 ADR 正文 —— 本条只登记待办）。

## Capabilities

- **provider 权威在所有可达子引擎路径上唯一**：fork 分支与嵌套子引擎不再依赖 TLS 权威路径（AC-E15-1）。
- **取消域在四个位置可观测**：工具中（外部 token）、fork 分支内、并行 worker、provider 中 —— 且取消后注册项零残留（AC-E15-2/4）。
- **provider 生命周期有守卫**：宿主换 provider / 会话析构两条路径不再产生串 provider 或悬垂（AC-E15-1(e)）。
- **回滚路径可演练**（不是只有步骤文本），为 E2 的回滚演练提供同口径样板（AC-E15-5）。
- **E2 获得干净基线**：provider 权威唯一 + 取消贯通 ⇒ 单账本等式有判别力。

## Impact

- **改动面**：`pdk/loop_agent/src/pdk_entry.cpp`（`run_process_task` 的 provider/token 取值 :372-394；`run_execute_plan` 的 child engine scope 继承 :409-431；`register_react_support_tools_for_child` :212-296）；`pdk/chat_session/src/chat_session.cpp`（scope 在嵌套路径的可达面，必要时 additive）；`include/agenticdsl/pdk/chat_session.h`（**仅** additive 且不改既有签名）；测试：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（新增 SECTION）+ 新增定向用例文件（fork 模板用例）。
- **风险**：① `run_process_task` 改 scope 取值可能影响 legacy 直调路径 ⇒ 必须保留 TLS 兜底并以 AC-E15-1(d) 的白名单判据锁住；② child engine 继承父 scope 涉及生命周期（child 工具的 provider 引用不得活得比父 run 长）⇒ 复用 E1 的 scope guard 纪律；③ fork 内 provider 调用当前是 TLS + 空 token，修复后**行为变化**（取消会真的生效）⇒ 以 AC-E15-3 变异实验保证判别力；④ ASan 无 UAF 一项由 CI `asan` preset 承担（本机不声称已跑 ASan）。
- **估时**：**2.5–3.5 天**（2 处实现修复 + 6 条补测 + 1 条回滚演练 + 判别力变异实验 + 全量回归与独立仓本地验证）。
- **依赖**：[ADR-0096](../../docs/adr/adr-0096-loop-execution-scope-authority.md) V1/V2（判据口径以 [ADR-0096 v1.1 amendment](../../docs/adr/adr-0096-v1-1-amendment-verification-testability.md) 为准，**该 amendment 须先获作者批准**）；[ADR-0094](../../docs/adr/adr-0094-meta-loop-harness-bridge.md) V7/D5；objective Gate 1（条件性通过）；前置 change：无（E2 依赖本提案，非本提案依赖 E2）。
- **后续**：`loop-runtime-execution-scope-e2`（V3/V4 + V5-c/V6-c/V6-d）—— 本提案是其**前置**（provider 权威 + 取消域须先闭合）。
