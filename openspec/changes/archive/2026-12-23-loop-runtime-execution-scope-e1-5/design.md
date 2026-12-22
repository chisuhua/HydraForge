# loop-runtime-execution-scope-e1-5 — Design

> 配套：`proposal.md`（生成自 improvement `loop-runtime-execution-scope-e1-5`）、`specs/loop-runtime-execution-scope-e1-5/spec.md`、`tasks.md`、实施计划 `.rddf/plans/loop-runtime-execution-scope-e1-5.md`。
> 架构依据：ADR-0096（✅ Approved）+ [ADR-0096 v1.1 amendment](../docs/adr/adr-0096-v1-1-amendment-verification-testability.md)（✅ Approved 2026-12-22）D3.2 原子归属矩阵；ADR-0094 D5/V7；ADR-0097（工具面/审批/审计，不含 provider 传播）。

## 1. 目标与范围

**目标**：闭合 ADR-0096 v1.1 amendment D3.2 矩阵中归 E1.5 的 9 个可测子项（V1-a/c/d/e/f、V2-c/d/e、V5-b），其中 **2 处为实现缺陷**（V1-d 嵌套子引擎 provider 传播、V2-d fork 分支内 `loop/process_task` 的 TLS provider + 空 token）。

**In Scope**（逐行对应 D3.2）：

1. `loop/run` / `loop/execute_plan` / `loop/process_task` 的 provider 解析纳入 run scope resolver（scope 命中 = 唯一权威，TLS 仅 legacy 兜底）。
2. 嵌套子引擎（`loop/run` → `loop/execute_plan`）与 fork 分支内 `tool_call` 继承父 run 的 scope resolver + cancel token（不新建 child scope）。
3. 取消域贯通：外部 token → 工具中 / fork 分支内 tool_call / 并行 tool worker 批次。
4. 补测试：V1-a / V1-c / V1-e / V1-f / V2-c / V2-e；V5-b 回滚切换演练（输出对照）。
5. 判别力：3 个变异实验（临时移除修复 ⇒ 对应用例必须 FAIL，记录后恢复）。

**Out of Scope**：ADR-0096 V3/V4（E2）、V5-c / V6-c / V6-d（E2）、FT-1/FT-2、同一 session 并发 `chat()`、ADR-0097 工具面/审批/审计、硬实时取消。

## 2. 现状（as-built，2026-12-22）

| 路径 | 现状 | 问题 |
|---|---|---|
| `loop/run`（`pdk/loop_agent/src/pdk_entry.cpp:900-1085`） | 非 contextual 注册；直接读 `tls_parent_provider`（`:942,:953,:989`）与 `args.cancellation_id` token | harness scope 命中时 provider 不经 resolver；fork 分支内工具无 scope token |
| `loop/process_task`（`:372-394` + `:829-848` 注册） | 直接读 `tls_parent_provider`；`generate(req, std::stop_token{})` | TLS 权威（违反 D2/D5）+ 取消不贯通（空 token） |
| `loop/execute_plan`（`:409-431` + `:769-787` 注册） | 直接读 `tls_parent_provider`；child engine 用 `*tls_parent_provider` + 空 token | 嵌套子引擎不经 scope；取消不贯通 |
| `register_react_support_tools_for_child`（`:212-296`） | 用 `child.register_tool`（非 contextual）注册 `loop/process_task` / `loop/execute_plan` | child 内工具拿不到 scope resolver / token |
| `loop/meta_loop`（`:797-821` → `run_meta_loop` `:602-620`） | E1 已改为 contextual + scope resolver + `RunScopeProvider` | 本次不改（作为范式复用） |

## 3. 架构决策

### D1 — scope 绑定载体：文件内 `LoopScopeBinding`（**不**改 `ToolCallContext` 结构）

```cpp
// pdk/loop_agent/src/pdk_entry.cpp（内部）
struct LoopScopeBinding {
  ::agenticdsl::LlmProviderResolver resolver{};  // scope 命中 ⇒ 唯一权威来源（调用时求值）
  std::stop_token token{};                        // 取消域（外部 token / request_stop）
  bool scope_hit = false;                         // true ⇒ 不得读 TLS
};
```

- 由 `ToolCallContext`（`llm_provider_resolver` / `cancel_token`）构造：`scope_hit = static_cast<bool>(ctx.llm_provider_resolver)`。
- **不新增第二套 provider 上下文载体**（ADR-0096 选项 C 已否决）：`ToolCallContext` 字段不变；child engine 的工具闭包捕获的是**同一个** `LoopScopeBinding`（含 resolver 函数对象，**不是**裸 `ILLMProvider*` 权威）。
- **解析优先级**（与 E1 `run_meta_loop` 同口径）：`scope_hit` ⇒ 只调 `resolver()`；`resolver()` 返回 null 或未命中 ⇒ 回落 `tls_parent_provider`（legacy 直调兜底）。scope 命中时**不读** TLS。

### D2 — `loop/process_task` / `loop/execute_plan` / `loop/run` 改为 contextual 注册

- 三者在主 registry 用 `register_tool_function_contextual` 注册，handler 从 `ctx` 构造 `LoopScopeBinding`。
- 文件级 `run_process_task(args, binding)` / `run_execute_plan(args, binding)` 改为显式接收 binding（不再在函数体内直接读 TLS 作为权威；scope 命中时按 D1 取 resolver）。
- `run_process_task` 的 `generate` 改用 `binding.token`（scope token 优先；legacy 无 scope 时以空 token 保持旧行为）。
- legacy 直调（`loop/set_parent_provider` 后无 context）走 TLS 兜底，行为与既有测试一致。

