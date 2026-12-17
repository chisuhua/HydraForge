# coding-agent-toolcall-streaming — 架构审稿报告

> **性质**：architect 对 improvement 改写稿的**审稿报告**（非 ADR、非验收报告）。
> **作者**：architect（by user · 2026-12-16）
> **审查对象**：`.rddf/improvements/coding-agent-toolcall-streaming.md`（改写稿，未提交 · 2 files / +259/−46）
> **评审链**：oracle（1 轮 · REJECT）→ critic（1 轮 · REJECT · `mergeable: no`）→ 本报告（裁决 + 改稿要求）→ **第 2 轮复审**：oracle（REJECT，B1/B3/B4/B5 闭合、B2 未闭合）+ critic（REJECT · `mergeable: no`）→ 第 2 次修订 → **第 3 轮复审**：critic（**APPROVE_WITH_CONDITIONS** · `mergeable: yes` · `scope_exceeded: false`，B2 闭合，2 SHOULD_FIX + 1 NIT 不阻断）
> **档位**：`plan`（产物路径 `.rddf/improvements/**`；第 2/3 轮继承 `plan`）
> **关联**：`backlog: coding-agent-toolcall-streaming`（change 尚未立项 ⇒ 无 change 号可指）
> **上游**：metis 1 轮（已用满预算），结论落盘于提案头部 `## metis 结论` 段

---

## 一、意图陈述（本次审查的判据前提）

对改写稿拍板三件事：

1. **D1（价值口径）= 最小版** —— 交付「工具轮可流式（文本增量）+ 能力位 + 降级语义 + 生产接线」；
   **不做** tool_call 参数进度事件；原 Capabilities 的「TUI 能在模型还在输出参数时就显示进度」已收回，
   登记为后续单 `coding-agent-toolcall-delta-progress`（触发条件 = AgentForge 给出字段级消费需求）。
2. **D2（协议面形态）= 首选 a1** —— L1 独立可选接口 + `dynamic_cast` 探测；
   `ITurnProvider` 签名与 `IGenerationStream::next()` 签名**均不变** ⇒ 12+ 处叶实现者零改动、发布面零 ABI 破坏。
3. **能否按现文立项**。

**范围边界**：只审这份改写稿及其对既有 ADR / 契约 / 发布面的影响；不审 AgentForge 侧实现；本轮不产生代码。

---

## 二、评审结论

| 评审者 | 判定 | 信号 |
|---|---|---|
| oracle | **REJECT**（方向认可，须修正结构性缺陷后重新提交，**无需**退到 a2/a3） | — |
| critic | **REJECT** | `mergeable: no` · `scope_exceeded: false` |

**两评审去重后完全对齐为 5 条 BLOCKER**（其中 B1 使本 change 的目标场景在生产链直接失败）。
全部条目落在本 change 声明范围内 ⇒ 无 `scope_exceeded` 条目。

---

## 三、5 条 BLOCKER 与闭合判据（复审只验这 5 条）

### B1｜装饰器链断链 ⇒ 目标场景在生产链直接失败
**位置**：改写稿 `:115-116`（WS1.3「运行时探测作第二道保险」）× `:256-260`（Impact「装饰器零改动」）×
`:274`（风险行「流式收益归零」）× `:224-226`（AC-13）× metis 处置行 `:31`（「12+ 处零改动」）。

**根因**：`dynamic_cast` 的载体只能是**流对象**，而生产链的流**恒为装饰器包装流** ——
`CostTrackingDecorator::TrackingStream`（`src/common/llm/cost_tracking_decorator.h:82`，**private 嵌套类**，
`inner_` private `:95`）· `ComplianceDecorator::ComplianceStream`（`compliance_decorator.h:80`）·
`RateLimitDecorator::RateLimitStream`（`rate_limit_decorator.h:99`），三者被 `decorate_generate_stream`
强制套上（`cost_tracking_decorator.cpp:51-57`），而 `ILLMProviderDecorator::generate_stream` 是 `final`
（`include/agenticdsl/contract/i_llm_provider_decorator.h:65-66`）+ `DSLEngine::decorate_provider`
**无条件**套 `CostTrackingDecorator`（`src/core/engine.cpp:273-278`）⇒ 探测恒为 `nullptr`
⇒ 每个工具轮流式尝试都回落 ⇒ Capabilities 第 1 条永不成立，AC-13 在回落路径下同样满足（**假绿**）。

> ⚠️ **与仓内同型先例的关键差异**：`IToolRegistryStreaming` 的探测对象是**工具对象**
> （`src/common/tools/registry.cpp:351`），**不被装饰器包装**；本 case 的探测对象是**流对象**（**被**包装）
> ⇒ 照抄形态时**必须补转发**，否则「先例成立、本方案不成立」。

