# Loop 组合契约与可观测性改进建议（P1）— 2026-12

**生成日期**: 2026-12-21
**最后验证**: 2026-12-21（验证命令见 §六）
**作者**: build agent（general 模式）/ Architecture Working Group
**状态**: 🔍 Proposed（能力改进建议；不含新决策）
**父文档**: [loop-architecture-2026-12.md](loop-architecture-2026-12.md)
**相关决策/文档**: [ADR-0090](../adr/adr-0090-turn-loop-ownership-cpp-harness.md)、[ADR-0094](../adr/adr-0094-meta-loop-harness-bridge.md)、[ADR-0091](../adr/adr-0091-native-tool-calling-protocol.md)、[ADR-0068](../adr/adr-0068-event-emission-contract.md)、[meta-loop-architecture-2026-12.md](meta-loop-architecture-2026-12.md)

> **本文性质**：面向**补齐组合契约、可观测性与运行能力**的改进建议。不是 ADR、不是实现任务清单；涉及默认行为/权限/预算/事件主题的变更须按 `docs/GOVERNANCE.md` 与 `docs/adr-management/` 流程提升。P0 结构性修复见 [loop-cleanup-plan-2026-12.md](loop-cleanup-plan-2026-12.md)。  
> 条目编号 `L-I1`–`L-I8` 与 [loop-architecture-2026-12.md](loop-architecture-2026-12.md) §七索引对应。  
> **示意声明**：§三中的 `ExecutionContext` 字段、`SubEngineContract`、`LoopCapability` 命名（`TurnLoop` / `MetaLoopCapability` / `DslWorkflowCapability` / `ParallelMapCapability` / `EvolutionLoop`）等均为**示意/候选名，不是接口定稿或已决决策**；实施前需按对应 ADR/OpenSpec 定稿。  
> **开放问题口径**：Q1/Q5/Q6 等来自既有架构文档的**待验证/开放**项；本文引用它们作为缺口/设计输入，不当作已取证事实。`L-C3` 的实现位置以 `loop-cleanup-plan` 的 2026-12-21 复核为准（`ToolCallExecutor` + `ToolCoordinator`，而非单一 Coordinator 描述）。
> **oracle 复核补充**：`L-C9`（`request_stop()` 与 harness `current_token_` 断链）需先修且属 `L-C1` 前置；provider 不是单一 `ILLMProvider*` 可解决——harness 持 `ITurnProvider`、子引擎需 `ILLMProvider`，须由 ADR-0096 定义 provider resolver/bundle；`ErrorCode` 无 `ProviderNotConfigured` 且未知字符串映射 `Unknown`，lossless 表示归 ADR-0023 amendment；子引擎**工具面**与**审批面**是两个轴（ADR-0097），无 `uncensored` 逃生口。用量必须是**单账本多投影**，不得把多个用量来源相加。

---

## 一、范围与非目标

### 1.1 范围

当前 loop 体系的能力存在，但“组合起来使用”时缺少统一契约：

- harness 与子引擎/DSL/meta-loop 之间的 **上下文（context）、预算（budget）、取消（cancel）、策略（policy）、provider、事件（event）** 传递不统一；
- meta-loop 的程序合成能力缺少类型校验、结构化修复、可观测与受控宿主工具面；
- 并行/并发语义（并行 tool call、fork/join、子代理/子循环）缺少统一的结构化并发契约；
- 上下文工程、记忆、artifact 与事件/轨迹回放缺少统一接口；
- evolution/search 能力与运行时/test/eval 之间缺少接线契约。

### 1.2 非目标

- 不在本文重新论证 turn loop 归属（ADR-0090 已定）；
- 不把 `L-C1`–`L-C8` 的 P0 修复重写成新功能清单（仅引用依赖）；
- 不指定具体 OpenSpec 排期与人员；实施需另立 change / proposal；
- 不宣称“SOTA 达成”；SOTA 原则与路线见 [sota-agent-engine-principles-2026-12.md](sota-agent-engine-principles-2026-12.md)。

### 1.3 路由约定

| 路由 | 含义 |
|---|---|
| **OpenSpec change** | 需要 proposal/design/tasks 与可验证 AC 的实现变更 |
| **ADR / ADR 修订** | 改变契约/权限/预算/事件主题/架构边界，先决策 |
| **设计文档先行** | 先补架构设计/接口草案，再开 change |
| **跨文档/文档更新** | 只补规范、索引、验证命令或测试守卫 |

---

## 二、现状缺口摘要（按契约面）

