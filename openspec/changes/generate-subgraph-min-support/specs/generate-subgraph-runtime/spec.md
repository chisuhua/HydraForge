## ADDED Requirements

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
