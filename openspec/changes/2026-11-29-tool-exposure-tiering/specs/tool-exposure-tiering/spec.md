# Spec — 工具暴露度分层（1.4a）

## ADDED Requirements

### Requirement: 工具暴露度元数据

`ToolMetadata` SHALL 提供暴露度字段，默认值 MUST 保持既有行为（等同全量声明）。

#### Scenario: 默认暴露度不改变既有声明集

- **GIVEN** 一个 registry，其中所有工具的 exposure 取默认值
- **WHEN** 调用 `build_tool_declarations(registry, {}, strict)`
- **THEN** `declared` 的工具名序列 MUST 与「未引入 exposure 前」逐项相等
- **AND** `deferred` 与 `hidden` MUST 为空

#### Scenario: 结构体改动不破坏既有聚合初始化

- **GIVEN** 全仓既有的 `ToolMetadata{...}` 聚合初始化点（含位置化初始化与宏展开）
- **WHEN** 追加带默认成员初始化器的 exposure 字段
- **THEN** 这些初始化点 MUST 无需修改即可编译
- **AND** 本 change MUST NOT 修改任何**既有** `ToolMetadata{...}` 初始化点
  （新增初始化点只允许出现在新测试文件中）

### Requirement: 声明集裁剪

`build_tool_declarations` SHALL 是声明集的唯一来源，按 exposure 归档；`deferred` 条目 MUST NOT 携带 `input_schema`。

#### Scenario: 大量工具下首轮声明集受控

- **GIVEN** 注册 55 个工具，其中 35 个 `kDeferred`、2 个 `kHidden`、18 个 `kDirect`
- **WHEN** 组装声明集
- **THEN** `declared` 的工具数 MUST 为 18（≤ 20）
- **AND** `deferred` MUST 含 35 条，且每条只含 name + description
- **AND** `deferred` 任何条目 MUST NOT 含 `input_schema` 字段

#### Scenario: 白名单点名 deferred 工具

- **GIVEN** 一个 `kDeferred` 工具
- **WHEN** 该工具名出现在 `wanted` 中
- **THEN** 该工具 MUST 仍只进 `deferred`（不得因此下发 schema）

#### Scenario: 白名单点名 hidden 工具

- **GIVEN** 一个 `kHidden` 工具
- **WHEN** 该工具名出现在 `wanted` 中
- **THEN** 该工具 MUST 进 `hidden`
- **AND** MUST NOT 进 `missing`（它已注册）

### Requirement: hidden 工具的强制执行

`kHidden` 工具 MUST 同时从「模型可见的声明集」和「执行回路」两处隔离，且拒绝错误 MUST NOT 可与「未注册」区分。

#### Scenario: hidden 不出现在任何模型可见产物中

- **WHEN** 组装声明集
- **THEN** `kHidden` 工具名 MUST NOT 出现在 `declared` 与 `deferred`
- **AND** MUST 出现在 `hidden`（仅供审计/计数）

#### Scenario: 按名调用 hidden 工具被拒绝

- **GIVEN** 模型在一次响应里按名请求一个 `kHidden` 工具
- **WHEN** 执行该次调用（harness 路径与 DSL act 路径各一条）
- **THEN** 返回结果的 `ok` MUST 为 `false`
- **AND** `error_code` MUST 为 `ErrorCode::ToolNotRegistered`
- **AND** `tool.execution.end` MUST 仍然发出（含 `error_code`）

### Requirement: 两条声明集路径同源

harness 路径与 legacy `loop/run` 路径 MUST 使用同一 `build_tool_declarations` 入口，legacy 的缺失名语义 MUST 保持不变。

#### Scenario: legacy 路径保持 strict=false 语义

- **GIVEN** 白名单含一个未注册的工具名
- **WHEN** legacy `loop/run` 组装声明集（`strict=false`）
- **THEN** `missing` MUST 非空
- **AND** 调用 MUST NOT 因该缺失而失败（与改动前一致）

#### Scenario: 声明集写点受控

- **WHEN** 对仓库执行 `grep -rn "req.tools ="`（排除构建目录）
- **THEN** 命中集 MUST 仅包含声明集组装点与适配器透传点，MUST NOT 出现第三方绕过点

### Requirement: 可见性计数（不新增事件主题）

每轮 MUST 能在既有 turn 事件上读到三个计数，且 MUST NOT 新增事件主题。

#### Scenario: turn.start 携带三个计数

- **GIVEN** 一次 harness run，声明集为 D 个 direct、F 个 deferred、H 个 hidden
- **WHEN** 发出 `harness.turn.start`
- **THEN** payload MUST 含 `tools_declared == D`、`tools_deferred == F`、`tools_hidden == H`
- **AND** 事件主题集合 MUST 保持不变（不新增主题）