| 契约面 | 当前状态（as-built） | 目标契约 | 关联 |
|---|---|---|---|
| 运行上下文 | harness 侧使用 `AgentHarness`/`HarnessConfig` 成员、阈值、`llm_call_consumer_`、`ToolCallContext`（工具执行内部）；子引擎用 `DSLEngine` / `ExecutionSession` / `/__meta__` budget；provider 部分依赖 `tls_parent_provider` | 一个显式 `ExecutionContext` 贯穿 run / turn / tool / subengine / evolution，包含预算、取消、策略、provider、上下文投影、事件 sink、trace 标识 | `L-I1` / `L-C4` / `L-C5` |
| 事件与轨迹 | harness 发 `harness.turn.*`/`harness.run.*`/`harness.token.delta`/`harness.tool_call.delta`；meta 子引擎无 `dsl.*` 事件；legacy `loop/run` 无 `harness.*`；用量账本口径分裂（`HarnessRunResult` 不含 meta token） | 统一 event/trace schema，覆盖 turn、provider、tool、approval、meta 生成、动态图节点、子引擎、evolution；统一 usage/cost 账本；可重放 | `L-I2` / `L-C3` |
| 子引擎契约 | `loop/meta_loop`/`loop/run`/`loop/execute_plan` 创建子 `DSLEngine`；只有白名单隔离；子引擎 `ApprovalHandler` 默认 auto-approve、无 bus；显式通道只有 `user_input`/`context` | 显式 `SubEngineContract`：策略模式、上下文通道、工具面、预算子配额、cancel、provider、事件 sink、错误映射、生命周期 | `L-I3` / `L-C6` |
| 程序合成（meta） | 生成 AgenticDSL 文本 → 解析 → 注册；`on_invalid: retry` 仅覆盖解析/格式错误；校验/修复/可观测不完整；宿主工具不转发；fork 内不重建 | 类型化生成图验证、结构化 repair retry、生成/注册/执行全链路可观测、受 capability/policy 控制的宿主工具转发、fork 语义确定 | `L-I4` / `L-C7` |
| 并发 | harness 同 turn 多 tool call 可并行；DSL fork 分支当前串行；C++ `ForkJoinLoop` 4 worker 并行；`tls_parent_provider` 并行失效；缺统一分支预算/取消/确定性合并契约 | `StructuredConcurrency` 契约：task group、分支上下文继承、分支预算/取消、确定性合并、错误策略（fail-fast/collect）、并发上限来自预算 | `L-I5` / `L-C4` / `L-C7` |
| 工具结果/错误 | `ToolResult` + `{ok,data,meta}` 信封；`ToolCallExecutor` 在 raw `ok=false`/`error` 时把 `meta.error_code` 写为 `Unknown` 且 `error_code` 枚举丢失；Coordinator 将 raw `error`/`success=false` 归一为 `ErrorCode::Unknown`，审计用 `tool.error`；错误码/错误文体系统一 | 版本化 `ToolResult`/错误 taxonomy；结构化 `error_code` 贯穿所有信封；禁止 message 嗅探；schema 校验 | `L-I6` / `L-C3` |
| 上下文/记忆 | harness 历史、`SessionManager`、compaction、`turn_boundary_hook`、`skill_scope_resolver`；DSL `LayeredContext`；meta 显式 `context` 通道；缺统一 context projection / artifact / memory 契约 | 显式 context projection + token 预算 + compaction 策略 + artifact 引用 + 记忆检索接口；所有子能力只接收授权视图 | `L-I7` |
| Evolution / eval | `GEPALoop` / `MCTSWorkflowSearch`、`register_cognitive_tools`、`workflow_materializer`、`apply_harness_mutation`、`IGenomeRegistry` 等组件完备度不一；主路径未装配；`examples/pdk_chat_demo_evolution` 仅为 L2 参考 | 标准 eval/evolution 契约：trace 导出、评估、候选生成、回归门、版本发布/回滚；`evolution::*` 工具治理与成本/审批；离线优先 | `L-I8` |

---

## 三、目标契约与设计建议

### 3.1 统一 `ExecutionContext`（`L-I1`）

> 以下为**候选/示意结构**（非接口定稿、非决策）；字段名与层级须由 ADR/设计评审确定；实施先做最小贯穿（provider/budget/stop_token/trace_id/policy）。

建议定义一个随调用链传递的显式上下文（名字可另定，语义如下），替代“散落在多个对象里的横切状态”和 `thread_local` provider：

```
ExecutionContext {
  run_id / turn_id / tool_call_id / span_id / trace_id
  deadline (steady_clock 绝对时间)
  stop_token
  budget: {
    max_turns, max_llm_calls, max_tokens, max_cost_usd,
    max_nodes, max_subgraph_depth, max_duration_sec,
    used_* / remaining_*（run / turn / subengine 层级）
  }
  policy: {
    allowed_tools, exposure_policy, approval_gate,
    sandbox / network / fs_scope, data_classification,
    inheritance_mode (inherit | restricted | isolated)
  }
  provider: 显式 provider resolver/bundle（区分 L3 ITurnProvider 与 L1 ILLMProvider 能力）
  context: 显式 ContextProjection（历史/工作区/记忆/artifacts 的视图）
  event_sink / trace_sink / extension_hooks
  cancellation_source / logger
  run_ledger: 单一 run 用量账本（HarnessRunResult/ChatResult/CostTracker/事件/ToolUsage 都是投影）
}
```

