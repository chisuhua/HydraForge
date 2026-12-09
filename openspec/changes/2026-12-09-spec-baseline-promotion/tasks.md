# Tasks — Spec 基线提升

> 顺序即依赖顺序。T1 是前置（不改 gitignore，提升的产物不会入 git，等于白做）。

## T1 — `.gitignore` 与仓库面（前置）

- [ ] **T1.1** `.gitignore` 移除 `openspec/specs/`（**保留** `openspec/changes/archive/` 不动 —— 它靠 `git add -f` 入库，
      改它属独立议题）
- [ ] **T1.2** 确认现状基线并记录：`git ls-files openspec/specs | wc -l`（预期 **28**）、
      `ls openspec/specs | wc -l`（预期 **116**）、`find openspec/changes/archive -name spec.md -path "*/specs/*" | wc -l`（预期 **281**）
- [ ] **T1.3** 移除 ignore 后 `git status --short openspec/specs | wc -l` 记录**首次入 git 的数量**
      ⇒ 若一次涌入过大（> 200），先与作者确认「全量入库 vs 只入库生效面」再继续

## T2 — 回填 4 个近期能力（逐个「移回 + archive」，不手抄）

对每个 capability 重复 T2.1–T2.5（`<cap>` ∈ `phase4-mcp-client` / `pi17-thinking-level-entry` /
`phase4-session-ux-trust` / `compaction`）：

- [ ] **T2.1** `git status` 确认 `openspec/specs/` 干净（无未提交改动）
- [ ] **T2.2** `git mv openspec/changes/archive/<change> openspec/changes/<change>`
- [ ] **T2.3** `openspec validate <change> --strict` ⇒ 失败则**登记并 `git mv` 回去**（不改写历史 delta），继续下一个
- [ ] **T2.4** `openspec archive <change> --yes` ⇒ 核对产物：
      - `openspec/specs/<cap>/spec.md` 存在
      - **无** `## ADDED Requirements` / `## MODIFIED Requirements` 字样
      - **有** `## Purpose` + `## Requirements`
- [ ] **T2.5** `git add openspec/specs/<cap>/spec.md`（archive 目录仍用 `git add -f`，
      因为 `.gitignore:42` 仍忽略它）

**回填结果记录表**（实测填写，不留空）：

| capability | change | validate | archive | 生效 spec | 备注 |
|---|---|---|---|---|---|
| `phase4-mcp-client` | `2026-12-05-phase4-mcp-client` | | | | |
| `pi17-thinking-level-entry` | `2026-12-09-pi17-thinking-level-entry` | | | | |
| `phase4-session-ux-trust` | `2026-12-07-phase4-session-ux-trust` | | | | |
| `compaction` | （ADR-0079 v1.3 对应 change） | | | | |

## T3 — 守卫（阻止**新增**漂移，不追缴历史）

- [ ] **T3.1** 建 `tools/spec_baseline_allowlist.txt`：把 T2 **未**回填的 capability 全部登记，
      每行 `<capability> <归档 change> <原因>` ⇒ 当前规模预期 **277** 条
      （`281` 个 delta − 4 个已回填；同名 capability 需去重后按实际数写）
- [ ] **T3.2** 建 `tools/check_spec_baseline.py`：
      ① 扫 `openspec/changes/archive/**/specs/**/spec.md` 提取 capability 名
      ② 检查 `openspec/specs/<capability>/spec.md` 存在
      ③ 缺口 ∩ 豁免清单 = 空 ⇒ exit 0；非空 ⇒ 打印缺口 + 提示「新增能力必须走 `openspec archive`」并 exit 1
      ④ 输出固定打印「豁免 N 项 / 未豁免缺口 M 项」（**豁免规模必须可见**，防止清单变垃圾桶）
- [ ] **T3.3** 注册进 CTest 为 `housekeeping_spec_baseline`（仿 `housekeeping_known_defects` 的形态）
- [ ] **T3.4** **负向对照**：临时清空豁免清单 ⇒ 守卫必须报 **> 0** 项（证明不是空断言）；复原后必须绿

## T4 — 口径落点（三处，D7）

- [ ] **T4.1** `AGENTS.md` ship gate 增加两条：
      ① **archive 与生效 spec 的更新必须同 commit**（D6）
      ② 引用 spec 作评审论据前 MUST 先 `git ls-files openspec/specs | grep -c <capability>`；
      为 0 ⇒ 只能写 `## ADDED Requirements`，**不得**写 `## MODIFIED`（D7.1）
- [ ] **T4.2** 守卫报错文案里写清上述口径（违反时必然被读 —— D7.3）
- [ ] **T4.3** `openspec/` 下若有 README/说明，补「spec 提升」一节；无则跳过并在 tasks 里记「跳过（无该文件）」

## T5 — 门禁与收口

- [ ] **T5.1** `python3 tools/adr_lint.py` ✓
- [ ] **T5.2** `python3 tools/docs_drift_audit.py` = **0 DRIFT 0 WARNING**（基线即 0/0）
- [ ] **T5.3** `python3 tools/gen-improvement-index.py --check` ✓（103 份）
- [ ] **T5.4** `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter` **零回归**（基线 **340**）
- [ ] **T5.5** `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm` **零回归**（基线 **51**）
- [ ] **T5.6** `ctest --test-dir build-test -R housekeeping` **全绿**（基线 4 + 新增 1 = 5）
- [ ] **T5.7** `openspec validate 2026-12-09-spec-baseline-promotion --strict` ✓
- [ ] **T5.8** 归档本 change（**用 `openspec archive`，不手工 `git mv`** —— 否则本 change 自己就违反了它要建立的流程）
- [ ] **T5.9** commit 带 `[Reverse Indicator]` 五字段；**push 前问作者**

## 明确不做

- ❌ 不回填其余 277 个历史 delta（进豁免清单，见 T3.1）
- ❌ 不改 `openspec/changes/archive/` 的 gitignore 状态
- ❌ 不做 `rddf-status-governance` 的其余 5 项（与 `adr-index-audit-status-alignment` 合并处理）
- ❌ 不改任何生产代码
