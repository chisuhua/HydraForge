# dsl-assert-jump Specification

## Purpose
TBD - created by archiving change 2026-12-09-fix-dsl-assert-jump-target. Update Purpose after archive.

## Requirements

### Requirement: 跳转目标 MUST 经空白规范化后解析

`process_jump` 从节点失败消息中解析跳转目标时，MUST 对 marker 之后的内容做首尾空白裁剪，
MUST NOT 依赖「消息里冒号后恰好有一个空格」这一格式假设。

#### Scenario: 消息含尾随空格时目标仍可解析

- GIVEN 节点执行器抛出的消息是 `Assert failed. Jumping to: /main/end`
- WHEN 调度器解析该消息
- THEN 目标 MUST 是 `/main/end`
- AND MUST NOT 是 `" /main/end"`（带前导空格）

#### Scenario: 目标不存在时的错误无双空格

- GIVEN `on_failure: "/main/nope"` 且该路径不存在
- WHEN 运行该图
- THEN 运行 MUST 失败
- AND 错误信息 MUST 含 `/main/nope`
- AND 错误信息 MUST 以 `Node not found in map: /main/nope` 的形式出现（MUST NOT 出现 `map:  /main/nope` 这类双空格）

### Requirement: `on_failure` 目标 MUST NOT 被当作初始根节点执行

`on_failure` 是**条件边**：它 MUST NOT 计入目标的 `in_degree`，
但 MUST 使目标在初始 root seeding 时被排除（除非该目标另因 `next` / `wait_for` 已有入度）。

#### Scenario: assert 通过时错误处理分支不执行

- GIVEN 图含 `check(assert, condition=true, on_failure=/main/handler, next=[/main/ok])`
- AND `/main/handler` 只有 `on_failure` 这一个"入边"
- WHEN 运行该图
- THEN `/main/handler` MUST NOT 出现在 trace 里
- AND `/main/ok` MUST 出现在 trace 里

#### Scenario: 错误处理分支不被提前执行

- GIVEN 图含 `check(assert, condition=false, on_failure=/main/handler, next=[/main/never])`
- WHEN 运行该图
- THEN `/main/handler` MUST 在 `check` 之后才出现在 trace 里
- AND `/main/handler` MUST NOT 出现在 `check` 之前

### Requirement: 跳转 MUST 定义短路集合，且 finalize MUST NOT 因其报未执行

跳转发生时，调度器 MUST 计算「被短路节点」集合 `skipped_`：
未执行、且**不可从跳转目标经 `next` 边到达**的节点。
`finalize` 判定未执行集合时 MUST 使用 `all − (executed ∪ skipped)`。

#### Scenario: 跳转后被绕过的节点不再导致 Unmet

- GIVEN `check(assert 假, on_failure=/main/end, next=[/main/never])`，`/main/end` 存在
- WHEN 运行该图
- THEN 运行 MUST 成功
- AND `/main/end` MUST 出现在 trace 里
- AND `/main/never` MUST NOT 出现在 trace 里
- AND 结果消息 MUST NOT 含 `Unmet dependencies or cycles`

#### Scenario: 未被跳转覆盖的断链仍报错

- GIVEN 图中存在既未执行、也不被任何跳转短路的节点
- WHEN 运行该图
- THEN 运行 MUST 失败
- AND 错误信息 MUST 含 `Unmet dependencies or cycles`
- AND 错误信息 MUST 点名该未执行节点

### Requirement: 短路 MUST 消费出边入度，汇合点 MUST 仍可执行

对每个被短路节点的出边（`next` 与 `wait_for` 依赖方），若对端未被短路，
MUST 递减其对端入度并在归零时入队；MUST NOT 因分支被短路而使汇合点永久不可达。

#### Scenario: 被短路分支的汇合点仍执行

- GIVEN `check(assert 假, on_failure=/main/handler, next=[/main/b])`，且 `/main/b → /main/join`、`/main/handler → /main/join`
- WHEN 运行该图
- THEN `/main/b` MUST NOT 出现在 trace 里
- AND `/main/join` MUST 出现在 trace 里
- AND 运行 MUST 成功

### Requirement: 短路状态 MUST 与 `executed` 同生命周期

`skipped_` MUST 在 YIELD 快照的序列化与恢复中与 `executed_` 一同保存与回填，
MUST NOT 因快照往返丢失而被重新判成未执行。

#### Scenario: 跳转后 YIELD 再恢复仍判成功

- GIVEN 一次 run 中先发生跳转（产生被短路节点），随后遇到 YIELD 暂停
- WHEN 恢复执行至结束
- THEN 运行结果 MUST NOT 含 `Unmet dependencies or cycles`

### Requirement: 非跳转路径行为 MUST 保持不变

未发生跳转的图 MUST 与改动前行为一致：`assert` 通过时按 `next` 前进，
未执行节点仍严格报 `Unmet`，`fork` / `join` / `YIELD` / `generate_subgraph` 语义不变。

#### Scenario: assert 通过时仍走 next

- GIVEN `check(assert, condition=true, next=[/main/ok])`，`/main/ok → /main/end`
- WHEN 运行该图
- THEN 运行 MUST 成功
- AND trace MUST 依次含 `/main/check`、`/main/ok`、`/main/end`
- AND `assert` 相关既有测试 MUST 零回归
