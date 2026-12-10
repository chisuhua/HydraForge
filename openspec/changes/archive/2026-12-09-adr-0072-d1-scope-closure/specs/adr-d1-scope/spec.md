# ADR D1 scope 收敛（adr-d1-scope）

## ADDED Requirements

### Requirement: `ToolResult` MUST 保持**终态值信封**属性（可拷贝 + 拷贝独立 + JSON round-trip + 不承载指针式所有权成员）

`ToolResult` MUST 保持可拷贝与可赋值（编译期 `static_assert(std::is_copy_constructible_v<ToolResult> &&
std::is_copy_assignable_v<ToolResult>)`）；两份拷贝 MUST **互不影响**（改副本不影响原对象）；
`to_json` → `from_json` MUST 往返等价；其成员 MUST NOT 出现 `shared_ptr` / `unique_ptr` / `IStreamHandle`
一类**指针式所有权成员**。

#### Scenario: 编译期可拷贝性可判别

- GIVEN `src/core/types/tool_result.h` 含一个 `std::unique_ptr<...>` 成员
- WHEN 编译 `tests/test_tool_result_value_semantics.cpp`
- THEN MUST **编译失败**（`static_assert` 触发）⇒ 证明该判据非空断言

#### Scenario: 拷贝独立性可判别

- GIVEN `ToolResult` 的成员被换成 `std::shared_ptr<IStreamHandle>` 一类共享成员
- WHEN 运行「拷贝 → **经该共享成员改写其指向对象** → 观察原对象」的用例
- THEN MUST 失败（原对象被影响）⇒ 证明该用例能发现新增的共享成员
- AND ⚠️ 只改 `ok` / `data` / `meta` 等既有字段**发现不了**新增共享成员 ⇒ 用例 MUST 经共享成员操作

#### Scenario: round-trip 等价

- GIVEN 任一 `ToolResult`
- WHEN 执行 `to_json` → `from_json`
- THEN 关键字段（`ok` / `data` / `meta` / 4 个 optional）MUST 等价

### Requirement: ADR 之间 MUST NOT 并存相反指令；旧指令每次出现 MUST 带取代标记

`docs/adr/adr-0060-agent-composition.md` 中**每一处** `stream_handle` 提及 MUST 带否定词
（`不得` / `不采用` / `禁止`）—— **MUST NOT** 以「该字面量不出现」为判据（否定句自然含它，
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

`docs/specs/dsl.md` REQ-W4-001-B MUST 明确写出「**当前流式路径不执行任何 redaction**」
（⇒ 单块内也不保证）。MUST NOT 出现未加「目标契约 / 实现落地后才成立」限定语的目标性承诺
（如「只保证单块内可判定的替换」）。ADR-0068 附录 A 的 `tool.execution.update` 行 MUST 把
`session_id` 写进 **payload 栏**（不是只写在备注），并注明**两个位置 + 缺省语义差异**。

#### Scenario: 现状被写实

- GIVEN 实现尚未落地 redaction
- WHEN 检查 `docs/specs/dsl.md`
- THEN MUST 能找到「当前流式路径不执行任何 redaction」字样 ⇒ 读者不会被误导为已有脱敏

#### Scenario: 目标契约被当成现状被拒

- GIVEN 有人把该段改回「只保证单块内可判定的替换」且**无**「目标契约」限定语
- WHEN 运行守卫
- THEN MUST 非零退出
