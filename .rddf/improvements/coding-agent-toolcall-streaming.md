# coding-agent-toolcall-streaming

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: 工具轮无法流式：provider 层 tool_calls delta 缺失 + 流式桥接零生产接线（解除回落前须先立能力位与降级语义）
**Baseline items**: （无）

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-17；AC-1…AC-15 全兑现 —— 实现 commit 9acb2a7d，验收见 .rddf/reviews/coding-agent-toolcall-streaming-verify.md，归档 openspec/changes/archive/2026-12-17-coding-agent-toolcall-streaming/）

## 审查结论（2026-12-16 · oracle → critic → architect）

> **落盘载体**：`.rddf/reviews/coding-agent-toolcall-streaming.md`（architect 审稿报告，含 oracle/critic 原始判定誊写、
> 5 条 BLOCKER 的**闭合判据**、D1/D2 裁决、复审清单）。本段是摘要，**以该报告为准**。

| 评审 | 判定 | 本稿的处置 |
|---|---|---|
| oracle（1 轮） | **REJECT** | 方向认可（D1/D2 不退），要求修 4 处结构性缺陷 |
| critic（1 轮） | **REJECT** · `mergeable: no` · `scope_exceeded: false` | 5 条 BLOCKER 与 oracle 去重后完全对齐 |
| architect | **裁决**：有条件改稿后再立项；D1 维持 / D2 = a1；**本轮不新开 ADR**（触发条件见审稿报告 §四） | 本稿即按 5 条 BLOCKER + 7 条 SHOULD_FIX + 4 条 NITS 改写 |

**5 条 BLOCKER 的闭合位置**（复审只验这 5 条）：

| # | BLOCKER | 闭合位置 |
|---|---|---|
| B1 | 装饰器链断链 ⇒ 目标场景在生产链直接失败 | WS1.3（3 个包装流**条件转发**片段接口）+ WS1.4（判定顺序）+ AC-3 守卫① + AC-14（e2e 走真实链） |
| B3 | AC-10 在纯工具轮不可满足 + Capabilities 过度承诺未收口 | AC-11（限定混合轮 + 补纯工具轮样例）+ Capabilities 第 1 条改写 |
| B4 | 取消终态与 ADR-0001 冲突 + 改动面缺 harness 侧 | AC-12（`cancelled` 终态断言）+ Impact 改动面（harness 取消终态映射） |
| B5 | 截断判定在工具轮不可达 + assistant `tool_calls` 悬挂 | AC-8（判定前移 + 截断轮 transcript 语义）+ Impact 改动面 |
| B2 | 探测点位置错 ⇒ 双 HTTP 请求 + 双计费 | **第 2 轮复审：未闭合 → 第 3 次修订（本轮）**。两轮复审判定与处置逐条留痕：<br>· 第 2 轮 oracle 判「未闭合」：AC-3 守卫② 与探测时序自相矛盾（SPI 挂在流对象上 ⇒ 取流前无可探测对象）⇒ 按 oracle 方案 A 把「零流式请求」归属**请求前能力位回落**（并入 AC-2）；<br>· 第 2 轮 critic 判仍「未闭合」：更深的根因是 **`dynamic_cast` 单件探测不可靠** —— 包装流只要无条件声明自己实现接口，最外层探测必然成功，「链中间有人没转发」检测不到；且原守卫② 的注入点在 `CostTrackingDecorator` 内侧 ⇒ 最外层仍是 `TrackingStream`（实现 SPI）⇒ **夹具制造不出被断言的状态**；<br>· **本轮修法（补设计，不是改措辞）**：SPI 改为**两件套** `next_chunk()` + `supports_tool_call_chunks() const`（照抄仓内先例 `itool_registry_streaming.h:46-47`），包装流**条件转发**（向下递归查询，内层非片段流 ⇒ false）⇒ 断链可在**最外层一处**判出、不论断在哪一层（WS1.3）；<br>· 断链兜底路径的硬要求**只有一条**：**不静默丢 tool_calls**（回落结果 `ok=true` 且与 `generate()` 逐字相等，**不再**并列「或 `ok=false`」分支）；残余代价**如实登记**（该路径会发 1 次 `"stream":true` + 触发 `max_tokens` 兜底扣费，AC-3 守卫② 以「请求数与扣费同进同退」断言，不锁固定计数）；<br>· 「真断链 ⇒ 0 流式请求」判为**不可实施**（需 lazy-start）⇒ 移入「明确不做」 |

## metis 结论（2026-12-16，design 前 gap 分析）

> **落盘载体**：主会话 `planner` 的写集不含 `.rddf/reviews/` ⇒ 本段与上方审稿报告共同承载 metis 的 6 节。
> 本 improvement 的 metis 预算 = **1 轮**（已用满）。后续复审轮不得再调 metis。

| metis 面 | 结论 | 本提案的处置 |
|---|---|---|
| 隐藏意图 | 真正诉求是「工具轮也能看到进度、可取消」，不是「流式」这个技术指标；而原 AC-3「聚合完成前不发工具事件」使该诉求**不成立** | **D1 取最小版**：交付「工具轮可流式（文本增量）+ 能力位 + 降级语义 + 生产接线」；「参数进度事件」**移出**本 change（待登记的后续单，触发条件见 Capabilities） |
| 隐藏意图 | A1 的事实是「零生产调用方」，原提案写成「出口已建好、只差 provider 解析」 | §Why 改为三段式现状；生产接线纳入 WS4（AC-14） |
| 隐藏意图 | 第一优先级是「工具调用不能因流式而丢/错」，第二才是进度感 | 「能力位 + 禁止静默丢失」提为 **WS1**（排在 What Changes 第一位，AC-1…AC-3、AC-7） |
| 歧义 | 「真流式」未定义（首 token？首工具执行？参数可见？可取消？） | 落成可观测 AC：首 delta 早于整轮（AC-11，**限混合轮**）/ 取消可中断（AC-12）/ 文本增量逐块（AC-11）/ 工具参数聚合后一次性可用（AC-9） |
| 歧义 | 「解除带 tools 的回落」缺触发条件 | 改为**按 provider 能力位**决定（WS1），并给出逐 provider 行为表 |
| 歧义 | 「能力表投影 ≠ 流式可带 tool_calls」（mock 反例：宣告 `ToolUse` 但流式口不产 tool_calls） | 能力位**独立新增** `ToolUseStreaming`，不复用 `ToolUse` |
| 歧义 | 「契约扩展二选一」被悬空 ⇒ 阻塞估时与 AC-9 | **D2 定案**（architect 裁决：a1，沿用 2026-12-11 作者裁决 Q2① 的同型形态）；architect 如改选备选 ⇒ 按 Impact 的「契约面分支」调整范围 |
| 歧义 | 原 AC-6 的「契约面」范围写窄（只写 `ITurnProvider`） | 改为「`IGenerationStream`（`src/common/llm/llm_types.h`，属 `PDK_HEADER_DEPS` 发布面）+ `ITurnProvider`（`PDK_CONTRACT_DEPS`）」，并落为 AC-10 |
| 歧义 | 「事件时序不变」指哪些事件不明 | AC-11 分两栏写：**总线主题**（ADR-0068 附录 A）与**扩展事件**（`docs/specs/extension-events.md`） |
| AI slop | 同时扩两层契约，但没有消费者证明需要第二层 | 默认路径**不改任何已发布签名**；参数进度事件不进本 change |
| AI slop | 「新增并行通道」是投机性通用化 | 改为**单一 L1 私有 SPI + `dynamic_cast` 探测**（形态照抄 `IToolRegistryStreaming`，见 WS3） |
| AI slop | Impact 把「ToolCall 聚合」挂到 `include/agenticdsl/contract/llm_protocol.h`（发布面 + 定位是「纯数据形状」） | 聚合器移到 L1（`src/common/llm/`），契约头零改动 |
| AI slop | 低估改动面（`IGenerationStream` 实现者 12+ 处） | **叶实现者 12+ 处仍零改动**（a1 不改 `next()` 签名）；但**流包装装饰器 3 处必须转发**（WS1.3 —— 这是与先例的差异点，metis 原稿未覆盖，由 oracle/critic 补出） |
| 缺失 AC | finish_reason 保真 / 截断不执行工具 / usage 与预算口径 / 能力判定与静默丢失 / 装饰器链透传 / 协议形态矩阵 / 取消语义 / 流内错误 / 尾块顺序 / 生产接线 | 逐条落为 AC-1…AC-15 |
| 边界情况 | 多 tool_call 平行分片 · id 仅首片 · 缺 index · arguments 跨事件 · content+tool_calls 同事件 · usage-only 尾块 · 流内错误 · 取消时序 · 装饰器链断链 · mock/llama/http 忽略 messages+tools | 落进 AC-4（样例集）/ AC-5（尾块，含 usage-only 尾块）/ AC-6（流内错误 + `!is_available()` 空流）/ AC-7（协议完整性）/ AC-12（取消时序）与 WS1 的逐 provider 行为表 |