**oracle 复核要点（ADR-0096 必须裁决）**：
- harness 当前持 `ITurnProvider`，meta-loop 子引擎需 `ILLMProvider`；`set_llm_provider()` 会把 L1 适配为 L3 但不保留 L1 句柄。建议 resolver/bundle 明确：`set_llm_provider()` 同时满足两者；只 `set_provider(ITurnProvider)` 时 harness 可用，但 meta-loop 明确返回 `ProviderNotConfigured`；本轮不写反向适配器。
- 取消域：每次 `chat()` 的根 run scope 链接外部 token 与内部 `stop_source`（含 `L-C9` 修复）；子调用继承；`stop_token` 是协作取消，不承诺强杀不配合 provider；硬隔离超时走进程隔离另案。
- 预算真值表必须明确：`max_turns` 用尽非错误；`max_subgraph_depth` 优雅收尾、`max_llm_calls/max_nodes` 既有局部失败语义保留；父 run 限额 vs 子 `/__meta__` 限额的扣减顺序/取 min/预留/谁先耗尽/`constraint_scope`/`constraint_kind`/局部优雅收尾 vs 全局失败；`remaining_budget` 只是 prompt 快照，不是并发扣减权威 ⇒ 需原子 reservation。
- 用量：每次真实 provider 响应只记一次；`HarnessRunResult`、`ChatResult`、CostTracker 兼容视图、事件、ToolUsage 聚合都是同一 run ledger 的投影；**禁止相加**（会双计）。（注：**目标设计口径**；as-built 现状见 ADR-0096 D4 2027-01-01 现行口径订正 —— 已接面仅 harness 自身 `llm_call` 的 token 维；`ToolUsage` 为工具链聚合非账本投影；`CostTracker` USD 非账本投影；裁决 `.rddf/reviews/adr-0096-d4-ruling.md`）

设计要点：
- **显式传参**：harness → tool executor → 子引擎 → dynamic node → provider 都接受该上下文（或其中的子结构）；不要把 provider/预算藏在 TLS/单例。
- **层级预算**：父级为子能力分配/预留子预算（reservation），子引擎消耗记回父级；超出时按统一语义处理（拒绝/优雅收尾/硬失败），而不是“新子引擎重置预算”。
- **可继承性**：子能力显式声明继承哪些字段；`policy` 默认安全侧，`provider` 不接受未授权替换。
- **可观测**：`trace_id/span_id` 在所有子引擎/生成图节点延续；事件 sink 可注入（子引擎可选不同 sink，但需显式声明）。

**验收判据（示例）**：
- [ ] 一次 run 内可枚举全部子调用并统计总 tokens/cost/LLM 调用数；
- [ ] 父取消 token 能传导到 provider/子引擎/生成图调用并中止；
- [ ] 并行工具调用与子引擎在无 TLS 依赖下正常取得 provider；
- [ ] 子引擎策略继承/不继承有可测的声明与测试。

**路由**：ADR（预算/取消/策略/上下文边界）→ OpenSpec 分阶段实现；与 `L-C4`/`L-C5`/`L-C6` 合并设计。

### 3.2 Loop / 能力分层契约

> 下列接口名为**候选命名（示意，非必须重命名项）**；是否落地到代码/接口需另立设计/ADR，不纳入本轮默认清理范围。

建议在文档与接口命名上区分：

| 层 | 接口名（建议） | 职责 | 不负责 |
|---|---|---|---|
| 顶层循环 | `TurnLoop`（`AgentHarness`） | provider 响应、turn 计数、工具回填、审批、取消、会话状态 | 不执行 DSL 图；不生成程序 |
| 单 turn 能力 | `MetaLoopCapability` | 生成/验证/注册动态图，受上下文预算与策略约束 | 不开新 turn；不维护会话 |
| 单趟编排 | `DslWorkflowCapability` / templates | 一次编排（react/plan_execute/fork_join 模板） | 不决定是否再来一轮 |
| 并行能力 | `ParallelMapCapability` / `ForkJoin` | 结构化 fan-out / join | 不隐式调用 LLM（除显式 executor） |
| 进化/搜索 | `EvolutionLoop`（GEPA/MCTS） | 离线反思/搜索/提交，受评估与治理 | 不在主 turn 内偷偷自我修改 |

> `L-C1`/`L-C8` 的命名清理应与该分层一致：避免把单趟模板/C++ 薄壳称为 loop 造成认知混淆。

