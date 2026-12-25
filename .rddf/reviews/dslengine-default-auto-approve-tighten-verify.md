# dslengine-default-auto-approve-tighten — 验收报告

- **change**: `dslengine-default-auto-approve-tighten`
- **branch**: `openspec/dslengine-default-auto-approve-tighten`
- **worktree**: 主仓 `/workspace/main/HydraForge`（design.md §6：弃用 worktree，已记账）
- **日期**: 2026-12-26
- **角色**: general（本 session 解析落 default ⇒ 门控按 general 执行；未切 builder/verifier）
- **判据来源**: ① `openspec/changes/dslengine-default-auto-approve-tighten/proposal.md` AC-B1..B9；② `docs/adr/adr-0098-global-approval-default-tighten.md` D1–D6 / V1–V7；③ `.rddf/plans/dslengine-default-auto-approve-tighten.md` Task 1–9
- **ctest 基线**: `/tmp/opencode/ctest_before.txt`（`-LE must_realllm`，412 total / 398 run）
- **ctest 最终**: `/tmp/opencode/ctest_final2.log`（rc=0，100% tests passed, 0 failed out of 398）
- **结论**: **PASS（AC-B1..B9 证据齐；例外登记见 AC-B6/AC-B9）**

## AC 逐条判定

| AC | 判定 | 证据（命令 / 文件 / 结果） |
|---|---|---|
| AC-B1 默认 fail-closed（↔ D1/V1） | PASS | `tests/test_default_approval_surface.cpp`：`ADR-0098 D1/V1: 默认无审批通道 ⇒ 需审批调用 fail-closed`（PermissionDenied / invoked==0）+ `ReadOnly 工具未被误伤`（ok==true / invoked==1）+ V1 矩阵（构造器 / `set_execution_policy(Agent)` 两条路径）+ Plan/Yolo/ToolCoordinator/子引擎契约对照路径不变；`./build-test/tests/test_default_approval_surface` ⇒ 14/14 PASS，132 assertions。 |
| AC-B2 归因与 wire code（↔ D2/V2） | PASS | ① 原因断言：`ApprovalHandler` 四步映射测试覆盖 `no_transport` / `denied_by_approval` / `denied_by_policy` / `approved`（`test_default_approval_surface.cpp` `D2: ApprovalHandler 四步判定映射为结构化 outcome`）。② wire code：宿主路径 `test_default_approval_surface.cpp` `D2: 宿主路径拒绝产出 canonical PermissionDenied（typed 信封）` ⇒ `err.code()==PermissionDenied` + `is_retryable()==false`；ToolCoordinator 投影点 `D2: ToolCoordinator 投影点拒绝 ⇒ ToolResult.meta.error_code == PermissionDenied` ⇒ `ok==false`/`error_code==PermissionDenied`/`meta["error_code"]=="PermissionDenied"`/`invoked==0`/bus `tool.audit.denied`。③ 消融（`/tmp/opencode/ablation_drill.sh`，日志 `/tmp/opencode/ablation_drill.log`）：消融1 `no_transport→denied_by_approval` ⇒ 原因测试红（5 passed / 1 failed）；恢复后绿（6/6）。消融2 `ToolCallDeniedError→std::runtime_error` ⇒ typed 信封测试红（2 passed / 1 failed）；恢复后绿（6/6）。④ 子引擎对照：`test_subengine_security_defaults` + `test_subengine_policy_matrix` + `test_tool_coordinator` 全 PASS（见 ctest）。 |
| AC-B3 唯一显式 opt-in（↔ D3/V3） | PASS | `DSLEngine::set_approval_callback(ApprovalCallback)` 为唯一直接 handler transport 注入 API（`engine.h:208` / `engine.cpp:505`）；基线 diff（`rg "set_approval_callback|ApprovalCallback" src/core/engine.h`）无第二直接 handler 入口（`set_tool_coordinator` / `apply_subengine_contract(contract.transport)` 不计）。组合规则用例：allow-all 成功 / deny ⇒ `denied_by_approval` / 空 callback 重置为 no_transport / `set_execution_policy` 保持显式 callback / 重复注入覆盖 / 契约绑定引擎拒绝（返回 false，不改状态）/ 在途 run() 注入失败（返回 false，不改状态）—— 均在 `test_default_approval_surface.cpp` PASS。 |
| AC-B4 无新增逃生口（静态守卫；↔ D4/V4） | PASS | `bash scripts/check-no-auto-approve.sh` ⇒ rc=0：`AUTO_APPROVE 形态命中 = 0`、`auto_approve 形态命中 = 0`、`uncensored 形态命中 = 0`、`非测试面 make_test_auto_callback 调用点（src/pdk/include） = 0`。扫描白名单=src/pdk/include/scripts/tools/examples（排除 tests/build/.git/守卫自身/*.md）；`--exclude` 置于 `--include` 之后（GNU grep 顺序）。守卫纳入 ctest：`test_default_approval_surface` case `ADR-0098 V4: 静态守卫脚本判定非测试面无自动批准入口` PASS。 |
| AC-B5 迁移清单可机判（↔ D5/V5） | PASS | `openspec/changes/dslengine-default-auto-approve-tighten/migration-manifest.md`（生成器 `/tmp/opencode/gen_migration_manifest.py`；四类构造点 189 站点：A_from_markdown 107 / B_from_file 7 / C_default_ctor 16 / D_vector_ctor 59）。三类分栏：①受影响3 / ②显式注入23 / ③不受影响49；含 D6 四处过期文本登记（§⑤）+ `is_retryable` 翻转登记（§④）+ 非构造点改动登记（§⑦）+ 测试面豁免登记（§⑧）。ctest 集合比较：before=412（`-LE must_realllm` 398 运行）/ after=398 运行，新增=`test_default_approval_surface`，删除=0（must_realllm 14 条仍在总表、仅 `-LE` 过滤）；`100% tests passed, 0 tests failed out of 398`（`ctest_final2.log` rc=0）。总数 412≥411；有效 PASS 398≥397。`bash tests/test_sync_pdk_contract.sh` ⇒ 4/4 PASS。发布面头清单不变（`test_sync_pdk_contract.sh` Test 1=17 头）。 |
| AC-B6 examples 面（↔ D6/V6） | PASS（含 1 条预存缺陷登记） | 逐个运行记录（`/tmp/opencode/examples_ac_b6.log`，2026-12-26）：`agent_loop` rc=0；`agent_simple` **rc=1（预存缺陷，非本 change 引入）**：修复了本 change 暴露的两处（builtin `calculate` 重复注册 / decorator 包装后 Mock dynamic_cast）后仍因 DSL 节点解析失败 `Next node not found: prepare` 退出——该 DSL/解析问题与审批默认面无关，示例亦未纳入 ctest；已最小修复可修复项并登记；`meta_loop` rc=0；`pdk_chat_demo --mock --mode print` rc=0（ToolCoordinator 路径未误改）；`pdk_chat_demo_evolution` mock rc=0；`phase1_model_router_plugin --mock` rc=0；`phase1_plugin_demo` rc=0；`phase5_yield_token_generator --mock` rc=0（修复了预存 mock-provider 注入问题：装饰器包装后 dynamic_cast 失败）；`pkm_temporal_demo` blocking/async-poll/signal/idempotent rc=0；`slice_01_tool_call --mock` rc=0；`turn_loop` rc=0（`HYDRAFORGE_PLUGIN_PATH` 指向 build-test/pdk）。`pdk_chat_demo` 相关 ctest 过滤全 PASS（`ctest -R pdk_chat` 31/31）。 |
| AC-B7 test-only 豁免可审计（↔ D4/V5） | PASS | `make_test_auto_callback` 非测试面调用点 = 0（`check-no-auto-approve.sh`）；定义保留于 `src/common/policy/approval_callbacks.{h,cpp}`（不计调用点）；测试面命中见 manifest §⑧（共 18 文件，均为 `tests/` 或 `examples/*/tests/`）。`tests/test_subengine_security_defaults.cpp` 已将「基线==2」断言替换为「非测试面调用点 == 0」口径（`:215-218`）。 |
| AC-B8 回滚边界与回滚演练（↔ D5/V7） | PASS | 无配置/开关/env 可重开全局自动批准（守卫 + 代码结构：默认 callback 为空、无分支读取 env/config）。回滚演练（`/tmp/opencode/rollback_drill.sh`，日志 `/tmp/opencode/rollback_drill.log`，2026-12-26）：将 `set_approval_callback` 临时改为“禁用 opt-in（恒返回 false，不改状态）”并保留空默认 callback ⇒ 重编后默认负向用例 `ADR-0098 D1/V1: 默认无审批通道 ⇒ 需审批调用 fail-closed` **PASS**（5 assertions）；显式 opt-in 用例 **FAIL**（证明 drill 生效）；恢复原文件后 `git diff --stat` 仅为已知修改。结论：回滚制品未恢复隐式自动批准。第②段未作为独立提交/部署点。 |
| AC-B9 真 LLM / 集成面登记（↔ D6/V6） | PASS（登记=完成；通过≠全部） | 环境：`DEEPSEEK/MINIMAX/DASHSCOPE` key 已 set；`curl https://api.deepseek.com/v1/models` ⇒ HTTP 200。命令：`timeout 3000 ctest --test-dir build-test -L must_realllm --output-on-failure -j1`（日志 `/tmp/opencode/realllm_run.log`）。结果 4/14 PASS，10/14 FAIL（**均 environment_blocked / provider_error，非审批/拒绝回归**）：`test_e2e_real_llm` FAIL（deepseek-chat Insufficient Balance）；`test_e2e_real_llm_generate_subgraph` FAIL（`result.has_value()==false`，provider 返回空/失败）；`test_e2e_real_llm_multi_turn` FAIL（`r1.ok==false`）；`test_e2e_real_llm_errors` PASS；`test_loop_agent_plan_execute_realllm` FAIL（Plan phase returned empty / error_code null）；`test_l2_real_llm_e2e` FAIL（json null type_error，provider 响应异常）；`test_distillation_capture_training_real_llm` FAIL（output empty）；`test_generate_subgraph_real_llm` PASS；`test_gepa_loop_real_llm` PASS；`test_harness_mutation_proposal_real_llm` FAIL；`test_pdk_chat_session_harness_real_llm` PASS；`test_plan_execute_realllm` FAIL（plan phase empty LLM response）；`test_react_loop_real_llm` FAIL（多次 Insufficient Balance + 2 断言失败）；`test_skill_compiler_real_llm` FAIL。日志中 `denied/no_transport/approval` 计数 = 0。登记为 `environment_blocked`（余额/空响应），未因本 change 静默删除/跳过。 |

