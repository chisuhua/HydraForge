# rddf-status-vocabulary Specification

## Purpose
TBD - created by archiving change 2026-12-09-rddf-status-vocabulary. Update Purpose after archive.

## Requirements

### Requirement: 每份提案 MUST 恰好有一个状态行，且 token MUST 属于 8 类白名单

`.rddf/improvements/<name>.md` MUST 恰好含一行 `## Status:`；
该行 MUST 以 `## Status: <emoji> <token>` 形式出现，其中 `token` MUST 是以下 8 类之一：
`SHIPPED` / `PARTIAL` / `OPEN` / `BLOCKED` / `GATED` / `SUPERSEDED` / `CANCELLED` / `FUTURE-TRACKER`。
具体原因（何时、由哪个 change、为何不做）MUST 写在 token 之后的括号里，MUST NOT 造新 token。

#### Scenario: 合规的状态行

- GIVEN 某提案的状态行是 `## Status: ✅ SHIPPED（2026-12-09，change `X` 归档）`
- WHEN 运行 `tools/check_rddf_status.py`
- THEN MUST 通过（token `SHIPPED` 在白名单，emoji 与词绑定）

#### Scenario: 词表外的 token 被拒

- GIVEN 某提案的状态行是 `## Status: 🟡 PARTIAL-SHIPPED（…）`
- WHEN 运行 `tools/check_rddf_status.py`
- THEN MUST 失败并点名该文件
- AND 修复方式 MUST 是改成 `🟡 PARTIAL（partially shipped: …）`，MUST NOT 把 `PARTIAL-SHIPPED` 加进白名单

#### Scenario: 同词异符被拒

- GIVEN 两份提案分别写 `✅ CLOSED` 与 `⛔ CLOSED`
- WHEN 运行 `tools/check_rddf_status.py`
- THEN 两者 MUST 都被判为不合规（`CLOSED` 不在白名单）

### Requirement: 状态 emoji MUST 与词绑定

每个 token MUST 使用固定的 emoji：`✅ SHIPPED` / `🟡 PARTIAL` / `🔴 OPEN` / `⛔ BLOCKED` /
`⏸ GATED` / `⛔ SUPERSEDED` / `⛔ CANCELLED` / `🔍 FUTURE-TRACKER`。

#### Scenario: 词对但 emoji 错

- GIVEN 某提案写 `## Status: ⛔ SHIPPED（…）`
- WHEN 运行 `tools/check_rddf_status.py`
- THEN MUST 失败（`SHIPPED` 的 emoji 必须是 `✅`）

### Requirement: 索引 MUST 由脚本生成，且与提案文件一致

`.rddf/improvement-suggestions.md` 的索引段 MUST 由 `tools/gen-improvement-index.py` 生成，
`--check` MUST 通过（漂移即失败）。索引与守卫 MUST 从同一处取词表（`tools/rddf_status.py`）。

#### Scenario: 手工改索引被判为漂移

- GIVEN 有人手工把某提案的状态在索引里改掉
- WHEN 运行 `python3 tools/gen-improvement-index.py --check`
- THEN MUST 失败（索引与文件不一致）

#### Scenario: 词表只有一处定义

- GIVEN 有人往 `gen-improvement-index.py` 里加一个新 token
- WHEN 运行守卫与索引生成
- THEN 两者 MUST 从 `tools/rddf_status.py` 取词表 ⇒ 单一真源，MUST NOT 出现第二套口径

### Requirement: 归档 change 的同一 commit MUST 更新对应提案状态与索引

归档一个 change 时，若存在对应提案，该 commit MUST 同时更新其 `## Status` 行与
`.rddf/improvement-suggestions.md`；MUST NOT 留到后续 commit（否则 `git bisect` 无法把状态与 change 对应）。

#### Scenario: 归档提交里状态已翻牌

- GIVEN 一个 change 被 `openspec archive` 归档
- WHEN 查看该归档 commit
- THEN 对应提案的 `## Status` MUST 已是终态（`✅ SHIPPED` 等）
- AND 索引 MUST 与之一致

### Requirement: active change MUST 有明确出口

`openspec/changes/` 下不得长期存在无出口的 change：
已 ship 未归档的 MUST 转为提案 tracker；已决定不做的 MUST 归档并标 `CANCELLED`；
cooling-off 过后 30 天无动作的 MUST 标 `defer` 并移入 roadmap 附录。

#### Scenario: 无出口的 change 被清理

- GIVEN `ls -d openspec/changes/*/ | grep -v archive` 非空且其中某项已 ship
- WHEN 按出口规则处置
- THEN 该 change MUST 被 `openspec archive`（带 spec delta 时由它提升生效 spec）
- AND 若对应提案存在，其状态 MUST 同步更新
