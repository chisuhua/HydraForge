# coding-agent-toolcall-delta-progress

**优先级**: 🟠 P2
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: 工具轮参数生成期无可见进度：待 AgentForge 给出字段级消费需求后扩 L3 契约与总线主题
**Baseline items**: （无）

<!-- ledger-required -->

## Status: ⏸ GATED by AgentForge 字段级消费需求（2026-12-17）

> **本单是 `coding-agent-toolcall-streaming`（2026-12-17 SHIPPED，commit `9acb2a7d`）在 D1 裁决下**移出**的范围**：
> 该单交付了「工具轮可流式（文本增量）+ 能力位 + 降级语义 + 生产接线」，
> 但**不做**「tool_call 参数进度事件」——纯工具轮（模型只产 `tool_calls`，无文本 delta）在参数生成期间
> **仍无任何可见增量**（该单 Capabilities 的诚实边界）。
> 本文件是该遗留的**登记载体**（关闭 `coding-agent-toolcall-streaming` 审稿报告 SHOULD_FIX-6「后续单无登记载体」）。

**触发判据**（固定字段：可 grep，`tools/` 守卫可解析——本轮仅登记字段，守卫脚本未实施）：

```
触发判据: AgentForge 给出字段级消费需求（事件名 + payload 字段 + 与 harness.turn.decision 的时序）
载体: AgentForge 侧 issue 或需求文档（须在本文档「触发记录」段落留指针）
宣告者: 用户（作者）
翻牌动作: ① 填「触发记录」 ② Status: ⏸ GATED → 🔴 OPEN ③ 重跑 tools/gen-improvement-index.py 刷新索引 + 手写表同行同改 ④ 进 rdd-planner 立项
复评时机: Phase 7 / AgentForge 侧有消费者需求提出时
```

**触发记录**：尚无（触发判据未满足）。
- **已发出索取**（2026-12-17）：AgentForge issue #3
  `https://github.com/chisuhua/AgentForge/issues/3` —— 向上游同步「纯工具轮无可见 delta」口径 +
  索取字段级消费需求（事件名 / payload / 时序 / 载体面）。
- ⏳ 等待 AgentForge 回复；**收到字段级需求前 Status 保持 ⏸ GATED**（不得据「已发出索取」翻牌）。

**触发前置检查**（触发后第一件事，否则可能要先补前置单）：
- AgentForge 如何 opt-in 流式？现状：`enable_streaming` 只经 `TurnProviderAdapter` 构造参数
  （`src/common/llm/turn_provider_adapter.h:24`），demo 在 `examples/pdk_chat_demo/main.cpp:1066` 传入；
  `ChatSession`（`include/agenticdsl/pdk/chat_session.h`）**无** streaming 配置入口；
  且 `turn_provider_adapter.h` **不在** `PDK_HEADER_DEPS`（`scripts/sync-pdk.sh:62-70` 只 6 项）
  ⇒ 若 AgentForge 走 `hydraforge_pdk` 独立仓，连 `TurnProviderAdapter` 类型都拿不到。
- 若该缺口存在 ⇒ 先立前置单（或在本单内扩 scope），不得假设 AgentForge 已能开流式。

## metis 结论（2026-12-17 · design 前 gap 分析，预算 1 轮已用满）

