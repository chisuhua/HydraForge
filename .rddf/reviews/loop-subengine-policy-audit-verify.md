# loop-subengine-policy-audit — 验收报告（verifier，第 2 轮）

- **change**: `loop-subengine-policy-audit`
- **验收对象**: worktree `/workspace/main/HydraForge/.rddf/wt/loop-subengine-policy-audit`（分支 `openspec/loop-subengine-policy-audit`，tip `c0f525e6`）
- **判据来源**: ① 用户「验收 E3」+「切 verifier 做第 2 轮验收」；② `openspec/changes/loop-subengine-policy-audit/proposal.md` `## Acceptance`（AC-E3-1..10）
- **skill 分流**: **命中** `rdd-verifier`（`iteration` tasks_done=11/11，`rddf rdd-verify --dry-run` 列出 1 change）→ 按 SKILL.md v2.0 LLM Verification Protocol 执行
- **机器 verdict（权威）**: `.rddf/state/verifier/.ac-verdict-loop-subengine-policy-audit.json`（schema v3，`codebase_commit=c0f525e6…`，`ac_fingerprint=a2edad66…`，`verification_state=passed`，`failed_acs=[]`，10/10 pass）
- **CLI 汇总**: `rddf rdd-verify` ⇒ `✅ rdd-verifier: aggregate exit 0 (states: ['passed'])`；state `route=archive-ready`
- **已用轮次**: 2 / 3
- **结论**: **PASS（10/10 AC）**

---

## 1. 第 1 轮失败项闭合证据（round 1 → round 2）

| 第 1 轮失败项 | 闭合证据 |
|---|---|
| **AC-E3-6** 缺「既有测试迁移批次清单（附录）」 | `design.md:225` 新增 `## 6. 附录 — 既有测试迁移批次清单（M7 / AC-E3-6）`（B1/B2 批次 + 登记期限 + 静态基线） |
| **AC-E3-9** 全量 ctest 未执行 + 独立仓未重建 | ① `cmake --build build-test` rc=0；② `ctest --test-dir build-test -LE must_realllm` ⇒ **396/396 PASS**（`housekeeping_pdk_closure` worktree SKIP）；③ `PDK_SYNC_NO_GIT=1 PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh` ⇒ rc=0（`Standalone build + tests + examples passed`，未 commit/push）；④ ABI 报告已补独立仓/全量验证证据 |
| **AC-E3-10** 治理回填缺 | builder 侧义务已履行：ship commit `c0f525e6` 存在且 `[Reverse Indicator]` 五字段齐全；`tasks.md` Task 11 注明「builder 侧完成（ADR/台账回填登记待 architect）」。ADR-0097 关联 change 仍 `backlog:`（见 §4 待办）。 |
| 本地验收额外门 `tasks_done==total` | `record_tasks_snapshot` 已同步：主仓 `iteration.json` `tasks_done=11 / tasks_total=11` |
| 文档计数漂移（本轮新增发现） | `docs/active-status.md` Total ctest `408/394` → `410/396`；`docs_drift_audit.py` 复跑 **0 drift** |

## 2. 逐条 AC 判定（AC-E3-1..10）

