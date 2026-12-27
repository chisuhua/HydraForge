# loop-parent-policy-propagation-channel — 验收报告

- **change**: `loop-parent-policy-propagation-channel`
- **branch**: `openspec/loop-parent-policy-propagation-channel`
- **worktree**: 主仓 `/workspace/main/HydraForge`（P1.5 记为 worktree，但实际在主仓分支实施；见 builder handoff deviation）
- **日期**: 2026-12-27
- **角色**: general（本 session 解析落 default ⇒ 门控按 general 执行；未切 builder/verifier）
- **判据来源**: ① `openspec/changes/loop-parent-policy-propagation-channel/proposal.md` AC-A1..A10；② `docs/adr/adr-0099-loop-parent-policy-propagation-channel.md` D1–D8 / V1–V8；③ `.rddf/plans/loop-parent-policy-propagation-channel.md` Task 1–12
- **ctest 基线（handoff / ADR-0098 落地后）**: 413 total / 399 run（`-LE must_realllm`，handoff 已记录；本次复核 `ctest --test-dir build-test -N`=414、`-N -LE must_realllm`=400）
- **ctest 最终**: `100% tests passed, 0 tests failed out of 400`（`ctest --test-dir build-test -LE must_realllm -j1 --output-on-failure`，rc=0，日志 `/tmp/opencode/ctest-full4.log`）
- **新增测试 target**: `test_loop_parent_policy_propagation`（`tests/test_loop_parent_policy_propagation.cpp`，13 cases / 224 assertions）
- **结论**: **PASS（AC-A1..A10 有工具证据；见“残余 / 说明”）**

## AC 逐条判定