**architect 裁决**：**改稿必须**把 3 个包装流纳入改动面并**转发**片段接口；
`RoutingProvider`（`routing_provider.cpp:255` 直接返回 inner 流）· `SerializingDecorator`
（`serializing_decorator.cpp:75-81`）· `TracingDecorator`（无 `decorate_generate_stream` override）
对流透明 ⇒ **只需改 3 个**。这 3 个头**不属** `PDK_HEADER_DEPS` / `PDK_CONTRACT_DEPS`
（`scripts/sync-pdk.sh:62-70,105-123`）⇒ **不碰发布面 ABI**。

**闭合判据（复审只验）**：
- [ ] 改写稿的 WS1.3 / Impact / metis 处置行 / 风险行**均不再出现**「装饰器零改动」「12+ 处零改动」的表述；
- [ ] 改写稿列明 3 个包装流的转发义务 + 「这 3 个头不在发布面清单」的依据；
- [ ] AC-3 含守卫①：**过真实 `CostTrackingDecorator` 链后探测不断链**（生产可达性）；
- [ ] AC-13 的 e2e **必须经过 `DSLEngine::decorate_provider` 产出的真实装饰链**，
      禁止用裸 `CloudLLMAdapter` 冒充生产可达（参照 `tests/AGENTS.md` §2 Recording Provider 模式）。

### B2｜探测点位置错 ⇒ 双 HTTP 请求 + 双计费
**位置**：改写稿 `:112-116`（WS1.3 判定次序）。

**根因**：运行时探测的载体只能是 `provider_.generate_stream()` 的**返回流** ⇒ 取流即发请求
（`CloudStreamingGenerationStream` 构造函数直接起 worker 线程 POST，`src/common/llm/cloud_adapter.cpp:236,323-340`）
⇒ 「先取流 → 探测失败 → 回落 `generate()`」= **一次已发请求 + 一次回落请求**；
且被丢弃的 `TrackingStream` 析构时按 `max_tokens`（默认 2048，`src/common/llm/llm_config.h:64`）
**兜底再扣一次**预算（`cost_tracking_decorator.h:78-81` 自陈该语义）。

**architect 裁决**：**能力位判定必须前移到调用 `generate_stream()` 之前**（能力位 false ⇒ 直接回落，
不发请求、不产生额外计费）；运行时探测降级为**第二道保险**（链上探测不到 ⇒ 回落，不静默丢）。

**闭合判据**：
- [ ] 改写稿写明判定顺序：**能力位（请求前）→ 取流 → 运行时探测（第二道保险）**；
- [ ] AC-3 含守卫②：**断链回落时 `"stream":true` 请求数 = 0、非流式请求数 = 1**（HttpMockServer 计数）。

### B3｜AC-10 在纯工具轮不可满足 + Capabilities 过度承诺未收口
**位置**：改写稿 `:210-216`（AC-10）× `:72-78`（Why ③）× `:232-233`（Capabilities 第 1 条）。

**根因**：纯工具轮（模型只产 `tool_calls`，`delta.content` 为 null —— 与
`cloud_adapter.cpp:737-745` 的非流式同构逻辑一致）**没有任何文本 delta** ⇒ AC-10 的守卫**不可能满足**
（或被实现成对空事件集的空断言 ⇒ 假绿）。改写稿自己的 Why ③ 已写「工具轮 text 为空 ⇒ completion_tokens 估成 0」
⇒ **文档内自相矛盾**。

**architect 裁决**：**AC-10 限定到「混合轮」（content 与 tool_calls 同现）」**并给该场景单独样例；
**Capabilities 第 1 条改写为**「混合轮的首文本增量提前到达；**纯工具轮仍无可见增量**
（工具参数聚合完成前无事件）」。D1 方向**不推翻**（仓内登记的 AgentForge Sprint 28 前置是
「流式 Token 渲染」文本增量，见 `.rddf/improvements/coding-agent-harness-token-streaming.md:27-28,74`）。

**闭合判据**：
- [ ] AC-10 明确限定场景 + 补「纯 `tool_calls`（无文本 delta）」序列样例（断言 `harness.token.delta` 计数 = 0）；
- [ ] Capabilities 第 1 条按上述口径改写（**不再出现**「工具轮也能拿到增量 / 不再空等整轮结束」的无条件表述）。

### B4｜取消终态与 ADR-0001 冲突，且改动面缺 harness 侧
**位置**：改写稿 `:155-156`（WS4.2）× `:217-220`（AC-11）× `:252`（Impact 改动面）。

