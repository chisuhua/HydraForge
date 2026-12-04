# Spec — Phase 4.2：模型元数据与路由

## ADDED Requirements

### Requirement: thinking level MUST 是一等公民

模型目录 MUST 声明每个模型**支持**的思考级别（`off` / `low` / `medium` / `high`），
请求 MUST 能携带**本次期望的**思考级别，且宿主 MUST 把该级别映射成 provider 的原生参数后下发。

未设置思考级别的请求 MUST 与启用该能力之前**逐字节等价**（不下发任何 thinking 相关字段）。
provider 已知不支持思考级别、或该 provider **未收录在映射表内**时，MUST NOT 下发 thinking 字段，
但 MUST **告警**（点名模型 + 级别 + provider）—— 显式设了级别却被丢弃 MUST NOT 是静默的。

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

#### Scenario: provider 已知不支持 ⇒ 不下发但告警

- GIVEN 一个 provider 已知不支持思考级别
- WHEN 请求携带 `thinking_level = medium`
- THEN 请求体 MUST NOT 含 thinking 字段
- AND MUST NOT 因此失败
- AND MUST 产生一条**点名该 provider**的告警

#### Scenario: provider 未收录在映射表内 ⇒ 不下发但告警

- GIVEN 一个**不在映射表内**的 provider
- WHEN 请求携带 `thinking_level = medium`
- THEN 请求体 MUST NOT 含 thinking 字段
- AND MUST NOT 因此失败
- AND MUST 产生一条**点名该 provider**的告警

#### Scenario: 级别为 off ⇒ 不下发

- GIVEN 一个支持 `high` 的模型
- WHEN 请求携带 `thinking_level = off`
- THEN 请求体 MUST NOT 含 thinking 字段

### Requirement: 不被支持的思考级别 MUST 被可读拒绝

请求携带的思考级别若不在该模型声明的支持集合内，宿主 MUST **拒绝**该请求并给出**点名模型与级别**的
可读原因，MUST NOT 静默降级到其它级别。

拒绝原因 MUST 区分两种情形：**模型在目录中且声明了支持的级别**（⇒ 点名支持集合）与
**模型未收录、级别支持情况未知**（⇒ 点名「未收录」并给出可操作建议）。

#### Scenario: 已知不支持 ⇒ 点名支持集合

- GIVEN 一个模型只支持 `off` 与 `low`
- WHEN 请求携带 `thinking_level = high`
- THEN 请求 MUST 失败
- AND 失败原因 MUST 点名该模型、`high` 与它支持的级别集合

#### Scenario: 未收录 ⇒ 未知也拒绝（但信息可操作）

- GIVEN 一个**不在模型目录中**的模型名
- WHEN 请求携带 `thinking_level = high`
- THEN 请求 MUST 失败
- AND 失败原因 MUST 点名「该模型未收录、级别支持情况未知」
- AND 失败原因 MUST 给出可操作建议（补目录条目，或不设置思考级别）

#### Scenario: 不静默降级

- GIVEN 一个只支持 `off` 与 `low` 的模型
- WHEN 请求携带 `thinking_level = high`
- THEN 实际使用的级别 MUST NOT 是 `low`（降级等于把「更贵/更慢」的意图换成了别的）

### Requirement: 采样参数 MUST 按「请求覆盖 > 级别覆盖 > legacy 字段 > 模型默认」解析

同一参数被多处给出时，MUST 按固定优先级取值：**请求覆盖** > **级别覆盖** > **既有（legacy）参数字段**
> **模型默认**。未提供任何覆盖时 MUST 使用模型默认（口径与例外见下一段）。

「模型默认」档 MUST 来自模型目录的 **per-model 默认采样值**；本仓目录**未预置**该字段
（不编造厂商默认值 —— 目录里的 `max_output` 是**输出上限**、不是默认值）⇒ 该档当前**等价于
legacy 字段的默认值**。**未启用 thinking 且未给任何覆盖**的路径 MUST 保持**既有字段逐字**
（模型默认档**不**在该路径生效）—— 否则与「未设置思考级别 ⇒ 请求体逐字节等价」直接冲突。

