# 验收报告：loop-runtime-execution-scope-e2

- 角色：verifier（本轮只读验收 + 落盘报告）
- 日期：2026-12-23
- 变更：`loop-runtime-execution-scope-e2`（归档：`openspec/changes/archive/2026-12-23-loop-runtime-execution-scope-e2/`）
- 结论：**PASS（11/11）** —— 代码/契约/构建 AC 全通过；AC-11 的“治理回填动作”仍为待办（见下），不阻塞代码判定，但阻塞 Gate 2 收口。

## 1. 判据来源（按优先级）

1. 用户本次交接明确的验收缺口：补 `.rddf/reviews/loop-runtime-execution-scope-e2-verify.md`（P0）。
2. `openspec/changes/archive/2026-12-23-loop-runtime-execution-scope-e2/proposal.md` 的 `## Acceptance`（AC-E2-1..AC-E2-11）。
3. ADR-0096（`docs/adr/adr-0096-loop-execution-scope-authority.md`）AC 映射：V3 ↔ E2（预算真值表）、V4 ↔ E2（单账本）、V5-c/V6-c/V6-d ↔ E2（负向断言/独立 ABI/迁移闭合）；以及 v1.1 amendment 对 V5-c 的口径。
4. 实际交付物：归档 change（proposal/design/tasks/specs）+ 代码/测试 diff + verdict cache + ABI 报告 + 实跑门禁记录。

## 2. 证据（工具 / 产物）

