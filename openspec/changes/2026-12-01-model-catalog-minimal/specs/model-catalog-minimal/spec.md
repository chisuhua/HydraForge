# Spec — 最小模型目录（Phase 2.0 / Pi 条目 #51）

## ADDED Requirements

### Requirement: 模型目录条目与取值来源

系统 MUST 提供一个模型目录，其条目 MUST 至少包含 `contextWindow`（tokens）、
`maxOutput`（tokens）、输入模态与价格；每个条目 MUST 带**取值来源**标记
（静态表命中 / provider 自述 / 保守默认），使任一次取值可追溯。

#### Scenario: 静态表命中已收录模型

- GIVEN 目录收录了模型 `qwen-plus`（窗口 131072）
- WHEN 查询 `lookup_model("qwen-plus")`
- THEN 返回条目的 `source` MUST 为「静态表命中」
- AND `context_window` MUST 等于 131072
- AND `max_output` MUST 大于 0
- AND `input_modalities` MUST 包含文本模态

#### Scenario: 取值来源可区分

- GIVEN 同一模型 id 分别经「静态表」与「provider 自述」两条路径查询
- THEN 两次返回的 `source` MUST 不同
- AND 调用方 MUST 能据此判断该值是否来自 provider 的实际自述

### Requirement: 未收录模型走保守默认并告警

查询未收录的模型时，系统 MUST 返回**保守默认**（窗口与输出上限均取保守值），
MUST 把来源标记为「保守默认」，且 MUST 触发一次告警；告警 MUST 经可注入的出口传递
（不得写死到 stderr），使调用方能记录、测试能断言。

#### Scenario: 未收录模型返回保守默认

- GIVEN 查询一个目录未收录的模型 id
- WHEN 查询该 id
- THEN 返回条目的 `source` MUST 为「保守默认」
- AND `context_window` MUST 等于保守默认窗口常量（不得为 0）
- AND `max_output` MUST 等于保守默认输出常量（不得为 0）

#### Scenario: 未收录模型触发告警

- GIVEN 查询一个目录未收录的模型 id，且调用方注入了告警出口
- WHEN 查询该 id
- THEN 告警出口 MUST 被调用一次
- AND 告警文本 MUST 点名该模型 id
- AND 告警文本 MUST 说明使用了保守默认

#### Scenario: 已收录模型不告警

- GIVEN 查询一个目录已收录的模型 id，且调用方注入了告警出口
- WHEN 查询该 id
- THEN 告警出口 MUST NOT 被调用

### Requirement: provider 自述覆盖静态表

当 provider 对同一模型 id 自述了非零窗口时，查询结果 MUST 采用 provider 的窗口值，
并把来源标记为「provider 自述」；provider 未自述（未收录或窗口为 0）时 MUST 回落到
静态表，再回落到保守默认。

#### Scenario: provider 自述覆盖静态表

- GIVEN 静态表收录 `qwen-plus`（窗口 131072）
- AND provider 自述 `qwen-plus` 的窗口为 200000
- WHEN 以该 provider 自述列表查询 `qwen-plus`
- THEN 返回的 `context_window` MUST 等于 200000
- AND `source` MUST 为「provider 自述」

#### Scenario: provider 自述覆盖未收录模型

- GIVEN 静态表未收录 `my-local-llama`
- AND provider 自述 `my-local-llama` 的窗口为 32768
- WHEN 以该 provider 自述列表查询 `my-local-llama`
- THEN 返回的 `context_window` MUST 等于 32768
- AND `source` MUST 为「provider 自述」
- AND MUST NOT 触发告警

#### Scenario: provider 自述窗口为零时回落

- GIVEN provider 自述某模型的窗口为 0
- WHEN 以该 provider 自述列表查询该模型
- THEN 该自述 MUST NOT 覆盖静态表的窗口值

### Requirement: 压缩阈值按模型窗口换算并有下限保护

系统 MUST 提供一个纯函数，把模型窗口与预留 token 数换算成压缩触发阈值：
阈值 MUST 为 `窗口 - 预留`；当该差值低于最小阈值时 MUST 退化为窗口的一半；
阈值 MUST 恒为正且 MUST 小于窗口。

#### Scenario: 阈值随模型窗口变化

- GIVEN 两个窗口不同的模型（如 131072 与 128000）
- WHEN 以同一预留值换算各自的压缩阈值
- THEN 两个阈值 MUST 不同
- AND 窗口足够大时阈值 MUST 等于 `窗口 - 预留`

#### Scenario: 预留超过窗口时的下限保护

- GIVEN 一个窗口小于预留 token 数的模型
- WHEN 换算其压缩阈值
- THEN 阈值 MUST 大于 0（不得为负或零）
- AND 阈值 MUST 小于该模型的窗口

### Requirement: 上下文压缩器的阈值随模型变化

上下文压缩器 MUST 支持按模型 id 构造：其触发阈值 MUST 由该模型的窗口换算得出；
未收录模型 MUST 走保守默认窗口。显式给定阈值的既有构造路径 MUST 保持行为不变。

#### Scenario: 压缩器阈值随模型变化

- GIVEN 目录收录 `qwen-plus`（窗口 131072）
- WHEN 以 `qwen-plus` 构造上下文压缩器
- THEN 其阈值 MUST 等于按该窗口换算出的阈值
- AND 其模型条目的来源 MUST 为「静态表命中」

#### Scenario: 压缩器遇未收录模型走默认

- GIVEN 一个目录未收录的模型 id
- WHEN 以该 id 构造上下文压缩器
- THEN 其阈值 MUST 等于按保守默认窗口换算出的阈值
- AND 其模型条目的来源 MUST 为「保守默认」

#### Scenario: 显式阈值构造路径不变

- GIVEN 显式阈值 4096
- WHEN 构造上下文压缩器
- THEN 其阈值 MUST 仍为 4096（既有路径行为不变）