**根因**：`TurnResponse` **无取消标识字段**（`include/agenticdsl/contract/illm_turn.h:55-72`）
⇒ 「可区分终态」在契约层**不可实现**；唯一可实现的 `ok=false` 会被 harness 映射为
`stop_reason="error"` + `harness.run.error{error_code:"ProviderError"}`
（`pdk/chat_session/src/agent_harness.cpp:541-555`）⇒ **用户取消对调用方不可识别**，
与 ADR-0001「`Cancelled` 区分用户主动取消 vs 错误取消」
（`docs/adr/adr-0001-illm-provider-streaming-interface.md:180`；provider 侧已按此实现，
`cloud_adapter.cpp:130-135,249-256`）**冲突**。另：adapter 现状在 `token.stop_requested()` 时 `break`
而**不再调 `next()`**（`src/common/llm/turn_provider_adapter.cpp:136-142`）⇒ L1 已备好的
`LLMError::Code::Cancelled` 被丢弃。且 Impact 的 harness 改动项（`:252`）只写「截断不执行工具」
⇒ **AC-11 要求的 harness 侧取消处理不在改动面内** ⇒ AC-11 不可实施。

**architect 裁决**：**harness 侧必须加取消终态映射** —— 在 `agent_harness.cpp:517` 之后或 `!resp.ok` 分支内
查 `token.stop_requested()`，命中则复用 `:362-370` 的既有 cancelled 分支
（`stop_reason="cancelled"` + `error_code:"Cancelled"`）；并在 `:705` 执行工具前补一次取消检查。
同时 adapter 侧不得再吞掉 L1 的 `Cancelled`。

**闭合判据**：
- [ ] AC-11 含断言「`stop_reason == "cancelled"` 或 `harness.run.error.error_code == "Cancelled"`
      （**非** `ProviderError`）」；
- [ ] Impact 的 harness 改动项包含「取消终态映射」；
- [ ] 改写稿**不再声称**「该路径目前无既有守卫」——`tests/test_pdk_chat_session_token_streaming.cpp:236-260`
      已有取消用例（用 stub `ITurnProvider` 且未断言 `stop_reason`）⇒ 改为「补齐 `TurnProviderAdapter`
      路径缺失的取消终态断言」。

### B5｜截断判定在工具轮不可达 + assistant `tool_calls` 悬挂
**位置**：改写稿 `:199-200`（AC-7）× `:252`（Impact 改动面）。

**根因**：`agent_harness.cpp:651` 的截断判定位于 `if (!wants_tools)` 分支内（`:634-659`）
⇒ **工具轮永远走不到**（`wants_tools` 由 `:589` 判定）⇒ 按现文实现，截断的工具轮**仍会执行工具**（`:705`）。
更严重：assistant 消息已在 `:632`（`assistant_msg.tool_calls = turn_calls`）push 进 `conversation`
⇒ 若在 `:651` 之后 break ⇒ 留下**无 `role:"tool"` 回填**的**悬挂 `tool_calls`**
（回填发生在 `:781-786`）⇒ transcript 协议断裂 ⇒ 与 AC-8「assistant 消息携带 `tool_calls` 且
`tool_call_id` 回填一致」**自相矛盾**。

**architect 裁决**：**截断判定前移到 `:632` 之前**（即 `harness.turn.decision` 之前），语义定义：
「截断轮：工具**不执行**、assistant 消息**不带** `tool_calls`、本轮终止、`stop_reason="length"`」，
且**流式与非流式两条路径一起覆盖**（否则两条路径行为分裂）。

**闭合判据**：
- [ ] AC-7 改为「截断判定前移；`finish_reason=="length"` 且含部分 `tool_calls` 时：工具执行 = 0、
      `stop_reason=="length"`、**conversation 与导出 messages 中无悬挂 `tool_calls`**；流式/非流式各一例」；
- [ ] Impact 的 harness 改动项包含「截断前移 + 截断轮 transcript 语义」。

---

## 四、architect 裁决：D1 / D2

### D1（价值口径）= **最小版，维持**（诚实边界须按 B3 补全）

| 选项 | 结论 | 理由 |
|---|---|---|
| (a) 最小版（文本增量 + 能力位 + 降级 + 接线），参数进度事件移出 | ✅ **采纳** | 仓内**无**任何 tool-call 流式事件的消费方（AgentForge 未给字段级需求）⇒ 为假想消费者扩 L3 契约 + 新总线主题 = 投机性通用化；且会把 4–6 天的补齐单膨胀成跨仓协议设计单 |
| (b) 完整版（同时交付参数进度事件） | ❌ | 同上；且需改 `ITurnProvider`（发布面）+ 登记 ADR-0068 附录 A |
| (c) 推翻 D1、整体回退 | ❌ | 仓内登记的 Sprint 28 前置是**文本增量**（`coding-agent-harness-token-streaming.md:27-28,74`）⇒ D1 不挡死已登记前置 |

