# coding-agent-toolcall-delta-progress

**ac_sharing**: full
**source_improvement**: coding-agent-toolcall-delta-progress
**siblings**: []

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

**In Scope**:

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
**已定（AgentForge issue #3 回复，2026-12-17）**：
- **事件名**：`harness.tool_call.delta`（建议名；须登记 ADR-0068 附录 A；`<domain>.<entity>.<verb>` 三段式）；
  **禁止**复用 `tool.execution.update`（执行期事件 + payload 自带 chunk 级 `seq` 会与 wire `seq` 混淆）。
- **payload 最小集**：`index`（int，必填）· `arguments_delta`（string，必填可空串；**原始片段**，不聚合不重组）·
  `tool_call_id`（string，可选；与既有 `tool.execution.start/end` 同值配对键，首片可能缺席）·
  `name`（string，可选；首片给一次即可）。**不要** `seq` / `tokens` / `usage` / `timestamp` / 累计全文。
  降级形态可接受：只做活跃性心跳时保留 `index`（`arguments_delta` 可省略/空串）；**无 `index` 不可接受**。
- **载体**：**总线主题**（新注册 ADR-0068 附录 A，主题 + payload 字段同写登记行）—— 非扩展事件、非 L3 回调
  （AgentForge 明确不想为下游渲染需求动 `illm_turn.h` 发布面 minor bump）。
- **时序**：片段到达即发（首事件 ≤ 整轮 30% 或绝对裕量口径）· **一律早于** `harness.turn.decision` ·
  混合轮可与 `harness.token.delta` 交错（按到达顺序递增 wire `seq`）· 须早于 `harness.turn.end` /
  `harness.run.done` / `harness.run.error`。
- **终态**：沿用既有终态事件（`harness.run.error{error_code}` / `harness.run.done{stop_reason}` /
  `harness.turn.end`）作「进度结束」判定；**不要求**新增专门终止事件；**半参数不得以完整 `tool_call` 形式出现**。
- **空片段**：建议不发（对齐文本侧 `if (!chunk->empty())`）；若发空片段须文档写明消费方应忽略。
- **粒度/节流**：默认与 `next_chunk()` / SSE chunk 同粒度（多 index 交错允许）；不要求上游内建节流，
  但**首片实时性不得被节流破坏**。
- **不得在 worker 线程直接 emit**（与已知约束一致）。
**未决（触发后仍待定）**：
- 是否在既有 `harness.turn.end` 之外补「终止事件」—— AgentForge 答复「不要求」，默认按「不新增」；
- 「首事件 ≤ 整轮 30%」在 CI 重载下是否沿用绝对裕量口径（同 `test_streaming_real_delta.cpp` 2026-12-14 先例）；
- 真实化所需 L1 侧新机制的具体形态（见「已知约束」的结构性障碍段）—— 属 design 阶段决策；
- 估时（待 rdd-planner 立项 design 定稿）。

**Out of Scope**:

- (no items specified)

## Capabilities

- **纯工具轮（参数生成期间）有可见进度**：AgentForge 可据进度事件渲染「模型正在输出工具参数」
- **只读保证**：进度事件不进入工具执行路径（参数未聚合完成不执行）⇒ 不破坏 ADR-0091 §二.4 的协议完整性；
- **进度事件 ≠ 决策**：事件只表示「模型正在产出参数片段」，不代表本轮一定会执行工具
- 本单为**已触发的立项登记**：实现前纯工具轮仍无任何可见增量
- **AgentForge 侧的时间口径**：这是**阶段 4 的预先**字段级需求（当前阶段 1 headless 不消费流式；
- **消费侧前置缺口**：AgentForge 走 `find_package(hydraforge)` → `hydraforge::runtime` 同进程消费
- **不以「进度事件存在」承诺「参数可见」**：`arguments_delta` 为原始片段、消费方自拼；

## Impact

- **改动面（触发达成后初判；design 阶段定稿）**：
  - `src/common/llm/turn_provider_adapter.{h,cpp}`（把聚合中间态以只读事件向上暴露）+ L1 侧实时化机制；
  - `pdk/chat_session/src/agent_harness.cpp`（把进度事件接入总线，若 emit 在 adapter 侧则此处接线）；
  - `docs/adr/adr-0068-event-emission-contract.md` 附录 A（**载体已定 = 总线主题**：主题 + payload 必填字段同写登记行）；
  - `docs/guides/chat-agent-cli.md`（协议行）；
  - 新 ADR（或 ADR-0091 / ADR-0090 amendment）记录契约扩展取舍（**若需**）；
  - 守卫测试（新 `tests/test_*.cpp`，夹具走 `DSLEngine::decorate_provider` 真实装饰链）；
  - ⚠️ **不改** `illm_turn.h` 发布面（AgentForge 选总线主题，明确不想为下游渲染动 L3 minor bump）
    ⇒ 无 minor bump / 无三仓同步（AC-S8）。
