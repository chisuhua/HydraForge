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

后果：路线图与 ship 汇报会持续基于错误状态（本项目已发生 ≥4 次 Pattern #10 drift）。

## What Changes

1. 状态词表闭合 8 类：`SHIPPED / PARTIAL / OPEN / BLOCKED / GATED / SUPERSEDED / CANCELLED / FUTURE-TRACKER`。
2. 每文件唯一 `## Status: <emoji> <word> (<date>, <evidence>)`；禁止第二个 `## Status`；说明移到 `### Status 说明`。
3. `improvement-suggestions.md` 改为脚本生成（`tools/rddf_status_index.py`），或删除 Index 表只留规则。
4. `AGENTS.md` ship gate 增加一条：archive 同 commit 必须更新对应 improvement 状态与索引。
5. active change 出口规则：已 ship 不 archive → 转 improvement tracker；已关闭 → archive；cooling-off 过 30 天无动作 → 标 defer 移入 roadmap 附录。

## Acceptance Criteria

- [ ] `grep -c '^## Status' .rddf/improvements/*.md` 每文件 = 1。
- [ ] 脚本输出计数 = 文件总数（78 原有 + 11 Pi 对齐 + 4 后续新增 = 93）。
- [ ] 3 个 active change 全部处置（archive 或移出）。
- [ ] `docs/active-status.md` 的 active 数与 `ls openspec/changes/*/proposal.md` 一致（或改为链接命令输出）。
- [ ] `session-tree-tui` 的错误 blocked-by 已修正。

## Capabilities

- 状态可信；ship 汇报不再自欺。
- 新路线图的进度表有唯一数据源。

## Impact

- **改动面**：仅文档与一个脚本；不改生产代码。
- **风险**：批量改 78 个文件的 Status 行会产生大 diff；建议分 3 批（格式统一 / 事实修正 / active change 处置）。
- **估时**：1.5 天。
- **依赖**：无。
