# Spec — Skills frontmatter 规范化

## ADDED Requirements

### Requirement: 技能 frontmatter MUST 支持四键解析

技能 frontmatter MUST 被解析出 `name` / `description` / `allowed-tools` /
`disable-model-invocation` 四键。解析 MUST 落在**单一公共实现**上（各调用方不得各写一份）。

`allowed-tools` MUST 接受行内列表的两种写法；**未声明**与**声明为空列表** MUST 是两种语义。

#### Scenario: 四键齐备

- GIVEN 一个含 `name` / `description` / `allowed-tools` 的技能文件
- WHEN 解析其 frontmatter
- THEN 四个键 MUST 被正确读出
- AND `allowed-tools` MUST 是按顺序的工具名列表

#### Scenario: 未声明与空列表可区分

- GIVEN 一个未声明 `allowed-tools` 的技能文件
- WHEN 解析其 frontmatter
- THEN 结果 MUST 标记为「未声明」
- AND 一个显式声明为空列表的文件 MUST 标记为「已声明」

### Requirement: `disable-model-invocation` MUST 决定技能对模型的可见性

技能 frontmatter 声明 `disable-model-invocation: true` 时，该技能 MUST NOT 出现在注入给
模型的技能清单里（宿主显式调用不受影响）。

#### Scenario: 隐藏技能不注入

- GIVEN 两个技能，其中一个声明了 `disable-model-invocation: true`
- WHEN 渲染注入给模型的技能段
- THEN 隐藏技能 MUST 不出现
- AND 另一个技能 MUST 仍然出现

### Requirement: `allowed-tools` MUST 成为技能执行期的工具白名单

技能声明 `allowed-tools` 时，技能执行 MUST 只能调用白名单内的工具；未声明时 MUST 保留
宿主给定的基线白名单（**不得**因未声明而放宽）。

#### Scenario: 声明收紧能力面

- GIVEN 一个基线白名单含两个工具
- AND 一个技能声明了只含其中一个工具的 `allowed-tools`
- WHEN 为该技能派生执行能力
- THEN 白名单 MUST 是技能声明的那个
- AND 未声明的技能 MUST 仍持有基线白名单