> ⚠️ **一处下调**（复核后修正 metis 判断）：metis 判「取消后可能执行半参数工具」—— 复核为**部分不成立**：
> `apply_tool_arguments`（`include/agenticdsl/tools/tool_call_executor.h:163-181, 383-389`）用
> `allow_exceptions=false` 解析，非法 JSON ⇒ `ErrorCode::InvalidParams` ⇒ **工具不会带脏参数真的执行**。
> 真实风险是「取消后仍**尝试**执行一次 + 错误回填给模型 + 下一轮才捕获取消」⇒ AC-12 按此口径写。

## Why

工具轮（每轮都带 tools）拿不到任何增量，**不是单一缺口，是三段同时缺**。原提案只看到第一段：

**① provider 层没有 tool_calls 增量解析。**
`CloudStreamingGenerationStream::parse_delta()`（`src/common/llm/cloud_adapter.cpp:299-321`）只取
`choices[0].delta.content`，不解析 `delta.tool_calls` ⇒ provider 的流式口**只产文本 delta**。
因此 `TurnProviderAdapter::generate_stream()` 只能安全地在请求不带 tools 时启用
（`src/common/llm/turn_provider_adapter.cpp:109-110` 显式回落）⇒ 工具轮整轮一次出。

**② 流式桥接在生产里零接线。**
`TurnProviderAdapter` 的 `enable_streaming` 默认 false（`src/common/llm/turn_provider_adapter.h:24`），
全仓 `enable_streaming=true` **只出现在 1 个测试**（`tests/test_pdk_chat_session_token_streaming.cpp:270`）；
本仓自己的 demo 生产装配也是默认值（`examples/pdk_chat_demo/main.cpp:1066`）。
仓库 SoT 已登记此事：「2.3 ship 但**零生产调用方**」（`docs/architecture/2026-11-30-coding-agent-phase1-as-built.md:198`）。
⇒ A1（`coding-agent-harness-token-streaming`，2026-12-16 SHIPPED）把事件面/契约/守卫建齐了，
但**产品可达性 = 0**；「只差 provider 解析」的说法不成立。

**③ 解除回落本身会引入三类静默风险（不先立能力位就不能动）。**
- **静默丢工具调用**：http / llama / mock / finetune 的流式口都不产 tool_calls
  （`http_adapter.cpp:320-368` 的「流」其实是整段文本；`llama_adapter_provider.cpp:131` 用的是 `req.prompt`
  而原生协议路径 prompt 为空 ⇒ 恒空文本；`mock_provider.cpp:158-181` 按 prompt 切词；
  `finetune_provider.cpp:30-33` 直接返回 nullptr）⇒ 一律解除回落 ⇒ 这些路径上
  **请求带 tools、返回 `ok=true` + 空 `tool_calls`** ⇒ harness 判成「respond」
  （`pdk/chat_session/src/agent_harness.cpp:565-593`）⇒ 模型想调的工具**静默不执行**。
  ADR-0091 §二.4 的「不得静默降级」在这里直接被违反。
- **取消被吞成成功**：adapter 在 `token.stop_requested()` 时直接 `break`
  （`turn_provider_adapter.cpp:136-142`）⇒ 不再调 `next()` ⇒ `stream->error()` 仍是 nullopt
  ⇒ `r.ok` 保持 **true** + 部分文本 + `finish_reason="stop"`（`:160`）。
  而 harness 的取消检查在**轮次顶部**（`agent_harness.cpp:362`），provider 调用（`:513`）与工具执行
  （`:705`）之间**没有取消检查** ⇒ 用户中途取消后，本轮工具**仍会被尝试执行**。
  今天这条路径只用于无 tools 轮（半截文本无害），一旦工具轮走流式即成为真实缺陷。
  ⚠️ 且 `TurnResponse` 无取消标识字段（`include/agenticdsl/contract/illm_turn.h:55-72`）⇒
  只改 adapter 会把用户取消报成 `ProviderError`，违反 ADR-0001
  （`docs/adr/adr-0001-illm-provider-streaming-interface.md:180`；provider 侧已按此实现）。
- **流式下语义与预算退化**：`finish_reason` 被写死 `"stop"`（`:160`）⇒ harness 的截断判定
  （`agent_harness.cpp:651`：`resp.finish_reason == "length"`）在流式下**恒假**
  （ADR-0079 v1.3 #27 的截断检测失效）；usage 只按 `r.text.size()` 估算（`:162`）⇒
  工具轮 text 为空 ⇒ completion_tokens **估成 0**；预算侧
  `CostTrackingDecorator::TrackingStream` 在流结束时按 **`max_tokens`** 扣费
  （`cost_tracking_decorator.cpp:54-56, 78-81`；`max_tokens` 默认 2048，`llm_config.h:64`）
  ⇒ 每个流式 turn 固定扣 2048 token，而非实际用量。

**为什么现在做**：A1 已把 harness 侧出口建好（`harness.token.delta` + ADR-0068 附录 A 登记），
provider 侧的真增量也已 ship（`coding-agent-streaming-real`，2026-12-01）⇒ 剩下的是**既有能力的补齐**，
不是新架构。但补齐的**前提**是先把「能力位 + 降级语义 + 生产接线」立起来，否则补齐本身会引入静默损坏。

## What Changes

### WS0 决策（architect 已裁决，见审稿报告 §四）