**代价与诚实边界（必须写进 Capabilities）**：纯工具轮在参数生成期间**仍无任何可见增量**
⇒ 本 change 解掉的是「可取消 + 混合轮文本前言可见 + 为后续单铺好 L1 解析」，**不是**「参数生成期可见进度」。
后续单 `coding-agent-toolcall-delta-progress` 的**触发条件**：AgentForge 给出字段级消费需求
（事件名 / payload / 与 `harness.turn.decision` 的时序）⇒ 届时须扩 L3 契约 + 登记 ADR-0068 附录 A。

### D2（协议面形态）= **a1，形态照抄仓内既有裁决**

**仓内同型先例（本仓已有先例，不是新发明）**：`include/agenticdsl/contract/itool_registry_streaming.h`
—— 头注释明写「**作者 2026-12-11 裁决 Q2① = 新增独立可选接口**（既有 `IToolRegistry` 的 vtable **一个槽位都不动**）」，
理由是「追加虚方法会改 vtable 布局 ⇒ 旧实现对象被调用新方法 ⇒ 越界 / 错误分派」；
且「**本头不进 `PDK_CONTRACT_DEPS`**」（清单保持 17 头 ⇒ 旧插件零影响），
「使用方式：调用方用 `dynamic_cast` 探测（探测失败 ⇒ 走既有路径 ⇒ 自然降级）」，
并提供探测 helper `as_streaming_registry()`（`:54-57`）。

| 选项 | 结论 | 理由 |
|---|---|---|
| (a1) L1 独立可选接口 + `dynamic_cast` 探测 | ✅ **采纳（默认）** | 沿用 2026-12-11 作者裁决的同型形态；`IGenerationStream::next()` 与 `ITurnProvider` 签名**均不变** ⇒ 12+ 处叶实现者零改动；新 SPI **不进** `scripts/sync-pdk.sh` 清单 ⇒ 不碰发布面 ABI |
| (a2) 改 `IGenerationStream::next()` 签名 | ❌（留作 architect 分支） | `llm_types.h` ∈ `PDK_HEADER_DEPS`（`sync-pdk.sh:67`）⇒ 发布面源码不兼容 ⇒ minor bump + 三仓同步 + 下游迁移，收益不抵成本 |
| (a3) 给 `ITurnProvider` 加虚函数 | ❌（留作 architect 分支） | `illm_turn.h` ∈ `PDK_CONTRACT_DEPS`（`sync-pdk.sh:112`）⇒ 三仓清单已把「`ITurnProvider` 加虚方法」列为 breaking |
| (b) 复用 `ToolUse` 能力位 | ❌ | mock 宣告 `ToolUse`（`mock_provider.cpp:193`）但流式口不产 tool_calls（`:158-181`）⇒ 会把「能原生调工具」误当「能在流里带 tool_calls」 |

**a1 的三条硬约束（必须写进改写稿）**：
1. **SPI 定位**：`IToolCallChunkStream` 是 **L1 私有 SPI**（`src/common/llm/`），**不进** `sync-pdk.sh` 清单；
   L3 唯一公开出口仍是 `ITurnProvider::generate_stream` 的 `out.tool_calls`
   （`illm_turn.h:93-95` 的既有契约文字已承诺，**零契约改动**即可承载）。
2. **转发义务**：3 个流包装装饰器必须实现并转发（见 B1）⇒ **这是 a1 与先例的差异点**，不是可选项。
3. **禁止演化为第二套公开协议**：一旦出现第二个生产者或下游消费者需要该 SPI ⇒ 必须走正式契约评审 +
   ADR + minor bump，**禁止**直接往 SPI 上加方法。

**能力位**：沿用 ADR-0091 §二.7.4「能力表为唯一触发源 / 装配期投影」范式
（`src/common/llm/llm_types.h:158-175`）新增 `ModelCapability::ToolUseStreaming` +
`native_tool_streaming_capability()`。**两条补充约束**（critic SHOULD_FIX）：
- 能力位在 `TurnProviderAdapter` **构造期**读取并缓存（避免每轮调 `available_models()` ——
  `SerializingDecorator::available_models()` 每轮抢锁，`serializing_decorator.cpp:84-89`）；
- **显式登记 ADR-0091 已有的 per-model 粒度残留**：路由候选按 `ToolUse` 筛
  （`routing_provider.cpp:171-178`），物理模型未必支持流式工具调用
  （ADR-0091:69 已记为 refinement）⇒ 「能力位 true ⇒ 走流式」在路由场景**不成立**
  ⇒ 第二道保险不可省。
