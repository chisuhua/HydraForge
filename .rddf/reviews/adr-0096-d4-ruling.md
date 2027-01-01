# ADR-0096 D4「同 run ledger」口径裁决记录（architect · 2027-01-01）

> **裁决者**: architect（HydraForge Solo Dev 单人开发模式下由 agent 代拟）
> **触发**: `feedback-20261231-001`（kind=ac-fail；ref_change=`adr-0096-d4-run-ledger-wiring-gap-audit`）
> **输入**: ① `.rddf/reviews/adr-0096-d4-wiring-gap-audit.md`（as-of `51caccbc`；AC-1..AC-12）；② `feedback-20261231-001`；③ ADR-0096 D4/D5/V4 原文；④ ADR-0094 `:4`/`:67`/`:80`/`:91`/`:109`；⑤ metis 1 轮 gap 分析（2027-01-01）；⑥ oracle 第 1 轮 REJECT（B1–B6 必改）+ 第 2 轮复审
> **意图（用户 2027-01-01 批准）**: Q1=C（先 B 改口径，后另案 A 改接线）；Q2 V4 保持 `[x]` 加覆盖限定；Q3 ADR-0094 `:67`/`:80` 同步限定；Q4 token 静默丢失另案小切片；Q5 D4 名单注明非穷尽 + 排除项。

---

## 一、裁决结论（Q1–Q5）

| # | 问题 | 裁决 | 落地 |
|---|---|---|---|
| Q1 | D4 `:59` 口径归属 | **C（先 B 后另案 A）**：本轮先按 B 记录 as-built 接线现状（**不改 `:59` 决策规范本身**）—— **已接面（限定维）= harness `llm_call` 的次数准入（`admit("llm_call")`）与 token 维 `submit`/账本投影**（`pdk/chat_session/src/agent_harness.cpp:449` / `:620` / `:621-626`）；**USD 维未入 RunLedger**（`TurnProviderAdapter` 链 `cost_usd` 恒 0 → `not_applicable` → `cost_micro_` 不增）；子引擎 / `generate_subgraph` / `ProviderLLMTool`（非流式 + 流式）未接（另案）；`RunLedger::release` 生产调用方 0 | ADR-0096 D4 `:59` 后加「2027-01-01 现行口径订正」3 行 blockquote 注记（决策句原文不改）；另案交 planner 立项 |
| Q2 | V4 勾选证据覆盖 | 保持 `[x]` 不动；行首加「**2027-01-01 覆盖限定**」：**本限定仅说明既有勾选证据的覆盖面，不改 V4 判据原句含义** —— 已证面（限定维）= harness 自身 `llm_call` 的 **token 维**投影等式 / 不双写 / 精度四态；未覆盖 子引擎 / `generate_subgraph` / `ProviderLLMTool` 面；`sum(provider_usage)` 按 run 内全部 provider 独立响应计量时，含未接内层调用的混合 run 在 as-built 下等式不成立（如 `test_meta_loop_bridge.cpp:417-424` 内层 7 token 未入投影，`tokens_used` 为 14）；保持 `[x]` 系用户 2027-01-01 裁决保留 E2 历史勾选并另案跟踪缺口 | ADR-0096 V4 行首括注（证据句不动） |
| Q3 | ADR-0094 `:67`/`:80` | 在 B 中一并同步限定（各加括号限定，不改原句）；`:67` 收窄到与 `:91`/`:109` 同级精度（`loop/meta_loop` 的 `/__meta__` 局部预算 ≠ 其余子引擎）；`:4` 补最小指针 | ADR-0094 `:4`/`:67`/`:80` 括注 |
| Q4 | token 静默丢失链路 | **独立另案小切片**（不并入本轮；**不预设「H1 接线后自动闭合」**）；措辞带三条件，且对「挂载窗口内任何未经账本 submit 的 `CostTrackingDecorator` 调用方」成立（harness `overflow` 压缩摘要 `chat_session.cpp:963→:2087` 亦属潜在触发路径）；**不得只改 `budget_controller.cpp:104-106` 本地计数开关**（投影只读账本 / 破坏 `tokens_consumed==0` 不双写断言 / `record_llm_call` 无 `call_id` 与拆分） | ADR-0096 D4 订正注「代价」句 + 移交 H2 |
| Q5 | D4 `:59` 名单穷尽性 | **非穷尽**；「不并入本次 `:59` 名单条文」**≠ 免记账/免预算或豁免后续对账裁决**。名单外 = `src/core/context_compactor.cpp:104`、`src/modules/cognitive/gepa_loop.cpp:123`、`src/modules/cognitive/simple_orchestrator.cpp:127`、`src/modules/skill_interpreter/skill_interpreter.cpp:862`；`pdk/chat_session/src/chat_session.cpp:2087`（现行 `Impl::maybe_compact`，定义 `:2023`；`:860` 与 `:963` overflow 调用，后者的 `run_ledger` 挂载窗口 `:939-984` 内）与 `:2256`（现行 `switch_branch_with_summary`，`:2227`）**均非 legacy DSL 路径**；`src/common/tools/registry.cpp:352`/`:363`/`:397` 是 `ILLMTool` 包装入口（`ProviderLLMTool` 即经此被 `node_executor.cpp:209`/`:319`/`:406` 调用）且触发 `cost_callback_`（`registry.cpp:353-370,405-407` → `engine.cpp:128-131` `record_llm_call`）—— 与 `ProviderLLMTool` 属同一物理调用的包装/记账链而非独立响应面，接线与 Q4 须一并做防双写/去重对拍；`ProviderLLMTool` **流式成员已确认未接**（`pdk_entry.cpp:71-119`，`:78` `provider_.generate_stream`、`:118` `tokens_generated=0`，经 `registry.cpp:351-352` 被流式 `llm_call` 调用）并入移交 H1；其余全局 `generate_stream(` 调用面本轮未核查 | ADR-0096 D4 订正注「`:59` 名单四类非穷尽」句 + 移交 H4 |

