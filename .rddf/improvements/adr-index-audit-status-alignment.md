# adr-index-audit-status-alignment

**优先级**: 🟢 P2 | **来源**: ADR-0072 漂移订正的同批发现（2026-12-09，oracle 复审要求「注释不算工单」）
**阶段**: 治理 / 文档工具 | **分类**: doc-tooling | **类型**: fix
**主题**: ADR 状态索引的三处口径互相矛盾 —— `📋 Audit` 分支缺失、日期列取错行、`doc_metrics.py` 不容忍 `**`

## Status: ✅ SHIPPED（2026-12-09，change `2026-12-09-adr-index-audit-status-alignment` 归档）

**裁决**：索引列 = **文件自身状态**（选项 a，作者 2026-12-09 拍板）。

**实施结果（含与提案的三处实测偏差）**：
- 缺口 1：`adr_relationships.py` 补 `📋\s*\**\s*Audit` 分支 ⇒ 与 `adr_lint.py` **逐分支等价**；
  `relationships.md` 状态列 **32 行**改为 `📋 Audit`（提案估 32 ✅）。⚠️ 实测其中
  **2 行来自审计文档状态章节的第二行**（`adr-0073` / `adr-0082` 首行写的是白名单外的 `📋 Partial`）——
  它们的**首行标签本身不合规**，修它属改 ADR 正文，未做（已写进 change 的 Out of Scope）。
- 缺口 1 附带（提案未列）：状态章节标题由 `startswith("## 状态")` 改**精确匹配** ——
  原式把 **`## 状态变更`** 也当状态章节，ADR-0085 因此被索引成 `🔍 Proposed`（文件头与 tracking 注记都是 ✅ Approved）；
  `relationships.md` 的「按状态统计」表补 `📋 Audit` 行（否则 32 份被算成 `❓ Unknown`）。
- 缺口 2：`DATE_IN_STATUS` 放宽 + **状态行自身日期优先** ⇒ 日期列变化 **59 行**（提案估 58），
  已逐行复核：53 行 `Unknown`→具体日期，6 行为既有日期被修正（ADR-0019 impl-scope / 0021 / 0068 / **0072 = 2026-09-02** / 0073 / 0075）。
- 缺口 3：`doc_metrics.py` 6 条模式逐分支容忍 `\**` ⇒ `✅ Approved 64→65`、`🟡 Partial 10→11`、`🔍 Proposed 13→11`
  （ADR-0088 `✅ **Approved**`、ADR-0072 `🟡 **Partial**` 此前被记成 🔍 Proposed）。
- **新增机判守卫** `tools/check_adr_status_parity.py`（ctest `housekeeping_adr_status_parity`）：
  逐文件对拍 75 份 / 0 不一致 + 7 标签白名单 + 两侧扫描集对账；两次负向对照实测变红并还原。
- ⚠️ **`active-status.md` 里没有「过渡态说明」可删**（提案 §What Changes 第 4 条假定它存在）——
  实测只有计数本身是错的；已改为工具实测值并写明「变化来自工具修正、不是 ADR 变更」。


## Why

2026-12-09 修 ADR-0072 漂移时，连带发现**三个工具对同一批 ADR 的状态/日期解析不一致**。
本提案只做口径统一，**不改任何 ADR 正文**。

### 缺口 1 — `tools/adr_relationships.py` 缺 `📋\s*Audit` 分支（与 `adr_lint.py` 不一致）

`tools/adr_relationships.py:36` 自己写着「与 `tools/adr_lint.py` 保持一致，确保两个工具对 ADR 解析结果一致」，
但两份正则**历来不同**：`adr_lint.py` 有 `📋\s*Audit` 分支，`adr_relationships.py` 没有。

后果（实测 2026-12-09）：

- `docs/adr/` 下 36 个 `*-impl-scope*.md` 审计文档，`## 状态` 段首行声明 **`📋 Audit` 的有 32 个**
  （另 `📋 Reserved` 2 + `🟡 Partial` 2）。
- 这 32 个在 `relationships.md` 里被解析成其**父 ADR** 的状态（它们的状态节第二行
  通常是「✅ Approved (audit 后保持)」—— 那是**父 ADR** 的状态说明，不是文件自身状态），
  个别（`adr-0082`）解析成 `Unknown`。
- 加上该分支会**恰好改动 32 行**索引。

### 缺口 2 — `DATE_IN_STATUS` 要求日期后紧跟 `)`

```python
DATE_IN_STATUS = re.compile(r"\((\d{4}-\d{2}-\d{2})\)")
```

ADR 的注释性状态行常写成 `(2026-09-02 — 翻牌依据：…)`（日期后是空格 + 破折号 + 说明）
⇒ 匹配不到 ⇒ 日期回退到「首个**含状态关键词**且带 `(YYYY-MM-DD)` 的行」。

后果实例（ADR-0072）：修复前日期取到 D4 行的 `2026-09-03`，修复后取到 D1 行的 `2026-09-04`，
而**真正的翻牌日**是状态行里的 `2026-09-02`。实测放宽该正则会改动 **58 行**索引。

### 缺口 3 — `tools/doc_metrics.py` 不容忍加粗

`tools/doc_metrics.py:31-33` 用的是**字面** `✅ Approved` / `🟡 Partial` / `🔍 Proposed`，
不容忍 `**`。而 ADR 里存在 `🟡 **Partial**` / `✅ **Approved**` 写法
⇒ 这些 ADR 被 `doc_metrics.py` 归到**错误状态**，进而污染 `docs/active-status.md` 的 ADR 计数口径。