- **降级轴向**：ADR-0091 §二.4 禁的是「原生协议 vs 自由文本」轴（`adr-0091:176`）；
  本 change 的降级在「流式 vs 非流式」轴 ⇒ 改写稿须写清，否则复核会读成违反「唯一触发源」。

### ADR 触发条件（本轮**不**新开 ADR）
本次形态**沿用** 2026-12-11 作者裁决 Q2① 的既有形态，仅在「探测对象从工具对象换成流对象」这一维度
追加转发义务 + 请求前判定 ⇒ **不构成新的架构取舍**，本轮以本报告为裁决载体。
**触发 ADR 的条件**（任一命中即须补 ADR / ADR-0091 amendment）：
(a) 实现阶段需要改 `IGenerationStream::next()` 或 `ITurnProvider` 签名；
(b) 出现第二个 tool_call 片段生产者，或下游消费者要求直接消费该 SPI；
(c) 能力位从「模型级能力表」升级为「运行期可切换」。

---

## 五、SHOULD_FIX / NITS（随改稿一并处理）

**SHOULD_FIX（7）**
1. **发布义务不完整**：`llm_types.h` 是 `PDK_HEADER_DEPS` 的**逐字复制**文件（`sync-pdk.sh:67`）
   ⇒ 改它触发 J3 内容漂移守卫（`tools/check_pdk_closure.py:43-46,286-289`）
   ⇒ **默认路径同样要** `sync-pdk.sh` 同步 + 独立仓 standalone 构建 + `verify_sdk_package.sh --surface/--consume`
   （改写稿只给 a2/a3 写了这些义务）。
2. **新 L1 头的发布面归属**：根 `CMakeLists.txt:397-399` 的 `install(DIRECTORY src/common/ ... PATTERN "*.h")`
   ⇒ 新头**会被装进 SDK 安装面**；是否进独立仓（`PDK_HEADER_DEPS` 是定长清单）改写稿未定义 ⇒ 写清两个发布面的归属。
3. **AC-10 事件序列混用两套命名**：`tool.before_call` / `tool.after_call` 是**扩展事件**
   （`agent_harness.cpp:691,746` 的 `dispatch_extension_event` ⇒ `docs/specs/extension-events.md`），
   **不在** ADR-0068 附录 A 的**总线主题**注册表里（总线侧对应 `tool.execution.start/end`，
   `docs/adr/adr-0068-event-emission-contract.md:212-213`）⇒ 守卫须分两栏写，否则假红 / 假绿。
4. **降级轴向未说明**（见 D2 的能力位段）。
5. **per-model 粒度残留未登记**（见 D2 的能力位段）。
6. **后续单无登记载体**：`.rddf/improvements/` 下无 `coding-agent-toolcall-delta-progress`、
   `.rddf/improvement-suggestions.md` 无该行 ⇒ 「已登记」目前无凭据
   ⇒ 落一份 backlog 文件，或把措辞改为「待登记」。
7. **估时重估**：4–6 天未含 B1 的 3 个装饰器转发 + harness 取消终态 + 截断前移 + 发布面 sync ⇒ **6–8 天**。

**NITS（4）**
1. metis 处置行「usage-only 尾块」声称落进 AC-4/5/6/11，实际无任一 AC 覆盖（`:139` 只说「不下发 `include_usage`」）
   ⇒ 对齐处置与 AC 集。
2. metis 原始输出无独立载体（本次由本报告 + 提案头部「metis 结论」段共同承载；后续复审后
   `.rddf/reviews/coding-agent-toolcall-streaming.md` 即为常设载体）。
3. `RoutingProvider` 行的「能力表 `ToolUse`」列取值来自 inner
   （`routing_provider.cpp:258-273` 只追加 capabilities 留空的虚拟条目）⇒ 表头注明。
4. SSE 形态矩阵漏 `type:"function"` 字段与「`name` 出现在非首片」的宽容度；AC-4 ④ 只覆盖「id/name 仅首片」一种形态。

**另需补的协议完整性失败路径**（oracle 指出、critic 归入 SHOULD_FIX；缺它则「禁止静默丢失」无守卫）：
`finish_reason=="tool_calls"` 但聚合为空 / 缺 `name` 或 `id` / `arguments` 非法 JSON /
缺 `index` 且 `id` 与当前槽位冲突 / `cloud_adapter.cpp:809-812` 的 `!is_available()` 空流
（现状 `next()` 返回空串 ⇒ `ok=true` + 空 `tool_calls`）⇒ 一律 `ok=false`
（对齐 ADR-0091 §二.4「不得静默降级」）。

