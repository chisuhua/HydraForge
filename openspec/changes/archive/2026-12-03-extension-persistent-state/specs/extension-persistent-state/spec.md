# Spec — 扩展可持久化自定义状态（Pi #55）

## ADDED Requirements

### Requirement: 扩展 MUST 能追加自定义状态并按扩展标识读回

扩展注册对象 MUST 暴露一个**状态读写器**；扩展 MUST 能以**扩展标识**追加一条自定义状态
（任意 JSON 载荷），并能按同一标识读回自己的全部状态（**按追加顺序**）。

状态 MUST 落在**会话 entry 层**（`type: "custom"` 的 entry，载荷在 `meta` 里）
⇒ 与会话同生命周期，且**不进模型上下文**（投影跳过非消息类型）。

未注入状态读写器时，扩展注册对象 MUST 返回**无状态能力**（空指针），
且任何写入 MUST 被拒绝（不静默丢）。

#### Scenario: 追加的状态落成会话 entry

- GIVEN 一个已注入状态读写器的扩展注册对象
- WHEN 扩展追加一条状态
- THEN 会话文件 MUST 含一条 `type` 为 `custom` 的 entry
- AND 该 entry 的 meta MUST 含扩展标识与状态载荷

#### Scenario: 重启后读回

- GIVEN 一个会话，其扩展状态已写入
- WHEN 用另一个会话管理器**重新打开同一个会话**（重读文件）
- THEN 按扩展标识读回的状态 MUST 与写入时一致
- AND 状态顺序 MUST 与追加顺序一致

#### Scenario: 不同扩展的状态互不串

- GIVEN 两个不同扩展标识，各写入一条状态
- WHEN 按其中一个标识读回
- THEN 读回的 MUST 只有该标识的状态

#### Scenario: 状态不进模型上下文

- GIVEN 一个会话，其扩展状态已写入
- WHEN 计算进入模型上下文的投影
- THEN 投影 MUST NOT 含扩展状态

#### Scenario: 无状态能力时写入被拒

- GIVEN 一个未注入状态读写器的扩展注册对象
- WHEN 尝试追加状态
- THEN 该操作 MUST 被拒绝（返回失败）
- AND 读取 MUST 返回空
