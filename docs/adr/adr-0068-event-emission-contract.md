# ADR-0068: 事件发射契约 (Event Emission Contract)

## 状态

✅ Approved (2026-08-03 — Wave 1 §1-§5 全部 ship + V2 EventBuilder 扩展覆盖 8 处 operation-result 事件. 7 个幻影主题全部真实发射, §5.11 grep 验收返回 0 行, EventBuilder 100% 覆盖生产代码 emit, `test_e2e_mock.cpp` 全面重写完成. 变更依据: `openspec/changes/archive/2026-08-03-adr-0068-event-emission-contract/` + `openspec/changes/archive/2026-08-03-promote-event-builder-fulltoolresult-support/`; **Appendix A v1.1 amendment (2026-08-13): 14 个 📡 主题注册完成, 状态更新为 ✅ registered**; **Appendix A v1.2 amendment (2026-08-26): 新增 5 个主题 (1 evaluation.result + 4 mutation.*) 用于 ADR-0083/ADR-0084 契约**; **Appendix A v1.2.1 修正 (2026-08-26, ADR-0084 V1 ship): mutation.* 4 行 payload schema 对齐 design D4 + `mutation.approved` 行修正为 `mutation.reverted` (design D6 终态事件集为 proposed/committed/reverted/denied, 无 approved)**; **Appendix A v1.2.2 amendment (2026-08-27, ADR-0061-03 T17 ship): 新增 3 个 `skill.compilation.{started,succeeded,failed}` 主题 (emit-only 模式, 不触发 MutationGovernor)**; **Appendix A v1.3 amendment (2026-08-27, T19 GEPA Phase 2 ship): 新增 6 个 `gepa.*` 主题 (GEPALoop 编排层, owner=GEPALoop cognitive 模块, 全部为 emit 审计 + 反思/提交生命周期)**; **Appendix A v1.4 amendment (2026-08-28, T21 Prompt Evidence Gate ship): 新增 3 个主题 — `llm.dsl.parse_failed` + `llm.dsl.schema_validation_failed` (owner=PromptEvidenceGate) + `prompt.token_limit_exceeded` (owner=PromptAssembler), 3 主题全部为 emit 审计)**; **Appendix A v1.5 amendment (2026-08-28, T20 AFlow MCTS ship): 新增 4 个 `mcts.*` 主题 (MCTSWorkflowSearch 搜索编排层, owner=MCTSWorkflowSearch cognitive 模块, 全部为 emit 审计 + 搜索生命周期)**; **Appendix A v1.6 amendment (2026-08-28, T21 payload redact ship): 3 主题 payload 字段 hash-only (per ADR-0080 D10 PII 约束, G11 mutation.* hash 范式 — `llm.dsl.parse_failed` + `llm.dsl.schema_validation_failed` + `prompt.token_limit_exceeded`)**); **Appendix A v1.7 amendment (2026-08-29, capture-mode-and-distillation-writer-v1 active): 新增 1 主题 `event_log.capture_mode_downgrade` (owner=event_log, 用于 Online→Training 静默降级审计事件, payload `original_mode` + `detected_mode` + `reason`, 详见 capture-mode-and-distillation-writer-v1 spec.md Requirement "capture_mode_downgrade 审计事件")**; **Appendix A v2.1 amendment (2026-09-14, chat-session-pdk-lift Change 2): 新增 6 个主题 — `chat.turn.{start,end}` + `chat.{steering,followup}.enqueued` + `session.{resumed,disconnected}` (owner=ChatSession, PDK `hydraforge::pdk`)。其中 `chat.turn.*` + `session.*` 为 slow-path (`meta.persist=true`), `chat.*.enqueued` 为 fast-path (仅 bus 内存分发, 见 §A5.6 分级)**); **Appendix A v2.2 amendment (2026-09-21, ADR-0088 D8 主题注册): 新增 2 个 evolution 主题 — `evolution.transition.denied` (owner=TransitionGuard, payload `from`+`to`+`reason`+`current_genome`+`last_harness_change`) + `evolution.readiness.denied` (owner=TransitionGuard, payload `failed_conditions`+`attribution_verdict`+`eval_quality`+`budget_state`)。本 amendment 仅注册主题 (docs-level 治理), **实际发射代码路径属 C4 harness-rsi-pilot 职责, 详见 `openspec/changes/2026-09-20-adr-0068-appendix-a-evolution-themes/` + ADR-0088 D8 段)**); **Appendix A v2.3 amendment (2026-09-22, genome-wiring-harness-rsi-gepa ship): 新增 2 个 `genome.*` 主题 — `genome.committed` (Gate 3 persist-before-apply fork 成功) + `genome.persist_failed` (Gate 3 fork 失败 → 零状态变更不变量), owner=HarnessRSI evolution 模块**; **Appendix A v2.4 amendment (2026-09-23, pdk-chat-demo-evolution-reference-example ship): 新增 4 个 `pdk_chat_demo_evolution` 主题 — `mutation_metric_rejected` (R9.2 prefix-rejection, P0'-1) + `turn_input_network_keyword_rejected` (R9.3 keyword-rejection, P0-6 defer Wave 4 sandbox) + `hidden_context_accepted_info` (R13.4 is_hidden=true accepted, P0+P2-3 MUST) + `hint_containment_rejected` (R9.1 parser-side regex, P0'-2), owner=pdk_chat_demo_evolution (L2 reference example demo) — 4 主题全部为 emit 审计 + R8/R9/R13 反作弊/反 RSI 治理**)

## 领域

L1 OS Services / 事件总线应用语义层 / 运行时生命周期事件治理

## 关联