- **D1（价值口径）= 最小版**。本 change 交付「工具轮可流式（文本增量）+ 能力位 + 降级语义 + 生产接线」；
  **不做**「tool_call 参数进度事件」（原 Capabilities 里"TUI 在模型还在输出参数时就显示进度"**收回**）。
  理由：仓库内**无任何** tool-call 流式事件的消费方（AgentForge 尚未给出字段级需求）⇒ 为假想消费者设计
  API 是投机性通用化。后续单触发条件见 Capabilities。
- **D2（协议面形态）= a1**（architect 裁决 · 沿用仓内既有先例）：
  - **(a1) 采纳**：L1 **私有 SPI**（独立可选接口，**两件套**：`next_chunk()` + `supports_tool_call_chunks()`）
    + `dynamic_cast` 探测
    ⇒ **不改** `IGenerationStream::next()` 签名、**不改** `ITurnProvider` 签名
    ⇒ 12+ 处**叶实现者**零改动、发布面**零 ABI 破坏**。
  - **形态来源**：仓内同型先例 `include/agenticdsl/contract/itool_registry_streaming.h`
    （头注释：**作者 2026-12-11 裁决 Q2① = 新增独立可选接口**（vtable 一个槽位都不动）·
    **不进 `PDK_CONTRACT_DEPS`**（清单保持 17 头）· **调用方 `dynamic_cast` 探测**
    **加**链内能力查询 `supports_llm_streaming(name)`（`:46-47`）· 提供探测 helper `as_streaming_registry()`）。
    ⚠️ **与先例的关键差异**：先例探测的是**工具对象**（`src/common/tools/registry.cpp:351`），
    **不被装饰器包装**；本 case 探测的是**流对象**（**被**包装）⇒ **必须补转发**（WS1.3）。
  - (a2)/(a3) 备选（architect 另有判断时）：改 `IGenerationStream::next()` 签名 / 给 `ITurnProvider`
    加虚函数 ⇒ **发布面源码不兼容**（`src/common/llm/llm_types.h` 属 `PDK_HEADER_DEPS`，
    `scripts/sync-pdk.sh` 2026-12-15 扩充项；`illm_turn.h` 属 `PDK_CONTRACT_DEPS`）
    ⇒ 须随 **0.2.0 → 0.3.0** minor bump 发布（`docs/guides/three-repo-release-checklist.md:124`）
    ⇒ 按 Impact 的「契约面分支」调整范围与 AC-10。

### WS1 能力位与「禁止静默丢失」（排在最前 —— 这是解除回落的前置）

1. **能力位**：在 `ILLMProvider::ModelCapability` 追加 `ToolUseStreaming`（发布面**源码级增量**，
   枚举追加不改对象布局）+ 新增 `native_tool_streaming_capability(models)`
   （与 `native_tool_capability`（`src/common/llm/llm_types.h:168`）同构的装配期投影，
   ADR-0091 §二.7.4 范式）。
   ⚠️ **不复用 `ToolUse`**：mock 宣告 `ToolUse`（`mock_provider.cpp:193`）但流式口不产 tool_calls
   ⇒ 复用会把「能原生调工具」误当成「能在流里带 tool_calls」。
   ⚠️ **构造期读取并缓存**：能力位在 `TurnProviderAdapter` **构造期**取一次
   （避免每轮调 `available_models()` —— `SerializingDecorator::available_models()` 每轮抢锁，
   `serializing_decorator.cpp:84-89`）。
2. **宣告方**：`CloudLLMAdapter` 宣告 `ToolUseStreaming`（`cloud_adapter.cpp:789` 的能力表）；
   mock / http / llama / finetune **不宣告** ⇒ 现状下唯一能走「带 tools 的流式」的是 cloud。
3. **装饰器转发（a1 的必要条件，不是可选项）**：片段接口是**流对象**上的可选接口 ⇒
   3 个**流包装装饰器**必须实现并转发：
   - `CostTrackingDecorator::TrackingStream`（`src/common/llm/cost_tracking_decorator.h:82`，
     **private 嵌套类**、`inner_` private `:95`）
   - `ComplianceDecorator::ComplianceStream`（`compliance_decorator.h:80`）
   - `RateLimitDecorator::RateLimitStream`（`rate_limit_decorator.h:99`）

   ⚠️ **转发形态 = 「条件转发 + 链内自检」，不是无条件声明**（这是探测可靠性的前提）：
   SPI 是**两件套** —— `next_chunk()`（取一个片段）**加**
   `supports_tool_call_chunks() const`（链内查询：本流及其内层是否真的产片段）。
   包装流的实现 = 对 `inner_` 做 `dynamic_cast<IToolCallChunkStream*>` **递归查询**
   （内层不是片段流或内层查询为 false ⇒ 本层返回 false）；
   `next_chunk()` 仅在 `supports_tool_call_chunks() == true` 时才有定义（否则调用是契约违约）。
   ✅ **形态依据（仓内先例，不是自创）**：`include/agenticdsl/contract/itool_registry_streaming.h:46-47`
   就是 `dynamic_cast` **加** `supports_llm_streaming(name)` 的两件套，**不单靠 `dynamic_cast`**。
   ⚠️ **为什么单靠 `dynamic_cast` 不够**：`dynamic_cast` 只回答「**最外层对象的静态类型**是否实现了接口」，
   回答不了「**链中间**有人没转发」—— 包装流若无条件声明自己实现接口，最外层探测必然成功，
   断链要等到 `next_chunk()` 才暴露（那时 tool_calls 已被拦腰丢掉）。
   补上链内查询后，**断在哪一层都能在最外层一处判出** ⇒ 探测才是真守卫，而不是永不触发的死代码。

   ⚠️ 这 3 个头**不属** `PDK_HEADER_DEPS` / `PDK_CONTRACT_DEPS`（`scripts/sync-pdk.sh:62-70,105-123`）
   ⇒ **不碰发布面 ABI**（但它们在 SDK 安装面内，见 Impact 的「发布面归属」）。
   ✅ 对流透明、**无需改**：`RoutingProvider`（`routing_provider.cpp:255` 直接返回 inner 流）·
   `SerializingDecorator`（`serializing_decorator.cpp:75-81`）· `TracingDecorator`（无
   `decorate_generate_stream` override）。
4. **判定顺序（主判定 = 请求前；运行时探测 = 兜底）**：
   1. **请求前（主判定）**：能力位为 false ⇒ **直接回落 `generate()`**
      ⇒ **零流式请求、零额外计费**（这是「不发流式请求」这条保证的**唯一归属路径**）；
   2. 取流（`provider_.generate_stream()`）—— ⚠️ 取流即发请求
      （`CloudStreamingGenerationStream` 构造函数直接起 worker 线程 POST，`cloud_adapter.cpp:236,323-340`）
      ⇒ **绝不能**用「取流后再探测」来代替第 1 步；
   3. **运行时探测（兜底路径，不是主判定）**：探测 = `dynamic_cast<IToolCallChunkStream*>`
      **且** `supports_tool_call_chunks() == true`。
      两者任一不成立即「链断」⇒ **回落**，**不得**让 tool_calls 在链中途被拦腰丢掉。
      因 SPI 是条件转发（WS1.3），此判定在**最外层一处**即可覆盖「断在任何一层」。
      ⚠️ **本路径的残余代价如实登记（已知代价，不在本 change 修）**：
      片段 SPI 挂在**流对象**上 ⇒ 探测必然发生在请求发出**之后**
      ⇒ 该兜底路径会留下 **1 次 `"stream":true` 请求** + 被丢弃的 `TrackingStream` 析构时按
      `max_tokens` **兜底再扣一次**预算（`cost_tracking_decorator.h:78-81`）。
      ⇒ 「真断链 ⇒ 0 流式请求」**不是本 change 的可实施指标**（要达成须把
      `CloudStreamingGenerationStream` 改为 lazy-start ⇒ 属方案 B，超出本 change 范围，见「明确不做」）；
      本 change 对该路径的**硬要求只有一条**：**不静默丢 tool_calls**
      （回落结果 `ok=true` 且与 `generate()` 结果**逐字相等**）—— 见 AC-3 守卫②。