### D3 — child engine 继承父 scope（V1-d / V2-d）

- `run_execute_plan` 与 `loop/run` 解析 provider 后，用 `RunScopeProvider(*provider, token)` 包装，作为 child `DSLEngine::from_markdown(..., *scoped)` 与 `ProviderLLMTool(*scoped, token)` 的 provider（与 `run_meta_loop` 同构）。
- `register_react_support_tools_for_child(child, binding)` 改为经 `child.get_tool_registry().register_tool_function_contextual` 注册，handler 闭包捕获同一 `LoopScopeBinding` ⇒ 嵌套层继续解析 resolver + 继承 token。
- **不新建 child scope**：裁决不变量「child 的 run scope 生命周期挂在父 run 内」；`RunScopeProvider` 为非拥有转发视图。
- `loop/run` 的 token：`ctx.cancel_token` 优先；legacy 路径保留 `args.cancellation_id` 解析（`g_cancellation_registry`）作为兜底（两路取其一，不双权威）。

### D4 — V1-e：「无 TLS 权威」的判据 = 命中行集合 ⊆ 白名单

- 判据不是 `grep -c tls_parent_provider == 0`（legacy 分支合法保留）。
- 实现后枚举 `grep -n tls_parent_provider pdk/loop_agent/src/pdk_entry.cpp` 的每条命中行归属（定义 / legacy fallback / `loop/set_parent_provider` / legacy 直调），把 `file:line` 白名单固化在测试常量中并与 `design.md` 本节同源。新增/移动命中行 ⇒ 测试 FAIL（要求显式裁决归属）。
- 「scope 命中分支不读 TLS」用运行时对抗断言：设置一个旧 TLS provider（X）+ scope resolver 返回 Y ⇒ 结果必须来自 Y（meta_loop / process_task / execute_plan / fork 分支各一条）。

### D5 — V5-b 回滚切换演练（输出对照）

按归档 change `openspec/changes/archive/2026-12-22-loop-runtime-execution-scope-e1/design.md` §5 四步：
1. 单点回滚开关（`loop/meta_loop` provider 解析改回仅 TLS）→ 重跑对照用例；
2. 取消域回滚（`AgentHarness::run` 不再传 scope）→ 重跑；取消回到只到 harness/provider 边界；
3. 库内对照组（legacy SECTION）仍全绿；
4. 不得回退项（不引入双权威、不删旧断言）。

演练以**临时本地 patch → 跑对照 → 恢复实现**的方式做，把「切换前 vs 切换后」的测试输出摘要记入验收报告（`.rddf/reviews/loop-runtime-execution-scope-e1-5-verify.md` 由 verifier 写；构建侧证据记 `.rddf/reviews/loop-runtime-execution-scope-e1-5-rollback-drill.md` 或 change 内证据文件）。

### D6 — 测试落点

| AC | 载体 | 断言要点 |
|---|---|---|
| AC-E15-1(a)(c)(f) | `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 新增 SECTION / `tests/test_run_scope_provider.cpp` | 并行 meta_loop+calculate；嵌套 `loop/run→loop/execute_plan` 取 scope provider 不读 TLS；provider 切换 + 析构无 UAF |
| AC-E15-1(b) | `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` | 同 session 串行两次 `chat()` provider 归属 |
| AC-E15-1(d) | `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` | TLS 命中行集合 ⊆ 白名单 |
| AC-E15-2(a)(b)(c) | 同上 + 新增 fork 模板用例（`lib/loop/fork_join.agent.md` 形态，`tests/test_fork_join_loop_integration.cpp` 或新文件，按 P1.5 决定） | 外部 token → 阻塞工具；fork 分支内 `loop/process_task` 被 scope token 取消（`Cancelled`）；外部 token → 并行批次在途 provider |
| AC-E15-4 | `tests/test_chat_session_llm_scope.cpp` / `tests/test_cancellation_registry.cpp` 既有口径 | 4 条路径后 registry 活跃条目 0；嵌套 provider 缺失 = `ProviderNotConfigured` 原文 |
| AC-E15-3 | 临时变异（不改入最终 diff） | 3 个变异各自触发指定用例 FAIL（输出记报告后恢复） |
| AC-E15-6 | `git diff --numstat` + 旧 SECTION 标题 | 只增不减；旧标题逐字保留 |

### D7 — 构建与验证

- 不引入新依赖；不改 `ITurnProvider` 虚表、`loop/meta_loop` schema、`enable_turn_loop` 默认值、事件族、`ErrorCode` 集合。
- 验证：`cmake --build build-test` + `ctest --test-dir build-test -LE must_realllm` 全绿（新增用例不得打 `must_realllm` 标签）；`bash tests/test_sync_pdk_contract.sh` 4/4；独立仓本地构建（`PDK_SYNC_WORK_DIR=... PDK_SYNC_NO_GIT=1 bash scripts/sync-pdk.sh`，不 commit/push）。
- 治理回填（AC-E15-8）：ADR-0096 V1/V2 勾选状态与 AC 映射属 architect 侧动作，本 change 只登记待办交回主会话。