**效力判定**：本次属 **as-built 接线事实与既有证据覆盖面的注记，不改 D4/V4 判据含义与勾选，故非 amendment**。先例 `adr-0094:109` 是负面清单现状注（明写不解除限制），`adr-0096-e1-5-tls-whitelist-ruling.md` 仅改测试编码（判据范围未变），二者**均不授权以注记收窄规范口径**；**若未来要把现行规范要求正式收窄为 harness-only 或改写 V4 判据文本，须走 ADR-0096 v1.2 amendment**（GitHub issue 自审 + 作者批准 + 24h cooling-off，或由作者原话显式覆盖；依据 `adr-0095-v4-tool-cancel-ruling.md:18-19,:52,:82`）。用户 2027-01-01 批准了本轮注记方向，非 amendment 落地无需重复索批。

**不改动的**：
- D4 决策句原文（`:59`）与其余 bullet（投影清单 / 不双计 / 精度）原文不动（仅其后追加注记）；
- D3 `:47`/`:50`、D5 适用范围 bullet（同源面）：「引用不裁决」；范围/规范声明 ≠ 已接；
- V1/V2/V3/V5/V6 勾选与判据文本不动；V4 勾选 `[x]` 不动（仅行首加限定）；
- V4 引用的旧行号 `chat_session.cpp:1192-1198`（E2 期 as-of）不改写，只在限定注中注明现位 `:1204-1208`；
- 不改代码 / 测试 / improvement / objective（architect 写集外）；不改 Gate 3 / Gate 4 / T1 / T2 条件；不改 objective `done-when #1`（保持未达成即可）；
- `docs/architecture/sota-agent-engine-principles-2026-12.md:80` 与 `loop-contracts-observability-2026-12.md:98` 各加同型「目标设计口径 + as-built 指针」注（含 `ToolUsage` 非账本投影 / `CostTracker` USD 非账本投影）；`loop-cleanup-plan-2026-12.md:243` 已加指针注；
- `docs/README.md:108` 摘要重复旧口径 ⇒ 归 planner/授权同步项（H7），不阻塞本轮。

## 二、选项对比

