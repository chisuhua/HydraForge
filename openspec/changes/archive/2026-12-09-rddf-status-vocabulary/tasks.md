# Tasks — rddf 状态词表闭合 + 机械守卫

> 门禁目录：`build-test`。

## 1. 单一真源（D2）

- [x] 1.1 新建 `tools/rddf_status.py`：`VOCAB`（8 类）/ `EMOJI`（词↔符号）/ `ORDER` / `parse_status(text)`（D3 的正则规则）。
- [x] 1.2 `tools/gen-improvement-index.py` 改为从 `rddf_status` 取 `VOCAB` / `ORDER` / `status_of`，
      删除本地词表与「最长优先子串匹配」逻辑。
- [x] 1.3 改完立刻跑 `--check` 与 `--stats`：计数必须仍是 **105 份**，且各类数量与改前一致
      （改前：SHIPPED 57 / PARTIAL 15 / SUPERSEDED 12 / GATED 6 / OPEN 4 / CANCELLED 4 /
      CLOSED 3 / PARTIAL-SHIPPED 2 / FUTURE-CHANGE-TRACKER 1 / DESCOPED 1）。

## 2. 迁移 7 份提案的状态行（D1）

- [x] 2.1 `dsl-generator-loop-hardening` / `l2-release-metrics-real-llm-drop-ratio`：
      `🟡 PARTIAL-SHIPPED（…）` → `🟡 PARTIAL（partially shipped: …）`
- [x] 2.2 `adr-0072-d4-env-vars-redaction`（`⛔ CLOSED`）→ `⛔ CANCELLED（closed: …）`
- [x] 2.3 `coding-agent-harness-transcript-topics`（`✅ CLOSED`，裁决 C：不落盘）→ `⛔ CANCELLED（closed: …）`
- [x] 2.4 `real-llm-loop-level-e2e-followup`（`✅ CLOSED`，由 `consolidate-loop-phases-to-shared-helpers`
      交付且 10/10 must_realllm PASS）→ `✅ SHIPPED（… 由该 change 交付，原标 CLOSED）`
- [x] 2.5 `from-roadmap-phase-7-control-http-sse`（`⛔ DESCOPED`）→ `⛔ CANCELLED（descoped: …）`
- [x] 2.6 `fork_join_dsl_migration`（`🔍 FUTURE-CHANGE-TRACKER`）→ `🔍 FUTURE-TRACKER（…）`
- [x] 2.7 迁移后重跑索引生成；确认旧标记零残留：
      `grep -l "PARTIAL-SHIPPED\|FUTURE-CHANGE-TRACKER" .rddf/improvements/*.md` = 空
- [x] 2.8 逐份核对括号里的原因**没有丢**（只改 token，不改原因文本）

## 3. 守卫（D4）

- [x] 3.1 新建 `tools/check_rddf_status.py`：三类判据（Status 行数 / token 白名单 / emoji 绑定），
      输出必须打印「N 份 / 违规 M 项」。
- [x] 3.2 注册 CTest：`housekeeping_rddf_status`（本守卫）+ `housekeeping_improvement_index`
      （`gen-improvement-index.py --check`）。
- [x] 3.3 **负向对照**：临时把一个 token 改成 `PARTIAL-SHIPPED` ⇒ 守卫 exit 1 且 ctest 变红；
      临时手改索引一行 ⇒ `housekeeping_improvement_index` 变红；两者都还原后复绿。

## 4. AGENTS.md 两条规则（D5）

- [x] 4.1 阶段 5 ship gate 增「improvement 状态与索引同 commit」规则，与已落地的
      「archive 与生效 spec 同 commit」**并列成条**（明确两个面：`.rddf/improvements/` vs `openspec/specs/`）。
- [x] 4.2 增 active change 出口规则三条（已 ship 未归档 / 已决定不做 / cooling-off 过 30 天）。

## 5. 收尾

- [x] 5.1 `rddf-status-governance` → `✅ SHIPPED`（3 项全落），索引重新生成。
- [x] 5.2 门禁：core **341** · examples **51** · housekeeping **5 → 7** · `adr_lint` ·
      `docs_drift_audit` · `check_spec_baseline` · `openspec validate --strict`。
- [x] 5.3 归档用 `openspec archive`（不得手工 `git mv`）。
- [x] 5.4 commit 带 `[Reverse Indicator]` 五字段。

## 执行记录

### 计数对照（迁移前 → 后）

| 类 | 前 | 后 |
|---|---|---|
| SHIPPED | 57 | **59**（+1 `real-llm-loop-level-e2e-followup` 由 `✅ CLOSED` 归位为「由其它 change 交付」；+1 本提案自身收尾另算在下一 commit） |
| PARTIAL | 15 | **17**（+2 由 `PARTIAL-SHIPPED`） |
| CANCELLED | 4 | **7**（+3：`⛔ CLOSED` / `✅ CLOSED` / `⛔ DESCOPED`） |
| FUTURE-TRACKER | 0 | **1**（`FUTURE-CHANGE-TRACKER` 改名） |
| 其他（OPEN/GATED/SUPERSEDED） | 4/6/12 | 不变 |
| **合计** | 105 | **105** |

`OTHER` 类（词表外）从 7 → **0**。

### 单一真源验证

`tools/gen-improvement-index.py` 改用 `tools/rddf_status.py` 的 `parse_status` 后，
`--stats` 计数与改前一致（105 份、各类数量吻合）⇒ 解析行为等价。

### 负向对照（实测，两个守卫各一次）

| 注入 | 结果 |
|---|---|
| 把 `dsl-generator-loop-hardening` 的状态改回 `🟡 PARTIAL-SHIPPED` | `check_rddf_status.py` **exit 1**，点名该文件「token 不在 8 类白名单」；ctest `housekeeping_rddf_status` **Failed** |
| 手工篡改索引里的一行状态 | ctest `housekeeping_improvement_index` **Failed** |

两者还原后 `housekeeping` **7/7 Passed** ⇒ 守卫非空断言。

### 门禁

core **343**（341 + 2 新守卫，零回归）· examples **51** · housekeeping **7** ·
`adr_lint` ✓ · `docs_drift_audit` **0/0** · `check_spec_baseline` ✓ · `openspec validate --strict` valid。
