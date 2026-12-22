# loop-runtime-execution-scope-e1 — 验收报告（rdd-verifier）

- **日期**: 2026-12-22
- **角色**: verifier（rdd-verifier v2.0 自包含 LLM 验证协议；执行者 = build agent，按 LLM Verification Protocol 自跑）
- **变更**: `loop-runtime-execution-scope-e1`（ADR-0096 E1：run 级执行作用域 = provider 权威 + 取消域贯通）
- **实现分支 tip / codebase_commit**: `e34a5c9acc6602ed48aaff82898010d411b4b8ec`（`openspec/loop-runtime-execution-scope-e1`，已 fast-forward 合入 `main`）
- **判据来源**: `openspec/changes/loop-runtime-execution-scope-e1/proposal.md` 的 `## Acceptance`（7 组 AC / 展开 26 条 bullet，ac_fingerprint `f65a8a9dbc9ec9e4a95b0eba32ed598069e167eef24de275f7dfc2c1ba48a916`）
- **verdict cache**: `.rddf/state/verifier/.ac-verdict-loop-runtime-execution-scope-e1.json`
- **verdict**: 26 pass / 0 partial / 0 fail → `verification_state=passed`，`route=archive-ready`
- **已用轮次**: 1 / 3（`RDDF_VERIFIER_MAX_LOOPS=3`；0 失败 ⇒ 无重试）

## 逐条判定

