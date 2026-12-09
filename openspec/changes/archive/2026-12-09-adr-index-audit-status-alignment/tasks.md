# Tasks — ADR 状态索引口径统一

> 门禁目录：`build-test`（Python 工具无构建产物，改动即生效）。

## 1. 缺口 1 — `📋 Audit` 分支（D1）

- [x] 1.1 `tools/adr_relationships.py` 的 `STATUS_PATTERN` 补 `📋\s*\**\s*Audit` 分支，
      与 `tools/adr_lint.py` 逐分支等价（7 分支）。
- [x] 1.2 章节标题改精确匹配 `^##\s+(状态|Status)\s*$`；新增文件头字段回退（D2 三段优先级）。
- [x] 1.3 `relationships.md` 的「按状态统计」表补 `📋 Audit` 行（否则 32 份被算成 `❓ Unknown`）。

## 2. 缺口 2 — 日期（D3）

- [x] 2.1 `DATE_IN_STATUS` 放宽为 `\((\d{4}-\d{2}-\d{2})(?!\d)`。
- [x] 2.2 日期优先取**状态行自身**（`status_line_idx`），其次首个状态关键词行，最后 frontmatter。
- [x] 2.3 逐行复核日期列变化（实测 **59 行**）：其中 53 行由 `Unknown` 变为具体日期，
      6 行为既有日期被修正（ADR-0019 impl-scope / ADR-0021 / ADR-0068 / ADR-0072 / ADR-0073 / ADR-0075）。
      ADR-0072 = `2026-09-02`（真正翻牌日）✅

## 3. 缺口 3 — `doc_metrics.py` 容忍加粗（D4 的同源修）

- [x] 3.1 6 条状态模式改**逐分支** `\**` 容忍（不用合并式）。
- [x] 3.2 重跑：`✅ Approved 64→65`、`🟡 Partial 10→11`、`🔍 Proposed 13→11`
      （ADR-0088 `✅ **Approved**` → Approved；ADR-0072 `🟡 **Partial**` → Partial）。

## 4. 守卫（D4）

- [x] 4.1 新增 `tools/check_adr_status_parity.py`（逐文件对拍 + 7 标签白名单 + 扫描集对账）。
- [x] 4.2 注册 ctest `housekeeping_adr_status_parity`（`tests/CMakeLists.txt`）。
- [x] 4.3 负向对照（两次，均已还原）：
      - 回退 `doc_metrics.py` 的 `✅ Approved` 为字面式 ⇒ `✗ adr-0088 ... '✅ Approved' 与 '🔍 Proposed' 不一致`，rc=1；
      - 回退章节标题为 `startswith("## 状态")` ⇒ `✗ adr-0085 ... '🔍 Proposed' 与 '✅ Approved' 不一致`，rc=1。

## 5. 文档口径

- [x] 5.1 `docs/adr-management/STATUS-GLOSSARY.md`：`📋 Audit` 行改为按文件名模式表述（实测 32 个）；
      `📋 Reserved` 行补 2 份早期审计补充文档。
- [x] 5.2 `docs/active-status.md`：ADR 计数更新为 `90 / 65 Approved`（明细 65+11+11+1+2），
      并写明变化来自工具修正而非 ADR 变更；计数口径行补「两视图计数不可直接相减」的说明。
- [x] 5.3 重跑 `relationships.md` 生成器；`tools/doc_metrics.py` 与 `adr_relationships.py` 对共同文件一致。

## 6. 门禁

- [x] 6.1 `python3 tools/adr_lint.py` ✓
- [x] 6.2 `python3 tools/docs_drift_audit.py` → 0 DRIFT / 0 WARNING（含 Scenario 6 文档计数对账）
- [x] 6.3 `python3 tools/check_adr_status_parity.py` → 对拍 75 份 / 不一致 0 项
- [x] 6.4 根 `ctest -LE must_realllm`、examples 与 l2-evolution 零回归（见提交信息）