### 3.3 子引擎契约（`L-I3`）

对 `loop/meta_loop`、`loop/run`、`loop/execute_plan` 等所有会创建子 `DSLEngine` 的路径，建议统一 **`SubEngineContract`**：

- **入口**：显式入参（`user_input` + `context` JSON）与显式上下文（`ExecutionContext`）；不隐式复制宿主历史。
- **工具面（第一轴）**：`isolated`（当前默认）= 仅子引擎显式注册的本地工具；`restricted` = 本地工具 + 显式宿主子集（本轮不开放）；`inherit` = 继承宿主面（留待未来独立宿主转发 ADR）。白名单/能力声明含 `input_schema`；`exposure` 只负责可见性，不负责审批。
- **审批面（第二轴，不能用三态代替）**：是否继承父 `IExecutionPolicy` 与交互 transport；按 ADR-0092 服从注册表元数据 + fail-closed（无策略/无元数据/无可答复 transport ⇒ 拒绝）。禁止引入通用 `uncensored` 逃生口（现状代码不存在该开关）；yolo 只能由父策略显式决定。生成图不得自签权限。
- **预算**：父级分配子预算；每次调用不重置总预算；`/__meta__` 预算是子预算上限而非全局上限（父子限额真值表见 ADR-0096）。
- **生命周期**：子引擎/插件/provider 生命周期在宿主文档与接口中固定（例如 `PluginLoader` 声明顺序约束已存在于示例）。
- **错误**：子引擎错误映射到统一错误 taxonomy（保留 `error_code` 与 wire code，不吞为 `Unknown`；见 ADR-0023 amendment）。
- **可观测**：子引擎生成/节点/工具调用发事件到指定 sink；无 bus 不等于免审计；返回 JSON 只作为摘要，不替代事件/trace。

**验收判据**：子引擎在策略拒绝、预算耗尽、取消、provider 缺失、工具未注册、生成非法图等场景都有统一错误码与事件；父子事件可关联同一 `trace_id`。

### 3.4 工具结果信封与错误分类（`L-I6`）

- **规范信封（由 ADR-0023 amendment 裁决）**：建议统一字段语义（与既有 `{ok,data,meta}` 对齐并版本化）：
  - `ok: bool`
  - `data`: 工具原始输出（保持向后兼容）
  - `error_code`: 字符串/枚举名称（稳定 taxonomy）——**lossless wire string + 已知值 typed enum**：共享 `ErrorCode` 没有 `ProviderNotConfigured` 等扩展码，且未知字符串会映射 `Unknown`；canonical wire 写入形式 = `meta.error_code`（无损字符串）+ `meta.error_message`，顶层 `error_code` 只是已知值的 typed mirror；枚举只表达已知 canonical 值，未知扩展不得反向覆盖原文。ADR-0023 §1.1 的 `error: {code, message}` 嵌套信封与 raw `error` 降为 legacy 读取形式（关闭已登记的文档-实现不一致）。
  - `error`: 可读消息（可选；legacy 读取形式不产生/不覆盖码）
  - `meta`: `tool_name`、`duration`、`retryable`、`usage`、`trace_id`、`error_code`、`error_message` 等
- **字段优先级/兼容**：`meta.error_code`（canonical）→ 顶层 `error_code`（typed mirror）→ legacy `error.code`（ADR-0023 §1.1）→ legacy raw `data.error_code` → 字符串 `error`（仅消息）；写入冲突规则；保留旧读取路径双读兼容期；`ok=false ⇒` 必有码、`ok=true` 不带失败码。
- **禁止字符串嗅探**：`ToolCallExecutor`/`ToolCoordinator` 不得因出现字符串 `error` 就把已知 `error_code` 覆盖为 `Unknown`；先识别结构化 envelope，再处理 legacy raw JSON；`error` 字符串只能作为消息来源。
- **错误 taxonomy**：至少统一 `InvalidParams`、`ToolNotRegistered`、`PermissionDenied`、`Cancelled`、`BudgetExhausted`、`ProviderNotConfigured`、`Timeout`、`Unknown`；保证与现有 `ErrorCode` 的映射关系清晰。
- **消费点覆盖**：除 `ToolCallExecutor`/`ToolCoordinator` 归一化外，必须覆盖 `make_tool_message()` 的 `{ok,data,meta}` 投影、`ToolResult::to_json/from_json` round-trip、Coordinator `tool.execution.end`（当前仍固定 `nullopt`）与 `tool.audit.completed`（当前固定 `tool.error`）。
- **schema 校验**：工具 `input_schema` 的声明/校验、生成图工具调用校验、manifest 与实际注册工具一致性守卫（`L-C8` 的 manifest 漂移）。
- **结果截断/落盘**：同步既有 `ToolOutputLimit`/`PathPolicy` 契约，避免 tool 输出膨胀上下文。