5. **逐 provider 行为表**（本 change 必须逐条锁死）：

| provider | 能力表 `ToolUse`（取值来源见注） | 流式口产 tool_calls？ | 本 change 后带 tools 的行为 |
|---|---|---|---|
| `CloudLLMAdapter` | ✅ `cloud_adapter.cpp:789` | 现状 ❌ → **本 change 补 ✅** | 走流式（能力位 + 片段接口均成立） |
| `MockLLMProvider` | ✅ `mock_provider.cpp:193` | ❌ | **回落** `generate()`（能力位不宣告） |
| `FinetuneBaseModelProvider` | ✅ `finetune_provider.cpp:40` | ❌（`generate_stream` 返回 nullptr） | **回落** `generate()`（既有逻辑已覆盖） |
| `HttpLLMAdapter` | ❌ `http_adapter.cpp:80` | ❌ | 原生模式本就不开（能力位 false）⇒ 无风险 |
| `LlamaAdapterProvider` | ❌ `llama_adapter_provider.cpp:87` | ❌ | 同上 ⇒ 无风险 |
| `RoutingProvider` | **取自 inner**（`routing_provider.cpp:258-273` 只追加 capabilities 留空的虚拟条目） | 随 inner | 随 inner 判定 |

6. **能力位的已知粒度限制（必须显式登记）**：路由候选按 `ToolUse` 筛
   （`routing_provider.cpp:171-178`），**物理模型未必支持流式工具调用**
   （ADR-0091:69 已把该 per-model 粒度记为 refinement）⇒ 「能力位 true ⇒ 走流式」在路由场景
   **不成立** ⇒ 第 4 步第 3 条的兜底判定**不可省**。
   ⚠️ **兜底实际能兜住什么（别夸大）**：链内查询读的是**装饰链的转发状态**，
   读不到「物理模型有没有吐 `delta.tool_calls`」；后者由 **AC-7**（`finish_reason=="tool_calls"`
   但聚合为空 ⇒ `ok=false`）兜住 ⇒ 两道兜底各自负责一个面，不是同一件事重复两遍。
7. **降级轴向声明**：ADR-0091 §二.4 禁的是「原生协议 vs 自由文本」轴（`adr-0091:176`）；
   本 change 的降级在「**流式 vs 非流式**」轴 ⇒ 不违反「唯一触发源」，但改写稿必须写清（否则复核会读反）。

### WS2 provider 层：解析 + 聚合 + 尾块 + 流内错误

1. **SSE 形态矩阵**（`delta.tool_calls[]` 逐项）：`index`（分片关联键）、`id`（**仅首片**出现）、
   `function.name`（通常**仅首片**，但须容忍出现在非首片）、`function.arguments`（**跨事件分片**）、
   `type`（`"function"`）。聚合后产出契约层 `ToolCall`
   （`include/agenticdsl/contract/llm_protocol.h:27-31`：`id` / `name` / `arguments`）。
2. **聚合器落 L1**：`src/common/llm/` 内的 SSE 辅助（**不动** `llm_protocol.h` ——
   该头定位是「纯数据形状」且属发布面，聚合状态机是 OpenAI 兼容协议私有实现）。
3. **尾块**：`[DONE]` 之前只带 `choices[0].finish_reason`（`stop` / `tool_calls` / `length`）
   或只带 `usage` 的 chunk **必被解析**（现状被 `parse_delta` 跳过 ⇒ 结构性地拿不到）。
4. **流内错误**：`data: {"error": ...}` 形态 ⇒ 进 `error()` 且 `TurnResponse.ok=false`
   （现状 `parse_delta` 解析失败即 nullopt ⇒ 被静默跳过 ⇒ 截断文本当完整回答）。
   ⚠️ 另：`cloud_adapter.cpp:809-812` 在 `!is_available()` 时返回 `error()==nullopt` 的空流
   ⇒ 现状 `next()` 返回空串 ⇒ `ok=true` + 空 `tool_calls` ⇒ 属**静默吞错**，本 change 必须闭合。
5. **usage**：本 change **不**下发 `stream_options.include_usage`（provider 兼容性未知）⇒
   usage 仍走估算，但**估算口径必须覆盖工具参数**（tool name + arguments 字符数）⇒ 工具轮不再计 0。
   ⚠️ 非流式路径今天同样把工具轮估成 0（`turn_provider_adapter.cpp:88` 只按 `r.text.size()` 估）
   ⇒ 估算辅助**流式/非流式共用**（口径分裂本身就是缺陷）。

### WS3 契约面（默认路径 + 备选分支）

- **默认（a1）**：`ITurnProvider` 签名不变、`IGenerationStream::next()` 签名不变
  ⇒ `TurnStreamCallback` 仍只回**文本** delta；tool_calls 由 adapter 聚合后填进 `out.tool_calls`
  （`illm_turn.h:93-95` 的契约文字**已经**承诺「完整响应写入 out（text / tool_calls / usage /
  finish_reason / routing）」⇒ 零契约改动即可承载）。
- **SPI 的三条硬约束**：
  1. **L1 私有 SPI**（`src/common/llm/`），**不进** `scripts/sync-pdk.sh` 清单 ⇒ 不进独立仓发布面；
  2. **转发义务**：3 个流包装装饰器必须实现**条件转发**（链内查询向下递归 + `next_chunk()` 转发，
     见 WS1.3）⇒ 这是 a1 与先例的差异点（先例的对象不被包装）；**只做 `dynamic_cast` 不做链内查询
     ⇒ 探测恒真、等于没有守卫**；
  3. **禁止演化为第二套公开协议**：一旦出现第二个生产者或下游消费者需要该 SPI ⇒ 必须走正式契约评审
     + ADR + minor bump，**禁止**直接往 SPI 上加方法。
- **备选（a2/a3）**：见 D2 与 Impact 的「契约面分支」。

### WS4 harness 事件 + 生产接线（可达性）

1. **事件面不变**：工具轮中**文本**增量照旧逐块发 `harness.token.delta`；工具调用在参数聚合完成后
   **一次性**进入既有流程 ⇒ **不新增总线主题** ⇒ ADR-0068 附录 A 无需改。