| 选项 | 结论 | 理由 |
|---|---|---|
| A 改接线 | ❌ 本轮不选（另案） | 跨 `pdk/loop_agent` / `src/modules/executor` / 工具包装层；`SubengineBudget` 父子真值表与既有 `max_llm_calls` 局部扣减如何合并仍「待证」；`CostTrackingDecorator` + `ToolRegistry::cost_callback_` + 新增 `submit` 三方记账未理清前接线易把 token 黑洞修成双写/双扣 USD |
| **B 改口径（本轮，限定为 as-built 事实 + 证据覆盖面注记）** | ✅ 采纳（本轮 = B 段） | docs-only；立即消歧；不阻塞 Gate 3（核查报告判 Gate 3 影响 = 否）；为另案 A 提供明确前置。**注意**：B 单独（不立 A）会制度化为「跨层 Q6 未闭合 / 混合 run 21≠14」，故取 C |
| **C 先 B 后另案 A** | ✅ 采纳（最终方向） | 先口径事实收敛（本轮），再另案立项（planner，H1） |
| D 维持两面并存 | ❌ 否决 | 后续 change 读到两套口径；V4 勾选证据过度声称 |
| E 正式 v1.2 amendment 收窄规范 | ⏸ 本轮不选（保留） | 若用户目标改为「改变现行规范要求」⇒ v1.2 更干净、追溯争议最小；本轮因用户批准的是「不改 D4 原句、不改勾选、非 amendment」的注记方向，不采用；若后续提出放宽约束，应优先交回用户选 v1.2 |
| F 把 V4 退勾为 `[ ]` | ⏸ 本轮不选（保留） | 最符合「判据未全证不勾」的机械语义，但用户 Q2 已明确保 `[x]`；代价是必须写清「保留历史勾选 ≠ 全判据已证」 |

## 三、执行要求（移交清单）

| # | 事项 | 归属 | 前置 / 关键验收约束 |
|---|---|---|---|
| H1 | 起草实现类 improvement（候选名 `run-ledger-subengine-wiring`，planner 定名）：接 D4 `:59` 未接 3 类面**含流式**，并接 `SubengineBudget` 父子真值表与 `ToolCallContext.run_ledger` 消费点 | planner 起草（`tools/new-improvement.py` 唯一入口 + 索引/台账双绿）→ builder P0/实施 | 范围必须显式含：`pdk_entry.cpp:571`、`loop_phases.h:59/:126`、`node_executor.cpp:682`、**`ProviderLLMTool` 的 `:127` 与流式 `:78`（`pdk_entry.cpp:71-119` 含 `:118` 精度）**；**所有 `admit` 后失败/取消/异常早退路径调 `release`**（含把 harness `agent_harness.cpp:560-568` `ExtensionDenied` 泄漏一并纳入修复或明确交叉归属）；对拍 `CostTrackingDecorator` 与 `ToolRegistry::cost_callback_`（`engine.cpp:128-131`）防双写/双 USD；对拍局部 `max_llm_calls` 与账本真值表。AC 必含混合 run 独立 `U_d == run_ledger == 投影`（token 非 0 + 流式 + 不双写）与旧断言按迁移改写不删；**必含 AC**：立项与归档后给 architect 留指针回填待办（候选名→实名，ADR-0096 D4 注记只追加括注），沿用 e1-5 AC-9 模式 |
| H2 | 起草 Q4 token 静默丢失**独立小切片** improvement | planner 起草 → builder | 删除「可与 H1 合并」预设；若 planner 评估须并入 H1，先回报用户确认。按 B4 写清**不能仅翻 `budget_controller.cpp:104-106` 开关**的机制原因；design 须定义调用归因/去重机制；AC 覆盖 `run_ledger` 挂载窗口内所有非 submit `record_llm_call` 调用方（显式含 `chat_session.cpp:963→:2087` overflow 摘要与 `TrackingStream`）及与 harness `submit` 的不双写对拍；不得预设「H1 接线后自动闭合」 |
| H3 | 登记 **L1 USD 入账本与 `max_cost_usd` 成本准入/成本投影缺口** | planner 起草 → builder | 覆盖 `TurnUsage.cost_usd=0 → not_applicable → cost_micro_ 不增` 全链；用真实 `CostTrackingDecorator` + `set_llm_provider` 链测非零 USD：① `max_cost_usd` 准入能触发；② `ChatResult/HarnessRunResult.cost_usd` 与权威成本口径一致；③ 不与本地 `CostTracker.total_cost_usd` 双计 |
| H4 | Q5 名单外 provider 面与全局 `generate_stream(` 的**分类裁决输入整理**（纯只读核查 + 移交分类表，可并入 H1 planner 立项前的 design 输入任务） | planner（必要时派只读核查） | 对 `context_compactor.cpp:104`（调用方 `engine.cpp:625`）、`gepa_loop.cpp:123`、`simple_orchestrator.cpp:127`、`skill_interpreter.cpp:862`（IPC 调父 provider 形态）、`chat_session.cpp:2087`（挂载窗口内可达）/`:2256` 及全局 `generate_stream(` 逐点给出显式处置：`纳入 run ledger`（给归属 change）或 `明确非本 run 账本面`（给契约理由 + 归属人）；禁止再写无去向的「均不计入」。若需扩 H1 范围，先报用户确认 |
| H5 | `feedback-20261231-001` 结案与 improvement 反馈字段同步 | planner | 先核实 `rddf feedback` 的 `resolve` 参数签名再执行（未实测前勿盲跑）；结案后核对 `.rddf/improvements/adr-0096-d4-run-ledger-wiring-gap-audit.md` 的 `feedback_status` / 「Q1–Q5 待 architect 裁决」/ `resolution: open` 是否需按工具语义同步（历史 Status 只追加不改写）；改动 improvement 后重跑 `gen-improvement-index` 与 `check_improvement_ledger` |
| H6 | objective §11 append-only 台账追加裁决收口行 | **planner**（objective frontmatter `owner: rdd-planner`） | 只 append 不改旧行；写明 Q1=C（先注记后另案 A）、V4 `[x]` 为作者裁决保留的历史勾选（非全 D4 判据已证）、D4 跨面与 L1 USD 缺口未闭合、H1–H4 候选名/归属；不改 `done-when #1`、不改 §9.2 Gate 3/Gate 4 条件 |
| H7 | （低优先工具根治）`tools/docs_drift_audit.py` `NON_IMPLEMENTED_SYMBOLS` 按 `HarnessConfig` 先例加 `ProviderLLMTool`（本批 ADR-0094 `:37` 已有 1 处反引号，新增处刻意不加反引号以免 Scenario 4 假红）；恢复 ADR-0094 `ProviderLLMTool` 正常反引号；`docs/README.md:108` 摘要指针 | planner / builder（tools 与 docs/README.md 不在 architect 写集） | 根治后跑 `docs_drift_audit.py` 全量绿 |