**验收判据**：从子引擎→ToolResult→Coordinator→harness/审计/事件 的每个关键错误码端到端一致（含 backend/no-backend、round-trip、消息投影、执行事件、审计事件）；旧 `data.error_code` 读取兼容；有 manifest/registry 一致性守卫测试。

### 3.5 统一事件、Trace 与 Replay（`L-I2`）

建议定义 **Agent Event/Trace Schema（版本化）**，作为跨 loop 的统一观测面：

- **事件主题/字段**（在 ADR-0068 登记流程内）：
  - harness 既有：`harness.turn.start/end/decision`、`harness.run.done/error`、`harness.token.delta`、`harness.tool_call.delta`；
  - 已有工具：`tool.execution.start/end`；
  - meta-loop：生成请求/响应、解析/校验结果、动态图注册/重建、动态节点执行（补齐 `dsl.*` / meta 领域事件，Q5）；
  - 子引擎：边界事件（开始/结束/错误/预算耗尽/取消）与父 trace 关联；
  - evolution：`gepa.*` / `mcts.*` / `genome.*` / `mutation.*`。
  - ⚠️ 若新增 `dsl`/`subengine` domain，还须同步 ADR-0068 §决策 1 的 domain 清单（不只是加 Appendix A 表行）；不得借补事件重新让 `NodeExecutor` 发射 `tool.execution.*`（遵循 ADR-0072 v1.1 D3 的单点发射/无事件路径决定）。
- **统一标识**：`run_id`、`turn_id`、`tool_call_id`、`trace_id`、`span_id`、`parent_span_id`；跨子引擎/并行分支可追踪。
- **统一用量账本**：prompt/completion tokens、cost、重试、工具调用、节点数、耗时统一落到 run 记录；`HarnessRunResult` / `CostTracker` / 事件三者口径一致。
- **Replay**：记录 prompt、模型/路由、参数、工具 schema、生成 DSL、解析/校验结果、执行轨迹；支持回放（mock/recorded provider）与 diff；用于回归、故障排查、eval/evolution。
- **事件持久化边界**：遵守已有 SessionWriter/EventLog 决策（如 transcript 白名单不随意扩张；事件总线/EventLog 落点按 ADR-0068/0079/0080）；新增主题走登记与守卫。

**验收判据**：一条 run 的 trace 可重建完整调用树（含 meta 子引擎与并行分支）；同一场景在回放 provider 下可重复得到相同事件结构；token/cost 汇总一致；`dsl.*`/子引擎事件至少覆盖生成、注册、执行、失败、预算耗尽。

### 3.6 Meta-loop 程序合成硬化（`L-I4`）

- **类型化生成图校验**：节点类型、字段、端口/reference、工具名/schema、命名空间（`/dynamic/**`）、DAG 合法性、循环/回边禁止；校验发生在**解析后、注册前**（错误可定位到节点/字段）。需为非法图、未注册工具、非法 schema、重复 `/dynamic/**` 路径、环/回边、深度耗尽、预算耗尽、取消分别固定错误码/结果。
- **结构化 repair retry**：把 `on_invalid: retry` 从“仅解析/格式错误”扩展到可分类错误（schema/参数/工具未注册/签名违规）并带错误上下文回喂；固定次数上限（默认仍为 1 次，扩展需在 change 中定值）、计入预算、记录 trace；不可重试分类 fail-fast。连续 retry 失败返回结构化错误。
- **可控宿主工具转发**：在白名单之外，若要支持宿主工具，必须经 `ExecutionContext.policy`（capability、审批、sandbox、防递归/深度、审计）；默认不开放，开放需 ADR（ADR-0094 D5 的后续项）。
- **动态图可观测**：每次生成前后有事件/trace（prompt 摘要、模型响应、解析、校验、注册、节点执行、结束状态）；子引擎返回 JSON 之外可观测。
- **fork/并行规则**：先校验拒绝不支持区域（`L-C7`），再评估重建；多跳路径唯一性检查保持；预算/深度与父上下文联动（`L-I1`）。
- **生成图权限/安全**：保留 `/dynamic/**` 命名空间隔离，但明确它“不是安全沙箱”（M3）；能力来自 policy/tool capability，不来自节点自声明。

**验收判据**：非法图/未注册工具/schema 错误/深度/预算/取消均有确定错误码与测试；repair retry 次数与预算有测试；生成→注册→执行可重放；宿主工具转发（若实现）需通过策略测试。

### 3.7 结构化并发（`L-I5`）

