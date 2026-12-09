# adr-status-parsing Specification

## Purpose
TBD - created by archiving change 2026-12-09-adr-index-audit-status-alignment. Update Purpose after archive.

## Requirements

### Requirement: 状态解析在共同扫描集上 MUST 逐文件一致

`tools/adr_relationships.py` 与 `tools/doc_metrics.py` MUST 对被**两者共同扫描**的 ADR 文件
（即 `adr_relationships` 扫描集中**非** `*-impl-scope*` / `*-audit.md` 的部分）解析出**相同**的状态标签
（比较前 MUST 去掉 `*` 归一化）。

#### Scenario: 加粗写法不再导致分歧

- GIVEN 某 ADR 的状态行写成 `✅ **Approved**`
- WHEN 运行 `tools/check_adr_status_parity.py`
- THEN MUST 通过（两侧都解析为 `✅ Approved`）
- AND 若 `doc_metrics.py` 回退为字面 `✅ Approved`，THEN MUST 失败并点名该文件

#### Scenario: `## 状态变更` 不被当成状态章节

- GIVEN 某 ADR 用 `## 状态变更` 放历史列表（首行是过期状态），而文件头 `**状态**:` 写当前状态
- WHEN 运行对拍守卫
- THEN 两侧 MUST 一致地取文件头/`## 状态` 章节的当前状态
- AND 若把章节标题匹配回退为 `startswith("## 状态")`，THEN MUST 失败并点名该文件

### Requirement: 解析出的状态 MUST 属于 7 标签白名单

`adr_relationships.py` 解析出的状态 MUST ∈
`✅ Approved` / `🟡 Partial` / `❌ Not Implemented` / `⛔ Superseded` / `🔍 Proposed` /
`📋 Reserved` / `📋 Audit`。

#### Scenario: 合并式正则被拒

- GIVEN 有人把 `STATUS_PATTERN` 改成「emoji 组 × 状态词组」的合并式
- WHEN 运行 `tools/check_adr_status_parity.py`
- THEN MUST 失败（合并式会造出 `📋 Partial` 这类白名单外标签）

### Requirement: 两侧的「共同扫描集」大小 MUST 相等

对拍守卫 MUST 校验：`doc_metrics.py` 计入的 `docs/adr/` + 子目录 ADR 份数，
与 `adr_relationships.py` 扫描集中非 impl-scope 的份数**相等**（当前 75 份）。
不等 ⇒ MUST 失败（防止某一侧悄悄多扫/漏扫文件）。

#### Scenario: 漏扫被拦住

- GIVEN 有人给 `doc_metrics.EXCLUDE_PATTERNS` 多加一条，排除了某个正常 ADR
- WHEN 运行对拍守卫
- THEN MUST 报「文件集不一致」并给出两侧份数

### Requirement: 状态行日期 MUST 优先取状态行自身

`relationships.md` 的日期列 MUST 优先取该文件**状态行**括号内的 `YYYY-MM-DD`；
状态行不带日期时才回退到「首个含状态关键词且带日期的行」，最后回退文件头 `Date:` / `日期:`。

#### Scenario: 注释性状态行的日期被取到

- GIVEN 状态行写成 `🟡 **Partial** (2026-09-02 — 翻牌依据：…)`（日期后是空格 + 破折号）
- WHEN 运行 `tools/adr_relationships.py`
- THEN 该行日期 MUST 是 `2026-09-02`（MUST NOT 取到正文别处的日期）