2. **取消终态修正（有意行为修正，ADR-0001 合规）**：
   - **harness 侧**：在 `agent_harness.cpp:541` 的 `!resp.ok` 分支**内**（即 `:519` 的
     `out.turns = turn` **之后**，⚠️ 不得早于 `:519` 返回，否则漏计已响应的本轮 turns）
     检查 `token.stop_requested()`
     ⇒ 命中则复用 `:362-370` 的既有 cancelled 分支（`stop_reason="cancelled"` +
     `harness.run.error{error_code:"Cancelled"}`），**不得**落进 `:541-555` 的 `ProviderError` 分支；
     并在 `:705` 执行工具前补一次取消检查。
   - **adapter 侧**：`token.stop_requested()` 时**不得**再吞成 `ok=true`；且不得丢弃 L1 已备好的
     `LLMError::Code::Cancelled`（`cloud_adapter.cpp:249-256`）⇒ 显式置 `ok=false` + 错误消息。
3. **截断判定前移（有意行为修正）**：`finish_reason == "length"` 的判定今天在
   `agent_harness.cpp:651`（位于 `if (!wants_tools)` 分支内 ⇒ **工具轮走不到**）。
   **前移到 `:626`（assistant 消息构造）之前、`:601-625`（扩展决策门控）之后**，
   实现方式 = 强制改写 `wants_tools = false` + `turn_calls.clear()`
   （**与扩展改写成 respond 的分支 `:613-624` 完全同型**）⇒ 随后既有的 `!wants_tools` 路径
   （`:634-659`）自动完成：不带 `tool_calls` 的 assistant 消息 push（`:626-632`）
   + `out.stop_reason = "length"`（`:651`）+ `turn.end{decision:"respond"}` + 终止本轮。
   ⇒ 避免留下无 `role:"tool"` 回填的**悬挂 `tool_calls`**（回填在 `:781-786`）⇒ 下一轮请求被 provider 拒绝。
   ⚠️ **锚点必须是这一处（`:626` 之前），不是 `:590` 之前**：放到 `:590` 之前会让
   `harness.turn.decision` 报 `respond`，与 provider 实际返回的 `tool_calls` 不符；放到扩展门控之前
   会让扩展看不到真实决策（门控失效）。选在门控之后 ⇒ `turn.decision` 仍如实反映 provider 解析结果
   （与既有「扩展改写成 respond」的事件形态同型：`turn.decision=tool_call` → `turn.end.decision=respond`）
   ⇒ **不新增事件、不改 payload 形状**。
   ⚠️ **不特判 steering**：截断轮仍走既有 `:637` 的 steering 续跑语义（该分支不在本 change 变动范围）
   ⇒ 「本轮终止 + `stop_reason="length"`」只在**无 steering 排队**时成立
   ⇒ AC-8 的夹具**不排队 steering 消息**，并把该前提写进用例注释。
   ⚠️ 该缺陷**非流式路径今天同样存在** ⇒ 判定读 `resp.finish_reason`、两条路径共用这段代码
   ⇒ 天然覆盖；AC-8 仍要求流式/非流式**各一例夹具取证**。
4. **生产接线**：`enable_streaming` 仍**默认关闭**（行为逐字不变），但必须有**显式可达的开启路径**：
   demo 侧加一个显式 opt-in 开关 + `docs/guides/chat-agent-cli.md` 写清 SDK 侧如何构造
   `TurnProviderAdapter(provider, /*enable_streaming=*/true)` + 至少一个 e2e 用例以
   `enable_streaming=true` + 带 tools 的 turn 跑通（防「零调用方 SHIPPED」重演），
   且该 e2e **必须经过 `DSLEngine::decorate_provider` 产出的真实装饰链**（禁止用裸 adapter 冒充生产可达）。

### 明确不做

- 不做「流式执行工具」（参数未完整即执行 = 语义错误）；
- 不做「tool_call 参数进度事件」（D1；**待登记**的后续单，触发条件见 Capabilities）；
- 不改非流式路径的**协议语义**（`generate()` 的请求/响应形状逐字不变；WS4.2/WS4.3 的两处修正是
  **既有缺陷修正**，且**同时覆盖**非流式路径 —— 不构成「改非流式行为」）；
- 不引入 `stream_options.include_usage`（provider 兼容性未知）；
- **不做「`CloudStreamingGenerationStream` 改 lazy-start」**（= 方案 B）：片段 SPI 挂在流对象上 ⇒
  断链探测必然发生在请求发出之后 ⇒ 「真断链 ⇒ 0 流式请求」在本 change 内**不可实施**
  （见 WS1.4 + AC-3 守卫② 的残余代价登记）⇒ 若要消除该残余路径，须另立单（改流生命周期 + 连带
  「未启动即销毁的流不触发兜底扣费/退款」的计费语义）。
  ⚠️ 该后续单**必须**把 `CostTrackingDecorator` 的 `max_tokens` 兜底回归一并纳入
  （`cost_tracking_decorator.cpp:73-82` —— 它是 Phase 5 **REQ-IPD-002 的 budget-hole 修复**，
  不是可自由调整的临时口径）；
- 不修「流式按 `max_tokens` 扣预算」的既有口径（登记为已知代价 + 后续单，不在本 change 膨胀范围）；
- 不动 ADR-0091 的协议语义（原生 tool calling 仍是默认路径；本 change 的降级在「流式 vs 非流式」轴）。

## Acceptance Criteria

> 守卫落点：`tests/test_toolcall_streaming_delta.cpp`（新建 · provider + adapter + 能力位 + 降级）·
> `tests/test_pdk_chat_session_toolcall_streaming.cpp`（新建 · harness 事件时序 + 工具执行 + 取消 + 截断）·
> 复用 `tests/test_streaming_real_delta.cpp`（HttpMockServer 分批 SSE 手法）。
> ⚠️ 新增测试 `.cpp` 后**必须重新 `cmake` configure**（GLOB 在 configure 时求值，见 `tests/AGENTS.md` §4）。
> ⚠️ **e2e 必须走真实装饰链**（`DSLEngine::decorate_provider` 产出）—— 参照 `tests/AGENTS.md` §2
> Recording Provider 模式；用裸 `CloudLLMAdapter` 会造成「守护了不可达路径」的假绿。

- [ ] **AC-1 能力位存在且可判**：`ILLMProvider::ModelCapability` 追加 `ToolUseStreaming`；
      新增 `native_tool_streaming_capability(models)`；`CloudLLMAdapter` 宣告它，
      mock / http / llama / finetune **不**宣告；能力位在 adapter **构造期**读取并缓存
      （不得每轮调 `available_models()`）。
      **守卫**：逐 provider 断言能力位取值 + 「mock 宣告 `ToolUse` 但不宣告 `ToolUseStreaming`」的反例断言
      + 「同一 adapter 连续 N 轮后 `available_models()` 调用次数 = 1」。