设置思考级别 MUST 被文档化为「该级别的采样 profile 优先于既有参数字段」；若既有字段的值**不同于其
默认值**且级别覆盖生效，宿主 MUST **告警**（说明既有值已被级别 profile 覆盖、及如何保留它）。

#### Scenario: 级别覆盖生效

- GIVEN 一个模型在 `high` 级别声明了温度覆盖
- WHEN 请求携带 `thinking_level = high` 且**未**给请求覆盖
- THEN 实际温度 MUST 取该级别覆盖值

#### Scenario: 请求覆盖优先

- GIVEN 同一模型与级别
- WHEN 请求同时给出请求覆盖
- THEN 实际取值 MUST 为请求覆盖值

#### Scenario: legacy 字段低于级别覆盖且非默认 ⇒ 告警

- GIVEN 一个模型在 `high` 级别声明了温度覆盖，且请求的既有温度字段**不等于其默认值**
- WHEN 请求携带 `thinking_level = high` 且**未**给请求覆盖
- THEN 实际取值 MUST 为级别覆盖值
- AND MUST 产生一条告警，说明既有值已被覆盖及如何保留

### Requirement: 虚拟模型 MUST 经选择与派发两段生效

宿主 MUST 支持**虚拟模型**（一个用户可选择的模型名，映射到一组物理模型）。
当请求的模型名命中虚拟模型时，宿主 MUST 经既有的模型路由策略**选出物理模型**并**用该物理模型派发请求**。

未命中虚拟模型的请求 MUST 直接透传，路由 MUST NOT 改变其行为。
路由 MUST 记录**原因**：本期 MUST 支持「显式选择虚拟模型」与「直接使用物理模型」两种；
其余原因（同一轮的续轮 / 重试）MUST NOT 由实现**猜测**（它们是调用循环的概念），
MUST 留待调用方显式传入后启用。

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
- AND 路由原因 MUST 为「直接使用」

#### Scenario: 无可用候选 ⇒ 可读失败

- GIVEN 一个虚拟模型在当前上下文没有任何可用候选
- WHEN 请求使用该虚拟模型
- THEN 请求 MUST 以可读原因失败
- AND MUST NOT 静默回退到某个物理模型

### Requirement: 虚拟模型目录 MUST 在装配期整份校验

同一虚拟模型的候选物理模型若**能力不一致**（例如工具调用能力有有无之别），宿主 MUST **拒绝该虚拟条目**
并点名（能力在请求期可变 ⇒ 异质候选会把协议用错）。
虚拟 id 与物理 id 同名时 MUST 报**加载期错误**，MUST NOT 静默覆盖。

上述两类拒绝 MUST 在**装配期**（provider 链就绪时）判定，宿主 MUST **整份目录 fail-fast**
（**不部分装配**：一个坏条目挡住整份目录）⇒ 失败原因 MUST 点名全部问题条目。
provider **未宣告**能力的候选 MUST NOT 被判定为异质（未知 ≠ 不一致）。

#### Scenario: 候选能力不一致 ⇒ 拒绝该虚拟条目

- GIVEN 一个虚拟模型的两个候选在工具调用能力上一有一无
- WHEN 宿主装配该虚拟模型
- THEN 该虚拟条目 MUST 被拒绝
- AND 拒绝原因 MUST 点名该虚拟模型与能力差异

#### Scenario: 虚拟 id 与物理 id 冲突 ⇒ 加载期报错

- GIVEN 一个虚拟 id 与某个物理 id 同名
- WHEN 宿主装配模型目录
- THEN 装配 MUST 以可读错误失败
- AND MUST NOT 静默以任一方覆盖另一方

#### Scenario: 坏条目挡住整份目录（不部分装配）

- GIVEN 一份目录里既有合法条目也有一个坏条目
- WHEN 宿主装配该目录
- THEN 装配 MUST 失败（MUST NOT 只装合法的那些）
- AND 失败原因 MUST 点名全部问题条目

### Requirement: 实际物理模型 MUST 可观测

请求完成后，实际使用的物理模型 MUST 被记录到两处载体：
1. **assistant 消息** MUST 记录该物理模型；
2. **每轮的用量 entry**（会话文件里形状为 `{kind, provider, model, usage}` 的那类 entry）MUST 记录
   该物理模型与路由原因。