- 定义 task group / branch context：每个并行分支继承 `ExecutionContext` 的授权子视图（独立/共享 budget 策略、独立 stop 子 token、父取消可级联），结果按明确顺序合并。
- 错误策略可配置：fail-fast（首错取消其余）或 collect（收集各分支结果/错误）。
- 并发上限来自统一预算/配置，不写死；符合仓库并发纪律（构建/运行时均按预算查询）。
- DSL `fork/join` 与 C++ `ForkJoinLoop` 语义对齐或有明确文档差异；若支持动态图重建则设计合并语义并测试；否则显式拒绝。
- ⚠️ 本轮不改三种并发实现、不改 DSL fork 串行语义、不把 `DomainWorkerPool` 固定 4-worker 改成动态并发度（会触及 ADR-0089 D8 与 ADR-0087 benchmark；需另案 ADR/设计评审并复跑 benchmark）；先补语义设计与入口取证（见 `L-C7`）。
- 并行工具调用的 provider 传播与审批/审计按 `L-I1`/`L-C4`/`L-C6` 统一。

**验收判据**：并行分支每个事件带 branch/span 标识；分支取消与父取消可测；合并顺序确定；并行多 tool call 中 meta-loop 可用；无数据竞争/悬垂引用（ASan/TSan 视既有测试基线）。

### 3.8 上下文工程与记忆投影（`L-I7`）

- **显式 ContextProjection**：定义子能力可接收的上下文视图（历史消息、工作 context、记忆命中、artifact 引用、系统/技能说明）；内部不隐式全量复制宿主历史（与 ADR-0094 显式通道原则一致）。
- **Token 预算与 compaction**：turn 级/请求级 token 估算与压缩触发（既有 `turn_boundary_hook`/`maybe_compact` 是基础）；compaction 有可观察事件与策略（何时、压缩了什么、丢了多少）；子引擎/生成 prompt 也受预算约束。
- **Memory / Artifact**：长会话记忆检索、文件/产物引用（避免把全文塞 prompt）；`ToolOutputLimit`/`PathPolicy` 已有落盘能力可复用；读/写/引用权限受 `policy` 约束。
- **上下文污染防护**：跨 turn/跨子引擎的 context 隔离已有原语（per-call 新子引擎）；Document/用户数据与系统指令分离；敏感数据 redact（可复用 distillation 中的 hash_prompt 等能力，另案）。

**验收判据**：有 ContextProjection 结构与单测；compaction/预算事件可观测；跨子引擎不泄漏未授权 context；长任务 token 不超限。

### 3.9 Evolution / Evaluation 集成契约（`L-I8`）

- **Trace 导出**：生产 run 的 trace/outcome 可按显式采样/脱敏落库，供 eval/evolution 消费；不能默认把敏感数据带入训练/蒸馏（复用现有 redact 规范）。
- **Eval Harness**：任务集 + mock/replay + golden 断言 + 指标（成功率、工具成功率、成本、延迟、行为回归、反向指标 `drop_ratio`）；作为 change 的验收门与发版门。
- **`evolution::*` 工具治理**：`register_cognitive_tools` 注册的 `evolution::reflect/search/compile` 需有 cost/timeout/审批/预算元数据，并受 `ExecutionContext` 约束；默认不暴露给普通用户 turn（或显式配置开启）。
- **离线进化流水线**：trace → 评估 → GEPA/MCTS/SkillCompiler 候选 → 行为回归 → `MutationGovernor` → `IGenomeRegistry` persist-before-commit → 版本发布/灰度和回滚；当前 `workflow_materializer`/`register_cognitive_tools` 无生产装配，需补标准宿主接线（仍保持离线/受控）。
- **运行时纪律**：主 turn 不进行未经治理的自我修改；进化产物必须版本化，可按版本切换/回滚。

**验收判据**：标准装配可一键启用/关闭 evolution 工具（含审批与预算）；MCTS 产出可经 materializer 变成 DSL 并有测试；eval harness 可作为回归与发布门；反向指标门/反作弊约束（若属于本仓约定）继续保持。

---

## 四、改进项清单（L-I1 – L-I8）