- [ ] **AC-2 能力位为 false ⇒ 请求前回落（「零流式请求」的唯一归属路径）**：
      `TurnProviderAdapter` 在「请求带 tools 且能力位 false」时**不发起流式请求**，改走 `generate()`。
      **夹具（必须写明，否则本 AC 无可行实现）**：能力表过滤装饰器 —— 在 `CloudLLMAdapter` 外再套一层
      只把 `available_models()` 结果里的 `ToolUseStreaming` **剔除**的装饰器（其余调用全直通）
      ⇒ 既保住「HTTP 可计数」，又不与 WS1.2「cloud 宣告能力位」冲突。
      ⚠️ 能力位是 inline 自由函数（`native_tool_streaming_capability(models)`，与
      `native_tool_capability`（`llm_types.h:168-175`）同构）⇒ **只能从能力表剥**，没有可 override 的虚函数；
      这也正是 ADR-0091 §二.4「能力表是唯一触发源」的形态（不得为测试另开直填通道）。
      ⚠️ **不得**改用 `MockLLMProvider` 当夹具：它不发 HTTP ⇒ 请求计数无处可取
      （它只能断言 `tool_calls` 非空，不能断言「没发流式请求」）。
      **守卫**：HttpMockServer 计数 —— `"stream":true` 请求数 = **0**、`"stream":false` 请求数 = **1**，
      且该请求体 `"stream"` 字段为 `false`（`build_request_body(req, /*stream=*/false, ...)`
      ⇒ `j["stream"] = stream`）；返回结果 `ok == true` 且 `tool_calls` 非空。
- [ ] **AC-3 运行时探测（兜底路径）—— 两个守卫 + 两个夹具，夹具不得混用**：
      ① **真实装饰链不断链**：`DSLEngine::decorate_provider` 装配的**真实链** + HttpMockServer，
      跑**混合轮**（content 与 tool_calls 同现；纯工具轮无文本 delta ⇒ 无法断言「首 delta 早于整轮」）
      ⇒ `dynamic_cast<IToolCallChunkStream*>` 命中 **且** `supports_tool_call_chunks() == true`
      **且**工具轮确实走流式（首个 `harness.token.delta` 早于整轮完成 + `tool_calls` 由流式路径产出，
      非回落路径产出）。
      ② **断链兜底不静默丢 tool_calls**：在 `CloudLLMAdapter` 与 `CostTrackingDecorator` **之间**
      插入一个**不转发**片段 SPI 的包装流（制造**链中间**断链 —— 这是真实失效形态：
      新增内层装饰器忘了转发）⇒ 最外层 `TrackingStream` 仍是片段流但
      `supports_tool_call_chunks() == false` ⇒ 探测判「链断」⇒ **走回落**。
      **断言（不要并列分支，按此逐条判）**：
      a. `ok == true`；
      b. `tool_calls` 非空，且与「同一夹具直接走 `generate()` 的结果」**逐字相等**；
      c. `"stream":false` 请求数 = **1**（回落的唯一一次非流式请求）；
         `"stream":true` 请求数 **≤ 1**，且与计费**同进同退** —— 等于 1 ⇒ `cost_usd` 内含一次
         `max_tokens` 兜底扣费（`cost_tracking_decorator.cpp:73-82`）；等于 0 ⇒ 不含
         （被丢弃的流在 worker 发出 POST 前已被取消）。**故意不锁 `= 1`**：锁死会把
         「worker 是否已发出 POST」的时序变成 flake；
         ⚠️ 两种不一致形态**都算红**：「发了流式请求但没扣费」· 「没发请求却扣费」；
      d. 该轮 `harness.token.delta` 计数 = **0**（回落路径不产 delta）。
      ⚠️ **禁止**用「不发 HTTP 的内存桩流」制造断链 —— 那样请求计数恒 0 ⇒ 空断言假绿
      （`tests/AGENTS.md` §2 的假绿警示）。
      ⚠️ **禁止**把注入点放到 `CostTrackingDecorator` **之外**：最外层会变成非片段流 ⇒
      测的是「SPI 缺席」这一平凡分支，测不到「链中间没转发」这个真实失效形态。
- [ ] **AC-4 `delta.tool_calls` 解析与聚合逐字相等**。**样例集（缺一即红）**：
      ① arguments 跨多个 SSE 事件；② 两个 tool_call 的 `index` **交错**（0,1,0,1）；③ `index` **乱序**到达；
      ④ `id` + `name` 仅首片、后续片 `id` 为空；⑤ 缺 `index`（默认 0）；⑥ 空 arguments；
      ⑦ 同一事件同时含 `content` 与 `tool_calls`；⑧ content 与 tool_calls **混排**多事件；
      ⑨ `type:"function"` 字段存在；⑩ `name` 出现在**非首片**（宽容度）。
      **守卫**：聚合结果（`id` / `name` / `arguments`）与期望**逐字相等**。
- [ ] **AC-5 尾块不丢**：`[DONE]` 之前只带 `choices[0].finish_reason` 的 chunk 被解析 ⇒
      `TurnResponse.finish_reason` 分别为 `"stop"` / `"tool_calls"` / `"length"`；
      **只带 `usage` 的尾块**同样不被丢弃。
      **守卫**：三种 `finish_reason` 各一例 + usage-only 尾块一例。
- [ ] **AC-6 流内错误不吞**：`data: {"error": ...}` ⇒ `IGenerationStream::error()` 非 nullopt
      **且** `TurnResponse.ok=false`（非 2xx 仍走既有 `llm_error_for_status` 映射）；
      `cloud_adapter.cpp:809-812` 的 `!is_available()` 空流**不得**返回 `ok=true` + 空文本。
- [ ] **AC-7 协议完整性失败 ⇒ `ok=false`**（对应「禁止静默丢失」，ADR-0091 §二.4）：
      ① `finish_reason=="tool_calls"` 但聚合结果为空；② 某个 `ToolCall` 缺 `name` 或 `id`；
      ③ `arguments` 非法 JSON；④ 缺 `index` 且 `id` 与当前槽位冲突（**不得**拼进同一槽位）。
      **守卫**：四种形态各一例 ⇒ `TurnResponse.ok == false` **且** 工具**未**被执行。
- [ ] **AC-8 截断不执行工具 + 无悬挂 `tool_calls`**：`finish_reason == "length"` ⇒
      工具**执行次数 = 0**、`stop_reason == "length"`、
      **conversation 与导出 messages 中无悬挂 `tool_calls`**（assistant 消息不带 `tool_calls`）、
      下一轮请求体中**无**无回填的 tool_calls。
      **守卫**：**流式与非流式各一例**；判定点 = `agent_harness.cpp:626` 之前的强制改写
      （见 WS4.3；**不是** `:590` 的 `harness.turn.decision` 之前）；夹具**不排队 steering 消息**
      （steering 续跑语义不在本 change 变动范围，排队会让「本轮终止」不成立）。
- [ ] **AC-9 工具调用恰好执行一次、参数等值**：带 tools 的流式轮中，工具执行**次数 = 1**、
      收到的参数 JSON 与模型给出的**等值**；不重复执行、不以半参数执行；
      `assistant` 消息携带 `tool_calls`（ADR-0091 协议必需）且 `tool_call_id` 回填一致
      （`agent_harness.cpp:624-627`）。
- [ ] **AC-10 契约面定案并留痕**：D2 的选择与理由落进 `openspec/changes/<name>/design.md`
      （或 ADR）；**默认路径下**断言 `ITurnProvider` 与 `IGenerationStream::next()` 的签名**未变**
      （编译期 + 既有 ctest 全绿）；且断言 `IToolCallChunkStream` 位于 **L1** 且
      **未**出现在 `scripts/sync-pdk.sh` 的发布清单里（挂既有 drift-guard）。
      **若**最终选 (a2)/(a3)：本 AC 改为 —— 版本 **0.2.0 → 0.3.0**、`docs/CHANGELOG.md` 记 ABI 变化、
      `scripts/sync-pdk.sh` 同步后独立仓 standalone 构建 + ctest 通过。