「模型切换」事件（切换时才写入的那类 entry）MUST NOT 被用作路由结果的载体 ——
切换发生时物理模型尚未产生。

未经过虚拟路由的请求**同样**记录物理模型（= 请求的模型名）。
若宿主**未装配**路由能力，则上述载体 MUST 与启用本能力之前**逐字等价**（不含模型字段）。

#### Scenario: assistant 消息记录物理模型

- GIVEN 一个经虚拟路由选中了物理模型 B 的请求
- WHEN 该轮 assistant 消息被构造
- THEN 该消息 MUST 记录物理模型 B

#### Scenario: 每轮用量 entry 记录物理模型与原因

- GIVEN 同一请求
- WHEN 该轮的用量 entry 被写入
- THEN 该 entry MUST 含物理模型与路由原因

#### Scenario: 未经过虚拟路由也记录

- GIVEN 一个直接使用物理模型 C 的请求
- WHEN 该轮 assistant 消息被构造
- THEN 该消息 MUST 记录物理模型 C

#### Scenario: 未装配路由能力 ⇒ 记录不变

- GIVEN 一个宿主**未装配**路由能力
- WHEN assistant 消息与用量 entry 被构造
- THEN 它们 MUST 与启用本能力之前逐字等价

### Requirement: 多模态输入 MUST 能构造图片内容块

消息 MUST 支持携带**内容块**（文本 / 图片）。当消息含图片内容块时，provider 请求 MUST 以该 provider 的
**多模态形态**下发图片；消息不含内容块时，请求 MUST 与启用本能力之前**逐字等价**。

图片 MUST 受**字节上限**约束（**至多 4.5 MiB 解码后原始字节**）：
以 data URL 形式给出的图片 MUST 按 base64 长度折算后判定；以远程 URL 形式给出的图片
MUST 豁免本地字节校验（本地无可计字节）。

像素尺寸 MUST NOT 由本地校验（交由 provider 判定，其拒绝 MUST 透传给调用方）。
超限 MUST 以**可读原因**拒绝，且原因 MUST 给出上限值与处理建议。

#### Scenario: 图片进入请求体

- GIVEN 一条含图片内容块的消息
- WHEN 宿主构造 provider 请求体
- THEN 请求体 MUST 含该 provider 的图片内容块形态

#### Scenario: 超字节上限被拒绝

- GIVEN 一条 data URL 形式的图片内容块，其折算后的原始字节**超过**上限
- WHEN 宿主构造 provider 请求体
- THEN 构造 MUST 以可读原因失败
- AND 该原因 MUST 给出上限值与处理建议

#### Scenario: 远程 URL 豁免本地字节校验

- GIVEN 一条以远程 URL 形式给出的图片内容块
- WHEN 宿主构造 provider 请求体
- THEN MUST NOT 因本地字节校验而失败

#### Scenario: 无内容块 ⇒ 请求不变

- GIVEN 一条不含内容块的消息
- WHEN 宿主构造 provider 请求体
- THEN 请求体 MUST 与启用本能力之前逐字等价

> **本版 = oracle 预审（REJECT）后的修订版**：补「未收录模型 ⇒ 未知」的裁剪场景、provider 映射缺失的
> 告警要求、采样的第四档（legacy 字段）、路由状态的载体（**每轮 usage entry**）与 entry 类型点名、
> direct 也记录物理模型、候选能力同质性、id 冲突、图片**字节**上限口径。
> （本段附于文末：openspec 的 delta 只取 `### Requirement:` 段，段首/段末的说明文字不会被归档进主 spec。）
>
> **2026-12-04 修订（critic 第 1 轮 B1）**：采样第 4 档「模型默认」原本与「未设置思考级别 ⇒
> 请求体逐字节等价」**互相矛盾**（两者不可同时成立）。本修订把第 4 档限定为
> 「目录预置 per-model 默认采样后才生效」，并明确**未启用路径保持 legacy 逐字** ——
> 保留更强的那条 MUST，代价是第 4 档当前**不改变任何行为**（目录不预置）。