## P0 / 关键守卫证据

- `bash scripts/check-no-auto-approve.sh` ⇒ rc=0（4 项 0 命中）
- `bash tests/test_sync_pdk_contract.sh` ⇒ 4/4 PASS
- `python3 tools/check_pdk_closure.py` ⇒ rc=0（J3 一致；同步后）
- `PDK_SYNC_NO_GIT=1 PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh` ⇒ rc=0（独立仓 build+ctest 3/3+examples 2/2；未 commit/push；日志 `/tmp/opencode/pdk_sync_offline.log`）
- `cmake --build build-test --target test_default_approval_surface -j1` ⇒ PASS（14/14）
- `ctest --test-dir build-test -LE must_realllm --output-on-failure -j1` ⇒ `100% tests passed, 0 tests failed out of 398`，rc=0（`/tmp/opencode/ctest_final2.log`）
- ablation drill：`/tmp/opencode/ablation_drill.log`（两项均先红后绿）
- rollback drill：`/tmp/opencode/rollback_drill.log`（默认负向仍 PASS，opt-in 被禁用后 FAIL，恢复后 diff 仅本 change）

## 反向指标（[Reverse Indicator]）

- `+ new_up`: DSLEngine 全局默认审批面从隐式 auto-approve 收紧为 fail-closed（no_transport）；显式 opt-in 唯一入口 `set_approval_callback`；D2 四值 outcome + typed PermissionDenied 信封；静态守卫 + 迁移清单 + 回滚演练落地。
- `- old_down`: 0（全量 ctest 398/398 PASS；pdk_chat 31/31 PASS；subengine/policy/coordinator 定向回归全绿；examples 除 1 条预存 DSL 缺陷外 exit 0）
- `failure_traces`: 本次发现并修复 3 个默认收紧暴露点（`pkm_temporal_demo` mock 场景需审批、`test_dangerous_command_guard` AC-3 夹具未注入、独立仓 `tool_result.h` 发布面漂移）；`agent_simple` 预存 DSL 节点解析失败（与本 change 无关，已登记）。
- `ablation`: 见 `/tmp/opencode/ablation_drill.log`（原因折叠/typed 信封回退均可被测试捕获）；`/tmp/opencode/rollback_drill.log`（禁用 opt-in 回滚不恢复隐式自动批准）。
- `context_ids`: N/A（本地实现 change，非 ContextRequest 评测）

## 遗留 / 不在范围

- `agent_simple` 预存失败（`Next node not found: prepare`）——与审批默认面无关；未扩大范围修 DSL。
- `hydraforge-pdk` 独立仓有未提交同步产物（`include/core/types/tool_result.h`），未 commit/push（需用户确认）。
- 未改 ADR-0098 正文（architect 面）/ 未回填 adr_lint tracking 标记 / 未改 `.rddf/improvements/*.md`。