- [ADR-0019 — IInteractionBus MVP](./adr-0019-iinteraction-bus-mvp.md) — 总线接口机制 (emit/subscribe/glob), 本 ADR 不重复管辖
- [ADR-0046 — 插件间通信协议](./adr-0046-plugin-communication-protocol.md) — 插件域事件 (`inference.*`/`temporal.*`) 命名与频率策略, 边界划分见 §决策 1
- [ADR-0023 — ToolResult 标准化](./adr-0023-tool-result-standard.md) — BusEvent payload 载荷标准 (P2-P4)
- [ADR-0037 — 因果排序](./adr-0037-causal-ordering.md) — CausalClock, 与本 ADR 正交
- [ADR-0002 — EventBus 有界队列](./adr-0002-eventbus-bounded-queue.md) — ❌ Not Implemented, 历史背景
- [`docs/architecture/layer-based-missing-capabilities-analysis.md`](../architecture/layer-based-missing-capabilities-analysis.md) §三 X1 — 决策源头 (2026-07-31 复核数据)
- [`docs/architecture/adr-implementation-status-gap-analysis.md`](../architecture/adr-implementation-status-gap-analysis.md) — ADR-0019 Partial 基线

## 背景

### 问题

事件总线**基础设施层是健康的**（BusEvent 信封 + InMemoryBus MPMC + subscribe() 通配符支持 + CausalClock 均已 ship），但**应用语义层无契约**，2026-07-31 全量复核确认三个实证缺口：

**缺口 1 — 发射端无治理，三种构造方言并存。** 生产代码 28 处 emit 调用点（`python3 tools/doc_metrics.py --emit`），同一信封三种惯用法：

| 发射点 | 构造方言 |
|--------|---------|
| `tool_coordinator.cpp` (5 处) | 手搓裸 JSON payload (caller/callee/thread_id/nesting_depth) |
| `node_executor.cpp` (4 处) | `ToolResult::success(args, meta)` 双参数 |
| `chat_session.cpp` (5 处) | `ToolResult{.ok=true, .meta={...}}` 聚合初始化 |

数据放 args 还是 meta 无约定；ADR-0019 的"payload 遵守 ToolResult P2-P4"一行约定无执行、无 lint。

**缺口 2 — 订阅期望与发射现实倒挂。** `examples/pdk_chat_demo/event_handler.cpp` 订阅 12 个主题，其中 **7 个在生产代码零 emit**：

| 幻影主题 | 唯一出现位置 |
|---------|-------------|
| `loop.turn.start` / `loop.turn.end` | `tests/test_e2e_mock.cpp:124,131,133` (mock 伪造) |
| `llm.request` / `llm.response` | `tests/test_e2e_mock.cpp:125,126` (mock 伪造) |
| `loop.decision` | `tests/test_e2e_mock.cpp:127,129,132` (mock 伪造) |
| `tool.execution.start` / `tool.execution.end` | `tests/test_e2e_mock.cpp:128,130` (mock 伪造) |
| `session.persisted` | 无任何 emit (连 mock 都没有) |

demo 渲染管线为永不发射的事件接线；测试伪造生产行为——测试与实现关系倒置。

**缺口 3 — 反向缺口。** 约 10 个主题有 emit 但无文档化订阅方：`tool.audit.{invoked,completed,denied}`、`compliance.log`、`cognitive.task.*`、`domain.task.*`、`dsl.call.*`、`execution.failed`。审计链路（ADR-0031 §决策 7 设计的 tool.audit.*）无注册消费者。

### 目标

1. 每个 canonical 主题有唯一 owner、强制发射点、payload schema——"自愿 emit"变为"契约 emit"。
2. 7 个幻影主题获得真实发射点，Wave 1 下游项（L4-3 流式渲染、streaming、compaction hook）有事件可消费。
3. 构造方言统一为一个 EventBuilder，payload 字段分工可 lint。
4. 测试断言真实发射，消除 mock 伪造反模式。

## 决策

### 1. 管辖边界（与 ADR-0019 / ADR-0046 / ADR-0037 的划界）

| ADR | 管辖范围 | 本 ADR 关系 |
|-----|---------|------------|
| ADR-0019 | 总线**机制**（emit/subscribe（通配符支持）/CausalClock 接口与实现） | 不重复管辖；本 ADR 只定义"在何处必须调用 emit" |
| **ADR-0068** (本) | **运行时生命周期事件**：`harness.*` / `llm.*` / `tool.execution.*` / `session.*` / `context.compact.*` / `user.input` / `app.*`（L0/L1 运行时 → L4 应用） | — |
| ADR-0046 | **插件域事件**：`inference.*` / `temporal.*` / 未来插件自定义域（L2 插件 ↔ L2 插件 / L4） | 其命名约定 (`<module>.<verb>` dot 分隔) 与频率策略 (严禁高频指标推送) 被本 ADR **引用沿用**，不重新定义 |
| ADR-0037 | 因果排序 (causal_time 填充) | 正交，本 ADR 不涉及 |

> **注（2026-11-29 补齐，无决策变更）**：`loop.*` 已于 ADR-0090 **整族退役**（其中 `loop.decision` 改派登记为 `harness.turn.decision`），域列表以 `harness.*` **取代**之（不与 `loop.*` 并列列示，§决策 5「7 个 domain」的计数不变）。

**边界条款**：ADR-0046 下次修订时应在其 Event Layer 节添加反向指针："运行时生命周期主题以 ADR-0068 为准"。两份 ADR 禁止各自维护对方域内的主题规范（单一事实源原则，docs/GOVERNANCE.md §一.5）。

### 2. Canonical Topic Registry（核心交付物）

建立受维护的主题注册表（附录 A），每个主题声明四元组：

- **Owner 模块**：唯一负责 emit 的模块（其他模块 emit 同主题视为契约违反）；
- **强制发射点**：生命周期阶段 + 代码位置（文件/函数级）；
- **Payload schema**：字段表，沿用 ADR-0023 ToolResult P2-P4（`error_code` enum / `trace_id` / `meta`）；
- **兼容政策**：additive-only（见 §决策 5）。