| 证据 | 来源（路径/命令） | 结果 |
|---|---|---|
| 机器 verdict（权威） | `.rddf/state/verifier/.ac-verdict-loop-runtime-execution-scope-e2.json`（`verdict` 11 项，`verification_state=passed`，`ran_at=2026-12-23T06:27:49.683867Z`） | AC-1..AC-11 全 `pass`（conf 0.90–0.97） |
| ABI 判定 | `.rddf/reviews/loop-runtime-execution-scope-e2-abi.md` | 结论：**ABI breaking / source-compatible**；基线 `2851bed2`；触及发布头 `chat_session.h`、`execution_policy.h`（末尾 additive 字段）；`IBudgetController::set_run_ledger` 为带默认实现的虚方法（非纯虚） |
| sync-pdk 合约守卫 | `bash tests/test_sync_pdk_contract.sh`（verdict 引用） | 4/4 PASS |
| 全量 ctest（非 must_realllm） | 用户实跑：`ctest -LE must_realllm` | 第 1 次 393/394（`test_pdk_chat_session_token_streaming` 时间敏感 flake，load avg 10.42）→ 单测重跑 PASS → 第 2 次全量 **394/394 EXIT=0** |
| 治理脚本 / openspec | 用户实跑 | 7 个治理脚本全绿；`openspec validate --specs` 138 passed / 0 failed；`cmake --build build-test` up-to-date |
| D4/V6-d 迁移守卫 | verdict AC-8（`git show --numstat` + 源码核对） | `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 净 +6/-1；原断言 `result.tokens_used == 14` 与 `get_session_cost() > cost_before` 逐字保留；新增单账本投影等式 |

## 3. 逐条判定（AC-E2-1..AC-E2-11）

| AC | 判定 | 证据要点（摘自 verdict cache，可复核） |
|---|---|---|
| AC-E2-1 预算真值表 | PASS | `design.md §4` 单一规范表，16 行 T1-T16（≥12），覆盖父子共存/取 min/预留/同时触顶归因父/`constraint_also`/优雅收尾vs全局失败/`max_turns` 非错误/零负超大/恰好等于/超 1/重试/取消后释放/并发竞争；列含输入元组+scope/kind/also+可观测输出+读取位置。 |
| AC-E2-2 两阶段准入/结算+原子预留 | PASS | `run_ledger.cpp` admit/settle 原子预留（mutex）；T4/T5/T15：准入/结算预约、同时触顶归因父、并发分支原子准入（2 抢 1 仅 1 成功，总扣费==额度）。 |
| AC-E2-3 边界表驱动 | PASS | T9-T15 具名覆盖零/负/超大、恰好等于（int64 micro USD，used==limit 拒绝下一次准入）、超 1、重试（新 call_id）、取消仅释放未消费预约、并发竞争；92 assertions/16 cases 全过。 |
| AC-E2-4 单账本等式（三独立来源） | PASS | `U_d` 取自 StubProvider 自记（独立源，三维>0）；断言账本==`U_d`、逐投影逐维度==`U_d`、`commit_count==1`；含“求和必错”守卫（`2*U_d != ledger`）。33 assertions/4 cases。 |
| AC-E2-5 不双写负向断言（V5-c） | PASS | 账本层：`not_applicable`/缺失条目/未签发 call_id submit 被拒；接线层：run 后 `BudgetController` 本地 `tokens_consumed==0` 而 ChatResult 投影携带账本总量（无双写）。 |
| AC-E2-6 重复投递不二次扣费 | PASS | 同 call_id 重提幂等：`commit_count` 与各维度读数均不变（两项同时断言）。 |
| AC-E2-7 四态精度 | PASS | exact/estimated/unavailable/not_applicable 四态用例；unavailable 断言 precision 枚举（非数值==0）；estimated 不伪装 exact；`scripts/check-no-tokens-used-zero-fill.sh` 通过，`pdk/loop_agent/src/pdk_entry.cpp` 已改为显式 `tokens_used_precision=unavailable`（不再裸 0）。 |
| AC-E2-8 D4/usage 迁移闭合（V6-d） | PASS | `test_meta_loop_bridge.cpp` 原两行断言逐字保留，新增单账本投影等式；diff 仅净增（+6/-1，-1 为白名单行号位移）。 |
| AC-E2-9 独立 ABI 判定（V6-c） | PASS | 报告记录基线 ref/命令/路径/结论；明确“独立仓重构建不替代 ABI 判定”；触及发布头均入清单；contract 4/4 + 独立仓 `PDK_SYNC_NO_GIT=1` 构建通过（构建证据，非 ABI 替代）。 |
| AC-E2-10 构建与依赖 | PASS | `bash tests/test_sync_pdk_contract.sh` 4/4；`ctest -LE must_realllm` 全绿（见上：负载 flake 复跑通过，最终 394/394）；新增用例无 `must_realllm` 标签。 |
| AC-E2-11 治理回填（登记） | PASS（代码侧）/ **待办（治理侧）** | verdict 记录：ADR-0096 V3/V4 勾选 + AC 映射回填为 **architect 侧动作**，builder 仅登记待办；本报告确认该回填**尚未落盘**（见 §4）。 |

## 4. 失败项 / 路由

- **无代码/测试失败项**。
- **治理待办（阻塞 Gate 2，不阻塞本代码验收结论）**：
  1. `docs/adr/adr-0096-loop-execution-scope-authority.md` 未回填 E2（头部关联 change/AC 映射仍缺 E2；V3/V4 未勾；V5-c/V6-c/V6-d 未在正文闭合标注）→ **路由：architect**（需 oracle→critic 双审后勾选/回填）。
  2. objective §11 台账缺 E1.5 / E2 归档行 → **路由：planner**（append-only）。
  3. `.rddf/state/.planner-handoff.json` 语义已在本轮收敛（E2=SHIPPED、awaiting_builder 清空、候选/备注同步）；但文件仍是历史 `\uXXXX` 转义风格（格式存量，非本轮引入，未做整文件重写）。
  4. P2：`openspec/specs/loop-runtime-execution-scope-e2/spec.md` Purpose/Scenario 标题与正文不匹配（存量抄录）→ 可选，路由 builder/arch 文档修订。
  5. P3：`.rddf/commit-gate.json` 含硬编码 `-j4`（与“禁止写死并发”口径不一致，存量）——本轮已撤销无意义格式噪音，未改语义。

## 5. 遗留清扫（本次范围）

- 本轮 verifier 动作：仅读取证据 + 写本报告；**未改实现代码**。
- 对照本次 E2 范围：verdict 覆盖 AC-E2-1..11 全部；未发现 TODO/半截实现/被 skip 的新增测试/临时日志残留需要我处置的项（以 verdict+ctest 为证）。
- 已知存量/裁决项（非本次引入）：ADR-0096 V2 残留空位（`request_stop()` → DSL fork 分支 tool_call/dsl_call + 并行 tool worker 批次）仍待作者裁决（E2 Out of Scope）。

## 6. 已用轮次 / 预算

- 本 change verifier 轮次：**1 / 3**（本报告为首轮验收结论；无失败项需打回）。
- 机器 verdict：`ran_at=2026-12-23T06:27:49.683867Z`，`verification_state=passed`。
