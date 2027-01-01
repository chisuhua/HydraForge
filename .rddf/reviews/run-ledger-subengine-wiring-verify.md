# run-ledger-subengine-wiring — 验收报告（builder 自验收 · 2027-01-02）

- **判据来源**：`openspec/changes/run-ledger-subengine-wiring/proposal.md` 的 `## Acceptance`（AC-1..AC-14）；
  设计约束落 `openspec/changes/run-ledger-subengine-wiring/design.md`（D1–D6）。
- **工作树 / 分支**：`.rddf/wt/run-ledger-subengine-wiring`（branch `openspec/run-ledger-subengine-wiring`）
- **基线（change-base）**：`42914842ff543304f0043d31557132cd87f17792`（`git rev-parse HEAD` 实测）
- **已用轮次**：builder 自验收第 1 轮（本轮修 3 个失败用例 → 补齐 AC 缺口 → 全量门禁绿）
- **结论**：AC-1..AC-14 逐条有工具证据（见下）；**未写「D4 已闭合 / V4 判据全证」**（AC-12 负向约束）

## 逐条判定与证据

### AC-1（范围锁 / baseline）— PASS
- 基线：`git rev-parse HEAD` = `42914842ff543304f0043d31557132cd87f17792`。
- 改动文件（`git status --short` 实测）：
  - 生产：`pdk/loop_agent/src/pdk_entry.cpp`、`include/agenticdsl/pdk/agent_loops/loop_phases.h`、
    `src/modules/executor/node_executor.{h,cpp}`、`src/modules/scheduler/execution_session.{h,cpp}`、
    `src/common/tools/registry.cpp`、`pdk/chat_session/src/agent_harness.cpp`、
    `src/common/llm/run_scope_provider.h`（design D1 选定载体，proposal「经 `RunScopeProvider`」选项之一；
    该载体被 proposal 显式允许，非白名单外静默扩围）、
    `src/common/tools/coordinator_backend.cpp`（`ToolCallContext.run_ledger` 生产赋值点；proposal「谁负责填充
    `cx.run_ledger` 由 design 定」⇒ design D1 已写明）、
    `src/modules/executor/CMakeLists.txt` / `src/modules/scheduler/CMakeLists.txt`（`agenticdsl_runtime` 依赖补登，
    修复既有静态库链接顺序导致的 `RunLedger` undefined reference）。
  - 文档/工件：`openspec/changes/run-ledger-subengine-wiring/{design.md,tasks.md}`、
    `.rddf/improvements/run-ledger-subengine-wiring.md`（H4 附录，AC-13）、
    `docs/active-status.md`（ctest 计数，drift 守卫实测要求）、
    `.rddf/roadmap/objectives/objective-loop-runtime-hardening.md` §11 台账、本报告。
  - 测试：`tests/test_run_ledger_subengine_wiring.cpp`（新）、`tests/test_run_ledger_provider_llm_tool.cpp`（新）、
    `tests/CMakeLists.txt`（新测试的 export-dynamic / LoopAgent 依赖 / link，既有测试注册模板）、
    `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（旧断言迁移，AC-11）。
- 未碰 ADR / `lib/**` 语义文件 / Gate 条件（`git status` 实测无 `docs/adr/**`、无 `lib/**` 改动）。

### AC-2（四个物理调用点行为断言）— PASS
`ctest --test-dir build-test -R "test_run_ledger" --output-on-failure`（实测 10/10 passed）：
- `loop_phases.h` `run_plan_phase`/`run_verify_phase`：用例 `loop_phases run_plan_phase / run_verify_phase submit one ledger entry per response`
  （`entry_count`/`commit_count` +1、`total()` token = 5/3、7/4、`inflight_calls()==0`）。
- `run_process_task`（`pdk_entry.cpp:run_process_task`）：`loop/process_task (run_process_task) submits one ledger entry per response`
  （`entry_count==1`、`commit_count==1`、token 6/2、inflight 0）。
- `loop/run_plan` 工具（`ToolCallContext.run_ledger` 载体）：`loop/run_plan tool passes ToolCallContext.run_ledger to loop_phases`
  （条目 1、token 4/2）。
- `node_executor.cpp` `execute_generate_subgraph`：`generate_subgraph submits ledger entry per provider response (node_executor)`
  （条目 1、token 7/5、`llm_calls_used()==1`、inflight 0）+ 未挂账本对照 `entry_count==0`。
- `ProviderLLMTool` 非流式：`loop/run (react) llm_call via ProviderLLMTool submits one ledger entry`
  （`entry_count>=1`、token ≥5/≥2、`commit_count>=1`）。
- `ProviderLLMTool` 流式（`:78` `generate_stream_delta`）：`tests/test_run_ledger_provider_llm_tool.cpp`
  `ProviderLLMTool generate_stream_delta submits one ledger entry per stream`（5 cases / 37 assertions 全绿；
  白盒包含 `pdk_entry.cpp` 直接构造 TU-local `ProviderLLMTool`）。

### AC-3（`call_id` 来源）— PASS
`run-ledger: forged call_id is rejected by submit`：自造 id `submit` 返回 false 且 `entry_count()==0`；
反向对照 `issue_call_id()` 签发 id 可提交（`entry_count()==1`）。

### AC-4（ProviderLLMTool 非流式 + 流式 + 空文本异常）— PASS
- 非流式 `admit`/`submit`：`ProviderLLMTool::generate`（见 AC-2 用例 + 空文本/失败响应用例）。
- 流式 `admit`/`submit`：`generate_stream_delta` 经 `LlmCallAdmitGuard`；无流 ⇒ release。
- 精度枚举：`tokens_generated==0` 断言 + 账本 `input_tokens.precision == unavailable` / `output_tokens.precision == unavailable`
  断言（`ProviderLLMTool generate_stream_delta submits one ledger entry per stream`，不得 0 伪装 exact）；
  design D2 写死「`tokens_generated=0` 且 token 维精度 = `unavailable`」。
- 空文本 throw 路径：`ProviderLLMTool empty-text throw still submits token usage`（`REQUIRE_THROWS_AS`；
  `entry_count==1`、token 3/4 exact、inflight 0）。实现 = 先 `submit`（disarm guard）再 `throw`。

### AC-5（SubengineBudget 父子真值表生产接线 + 三轴）— PASS
- `grep -rn 'SubengineBudget' src pdk include --include='*.cpp' --include='*.h' | grep -v run_ledger` 命中 >0
  （实测命中 `node_executor.h` / `execution_session.{h,cpp}` 多处）。
- 生产 `admit(kind, child)` 调用点：`execution_session.cpp`（`llm_call`/`node`/`subgraph_depth` 三轴，`subengine_budget_.get()`）；
  `admit("llm_call", subengine_budget_.get())` 实测命中 `execution_session.cpp:72` 与 `:325`。
- 适配器：`ExecutionSession` 构造内从 `budget_controller_->get_budget()`（`/__meta__ execution_budget`）构造
  `SubengineBudget` 三轴全映射；owner = `ExecutionSession`（per invocation `shared_ptr` 成员），lifecycle = session；
  `NodeExecutor` 持非拥有指针。**write-up 落 `design.md` §D4**。
- 三轴逐轴测试（生产路径）：
  - `node`：`ExecutionSession admit(node) uses SubengineBudget from /__meta__ execution_budget`（max_nodes=1 → 第 2 节点
    `Node limit reached`）；`ExecutionSession admit(node) honours parent RunLimits via ledger`。
  - `llm_call`：`ExecutionSession /__meta__ max_llm_calls denies a second generate_subgraph`（child 计数随真实响应增长后
    拒第 2 次 + 第 2 次无条目/无泄漏）；`ExecutionSession parent RunLimits.max_llm_calls denies a second generate_subgraph`（父侧取 min）。
  - `subgraph_depth`：`ExecutionSession /__meta__ max_subgraph_depth terminates gracefully without leaking`
    （优雅收尾 + 未消费 llm 预约 release + `llm_calls_used()==1`）。
- `min(父剩余, 子剩余)` 并发原子预留：既有 `tests/test_run_ledger_truth_table.cpp` T15（`并发分支竞争：原子预留只放行一个`）
  在本次全量 ctest 中 PASS；`RunLedger::admit` 锁内原子预留。

### AC-6（`ToolCallContext.run_ledger` 消费点）— PASS
- `grep -n 'run_ledger' src/modules/executor/node_executor.cpp` 有新增命中（submit/issue/release/admission guard/`tool_ctx.run_ledger = run_ledger_`）。
- 挂账本入账用例见 AC-2；「未挂账本行为逐字不变」：
  - `generate_subgraph submits ledger entry per provider response (node_executor)` 第二段（无 ledger ⇒ `entry_count==0`）；
  - `Without a ledger, /__meta__ budget still uses the local counter path`（无 ledger ⇒ 走旧局部计数器 `Node limit reached`）；
  - `ProviderLLMTool without a ledger keeps legacy behavior`（5 cases 全绿）。

### AC-7（`release` 早退路径）— PASS
- `generate_subgraph provider error releases the admit reservation`：provider error ⇒ `entry_count==0`、
  `inflight_calls()==0`、`llm_calls_used()==0`（catch 内按 `ledger_admission_open` release；已 submit 后 disarm）。
- `harness ExtensionDenied early-exit releases the admit reservation`：`entry_count==0`、`inflight_calls()==0`、`llm_calls_used()==0`。
- `harness provider exception releases the admit reservation`：异常抛出后 `inflight_calls()==0` / `llm_calls_used()==0`。
- `ProviderLLMTool generate_stream_delta releases admit when provider has no stream`：`entry_count==0` / inflight 0 / used 0。
- 「已 submit 后不得 release」：`LlmCallAdmitGuard` / `HarnessLedgerGuard` 在 submit 后 `disarm()`（代码 + `inflight_calls()==0`
  且 `llm_calls_used()` 与已提交响应数相符的断言共同守卫）；`release` 无 call_id 粒度的并发固定沿用既有 T15。

### AC-8（防双写 / 去重对拍）— PASS
- 一次响应 ⇒ `entry_count==1 && commit_count==1`；重复 `submit(same_call_id, same_usage)` 仍 1
  （`RunLedger::submit is idempotent for the same call_id`）。
- `CostTrackingDecorator + cost_callback_ does not double count local USD`：单次响应本地 USD 只增一次
  （`after - before == Approx(7 * 0.00000015)`）；实现 = `src/common/tools/registry.cpp` 移除 3 处 `cost_callback_` 调用。
- `TrackingStream` 估算调用：`CostTrackingDecorator TrackingStream records local USD once for a streamed LLM tool`
  （流式经装饰链 `TrackingStream` 记一次 `max_tokens` 估算，registry 不再叠加）。

### AC-9（两条夹具分开）— PASS（口径写于 design D5）
- (a) 混合 run 等式（裸 mock chain）：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 迁移为
  `tokens_used == 21`（harness 14 + 内层 generate_subgraph 7）、`entry_count == 3`、`commit_count == 3`；
  `ctest -R test_meta_loop_bridge` PASS。
- (b) 不双写（`set_llm_provider` + `CostTrackingDecorator` 链）：见 AC-8 两用例。
- **失败响应计入 `commit_count` 口径**（写于 `design.md` §D5）：harness / `ProviderLLMTool` 的 `submit` 位于 `!resp.ok`
  判断之前 ⇒ 失败 provider 响应**计入**（unavailable 维度）；`generate_subgraph` provider error（`!has_value()`）/ 早退 `release`
  不产生条目；流式终态（ok/error/cancel）计入 unavailable。

### AC-10（局部 `max_llm_calls` × 账本真值表：design 先定义合并规则）— PASS
- 合并规则（`design.md` §D4）：挂账本 ⇒ `RunLedger::admit(kind, subengine_budget_)` 唯一准入，局部 `ExecutionBudget`
  计数器不再扣（`DSL_CALL` 在响应点 admit；`GENERATE_SUBGRAPH` attempt0 在 `execute_node`，attempt>0 走
  `llm_call_consumer_`→`ledger->admit`；depth 优雅收尾并 release 未消费 llm 预约）；未挂账本 ⇒ 旧局部路径逐字不变。
- 三轴增量测试：「挂账本 + 局部限额 + 子限额」覆盖见 AC-5 列出的用例 + AC-6 未挂账本对照；
  `SubengineBudget three axes admit/deny via RunLedger truth table` 覆盖三轴真值表。
- 不双扣/不逃逸：`/__meta__ max_llm_calls` 与 `parent RunLimits.max_llm_calls` 用例断言 `llm_calls_used()` 等于已提交响应数；
  `SubengineBudget` 的 `min(父, 子)` 归因由既有 T1–T16 保留。

### AC-11（旧断言按迁移改写不删）— PASS
- `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`：`git diff --stat` = 13 insertions / 5 deletions；
  `grep -c '^TEST_CASE'` 改动前后均 **32**（无删除用例）；无 `SKIP` / `[.]` / `must_realllm` 新增。
- 迁移：`tokens_used == 14` → `21`；新增 `run_ledger->entry_count()==3` / `commit_count()==3`。

### AC-12（ADR 指针回填 = 两段式）— PASS（builder 侧 done-when）
- **architect 待办**：ADR-0096 D4 注记末尾追加已立项指针括注（候选名 `run-ledger-subengine-wiring` → 实名），不改已有注记句。
- 本报告与 commit 均**不写**「D4 已闭合 / V4 判据全证」类结论；本 change 未改任何 ADR。

### AC-13（H4 附录完整性）— PASS
- 附录 H4（`.rddf/improvements/run-ledger-subengine-wiring.md`）所有行均给「处置 + 归属人」：
  - `skill_interpreter.cpp:862` → 明确非本 run 账本面（API 无 run scope/ledger 句柄；无生产接入）＋ owner: planner；
  - `chat_session.cpp:2256` → 明确非本 run 账本面（公开 API 不在 `chat()` 的 run_ledger 挂载窗口内）＋ owner: planner；
  - `node_executor.cpp` `execute_yield`（YIELD `generate_stream`）→ **应纳入 run 账本（另案，不捞入本 H1）**＋ owner: planner 另案立项
    （AC-13 明文禁止静默捞入 H1 ⇒ 本 H1 未改 `execute_yield`）；
  - 其余全局 `generate_stream(`：逐点核查完成（装饰器/适配器透传、`agent_harness.cpp:620` 已接面、`pdk_entry.cpp:131` 纳入 H1、
    YIELD 另案、examples 透传），无「待 H4 分类输入补全」空行。
- `grep -n "待 design\|待设计\|待 H4"` 附录表内 0 命中（仅 metis/AC 描述历史文本另有字样）。

### AC-14（门禁 + 验收报告 + 台账）— PASS
- 全量门禁：`nice -n 10 ctest --test-dir build-test -LE must_realllm -j<budget> --output-on-failure`
  ⇒ **100% tests passed, 0 tests failed out of 405**（`housekeeping_pdk_closure` worktree 下 Skipped，非失败）；
  首次全量跑暴露 1 处 `housekeeping_tool_sensitivity` 违规（`loop/run_plan`/`loop/run_verify` contextual 注册缺
  `sensitive_output`）→ 已补 `.sensitive_output = false` 并重跑全量通过。
- commit-gate 验证命令全绿：`cmake --build build-test`（rc=0）、`ctest -LE must_realllm`（rc=0）、
  `tools/adr_lint.py` rc=0、`tools/docs_drift_audit.py` rc=0（先修 `docs/active-status.md` ctest 417→419 计数）、
  `tools/check_adr_status_parity.py` rc=0、`tools/gen-improvement-index.py --check` rc=0（139 份一致）、
  `tools/check_rddf_status.py` rc=0、`tools/check_agents_md_shape.py` rc=0、`tools/verify_agents_migration.py` rc=0、
  `tools/check_improvement_ledger.py` rc=0、`openspec validate --specs` rc=0（143 passed / 0 failed）。
- 台账：objective §11 append-only 行（见下方记录）。
- 本报告路径：`.rddf/reviews/run-ledger-subengine-wiring-verify.md`。

## 遗留清扫结果（本次范围）

- 清除：上轮遗留的 `test_run_ledger_subengine_wiring` 3 个失败根因 = 新测试目标未加 `-Wl,--export-dynamic` /
  `LoopAgent` 依赖（dlopen `DSLEngine::run` undefined symbol）→ 已在 `tests/CMakeLists.txt` 修正（同既有
  `test_subengine_wire_envelope` 先例）；不涉及生产逻辑。
- 修正（本轮改代码）：`ProviderLLMTool::generate` 空文本路径由 `release` 改为先 `submit` 再 `throw`（AC-4）；
  admit→submit 异常路径补 RAII guard / try-catch release（ProviderLLMTool 两路径、run_process_task、loop_phases 两 phase、
  harness、generate_subgraph）；`loop/run_plan|run_verify` 补 `.sensitive_output = false`；
  静态库链接顺序（`agenticdsl_runtime`）补登 `executor`/`scheduler` 的 CMake 依赖。
- 本次范围内无残留 TODO / 半截实现 / 注释掉的代码 / 临时调试日志 / 被 skip 的测试 / 未替换的 mock（新增测试内
  `grep TODO|FIXME|XXX|skipped|SKIP|[.]` 0 命中；被 skip 的 `housekeeping_pdk_closure` 为 worktree 布局既有 Skip）。
- 范围外历史遗留只登记不清理：YIELD 节点流式调用归另案（H4 附录处置）；SkillInterpreter / switch_branch_with_summary
  明确非本 run 账本面（H4 附录）。
- 流式 `ProviderLLMTool` 在生产子引擎中暂不可达（子引擎不设 stream sink）—— 已知残留记录于 design D6，本 change 不新增能力。

## 失败项与路由建议
无（0 失败；无需回 build/planner 项）。
