## Purpose

把「DSL 无 coordinator / 无 bus / `dsl_call` 三条路径**没有** `tool.execution.*` 事件」
从「未在决策层回答过的缺口」升级为「**明确的设计决定（非缺陷）**」——
避免后人反复把它读成「待补的覆盖面缺口」而重议。

**三条不可省略的边界**：
1. **不补发射** —— 「单点发射」是 ADR-0068 的核心契约（执行回路 MUST NOT 重复发射）；
   `NodeExecutor` 再发就成了两个发射点 ⇒ 要么重复（违反契约），要么引入仲裁机制。
2. **理由要写全** —— 事件的价值在**跨会话 / 跨进程**观察（审计 / 多订阅方 / TUI），
   DSL 单进程内的实时输出由 `stream_sink` 提供 ⇒ 事件不是唯一通道。
3. **零行为变更** —— 本能力只登记决策，不改任何生产代码 / 发射点 / 载荷形状；
   `tool.execution.*` 的发射前提仍是 `bus != nullptr`。

> 决策来源：change `2026-12-11-dsl-no-event-path-decision`（归档 2026-12-11）；
> 来源提案 `.rddf/improvements/tool-execution-event-contract-unification.md` 工作项 ②（③ 未开始）。

## Requirements

### Requirement: 「DSL 无事件路径」MUST 登记为**设计决定**，不是待补缺口

ADR-0072 v1.1 amendment §D3 覆盖矩阵 MUST 含「该路径应发事件吗」一列；
其中 DSL 无 coordinator / 无 bus / `dsl_call` 三行 MUST 为「**否**（设计决定，**非缺陷**）」，
并附决策理由（单点发射契约 / 事件的价值在跨会话观察 / 「无事件」≠「无观察」）。

`docs/specs/dsl.md` 的对应矩阵 MUST 同步同一决定与理由；ADR-0068 附录 A MUST 注明发射前提
（`bus != nullptr`），使读者不会把「无事件」读成事件缺失。

**守卫口径**：MUST 数**矩阵行**（`| DSL ...`）里的标注数，MUST NOT 数全文出现次数
—— 全文还含残留表里的同词，全文计数会掩盖「矩阵标注被删」的回归。

#### Scenario: 决策与理由在两份文档里都在

- GIVEN 阅读 ADR-0072 amendment §D3 与 `docs/specs/dsl.md` 的覆盖矩阵
- WHEN 查找「该路径应发事件吗」这一列
- THEN 两份文档 MUST 都给出「否（设计决定，非缺陷）」+ 理由，且 ADR MUST 提到「单点发射」

#### Scenario: 标注被删必须被判红

- GIVEN 有人把矩阵三行的「非缺陷」标注删掉（使它看起来又像待补缺口）
- WHEN 运行守卫
- THEN MUST 非零退出并点名缺失
- AND 空变异对照（不改动源码）MUST 保持通过

### Requirement: 本能力 MUST NOT 改变任何运行时行为

本能力 MUST NOT 改动任何生产代码、事件发射点或载荷形状 —— 它只登记一个**决策**。
`tool.execution.*` 的发射前提 MUST 保持为 `bus != nullptr`。

#### Scenario: 零行为变更

- GIVEN 本能力已落地
- WHEN 运行既有事件与流式测试
- THEN MUST 全部通过且**零断言修改**（本能力无代码改动）
