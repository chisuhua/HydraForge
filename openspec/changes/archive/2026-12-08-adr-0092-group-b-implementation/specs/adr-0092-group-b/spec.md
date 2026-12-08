# Spec — ADR-0092 组 B 的实施（B1 / B2 / B7）

## ADDED Requirements

### Requirement: 工具元数据 MUST 来自注册表，不得由调用点现造

任何把工具调用送到执行层的路径（命令侧、`node_executor`、无策略分支），
交给执行策略的 `ToolMetadata` MUST 来自 `IToolRegistry`；MUST NOT 在调用点构造。
注册表中查不到该工具时，MUST 拒绝执行并给出可读原因。

#### Scenario: 命令侧使用注册元数据

- GIVEN `session/fork` 已注册（真实标志：`requires_approval_in_agent = true`、
  `force_approval_always = false`、`category = StateModify`）
- WHEN 执行 `/fork` 命令
- THEN 策略 MUST 看到**注册表里的那份**标志位（而不是调用点现造的默认值）
- AND 该调用 MUST 进入审批判定（Agent 档下 `requires_approval_in_agent = true` ⇒ 需审批）

#### Scenario: 命令侧查不到注册元数据 ⇒ 拒绝

- GIVEN 命令侧要执行 `session/fork`，但该工具**不在**注册表中
- WHEN `/fork` 命令执行
- THEN MUST 拒绝执行
- AND MUST 返回点名该工具的 error 文本（含 `registry metadata`）

> ⚠️ **命令侧「被审批门拦住」的守卫边界**：真实 `/fork` 的 `force_approval_always = false`、
> category 是 `StateModify`（不是 WriteFile），所以在 `--yolo` 档下会放行 —— 这是正确语义。
> 因此**命令侧**的可判守卫是「查不到即拒」（上面第二条 Scenario）；
> 「元数据来自注册表且能驱动审批」由 `node_executor` 侧守卫证明（见下一条）。

#### Scenario: node_executor 使用注册元数据

- GIVEN 一个已注册工具，其 `force_approval_always = true`
- WHEN 该工具经 `node_executor` 的工具分发路径执行，且注入了 `approval_handler`
- THEN 策略 MUST 看到注册表里的 `approval` 字段
- AND 该调用 MUST 被审批门拦住

> ⚠️ **路径限定（2026-12-08，critic BLOCKER-2）**：本 Scenario 的守卫走的是
> **`approval_handler_` 分支**，不是 coordinator 分支。原因是既有的 `caller_layer` 缺失
> （`dispatch_to_tool` 从不设 `tool_ctx.caller_layer` ⇒ `ToolCoordinator` 的
> `parse_layer("")` 抛异常、layer check 先返回）⇒ **coordinator 分支今天到不了审批判定**，
> 无法作为「元数据来自注册表」的证据。该缺陷属既有问题，已登记在 proposal 的
> 「实施中发现的既有缺陷」表，另立项；本 Scenario **不**声称 coordinator 路径已可验。
>
> **判别力（review 后补）**：该守卫含一条 `ReadOnly + requires_approval_in_agent=false` 的工具，
> 断言它**放行**。若把 `dispatch_to_tool` 改回「现造 meta（category=Execute）」，
> 这条会红（现造 meta 的 `requires_approval_in_agent` 默认 `true` ⇒ 被拦）⇒
> 它能区分「meta 来自注册表」与「现造」，不是平凡满足的断言。

#### Scenario: 查不到元数据 ⇒ 拒绝

- GIVEN 一个未在注册表中的工具名
- WHEN 任何路径尝试执行它
- THEN MUST 拒绝执行
- AND MUST 给出点名该工具的可读原因

### Requirement: 无策略路径 MUST 按 D6 的闭合判定执行

既无 coordinator 也无 approval_handler 时，执行前 MUST 按 D6 判定，且判定 MUST
以实现为默认 `IExecutionPolicy` 或与之逐格等价的形式，MUST NOT 在 `node_executor`
里另写一套审批分支。判定按下表自上而下取首个命中，无命中即拒绝：

| # | 条件 | 结论 |
|---|---|---|
| 1 | `domain` 前缀 `mcp:` | 拒绝 |
| 2 | `force_approval_always` | 拒绝 |
| 3 | `exposure == kModelOnly` | 拒绝 |
| 4 | `category == ReadOnly` 且非 1/2/3 | 放行 |
| 5 | 其余（含 `WriteFile` / `StateModify` / 未知 category / `kHidden`） | 拒绝 |

#### Scenario: 内部 ReadOnly 放行

- GIVEN 一个 `category = ReadOnly`、`force_approval_always = false`、
  `domain` 非 `mcp:`、`exposure = kDirect` 的工具
- WHEN 在无策略路径上执行
- THEN MUST 放行

#### Scenario: 外部来源拒绝

- GIVEN 一个 `domain` 以 `mcp:` 开头的工具
- WHEN 在无策略路径上执行
- THEN MUST 拒绝（即使它是 `ReadOnly`）

#### Scenario: kModelOnly 拒绝

- GIVEN 一个 `exposure = kModelOnly` 且 `category = ReadOnly` 的工具
- WHEN 在无策略路径上执行
- THEN MUST 拒绝

#### Scenario: 非 ReadOnly 拒绝

- GIVEN 一个 `category = WriteFile` 且两审批标志皆 false 的工具
- WHEN 在无策略路径上执行
- THEN MUST 拒绝

### Requirement: `ToolMetadata::category` MUST 有 fail-safe 默认

`ToolMetadata::category` MUST 有默认值，且默认值 MUST NOT 是 `ReadOnly`
（默认必须落进 D6 的拒绝格）。

#### Scenario: 未初始化 category 落拒绝格

- GIVEN 一个只构造了 `name` 的 `ToolMetadata`（未设 `category`）
- WHEN 它在无策略路径上被执行
- THEN MUST 拒绝（不得因未定义值被当成 `ReadOnly`）
