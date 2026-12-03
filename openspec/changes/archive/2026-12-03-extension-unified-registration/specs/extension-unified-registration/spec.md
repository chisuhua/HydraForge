# Spec — 统一注册对象（Pi #52）

## ADDED Requirements

### Requirement: 扩展 MUST 能经同一个对象注册其各类扩展

扩展注册对象 MUST 提供**统一注册面**：插件 MUST 能通过**同一个对象**注册工具、
命令与 provider。宿主 MUST 决定这些注册**转发到哪**（工具注册表 / 命令注册表 /
provider 工厂表）。

统一注册面 MUST NOT 复制宿主的既有存储：注册的工具 MUST 落在**宿主**的工具注册表
里（与既有工具注册通路同一份存储）。

宿主未注入对应注册表时，注册 MUST **被拒绝**（返回失败），MUST NOT 静默丢弃。

#### Scenario: 工具注册落到宿主工具注册表

- GIVEN 一个注入了工具注册表的扩展注册对象
- WHEN 扩展注册一个工具
- THEN 该工具 MUST 出现在**宿主**的工具注册表里
- AND 调用宿主工具注册表上的该工具 MUST 命中扩展注册的处理函数

#### Scenario: 命令注册落到宿主命令注册表

- GIVEN 一个注入了命令注册表的扩展注册对象
- WHEN 扩展注册一个命令
- THEN 该命令 MUST 能从**宿主**的命令注册表里被解析出来

#### Scenario: provider 工厂按名存取

- GIVEN 一个扩展注册对象
- WHEN 扩展注册一个 provider 工厂
- THEN 按该名字 MUST 能取回这个工厂
- AND 未注册的名字 MUST 取不到工厂

#### Scenario: 宿主未注入时注册被拒绝

- GIVEN 一个未注入工具注册表与命令注册表的扩展注册对象
- WHEN 扩展注册一个工具 / 一个命令
- THEN 两次注册 MUST 都返回失败

## ADDED Requirements

### Requirement: provider 创建 MUST 优先使用统一注册面

宿主按插件名创建 provider 时，MUST **先**使用统一注册面里注册的工厂；
未注册时 MUST 回落到插件导出的既有创建符号（ABI 兼容路径）。
两条路径 MUST 是**同一份语义**（按插件名取工厂），MUST NOT 是两套存储。

#### Scenario: 统一注册面注册的 provider 被真的用上

- GIVEN 一个插件经统一注册面注册了 provider 工厂
- WHEN 宿主按该插件名创建 provider
- THEN 该工厂 MUST 被调用

#### Scenario: 未注册时回落到既有符号

- GIVEN 一个插件**没有**经统一注册面注册 provider
- WHEN 宿主按该插件名创建 provider
- THEN 宿主 MUST 回落到插件导出的既有创建符号