---

## 六、复审清单（**只验 B1–B5 闭合**，不重审全文）

复审轮 prompt 须包含：① 本报告 §三 的 5 条闭合判据逐条勾选；② 改写稿新 diff；
③ `## review_profile`（继承第 1 轮：`plan`）。
**禁止**：重审上一轮未提的部分；禁止开放式「找逃逸 / 变异测试」类指令。

**复审须验的机判项（可实跑）**：
- `python3 tools/gen-improvement-index.py --check` · `python3 tools/check_improvement_ledger.py` ·
  `python3 tools/check_rddf_status.py`（改稿后全绿）；
- 改 `llm_types.h` 后 `python3 tools/check_pdk_closure.py` ⇒ 应报 `llm_types.h` 内容漂移（**预期红**，
  须同步独立仓后转绿 —— 这是发布义务的证据，不是缺陷）；
- 装饰器链探测：`dynamic_cast<IToolCallChunkStream*>` 在**过真实 `CostTrackingDecorator` 链后**不再为 nullptr；
- 双请求守卫：带 tools 的流式 turn ⇒ HttpMockServer 收到**一次**请求；
- 纯工具轮：`harness.token.delta` 计数 = 0（验证 AC-10 必须限定到混合轮）。

---

## 七、结论与下一步

**结论**：**有条件改稿后再立项**（不是退回 a2/a3，不推翻 D1，不新开 ADR）。
改写稿的**方向正确**，但存在 1 条使目标场景在生产链失败的 BLOCKER（B1）+ 4 条实现路径/可机判性缺陷
（B2–B5）⇒ 按现文不可立项。

**下一步（顺序）**：
1. planner 按本报告 §三（5 条 BLOCKER）+ §五（SHOULD_FIX 7 + NITS 4 + 协议完整性失败路径）改写
   `.rddf/improvements/coding-agent-toolcall-streaming.md`；
2. 改稿后提交**复审 1 轮**（oracle 验 B1–B5 闭合 → critic 验契约/发布面一致性）；
3. 复审通过 ⇒ 进 `rdd-builder` P0（立项，产出 `proposal.md` / `design.md` / `tasks.md`）。

**未决（需用户/作者）**：见主会话回复；其中「向 AgentForge 同步口径（纯工具轮无可见增量）」
不阻塞改稿，但**阻塞**后续单 `coding-agent-toolcall-delta-progress` 的立项。

---

## 八、第 2 轮复审（oracle → critic；只验 B1–B5 闭合）

> **档位**：`plan`（继承第 1 轮）。
> **审查对象**：第 1 次修订后的 `.rddf/improvements/coding-agent-toolcall-streaming.md`。

### 8.1 oracle（2 轮 · 判定 REJECT）

- **B1 / B3 / B4 / B5：闭合**（逐条核了 WS1.3 转发三件套、AC-11 混合轮限定 + 纯工具轮样例、AC-12 取消终态断言、AC-8 截断前移 + 无悬挂 tool_calls）。
- **B2：未闭合**。第 1 轮后按「方案 A」把「真断链 ⇒ 0 流式请求」归属到请求前能力位（AC-2），但**兜底路径的可实施性矛盾仍在**：
  - 片段 SPI 挂在**流对象**上 ⇒ 运行时探测必然发生在取流之后，而取流即发 POST
    (`cloud_adapter.cpp:236,330,822-828`) ⇒ 真断链回落时必有 1 次 `"stream":true` 请求 +
    `TrackingStream` 析构的 `max_tokens` 兜底扣费（`cost_tracking_decorator.cpp:73-82`）；
  - AC-3 守卫② 仍写「`"stream":true` 请求数 = 0」⇒ 按现文不可实施（或逼出无 HTTP 桩流的空断言假绿）；
  - 且 WS1.3 补齐转发后真实链不再断链 ⇒ 无法触发守卫② 所需前置状态。
- **建议**：方案 A（对齐双层语义，推荐）—— 「零流式请求」只归 AC-2；真断链兜底路径单列规格，
  断言「不静默丢 tool_calls」并如实登记 1 次流式请求 + 兜底扣费的残余代价；
  方案 B（坚持 0 流式请求）—— 须补 lazy-start 机制（归入后续单，已列入「明确不做」）。
- 低影响顺带项：WS4.2 取消检查点宜落在 `:541` `!resp.ok` 分支内（`:519` 之后），避免漏计 `out.turns`。

### 8.2 critic（2 轮 · 判定 REJECT · `mergeable: no` · `scope_exceeded: false`）

