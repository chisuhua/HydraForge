# 设计 — 扩展事件目录与门控面（Pi #53）

## D1. 为什么是**独立的扩展事件通道**，而不是复用 `IInteractionBus`

`IInteractionBus` 是**单向广播**（回调返回 `void`）⇒ 订阅方无法影响执行。
门控需要「订阅方返回一个决定」⇒ 通道形状不同。

**被否的替代方案 ①**：把 `IInteractionBus::subscribe` 的回调改成返回 `bool`。
❌ 破坏既有 40+ 主题的所有订阅方 + 异步 bus 的派发线程模型下「返回值回传」无处安放。

**被否的替代方案 ②**：扩展事件**桥接到 bus**（registry 内部订阅 bus，收到后再派发）。
❌ bus 是**异步**的（`InMemoryBus::emit` 入队 + 派发线程）⇒ 门控结果**无法回传给
发射点** ⇒ 门控语义不可实现；且测试变成时序依赖。

**采用**：**同步**的扩展事件通道，由**发射点**（harness / 宿主）在自己的控制流里
显式派发。代价：扩展主题与 bus 主题是两套命名（见 D3）。

## D2. 目录 = 单一真源，且**只列已接线的主题**

`extension_event_catalog()`（header-only inline）列 15 个主题，每个带
「类别 + 通知/门控 + 一句话说明」。

⚠️ **只列已接线的主题**是硬约束：若目录里出现「计划中」的主题 ⇒ 插件会订阅到一个
**永远沉默**的主题 ⇒ 假绿（这是扩展面最常见的假绿来源）。

代价：新增扩展点位必须**同时**改目录 + 加派发点；两处不同步 ⇒ 目录撒谎。
守卫：`tests/test_extension_registry.cpp` 的「目录唯一性 + 类别齐备」只锁结构；
「已接线」由 harness 接线测试（4 个点位断言）锁。

## D3. 扩展主题 vs bus 主题：两套命名，显式映射

| 扩展主题 | 对应的 bus 主题（ADR-0068 登记） | 派发点 |
|-----------|-------------------------------|--------|
| `session.start` / `session.end` | `harness.run.done` / `harness.run.error` | harness run 首尾 |
| `input.received` | `user.input` | harness run 入口 |
| `turn.start` / `turn.end` | `harness.turn.start` / `harness.turn.end` | harness turn 首尾 |
| `turn.decision` | `harness.turn.decision` | harness 决策点 |
| `message.assembled` | （无对应 bus 主题） | harness 请求组装后 |
| `tool.before_call` / `tool.after_call` | `tool.execution.start` / `tool.execution.end` | harness 工具批次前后 |
| `model.selected` / `model.response` | `llm.request` / `llm.response` | harness provider 调用前后 |
| `session.before_compact` / `compact.before` / `compact.after` | `context.compact.*` | 压缩路径（#54 段接线） |

**为什么允许两套命名**：扩展通道是**控制面**（同步、可拒绝、可改写），
bus 是**观测面**（异步、只读）。同一语义两种投递方式 ⇒ 名字必须能区分
「这是控制指令」还是「这是观测记录」。

**单点发射纪律**（ADR-0091 §二.2.4）未被违反：两个通道的**发射点都是同一处代码**
（harness / 宿主），不存在「两个生产者发同一主题」。

## D4. 门控被拒时的行为

| 门控点 | 被拒 ⇒ |
|--------|--------|
| `message.assembled` | 本次 run 以 `stop_reason=error` + `error_code=ExtensionDenied` 结束 |
| `turn.decision` | 同上 |
| `tool.before_call` | **该调用**不进执行回路；回填一条 `PermissionDenied` 错误结果（调用计数仍为 1 ⇒ 模型每个 `tool_call` 都有回填） |

`tool.before_call` 的「被拒调用仍占一个回填位」是**协议必需**
（`role:"tool"` 消息必须能回溯到请求它的 assistant 消息）。

## D5. 失败策略（缺省）

- 通知类 handler 抛异常 ⇒ **fail-open**：记 `event.warnings`，继续下一个 handler，
  agent 不中断；
- 门控类 handler 抛异常 ⇒ **fail-closed**：事件被拒（`cancel_reason` 记录异常）。

⇒ **门控扩展点不存在「插件抛异常就放行」的窗口**。per-subscription 的可配置失败策略
与五类组合语义（通知/变更/链式/门控/覆盖）是 **#54** 的增量。

## D6. `transform_context` 的落点与顺序

落点 = harness **组装完请求消息之后、调用 provider 之前**。

顺序：**先变换、后门控** ⇒ 门控看到的 `message_count` 是变换后的真实值
（否则门控会基于「变换前的条数」做判断）。

变换器抛异常 ⇒ **fail-open**（消息列表保持当前状态，不中断 agent）。

## D7. ABI 与归属

- canonical 声明落 **contract 头**（ADR-0069 §8.3）；
- registry 由**宿主**拥有，loader 只 dlsym + 转发（ADR-0069 §8.1）；
- 新增 contract 头 ⇒ `PDK_CONTRACT_DEPS` 16 → 17 + drift-guard 期望值同步；
- 插件卸载前宿主 MUST 清空订阅（handler 是插件 `.so` 内的可调用体）——
  demo 在 `guard.reset_engine()` 之前 `ext->clear()`（与 hook registry 同一纪律）。

## D8. 线程模型

订阅表加锁；handler 在**锁外**调用 ⇒ handler 可再订阅/退订（不自锁）。
代价：并行工具批次（ADR-0091 §二.3）里 handler **可能并发执行** ⇒ handler 实现
必须线程安全。

⚠️ **并发契约无 ADR 归属**（与 hook 面同一问题，已登记在 extension-surface 提案，
architect 待办）。本实现给出的是**可观测行为**（并发可能发生），不是契约。
