# Spec — 持久化路径的 `~` 展开

## ADDED Requirements

### Requirement: 唯一实现

`~` 展开 MUST 只有一份实现（`src/common/utils/path_expansion.h::agenticdsl::expand_home_path`）；
`ChatSession` 与 `SessionManager` MUST 共用它，MUST NOT 各自维护一份。

#### Scenario: 两消费方行为一致

- GIVEN `HOME=/tmp/h`
- WHEN 分别以 `"~/sessions"` 构造 `SessionManager` 与 `ChatSession`
- THEN 两者的落盘根 MUST 都是 `/tmp/h/sessions`

### Requirement: SessionManager 展开 `~`

`SessionManager(dir)` MUST 在构造时把开头 `~` 展开为 `$HOME`；`dir()` MUST 返回展开后的路径。

#### Scenario: 构造即展开

- GIVEN `HOME=/tmp/h` 且 cwd 为任意目录
- WHEN 以 `"~/sessions"` 构造 `SessionManager` 并 `open("s1")`
- THEN `dir()` MUST 等于 `/tmp/h/sessions`
- AND `/tmp/h/sessions/s1.jsonl` MUST 存在
- AND cwd 下 MUST NOT 出现字面 `~` 目录

#### Scenario: 无 HOME 时不猜

- GIVEN `HOME` 未设置（或为空）
- WHEN 以 `"~/sessions"` 构造 `SessionManager`
- THEN `dir()` MUST 保持 `"~/sessions"` 字面值（不静默改写到其他位置）