## 四、效力边界

- 本裁决**不改**任何代码/测试（`src/ pdk/ include/ tests/ examples/ lib/` 零 diff），**不改** Gate 3 / Gate 4 / T1 / T2 条件，**不改** V 勾选状态，**不改** D4 决策句。
- 不得读作「V4 失效 / 退勾 / E2 验收不成立 / D4 作废 / Gate 2 失效」：V4 等式在已接面（harness 自身 `llm_call` 的 token 维）成立；未接面无 `submit`，混合 run 的等式不成立（已如实在 V4 限定注写明）。**保留 `[x]` ≠ 全 D4 判据已证**。
- 「候选名」`run-ledger-subengine-wiring` 为候选、**非已立项**。
- **代码行号 as-of = `51caccbc`**（核查报告同）；订正日 `2027-01-01`；**ADR 自文件引用用章节/bullet 符号锚**（不写易漂移的行号）。
- 本轮落盘文本中仍引用的自文件行号（`:59`、`:47`/`:50`、ADR-0094 `:109` 等）以 **2027-01-01 落盘版为 as-of**（后续上方插入会漂移；定位以锚短语 + bullet 名称为准）。
- 锚短语（`grep -rn '2027-01-01 现行口径订正\|2027-01-01 覆盖限定\|2027-01-01 限定' docs .rddf` 可全量复核）：D4 用「2027-01-01 现行口径订正」，V4 用「2027-01-01 覆盖限定」，ADR-0094 用「2027-01-01 限定」。

## 五、审稿状态

