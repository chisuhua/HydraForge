# ADR 状态索引口径统一（`adr-index-audit-status-alignment`）

**来源**：`.rddf/improvements/adr-index-audit-status-alignment.md`（2026-12-09 修 ADR-0072 漂移时的同批发现）
**能力**：`adr-status-parsing`（新建）

## Why

同一批 ADR 的状态被三个工具各自解析，三份正则**历来不同**，导致同一份文档在两个视图里显示成不同状态：

| 缺口 | 实测后果（2026-12-09） |
|---|---|
| `adr_relationships.py` 缺 `📋\s*Audit` 分支 | 32 个审计文档在 `relationships.md` 里显示成其**父 ADR** 的状态（多为 `✅ Approved`）或 `Unknown` |
| `DATE_IN_STATUS` 要求日期后**紧跟** `)` | 状态行写成 `(2026-09-02 — 翻牌依据：…)` 时取不到日期 ⇒ 回退到别的行。实例：ADR-0072 显示 `2026-09-03`/`2026-09-04`，真正翻牌日是 `2026-09-02` |
| `doc_metrics.py` 用**字面** `✅ Approved` / `🟡 Partial` | 匹配不到 `✅ **Approved**` / `🟡 **Partial**` ⇒ ADR-0088 被记 🔍 Proposed、ADR-0072 被记 🔍 Proposed，污染 `active-status.md` 的计数 |

**另发现两处（本 change 一并修，同属「索引列 = 文件自身状态」这一条口径）**：

- `adr_relationships.py` 用 `startswith("## 状态")` 定位状态章节 ⇒ **`## 状态变更`**（历史列表）也被当成状态章节。
  实例：ADR-0085 的该列表首行是过期的「当前: 🔍 Proposed」，而文件头 `**状态**:` 与 tracking 注记都写 ✅ Approved
  ⇒ 索引与 `doc_metrics.py` 不一致。
- `relationships.md` 的「按状态统计」表没有 `📋 Audit` 行 ⇒ 修好解析后 32 个审计文档会被算成 `❓ Unknown`。

## What Changes

1. **裁决（作者，2026-12-09）**：索引列 = **文件自身状态**（选项 a），不是父 ADR 状态。
2. `adr_relationships.py`：
   - 补 `📋\s*\**\s*Audit` 分支 ⇒ 与 `adr_lint.py` 的 `STATUS_PATTERN` **逐分支等价**；
   - 状态章节标题改**精确匹配** `^##\s+(状态|Status)\s*$`（不再吞 `## 状态变更`）；
   - 无状态章节时回退文件头 `**状态**:` 字段（**只作回退** —— impl-scope 文档头部字段写的是父 ADR 状态）；
   - `DATE_IN_STATUS` 放宽为 `\((\d{4}-\d{2}-\d{2})(?!\d)`，并**优先取状态行自身**的日期；
   - 「按状态统计」表补 `📋 Audit` 行。
3. `doc_metrics.py`：6 条状态模式改**逐分支**容忍 `\**`（与另两个工具同一形态，不用合并式）。
4. **机判守卫**：新增 `tools/check_adr_status_parity.py`（逐文件对拍 + 7 标签白名单 + 两侧扫描集对账），
   注册 ctest `housekeeping_adr_status_parity`。
5. **文档口径**：`STATUS-GLOSSARY.md` 的 `📋 Audit` 行改为「按文件名模式」表述（原写「11 个」与实测 32 不符）；
   `active-status.md` 的 ADR 计数更新为工具实测值，并写明本次计数变化**来自工具修正、不是 ADR 变更**。
6. 提案收尾：`adr-index-audit-status-alignment` → `✅ SHIPPED`。

## Out of Scope

- ❌ **不改任何 ADR 正文**。两份审计文档（`adr-0073-impl-scope-audit.md` / `adr-0082-*-impl-scope.md`）
  首行声明 `📋 Partial` —— 它**不在 7 标签白名单**，两个工具都不匹配 ⇒ 仍会解析成其父状态或 `Unknown`。
  修它属改 ADR 正文，留独立工单。
- ❌ 不统一两侧的**扫描集**（`adr_relationships` 含 impl-scope 文档、`doc_metrics` 排除）—— 这是有意的，
  守卫只比对**共同文件**。
- ❌ 不把 `skill/` 子目录纳入 `relationships.md`（现状如此，属另一个面）。

## Acceptance Criteria

- [ ] `adr_relationships.py` 与 `adr_lint.py` 的 `STATUS_PATTERN` **逐分支等价**（7 个分支一一对应）。
- [ ] `relationships.md` 里 32 个审计文档的状态列 = `📋 Audit`（不再显示父 ADR 状态 / `Unknown`）。
- [ ] `relationships.md` 的日期列变化**逐行复核**过（实测 59 行）；ADR-0072 显示 `2026-09-02`。
- [ ] `doc_metrics.py` 与 `adr_relationships.py` 对**共同文件**的状态解析一致
      （`tools/check_adr_status_parity.py` 退出 0，实测 75 份 / 0 不一致）。
- [ ] `STATUS-GLOSSARY.md` 的 `📋 Audit` 数量描述与实测一致（不再写「11 个」）。
- [ ] `docs/active-status.md` 的 ADR 计数 = `doc_metrics.py` 实测值（65 / 11 / 11 / 1 / 2，共 90）。
- [ ] 负向对照：回退 `doc_metrics.py` 的字面模式 ⇒ 守卫报 ADR-0088 不一致；
      回退章节标题的精确匹配 ⇒ 守卫报 ADR-0085 不一致。两者均还原。
- [ ] 全量门禁零回归（根 ctest `-LE must_realllm`、examples、`adr_lint`、`docs_drift_audit` 0/0）。