| ID | 标题 | 目标 | 主要落点 | 路由 / 依赖 |
|---|---|---|---|---|
| `L-I1` | 统一 `ExecutionContext`（run 级执行作用域权威） | 预算/取消/策略/provider/context/event/ledger 显式贯穿；ITurnProvider/ILLMProvider resolver | `pdk/chat_session`、`pdk/loop_agent`、`src/modules/scheduler`、`include/agenticdsl/contract` | ADR-0096 + OpenSpec；派生 E1/E2/E3 切片；依赖 `L-C4`–`L-C6` 决策 |
| `L-I2` | 统一事件 / Trace / Replay + 用量账本（**分两段**：I2a 主题登记/最小事件+usage；I2b Replay/完整账本） | 一条 run 可追踪、可回放、用量一致 | 事件总线/EventLog、harness、meta、子引擎、evolution | ADR-0068 Appendix A/domain 清单登记 + 必要设计 + OpenSpec；依赖 `L-C3`、`L-I1` 最小贯穿；I2a 先于 I2b；不得让 NodeExecutor 发 tool.execution.*（ADR-0072 v1.1 D3） |
| `L-I3` | 子引擎契约 `SubEngineContract`（工具面 + 审批面两轴） | 显式通道、`isolated` 默认工具面、审批传播/审计、错误映射 | `pdk/loop_agent`、`src/core/engine.*`、`pdk/chat_session` | ADR-0097（工具面/审批/审计契约）+ OpenSpec；依赖 `L-C6` |
| `L-I4` | Meta-loop 程序合成硬化 | 校验、repair、可观测、受控宿主工具转发 | `node_executor`、`topo_scheduler`、`execution_session`、`lib/loop/meta_loop.agent.md` | OpenSpec（先做校验/repair/拒绝，不混宿主工具转发）；宿主工具转发需 ADR-0097 后续/独立 ADR |
| `L-I5` | 结构化并发与 fork/join 契约 | task group、分支预算/取消、确定性合并、错误策略 | `agent_harness`/`ToolCallExecutor`、`topo_scheduler`、`DomainWorkerPool` | 先写语义设计再 OpenSpec；与 `L-C7` 联动；不改固定 4-worker/fork 串行语义除非另立 ADR/评审 |
| `L-I6` | 工具结果信封/错误 taxonomy + manifest 守卫 | 结构化错误贯穿；lossless wire code；schema/注册一致；禁止嗅探 | `ToolResult`/`ToolCallExecutor`/`ToolCoordinator`、`pdk_manifest.json` | 先 ADR-0023 amendment（依赖 `L-C3`）；再 OpenSpec |
| `L-I7` | 上下文工程 / 记忆投影 | 授权上下文视图、token 预算、compaction、artifacts/记忆 | `chat_session`、`request_assembly`、`LayeredContext`、`SessionManager` | 设计文档 + OpenSpec（渐进，后续阶段） |
| `L-I8` | Evolution / Evaluation 集成契约（**Phase 3 方向，多 change 拆分**） | trace/eval/harness/evolution 治理与标准装配 | `cognitive_tools`、`gepa_loop`、`mcts_workflow_search`、`workflow_materializer`、`evolution` | OpenSpec；策略/安全需 ADR；拆 trace 导出 / eval harness / 工具治理 / 离线流水线 / 版本发布回滚；不作为本轮验收 |

### 4.1 逐项关键实施要点（摘要）

- **`L-I1`**：按 ADR-0096 的 E1/E2/E3 垂直切片实施（勿再临时设计）：E1 显式 provider resolver/run scope/取消链接（含 `L-C9`）；E2 分层预算 + 单账本多投影；E3 子引擎工具面/审批/审计（ADR-0097）；再扩展到 evolution；每一步保留旧调用兼容层并加测试。
- **`L-I2`**：先做 I2a（关键事件/usage：meta 生成/注册/失败、子引擎边界、预算耗尽、取消；ADR-0068 Appendix A 主题登记），再做 I2b（统一 trace 字段/Replay/完整账本）；Replay 以 `MockLLMProvider`/记录 provider 的确定性夹具先行；敏感字段脱敏/截断与事件保留策略一并定验收；注意既有 transcript 白名单约束（不随意扩张）。
- **`L-I3`**：定义 policy 三态与审批/审计契约；对 `loop/meta_loop` 先落地“默认 restricted/isolated + 显式声明”；对 `loop/run`/`execute_plan` 同样适用；为子引擎错误映射写表驱动测试。
- **`L-I4`**：先做生成图 schema/路径/工具校验与结构化错误；再把 `on_invalid: retry` 扩展为分类重试（预算计数）；宿主工具转发放最后并需 ADR；每次生成/注册/执行留 trace。
- **`L-I5`**：先定语义（fail-fast/collect、分支顺序、子预算），再实现；DSL fork 当前串行先文档锁死/负向测试（`L-C7`）；C++/DSL 并行语义差异写清。
- **`L-I6`**：先统一错误码穿透（`L-C3`），再补 schema 校验/manifest 守卫；错误 taxonomy 文档与测试同步。
- **`L-I7`**：定义 ContextProjection 字段与显式通道，先对 meta/DSL 子引擎落地；compaction 事件/预算纳入 `L-I2`；记忆检索后续增量。
- **`L-I8`**：Phase 3 方向、拆成多个 change（trace 导出 / eval harness / evolution 工具治理 / 离线流水线 / 版本发布回滚/回滚）；每步都需可复现指标与夹具；先把 `register_cognitive_tools` 与 `workflow_materializer` 接到标准宿主装配（可显式开关），补 trace→eval→evolution 的最小闭环测试；保持离线/治理/回归门；本轮不作为默认验收目标。

---

## 五、分阶段建议（P1 路线）

