# Spec 基线提升（rddf-status-governance 1a）

## Why

**「生效 spec」在本仓事实上不存在。** 三条实测（2026-12-09）：

```
.gitignore:44                     openspec/specs/
git ls-files openspec/specs | wc -l        → 28   （全是历史遗留，force-add 的）
ls openspec/specs | wc -l                  → 116
find openspec/changes/archive -name spec.md -path "*/specs/*" | wc -l → 281
```

**已 ship 并归档的能力，其规范文本没有被提升为「生效契约」**：

| 能力 | `openspec/specs/` 有无目录 | 是否 tracked |
|---|---|---|
| `phase4-mcp-client`（2026-12-05 归档） | **0** | **0** |
| `pi17-thinking-level-entry`（2026-12-09 归档） | **0** | **0** |
| `phase4-session-ux-trust`（2026-12-08 归档） | **0** | **0** |
| `compaction`（ADR-0079 v1.3） | **0** | **0** |

⇒ 其**唯一**规范文本只活在 `openspec/changes/archive/<change>/specs/**/spec.md` 里。

**为什么这不是「文本丢了」**：`openspec/changes/archive/` 也在 `.gitignore:42`，但**实测 485 个文件是 tracked**（靠 `git add -f` 强制入库）⇒ archive 里的 delta **在 git 里、可复现**。
**真正的缺口是「没有生效面」**：

1. **`openspec validate` / `--strict` 找不到基线** —— 新 change 若对已 ship 能力写 `## MODIFIED Requirements`，
   基线 spec 不存在 ⇒ 校验要么报错、要么把 delta 当成全新 Requirement（静默改写语义）。
2. **评审论据可以是伪前提** —— 任何人都能声称「spec 已锁死 X」，而 verify 它的唯一方式是从 archive 里翻出原始 delta；
   本仓已实际发生（`2026-12-07` critic 抓到一例，见 `tool-registry-read-safety` 的审查落盘 `5b536b87`）。
3. **机制其实存在但被绕过** —— `openspec archive --help` 明写「Archive a completed change and **update main specs**」
   （CLI 1.14.3）⇒ CLI **会**提升。实际归档却走的是手工 `git mv`（提交信息形式统一为
   `chore(openspec): 归档 <name>（5 文件完整…）`）⇒ **提升从未被触发**。

⇒ 本 change 只做这一件事：**让「归档 ⇒ 生效 spec」这一步真的发生，并进入 git**。
它是 `rddf-status-governance`（P0）的第 6 项，独立立项是因为它**阻塞其它一切**：
不修它，后续任何 change 的 `MODIFIED` 都没有可校验的基线。

## What Changes

1. **`.gitignore` 移除 `openspec/specs/`**（保留 `openspec/changes/archive/` 的忽略不动 —— 那条属另一议题，
   且 archive 已靠 `git add -f` 入库）。
2. **归档路径统一走 `openspec archive`**，不再手工 `git mv`；对 `--skip-specs` 施加显式约束：
   **只允许基础设施 / 纯文档 change**，且必须在 proposal 里写明「该能力无生效 spec」。
3. **回填近期能力**（只做「已 ship 且被后续 change 依赖」的那批，**不追全部 281 个**）：
   优先 `phase4-mcp-client` / `pi17-thinking-level-entry` / `phase4-session-ux-trust` / `compaction`
   （即本季度刚 ship、最可能被下一步引用的 4 个）。
4. **加机械守卫**：`tools/docs_drift_audit.py` 或新脚本检查
   「`openspec/changes/archive/**/specs/**/spec.md` 里的 capability 名 ⇒ `openspec/specs/<capability>/spec.md` 必须存在」，
   缺口按**显式豁免清单**放行（避免 281 个一次性全红）。
5. **口径写进 `prompts`/`AGENTS.md`**：引用 spec 作评审论据前 MUST 先
   `git ls-files openspec/specs | grep -c <capability>`；为 0 ⇒ 只能写 `## ADDED Requirements`，**不得**写 `## MODIFIED`。

## 明确不做（范围边界）

- ❌ 不一次性回填 **127** 个历史能力（工作量与收益不成比例，且多数能力已无后续引用）。
  > ⚠️ **初稿写的是 277，实测订正为 127**：277 是按「281 个 delta 文件 − 4 个回填」粗算，
  > 但**同名 capability 有多个 delta**；去重后 archive 里共 **245** 个 capability、
  > **118** 个已有生效 spec、**缺口 127 个**（见 tasks.md 执行记录 T2 实测 ①）。
- ❌ 不改 `openspec/changes/archive/` 的 gitignore 状态（485 文件已 tracked，改它属独立议题）。
- ❌ 不动 `rddf-status-governance` 的其余 5 项（状态词表 / 单一 Status 行 / 索引生成 / active change 出口规则）
  —— 那些与 `adr-index-audit-status-alignment`（P2）合并处理更划算。
- ❌ 不改任何生产代码。

## Impact

- **改动面**：`.gitignore`（1 行）+ 4 个能力的 spec 回填 + 1 个守卫脚本 + 口径文档。
- **风险**：`openspec/specs/` 入 git 后，谁跑 `openspec archive` 都会**改动受版本控制的文件** ⇒ 必须在
  `AGENTS.md` 的 ship gate 里写明「archive 与 spec 更新同 commit」（这是 `rddf-status-governance` 第 4 项，
  本 change 只做其中与 spec 提升直接相关的那一半）。
- **估时**：1–1.5 天（4 个能力回填 + 守卫 + 口径）。
- **依赖**：无。不依赖 PDK、不依赖 ADR 签批。