首批收录：12 个已订阅主题 + 10 个已发射主题 + 7 个幻影主题（v1 初始去重后 22 个；截至 Appendix A v2.1 共 N 个，可用 `grep -c "^| `" docs/adr/adr-0068-event-emission-contract.md` 复现）。Registry 的维护方式：作为本 ADR 附录 A 的表格，**新增/修改主题必须 PR 修订本附录**（轻量仪式，Phase 6 plan+commit 模式下为 commit 内同步更新）。

### 3. 幻影主题强制发射点指定

| 主题 | Owner | 强制发射点 | 实施说明 |
|------|-------|-----------|---------|
| `llm.request` | L1 LLM Decorator 链 | `ILLMProvider::generate()` 调用前 | 新增 `TracingDecorator`（或复用现有链）：天然拦截点，零新管道；`ComplianceDecorator` emit `compliance.log` 已验证此模式可行 |
| `llm.response` | L1 LLM Decorator 链 | `generate()` 返回后（含 error 路径） | 同上；payload 含 `tokens`/`duration_ms`/`error_code` |
| `harness.turn.start` / `harness.turn.end` | **harness (L4 内部结构)** | 每次 provider 响应开始/结束 | **修订 by ADR-0090**：原 `loop.turn.start/end`（loop_agent 发射）退役；turn 事件由 harness 单点发射 |
| `harness.turn.decision` | harness (L4 内部结构) | 每次决策点（tool_call / respond / give_up） | **修订 by ADR-0090**：原 `loop.decision` 迁至 harness；payload 含 `decision` + 关联 `tool`（主题名按 §决策 5 `<domain>.<entity>.<verb>` 三段式；原登记的 `harness.decision` 为两段式笔误，2026-11-29 更正，无决策变更） |
| `tool.execution.start` / `tool.execution.end` | L1 ToolCoordinator | `call_tool` 线性流首尾（与 `tool.audit.*` 同源点） | 现有 audit emit 同源位置补齐，成本极低 |
| `session.persisted` | session_agent (L2) / ChatSession | 持久化写盘成功后 | 与已有 `session.persist_request` 配对成闭环 |

### 4. EventBuilder 与 payload 方言统一

新增 `include/agenticdsl/contract/event_builder.h`（header-only, L1 契约层）：

```cpp
// 统一三种方言为一个 builder; args/meta 分工明确化:
//   args → 结构化业务字段 (schema 声明的必填字段)
//   meta → 附加上下文 (trace_id, session_id, debug 信息)
BusEvent ev = EventBuilder("tool.execution.start")
    .args({{"tool", name}, {"layer", layer}})
    .meta({{"trace_id", tid}})
    .build();   // timestamp 自动填充 steady_clock::now()
```

- 28 处现有 emit 在 Wave 1 期间迁移到 EventBuilder（允许分批，迁移完成为本 ADR 转 Approved 的条件之一）；
- 新增 emit 一律使用 EventBuilder（code review 检查项 + clang-tidy 候选规则）。

> ✅ **2026-12-10 偏差已消除（不改本决策）**：本决策规定 `session_id ∈ meta`。
> 此前 agent 回路（`tool_call_executor.h` —— `start`/`.end` 走 `detail::emit_tool_event`，
> `.update` 走**独立发射点**）把 `session_id` 放进了 `args` ⇒ 与本决策不一致
> （登记为「归一前的已知偏差」）。
> **2026-12-10 归一完成**（change `2026-12-10-tool-event-payload-unification`，工作项 ①）：
> 三个事件的 `session_id` **唯一位置 = `meta`**，缺省语义统一为「**空则省略键**」。
> 归一由 `.rddf/improvements/tool-execution-event-contract-unification.md` 工作项 ① 承担
> （工作项 ② / ③ 未开始）。
> 守卫：`scripts/check-tool-event-payload.sh` + `tests/test_tool_event_payload_shape.cpp`。

### 5. 兼容政策

- **Additive-only**：新主题随时可加（需登记附录 A）；已有主题 payload **只增字段不改语义**；
- **破坏性变更**：需新主题名 + 双发过渡期（旧主题标记 `deprecated` 至少 1 个 Sprint，订阅方迁移后删除）；
- **豁免（2026-11-28，ADR-0090 签批）**：`loop.turn.*` / `loop.decision` / `loop.done` / `loop.error` 迁到 harness 时**豁免双发过渡**——理由：turn/run 事件整体搬迁，双发本身即「两套 turn 事件源」（同一 session 出现两份 `turn=1`），与单点发射纪律直接冲突；旧主题不是「订阅方待迁移」而是「发射方消失」。订阅方（`examples/pdk_chat_demo/event_handler.cpp` + 5 个事件断言用例）与退役同批更新。
- **主题命名**：沿用 ADR-0046 约定 `<domain>.<entity>.<verb>`（dot 分隔，snake_case），运行时域限定为 §决策 1 列出的 7 个 domain。

### 6. 测试契约（消除缺口 2 的倒置）

- 每个 canonical 主题必须配一个**断言真实发射**的测试：触发对应生命周期路径，断言 bus 收到该主题且 payload 含 schema 必填字段；
- `test_e2e_mock.cpp` 伪造事件模式标记为**反模式**：Wave 1 期间将其替换为真实管线测试（loop_agent 真实执行 + 断言 7 个原幻影主题）— **已在 main `5c5037c` 完成**（Sprint 19/20 fix-loop-agent-bypass）；
- 新增主题无发射测试 = 契约违反，drift 审计候选检测项（`docs_drift_audit.py` 后续 Scenario 扩展）。

### 7. EventBuilder Operation-Result 扩展 (V2, 2026-08-03)

