# ADR-0096 E2 回填审稿记录（arch）

- 日期：2026-12-23
- 角色：architect（本轮回填 + 审稿收口）
- 对象：`docs/adr/adr-0096-loop-execution-scope-authority.md`（E2 状态/证据回填；**无决策变更**）
- 关联证据：`.rddf/reviews/loop-runtime-execution-scope-e2-verify.md`（代码/测试 11/11 pass）、`.rddf/reviews/loop-runtime-execution-scope-e2-abi.md`、`.rddf/state/verifier/.ac-verdict-loop-runtime-execution-scope-e2.json`
- 审查链：oracle → critic（本记录=第 1 轮 oracle 结论 + 纠偏动作；critic 见下）

## intent / scope
- intent：把已归档 E2 的可追溯证据回填到 ADR-0096（V3/V4/V5/V6 状态与 AC 映射），判断 Gate 2 是否可开；不改 D1-D5、不改 V2 未闭合事实。
- scope：仅 `docs/adr/adr-0096-loop-execution-scope-authority.md` 头部跟踪字段 + Verification V3-V6 勾选/括注。

## oracle（第 1 轮）— REJECT

结论（要点）：
- **V4/V5-c 证据缺口（阻塞）**：verdict/测试使用本地 `ProjectionView`（非真实 HarnessRunResult/ChatResult/CostTracker/ToolUsage/事件投影），接线仅覆盖 ChatResult token + BudgetController 本地计数；不足以证明 amendment D3.3 所要求的“真实投影逐维度等价/commit_count==1/重复投递不变”。不得仅凭 11/11 勾 V4/V5。
- **V6-d 口径漂移（阻塞）**：AC-E2-8 只迁移了测试断言；ADR-0094 D4/D6/usage 语义与头部 pending 仍未同步，V6 整条勾选会制造跨 ADR 矛盾。
- **V6-c 非阻塞**：ABI 报告满足基线/方法/结论要求（breaking/source-compatible 已如实判定）。
- **V2 未掩盖**：V2 保持未勾，残留空位明示。
- **Gate 2**：依赖 V3/V4；V4 未闭合前不得开启。

## 纠偏动作（已落盘）
- 撤回 V4/V5/V6 勾选与“Gate 2 满足/E3 可立项”表述；**保留 V3 勾选**（证据充分）。
- 头部/AC 映射/残留子项归属/Gate 口径同步改为“V3 已闭合；V4/V5/V6 待补真实投影/ADR-0094 同步证据后再勾；V2 残留不变”。
- objective §11 追加 E1.5/E2 台账并将 Gate 2 标记为未满足。

## critic（第 2 轮，对纠偏后 delta）— APPROVE_WITH_CONDITIONS

- mergeable: yes；scope_exceeded: true（无）
- BLOCKER：无。
- SHOULD_FIX（已处理）：objective §10 “ADR 指针回填”行仍写“V3/V4/V5/V6 闭合勾选 / Gate 2 口径”与 §11 矛盾 → 已修正为“仅 V3 闭合勾选；V4/V5/V6 撤回；Gate 2 未开”并指向本审稿记录。
- NIT：本记录占位已补全（本节）。
- 核对：V3 勾选有 AC-E2-1/2/3 证据支撑且无决策变更；V4/V5/V6 撤回在头部/AC映射/Gate口径/残留归属/Verification 五处一致；V2 未勾且残留空位明示；Gate 2 未开启；ADR-0094 D4/D6/usage 仍 pending 未被谎称闭合。

## 结论（第 2 轮后）
- 纠偏后可合入：**V3 闭合可追溯；V4/V5/V6/Gate 2 未误开**（critic APPROVE_WITH_CONDITIONS, 无 BLOCKER）。

## 第 3 轮（V4 真实投影证据补齐，针对 oracle BLOCKER #1）
- 代码/测试变更：`tests/test_chat_session_llm_scope.cpp` 新增 “AC-E2-4/V4 real projections” —— 真实 `AgentHarness::run` + 真实 `RunLedger` + 独立 U_d（provider 记录）=> `HarnessRunResult` 投影逐维度==ledger==U_d，commit_count==1，不双写守卫；并强化 ChatSession wiring case（真实 ChatResult 投影 + BudgetController 本地计数不双写 + `projected_tokens_consumed()` 回退语义 + 事件 tokens 一致性）。
- 本地验证：`test_chat_session_llm_scope` 构建并通过（51 assertions, 5 cases）。
- ADR 更新：V4 勾选，证据指向上述真实投影测试；Gate 2 口径更新为满足（V3/V4 均闭合可追溯）；V5/V6 仍未勾（V6-d/ADR-0094 语义同步仍待处理，非 Gate 2 条件）。
- 残留（非 Gate 2 阻塞）：V2 空位待作者裁决；V5-c/V6-d/ADR-0094 D4/D6/usage 同步待后续 change。
