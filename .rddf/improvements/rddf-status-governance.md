# rddf-status-governance

**优先级**: 🔴 P0（便宜且解锁后续所有跟踪） | **来源**: `.rddf/audits/2026-11-27-rddf-status-review.md`
**阶段**: pi-alignment Phase 0 | **分类**: governance | **类型**: debt-tracking
**主题**: 状态词表闭合、单一 Status 行、索引自动生成、ship 同 commit 更新
**Baseline items**: （无；流程治理）

## Status: 🔴 OPEN

## Why

- `.rddf/improvement-suggestions.md` 只登记 7/78，且 3 条状态与事实不符。
- 3 个文件有重复 `## Status` 标题，机器分类会取错。
- 7 个 Phase 7 文件状态写在正文 `> status:`，统计脚本数不到。
- `openspec/changes/` 有 3 个 active change 无出口（partial-shipped / closed-but-active / docs-fixed-未实施）。
- `docs/active-status.md` 写 active=0，实际 3。
- **`openspec/specs/` 被 `.gitignore` 定为每机临时物**（`.gitignore:44`），实测
  `git ls-files openspec/specs | wc -l` = **28** 而目录有 **116** 项 ⇒
  「生效 spec」绝大多数**不入 git**，且归档 change 的 spec delta **从未被提升**为生效契约
  （例：Phase 4.1 MCP 已 ship 并归档，`git ls-files openspec/specs | grep -ci mcp` = **0**，
  其唯一规范文本只活在 `openspec/changes/archive/2026-12-05-phase4-mcp-client/specs/**` 里）。
  后果：① 任何「生效 spec 已锁死 X」的论据都可能是**伪前提**（critic 2026-12-07 抓到一例）；
  ② 新 change 若对未提升的能力写 `## MODIFIED Requirements`，归档时基线不存在；
  ③ 换机器/清目录即丢契约，跨会话不可复现。

后果：路线图与 ship 汇报会持续基于错误状态（本项目已发生 ≥4 次 Pattern #10 drift）。

## What Changes

1. 状态词表闭合 8 类：`SHIPPED / PARTIAL / OPEN / BLOCKED / GATED / SUPERSEDED / CANCELLED / FUTURE-TRACKER`。
2. 每文件唯一 `## Status: <emoji> <word> (<date>, <evidence>)`；禁止第二个 `## Status`；说明移到 `### Status 说明`。
3. `improvement-suggestions.md` 改为脚本生成（`tools/rddf_status_index.py`），或删除 Index 表只留规则。
4. `AGENTS.md` ship gate 增加一条：archive 同 commit 必须更新对应 improvement 状态与索引。
5. active change 出口规则：已 ship 不 archive → 转 improvement tracker；已关闭 → archive；cooling-off 过 30 天无动作 → 标 defer 移入 roadmap 附录。
6. **spec 基线口径**：明确「归档 change 的 spec delta ≠ 生效契约」。要么在归档时执行提升
   （`openspec archive` 或等价脚本，把 delta 落进**入 git 的**生效 spec），要么显式登记
   「该能力无生效 spec」。**任何评审论据引用 spec 前，MUST 先跑
   `git ls-files openspec/specs | grep -c <capability>` 确认基线存在**；不存在就只能写
   `## ADDED Requirements`，不得写 `## MODIFIED`。

## Acceptance Criteria

- [ ] `grep -c '^## Status' .rddf/improvements/*.md` 每文件 = 1。
- [ ] 脚本输出计数 = 文件总数（78 原有 + 11 Pi 对齐 + 4 后续新增 = 93）。
- [ ] 3 个 active change 全部处置（archive 或移出）。
- [ ] `docs/active-status.md` 的 active 数与 `ls openspec/changes/*/proposal.md` 一致（或改为链接命令输出）。
- [ ] `session-tree-tui` 的错误 blocked-by 已修正。
- [ ] **spec 基线可判定**：对每个已归档的 P0/P1 change 跑
      `git ls-files openspec/specs | grep -c <capability>` ⇒ 要么 >0（已提升），
      要么在 change/评审记录里显式写明「本能力无生效 spec」（两者必居其一，不得静默）；
      并抽查「引用 spec 作为已锁死前提」的评审文本是否都补了基线核验一步。

## Capabilities

- 状态可信；ship 汇报不再自欺。
- 新路线图的进度表有唯一数据源。

## Impact

- **改动面**：仅文档与一个脚本；不改生产代码。
- **风险**：批量改 78 个文件的 Status 行会产生大 diff；建议分 3 批（格式统一 / 事实修正 / active change 处置）。
- **估时**：1.5 天。
- **依赖**：无。