- [ ] **AC-11 事件时序不变（两栏分列）+ 混合轮首 delta 可观测**：
      **总线主题**（ADR-0068 附录 A 册）：`harness.token.delta`* → `harness.turn.decision` →
      `harness.turn.end`；**扩展事件**（`docs/specs/extension-events.md`）：
      `tool.before_call` → `tool.after_call`。
      **不新增**总线主题（ADR-0068 附录 A 不变）。
      ⚠️ **AC-11 限定「混合轮」**（content 与 tool_calls 同现）：该场景下首个 token delta 到达时间
      显著早于整轮完成 —— 沿用 `tests/test_streaming_real_delta.cpp` 的判据模式（**绝对裕量**口径，
      不用 `first/total` 比值 —— 该比值在重载下已实测假红，见该文件 2026-12-14 判据口径变更注）。
      **且**「纯 `tool_calls`（无文本 delta）」场景：`harness.token.delta` 计数 = 0（不得有幽灵事件）。
- [ ] **AC-12 取消终态可机判**：`stop_token` 中断在途流式读取 ⇒
      `stop_reason == "cancelled"`（或 `harness.run.error.error_code == "Cancelled"`，**非** `ProviderError`）
      **且** 工具执行次数 = 0 **且** 无残留线程 **且** `request_stop()` 返回后**不再新增**
      `harness.token.delta`。
      ⚠️ 相对现状（`turn_provider_adapter.cpp:137` 的 `break` ⇒ `ok=true` + 部分文本）这是**有意的行为修正**
      （对齐 ADR-0001）；现状已有取消用例但**未断言 `stop_reason`**
      （`tests/test_pdk_chat_session_token_streaming.cpp:236-260`）⇒ 本 AC 是**补齐该路径的终态断言**。
- [ ] **AC-13 usage 估算覆盖工具参数**：工具轮的估算口径覆盖 **tool name + arguments 字符数**
      ⇒ `completion_tokens > 0`（不再估成 0）；`estimated=true` 口径不变
      （ADR-0090 §二.5：禁止写死常量）；估算辅助**流式 / 非流式共用同一实现**（口径不得分裂）。
- [ ] **AC-14 生产可达**：demo 有**显式** opt-in 开关（默认关 ⇒ 既有行为逐字不变）；
      至少一个 e2e 用例以 `enable_streaming=true` + **带 tools** 的 turn 跑通，
      且该 e2e **经过 `DSLEngine::decorate_provider` 的真实装饰链**（禁止裸 adapter）；
      ⚠️ **必须有「流式路径确实被走到」的非空断言**：HttpMockServer 收到 `"stream":true` 请求数 **≥ 1**
      **且** 该轮 `harness.token.delta` 计数 **> 0**。
      缺这条断言时，若夹具用不宣告 `ToolUseStreaming` 的 provider（mock / 录制 provider），
      turn 会经 AC-2 的回落路径「跑通」⇒ 用例绿但流式一行没走 ⇒ 正是「零调用方 SHIPPED」的重演形态；
      `docs/guides/chat-agent-cli.md` 记录开启方式、SDK 侧构造方式，
      并写明「开启流式后工具轮预算暂按 `max_tokens` 扣减」（`cost_tracking_decorator.cpp:87-92`）。
- [ ] **AC-15 非流式路径与既有行为逐字不变**：既有 ctest 全绿；「非流式 provider 不产生 delta 事件」
      守卫仍成立（`tests/test_pdk_chat_session_token_streaming.cpp` 既有断言）。

## Capabilities

- **混合轮（模型先出文本前言、再调工具）的首文本增量提前到达**：AgentForge 侧在「模型正在生成」的阶段
  不再空等整轮结束（文本增量经 `harness.token.delta` 逐块出）。
- **工具参数在聚合完成后一次性可用**：参数完整性由聚合器保证 ⇒ 工具**只执行一次**、参数等值。
- **流式可中断**：取消能中断在途读取，且**不会**触发半参数工具执行。
- ⚠️ **诚实边界（本 change 不兑现的能力）**：
  1. **纯工具轮（`delta.content` 为空）在参数生成期间仍无任何可见增量** —— 这是 OpenAI 兼容原生工具调用的
     主流形态（调工具时模型只产 `tool_calls`）⇒ 本 change **不**提供「模型还在输出参数时的逐字进度」。
     ⇒ 原提案 Capabilities 里「TUI 能在模型『还在输出参数』时就显示进度」**不成立，已收回**。
  2. 该能力**待登记**为后续单 `coding-agent-toolcall-delta-progress`
     （**触发条件**：AgentForge 给出明确的消费字段与渲染形态 —— 事件名 / payload / 与 `harness.turn.decision`
     的时序）⇒ 届时需要扩 `ITurnProvider` 契约（发布面）+ 新增总线主题（ADR-0068 附录 A 登记），
     按 D2 备选分支处理。
     ⚠️ **当前无载体**（`.rddf/improvements/` 下无该文件）⇒ 立项动作待触发条件满足时执行，
     不得先造空提案占位。

## Impact

- **改动面**：
  - `src/common/llm/llm_types.h`（**发布面**：`PDK_HEADER_DEPS`）—— 追加 `ToolUseStreaming` 枚举值
    + 新增 `native_tool_streaming_capability()`；
  - `src/common/llm/cloud_adapter.{h,cpp}` —— SSE 解析（tool_calls 分片 / 尾块 finish_reason / usage-only 尾块 /
    流内错误 / `!is_available()` 空流）+ 能力表宣告；
  - `src/common/llm/tool_call_stream.{h,cpp}`（**新建** · L1 私有 SPI）—— 片段接口（**两件套**：
    `next_chunk()` + `supports_tool_call_chunks() const`，形态照抄 `itool_registry_streaming.h:46-47`）
    + 聚合器（**不动** `include/agenticdsl/contract/llm_protocol.h`）；
  - `src/common/llm/cost_tracking_decorator.h` · `compliance_decorator.h` · `rate_limit_decorator.h`
    —— **3 个流包装装饰器「条件转发」片段接口**（WS1.3 的链内查询 + `next_chunk()` 转发；
    这三个头**不在**发布面清单 ⇒ 不碰 ABI，但在 SDK 安装面内）；
  - `src/common/llm/turn_provider_adapter.{h,cpp}` —— 回落判定改能力位（构造期缓存）+ 请求前判定 +
    聚合 + 取消终态修正；
  - `pdk/chat_session/src/agent_harness.cpp` —— **取消终态映射**（复用 `:362-370` 的 cancelled 分支，
    `:705` 前补取消检查）+ **截断判定前移**（`:626` 之前、`:601-625` 扩展门控之后）+ 截断轮 transcript 语义；
  - `examples/pdk_chat_demo/main.cpp` —— 显式 opt-in 开关 + `:1176-1182` 的 `ModelCapability` switch
    **补 `ToolUseStreaming` 分支**（该 switch **无 `default`** ⇒ 不补会触发 `-Wswitch` 警告；
    工程未开 `-Werror`，属警告而非编译失败，但不应留新警告）；
  - `docs/guides/chat-agent-cli.md` —— 开启方式、SDK 侧构造方式、预算口径提示；
  - **默认路径下不改**：`include/agenticdsl/contract/illm_turn.h`（`ITurnProvider`）、
    `IGenerationStream::next()` 签名、以及 12+ 处**叶**实现者
    （`mock_provider.cpp:20` · `http_adapter.cpp:21` · `llama_adapter_provider.cpp:21` ·
    `cloud_adapter.cpp:102,114,227` · `finetune_provider.cpp:30` · `routing_provider.cpp:238` ·
    `serializing_decorator.cpp:54` · `orchestration_illm_provider.cpp:58` ·
    `illmprovider_decorator.cpp:41`）。