| 阶段 | 主题 | 交付物（建议） | 出口判据 |
|---|---|---|---|
| **Stage 1 — 契约基线** | `L-I6` 错误信封 + `L-I2` I2a（最小事件/usage）+ `L-I1` 最小上下文贯穿 | ADR-0023 方向；错误 taxonomy 契约与测试；meta/子引擎关键事件；provider/budget/cancel/trace 贯通工具调用链 | 关键路径错误码不丢；meta 子调用可见；并行 meta 不再 TLS 失败 |
| **Stage 2 — 组合能力** | `L-I3` 子引擎契约 + `L-I4` meta 硬化 + `L-I5` 结构化并发 + `L-I2` I2b | 策略继承/审批/审计；生成图校验/结构化重试/可观测；并行分支预算/取消/合并；Replay/完整账本 | 生成图非法输入/越权/预算/取消全有确定行为；并行语义有测试；关键场景可重复回放 |
| **Stage 3 — 上下文与进化** | `L-I7` 上下文/记忆 + `L-I8` evaluation/evolution（多 change，Phase 3 方向） | ContextProjection/预算/compaction/artifact 契约；trace 导出 / eval harness / evolution 工具治理 / 离线流水线 / 版本发布回滚 | 长上下文可控；eval/evolution 离线闭环可重复且受治理；本轮不强制验收 |

> 阶段之间允许并行，但 Stage 2/3 的权限/预算相关设计必须复用 `L-I1` 的契约，避免再出现“第二套上下文”。

---

## 六、验证命令（可复现）

```bash
# 上下文 / 预算 / 取消 / provider 现状
grep -n "llm_call_consumer\|turn_boundary_hook\|set_model_capabilities" pdk/chat_session/src/chat_session.cpp pdk/chat_session/src/agent_harness.h
grep -n "thread_local\|tls_parent_provider" pdk/loop_agent/src/pdk_entry.cpp
grep -n "max_subgraph_depth\|max_llm_calls\|terminated_by_budget" src/modules/scheduler/execution_session.cpp src/modules/executor/node_executor.cpp
grep -n "set_provider\|set_llm_provider\|ITurnProvider\|ILLMProvider" pdk/chat_session/src/chat_session.cpp include/agenticdsl/pdk/chat_session.h | head -40
sed -n '630,660p' pdk/chat_session/src/chat_session.cpp   # request_stop / L-C9
sed -n '742,812p' pdk/chat_session/src/chat_session.cpp   # stop_source vs current_token_
sed -n '40,135p' src/core/types/tool_result.h            # ErrorCode / ProviderNotConfigured 缺口

# 事件面（harness / tool / 子引擎 / dsl）
grep -rn "harness\.turn\|harness\.run\|harness\.token\|harness\.tool_call" pdk/chat_session/src/agent_harness.cpp | head -40
grep -rn "dsl\.\|tool\.execution" src/ pdk/ include/ --include=*.cpp --include=*.h | head -40
grep -n "EventLog\|event_sink\|emit(" src/modules/scheduler/topo_scheduler.cpp src/modules/executor/node_executor.cpp | head -40

# 错误信封 / 子引擎策略
grep -n "error_code\|Unknown\|tool\.error" src/common/tools/tool_coordinator.cpp include/agenticdsl/tools/tool_call_executor.h | head -50
sed -n '278,300p' include/agenticdsl/tools/tool_call_executor.h
sed -n '868,880p' src/common/tools/tool_coordinator.cpp
grep -n "ApprovalHandler\|make_test_auto_callback\|ApprovalPolicy" src/core/engine.cpp include/agenticdsl/pdk/agent_loops/*.h | head -40

# 并发与 fork
grep -n "execute_fork_branches\|execute_parallel\|rebuild_dynamic_graph" src/modules/scheduler/topo_scheduler.cpp
grep -n "DomainWorkerPool\|num_threads" include/agenticdsl/pdk/agent_loops/fork_join_loop.h

# meta 程序合成与宿主工具白名单
grep -n "execute_generate_subgraph\|on_invalid\|available_tools\|last_generated" src/modules/executor/node_executor.cpp src/modules/scheduler/execution_session.cpp
grep -n "apply_meta_loop_tool_whitelist\|llama-default\|calculate" pdk/loop_agent/src/pdk_entry.cpp | head -40

# evolution 接线现状
grep -rn "register_cognitive_tools\|materialize_to_dsl\|apply_harness_mutation" src/ pdk/ examples/ --include=*.cpp --include=*.h
grep -n "class GEPALoop\|class MCTSWorkflowSearch" include/agenticdsl/cognitive/*.h
```

> 本文是架构证据输入，不是实现完成证明；具体结果以对应 OpenSpec change 的 verifier 证据为准。数据/行号以命令输出为准。