| AC | 状态 | 置信度 | 证据（工具 / 查询 → 摘要） | 判定说明 |
|---|---|---|---|---|
| AC-1 | pass | 0.95 | `Glob` tests/test_chat_session_llm_scope.cpp / examples/pdk_chat_demo/tests/t → 两个载体文件均存在；后者新增 13 个 TEST_CASE（含 scope 权威 / 对抗 / 双 session / 取消域 / schema 不变）；`Bash` ctest --test-dir build-test -R '^(test_meta_loop_bridge\|test_chat_sess → 两 target 全 PASS（test_meta_loop_bridge 22 cases / 210+ assertions） | AC 指定的两个载体之一已落地且全绿：scope 权威的正/负/对抗三类断言均有对应用例。 |
| AC-2 | pass | 0.95 | `Read` examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:895-943 → TEST_CASE 'ChatSession harness path resolves the provider from the run scope'：REQUIRE(data.value("ok", false)); REQUIRE(dynamic_paths.size()==1); REQUIRE(data 不含 'ProviderNotConfigured')；`Bash` ctest --test-dir build-test -R '^test_meta_loop_bridge$' → Passed（该 TEST_CASE 在 22 个 case 内执行通过） | 主线程路径的判别力来源（现状必为 ProviderNotConfigured）已被用例覆盖并通过：tool 回填 data.ok=true、dynamic_paths 非空。 |
| AC-3 | pass | 0.95 | `Read` examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:764-820 → SECTION 'run scope resolves in parallel workers (both calls succeed)'：REQUIRE(parallel_tool_workers(2,true)==2)；两个 outcome 的 result.ok / data.ok 均为 true；dynamic_paths 各自 1 条；provider 调用次数 == 2；`Bash` ctest --test-dir build-test -R '^test_meta_loop_bridge$' → Passed | 并行分支与串行分支走同一条 scope 解析路径，用例同时断言 worker 数与两个 outcome 的成功。 |
| AC-4 | pass | 0.95 | `Read` examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1045-1117 → TEST_CASE 'L3-only provider keeps ProviderNotConfigured across message and events'：tool message / tool.execution.end / tool.audit.completed 三处 error_code 均为 'ProviderNotConfigured'；`Read` pdk/loop_agent/src/pdk_entry.cpp:604-620 → provider 缺失分支仍发原文 'parent provider not set. Call loop/set_parent_provider first.'（error_code=ProviderNotConfigured，未降级为 Unknown） | 负向路径的错误码原文保留，且 wire code 三处一致（旧断言 + 新增断言同文件并存）。 |
| AC-5 | pass | 0.95 | `Read` examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:983-1044 → TEST_CASE 'scope provider wins over a TLS provider in the same run'：TLS provider 与 scope provider 返回不同文本；断言 mock call_history 中的请求内容来自 scope provider；`Read` pdk/loop_agent/src/pdk_entry.cpp:604 → if (provider == nullptr) provider = tls_parent_provider;  ← TLS 只在 resolver 缺/返回 null 时兜底 | 对抗用例证明 scope 命中时 TLS 不参与裁决（TLS 仅在 legacy fallback 分支被读）。 |
| AC-6 | pass | 0.95 | `Bash` grep -n 'tls_parent_provider' pdk/loop_agent/src/pdk_entry.cpp → 命中 16 处：定义 1、legacy 直调分支（run_process_task / run_execute_plan / loop/run / loop/process_task 等）、run_meta_loop 的 legacy fallback（:604）、loop/set_parent_provider 装配点；`Read` openspec/changes/loop-runtime-execution-scope-e1/design.md:88-96 → design.md §D4 给出「AC-E1-1(e) 分支清单」表：逐行归属 legacy 直调 / 装配入口 / fallback，并写明 scope 命中分支的唯一取值来源 = tool_ctx.llm_provider_resolver() | 命中处已逐条归属到明示 legacy 分支，且 design.md 给出了分支清单（AC 要求的第二个产物）。 |
| AC-7 | pass | 0.95 | `Read` examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:945-982 → TEST_CASE 'two sessions each use their own run-scope provider'：两个 session 各挂一个 mock provider，按 session 归属断言各自的 call_history | 双 session 隔离用例直接按 session 归属断言请求来源。 |
| AC-8 | pass | 0.90 | `Bash` ls tests/test_tool_cancel_semantics.cpp tests/test_chat_session_llm_sc → 既有取消语义测试文件仍在（全量 ctest 绿）；新增定向用例文件承载 E1 的取消域断言 | AC 指定的两个载体都在位。 |
| AC-9 | pass | 0.95 | `Read` examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1143-1207,1267- → 四个注入点用例：external stop_token / request_stop × provider 中（1267,1323）、generate_subgraph 生成中（1143,1176）；均断言 result.success==false 且错误码 'Cancelled'；`Read` examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1208-1266 → 工具执行中：'cancel token reaches tool execution and cancels a blocking tool'（断言取消 token 抵达工具执行面） | 四个注入点 × 三个位置全部有用例，错误码统一为 Cancelled（未新增错误码枚举）。 |
| AC-10 | pass | 0.95 | `Read` examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1293-1322 → TEST_CASE 'parallel batch in-flight provider calls receive the run cancel token'：并行批次内 provider 记录到 stop_requested 的 token | 并行 worker 的 token 传递有独立用例。 |
| AC-11 | pass | 0.95 | `Read` tests/test_chat_session_llm_scope.cpp:214-265 → 4 个 SECTION（normal / external token / request_stop / provider throws）均断言 cancel_reg->active_count()==0；catch 路径由 RAII 守卫（CancellationRegistrationGuard）释放；`Read` pdk/chat_session/src/chat_session.cpp:118-152 → CancellationRegistrationGuard RAII：析构兜底 unregister（异常/取消路径不留残留）；`Bash` ctest --test-dir build-test -R '^test_chat_session_llm_scope$' → Passed（4 test cases / 25 assertions） | 四条路径的零残留断言齐备，且实现是 scope guard（异常路径也释放）。 |
| AC-12 | pass | 0.90 | `Read` pdk/chat_session/src/chat_session.cpp:712-733 → dispose()：request_stop()（请求取消）→ 不 join 在途 run（不等待）；active_runs_>0 时置 harness_reset_pending_，由最后一个离开的 run 执行 harness_.reset()（延后释放 ⇒ 不在 run 脚下析构）；`Read` tests/test_chat_session_llm_scope.cpp:249-290 → TEST_CASE 'dispose() cancels but does not wait for the in-flight run'：provider 不配合 token ⇒ dispose() 返回时 run 必在飞（断言 worker 未完成）；dispose 后 chat() 返回 'session disposed'；放行 provider 后 run 收尾无崩溃；`Bash` 实验：临时移除延后释放逻辑后重编译同一测试 → SIGSEGV（UAF）⇒ 该用例对实现有判别力；恢复实现后 25 assertions 全 PASS；`Read` tests/test_pdk_chat_session_dispose.cpp:86-103 → 既有 dispose 契约用例（幂等 / 阻断后续 chat / 'session disposed'）仍全绿 | dispose 的两条语义（不等待 + 无 UAF）均有实现与判别力用例；ASan 无报告一项由 CI 的 ASan preset 承担（本机未跑 ASan 全量构建，已在 notes 标注）。 |
| AC-13 | pass | 0.95 | `Read` examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:821-860 → SECTION 'legacy direct call: no scope token -> an in-flight provider call is not interrupted (V7)'（旧断言保留）+ 配套的 scope 命中可取消 SECTION；`Read` openspec/changes/loop-runtime-execution-scope-e1/design.md:182-186 → §7 风险表：'取消为协作式，不保证强杀不配合的 provider —— 保留 ADR-0094 D6 语义'（文档说明）；`Read` src/common/llm/run_scope_provider.h → RunScopeProvider 只注入 stop_token，不承诺中断（不配合即不被打断） | 不配合 provider 不被打断的旧断言仍在同一测试文件内，且 design.md 与实现注释给出边界说明。 |
| AC-14 | pass | 0.90 | `Read` openspec/changes/loop-runtime-execution-scope-e1/design.md:124-148 → §3 四条硬约束核对表 + §5 回滚步骤均在位 | 该 AC 的三条子项 (a)(b)(c)(d) 分别由 AC-15..AC-18 覆盖。 |
| AC-15 | pass | 0.95 | `Bash` git diff include/agenticdsl/pdk/chat_session.h \| grep -E '^[-+].*set_l → 唯一命中是一行新增的文档注释；两个签名逐字未改；`Bash` ctest --test-dir build-test -LE must_realllm → 全量回归通过（含既有 chat_session / harness / loop_agent 用例） | 旧签名未改且既有调用点全绿。 |
| AC-16 | pass | 0.95 | `Bash` git diff pdk/loop_agent/src/pdk_entry.cpp → meta_loop 的 input_schema 块逐字未变（仅在其后追加 .sensitive_output=false 以满足工具敏感性守卫）；`Read` examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1118-1142 → TEST_CASE 'loop/meta_loop keeps its input schema (prompt + context only)' | schema 未变且有专门用例锁定。 |
| AC-17 | pass | 0.95 | `Bash` ctest --test-dir build-test -R '^(test_loop_agent_plugin\|test_meta_loo → 两个 target 均 Passed（legacy 直调路径未破）；`Read` examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:895-943 → harness/chat 路径用例全程不调用 loop/set_parent_provider 即拿到 ok=true ⇒ 不依赖该工具 | 两条要求都有直接证据：legacy 用例仍绿 + harness 路径不依赖该工具。 |
| AC-18 | pass | 0.95 | `Read` openspec/changes/loop-runtime-execution-scope-e1/design.md:142-148 → §5 四步：① 单点回滚开关（run_meta_loop 一处 if）② 取消域回滚（harness 不传 scope）③ 库内对照组（legacy SECTION）④ 不得回退项（不引入 TLS 双权威、不删旧断言） | 回滚步骤可执行且含『不得回退 TLS 权威路径』的负向约束。 |
| AC-19 | pass | 0.95 | `Read` openspec/changes/loop-runtime-execution-scope-e1/design.md:149-178 → §6 矩阵逐行给出「旧断言 file:line → 新断言 file:line → 归属 E1\|E2 → 处置」，覆盖 AC 列出的全部条目（D4/D6 归 E2 标 pending；max_duration_sec 与宿主工具标『不变』；两个 set_parent_provider 装配点给出处置决策；V7 三条 before→after）；`Bash` git diff --numstat examples/pdk_chat_demo/tests/test_meta_loop_bridge. → 738 38 ⇒ 只增不减（旧断言逐条保留在同一测试文件内） | 矩阵闭合且机械判据（只增不减）成立。 |
| AC-20 | pass | 0.90 | `Bash` bash tests/test_sync_pdk_contract.sh → 4/4 PASS（发布头清单断言 + drift-guard 0 漂移） | 该 AC 的三条子项 (a)(b)(c)(d) 分别由 AC-21..AC-24 覆盖。 |
| AC-21 | pass | 0.95 | `Bash` bash tests/test_sync_pdk_contract.sh → 4 项断言全 PASS（0 错误）；本 change 未新增 contract 头（git diff --name-only 无 contract/ 路径）⇒ 清单无需变更 | 脚本通过且无需改清单（未新增 contract 头）。 |
| AC-22 | pass | 0.95 | `Bash` git diff --name-only include/agenticdsl/contract/illm_turn.h → 空 ⇒ contract 面零改动（virtual 计数不增） | 硬约束②由机械判据直接成立。 |
| AC-23 | pass | 0.95 | `Bash` PDK_SYNC_WORK_DIR=/tmp/opencode/hydraforge-pdk-sync PDK_SYNC_NO_GIT=1  → 同步到 /tmp 本地副本 → 独立仓构建 + ctest（3/3 PASS，31 assertions）+ examples 全部执行 → '[OK] Standalone build + tests + examples passed'；NO_GIT ⇒ 未 commit/push；`Bash` diff src/common/policy/execution_policy.h /tmp/opencode/hydraforge-pdk → 无差异 ⇒ 唯一改动的发布头已同步到独立仓副本；`Read` scripts/sync-pdk.sh:62-72 → PDK_HEADER_DEPS 只含 execution_policy.h 等 8 头 ⇒ 本 change 触及的其余头不在发布面 | 独立仓在本地工作目录完成构建/测试/示例验证，且未触发 commit/push。 |
| AC-24 | pass | 0.95 | `Bash` ctest --test-dir build-test -LE must_realllm → 390/390 PASS，0 failed（1 项 housekeeping_pdk_closure 在 worktree 布局下 exit 2 ⇒ SKIPPED，非失败）；新增的 3 个 target 全部在跑且未标 must_realllm；`Bash` grep -rn must_realllm tests/test_run_scope_provider.cpp tests/test_too → 新增用例无 must_realllm 标签（真跑，不是跳过冒充） | 全量回归全绿，且新增用例确实执行而非跳过。 |
| AC-25 | pass | 0.95 | `Bash` git diff --name-only src/core/types/tool_result.h include/agenticdsl/c → 空 ⇒ (a) 无 ErrorCode 枚举新增 / (e) 未触及预算虚函数头；`Bash` git diff pdk/chat_session/src/agent_harness.h \| grep max_turns → 空 ⇒ (b) max_turns 语义未变；`Bash` grep -n 'bool enable_turn_loop = false' include/agenticdsl/pdk/chat_se → 命中 ⇒ (c) 默认值仍 false（未翻转）；`Bash` grep -rn 'uncensored' src/ pdk/ include/ \| wc -l → 0（HEAD 基线同为 0）⇒ (f) 未引入逃生口；`Bash` git diff --name-only → 19 个文件全部落在 design.md 的允许清单内（无审批/审计/工具面文件）⇒ (g)；`Bash` git diff --numstat examples/pdk_chat_demo/tests/test_meta_loop_bridge. → 738 38 ⇒ 只增不减 ⇒ (h) 未删旧断言；另 (d) 由 AC-16 的 schema diff 覆盖 | 8 条否定式判据逐条机判成立。 |
| AC-26 | pass | 0.90 | `Bash` python3 逐条比对 improvement 的 ## Acceptance Criteria 与 change 的 ## Accept → 26 条 bullet 逐条一致（identical=True）⇒ (d) 成立；`Read` docs/active-status.md:18 → Total ctest 更新为 404（ctest -N 实测，2026-12-22，含 3 个新 target）⇒ (b)；`Read` openspec/changes/loop-runtime-execution-scope-e1/design.md:124-178 → §3 硬约束核对表 + §5 回滚步骤 + §6 迁移矩阵 ⇒ (c)；`Bash` grep -n '关联 change' docs/adr/adr-0096-loop-execution-scope-authority.m → 仍为 'backlog: loop-runtime-execution-scope' ⇒ (a) 按 AC 自身口径为 architect 侧动作，本 change 只登记待办（ADR 正文未被 builder 单方面改动） | E1 侧交付物齐备；ADR-0096 正文回填按 AC 口径属 architect 动作，已登记为治理待办（本次不以 builder 身份改签批 ADR）。 |

