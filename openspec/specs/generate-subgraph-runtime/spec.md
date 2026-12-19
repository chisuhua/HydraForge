# generate-subgraph-runtime Specification

## Purpose
TBD - created by archiving change generate-subgraph-min-support. Update Purpose after archive.

## Requirements

### Requirement: `generate_subgraph` 的文档契约 MUST 与实现一致

`docs/specs/dsl.md` 中 `generate_subgraph` 的字段、权限与行为描述 MUST 与实现一致；
MUST NOT 声明任何未实现的字段或权限形式（当前已知差异：节点级 `max_depth` 权限、
多键 `output_keys`、静态 `next` 指向未注册动态路径）。

#### Scenario: `max_depth` 不再作为节点权限声明

- GIVEN `docs/specs/dsl.md`
- WHEN 查找 `generate_subgraph` 的深度上限声明
- THEN MUST NOT 出现 `generate_subgraph: { max_depth: N }` 形式
- AND MUST 指向全局预算 `execution_budget.max_subgraph_depth`

#### Scenario: `output_keys` 语义写实

- GIVEN 一个 `generate_subgraph` 节点声明 `output_keys: ["a", "b"]`
- WHEN 执行后检查上下文
- THEN 只有第一个 key（`a`）被写入
- AND 恰好生成 1 张图时值为路径字符串，生成多张图时值为字符串数组
- AND 该行为 MUST 在 `dsl.md` 中写明

#### Scenario: 静态 `next` 不得指向未注册动态路径

- GIVEN 主图节点的 `next` 指向尚未注册的 `/dynamic/<id>`
- WHEN `build_dag` 解析依赖
- THEN 执行 MUST 失败（`Next node not found`）
- AND `dsl.md` MUST 不给出该写法的可复制示例
- AND MUST 给出可用替代（生成图内引用、`wait_for` 字符串动态形式）

### Requirement: `on_signature_violation` MUST 跳转而不是中断

`generate_subgraph` 节点在 `signature_validation: strict` 下遇到生成图签名违规时，
若节点声明了 `on_signature_violation`，执行器 MUST 按该路径跳转（复用 assert 跳转语义），
而不是让整个 run 失败；未声明时 MUST 保持既有失败行为。

#### Scenario: 违规跳转到目标

- GIVEN `generate_subgraph` 节点声明 `signature_validation: strict` 与
  `on_signature_violation: "/main/handler"`
- AND 模型返回的 `/dynamic/**` 图带非法 `signature`
- WHEN 执行
- THEN run MUST 成功
- AND `/main/handler` MUST 执行

#### Scenario: 未声明目标时保持失败

- GIVEN 同上但未声明 `on_signature_violation`
- WHEN 执行
- THEN run MUST 失败且错误信息可读（指明签名违规）

#### Scenario: 目标不存在时可读失败

- GIVEN `on_signature_violation` 指向不存在的节点
- WHEN 执行
- THEN MUST 失败且错误信息可定位到该目标路径

### Requirement: `generate_subgraph` 的 prompt MUST 携带决策上下文

执行 `generate_subgraph` 渲染 `prompt_template` 时，引擎 MUST 注入 `available_tools` /
`last_generated` / `remaining_budget`（与既有 `available_subgraphs` 并列），来源为既有
注册表 / 预算 / 轨迹对象（不新造持久状态）；缺省时为空且不抛异常。

#### Scenario: prompt 含三字段

- GIVEN `generate_subgraph` 节点 + `execution_budget`（`max_llm_calls` / `max_subgraph_depth` / `max_nodes`）
- AND 已注册带 `input_schema` 的工具
- WHEN 渲染 `prompt_template`
- THEN prompt MUST 含 `available_tools` / `last_generated` / `remaining_budget`
- AND `available_tools` MUST 来自 `IToolRegistry::list_metadata()`（`name` / `description` / 可选 `input_schema`），含注册工具的名字与参数 schema；无工具时为空数组
- AND `last_generated` MUST 来自 trace 中最近一条成功的 `generate_subgraph` 记录的上下文增量（过滤 `__` 开头内部键）；无记录时为 `null`
- AND `remaining_budget` MUST 来自 `ExecutionBudget`，键为 `subgraph_depth_left` / `llm_calls_left` / `nodes_left`，值 = `max - used`（上限未设 `-1` 为 `null`）

#### Scenario: 上一轮生成结果进下一轮 prompt

- GIVEN 首轮 `generate_subgraph` 生成了 `/dynamic/d1`（`output_keys: ["paths"]`）
- AND 该动态图内含第二个 `generate_subgraph` 节点（其 `prompt_template` 引用 `last_generated`）
- WHEN 第二轮渲染 prompt
- THEN `last_generated` MUST 含首轮写入的路径键值（`paths` = `/dynamic/d1`）

#### Scenario: 缺省为空而不抛

- GIVEN 无预算、无上一轮生成、无已注册工具
- WHEN 渲染 `prompt_template`
- THEN `available_tools` 为 `[]`、`last_generated` 为 `null`、`remaining_budget` 三个剩余值为 `null`
- AND 渲染 MUST NOT 抛异常

### Requirement: `generate_subgraph` 的 `on_invalid` MUST 支持 `retry|fail`

节点字段 `on_invalid` 取 `retry` 或 `fail`（默认 `fail` = 既有行为，未声明或不等于 `retry`
均按 `fail`）。仅「解析/格式错误」允许重试一次：把错误作为补充 prompt 回喂模型重新生成；
仍失败按 `fail`。每次 LLM 调用（含重试）MUST 计入 `max_llm_calls`。签名违规
（`on_signature_violation`）与注册失败（重复路径）MUST NOT 重试。

#### Scenario: retry 成功

- GIVEN `on_invalid: retry`
- AND 模型首轮返回非法 DSL、第二轮返回合法 `/dynamic/**` 子图
- WHEN 执行
- THEN run MUST 成功且动态图 MUST 执行
- AND 第二次请求的 prompt MUST 包含首轮的解析错误信息

#### Scenario: retry 仍失败

- GIVEN `on_invalid: retry`
- AND 模型两轮都返回非法 DSL
- WHEN 执行
- THEN run MUST 失败且只重试一次（LLM 调用次数 = 2）
- AND 错误信息 MUST 可读

#### Scenario: 默认 fail 不重试

- GIVEN 未声明 `on_invalid`
- AND 模型返回非法 DSL
- WHEN 执行
- THEN run MUST 失败且 LLM 调用次数 = 1

#### Scenario: 重试计入 `max_llm_calls`

- GIVEN `on_invalid: retry` 且 `execution_budget.max_llm_calls: 1`
- AND 模型首轮返回非法 DSL
- WHEN 执行
- THEN 重试的 LLM 调用 MUST 被预算拒绝（LLM 调用次数 = 1）
- AND run MUST 失败并指明 LLM 调用预算耗尽