| metis 面 | 结论 | 本提案的处置 |
|---|---|---|
| 隐藏意图 | 真诉求是纯工具轮「还在生成」的**活跃性信号**（spinner / 卡死判断 / 可取消提示），不是把参数内容镜像给 UI | What Changes 待定项写明「payload 可为纯心跳」；不预设 mirror 形态 |
| 隐藏意图 | 本稿第二价值 = 补齐登记载体（关闭 `coding-agent-toolcall-streaming` SHOULD_FIX-6） | Status 段落盘载体指针 + 触发判据块 |
| 隐藏意图 | 未写出的前置缺口：AgentForge 如何 opt-in 流式（`TurnProviderAdapter` 不在 `PDK_HEADER_DEPS`、`ChatSession` 无 streaming 入口） | Status 段「触发前置检查」列出；可能需先立前置单 |
| 歧义 | 「触发条件」无判据定义（谁判定 / 载体 / 粒度 / 翻牌动作） | Status 段固定「触发判据」块（可 grep，四要素齐） |
| 歧义 | 「事件」载体三面（总线主题 / 扩展事件 / L3 回调）义务不同却混用 | What Changes 已知约束列三面义务；AC-F3 列为触发后选一 |
| 歧义 | AC-1 自相矛盾（既称「字段无关可机判」又写「待字段需求」） | AC 拆两栏：字段无关骨架 AC-S1…S8 + 字段相关 GATED AC-F1…F4 |
| 歧义 | AC-1 时序断言近 vacuous（`generate_stream` 内事件必然早于 decision） | 改为**实时性判据**（首事件 ≤ 整轮 30% / 早于流结束；回放判红） |
| 歧义 | AC-2 不可机判（缺观测点/对照物） | 拆三条：新增 recording-bus 守卫 + vs `generate()` 逐字段等值 + 既有守卫回归 |
| 歧义 | ADR 触发条件 (b) 不命中却从它推出「必须走正式评审」 | 已知约束明写 (b) 不命中；ADR 依据改为 L3 发布面扩展 + 新总线主题登记 |
| 歧义 | AC-4 版本号事实错误（当前 `pdk.h` = 0.2.0，非 0.3.0） | 改为「按发布流程当时版本判定」+ 引 `check_pdk_closure` J3 先例 |
| AI slop | 未触发先写完整设计 + 估时（会被读成已批准设计） | What Changes 降级为「已知约束 + 待定项」；估时改为「触发后由 rdd-planner 估」 |
| AI slop | **最大 slop：事后回放实现可通过全部 AC**（drain 完再发）= 零实时 | AC-S1 实时性判据 + 「回放判红」明文 |
| AI slop | AC-2 把已 ship 守卫当本单 AC；AC-5 诚意边界不可机判；「另案 lazy-start」幽灵引用 | 拆分/移出 AC；「另案」改为「待登记（当前无载体）」 |
| 缺失 AC | 实时性 / 零事件路径 / 聚合失败终态 / 取消 / 多 index 交错 / 截断 / extension 门控 / 文档同步 / 前置条件可机判 | 落为 AC-S1…S8 + AC-F4 |
| 边界情况 | 参数分片跨事件形态三选（原始片段 / 聚合累计 / 纯心跳）；空片段是否发事件；取消后半参数；混合轮文本 delta 与片段今日**串行**；空队列与 EOF 不可区分 + `next()` 阻塞 ⇒ **实时化需 L1 侧新机制**；worker 线程 emit 不安全；长 arguments 流量 | 分别落进 What Changes 已知约束 / 待定项 / AC-S4 |
| 建议修改 | Status 改 ⏸ GATED + 三处同改（提案 / 生成段 / 手写表） | 已执行：Status ⏸ GATED、重跑 index、手写表同行同改 |

## Why

**现状事实（可复核）**：
- `coding-agent-toolcall-streaming`（2026-12-17 SHIPPED，commit `9acb2a7d`）已交付：
  - L1 私有 SPI `IToolCallChunkStream`（`src/common/llm/tool_call_stream.h`，两件套
    `next_chunk()` + `supports_tool_call_chunks() const`）与聚合器 `ToolCallAggregator`；
  - 3 个流包装装饰器**条件转发**（`cost_tracking_decorator.h` / `compliance_decorator.h` /
    `rate_limit_decorator.h`）；`CloudLLMAdapter` SSE 解析 `delta.tool_calls`；
  - 能力位 `ToolUseStreaming`（`llm_types.h`）+ 构造期缓存 + 请求前回落 + 取流后链内探测兜底；
  - `TurnProviderAdapter::generate_stream` 聚合后填 `out.tool_calls`；
  - harness 取消终态映射 / 截断判定前移；demo `--enable-streaming` 生产接线。
- **未交付**：参数生成期间的**逐块可见进度**。`TurnProviderAdapter::generate_stream` 消费
  `next_chunk()` 时**只入聚合器**（`turn_provider_adapter.cpp:193-206`），不向 `on_delta` 或总线发
  任何 tool_call 参数事件 ⇒ 纯工具轮在聚合完成前无可观测增量。
- **已知约束**：参数未完整即执行是语义错误（AC-9「工具调用恰好执行一次、参数等值」）⇒
  进度事件只能是**只读看板/UI 信号**，不得改变工具执行时机与参数。

**为什么现在不实现**（D1 裁决，`.rddf/reviews/coding-agent-toolcall-streaming.md` §四）：
仓内**无任何** tool-call 流式事件的消费方（AgentForge 未给字段级需求）；
为假想消费者扩 L3 契约 + 新总线主题属投机性通用化。
**触发条件未满足前不立项 OpenSpec change**（本文件仅登记）。

