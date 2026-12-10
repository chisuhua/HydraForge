## ADDED Requirements

### Requirement: 「DSL 无事件路径」MUST 登记为**设计决定**，不是待补缺口

ADR-0072 v1.1 amendment §D3 覆盖矩阵 MUST 含「该路径应发事件吗」一列；
其中 DSL 无 coordinator / 无 bus / `dsl_call` 三行 MUST 为「**否**（设计决定，**非缺陷**）」，
并附决策理由（单点发射契约 / 事件的价值在跨会话观察 / 「无事件」≠「无观察」）。

`docs/specs/dsl.md` 的对应矩阵 MUST 同步同一决定与理由；ADR-0068 附录 A MUST 注明发射前提
（`bus != nullptr`），使读者不会把「无事件」读成事件缺失。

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

本 change MUST NOT 改动任何生产代码、事件发射点或载荷形状 —— 它只登记一个**决策**。
`tool.execution.*` 的发射前提 MUST 保持为 `bus != nullptr`。

#### Scenario: 零行为变更

- GIVEN 本能力已落地
- WHEN 运行既有事件与流式测试
- THEN MUST 全部通过且**零断言修改**（本 change 无代码改动）
