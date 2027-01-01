# run-ledger-subengine-wiring — Design

> 依据：`proposal.md` AC-5/AC-10 要求「ledger 传递载体」「SubengineBudget 适配器 owner/生命周期」
> 「局部 max_llm_calls × 账本合并规则」「失败响应是否计入 commit_count 口径」在 design 写死。
> 本设计只约束本次实现；不改 ADR-0096 决策句（指针回填由 architect 另 commit，AC-12）。

## D1 ledger 传递载体

三条等价载体，均沿用既有类型，不新增公共结构：

- **`RunScopeProvider::run_ledger()`**（`src/common/llm/run_scope_provider.h`）：子引擎（`loop/run` /
  `loop/execute_plan` / `loop/meta_loop`）经 `RunScopeProvider` 的 `shared_ptr<RunLedger>` 取得账本；
  `ExecutionSession` 构造时 `dynamic_cast<RunScopeProvider*>` 读取。
- **`ToolCallContext.run_ledger`**（既有字段，`include/agenticdsl/common/policy/execution_policy.h`）：
  - 生产赋值点 = `CoordinatorBackend::execute`（`ctx.run_ledger = scope->run_ledger`）与
    `NodeExecutor::dispatch_to_tool`（`tool_ctx.run_ledger = run_ledger_`）。
  - 消费点 = `pdk_entry.cpp::binding_from_tool_context` → `LoopScopeBinding.run_ledger`。
- **`LoopScopeBinding.run_ledger`**（`pdk/loop_agent/src/pdk_entry.cpp`）：`loop/run_plan` / `loop/run_verify` /
  `loop/process_task` / `loop/run` / `loop/execute_plan` / `loop/meta_loop` 的 ledger 句柄。

未挂账本（任一条为 null）⇒ 旧语义逐字不变。

## D2 调用面 admit / submit / release

| 调用面 | admit | submit | 早退 / 异常 release |
|---|---|---|---|
| `agent_harness.cpp` 每 turn | provider 调用前 `admit("llm_call")` + `issue_call_id()` | provider 返回后 `submit(call_id, to_ledger_usage(resp.usage))`（**在 `!resp.ok` 判断之前**） | `HarnessLedgerGuard`：`ExtensionDenied` 早退 / provider 抛异常 ⇒ 析构 release；submit 后 disarm |
| `ProviderLLMTool::generate`（非流式，`pdk_entry.cpp`） | 调用前 `admit("llm_call")` | provider 返回响应对象（含文本空/报错）⇒ `submit`（空文本：**先 submit 再 throw**；错误：unavailable 维度） | `LlmCallAdmitGuard`：provider 抛异常 ⇒ release；submit 后 disarm |
| `ProviderLLMTool::generate_stream_delta`（流式） | 调用前 `admit("llm_call")` | 流终态（ok / error / cancelled）⇒ `submit(unavailable)` | 无流（`generate_stream` 返回 nullptr）/ 调用抛异常 ⇒ guard release；`tokens_generated=0` 且 token 维精度 = `unavailable` |
| `run_process_task`（`loop/process_task`） | 调用前 `admit("llm_call")` | provider 成功/失败响应均 `submit`（失败 = unavailable） | `LlmCallAdmitGuard`（异常） |
| `loop_phases::run_plan_phase` / `run_verify_phase` | 调用前 `admit("llm_call")` | 成功/失败响应均 `submit` | `llm.generate` 抛异常 ⇒ release 后 rethrow |
| `execute_generate_subgraph` | attempt 0 = `ExecutionSession::execute_node` 的 `admit("llm_call", &subengine_budget_)`；attempt>0 = `llm_call_consumer_`（挂账本时 = `ledger->admit("llm_call", &subengine_budget_)`） | 每次真实 provider 响应 `issue_call_id()` + `submit(...)` | provider error（`!has_value()`）/ 任一早退异常（未 submit 前）⇒ catch 内 `release("llm_call", subengine_budget_)`；提交后 disarm |

`ExecutionSession::execute_node` 的预占与回滚（挂账本时）：
- `GENERATE_SUBGRAPH`：`admit("llm_call")` → `admit("subgraph_depth")` → `admit("node")`；
  depth 被拒时 release `llm_call`；node 被拒时 release `llm_call` + `subgraph_depth`。
- `DSL_CALL`：ExecutionSession 不做局部扣减（准入在真实响应点：`ProviderLLMTool`/`loop_phases`/`run_process_task`）。

## D3 防双写（cost_callback_ / CostTrackingDecorator / RunLedger）

