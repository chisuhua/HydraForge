# Proposal — 流式口径一致性复核（把过时口径改成与实现一致 + 机判守卫）

## Why

ADR-0072 v1.1 amendment（2026-12-09 签批）之后，**三个 change 落地**（脱敏闸口 / payload 归一 /
`dsl_call` 真流式）+ **一个决策**（DSL 无事件路径 = 非缺陷）⇒ 文档里的**多处口径已过时**：

| 位置 | 过时口径 | 实际 |
|---|---|---|
| `adr-0072-amendment-d1-scope.md` F6 / D4 标题 / 选项 H | 「当前零保证 / 当前零 redaction」 | 闸口**已落地** ⇒ **best-effort**（跨块不保证 / 已流出不可撤回 / 终态仍外流） |
| 同上「后果」3 | 「payload 两位置 + 缺省语义差异**短期共存**」 | **已归一**：唯一位置 = `meta`、空则省略键 |
| 同上「后果」2 | 「覆盖矩阵暴露既有缺口（`dsl_call` 仅回放 / 无事件路径）」 | `dsl_call` **已真流式**；无事件路径**已裁决为设计决定（非缺陷）** |
| 同上 §附 残留 1 / 3 | 「`dsl_call` 仅回放」/「payload 两位置」 | 已闭 |
| **生效 spec** `openspec/specs/adr-d1-scope/spec.md` Requirement 3 | 「当前零 redaction 必须写实」+「两个位置 + 缺省语义差异」 | 同上两条 ⇒ **生效 spec 与实现矛盾** |

⚠️ 「过时口径」若留着，后人会把**已解决的**当**待办**重议（这正是本路线反复出现的问题）。

## What Changes

1. **ADR-0072 amendment**：9 处过时表述**追加订正**（不改写历史，遵循 ADR 的「订正而非改写」惯例），
   并把已满足的 Verification B1/B2/B5/B6/B7 勾选。
2. **生效 spec `adr-d1-scope`**：以 `## MODIFIED Requirements` 更新 Requirement 3（保留原 Scenario 名）。
3. **机判守卫** `scripts/check-tool-sensitivity.sh`（ctest `housekeeping_tool_sensitivity`）：
   6 条口径一致性判据（过时短语只允许出现在带「历史 / 已订正 / 已消除 / 已归一 / 已裁决 / ~~删除线~~」的行上）。

> **为什么必须改这条**：该 Requirement 冻结在 **2026-12-09** 的口径上（流式路径「当前零 redaction」、
> `session_id`「两个位置 + 缺省语义差异」）。此后两件事已落地：
> ① 脱敏闸口 ship（change `2026-12-10-stream-redaction-gate`）⇒ 「零 redaction」**不再是现状**，
>    但**也不是**「已保证」（跨块不保证 / 已流出不可撤回 / 终态仍外流）；
> ② `session_id` 归一（change `2026-12-10-tool-event-payload-unification`）⇒ 「两个位置 + 已知偏差」
>    **已消除**（唯一位置 = `meta`、空则省略键）。
> ⇒ 不改则**生效 spec 与实现矛盾**，且会让人以为「两个位置」仍是待办。

## Out of Scope

- 任何**行为**改动（本 change 是纯口径同步 + 守卫）。
- 重新评估任何决策（只同步「已落地 / 已裁决」的事实）。

## Acceptance

- [ ] **AC-1** ADR-0072 amendment 的 9 处过时表述全部带订正标注；Verification B1–B7 勾选状态与实测一致。
- [ ] **AC-2** 生效 spec `adr-d1-scope` Requirement 3 更新为「闸口 + best-effort」+「唯一位置 = meta」，
      且**保留**原 Scenario 名（openspec 拒绝丢弃既有 Scenario）。
- [ ] **AC-3** 守卫机判 6 条口径；**突变体**：把某处订正标注删掉 ⇒ 必须变红。
- [ ] **AC-4** 零回归（纯文档 + 守卫脚本）。