| AC | 判定 | 证据（命令 / 文件 / 结果） |
|---|---|---|
| AC-A1 防空转（正向运行时行为；↔ V1/D1） | PASS | `tests/test_loop_parent_policy_propagation.cpp` “ADR-0099 V1/D1: 两轴真值表（真实需审批工具 calculate）”：两轴显式+callback true ⇒ 执行成功（asks==1/invoked==1）；callback false ⇒ `denied_by_approval`/invoked==0；callback 抛异常 ⇒ `denied_by_approval`/不崩溃；只显式策略轴+需审批 ⇒ `no_transport`；只显式策略轴+`requires_approval=false` ⇒ 放行；只显式策略轴+`can_skip=true` ⇒ 放行；只显式策略轴+`should_execute=false` ⇒ `no_transport`（`!has_transport` 优先）；两轴显式+策略拒绝 ⇒ `denied_by_policy`；两轴都未注入（`deny_without_parent_policy`）⇒ `no_transport`。宿主 provenance/显式注入路径另由 “D3/V3 宿主 provenance…” 覆盖：`set_execution_policy` 仅置策略轴；两轴显式+callback true/false 行为正确；空 callback 重置 transport 轴且保留策略轴。单测：`cd build-test && ctest -R "^test_loop_parent_policy_propagation$" --output-on-failure` ⇒ 13/13 cases，224 assertions PASS。 |
| AC-A2 拒绝归因与错误信封；↔ V2/D4 | PASS | 单点映射断言：`map_denial_to_error_code(no_transport/denied_by_approval/denied_by_policy/no_policy)==PermissionDenied`。审计记录 `policy_result` 与 reason 一致（`executed` / `denied_by_approval` / `denied_by_policy` / `no_transport`）；caller chain/trace_id/tool_call_id 断言。创建期拒绝 E2E：“ADR-0099 V2/D4: 创建期 PermissionDenied 四处一致（harness E2E）” 在 `loop/execute_plan`（只显式 transport 轴 ⇒ `no_policy`）下断言：`ToolResult.meta.error_code==PermissionDenied` + `tool.execution.end` payload.error_code==PermissionDenied + `tool.audit.completed` args+meta error_code==PermissionDenied（经 ToolCoordinator+InMemoryBus 真实收集）。消融（手工）：将 `reason_from_approval_outcome` 中 `denied_by_policy` 映射临时改为 `denied_by_approval` ⇒ `test_loop_parent_policy_propagation` 红（2 assertions failed）；恢复后绿（224/224）。 |
| AC-A3 默认不变（负向回归；↔ V3/D3/D8） | PASS | 静态守卫：`count_lines_containing(src/pdk/include,"make_test_auto_callback(true)")` 三处均==0（测试内断言）。实测：`grep -rn "make_test_auto_callback(true)" src/ pdk/ include/` 无输出（exit 1，无命中）；`engine.cpp` 无该形态。默认宿主需审批调用仍被拒：`DSLEngine` 默认构造 + 需审批工具 ⇒ `PermissionDenied` + `invoked==0`。生产 `loop/*` 创建期默认路径（两轴未注入）仍走 `deny_without_parent_policy`/`no_transport`（真值表 + 既有 `test_subengine_security_defaults`/`test_subengine_policy_matrix` 在全量 ctest 中 PASS）。 |
| AC-A4 默认夹具不可传播；↔ V3/D3 | PASS | “D3/V3 宿主 provenance…”：默认构造后 `ToolCallContext.parent_approval` 全空（`policy_explicit/transport_explicit=false, policy==nullptr, transport空, depth==0, chain空, deadline无`）。需审批工具在默认宿主下被拒且 `invoked==0`。`set_execution_policy(PolicyMode::Agent)` 只置策略轴，不置 transport 轴、不注入 deadline/transport。空 callback 重置 transport 轴。 |
| AC-A5 多层嵌套；↔ V4/D5 | PASS | 深度三态（生产 `loop/execute_plan`，真实 .so dlopen）：depth=1（所求2）允许；depth=3（所求4，到顶）允许；depth=4（所求5）创建期拒绝 `max_nesting_depth` + `error_code==PermissionDenied` + 审计记录（`policy_result=max_nesting_depth`，`tool=loop/execute_plan`，`tool_call_id=/main/plan`）；两轴显式但 depth 到顶仍先深度检查拒绝；只显式 transport 轴（策略缺）创建期 `no_policy` + 审计记录。真实 2 级嵌套 A（`loop/execute_plan` → 子内 `loop/execute_plan` 孙，通过 `context` 注入孙 plan 避免 YAML fence 截断）：允许时两层审计链可辨（`loop/execute_plan:execute_plan#1` / `...#1 -> ...#2`），孙层执行到 `loop/decide_react`；拒绝时子层 `denied_by_approval` 且无 `#2` 记录。真实 2 级嵌套 B（`loop/run` plan_execute → 子内 `loop/execute_plan` 孙）：看到 `loop/run:run#1` 批准 `loop/execute_plan`，以及 `...#1 -> loop/execute_plan:execute_plan#2` 批准 `loop/decide_react`；`out.success==true`。实现修复：`pdk_entry.cpp` 子引擎内再调 `loop/execute_plan` 时用调用期 `call_ctx.parent_approval` 刷新 depth/chain（避免创建期快照导致链不增）。 |
| AC-A6 并发与请求标识；↔ V5/D6 | PASS | `ApprovalHandler` 单测：同一 `session_id/call_count_this_session` 连续两次审批 request_id 互不相同（废止旧拼接分支）；两个 handler 并行（`std::barrier`）生成的 request_id 互不相同。生产并行 loop：两路并行 `loop/execute_plan`（同 node_path、不同 run_scope）用 `std::barrier` 同步起跑、显式 `deadline=now+200ms`、总耗时 <5s；两路都成功；两个 request_id 互不相同；审计复合键 `(run_scope_id, caller chain, node_path)` 无碰撞（`run-scope-0|loop/execute_plan:execute_plan#1|/main/tc` 与 `run-scope-1|...`）。代码：`approval_handler.cpp` 全路径 `generate_request_id("req")`。 |
| AC-A7 transport 语义与归因拆分；↔ V6/D4/D7 | PASS | 真值表覆盖：空 transport ⇒ `no_transport`；非空 callback false ⇒ `denied_by_approval`；非空 callback 抛异常 ⇒ `denied_by_approval`（不崩溃，`invoked==0`）；策略 `should_execute=false`（两轴均显式）⇒ `denied_by_policy`；只显式策略轴+`should_execute=false` ⇒ `no_transport`（`!has_transport` 优先）；只显式策略轴+需审批 ⇒ `no_transport`。超时（协作式）：`apply_subengine_contract` 取 `min(parent_deadline, now+child_limit)`；测试断言 child_limit 更小时 timeout==child_limit，parent_remaining 更小时 timeout<=remaining 且>0；嵌套链上两次 timeout 单调不增。`engine.cpp` 用 `std::min/max` 计算 effective timeout。 |
| AC-A8 工具面零变更；↔ V7/D8 | PASS | 代码检查：`pdk/loop_agent/src/pdk_entry.cpp` 无新增宿主 `fs/*`/`shell/*` 转发注册；改动仅为契约传播/深度/链/创建期拒绝分支。`ToolFaceMode` 仍 `isolated`（`apply_loop_subengine_contract` 强制）。全量 ctest 中 `test_subengine_security_defaults` PASS、`test_subengine_policy_matrix` PASS、`test_subengine_error_code_e2e` PASS（后两者断言已同步 D6 链格式 `#depth`）。 |
| AC-A9 发布面 / ABI 判定；↔ V7/D2/D8 | PASS | `.rddf/reviews/loop-parent-policy-propagation-channel-abi.md` 已记录：`ToolCallContext` additive 成员 `ParentApprovalPropagation` ⇒ ABI breaking / 源码兼容；C′ 形态（`execution_policy.h` 前向声明 + 别名）⇒ `PDK_CONTRACT_DEPS` 仍 17 头不变；未新增 `PDK_EXTRA_PUBLIC_HEADERS`。守卫：`bash tests/test_sync_pdk_contract.sh` 4/4 PASS；`python3 tools/check_pdk_closure.py` rc=0；`bash scripts/verify_pdk_contract_face.sh` 0 错误。**独立仓构建验证（2026-12-27 归档前复跑）**：独立仓 `/workspace/main/hydraforge-pdk` 含本次发布头改动（`include/common/policy/execution_policy.h` +33 行）⇒ 独立构建树 `cmake -DCMAKE_CXX_COMPILER=g++-13` + `cmake --build` rc=0 / 0 error；`ctest` **3/3 PASS**；`examples/` **2/2 rc=0**（`model_catalog_demo` / `pdk_tool_demo`）⇒ V7 的「独立仓构建 + ctest + examples」闭合。独立仓改动**未 commit / 未 push**（发布需用户确认）。 |
| AC-A10 基线不减少 + ADR 已立；↔ V8/D8 | PASS | `ctest --test-dir build-test -N`=414，`ctest --test-dir build-test -N -LE must_realllm`=400（≥413/≥399）。全量回归：`ctest --test-dir build-test -LE must_realllm -j1 --output-on-failure` ⇒ **400/400 PASS**，rc=0（日志 `/tmp/opencode/ctest-full4.log`）。ADR-0099 已存在：`docs/adr/adr-0099-loop-parent-policy-propagation-channel.md`（状态 Approved，含 D1–D8/V1–V8/AC 映射）。 |