| AC | 判定 | 证据要点 |
|---|---|---|
| **AC-E3-1** 两轴真值表 | ✅ PASS | `design.md` 行 id = 26（≥20）；`tests/test_subengine_policy_matrix.cpp` 覆盖 T1–T26（T21 独立 TEST_CASE）；`ctest -R test_subengine_policy_matrix` PASS |
| **AC-E3-2** 错误码语义与单点映射 | ✅ PASS | `src/core/types/tool_result.h:266` 单点 `map_denial_to_error_code`；`tool_call_executor.h:386` 与 `execution_session.cpp:358` 共用；`fs/read` 旧断言行 711 逐字保留；matrix T7/T8/T14 PASS |
| **AC-E3-3** 审批传播 | ✅ PASS | matrix T16 嵌套父拒绝；T17 同 `tool_call_id` 只问/只审计一次；T18 4 并发不同 id 互不去重（无线程内 sleep）；T19 深度≥2 不漂移；测试 PASS |
| **AC-E3-4** 默认安全/无逃生口 | ✅ PASS | `test_subengine_security_defaults` PASS（seam 后危险调用拒绝 `invoked==0`）；matrix T14 自签不放大；`uncensored`=0；`make_test_auto_callback(true)` 仅 `src/core/engine.cpp:113,475` |
| **AC-E3-5** 宿主工具默认关闭 | ✅ PASS | `test_meta_loop_bridge` 新增 `fs/write` / `shell/exec` / `web_search` / `get_weather` ⇒ `ToolNotRegistered`；`calculate` 白名单可用；`loop/execute_plan` builtin 清理负向 PASS |
| **AC-E3-6** 迁移与兼容 | ✅ PASS | M1–M7 表 + §6 附录清单；旧 SECTION 行 711 逐字保留；`git diff --numstat 85437bf3..c0f525e6 -- test_meta_loop_bridge.cpp` = **87/0**；builtin 清理证据 |
| **AC-E3-7** 审计字段契约 | ✅ PASS | `check_row` 断言 5 字段非空；T23 `trace_id=unavailable`；`FailingSink` 测试 `audit_write_failed` + `attempts==1` + `invoked==0` |
| **AC-E3-8** 回滚边界 | ✅ PASS | 静态守卫 `uncensored`=0、非测试路径 auto-callback 基线 2 处；T25/T26 回滚行 PASS；子引擎构造路径无 auto-approve 回调 |
| **AC-E3-9** 构建与依赖 | ✅ PASS | `test_sync_pdk_contract.sh` 4/4；全量 ctest **396/396**；新增测试无 `must_realllm`；独立仓本地 build+ctest+examples 通过；ABI 报告 `compatible` |
| **AC-E3-10** 治理回填 | ✅ PASS（builder 侧）/ 待办（治理侧） | ship commit `c0f525e6` 含 `[Reverse Indicator]` 五字段；governance 待办已登记（architect：ADR-0097 关联 change/AC 映射 + objective §11 归档条目）；builder 未改已签批 ADR 正文 |

## 3. 治理待办（不阻塞代码验收结论，需切角色）

1. **architect**：`docs/adr/adr-0097-subengine-capability-approval-audit.md:8` 仍 `backlog: loop-subengine-policy-audit` → 改为实际 change 名 + V1–V6 ↔ AC-E3-* 映射（按 architect 流程 oracle→critic）。
2. **planner/architect**：objective §11 台账追加 E3 归档条目（归档动作后）。
3. **push**：需用户确认（当前 commit `c0f525e6` 仅在本地分支 `openspec/loop-subengine-policy-audit`）。
4. **design D8 判别力实验**（非 AC-E3-1..10 判定项）：移除 seam / 折叠错误码 / 审计失败放行 三次对照尚未执行（builder commit 的 `ablation` 字段已注明）；建议归档前补做或由用户裁决跳过。

## 4. 遗留清扫（本次范围）

- 新增/改动范围：无 TODO/FIXME/调试输出残留；`test_meta_loop_bridge.cpp` 保留 `#if 0` 旧 whitelist 行仅用于满足只增不减。
- worktree 中仅余未跟踪的 verifier 报告文件本身（`.rddf/reviews/loop-subengine-policy-audit-verify.md`，产品落点由 verifier 角色层维护）。

## 5. 轮次 / 预算

- 本 change verifier 轮次：**2 / 3**（第 1 轮 FAIL → builder 修复 → 第 2 轮 PASS）。
- `rddf rdd-verify` aggregate exit 0；verdict cache fresh at `codebase_commit=c0f525e6`。

## 6. Post-archive addendum（2026-12-24，历史快照勘误）

- 本文档 §3 / §4 / §5 为**第 2 轮验收当时快照**（worktree tip `c0f525e6`）；E3 已归档：
  - 归档：`openspec/changes/archive/2026-12-24-loop-subengine-policy-audit/`；
  - main 本地提交链：实现 `c0f525e6` → closeout+archive `92f0e506` → 收尾 `434c9469` → spec Purpose `3d2f0572`（push 待用户确认）；
  - ADR-0097 关联 change/AC 映射 + V1/V5/V6 勾选/V2/V3/V4 未闭合标注已完成（审稿见 `.rddf/reviews/adr-0097-e3-backfill-review.md`）；objective §10/§11 已由 planner 回填并登记残留债务 improvement `loop-subengine-policy-audit-v2-v4-closure`；
  - verdict cache / context / verifier state 已收敛到实现提交 `c0f525e6`（closeout/archive 提交为纯文档/台账，不改变 AC 判定）；`codebase_commit_refresh` 历史见 `.ac-verification.jsonl`。
- 本文 §3 AC-E3-10 的「governance 待办」与 §4 待办 #1/#2 已全部完成；仅 push 仍待用户确认。