- **本地 USD 权威 = provider 装饰链**（`set_llm_provider` → `CostTrackingDecorator` → `BudgetController::record_llm_call`）。
  `ToolRegistry::cost_callback_` 的三个触发点（`call_llm_tool`、`call_llm_tool_stream` 两个分支）**移除调用** ⇒
  同一响应本地 `total_cost_usd` 只增一次（StreamingTest 经 `TrackingStream` 的估算调用同样只记一次）。
- **token 权威（挂载窗口内）= RunLedger**；`BudgetController::record_llm_call` 挂账本时不再累加本地 token 计数（既有）。
- `RunLedger::submit` 以 `issue_call_id()` 签发的 `call_id` 幂等（同 id 同值重复 submit 仍 1 条；同 id 异值静默 false）。

## D4 局部 `max_llm_calls` × 账本真值表：合并规则

**挂账本时（`run_ledger_ != nullptr`）**：`RunLedger::admit(kind, subengine_budget_)` 为**唯一**准入权威，
局部 `ExecutionBudget` 计数器（`BudgetController::try_consume_*`）**不再扣减**（避免双扣）：

- `llm_call`：`GENERATE_SUBGRAPH` attempt 0 在 `execute_node` admit；重试 attempt>0 在 `generate_subgraph` 循环内走
  `llm_call_consumer_`（由 `ExecutionSession` 接成 `ledger->admit("llm_call", &subengine_budget_)`）；
  `DSL_CALL` 的工具响应点在各自调用面（D2 表）admit。
- `node`：`execute_node` 对每个节点 `admit("node", subengine_budget_)`。
- `subgraph_depth`：`GENERATE_SUBGRAPH` `execute_node` `admit("subgraph_depth", subengine_budget_)`；耗尽 ⇒
  优雅收尾（`success=true` + `terminated_by_budget`），并 release 本次已占用的 `llm_call` 预约。
- 父子取 min：既有 `RunLedger::admit` 真值表（父 `RunLimits` 优先归因，子 `SubengineBudget` 仅父有余额时生效；
  `constraint_scope=run` 优先于 `subengine`；锁内原子预留，T15 并发用例已覆盖无重复扣费）。

**未挂账本时**：`BudgetController` 局部计数器路径逐字不变（`DSL_CALL`/`GENERATE_SUBGRAPH`/node/depth 各 `try_consume_*`）。

**`/__meta__ execution_budget` → `SubengineBudget` 适配器**：
- owner = `ExecutionSession`（`std::shared_ptr<SubengineBudget> subengine_budget_`，**per invocation**，随 session 存活）；
- 构造：`BudgetController::get_budget()`（即 DSL `/__meta__ execution_budget` ← `ExecutionBudget`）
  三轴全部映射（`max_llm_calls` / `max_nodes` / `max_subgraph_depth`）；
- 生命周期：与 `ExecutionSession` 相同；`NodeExecutor` 持非拥有 `SubengineBudget*`（`set_subengine_budget`）。

## D5 失败响应是否计入 `commit_count` 的口径（AC-9）

- **harness / ProviderLLMTool**：`submit` 位于 `!resp.ok` 判断之前（`agent_harness.cpp`）⇒ **失败 provider 响应也产生一条
  账本条目**（`commit_count` 递增，token 维 `unavailable` 或 provider 给出的实际值）。流式终态（error/cancel）同口径。
- **`generate_subgraph`**：`llm_provider_->generate` 返回 `!has_value()`（未取得响应）⇒ `release`，**不产生条目**；
  已取得响应文本但解析/签名/空文本失败 ⇒ 条目已提交（计入）。
- **早退（admit→submit 间）**：`ExtensionDenied`、无流、provider 抛异常、`ExecutionSession` 深度/node 拒绝 ⇒ `release`
  未消费预约，不产生条目，`inflight_calls()==0`。

## D6 备注 / 已知残留

- 流式 `ProviderLLMTool` 单测经白盒 TU（`tests/test_run_ledger_provider_llm_tool.cpp` 包含 `pdk_entry.cpp`）覆盖；
  子引擎宿主今天不设置 stream sink ⇒ 流式路径在生产子引擎中暂不可达（行为不变，不新增能力）。
- H4 附录（Q5 名单外调用面分类）在 `.rddf/improvements/run-ledger-subengine-wiring.md`；YIELD 节点与 SkillInterpreter
  未纳入本 H1（见附录处置）。
- ADR-0096 D4 注记的已立项指针回填 = architect 待办（AC-12）；本 change 不改 ADR。