Wave 1 ship 阶段因 `EventBuilder` API 限制 (`build()` 强制 `payload.ok = true`, 无 `error_code`/`latency_ms`/`trace_id`/`metadata` setters), 8 处 operation-result 事件 (`tool.completed` / `execution.failed` / `cognitive.task.completed` / `domain.task.{completed,failed}` x3 / `tool.audit.denied` x2) 保留 raw `BusEvent{}` 构造, 虽不影响测试但 §5.11 grep 验收不满足。

**V2 扩展** (OpenSpec change `promote-event-builder-fulltoolresult-support`):
- 新增构造器 `EventBuilder(std::string topic, ToolResult payload)` — 接管完整 7 字段 (ok/data/meta/error_code/latency_ms/trace_id/metadata), 兼容 8 处 migration
- 新增 5 个 setters: `.ok(bool)` / `.error_code(ErrorCode)` / `.latency_ms(uint64_t)` / `.trace_id(std::string)` / `.metadata(json)`
- 8 处 raw `BusEvent{}` 全部迁移到 EventBuilder

**变量决策**: EventBuilder V2 通过 full-payload 构造函数承载完整 `ToolResult` (含 `ok=false` + 可选字段), subscriber 依赖 `payload.ok` 字段判定业务成败语义保持完整。

## 后果

### 正面

- Wave 1 下游项（L4-3 流式渲染、streaming、compaction hook、steering）获得可依赖的事件契约；
- 审计链路（tool.audit.*）与事件目录注册后可被 TUI/OTel exporter (ADR-0063) 消费；
- EventBuilder 消除方言，payload 可 lint 可校验；
- 测试从"伪造事件"转为"验证契约"，测试可信度提升。

### 负面 / 成本

- 附录 A Registry 需要维护纪律（靠 Sprint 收官 Last-Verified 检查 + code review 约束）；
- 28 处 emit 迁移有机械工作量（估 0.5 天，含在 Wave 1 X1 的 1 Sprint 估时内）；
- loop_agent 增加发射职责，与 L4-1 修复耦合排期。

### 转 ✅ Approved 条件

1. 7 个幻影主题全部有真实发射 + 发射测试通过 — **✅ 满足** (Wave 1 §2-§4 ship 5 个 + `fix-loop-agent-bypass` ship 3 个 `loop.*` = 7/7)
2. 附录 A Registry v1 初始 22 个主题（截至 v2.0 共 N 个，含后续 amendment 增量）登记完成 — **✅ 满足** (附录 A v1 22 个主题全部登记；后续 amendment 已通过本 ADR 头部状态行追踪)
3. EventBuilder 落地且 ≥80% 现有 emit 完成迁移 — **✅ 满足** (V2 扩展后 100% 迁移, §5.11 grep 0 行)
4. `test_e2e_mock.cpp` 伪造事件全部移除 — **✅ 满足** (Sprint 19/20 `fix-loop-agent-bypass` ship 全面重写)

## 替代方案

| 方案 | 排除理由 |
|------|---------|
| 扩 ADR-0019 吸收主题目录 | 0019 是接口机制 ADR 且已 Partial，混入主题目录会变 god-ADR；其 Partial 收尾 (subscribe_topic vs subscribe_glob 关系) 是独立事项不应捆绑 |
| 并入 ADR-0046 | 0046 定位插件↔插件通信且自身 Proposed/~35% 实施率；`loop.turn.*` 等运行时事件不属插件间通信 |
| 不立 ADR，仅靠 code review 约束 | 已被实证失败——ADR-0019 的 payload 约定单行文本 2 个月无执行，无 Registry 则无 lint 依据 |

## 交叉引用

- [ADR-0019](./adr-0019-iinteraction-bus-mvp.md) — 总线机制
- [ADR-0046](./adr-0046-plugin-communication-protocol.md) — 插件域事件 (边界条款见 §决策 1)
- [ADR-0023](./adr-0023-tool-result-standard.md) — payload P2-P4
- [ADR-0031](./adr-0031-execution-policy.md) §决策 7 — tool.audit.* 审计事件设计
- [ADR-0063](./adr-0063-opentelemetry-tracing.md) — OTel exporter (Registry 的未来消费者)
- [`docs/architecture/layer-based-missing-capabilities-analysis.md`](../architecture/layer-based-missing-capabilities-analysis.md) — X1/L1-1 缺口分析

---

## 附录 A：Canonical Topic Registry (v2.2, 2026-12-09)

> **发射前提（2026-12-11 补登）**：`tool.execution.*` 三个事件的发射**要求 `bus != nullptr`**（`emit_tool_execution_event` 里 `if (!bus) return;`）；DSL 路径若**未注入 coordinator**则直连注册表 ⇒ **零事件**。
> ⚠️ 这**不是**事件缺失或待补缺口 —— 已由 change `2026-12-11-dsl-no-event-path-decision`**裁决为设计决定（不补发射，非缺陷）**，理由见 ADR-0072 v1.1 amendment §D3 的「决策」段。

> 维护规则：新增/修改主题必须同步修订本表。状态列：✅ 已注册 / 👻 幻影 (零生产 emit) / 📡 已发射但无注册订阅方 (本 amendment 后已全部注册)。