- **意图检查点**：用户 2027-01-01 已批准 Q1–Q5 方向；metis 1 轮 gap 分析先行（`ses_d3147951bffemVw20qkY29fhKM`；P0 5 条 + P1 6 条 + P2 2 条已逐条采纳/处置）。
- **oracle 第 1 轮**：**REJECT**（`ses_d3139c669ffecxhKLoRMum1L5m`）—— B1–B6 + 中等项。已逐条闭合：
  - **B1** 效力定性/头部自洽：D4 注开头改为「本 bullet（`:59`）的已签批决策规范不变；本注记只记录 as-built 接线现状，不把未接面豁免出 D4 规范」；V4 限定删「等式前提不存在」并写「保留 `[x]` 系作者裁决保留 E2 历史勾选，不得引作『V4 原文判据对全 D4 已验证通过』」；头部「无剩余未闭合 V 项」→「V1–V6 `[x]` 勾选均保留（其中 V4 为按 2027-01-01 作者裁决保留的历史勾选，非全 D4 判据已证）；D4 `:59` 跨面实现缺口仍属 D4 未达标项，另案跟踪」；`:9` →「无未勾 V 项（V4 覆盖限定与 D4 跨面实现缺口另案跟踪）」；效力判定按 oracle 措辞重写。
  - **B2** harness 已接面收窄到次数准入 + token 维，并写明 **USD 维未入 RunLedger** 全链（`turn_provider_adapter.cpp:104` → `agent_harness.cpp:237-243` → `run_ledger.cpp:180-183` / `:89-90` → `agent_harness.cpp:627-630`；真实 USD 只入本地 `CostTracker`）；H3 登记 L1 USD 缺口。
  - **B3** Q5 名单表述纠正：`chat_session.cpp:2087`/`:2256` 非 legacy；`registry.cpp:352/:363/:397` 为 `ILLMTool` 包装/记账链（与 `ProviderLLMTool` 同一物理调用）；`ProviderLLMTool` 流式 `:78`/`:118` 已确认未接并入 H1；「不纳入名单 ≠ 免记账/免预算或豁免后续对账裁决」。
  - **B4** Q4 恢复独立小切片 + 机制约束（不得只翻 `:104-106` 开关）；D4「代价」句扩到挂载窗口内任意未 submit 的 `CostTrackingDecorator` 调用方（含 harness `overflow` 摘要 `chat_session.cpp:963→:2087`）；「仅投影不全」→「未入父账本」档。
  - **B5** ADR-0094 `:67` per-invocation 限定收窄到与 `:91`/`:109` 同级精度（`/__meta__` 仅 `meta_loop.agent.md:4-8`；`pdk_entry.cpp:571` 与 `loop_phases.h:59/:126` 直调不走 DSL_CALL 节点预算扣减）。
  - **B6** 自文件引用改符号锚（`D5 适用范围 bullet`；裁决记录不再引旧 `:104/:66` 行号）；grep 正则补第三短语 `2027-01-01 限定`。
  - 中等项：ADR-0094 `:4` 补指针；`sota-...:80` / `loop-contracts-...:98` 加目标口径指针（含 ToolUsage / CostTracker USD 非账本投影）；`ProviderLLMTool` 反引号规避留痕 + H7 根治；回填承诺改为「追加括注」。
- **oracle 第 2 轮（复审，只验 B1–B6 闭合）**：**APPROVE**（`ses_d3139c669ffecxhKLoRMum1L5m`；逐项核 B1–B6 + 中等项全闭，无落盘前阻断项；仅闭合验证，未重开替代方案）。
- **critic（`arch` 档）**：**APPROVE_WITH_CONDITIONS**（`ses_d312a449fffeNqRiLRJMGZF1SD`；mergeable: yes，scope_exceeded: false，0 BLOCKER）。SHOULD_FIX 1（自文件行号锚与「符号锚」自述不一致）→ 处置：§四 补一句「本文自文件行号以 2027-01-01 落盘版为 as-of；以锚短语 + bullet 名称定位为准」；NITS（`docs/README.md:108` 由 H7 承接、明细三处重复承载、长行形态）→ 记入 notes，不返工。

## 六、指针回填 / 回执

- 待 planner 立项 `run-ledger-subengine-wiring` 后：由 architect 在 ADR-0096 D4 注记**末尾追加**「已立项指针」括注（不改已有注记句），并同批回填「候选名 → 已立项 `<change 名>`」；该回填写成 H1 的必备 AC（沿用 e1-5 AC-9 模式）。
- 待 objective §11 行落地后：由 planner 在 §11 append-only 记录（H6）。
- 待 feedback 结案后：planner 执行 `rddf feedback resolve`（H5）。