- **B1/B3/B4/B5：未回归，闭合维持**。
- **B2：仍未闭合** —— 根因比 oracle 的时序矛盾更深：
  - **(a) 探测对象与夹具注入位置错配**：生产链最外层流恒为 `CostTrackingDecorator::TrackingStream`
    （`engine.cpp:255` 链序；Tracing 无 override；Routing/Serializing 透传），WS1.3 强制它实现 SPI
    ⇒ 最外层 `dynamic_cast` 必成功 ⇒ **WS1.4 第 3 步在生产链永不触发**；AC-3 守卫② 的注入点在
    `CostTrackingDecorator` 内侧 ⇒ 最外层仍是 `TrackingStream` ⇒ **夹具制造不出被断言的状态**。
  - **(b) 守卫② 两分支互斥**：「回落结果与 `generate()` 一致」**或**「显式 `ok=false`」又与
    无条件「`tool_calls` 非空」合取 ⇒ 两种读法下守卫都红。
  - 修订方向（作者决定）：路径 i = 保留回落语义（注入点移到外侧，或给 SPI 补链内能力查询 ——
    同型先例 `itool_registry_streaming.h:46-47` 即 `dynamic_cast` + `supports_llm_streaming()` 双件）；
    路径 ii = 放弃回落语义，断链统一 `ok=false`（挂 AC-7）。两条路径都须同步改 WS1.4 第 3 步 /
    WS1.6 / Impact 风险行 / AC-3 守卫② / 「明确不做」残余代价段。
- **SHOULD_FIX（2 轮）**：B2 表两行状态冲突且 B1 行指针 WS1.5→WS1.4 · AC-2 夹具与 WS1.2 不自洽（需能力表剥离装饰器）· WS4.3 截断锚点二义（`:632` vs `:590`）· AC-14 缺流式路径非空断言 · 「第二道保险不可省 / 双保险兜住」表述与 WS1.3 后果不自洽 · 发布面归属两处（3 个装饰器头在 SDK 安装面内；与 `llm_types.h` 发布语义不同）· `examples/pdk_chat_demo/main.cpp:1176` 的 `-Wswitch` 新枚举分支。
- **NITS（2 轮）**：lazy-start 后续单须把 REQ-IPD-002 的 `max_tokens` 兜底回归纳入 · AC-3 守卫① 显式限「混合轮」。

### 8.3 第 2 次修订的处置（B2 三次修订过程留痕）

| 修订 | 问题 | 处置 |
|---|---|---|
| 第 1 次（第 1 轮后） | 探测点位置错 ⇒ 双 HTTP 请求 + 双计费；「真断链 ⇒ 0 流式请求」不可实施 | 按 oracle 方案 A 把「零流式请求」归属请求前能力位（AC-2） |
| 第 2 次（第 2 轮后） | `dynamic_cast` 单件只判最外层静态类型，测不出「链中间有人没转发」；夹具注入点在内侧，最外层仍是 `TrackingStream` | SPI 改**两件套** `next_chunk()` + `supports_tool_call_chunks() const`（照抄 `itool_registry_streaming.h:46-47`）+ 包装流**条件转发**（向下递归查询，内层非片段流 ⇒ false）；AC-3 守卫② 断言拆 a/b/c/d，删「或 `ok=false`」分支；「真断链 ⇒ 0 流式请求」移入「明确不做」并登记残余代价 |
| 第 3 次（第 3 轮前，即本轮） | 同第 2 次修订一并落地 | SPI 两件套 + 条件转发 + 守卫② 四小项 + 4 条 SHOULD_FIX + 3 条 NITS（截断锚点定死 `:626` 之前 / `:601-625` 门控之后；AC-2 夹具改能力表过滤装饰器；AC-14 补非空断言；发布面归属两栏改写；Impact 风险改「三道各管一面」；lazy-start 后续单纳入 REQ-IPD-002 回归） |

---

## 九、第 3 轮复审（critic · 只验 B2 闭合 + 本轮新 diff 是否引入新 BLOCKER）

> **档位**：`plan`（继承第 2 轮）。
> **评审预算**：第 3 轮经用户明确批准（improvement 级预算原为 1 轮，后续轮次均经批准追加）。

### 9.1 critic 判定