| 主题 | Owner 模块 | 强制发射点 | Payload 必填字段 | 状态 |
|------|-----------|-----------|-----------------|------|
| `user.input` | ChatSession | 用户输入提交后 | `session_id`, `input` | ✅ |
| `conversation.user_message` | ChatSession | `chat()` 追加用户消息后（transcript 用） | `session_id`, `content` | ✅ (ADR-0079 D6 已有映射；2026-11-30 补发射方 + transcript 启用) |
| `conversation.assistant_message` | ChatSession | `chat()` 成功且响应文本非空白（transcript 用） | `session_id`, `content`, `steps`, `tokens` | ✅ (同上) |
| `app.shutdown` | main / 应用入口 | 退出流程开始 | — | ✅ |
| `harness.turn.start` | harness (L4 内部结构) | 每次 provider 响应开始 | `turn`, `step` | ✅ (ADR-0090 登记; 取代 `loop.turn.start`) |
| `harness.turn.end` | harness (L4 内部结构) | 每次 provider 响应结束 | `turn`, `decision`, `text`, `tool_results[]`（`{tool, ok, tool_call_id}`；2026-11-30 增后两者，Pi #4） | ✅ (ADR-0090; 取代 `loop.turn.end`) |
| `harness.turn.decision` | harness (L4 内部结构) | 决策点 | `decision`, `tool?` | ✅ (ADR-0090; 取代 `loop.decision`; 2026-11-29 更正为三段式主题名，无决策变更) |
| `harness.run.done` | harness (L4 内部结构) | run 完成 | `session_id`, `stop_reason` | ✅ (ADR-0090; 取代 `loop.done`) |
| `harness.run.error` | harness (L4 内部结构) | run 异常 | `error_code`, `message` | ✅ (ADR-0090; 取代 `loop.error`) |
| `harness.token.delta` | harness (L4 内部结构) | provider 流式增量（`ITurnProvider::generate_stream()` 的 `on_delta` 回调） | `turn`, `index`, `delta`（+ `session_id` 由 emit 注入） | ✅ (2026-12-16, `coding-agent-harness-token-streaming`；**仅支持流式的 provider 才发** ⇒ 非流式 provider 行为逐字不变) |
| `harness.tool_call.delta` | harness (L4 内部结构) | provider 流式 tool_call 片段（`ITurnProviderToolCallDelta` 回调；仅流式 provider + 请求带 tools 时） | `turn`, `index`, `arguments_delta`（`tool_call_id?` / `name?` 可选，空则省略键；+ `session_id` 由 emit 注入） | ✅ (2026-12-17, `coding-agent-toolcall-delta-progress`；**仅流式 provider + 带 tools 轮才发**；**不属**扩展事件目录；`arguments_delta` = 原始片段可空串 —— 消费方应忽略空 `arguments_delta`；只读进度 ≠ 决策，全部早于 `harness.turn.decision`；实际前置条件 = provider 实现可选接口 `ITurnProviderToolCallDelta`（`TurnProviderAdapter` 已实现），未实现 ⇒ 零事件) |
| `loop.turn.start` / `loop.turn.end` / `loop.decision` / `loop.done` / `loop.error` | loop_agent (L4) / ChatSession | — | — | ⛔ **退役 (ADR-0090, 豁免双发过渡)** |
| `llm.request` | L1 Decorator 链 | generate() 前 | `model`, `prompt_hash` | ✅ |
| `llm.response` | L1 Decorator 链 | generate() 后 | `tokens`, `duration_ms`, `error_code?` | ✅ |
| `llm.token` | stream_to_bus | 流式 token | `session_id`, `token`, `index` | ✅ (真实发射, stream_to_bus.cpp, 2026-08-01 v1.4 补登) |
| `llm.token.done` | stream_to_bus | 流式完成 | `total_tokens` | ✅ (真实发射, stream_to_bus.cpp, 2026-08-01 v1.4 补登) |
| `llm.token.error` | stream_to_bus | 流式错误 | `error_code`, `message` | ✅ (真实发射, stream_to_bus.cpp, 2026-08-01 v1.4 补登) |
| `tool.execution.start` | ToolCoordinator | call_tool 入口 | `tool`, `layer`, `tool_call_id?`（2026-12-03 增：provider 的 `ToolCall.id`，ADR-0091 §二.7.1 配对键；DSL / loop_agent 路径不提供 ⇒ **键缺席**；⚠️ 2026-12-09 补登 `session_id?`（✅ **2026-12-10 已归一**，工作项 ① / change `2026-12-10-tool-event-payload-unification`：**唯一位置 = `meta`**（回到 §决策 4 的字面口径），且**空则省略键**（键缺席 ≠ 空串）—— 此前 agent 回路放 `args`、Coordinator 放 `meta` 的「两位置」形态**已消除**））| ✅ |
| `tool.execution.end` | **harness**（ADR-0091 改派；原 ToolCoordinator） | 工具调用返回（含失败路径） | `tool`, `ok`, `duration_ms`, `error_code?`（⚠️ **2026-12-12**：入口取消路径取 `"Cancelled"`，见 change `2026-12-12-adr0072-post-hook-stream-impl`）, `tool_call_id?`, `session_id?`（✅ **2026-12-10 已归一**，工作项 ① / change `2026-12-10-tool-event-payload-unification`：**唯一位置 = `meta`**（回到 §决策 4 的字面口径），且**空则省略键**（键缺席 ≠ 空串）—— 此前 agent 回路放 `args`、Coordinator 放 `meta` 的「两位置」形态**已消除**）, `stream?`（⚠️ **2026-12-10 增登**：脱敏闸口的**流状态摘要** = `emitted`/`rejected`/`suppressed`/`ruleset`；**可选** —— 无闸口活动时**键缺席**（既有载荷不变）；与 `ok`/`error_code` **分开**表达，后者只描述工具结果） | ✅ (payload 增 `error_code` + 失败也发 end, per ADR-0091；2026-12-03 增 `tool_call_id` = 与 start 同值的配对键, per ADR-0091 §二.7.1 —— 并行下**跨调用发射顺序不再是契约**，配对按该键进行) |
| `tool.execution.update` | 执行侧（与 start/end **同源**：ToolCoordinator / `tool_call_executor.h` 的无后端回路） | 工具执行中产出增量（`ToolCallContext::stream_chunk` 被调用） | `tool`, `chunk`, `seq`, `tool_call_id?`（有则与同次 start/end 同值）, `session_id?`（✅ **2026-12-10 已归一**，工作项 ① / change `2026-12-10-tool-event-payload-unification`：**唯一位置 = `meta`**（回到 §决策 4 的字面口径），且**空则省略键**（键缺席 ≠ 空串）—— 此前 agent 回路放 `args`、Coordinator 放 `meta` 的「两位置」形态**已消除**） | ✅ (2026-12-09, change `2026-12-09-tool-execution-update-streaming`)。**投影决策**：**不加入** `SessionWriter::whitelisted_topics()` ⇒ 不进 session jsonl（会话存储不因增量增长）；订阅方 = TUI 增量渲染。✅ **2026-12-10 归一完成**：`session_id` 的**唯一位置 = `meta`**、缺省语义 = **空则省略键**
（change `2026-12-10-tool-event-payload-unification`，工作项 ①；守卫 `scripts/check-tool-event-payload.sh`）。⚠️ **覆盖边界**：事件仅在 `bus != nullptr` 时才发；DSL `tool_call` 需**同时**注入 coordinator；DSL `dsl_call` **不经 coordinator**（且其流式分支仅**回放**）⇒ 完整覆盖矩阵见 [ADR-0072 v1.1 amendment — D1 scope 收敛](./adr-0072-amendment-d1-scope.md) D3 |
| `session.persist_request` | ChatSession | 持久化请求发出 | `session_id` | ✅ |
| `session.persisted` | SessionManager | 写盘成功 | `session_id`, `node_id`, `branch_id`, `type`, `timestamp` | ✅ (v2 ship；`type` 由 ADR-0079 v1.3 §七追加 —— 订阅方据此区分 `compaction` / `usage` 等非消息 entry) |
| `budget.checked` | ChatSession / budget_agent | 预算检查后 | `remaining`, `exceeded` | ✅ |
| `context.compact.before` | ContextCompactor (L0) | on_compact_before() | `session_id`, `tokens_before` | ✅ `src/core/context_compactor.cpp:45-51` |
| `context.compact.after` | ContextCompactor (L0) | on_compact_after() | `session_id`, `tokens_before`, `tokens_after`, `compression_ratio` | ✅ `src/core/context_compactor.cpp:81-89` |
| `context.compact.success` | ChatSession（压缩 v2 路径） | 压缩 entry 落盘后 | `session_id`, `tokens_before`, `tokens_after`, `summary_length`, `first_kept_entry_id`, `reason` | ✅ ADR-0079 v1.3（`pdk/chat_session/src/chat_session.cpp`） |
| `context.compact.failed` | ChatSession（压缩 v2 路径） | 取消 / 无 provider / 摘要失败 / 无切点 | `session_id`, `reason`, `tokens_before`, `detail?` | ✅ ADR-0079 v1.3（同上） |
| `session.entry.unknown_type` | SessionManager（投影） | 投影遇到未知 entry type | `session_id`, `entry_id`, `type`, `timestamp` | ✅ ADR-0079 v1.3（本仓刻意偏离 Pi 的静默丢弃） |
| `tool.audit.invoked` | ToolCoordinator | 审批通过后 | `tool`, `args_keys` | ✅ `src/common/tools/tool_coordinator.cpp:307` |
| `tool.audit.completed` | ToolCoordinator | 工具返回后 | `tool`, `ok` | ✅ `src/common/tools/tool_coordinator.cpp:376` |
| `tool.audit.denied` | ToolCoordinator | 拒绝时 | `tool`, `reason` | ✅ `src/common/tools/tool_coordinator.cpp:240,265,290` |
| `tool.coordinator.cycle_detected` | ToolCoordinator | 循环检测 | `caller`, `callee` | ✅ `src/common/tools/tool_coordinator.cpp:127` |
| `policy.approval.requested` | ApprovalHandler | 审批请求 | `tool`, `preview` | ✅ `src/common/policy/approval_callbacks.cpp:57` |
| `compliance.log` | ComplianceDecorator | 合规记录点 | `kind`, `hash` | ✅ `src/common/llm/compliance_decorator.cpp:75,88,130,150` |
| `cognitive.task.started` | CognitiveWorker | 任务开始 | `task_id` | ✅ `src/modules/cognitive/cognitive_worker.cpp:170` |
| `cognitive.task.completed` | CognitiveWorker | 任务完成 | `task_id`, `ok` | ✅ `src/modules/cognitive/cognitive_worker.cpp:200` |
| `domain.task.started` | DomainWorkerPool | 任务派发 | `domain`, `tool` | ✅ `src/modules/cognitive/domain_worker_pool.cpp:198` |
| `domain.task.completed` | DomainWorkerPool | 任务完成 | `domain`, `ok` | ✅ `src/modules/cognitive/domain_worker_pool.cpp:264` |
| `domain.task.failed` | DomainWorkerPool | 任务失败 | `domain`, `error_code` | ✅ `src/modules/cognitive/domain_worker_pool.cpp:228,266` |
| `dsl.call.started` | NodeExecutor | DSL 节点进入 | `node_path`, `llm_tool_name` | ✅ `src/modules/executor/node_executor.cpp:133` |
| `dsl.call.completed` | NodeExecutor | DSL 节点退出 | `node_path`, `output_key` | ✅ `src/modules/executor/node_executor.cpp:159` |
| `execution.failed` | NodeExecutor | 执行失败 | `node_path`, `error_code` | ✅ `src/modules/executor/node_executor.cpp:412` |
| `agent.spawned` | PluginLoader / CognitiveWorker | LOADED→initialized 转换 | `agent_descriptor`, `timestamp`, `causal_time` | ✅ (ADR-0057 §决策 6, 2026-08-20) |
| `agent.heartbeat` | PluginLoader (per-plugin jthread) | active 期间默认 30s | `state`, `uptime_ms` | ✅ (ADR-0057 §决策 6) |
| `agent.terminated` | PluginLoader / CognitiveWorker | active→inactive 转换 | `reason`, `exit_code` | ✅ (ADR-0057 §决策 6) |
| `agent.error` | PluginLoader / CognitiveWorker | 任意状态转换失败 | `error_code`, `diagnostic` | ✅ (ADR-0057 §决策 6) |
| `evaluation.result` | CognitiveWorker / DomainWorkerPool | 任务评估完成后 | `evaluation_id`, `trace_id`, `reward` (RewardSignal), `confidence` | ✅ (ADR-0083 ship, 2026-08-26) |
| `mutation.proposed` | MutationGovernor | 变异通过全部门禁链 (白名单→L4→模式矩阵→审批→评估→回归) | `mutation_id`, `source_id`, `subject_ref`, `mutation_kind`, `proposed_change`, `parent_ref`, `evaluation_refs` | ✅ (ADR-0084 V1 ship, 2026-08-26) |
| `mutation.committed` | MutationGovernor | commit (evaluation_refs 非空校验通过) | `mutation_id`, `version_id`, `mutation_kind`, `evaluation_refs` | ✅ (ADR-0084 V1 ship, 2026-08-26) |
| `mutation.reverted` | MutationGovernor | revert() 调用 (audit-only, 不触发恢复) | `mutation_id`, `target_version`, `rollback_reason` | ✅ (ADR-0084 V1 ship, 2026-08-26) |
| `mutation.denied` | MutationGovernor | 任一门禁步骤失败 (终态事件) | `mutation_id`, `denial_reason`, `failed_step`, `subject_ref` | ✅ (ADR-0084 V1 ship, 2026-08-26) |
| `skill.compilation.started` | SkillCompiler | 编译请求受理 (frontmatter 解析后) | `skill_id`, `original_version`, `compiler_version` | ✅ (ADR-0061-03 T17 ship, 2026-08-27, emit-only) |
| `skill.compilation.succeeded` | SkillCompiler | 编译成功 (终态, 与 failed 互斥) | `skill_id`, `regression_verdict`, `ievaluator_score` | ✅ (ADR-0061-03 T17 ship, 2026-08-27, emit-only) |
| `skill.compilation.failed` | SkillCompiler | 编译失败 (终态, 与 succeeded 互斥) | `skill_id`, `reason` (quality_poor/regression_fail/budget_exceeded/infrastructure_error) | ✅ (ADR-0061-03 T17 ship, 2026-08-27, emit-only) |
| `gepa.reflection.started` | GEPALoop (cognitive) | 反思迭代开始 | `reflection_id`, `trajectory_ir_hash` | ✅ (T19 Phase 2, 2026-08-27) |
| `gepa.reflection.completed` | GEPALoop (cognitive) | 反思候选完成并通过回归门 | `reflection_id`, `regression_verdict` | ✅ (T19 Phase 2, 2026-08-27) |
| `gepa.reflection.failed` | GEPALoop (cognitive) | 反思/回归/编译失败 | `reflection_id`, `reason` | ✅ (T19 Phase 2, 2026-08-27) |
| `gepa.commit.proposed` | GEPALoop (cognitive) | 变异提议送治理门 | `reflection_id`, `candidate_skill` | ✅ (T19 Phase 2, 2026-08-27) |
| `gepa.commit.committed` | GEPALoop (cognitive) | MutationGovernor commit 成功 | `reflection_id`, `commit_id`, `evaluation_refs` | ✅ (T19 Phase 2, 2026-08-27) |
| `gepa.commit.denied` | GEPALoop (cognitive) | 提议/提交/评估门拒绝 | `reflection_id`, `reason` | ✅ (T19 Phase 2, 2026-08-27) |
| `llm.dsl.parse_failed` | PromptEvidenceGate | DSL 语法 (parse) 错误 — 重试一次后发射 | `prompt_hash`, `prompt_length`, `error_position`, `retry_count` | ✅ (T21 ship, 2026-08-28) |
| `llm.dsl.schema_validation_failed` | PromptEvidenceGate | DSL 语义 (schema) 错误 — 直接发射不重试 | `prompt_hash`, `prompt_length`, `violation`, `no_retry` | ✅ (T21 ship, 2026-08-28) |
| `prompt.token_limit_exceeded` | PromptAssembler | 两阶段注入超出 8k tokens 上限 | `prompt_hash`, `prompt_length`, `token_estimate`, `stage`, `actual_tokens` | ✅ (T21 ship, 2026-08-28) |
| `mcts.search.started` | MCTSWorkflowSearch (cognitive) | 搜索开始 | `search_id`, `task_id` | ✅ (T20 ship, 2026-08-28) |
| `mcts.search.iteration` | MCTSWorkflowSearch (cognitive) | 每次迭代模拟/反向传播后 | `search_id`, `iteration`, `reward`, `node_id` | ✅ (T20 ship, 2026-08-28) |
| `mcts.search.completed` | MCTSWorkflowSearch (cognitive) | 搜索成功 (终态, 与 failed 互斥) | `search_id`, `best_workflow`, `best_reward`, `iterations_used` | ✅ (T20 ship, 2026-08-28) |
| `mcts.search.failed` | MCTSWorkflowSearch (cognitive) | 任一失败路径 (终态, 与 completed 互斥) | `search_id`, `failure_reason` | ✅ (T20 ship, 2026-08-28) |
| `event_log.capture_mode_downgrade` | EventLog (CaptureMode 配置校验) | Online→Training 静默降级检测 + 路径不匹配检测 (V1: 仅启动校验) | `original_mode`, `detected_mode`, `reason` (`path_mismatch` / `agent_id_empty` / `missing_train_substring`) | ✅ (capture-mode-and-distillation-writer-v1 active, 2026-08-29, Appendix A v1.7) |
| `budget.evolution_cycle.started` | BudgetController (modules/budget) | 进化周期进入 (T3 evolution-budget-cap ship) | `cycle_id` | ✅ (T3, 2026-08-31, Appendix A v1.8) |
| `budget.evolution_cycle.ended` | BudgetController (modules/budget) | 进化周期退出 (success/fail) | `cycle_id`, `success` | ✅ (T3, 2026-08-31, Appendix A v1.8) |
| `mcts.budget_exceeded` | MCTSWorkflowSearch (cognitive) | 进化周期预算超限 break | `search_id`, `reason` | ✅ (T6 gepa-mcts-budget-integration, 2026-08-31, Appendix A v1.9) |
| `axis6.search.started` | MCTSWorkflowSearch (cognitive) | axis6 chain 评估开始 (T2 ship) | `chain`, `source_id` | ✅ (T2, 2026-08-31, Appendix A v2.0) |
| `axis6.commit.committed` | MCTSWorkflowSearch (cognitive) | chain 通过 governance approve (单主体归因) | `mutation_id`, `chain_size` | ✅ (T2, 2026-08-31, Appendix A v2.0) |
| `axis6.commit.reverted` | MCTSWorkflowSearch (cognitive) | chain governance deny (governance 层 emit mutation.denied) | `mutation_id`, `reason` | ✅ (T2, 2026-08-31, Appendix A v2.0) |
| `axis6.degraded` | MCTSWorkflowSearch (cognitive) | chain 空/None 或 max_chain_depth 超限 | `reason` (`empty_chain_or_all_none` / `chain_depth_exceeded`), `chain_size`, `requested_depth`, `max_depth` | ✅ (T2, 2026-08-31, Appendix A v2.0) |
| `chat.turn.start` | ChatSession (pdk/chat_session) | `chat()` 入口 (每轮开始) | `session_id`, `turn_count` | ✅ (chat-session-pdk-lift C2, 2026-09-14, Appendix A v2.1) |
| `chat.turn.end` | ChatSession (pdk/chat_session) | `chat()` 出口 (成功/失败均发射) | `session_id`, `turn_count`, `ok` | ✅ (chat-session-pdk-lift C2, 2026-09-14, Appendix A v2.1) |
| `chat.steering.enqueued` | ChatSession (pdk/chat_session) | steering queue 入队 (input thread, `'/'` 前缀) | `session_id`, `line_preview` | ✅ (chat-session-pdk-lift C2, 2026-09-14, Appendix A v2.1) |
| `chat.followup.enqueued` | ChatSession (pdk/chat_session) | follow-up queue 入队 (input thread) | `session_id`, `line_preview` | ✅ (chat-session-pdk-lift C2, 2026-09-14, Appendix A v2.1) |
| `chat.turn_loop.deprecated` | ChatSession (pdk/chat_session) | 有效 `enable_turn_loop == false` 的 `chat()` 每次调用 1 次（ADR-0095 D2 弃用信号） | `enable_turn_loop`, `hint`（+ `session_id` 由 emit 注入） | ✅ (2026-12-31, `loop-default-path-convergence` T1；不改 success / error_code / 路由；不复活 `loop.*` 主题) |
| `session.resumed` | ChatSession (pdk/chat_session) | ResumeToken 加载成功 (构造期) | `session_id`, `leaf_node_id`, `messages_count` | ✅ (chat-session-pdk-lift C2, 2026-09-14, Appendix A v2.1) |
| `session.disconnected` | ChatSession (pdk/chat_session) | `request_stop()` 成功传播到 in-flight source | `session_id`, `reason` | ✅ (chat-session-pdk-lift C2, 2026-09-14, Appendix A v2.1) |
| `evolution.transition.denied` | TransitionGuard (modules/evolution) | `can_transition()` 返回 false (per ADR-0088 D8) | `from`, `to`, `reason`, `current_genome` (`name`+`version`), `last_harness_change` (`name`+`version`) | ✅ (Appendix A v2.2, 2026-09-21, ADR-0088 D8 注册) |
| `evolution.readiness.denied` | TransitionGuard (modules/evolution) | `evaluate_readiness()` 返回 can_proceed=false (per ADR-0088 D8) | `failed_conditions`, `attribution_verdict`, `eval_quality`, `budget_state` | ✅ (Appendix A v2.2, 2026-09-21, ADR-0088 D8 注册) |
| `genome.committed` | HarnessRSI (evolution) | Gate 3 persist-before-apply fork 成功 (per genome-wiring-harness-rsi-gepa; GEPA 走 gepa.commit.committed 而非本主题) | `genome_name`, `version`, `parent`, `mutation_kind` | ✅ (genome-wiring-harness-rsi-gepa, 2026-09-22, Appendix A v2.3 注册) |
| `genome.persist_failed` | HarnessRSI (evolution) | Gate 3 fork 失败 → RegistryRejected + 零状态变更 (per genome-wiring-harness-rsi-gepa) | `genome_name`, `error` | ✅ (genome-wiring-harness-rsi-gepa, 2026-09-22, Appendix A v2.3 注册) |
| `mutation_metric_rejected` | pdk_chat_demo_evolution | R9.2 prefix-rejection (per P0'-1: prefix check before closed-enum) | `context_id`, `task_class_preview`, `reason` | ✅ (v2.4, 2026-09-23) |
| `turn_input_network_keyword_rejected` | pdk_chat_demo_evolution | R9.3 keyword-rejection (per P0-6, defer Wave 4 sandbox to Phase 6c Wave 4) | `context_id`, `turn_input_preview`, `keyword` | ✅ (v2.4, 2026-09-23) |
| `hidden_context_accepted_info` | pdk_chat_demo_evolution | R13.4 is_hidden=true accepted (per P0 + P2-3 MUST) | `context_id`, `task_class`, `is_hidden`, `bucket=hidden` | ✅ (v2.4, 2026-09-23) |
| `hint_containment_rejected` | pdk_chat_demo_evolution | R9.1 parser-side regex detection (per P0'-2) | `context_id`, `turn_input_preview` (first 100 chars), `matched_pattern` | ✅ (v2.4, 2026-09-23) |