**已发生的不一致**（2026-12-09 现状）：`relationships.md` 计数 = Approved 81 / Partial 15 / Proposed 9；
`active-status.md` 的计数由未修的 `doc_metrics.py` 产出 ⇒ **两者不一致**，且这份差异是**过渡态**。

## What Changes

1. **缺口 1**：先裁决口径，再决定实现 —— 二选一：
   - **(a) 索引列 = 文件自身状态** ⇒ 给 `adr_relationships.py` 补 `📋\s*Audit` 分支（改 32 行），
     并同步把 `STATUS-GLOSSARY.md:18` 的「11 个 `📋 Audit`」改成实测值（或改为「所有 `*-impl-scope*.md`」）。
   - **(b) 索引列 = 父 ADR 状态** ⇒ 保持现状，但**在 `relationships.md` 的表头/图例里写明**
     「审计文档显示其父 ADR 的状态」，并给 `adr_relationships.py` 加注释说明这是**有意**不一致。
   > ⚠️ 不能两边都不做 —— 现状是「代码声明要一致、实际不一致、文档又列了第三个数字（11）」。
2. **缺口 2**：放宽 `DATE_IN_STATUS` 为 `\((\d{4}-\d{2}-\d{2})`（去掉闭合 `)` 要求），
   并**逐行复核 58 行变化**确认都是「取到更接近翻牌日的日期」而非取到无关日期。
3. **缺口 3**：`doc_metrics.py` 的三条字面模式改为容忍 `\**`（与已修的
   `adr_lint.py` / `adr_relationships.py` 同一形态：**逐分支**加 `\**`，不要用合并式）。
4. **收口**：三处改完后重跑 `tools/adr_relationships.py` + `tools/doc_metrics.py`，
   确认 `relationships.md` 与 `active-status.md` 的 ADR 计数**一致**，并删掉
   `docs/active-status.md` 里的过渡态说明。

## Acceptance

- [ ] 缺口 1 的二选一裁决已记录，且（若选 a）`adr_relationships.py` 与 `adr_lint.py` 的
      `STATUS_PATTERN` **逐分支完全等价**（可写一个对拍测试：对同一批 ADR 两个工具解析结果必须相同）。
- [ ] `STATUS-GLOSSARY.md` 里 `📋 Audit` 的数量描述与实测一致（当前 11 vs 32 冲突）。
- [ ] 缺口 2 修后：`relationships.md` 的日期列变化 **逐行**复核过（预期 58 行），
      且 ADR-0072 的日期显示为 **2026-09-02**（真正的翻牌日）。
- [ ] 缺口 3 修后：`doc_metrics.py` 与 `adr_relationships.py` 对同一批 ADR 的
      **状态计数一致**（重跑两个工具比对）。
- [ ] `docs/active-status.md` 的过渡态说明已删除（两处口径已统一）。
- [ ] 全量门禁零回归（基线：根 340/340、examples 51/51、`adr_lint` ✓、`docs_drift_audit` 0/0）。

## Capabilities

本提案不涉及 Pi baseline 条目（纯仓库文档工具口径统一）。
间接影响：`docs/active-status.md` 的 ADR 计数可信度、`relationships.md` 的可读性。

## Impact

- **改动面**：2 个 Python 工具 + 1 份 glossary + 2 份生成物（`relationships.md` / `active-status.md`）。
  **无 C++ 改动、无 ABI 影响、无 PDK 同步**。
- **风险**：缺口 2 的 58 行日期变化需要逐行确认（若某行的「首个含状态关键词的行」正好带了无关日期，
  放宽后可能取到更差的值）⇒ AC 明确要求逐行复核。
- **成本**：约 **0.5–1 天**（裁决 + 实现 + 逐行复核）。
- **为什么不在 ADR-0072 漂移订正里做**：那次的 scope 是「D1 的 as-built 与状态陈述」，
  这三处是**独立的工具口径**问题；混在一起会让 diff 的因果不可读（oracle 2026-12-09 明确裁决可接受延后）。

## 关联

- **`rddf-status-governance`（🔴 OPEN，P0）—— 同族、不同面，建议同批做**：
  - 本提案管 **ADR 面**（`docs/adr/` + `adr_relationships.py` / `adr_lint.py` / `doc_metrics.py`）；
    `rddf-status-governance` 管 **improvement 面**（`.rddf/improvements/` + `gen-improvement-index.py`）。
  - **共享同一根因**：状态由文档自述、无机械校验（本仓已发生 ≥4 次 Pattern #10 drift）。
  - `rddf-status-governance` 经 2026-12-09 治理后**只剩 3 项**（词表裁决 / AGENTS 一条 / 出口规则成文）
    ⇒ 其「词表裁决」与本提案的「7 标签白名单 vs 实测」是**同一类裁决**（标签集合该多大）
    ⇒ 两件事一起裁一次，比各裁一次省一遍讨论。
  - ⚠️ 边界不可混：本提案**不改** `.rddf/improvements/` 的 Status 行；`rddf-status-governance` **不改** ADR 正文。
- `docs/adr/adr-0072-dsl-node-extensions.md` —— 缺口 2 的实例（日期 09-03 / 09-04 / 真正 09-02）
- `tools/adr_relationships.py` / `tools/adr_lint.py` / `tools/doc_metrics.py`
- `docs/adr-management/STATUS-GLOSSARY.md` —— 7 标签白名单 + `📋 Audit` 的「11 个」清单
- `docs/adr-management/relationships.md` —— 生成物（文件头明写「请勿手动编辑」）
- `.rddf/improvements/tool-execution-update-streaming.md` —— 同批发现的来源提案
