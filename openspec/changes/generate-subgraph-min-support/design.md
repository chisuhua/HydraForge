# generate-subgraph-min-support — Design

> 对应 proposal：`openspec/changes/generate-subgraph-min-support/proposal.md`
> 研究依据：`docs/research/2026-11-27-generate-subgraph-loop-capability.md`（A–I 运行时实验）
> 上游已 ship：`dsl-generator-loop-hardening` 第一阶段（2026-11-28）

## 1. 目标与边界

**目标**：让保留决定有支持面 —— 文档可信、签名违规可恢复、prompt 有决策输入、失败可重试、
至少一个真实消费者。

**范围**：Phase 1 立即执行；Phase 2–4 在本 change 内按序；Phase 5 条件性。

**明确不做**：

- 不替代 turn loop（ADR-0090：turn 归属 C++ harness）；
- 不改 `/dynamic/**` END 语义与就绪序（`dsl-generator-loop-hardening` 已 ship，不重开）；
- 不改全局预算模型（`max_subgraph_depth` 语义不变）；
- 不为无消费者需求扩 L3 发布面契约（`illm_turn.h` 不动）。

## 2. Phase 1 决策点

### D1 `max_depth` 权限：删除文档声明，而不是实现

**事实**：

- `permissions` 只解析 **string 数组**（`node_factory.cpp:66-69`），文档的映射形式
  `generate_subgraph: { max_depth: N }` 被**静默忽略** —— 连解析都进不去。
- 深度上限已有全局机制：`execution_budget.max_subgraph_depth`（`budget.h:19`，判定
  `budget.h:116-119`），`generate_subgraph` 已计入（`execution_session.cpp:209`）。
- 全仓无任何 DSL 请求节点级上限（`grep max_depth lib examples pdk` 只命中 `superpowers` 参考
  文档里的 `execution_budget.max_depth` 与无关代码）。

**裁决**：删除 `dsl.md` 三处声明（§5.7、§6.5 资源表、§7.2 权限示例），§5.7 指向全局预算。

**理由**：实现会引入**第二套预算口径**（节点级 vs 全局），且无需求。若未来出现节点级需求，
应作为 budget 扩展（带提案/ADR）引入，而不是 `permissions` 的映射形式。

### D2 `on_signature_violation`：实现跳转

**事实**：

- 字段已被 parser 接受（`node_factory.cpp:291-294`），执行时抛
  `"(jump target: X not yet supported)"`（`node_executor.cpp:667-670`）。
- `process_jump` 只认消息里的 `"Jumping to:"` 标记，与来源无关
  （`topo_scheduler.cpp:1064-1067`），assert 跳转即经此路径。
- Strict 模式下 `SignatureValidator::enforce_mode` 抛 `std::invalid_argument`
  （`signature_validator.cpp:57-67`）；Warn 只告警、Ignore 不判 ⇒ 只有 strict 会触发违规。

**裁决**：违规且节点声明了 `on_signature_violation` 时，抛含
`"Jumping to: <target>"` 的消息；未声明时保持现状（整轮失败）。

**语义（文档必须写明）**：跳转沿用 assert 跳转的队列/短路语义（`process_jump` 清空待跑队列、
把被放弃分支标 skipped、释放失败节点出边）。这是**错误恢复**语义，不是「继续执行原图」。

**顺带清理**：`is_valid` 恒为 true（只有异常路径才可能 false，且已重抛），
`if (!is_valid && mode == Warn)` 分支不可达 ⇒ 删除。

### D3 `output_keys`：文档写实（不改行为）

**事实**：实现只写第一个 key（`node_executor.cpp:712-718`）：恰好 1 张图写路径**字符串**，
多张图写**字符串数组**。字段本身在文档里声明为 `string/list`（`dsl.md:520`）。

**裁决**：文档写明「只消费第一个 key」+ 两种值类型；**不改行为**。

**理由**：无消费者依赖多 key；单/多图类型不一致虽是隐患，但改类型会动既有测试的隐式契约。
若 Phase 4 的真实消费者需要稳定类型，再做归一（记入 tasks 的条件项）。

### D4 静态 `next: /dynamic/...`：文档写「不支持」

**事实**：

- `build_dag` 对**未注册**的 next 直接抛 `Next node not found`（`topo_scheduler.cpp:97-100`）。
- `/dynamic/x` 是**图路径**，节点路径是 `/dynamic/x/<id>` ⇒ 即使图已注册，`next: /dynamic/x`
  也未必是合法节点引用。
- 实现支持需要：图路径 → 根节点映射 + 重建时对「已执行前驱」的入度处理（重建会重算 in_degree，
  而前驱完成事件已消费 ⇒ 目标节点可能永不 ready）。属调度器语义改动，与「最小支持线」不成比例。