- **发布面归属（两个面分别说清）**：
  - **SDK 安装面**（`cmake --install`）：根 `CMakeLists.txt:388`（`include/`）与 `:397-399`
    （`src/common/`，`PATTERN "*.h"`）⇒ 新 L1 头 `tool_call_stream.h` **会被装进 SDK 安装面**；
    3 个被改的装饰器头（`cost_tracking_decorator.h` / `compliance_decorator.h` /
    `rate_limit_decorator.h`）**也在**该安装面内 ⇒ WS1.3 之后它们 include 新头是**自洽的**
    （新头同样被安装，无悬空 include）—— 这一步无需额外动作，写入此处以免被误判成「漏发」。
  - **PDK 独立仓**：`PDK_HEADER_DEPS` 是**定长清单**（`scripts/sync-pdk.sh:62-70`）
    ⇒ 新 L1 头**不进**独立仓；`llm_types.h` **是**清单成员（`:67`）⇒ 改它须同步独立仓。
  - ⚠️ **两者发布语义不同，不要混为一谈**：`llm_types.h` 之所以在清单里，是因为它**被公共头直接引用**
    （`include/agenticdsl/contract/i_llm_provider_decorator.h:15`）⇒ 独立仓缺它就编译不过；
    新 L1 头只被 `src/common/**`（L1）引用，独立仓不装 `src/` ⇒ 不进清单是**正确**的，不是遗漏。
- **契约与发布面**：
  - 默认路径：**发布面源码级增量**（枚举追加 + inline 函数）⇒ 不改虚函数表 ⇒ 不破坏 ABI；
    按三仓清单「发布面契约变更必须落在新的 minor 版本」⇒ 随 **0.3.0** 发布（0.2.0 → 0.3.0）。
  - ⚠️ **默认路径同样有发布义务**（critic SHOULD_FIX-1）：`llm_types.h` 是 `PDK_HEADER_DEPS` 的**逐字复制**文件
    ⇒ 改它触发 **J3 内容漂移守卫**（`tools/check_pdk_closure.py:43-46,286-289`）
    ⇒ 须 `scripts/sync-pdk.sh` 同步 + 独立仓 standalone 构建 + ctest +
    `scripts/verify_sdk_package.sh --surface/--consume`（**不是**只有 a2/a3 分支才有这些义务）。
  - 备选路径（a2/a3）：发布面**源码不兼容** ⇒ 同上 minor bump + `docs/CHANGELOG.md` ABI 条目
    + 独立仓同步构建（见 `docs/guides/three-repo-release-checklist.md`）。
- **风险**：
  - 解除回落 ⇒ 工具调用可能被静默丢 ⇒ **三道各管一面，不重复**：
    ① **请求前能力位**（`AC-2`：能力位 false ⇒ 根本不发流式请求）；
    ② **链内查询**（`AC-3`：`dynamic_cast` + `supports_tool_call_chunks()` ⇒ 装饰链断在哪一层都判得出，
    回落保 tool_calls 不丢）；
    ③ **协议完整性**（`AC-7`：`finish_reason=="tool_calls"` 但聚合为空 / 缺 `id`·`name` / 非法 JSON
    ⇒ `ok=false`，不静默当 respond）；
  - **装饰器链断链 ⇒ 流式收益归零 = 目标场景未交付**（B1）⇒ 3 个包装流必须**条件转发**（AC-3 守卫①，
    混合轮夹具）；
  - **断链兜底路径的残余代价（已知代价，不在本 change 修）**：片段 SPI 挂在流对象上 ⇒
    探测必然发生在请求发出之后 ⇒ 该兜底路径会留下 **1 次 `"stream":true` 请求** +
    `TrackingStream` 析构的 `max_tokens` 兜底扣费（`cost_tracking_decorator.h:78-81`）
    ⇒ AC-3 守卫② 断言「请求数与扣费**同进同退**」（不锁固定计数 ⇒ 不引入时序 flake），
    如实登记代价而不假装它是 0；
    消除它须改流生命周期（lazy-start）⇒ 另立单。本 change 对该路径只保证「**不静默丢 tool_calls**」；
  - 取消被吞 ⇒ 取消后仍尝试执行工具 ⇒ AC-12 显式修正（**有意改既有流式行为**，且对齐 ADR-0001）；
  - 流式下 `finish_reason` / usage / 预算三项口径弱于非流式 ⇒ AC-5/AC-8/AC-13 覆盖前两项；
    预算项（按 `max_tokens` 扣费）**显式登记为已知代价**，不在本 change 修（AC-14 的文档项须提示下游）；
  - `ComplianceStream` 的 `completion_hash` 只累计**文本**（`compliance_decorator.cpp:139`）
    ⇒ 工具参数不进合规哈希（**既有洞**，本 change 不扩大范围，但记录在案）；
  - 路由场景下能力位是**模型级**投影，物理模型未必支持流式工具 ⇒ 取流后的兜底判定不可省（WS1.6）。
- **估时**：**6–8 天**（含 3 个装饰器转发 + harness 取消终态 + 截断前移 + 发布面同步 + 守卫；
  原估 4–6 天未计本轮 BLOCKER 的必做项 —— 已修正）。
- **依赖**：
  - `coding-agent-harness-token-streaming`（A1，2026-12-16 SHIPPED）—— 本提案在其之上补 provider 侧；
  - `coding-agent-streaming-real`（2026-12-01 SHIPPED）—— provider 真增量已具备；
  - `coding-agent-tool-protocol`（2026-12-15 SHIPPED）—— 原生 tool calling 协议已具备；
  - ADR-0091（原生工具协议）—— 本提案不改其协议语义；能力位沿用其 §二.7.4 范式；
  - ADR-0001（取消可识别）—— WS4.2 的修正目标；
  - ⚠️ **本 change 自带前置**：WS1 能力位 + 降级语义 + 装饰器转发是「解除回落」的**必要前置**，
    已**内联**在本提案内（不拆独立单 —— 拆开会出现「已解除回落但能力位未立 / 链未转发」的中间态）。
- **待登记的后续单**：`coding-agent-toolcall-delta-progress`（参数进度事件；触发条件见 Capabilities，
  当前**无载体**，触发条件满足时立项）；「流式按 `max_tokens` 扣预算」的口径修正（已知代价）。
- **审稿指针**：`.rddf/reviews/coding-agent-toolcall-streaming.md`（architect 审稿报告，含 oracle/critic 判定、
  5 条 BLOCKER 的闭合判据、D1/D2 裁决、复审清单）。
