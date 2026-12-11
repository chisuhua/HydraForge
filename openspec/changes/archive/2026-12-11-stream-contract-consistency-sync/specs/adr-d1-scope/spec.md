## MODIFIED Requirements

### Requirement: 文档 MUST NOT 把**目标契约**写成**当前保证**

`docs/specs/dsl.md` REQ-W4-001-B MUST **写实当前的脱敏现状**：
闸口**已落地**（2026-12-10）⇒ 文档 MUST 写成「**闸口 + best-effort**」并同时给出三条限定
（**跨块不保证** / **已流出不可撤回** / **终态仍进模型与落盘**）。
MUST NOT 出现未加限定语的目标性承诺（如「只保证单块内可判定的替换」—— 那是**假话**）；
⚠️ 也 MUST NOT 继续把「**当前流式路径不执行任何 redaction**」写成**现状**（该表述冻结于闸口落地**之前**，
现已被「闸口已落地 + best-effort」取代 ⇒ 继续沿用会把已解决的缺口说成未解决）。

ADR-0068 附录 A 的 `tool.execution.start` / `.end` / `.update` **三行** MUST 把 `session_id` 写进
**payload 栏**（不是只写在备注），并注明「**唯一位置 = `meta`**」+「**空则省略键**」；
⚠️ 「**两个位置 + 缺省语义差异 + 偏离 §决策 4**」的登记形态**已于 2026-12-10 消除**
⇒ 三行 MUST 改标「**已归一**」（只登记一行或漏标记 ⇒ 判据变红）。

#### Scenario: 现状被写实

- GIVEN 脱敏闸口**已落地**（2026-12-10）
- WHEN 检查 `docs/specs/dsl.md`
- THEN MUST 能读到「闸口已落地」与三条限定（跨块不保证 / 已流出不可撤回 / 终态仍外流）
- AND MUST NOT 把「当前流式路径不执行任何 redaction」写成**现状**（那是闸口落地**前**的表述）

#### Scenario: 目标契约被当成现状被拒

- GIVEN 有人把该段改回「只保证单块内可判定的替换」且**无**「目标契约」限定语
- WHEN 运行守卫
- THEN MUST 非零退出

#### Scenario: `session_id` 的位置口径唯一

- GIVEN ADR-0068 附录 A 的三个事件行
- WHEN 查找 `session_id` 的位置说明
- THEN MUST 只读到「**唯一位置 = `meta`**」+「**空则省略键**」
- AND MUST NOT 再读到「两个位置 + 缺省语义差异」作为**现状**（可作为**历史**说明存在）