- **判定**：**APPROVE_WITH_CONDITIONS** · `mergeable: yes` · `scope_exceeded: false`
- **BLOCKERS：无** —— **B2 闭合**（按第 2 轮两个子项逐条判）：
  - **(a) 探测手段不足 ⇒ 闭合**：两件套定义 + 「只做 `dynamic_cast` 不够」理由已落于 `:153-164`；
    探测定义为 `dynamic_cast` **且** `supports_tool_call_chunks()==true`（WS1.4 第 3 步 `:177-180`）；
    「最外层一处即可覆盖断在任何一层」成立（中间层实现但查询 false ⇒ 上层递归得 false；
    中间层不实现 ⇒ 上层 `dynamic_cast` 得 null；最外层是错误/空流 ⇒ 直接失败）⇒ 非死代码。
  - **实现无需额外暴露 API**：`TrackingStream::inner_` 在同嵌套类内可直接读
    （`cost_tracking_decorator.h:95`）；`IGenerationStream` 多态 ⇒ `dynamic_cast` 合法。
  - **③ 与既有约束相容**：3 个装饰器头不在 `PDK_HEADER_DEPS` / `PDK_CONTRACT_DEPS`
    （`scripts/sync-pdk.sh:62-70,105-123`）；新头随 `src/common/` 进 SDK 安装面
    （`CMakeLists.txt:397-399`）；`IGenerationStream::next()` 未动；Tracing/Serializing/Routing 透传不断链。
  - **(b) 夹具制造不出状态 + 分支互斥 ⇒ 闭合**：注入点在内侧（AC-3 ② `:332-335`），最外层仍是
    `TrackingStream` 但 `supports_tool_call_chunks()` 递归得 false ⇒ 探测确实触发回落；
    断言 a/b/c/d 互不排斥；「或 `ok=false`」已删。
  - **c 项「不锁值、锁一致性」判为可机判且非空**：两个独立观测量（HttpMockServer 按 `"stream"` 分流的请求计数 +
    预算侧 `IBudgetController::record_llm_call` / `get_total_cost_usd()`，`budget_controller.h:38-39`）；
    两方向不一致均对应真实回归；且 `~TrackingStream` 丢流无条件扣 `max_tokens`
    （`cost_tracking_decorator.cpp:73-82`）⇒ 夹具路径上「stream:true=1 + 扣费存在」是确定态，非竞态。
  - **分工未偷换**：WS1.6 明确链内查询读不到「物理模型是否吐 `delta.tool_calls`」⇒ 后者交 AC-7；
    AC-3 自身的「断链不静默丢 tool_calls」仍由回落 + b 非空断言 + d 承担。
- **回归检查**：B1/B3/B4/B5 交叉引用未错位（B1 → WS1.3/WS1.4/AC-3①/AC-14；B5 → AC-8/WS4.3 `:626` 之前且排除 `:590`；AC-10/11/12 仍在位）。

### 9.2 critic SHOULD_FIX（2 条，非阻断，实现阶段落实）

1. **AC-3 c 的「`stream:true` = 0 ⇒ 不含扣费」腿与实现不符**（`:340-344`）：
   `~TrackingStream` 的 `max_tokens` 兜底扣费只取决于「流对象被丢弃且 `recorded_==false`」，
   与 POST 是否到达服务端无因果（`cost_tracking_decorator.cpp:73-82`）⇒ 建议改为
   「兜底扣费恒为 1 次 `max_tokens`（与请求数无关），`"stream":true` ≤ 1」或删「=0 ⇒ 不含」腿。
2. **`cost_usd` 观测量未钉死**（`:340`）：`IBudgetController` 只暴露 `record_llm_call` /
   `get_total_cost_usd()`，且 `cost_per_token_for()` 对含 `llama`/`gguf`/`local` 的模型名返回 0.0
   （`budget_controller.cpp:16-21`）；`TurnResponse.usage.cost_usd` 按设计恒 0
   （`turn_provider_adapter.cpp:91`）⇒ 须写明观测量与取值方式（记录式 `IBudgetController` 断言
   `record_llm_call` 的 token 值 == `max_tokens` 恰 1 次，或非零单价模型名 + 容差）。

### 9.3 critic NITS（1 条，非阻断）

- `:50`（metis 表 AI slop 行）仍写「单一 L1 私有 SPI + `dynamic_cast` 探测」，与 WS1.3/WS3 的两件套口径
  过时不一致 ⇒ 改为「`dynamic_cast` + 链内查询」。

### 9.4 审稿链结论

**B1–B5 全部闭合**；第 3 轮 critic **APPROVE_WITH_CONDITIONS**（`mergeable: yes`）⇒
按「只有 BLOCKER 触发返工与复审」规则，2 条 SHOULD_FIX + 1 条 NIT 记入本报告并在实现阶段落实，
**不触发新一轮评审**。可按当前稿进入 `rdd-builder` P0 立项。

**评审预算累计**：improvement 级 metis 1 轮（已用满）；oracle 2 轮（第 1 轮 REJECT / 第 2 轮 REJECT）；
critic 3 轮（第 1 轮 REJECT / 第 2 轮 REJECT / 第 3 轮 APPROVE_WITH_CONDITIONS，第 3 轮经用户批准追加）。