- 原追踪单 `fix-generate-subgraph-static-next` 已 CANCELLED（2026-09-25）且未实施。

**裁决**：删除 `dsl.md:513` 的错误示例，改写 `:528` 的「后续节点可通过 next 引用」表述。

**可用替代（文档给出）**：

1. 在**生成的图内部**引用同图节点（此时目标已随图注册，`build_dag` 能解析）；
2. 跨图用 `wait_for` 的**字符串动态形式**（运行时渲染后再解析依赖，`topo_scheduler.cpp:774-790`）；
3. 或让生成的图自己包含后续节点（continuation 写在图内）。

## 3. Phase 2–3 决策点（进入前补齐字段来源 + spec delta）

### D5 Phase 2 prompt 注入：三个字段的来源（不新造持久状态）

`inject_subgraphs_into_prompt` 渲染时往 Inja 上下文加三个键（与既有 `available_subgraphs` 并列）：

| 键 | 来源（既有对象） | 形状 | 缺省 |
|---|---|---|---|
| `available_tools` | `IToolRegistry::list_metadata()`（函数工具面；`ExecutionSession` 持有构造入参的引用） | `[{name, description, input_schema?}]`（`input_schema` 仅元数据带 schema 时出现） | `[]` |
| `last_generated` | `TraceExporter` 中最近一条 `status=="success"` 的 `GENERATE_SUBGRAPH` 记录的 `context_delta`（去掉 `__` 开头的内部键，如 `__rendered_prompt__`） | JSON 对象：该节点写入的键值（`output_keys[0]` → 生成路径）；例 `{"paths": "/dynamic/d1"}` | `null` |
| `remaining_budget` | `BudgetController::get_budget()`（既有 `ExecutionBudget`） | `{subgraph_depth_left, llm_calls_left, nodes_left}`，值 = `max - *_used`（`max < 0` = 无限制 ⇒ `null`） | 三键皆 `null` |

- 三键在渲染时**无条件写入**（用户 context 已有同名键会被覆盖，与 `available_subgraphs` 一致）。
- `remaining_budget` 的取值时点：本节点的预算已在 `ExecutionSession::execute_node` 先扣 ⇒
  `*_left` 是「扣完本节点之后」的剩余量。
- 不改 `available_subgraphs` 的既有语义。

### D6 Phase 3 失败重试：`on_invalid: retry|fail`（默认 `fail`）

- 新字段 `on_invalid`（默认 `"fail"` = 现状）。仅 `"retry"` 触发重试，其余值按 `fail`。
- **重试范围**仅「解析/格式错误」：① `parse_from_string` 抛出的解析异常；② 响应含
  `### AgenticDSL` 块却没有 `/dynamic/**` 图（既有格式错误分支）。签名违规
  （`on_signature_violation`）、`append_graphs_callback_` 注册失败（重复路径）、LLM provider
  错误**不重试**（各自既有语义）。
- retry 的第二次请求 prompt = 原渲染 prompt + 首轮错误文本
  （`Your previous reply was invalid: <error>` + 要求只回合法 `/dynamic/...` 块）。最多重试 1 次；
  仍失败按 `fail`（抛出原错误）。
- **预算**：每次额外 LLM 调用必须计入 `max_llm_calls` —— `ExecutionSession` 注入
  `NodeExecutor::set_llm_call_consumer`（→ `budget_controller_->try_consume_llm_call()`）；
  消费失败 ⇒ 节点失败 `Budget exceeded: LLM call limit reached (generate_subgraph retry)`，
  不再调用 LLM。首次调用仍由 `ExecutionSession::execute_node` 扣（既有行为）。
- 两次 LLM 调用都只在「解析/格式错误且尚未注册任何动态图」时发生 ⇒ 重试不会重复注册。

## 4. Phase 4–5 概要

- **Phase 4 真实消费者**：优先 `examples/` 里可构建可跑的 agent（不是 `superpowers` 参考文档）；
  E2E 用 `[must_realllm]` 口径，无 key 时 skip，断言「生成 → 注册 → 执行 → 上下文落地」。
- **Phase 5 增量注册**：`rebuild_dynamic_graph` 当前全量 clone（`topo_scheduler.cpp:841-851`）。
  仅当长链成为实际用法时做；做时必须有性能基线。

## 4. 架构合规性

| 约束 | 本设计如何满足 |
|---|---|
| ADR-0090 turn 归属 | 不改 harness / turn loop；meta-loop 仍在 DSL 内 |
| ADR-0071 §D5 LLM-native DSL | 只对齐/增强既有节点，不新增节点类型 |
| ADR-0072 §D3 DSL 节点扩展 | 不改发布面契约 |
| `/dynamic/**` END 语义 | 不改（已由上游 change 定稿） |
| 单一写入口 | 不改 `.rddf/**` 状态文件；文档与源码为唯一改动面 |