## What Changes

> **以下为「已知约束 + 待定项」**（非已批准设计；触发并经 rdd-planner 立项后再定稿）。
> 触发后字段需求几乎必推翻一部分细节，此处只锁**不能违反**的硬边界。

**已知约束（硬边界，不得违反）**：
- **L3 契约只许新增、不改正**：`include/agenticdsl/contract/illm_turn.h` ∈ `PDK_CONTRACT_DEPS`
  （发布面）⇒ 改既有 `TurnStreamCallback` 签名 = 破坏既有实现者 ⇒ **只能新增**回调/事件类型；
  `ITurnProvider::generate` 既有签名不变；`ITurnProvider::generate_stream` 既有文本 delta 语义不变。
- **禁止直接往 L1 SPI 上加方法**：`IToolCallChunkStream` 形态已由 `coding-agent-toolcall-streaming`
  WS3 硬约束 3 定死（出现第二生产者/消费者须走正式契约评审 + ADR + minor bump）。
- **事件主题命名现在即受约束**（不必留白）：ADR-0068 §决策 5 / ADR-0046 的
  `<domain>.<entity>.<verb>` 三段式 + 域 ∈ 7 域（先例 `harness.token.delta`）。
- **时序已知事实**：在 `generate_stream()` 内发出的事件必然早于 `harness.turn.decision`
  （后者在 `agent_harness.cpp:601` 才发）；需求要的是**相对时序**（如相对文本 delta / 整轮完成的偏差）。
- **实时化的结构性障碍（触发后先解这个）**：`CloudStreamingGenerationStream::next_chunk()`
  队列空即返 `nullopt`（`cloud_adapter.cpp:299-305`），与「没有更多片段」同形；
  且 `next()` 阻塞（20ms 轮询）单线程 ⇒ 不改 SPI 的前提下无法「轮询拿实时片段」。
  ⇒ 实时化需要 L1 侧新机制（私有 observer / 新私有 SPI / `next()` 带腾出信号）——
  **本单必须面对这个设计决策，不能只写「把聚合中间态向上暴露」**。
- **不得在 worker 线程直接 emit 到 bus**：`IInteractionBus` 线程安全假设今日未被验证
  （emit 全在 harness 线程）；`TurnStreamCallback` 契约写明单线程（`illm_turn.h:74`）。
- **载体三面须先选一（不可混用）**：总线主题（⇒ ADR-0068 附录 A 登记 + `chat-agent-cli.md` 协议行）·
  扩展事件（⇒ `docs/specs/extension-events.md` 固定目录 + 门控语义）·
  L3 回调（⇒ 发布面新增回调，破坏性约束见上）。
- **ADR 依据**：本单的 ADR 依据是 **L3 发布面扩展 + 新总线主题登记**；
  `coding-agent-toolcall-streaming` 审稿报告 §四 的 ADR 触发条件 **(b)**（「下游消费者要求**直接消费**该 SPI」）
  **不命中**（AgentForge 要的是 L3 事件，不直接消费 `IToolCallChunkStream`）—— 原文引用条件句须一并纠正。

**明确不做**：
- 不改工具执行时机（参数未聚合完成不得执行工具）与 `out.tool_calls` 的聚合语义；
- 不改变 `coding-agent-toolcall-streaming` 已锁定的降级语义（请求前能力位 + 取流后链内查询 + AC-7 协议完整性）；
- 不修「流式按 `max_tokens` 扣预算」的既有口径（属另一已知代价）；
- 不做 lazy-start（`CloudStreamingGenerationStream` 生命周期改造）；若需要，其为**待登记**的另案
  （当前无载体，不得写成「另案」了事）。

**待定项（触发后由 AgentForge 字段级需求 + rdd-planner 定稿）**：
- 事件名 / payload 字段形状（原始片段 mirror `ToolCallChunk`？聚合累计？纯心跳？三条对消费方完全不同）；
- 载体三面选一（见上）；
- 与 `harness.turn.decision` / 文本 delta 的相对时序契约；
- 是否含「结束/终止」事件（流中 error / 聚合失败 / 取消后的终态语义）；
- 空片段是否发事件（文本侧有 `if (!chunk->empty()) on_delta` 过滤，tool 侧无等价规定）；
- 节流口径（长 arguments 大 JSON 每片一事件会放大 bus 流量）。

