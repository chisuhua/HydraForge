# Spec — 工具发现闭环（1.4b2）

## ADDED Requirements

### Requirement: 工具检索能力

harness MUST 提供内建的 `tool_search` 能力，且 MUST NOT 将其注册进 engine registry。

#### Scenario: 有未激活工具时声明检索能力

- **GIVEN** 存在至少一个未激活的 `kDeferred` 工具
- **WHEN** 组装 provider 请求
- **THEN** `tools` 数组 MUST 含 `tool_search`（参数 schema 至少含 `query` 字符串）

#### Scenario: 检索结果只含名字与描述

- **WHEN** 模型调用 `tool_search` 并给出查询串
- **THEN** 回填给模型的 `role:"tool"` 消息 MUST 含命中工具的 name 与 description
- **AND** MUST NOT 含任何 `input_schema` 内容

#### Scenario: 检索命中后可按名激活

- **GIVEN** `tool_search` 返回了候选工具 `T`
- **WHEN** 模型随后按名调用 `T`
- **THEN** `T` MUST 被激活（下一轮声明集含其完整 schema）

### Requirement: 宿主级暴露度策略

暴露度 MUST 支持宿主/用户按名字或前缀覆盖，且排除名单命中的工具 MUST 不进入声明集。

#### Scenario: 策略覆盖工具自身曝光度

- **GIVEN** 一个 `kDirect` 工具与一条策略规则把它设为 `kDeferred`
- **WHEN** 组装声明集
- **THEN** 该工具 MUST 只出现在 deferred 索引里，MUST NOT 出现在声明集里

#### Scenario: 排除名单命中

- **GIVEN** 一条排除规则命中某工具
- **WHEN** 组装声明集
- **THEN** 该工具 MUST NOT 出现在声明集与 deferred 索引里
- **AND** MUST 计入 hidden（审计可见）

#### Scenario: 策略文件非法时 fail-fast

- **GIVEN** 策略文件存在但内容非法（JSON 非法 / exposure 非法 / version 不支持）
- **WHEN** 加载该文件
- **THEN** 加载 MUST 返回失败与可读错误
- **AND** MUST NOT 静默返回空策略

#### Scenario: 策略文件不存在

- **GIVEN** 策略文件不存在
- **WHEN** 加载该文件
- **THEN** MUST 返回成功且标记「文件不存在」
- **AND** 策略 MUST 为空（工具按自身曝光度暴露）