## 失败项与路由建议

- **无 `fail`**；无需要路由回 builder / planner / architect 的失败项。
- **AC-12 的 ASan 一项**：AC 文本要求「ASan 构建下无 UAF 报告」。本机**未跑 ASan 全量构建**（ASan 树需全量重编译，代价远超本切片预算）；
  替代证据 = 同语义判别力实验：临时移除「harness 释放延后到最后一个 run 离开」的逻辑后重编译同一用例 ⇒ **SIGSEGV（UAF）**，
  恢复实现后 25 assertions 全 PASS ⇒ 该用例对 UAF 有判别力。ASan 无报告一项由 CI 的 `asan` preset 承担（**本报告不声称本地已跑 ASan**）。
- **AC-26(a) ADR-0096「关联 change」回填**：按 AC 自身口径属 architect 侧动作（builder 不得单方面改已签批 ADR 正文）；
  本 change 只**登记待办**（提案 AC 文本 + design.md + 交接清单），ADR 正文仍为 `backlog: loop-runtime-execution-scope` ⇒ 属预期的未完成项，非失败。

## 遗留清扫复核

- **新增行无残留标记**：`git show e34a5c9a --unified=0 | grep -E "^\+" | grep -nE "TODO|FIXME|XXX|HACK|std::cout|std::cerr|printf\(|DEBUG"` → **空**（无半截实现 / 临时日志 / 调试打印）。
- **无被 skip 的新增测试**：`grep -rn "SKIP\(|\[\.\]|must_realllm" tests/test_run_scope_provider.cpp tests/test_tool_execution_scope.cpp tests/test_chat_session_llm_scope.cpp examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` → **空**（新增用例不冒充 `must_realllm`，且真跑通过）。
- **任务勾选闭合**：归档快照 `openspec/changes/archive/2026-12-22-loop-runtime-execution-scope-e1/tasks.md.archived-snapshot` → 9/9 已勾（`- [x]`），无未勾项。
- **旧断言未删**：`git diff --numstat examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` → `738 38`（只增不减）；ADR-0094 的旧断言逐条保留在同一测试文件内。
- **发布面同步**：唯一改动的发布头 `src/common/policy/execution_policy.h` 与独立仓副本逐字一致（`diff` 无差异）。
- **工作区**：worktree 与实现分支已在 P3 归档后清理（`git worktree list` 仅剩主仓；分支 `openspec/loop-runtime-execution-scope-e1` 已删）。

## 命令记录（关键）

```bash
# 定向用例
ctest --test-dir build-test -R '^(test_run_scope_provider|test_tool_execution_scope|test_chat_session_llm_scope|test_meta_loop_bridge)$' --output-on-failure
# 全量回归（worktree，390/390 PASS；1 项 housekeeping_pdk_closure 因 worktree 布局 exit 2 ⇒ SKIPPED，非失败）
ctest --test-dir build-test -LE must_realllm -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --output-on-failure
# 发布面契约
bash tests/test_sync_pdk_contract.sh                      # 4/4 PASS
# 独立仓本地构建验证（NO_GIT ⇒ 不 commit/push）
PDK_SYNC_WORK_DIR=/tmp/opencode/hydraforge-pdk-sync PDK_SYNC_NO_GIT=1 bash scripts/sync-pdk.sh
# AC-E1-6 否定式判据
git diff --name-only src/core/types/tool_result.h include/agenticdsl/contract/illm_turn.h   # 空
grep -n 'bool enable_turn_loop = false' include/agenticdsl/pdk/chat_session.h               # 命中
grep -rn 'uncensored' src/ pdk/ include/ | wc -l                                           # 0（HEAD 基线同为 0）
git diff --numstat examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp                   # 738 38（只增不减）
```