## Acceptance Criteria

> **分两栏**：**字段无关骨架**（现即可判、不依赖事件名）与**字段相关**（触发条件满足后回填，现留占位）。
> 字段相关项在触发前**不得**臆造字段名 / 事件名。

### 字段无关骨架（现即可判）

- [ ] **AC-S1 实时性（最关键）**：首个参数进度事件必须**早于**流结束 —— 沿用
      `coding-agent-harness-token-streaming` AC-1 的判据模式（夹具 = 带 per-chunk 延迟的流式 provider +
      事件时间戳；首事件 ≤ 整轮耗时 30% 或绝对裕量口径）。**「流结束后回放（drain 完再发）」判红** ——
      不得以「至少一条事件 + 早于 decision」满足本 AC（那对任何事后回放都成立）。
- [ ] **AC-S2 零事件路径（一组）**：
      `enable_streaming=false` 默认构造 ⇒ 进度事件 = **0**；
      无 tools 轮 ⇒ 0；纯文本轮 ⇒ 0；非流式 `generate()` 路径 ⇒ 0；
      provider 未宣告 `ToolUseStreaming`（请求前回落）⇒ 0；
      取流后链内探测断链回落 ⇒ 0；
      free-text 工具解析路径（`agent_harness.cpp:585-597`，`turn_calls` 来自文本解析）⇒ 0
      （形态对齐 `tests/test_pdk_chat_session_token_streaming.cpp:224` 的非流式 delta 计数断言）。
- [ ] **AC-S3 进度事件不得改变执行语义（三条可机判）**：
      (a) **新增**守卫：用 recording bus / 计数夹具证明「进度事件到达 ⇒ 工具执行计数仍 0，直到 decision」；
      (b) `out.tool_calls` 与**同一请求走非流式 `generate()`** 的输出**逐字段相等**（写明对照物）；
      (c) 既有 `tests/test_pdk_chat_session_toolcall_streaming.cpp` 全套回归全绿。
- [ ] **AC-S4 终态语义**：聚合失败（`aggregator.finish()` 返 `nullopt` ⇒ `ok=false`，
      `turn_provider_adapter.cpp:198-203`）、流中 error、取消（`stop_reason=="cancelled"` /
      `error_code=="Cancelled"`，工具执行 = 0）三种终态下，**已发出的进度事件之后必须有可判定的
      结束语义**（消费者不得把半参数当有效参数，对齐 ADR-0091 §二.4「不得静默降级」）；
      **半参数不得以完整 `tool_call` 形式出现**。
- [ ] **AC-S5 截断不变**：`finish_reason=="length"` + 部分 `tool_calls` ⇒ 既有 B5 语义不变
      （工具不执行、无悬挂 `tool_calls`），且进度事件发出后仍成立。
- [ ] **AC-S6 extension 门控交互**：`turn.decision` 扩展拒绝或改写为 `respond`
      （`agent_harness.cpp:608-629`）后，进度事件可能已在 bus 上 ⇒ 须有断言或 Capabilities 明文
      「**进度事件 ≠ 决策，不代表工具会被执行**」。
- [ ] **AC-S7 文档同步**：ADR-0068 附录 A 登记（若选总线主题载体）+ `docs/guides/chat-agent-cli.md`
      协议行；并明示该事件**属/不属**扩展事件目录（`docs/specs/extension-events.md`）之一 —— 选一即为终态。
- [ ] **AC-S8 发布面合规**：`illm_turn.h` 变更须 minor bump（**按发布流程当时版本判定** ——
      实测 `include/agenticdsl/pdk/pdk.h:23` 当前 `HYDRAFORGE_PDK_VERSION "0.2.0"`；新增类型/默认实现属 additive
      ⇒ minor 非 major）+ 三仓同步 + 独立仓 standalone build + `scripts/verify_sdk_package.sh --surface/--consume`；
      `tools/check_pdk_closure.py` 的 J3 内容漂移守卫义务（先例 `llm_types.h` 在
      `coding-agent-toolcall-streaming` 的同步流程）；`ITurnProvider::generate` 既有签名不变。

### 字段相关（GATED：触发条件满足后回填，现为占位）