- **风险**：
  - 事件时序若与 `harness.turn.decision` 错位 ⇒ 消费者读到「参数已完成但决策未发」的错觉；
  - 实时化需 L1 侧新机制（`next_chunk()` 队列空与 EOF 同形 + `next()` 阻塞）⇒ 可能牵动
    `CloudStreamingGenerationStream` 生命周期（与 lazy-start 另案相邻）；
  - 若从 L1 SPI 直接加方法 ⇒ 违反 `coding-agent-toolcall-streaming` WS3 硬约束 3；
  - **事后回放假绿**：最小改法（drain 完再发）可通过「至少一条事件 + 早于 decision」的弱判据
    ⇒ AC-S1 的实时性判据是唯一防线，不得被弱化；
  - **已具备但无消费者窗口**：AgentForge 阶段 4 才消费 ⇒ 需 AC 用夹具真解析事件，防「零调用方 SHIPPED」重演。
- **估时**：**3–5 天（初估；待 design 定稿）**（含 L1 实时化机制 + bus 主题 + 守卫；不含 AgentForge 侧消费）。
- **依赖**：
  - `coding-agent-toolcall-streaming`（2026-12-17 SHIPPED，commit `9acb2a7d`）—— L1 片段 SPI 与聚合器已具备；
  - `coding-agent-harness-token-streaming`（2026-12-16 SHIPPED）—— `harness.token.delta` 事件面先例；
  - ADR-0068（事件发射契约 / 附录 A）、ADR-0090 / ADR-0091（harness 归属 / 原生工具协议）、ADR-0001（取消可识别）、ADR-0046（事件命名三段式）；
  - **外部依赖（已满足）**：AgentForge issue #3 回复（2026-12-17）给出字段级消费需求 —— 见「触发记录」；
  - **前置检查（已核实）**：AgentForge 以 `find_package(hydraforge)` → `hydraforge::runtime` 同进程消费，
    不走 `hydraforge_pdk`、不直接构造 `TurnProviderAdapter` ⇒ `ChatSession` 无 streaming 入口；
    该缺口 **不阻塞**本单（AgentForge 答复：阶段 4 若需流式，另提上游前置单）。

## Acceptance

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
- [ ] **AC-S7 文档同步**：ADR-0068 附录 A 登记（载体已定为**总线主题**：主题 + payload 必填字段同写登记行）+
      `docs/guides/chat-agent-cli.md` 协议行；并明示该事件**不属**扩展事件目录
      （`docs/specs/extension-events.md`）—— 2026-12-17 已判定。
- [ ] **AC-S8 发布面合规（载体=总线主题 ⇒ 无 L3 变更）**：`illm_turn.h` 不改 ⇒ **无 minor bump、无三仓同步**；
      证据 = `git diff` 不含 `PDK_CONTRACT_DEPS` 内头 + 既有 ctest 全绿 + `tools/check_pdk_closure.py` 仍绿。
      ⚠️ 若 design 阶段改为改 `illm_turn.h` ⇒ 按发布流程当时版本判定 minor bump + 三仓同步 +
      独立仓 standalone build + `scripts/verify_sdk_package.sh --surface/--consume`（先例见 `llm_types.h`）。

### 字段相关（2026-12-17 已按 AgentForge issue #3 回复回填；实施前以 design 定稿为准）

- [ ] **AC-F1 事件名与 payload 最小集**：主题 = `harness.tool_call.delta`（登记 ADR-0068 附录 A）；
      payload 必填 `index`（int）+ `arguments_delta`（string，原始片段不聚合；可空串）；
      可选 `tool_call_id`（与 `tool.execution.start/end` 同值配对键，首片可缺席）+ `name`（首片一次即可）；
      **不得**含 `seq`/`tokens`/`usage`/`timestamp`/累计全文；**无 `index` 不可接受**。
      守卫：一条事件 payload 断言字段集 + 缺 `index` 的用例判红（或不产生合法事件）。
- [ ] **AC-F2 时序契约**：进度事件须① 首事件 ≤ 整轮耗时 30% 或绝对裕量口径（AC-S1 同判据）②
      **一律早于** `harness.turn.decision` ③ 早于 `harness.turn.end` / `harness.run.done` / `harness.run.error`
      ④ 混合轮允许与 `harness.token.delta` 交错（按到达顺序递增，不要求固定先后）。
      守卫：事件时序时间戳/序号断言（记录式 bus 夹具）。
- [ ] **AC-F3 载体**：**总线主题**（新注册 ADR-0068 附录 A 登记行须同时写**主题 + payload 必填字段**）；
      明示**不属**扩展事件目录（`docs/specs/extension-events.md`）；不改 `illm_turn.h` 发布面
      ⇒ 无 minor bump、无三仓同步（AC-S8 的发布面合规**降为「无变更证据」**：`git diff` 空 + 既有 ctest 全绿）。
- [ ] **AC-F4 多调用按槽归属**：多 `tool_call` / `index` 交错 / `has_index=false` / `id`·`name` 仅首片 下
      进度事件按 `index` 槽归属、同槽拼接、不串不重复计；
      空 `arguments_delta` 默认不发（若发须文档写明忽略）。
      守卫：index 0,1,0,1 交错夹具 ⇒ 事件 (index, arguments_delta) 序列与期望一致。

