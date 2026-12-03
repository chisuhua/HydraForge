# Spec — Phase 4.2：模型元数据与路由

## ADDED Requirements

### Requirement: thinking level MUST 是一等公民

模型目录 MUST 声明每个模型**支持**的思考级别（`off` / `low` / `medium` / `high`），
请求 MUST 能携带**本次期望的**思考级别，且宿主 MUST 把该级别映射成 provider 的原生参数后下发。

未设置思考级别的请求 MUST 与启用该能力之前**逐字节等价**（不下发任何 thinking 相关字段）。
provider 不支持思考级别时 MUST NOT 下发 thinking 字段。

#### Scenario: 请求的级别被映射后下发

- GIVEN 一个模型声明支持 `high`
- WHEN 请求携带 `thinking_level = high`
- THEN provider 请求体 MUST 含该 provider 对应的原生 thinking 字段
- AND 该字段的值 MUST 对应 `high`

#### Scenario: 未设置级别 ⇒ 请求不变

- GIVEN 一个未设置 `thinking_level` 的请求
- WHEN 宿主构造 provider 请求体
- THEN 请求体 MUST 与启用本能力之前逐字节等价
- AND MUST NOT 含任何 thinking 字段

#### Scenario: provider 不支持 ⇒ 不下发

- GIVEN 一个 provider 不支持思考级别
- WHEN 请求携带 `thinking_level = medium`
- THEN 请求体 MUST NOT 含 thinking 字段
- AND MUST NOT 因此失败

### Requirement: 不被支持的思考级别 MUST 被可读拒绝

请求携带的思考级别若不在该模型声明的支持集合内，宿主 MUST **拒绝**该请求并给出**点名模型与级别**的
可读原因，MUST NOT 静默降级到其它级别。

#### Scenario: 级别不被支持 ⇒ 可读失败

- GIVEN 一个模型只支持 `off` 与 `low`
- WHEN 请求携带 `thinking_level = high`
- THEN 请求 MUST 失败
- AND 失败原因 MUST 点名该模型与 `high`

#### Scenario: 不静默降级

- GIVEN 同一模型
- WHEN 请求携带 `thinking_level = high`
- THEN 实际使用的级别 MUST NOT 是 `low`（降级等于把「更贵/更慢」的意图换成了别的）

### Requirement: 采样参数 MUST 按「请求覆盖 > 级别覆盖 > 模型默认」解析

同一参数被多处给出时，MUST 按固定优先级取值：**请求覆盖** > **级别覆盖** > **模型默认**。
未提供任何覆盖时 MUST 使用模型默认。

#### Scenario: 级别覆盖生效

- GIVEN 一个模型在 `high` 级别声明了温度覆盖
- WHEN 请求携带 `thinking_level = high` 且**未**给请求覆盖
- THEN 实际温度 MUST 取该级别覆盖值

#### Scenario: 请求覆盖优先

- GIVEN 同一模型与级别
- WHEN 请求同时给出请求覆盖
- THEN 实际取值 MUST 为请求覆盖值

### Requirement: 虚拟模型 MUST 经选择与派发两段生效

宿主 MUST 支持**虚拟模型**（一个用户可选择的模型名，映射到一组物理模型）。
当请求的模型名命中虚拟模型时，宿主 MUST 经既有的模型路由策略**选出物理模型**并**用该物理模型派发请求**。

未命中虚拟模型的请求 MUST 直接透传，路由 MUST NOT 改变其行为。
路由 MUST 记录**原因**（`user` / `continuation` / `retry` / `direct`）。

#### Scenario: 虚拟模型 ⇒ 用物理模型派发

- GIVEN 一个虚拟模型，其候选包含两个物理模型
- AND 路由策略对当前上下文选中其中一个
- WHEN 请求使用该虚拟模型
- THEN 下游 provider MUST 收到**被选中的物理模型名**
- AND 路由原因 MUST 被记录

#### Scenario: 非虚拟模型 ⇒ 直接透传

- GIVEN 一个请求的模型名不是虚拟模型
- WHEN 请求被发出
- THEN 下游 provider MUST 收到**原模型名**
- AND 路由原因 MUST 为 `direct`

#### Scenario: 无可用候选 ⇒ 可读失败

- GIVEN 一个虚拟模型在当前上下文没有任何可用候选
- WHEN 请求使用该虚拟模型
- THEN 请求 MUST 以可读原因失败
- AND MUST NOT 静默回退到某个物理模型

### Requirement: 实际物理模型 MUST 可观测

请求完成后，实际使用的物理模型 MUST 可被观测到：
1. assistant 消息 MUST 记录该物理模型；
2. 会话 entry MUST 记录该物理模型与路由原因；
3. 请求未经过虚拟路由时，上述记录 MUST 与启用本能力之前**逐字等价**。

#### Scenario: assistant 消息记录物理模型

- GIVEN 一个经虚拟路由选中了物理模型 B 的请求
- WHEN 该轮 assistant 消息被构造
- THEN 该消息 MUST 记录物理模型 B

#### Scenario: entry 记录物理模型与原因

- GIVEN 同一请求
- WHEN 会话 entry 被写入
- THEN 该 entry MUST 含物理模型与路由原因

#### Scenario: 未启用路由 ⇒ 记录不变

- GIVEN 一个未经过虚拟路由的请求
- WHEN assistant 消息与会话 entry 被构造
- THEN 它们 MUST 与启用本能力之前逐字等价

### Requirement: 多模态输入 MUST 能构造图片内容块

消息 MUST 支持携带**内容块**（文本 / 图片）。当消息含图片内容块时，provider 请求 MUST 以该 provider
的**多模态形态**下发图片；消息不含内容块时，请求 MUST 与启用本能力之前**逐字等价**。

图片 MUST 受上限约束（**至多 2000×2000 像素**、**至多 4.5 MiB**）；超限 MUST 被**可读拒绝**。

#### Scenario: 图片进入请求体

- GIVEN 一条含图片内容块的消息
- WHEN 宿主构造 provider 请求体
- THEN 请求体 MUST 含该 provider 的图片内容块形态

#### Scenario: 超限被拒绝

- GIVEN 一条超过上限的图片内容块消息
- WHEN 宿主构造 provider 请求体
- THEN 构造 MUST 以可读原因失败

#### Scenario: 无内容块 ⇒ 请求不变

- GIVEN 一条不含内容块的消息
- WHEN 宿主构造 provider 请求体
- THEN 请求体 MUST 与启用本能力之前逐字等价