- [ ] **AC-F1（待 AgentForge 字段级需求）**：事件名（须合 `<domain>.<entity>.<verb>` 三段式）与 payload 字段。
- [ ] **AC-F2（待 AgentForge 字段级需求）**：与 `harness.turn.decision` / 文本 delta 的时序契约（取值与偏差口径）。
- [ ] **AC-F3（待 AgentForge 字段级需求）**：载体三面选一（总线主题 / 扩展事件 / L3 回调）及其对应登记。
- [ ] **AC-F4（待 AgentForge 字段级需求）**：多 `tool_call` / `index` 交错 / `has_index=false` /
      `id`·`name` 仅首片 下事件按槽不串、不重复计。

## Capabilities

**触发条件满足后**：
- **纯工具轮（参数生成期间）有可见进度**：AgentForge 可据进度事件渲染「模型正在输出工具参数」
  （spinner / 卡死判断 / 「可取消」提示）；
- **只读保证**：进度事件不进入工具执行路径（参数未聚合完成不执行）⇒ 不破坏 ADR-0091 §二.4 的协议完整性；
- **进度事件 ≠ 决策**：事件只表示「模型正在产出参数片段」，不代表本轮一定会执行工具
  （extension 可拒绝/改写为 `respond`）。

**诚实边界（当前**不**具备）**：
- 触发条件未满足前，本单**不**提供任何可见增量；纯工具轮仍无进度
  （`coding-agent-toolcall-streaming` 的 Capabilities 已如实登记该边界）；
- 事件字段名 / payload 形状 / 时序**未定**（待 AgentForge 需求），本单不预设；
- **不以「进度事件存在」承诺「参数可见」**：若字段需求只要活跃性心跳，则进度内容可为空。

## Impact

- **改动面（触发后初判，待 rdd-planner 立项时定稿；此处不写「已批准设计」）**：
  - `include/agenticdsl/contract/illm_turn.h`（发布面 `PDK_CONTRACT_DEPS`）+ 事件类型/回调**新增**；
  - `pdk/chat_session/src/agent_harness.cpp`（接入总线 / 事件）；
  - `src/common/llm/turn_provider_adapter.{h,cpp}`（聚合中间态向上暴露，只读）；
  - 若走总线主题：`docs/adr/adr-0068-event-emission-contract.md` 附录 A；
  - 新 ADR（或 ADR-0091 / ADR-0090 amendment）记录契约扩展取舍；
  - `docs/guides/three-repo-release-checklist.md` 流程（版本 bump + 三仓同步 + SDK 验证）；
  - 守卫测试（新 `tests/test_*.cpp`，夹具走 `DSLEngine::decorate_provider` 真实装饰链）。
- **风险**：
  - 扩发布面契约（`illm_turn.h` ∈ `PDK_CONTRACT_DEPS`）⇒ 源码不兼容 / minor bump ⇒ 三仓同步与下游迁移成本；
  - 事件时序若与 `harness.turn.decision` 错位 ⇒ 消费者读到「参数已完成但决策未发」的错觉；
  - 实时化需 L1 侧新机制 ⇒ 可能牵动 `CloudStreamingGenerationStream` 生命周期（与 lazy-start 另案相邻）；
  - 若从 L1 SPI 直接加方法 ⇒ 违反 `coding-agent-toolcall-streaming` WS3 硬约束 3；
  - **事后回放假绿**：最小改法（drain 完再发）可通过「至少一条事件 + 早于 decision」的弱判据
    ⇒ AC-S1 的实时性判据是唯一防线，不得被弱化。
- **估时**：**触发条件满足后由 rdd-planner 估**（依赖 AgentForge 字段级需求；本稿不预设天数）。
- **依赖**：
  - `coding-agent-toolcall-streaming`（2026-12-17 SHIPPED，commit `9acb2a7d`）—— L1 片段 SPI 与聚合器已具备；
  - `coding-agent-harness-token-streaming`（2026-12-16 SHIPPED）—— `harness.token.delta` 事件面先例；
  - ADR-0068（事件发射契约 / 附录 A）、ADR-0090 / ADR-0091（harness 归属 / 原生工具协议）、ADR-0001（取消可识别）、ADR-0046（事件命名三段式）；
  - **外部依赖（阻塞项）**：AgentForge 给出字段级消费需求（事件名 / payload 字段 / 与 `harness.turn.decision` 的时序）。
  - **前置检查**：AgentForge 如何 opt-in 流式（见 Status 段「触发前置检查」）—— 可能需先立前置单。