## V1–V8 对照

| ADR V | 判定 | 证据 |
|---|---|---|
| V1 两轴真值表 + 防空转 | PASS | 13-case 新测真值表；宿主 setter 组合规则；正向 `invoked==1` + 否定 `invoked==0` |
| V2 归因与错误信封四处一致 | PASS | `map_denial_to_error_code` 单点映射；ToolResult/Bus audit.completed/Bus tool.execution.end 一致（E2E）；审计 `policy_result`；消融先红后绿 |
| V3 默认不变 + 默认夹具不可传播 | PASS | 静态零基线 + 默认构造空载荷 + `invoked==0` + 全量回归 |
| V4 多层嵌套与深度上限 | PASS | 深度三态/到顶允许/超限拒绝+审计；真实 2 级嵌套（execute_plan 链 + run→execute_plan 链）；每层 caller chain 可辨 |
| V5 并发与 request_id 唯一化 | PASS | 同 session_id+call_count 两次唯一；并行 handler 唯一；并行 loop 两路 request_id 不同；审计复合键无碰撞 |
| V6 transport 语义与归因拆分 | PASS | 空/false/异常/策略拒分流正确；timeout 协作式 min(parent_remaining,child_limit) 单调不增 |
| V7 工具面零变更 + 发布面守卫 | PASS | 无 fs/shell 转发新增；sync-pdk 4/4；closure rc=0；contract face 0 错误 |
| V8 基线不减少 + ADR 已立 | PASS | 414/400 总量；400/400 PASS；ADR-0099 存在 |

## 关键实现证据（本次接手增量）

- 生产修复：`pdk/loop_agent/src/pdk_entry.cpp` 子引擎内再调 `loop/execute_plan` 时，用**调用期** `call_ctx.parent_approval` 刷新 depth/chain（创建期 binding 快照会导致多层同名 loop 深度不增、链撞键）。对应新增嵌套用例由红转绿。
- 既有测试同步（D6 格式）：`examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp` 的 `caller_source` 断言同步为含 `#1` 链格式；`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` tls 白名单行号按 ADR-0099 实际命中行同步。
- 发布面守卫：`bash tests/test_sync_pdk_contract.sh`（4/4 PASS）；`python3 tools/check_pdk_closure.py`（rc=0）；`bash scripts/verify_pdk_contract_face.sh`（0 错误）。
- docs 漂移：`python3 tools/docs_drift_audit.py` 初次报 active-status ctest 计数 drift（413→414）已修复；`python3 tools/check_rddf_status.py` OK。

## 消融记录

| 消融 | 方法 | 结果 |
|---|---|---|
| 归因映射 | 临时将 `reason_from_approval_outcome` 的 `denied_by_policy` 映射改为 `denied_by_approval`，重编 `test_loop_parent_policy_propagation` 后运行 | **红**（2 assertions failed，预期 deny_by_policy 的断言变红） |
| 恢复 | 恢复原映射并重编 | **绿**（224 assertions PASS） |

## 未执行 / 限制

- `must_realllm` 真实 LLM 套件未跑（`-LE must_realllm` 排除）；本次变更不触达 LLM provider 行为。
- 未做独立仓 commit/push（需用户确认）；仅离线同步（`PDK_SYNC_NO_GIT=1`）。
- 归档门（tasks 勾选/sidecar/openspec archive/合入 main/improvement SHIPPED/ADR-0099 tracking 回填）由后续步骤执行；本报告记录当前验证状态。

[Reverse Indicator]
+ new_up: ADR-0099 AC-A1..A10 验证证据落盘（400/400 ctest PASS；新测 13 cases/224 assertions；归因消融先红后绿）
- old_down: drop_ratio=0%（400/400 全绿；既有断言仅同步 D6 链格式/白名单）
failure_traces: N/A
ablation: denied_by_policy→denied_by_approval 映射消融=红，恢复=绿
context_ids: N/A
