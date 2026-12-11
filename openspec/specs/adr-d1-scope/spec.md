# adr-d1-scope Specification

## Purpose

把 [ADR-0072 v1.1 amendment](../../../docs/adr/adr-0072-amendment-d1-scope.md)（✅ Approved 2026-12-10）的
三项可机判约束固化成**生效契约**：

1. **`ToolResult` 是终态值信封** —— 可拷贝、拷贝独立、JSON round-trip、**不承载指针式所有权成员**
   （D1）。语义层守卫 = `tests/test_tool_result_value_semantics.cpp`；文本层 = `scripts/check-adr0072-d1-scope.sh` 判据 ①。
2. **ADR 之间不得并存相反指令** —— 否定句合法、肯定句复活必拒、旧事件名每次出现带取代标记、
   amendment 指针不得悬空（D5）。
3. **不得把目标契约写成当前保证** —— 流式路径**当前零 redaction** 必须写实；`session_id` 两位置 +
   缺省语义差异 + 「偏离 §决策 4」标记必须登记（D3 / D4）。

> **分层职责（不要越界宣称）**：语义层守「**已枚举成员的**类型」，文本层守「头文件里**任何位置**的指针形态」。
> 枚举式白名单**覆盖不到新增成员**（C++ 无反射，实测确认）⇒ 两层互补、缺一不可。
> 逐项裁决理由与代价见 amendment 的 §决策 / §后果 / 代价。

## Requirements

### Requirement: `ToolResult` MUST 保持**终态值信封**属性（可拷贝 + 拷贝独立 + JSON round-trip + 不承载指针式所有权成员）

`ToolResult` MUST 保持可拷贝与可赋值（编译期 `static_assert(std::is_copy_constructible_v<ToolResult> &&
std::is_copy_assignable_v<ToolResult>)`）；两份拷贝 MUST **互不影响**（改副本不影响原对象）；
`to_json` → `from_json` MUST 往返等价；其成员 MUST NOT 出现 `shared_ptr` / `unique_ptr` / `IStreamHandle`
一类**指针式所有权成员**。

#### Scenario: 编译期可拷贝性可判别

- GIVEN `src/core/types/tool_result.h` 含一个 `std::unique_ptr<...>` 成员
- WHEN 编译 `tests/test_tool_result_value_semantics.cpp`
- THEN MUST **编译失败**（`static_assert` 触发）⇒ 证明该判据非空断言

#### Scenario: 拷贝独立性可判别（**仅限既有成员被改成共享**）

> ⚠️ **2026-12-10 修订（与归档 delta 的差异已如实记录）**：归档时的原始 delta 写的是
> 「注入 `std::shared_ptr` 成员 ⇒ 拷贝独立性用例 MUST 失败 ⇒ 证明该用例能发现**新增**共享成员」。
> **该断言实测不成立**：`ToolResult` 今日无共享成员可「经它操作」，且新增成员**不在**枚举式白名单里
> ⇒ 注入 `std::shared_ptr<int> 新成员` 后，语义层 3 个用例**全部仍绿**（实测确认）。
> ⇒ 本条按实测改写；**新增指针成员由文本层判据 ① 兜住**（见下一条 Scenario），两层互补。

- GIVEN `ToolResult` 的**已枚举成员**（如 `metadata`）被换成 `std::shared_ptr<...>`
- WHEN 编译含成员类型白名单的 `tests/test_tool_result_value_semantics.cpp`
- THEN MUST **编译失败**（白名单 `static_assert` 触发）⇒ 证明白名单对该形态非空断言
- AND 运行「拷贝 → **经该共享成员改写其指向对象** → 观察原对象」的用例，MUST 观察到原对象被影响
  ⇒ 证明「拷贝独立性」用例只覆盖**被真正触碰到的共享字段**，**不能**单独证明「新增共享成员会被发现」

#### Scenario: **新增**指针成员由文本层发现（语义层覆盖不到）

- GIVEN 有人往 `ToolResult` 里加一个**新的** `std::shared_ptr<...>` / `std::unique_ptr<...>` 成员
  （它不在白名单的枚举清单里 ⇒ 语义层与该白名单**都不触发**）
- WHEN 运行 `scripts/check-adr0072-d1-scope.sh` 判据 ①
- THEN MUST 非零退出并点名 `src/core/types/tool_result.h`
- AND ⚠️ 本判据是**词法**层：`using P = std::shared_ptr<int>;` 一类别名可绕过 ⇒ 两层只互补，无一可省

#### Scenario: round-trip 等价

- GIVEN 任一 `ToolResult`
- WHEN 执行 `to_json` → `from_json`
- THEN 关键字段（`ok` / `data` / `meta` / 4 个 optional）MUST 等价

### Requirement: ADR 之间 MUST NOT 并存相反指令；旧指令每次出现 MUST 带取代标记

`docs/adr/adr-0060-agent-composition.md` 中**每一处** `stream_handle` 提及 MUST 带否定词
（`不得` / `不采用` / `禁止` / `不可`），且该否定词 MUST 出现在**该次提及前 ≤ 30 字**内
（整行任意位置的否定词**不能**替这处提及代持）—— **MUST NOT** 以「该字面量不出现」为判据（否定句自然含它，
按字面量不存在判会确定性变红）。旧事件名 `tool.execution.stream.chunk` 在任何 ADR 中的每次出现
MUST 带「已被取代 / superseded」标记；ADR-0072 §影响范围 的旧 `stream_handle` 路径标注 MUST 带订正标记。
ADR-0072 §D1 MUST 含「不采用」字样，且其指向的 amendment 文件 MUST 实际存在。

#### Scenario: 否定句合法

- GIVEN ADR-0060 写「**不得**在 `call_tool` 返回值上再加 `stream_handle` 一类字段」
- WHEN 运行守卫
- THEN MUST 通过（该行带否定词）

#### Scenario: 肯定句复活被拒

- GIVEN 有人把 ADR-0060 那句改回「可以在 `call_tool` 返回值上加 `stream_handle` 字段」
- WHEN 运行守卫
- THEN MUST 非零退出并点名该文件

#### Scenario: 有意的历史说明不被误伤

- GIVEN ADR-0072 附录 A 保留一处旧事件名，但**紧邻**标了「已被取代」
- WHEN 运行守卫
- THEN MUST 通过（判据是「每次出现带取代标记」，不是「字面量为零」）

#### Scenario: 指针悬空被拒

- GIVEN ADR-0072 §D1 的 amendment 指针指向的文件被删/改名
- WHEN 运行守卫
- THEN MUST 非零退出（锚点无效）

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
