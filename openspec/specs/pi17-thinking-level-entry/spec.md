# pi17-thinking-level-entry Specification

## Purpose
TBD - created by archiving change 2026-12-09-pi17-thinking-level-entry. Update Purpose after archive.

## Requirements

### Requirement: 思考级别 MUST 可在运行期设置

宿主 MUST 能在会话运行期设置思考级别，且该级别 MUST 对**后续请求**生效。
未设置时，MUST NOT 向 provider 发送任何思考级别字段（与「不请求」语义一致）。

#### Scenario: 运行期设置对下一轮请求生效

- GIVEN 一个已装配 provider 的会话
- WHEN 宿主把思考级别设为 `high`
- AND 发起下一轮请求
- THEN provider 收到的请求 MUST 携带该级别

#### Scenario: 未设置时不携带级别

- GIVEN 一个**未**设置思考级别的会话
- WHEN 发起请求
- THEN 请求 MUST NOT 携带思考级别
- AND provider 侧 MUST 走「不请求」分支（`level_requested == false`）
  ⇒ 请求体 MUST NOT 多出任何思考相关键（**结构保证**：`request_options.h` 的
  `resolve_request_options` 在 `level_requested == false` 时跳过全部 thinking 分支，
  `apply_request_options` 因而不写任何思考键）

### Requirement: 思考级别变更 MUST 落成会话 entry

思考级别的变更 MUST 落成一条**非消息** entry，类型为 `thinking_level`，
其载荷 MUST 使用**可读名**（`off` / `low` / `medium` / `high`），MUST NOT 使用整数字面量。

#### Scenario: 变更落 entry 且载荷可读

- GIVEN 一个带会话存储的会话
- WHEN 宿主把思考级别设为 `medium`
- THEN 会话存储 MUST 多一条类型为 `thinking_level` 的 entry
- AND 该 entry 的级别载荷 MUST 等于字符串 `"medium"`

#### Scenario: 无会话存储时只改内存

- GIVEN 一个**没有**会话存储的会话
- WHEN 宿主设置思考级别
- THEN 该级别 MUST 已在内存中生效
- AND MUST NOT 落任何 entry
- AND 宿主 MUST 能从返回值区分「未落 entry」（返回值语义 MUST 明确说明）

### Requirement: 思考级别 entry MUST 不进模型上下文

思考级别 entry MUST 与 `model_change` / `usage` 同口径：**不进**模型上下文。
它 MUST 被登记为**已知** entry 类型 —— 写入它 MUST NOT 触发「未知 entry 类型」告警。

#### Scenario: 不进上下文

- GIVEN 一个会话里有若干消息与一条思考级别 entry
- WHEN 计算发往模型的消息投影
- THEN 投影 MUST NOT 包含该思考级别 entry 的内容

#### Scenario: 已知类型不产生告警

- GIVEN 一个会话
- WHEN 写入一条思考级别 entry
- THEN MUST NOT 产生「未知 entry 类型」告警

### Requirement: 宿主 MUST NOT 另写级别支持性校验

宿主 MUST NOT 在设置思考级别时自行判定「当前模型是否支持该级别」。
级别不被支持时的处置 MUST 由 provider 侧按既有口径处理（可读拒绝）。

#### Scenario: 不被支持的级别由 provider 侧拒绝

- GIVEN 当前模型不支持某级别
- WHEN 宿主设置该级别
- THEN 宿主 MUST 接受该设置（不自行拒绝）
- AND 后续请求 MUST 由 provider 侧给出可读错误

#### Scenario: `off` 与「未设置」在 provider 侧等价，但在会话记录里可区分

- GIVEN 宿主把级别设为 `off`
- WHEN 发起请求
- THEN provider 侧 MUST 与「未设置」同义（`off` = 明确不下发；未设置同样不下发）
- AND 会话 entry MUST 记下 `"off"`（⇒ 审计流里可区分「显式设成 off」与「从未设置」）

### Requirement: 思考级别 MUST 作用于会话的全部请求

会话的思考级别 MUST 作用于该会话发出的**全部**请求，含摘要类请求。
若该级别不被当前模型支持，则摘要请求同样被 provider 侧拒绝
（与「模型不被支持时摘要同样失败」对称）。

#### Scenario: 摘要请求也带该级别

- GIVEN 一个已设置思考级别的会话
- WHEN 该会话发起一次摘要请求
- THEN 该请求 MUST 携带同一思考级别
