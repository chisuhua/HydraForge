# rddf 状态词表闭合 + 机械守卫（`rddf-status-governance` 剩余 3 项）

**来源**：`.rddf/improvements/rddf-status-governance.md`（2026-12-09 治理后剩余范围）
**能力**：`rddf-status-vocabulary`（新建）

## Why

提案原有 6 项，2026-12-09 治理核对后 **4 项已完成**（唯一 Status 行 / 索引脚本 / active change 归零 / spec 基线），
只剩 3 件事。其中第 1 项是**政策裁决**，本轮已由作者拍板：**收紧到 8 类**。

实测证据（`python3` 扫 105 份提案）：

- 实际在用 **11 种**标记，而非提案声明的 8 类；
- **同一个词带相反符号**：`✅ CLOSED`（2 份）与 `⛔ CLOSED`（1 份）；
- 词表外的 4 类各只有 1–2 份，且语义都能用 8 类 + 括号原因表达：
  `PARTIAL-SHIPPED`（部分 ship）、`CLOSED`（裁决不做）、`DESCOPED`（超范围）、
  `FUTURE-CHANGE-TRACKER`（提案里写的名字是 `FUTURE-TRACKER`，两者不一致）。

**后果**：`gen-improvement-index.py` 只能按字符串计数，同词异符会让「状态可信」这件事继续依赖人的记忆。

**另两个缺口**（提案第 4、5 项）：

- `AGENTS.md` 没有「archive 同 commit 必须更新 improvement 状态与索引」的规则 ——
  2026-12-09 已落地的只是「archive 与**生效 spec** 同 commit」，那是**另一个面**；
- `openspec/changes/` 现在 active = 0（症状已消），但**出口规则没成文** ⇒ 下一个无出口 change 会重演。

## What Changes

1. **词表闭合到 8 类 + 词↔emoji 绑定**：
   `✅ SHIPPED` / `🟡 PARTIAL` / `🔴 OPEN` / `⛔ BLOCKED` / `⏸ GATED` / `⛔ SUPERSEDED` /
   `⛔ CANCELLED` / `🔍 FUTURE-TRACKER`。原因一律写进括号（如 `⛔ CANCELLED（descoped: Phase 7c）`）。
   迁移 7 份文件：`PARTIAL-SHIPPED`→`PARTIAL`（2）、`CLOSED`→`CANCELLED` 或 `SHIPPED`（3）、
   `DESCOPED`→`CANCELLED`（1）、`FUTURE-CHANGE-TRACKER`→`FUTURE-TRACKER`（1）。
2. **唯一真源**：新增 `tools/rddf_status.py`（词表 + 解析 + emoji 绑定），
   `tools/gen-improvement-index.py` 改为从它取词表（消除第二套口径）。
3. **机械守卫**：新增 `tools/check_rddf_status.py`（校验唯一 Status 行 / token 在白名单 / emoji 与词绑定），
   与索引同步检查一起注册 CTest（`housekeeping_rddf_status` + `housekeeping_improvement_index`）。
4. **`AGENTS.md` 两条规则**：① archive 同 commit 更新 improvement 状态与索引（与「生效 spec 同 commit」并列可分）；
   ② active change 出口规则（已 ship 不 archive → 转 tracker；已关闭 → archive；cooling-off 过 30 天无动作 → defer）。
5. **提案收尾**：`rddf-status-governance` → `✅ SHIPPED`。

## Out of Scope

- ❌ 不改 `.rddf/improvements/` 之外的状态面（ADR 面属 `adr-index-audit-status-alignment`）。
- ❌ 不追缴历史提案的**内容**正确性（只统一状态标记）。
- ❌ 不引入状态变更审计日志（`## Status` 行的历史仍靠 git）。

## Acceptance Criteria

- [ ] `grep -c '^## Status:' .rddf/improvements/*.md` 每文件 = 1（105/105）。
- [ ] 每份提案的 token ∈ 8 类白名单，且 emoji 与词绑定（`check_rddf_status.py` exit 0）。
- [ ] 词表外的旧标记（`PARTIAL-SHIPPED` / `CLOSED` / `DESCOPED` / `FUTURE-CHANGE-TRACKER`）**零残留**。
- [ ] `gen-improvement-index.py --check` 通过，且其词表来自 `tools/rddf_status.py`（单一真源）。
- [ ] 负向对照：注入一个非法 token ⇒ `check_rddf_status.py` exit 1 且 CTest 变红。
- [ ] `AGENTS.md` 含两条规则，且「improvement 状态同 commit」与「生效 spec 同 commit」**并列可分**。
- [ ] 门禁：core 341 · examples 51 · housekeeping 5→7 · `adr_lint` · `docs_drift_audit` · `check_spec_baseline`。

## Impact

- **改动面**：`.rddf/improvements/`（7 份状态行）+ `tools/rddf_status.py`（新）+ `tools/check_rddf_status.py`（新）
  + `tools/gen-improvement-index.py`（取词表）+ `tests/CMakeLists.txt`（2 个 CTest）+ `AGENTS.md`（2 条规则）
  + `rddf-status-governance.md`（收尾）。**不改生产代码**。
- **风险**：改 7 份状态行会让索引 diff 变大（可接受，一次性的）；`gen-improvement-index.py` 改词表来源后
  若解析行为变化会导致索引漂移（用 `--check` 与逐项对照兜底）。
- **估时**：0.5 天。
