# dsl-generator-loop-hardening

**优先级**: 🟠 P1（D1/D2 缺陷修复）/ 🟢 P2（协议与产品化） | **来源**: `docs/research/2026-11-27-generate-subgraph-loop-capability.md`（A-I 运行时实验）
**阶段**: post-pi-alignment（不进 13 周主计划；D1/D2 可提前） | **分类**: dsl-runtime | **类型**: bugfix + feature
**主题**: 让 `generate_subgraph` 成为可靠的「LLM 自写工作流」元循环扩展点
**Baseline items**: （无；DSL 元循环；#41 codemode 视为 DSL 等价物）

## Status: 🟡 PARTIAL（partially shipped: 2026-11-28：第一阶段 6/6 项完成 + E2E 12 cases 全绿；仅剩长链性能的定量记录与第二阶段）

## Why

`generate_subgraph` 已被证明可以自繁殖（实验 C：`/main/gen → /dynamic/d1/start → /dynamic/d1/gen2 → /dynamic/d2/start → /dynamic/d2/gen3`，3 次 LLM 调用，success），是**与 turn/run 正交**的「模型写程序」能力。但当前有 4 个缺陷使它只能在狭窄拓扑下工作：

1. **重建 DAG 后新根节点排在旧队列尾部**（实验 A）：`rebuild_dynamic_graph` 不清空 `ready_queue_`，且 `build_dag()` → `seed_initial_ready_queue()` 把 `in_degree==0` 的节点**追加**到队尾（`topo_scheduler.cpp:164-172`、`:746-775`）。生成节点有 `next` 时，主图下游（如 `/main/end`）先出队并硬终止，动态图从未运行 → `Unmet dependencies or cycles. Unexecuted nodes: ["/dynamic/..."]`。
2. **动态图内的硬 `end` 终止整个调度器**（实验 D）：`/dynamic/d1/end` 执行后 `check_end_termination` 直接 break，`/dynamic/d2` 永不执行。
3. **预算超限是硬失败**（实验 E）：`max_subgraph_depth: 1` 时第二轮直接 `Budget exceeded` 返回失败，不能作为优雅循环边界。
4. **`max_llm_calls` 不统计生成调用**：`GENERATE_SUBGRAPH` 只消耗 `try_consume_subgraph_depth()`（`execution_session.cpp:186-192`），`execute_generate_subgraph` 直接 `llm_provider_->generate`（`node_executor.cpp:394-406`）；`record_llm_call` 只记成本不记次数（`budget_controller.cpp:92-110`）→ 生成循环只受 `max_subgraph_depth`/`max_nodes` 约束。

另有 5 个次要问题：重复路径静默注册（实验 F）、每次重建 clone 全部节点（O(N²)）、无 E2E 测试、生成失败无修复、prompt 不含工具 schema。

**已排除的伪缺陷**（实验 G/I 实测）：`dynamic_graphs_` 的元素在 `rebuild_dynamic_graph` 中被 move 走，因此**不会**发生「旧生成图被二次 clone 导致 in_degree 重复计数挂死」。

**已确认可用**（实验 H）：动态图内可以承载 `fork → x,y → join` 并行结构。

## What Changes

### 第一阶段（P0/P1，修复现有缺陷）

1. 就绪序修正（实验 A 的根因）：`rebuild_dynamic_graph` 后，把新注册图中的 `in_degree==0` 节点**插到 `ready_queue_` 前端**；或让 `check_end_termination` 在「仍有可执行的动态图节点」时不终止。⚠ **不要清空 `ready_queue_`**：实验 G 证明队列中可能有合法的兄弟节点（清空会丢执行）。
2. 动态图的 `end` 语义：`/dynamic/**` 的 END 默认只结束本图，不触发全局终止（改 `check_end_termination` 的 `is_system_node` 判断，增加 `/dynamic/` 前缀分支；或要求显式 `termination_mode: hard` + `scope: global`）。
3. 预算超限改为**优雅收尾**：返回 `success=true` + `terminated_by_budget=true`（或明确的可诊断状态），而不是 `Budget exceeded` 失败。
4. `generate_subgraph` 的生成调用计入 `llm_calls_used`（与 DSL_CALL 一致）。
5. 重复路径检测：同 path 二次注册时拒绝并给出可读错误（或自动加后缀）。
6. 补 E2E 测试：实验 A/B/C/D/E/F 固化为 `tests/test_generate_subgraph_e2e.cpp`（G/H/I 作为边界守卫）。

### 第二阶段（P2，扩展点协议）

7. 迭代协议：Context 注入 `iteration` / `remaining_budget`；`generate_subgraph` 支持 `max_iterations` / `on_invalid: retry|fail`。
8. Prompt 增强：注入可用工具 schema、上一轮结果、剩余预算，并**显式要求** `graph_type: subgraph`（缺该字段时多节点块会被 parser 当单节点丢弃，静默无图）。解析不到任何 `/dynamic/` 块时区分「模型主动停止」与「格式错误」（后者应回错给模型）。
9. 事件：`dsl.generated` / `dsl.registered` / `dsl.executed`（ADR-0068 主题注册）。
10. 成本：每次生成的 usage 进入会话账本（依赖 `coding-agent-turn-loop` 的 usage 账本）。

## Acceptance Criteria

- [x] 实验 A 拓扑（gen 有 next）下，动态图执行且整体 success。（D1，2026-11-28）
- [x] 实验 D 拓扑（动态图含硬 end）下，后续动态图仍执行（end 只结束本图）。（D2）
- [x] 实验 E 拓扑（`max_subgraph_depth` 达上限）下，返回 success + `terminated_by_budget=true`，无未执行节点报错。（D3）
- [x] `max_llm_calls: N` 能限制生成次数（第 N+1 次被拒）。（e2e J，2026-11-28）
- [x] 重复路径被拒绝，错误信息含路径。（D5）
- [x] 新增 E2E 测试全绿（现 **12 cases**：A–L）；既有 `test_generate_subgraph_callback` 不回归。
- [x] 动态图内 `fork → x,y → join` 保持可用（实验 H 回归守卫）。
- [x] 模型输出缺 `graph_type: subgraph` 时，返回可读的格式错误（不是静默无图）。（e2e K）
- [x] 长链（≥20 轮）无崩溃（e2e L，20 hops 全绿）；⚠️ **未做定量记录**（耗时/内存未采集）。

## Capabilities

- **LLM 自写工作流的元循环**：每轮生成整张 DAG（`assign` / 再次生成 / `fork/join` 已验证；`tool_call` / `llm_call` 待验），执行后决定是否继续。
- 与 turn/run 正交，可作为 harness 的「子任务综合」能力。
- 与 Pi 的 codemode 同族但更强（可调度、可预算、可审计的 DAG，而不是任意脚本）。

## Impact

- **改动面**：`src/modules/scheduler/topo_scheduler.*`（rebuild/ready queue/end 语义）、`src/modules/executor/node_executor.cpp`（生成调用记账/重复路径）、`src/core/types/budget.h`、`tests/`。
- **风险**：`check_end_termination` 对 `/dynamic/**` 的豁免会改变现有语义（若有用户依赖动态 end 终止全局）；需文档 + 迁移说明。
- **估时**：第一阶段 2-3 天；第二阶段 5-8 天。
- **依赖**：usage 账本（`coding-agent-turn-loop`）用于成本统计；与 `coding-agent-turn-loop` 不冲突。
- **定位**：**不替代 turn/run**；路线图 §未来扩展点。


---

## 实施记录（2026-11-28）

**已完成 —— 第一阶段 D1/D2/D3/D5 + E2E（4 个 known-defect 全部翻转）**:

| 缺陷 | 修复 | 落点 |
|------|------|------|
| **D1** 就绪序 | `check_end_termination` 在**存在未执行 `/dynamic/**` 节点**时延后终止（仅排序不够：动态图内部节点在其根执行后才入队，排在主图 END 之后）；`rebuild_dynamic_graph` 同时把新动态根排到队首（旧队列保留，不清空） | `src/modules/scheduler/topo_scheduler.cpp` |
| **D2** 动态 END | `/dynamic/` 前缀的 END 不返回全局终止（只结束本图）；主图 END 语义不变 | 同上 `check_end_termination` |
| **D3** 预算硬失败 | `max_subgraph_depth` 耗尽改为**优雅收尾**：`ExecutionSession::ExecutionResult` 增 `terminated_by_budget`，`run_main_loop` 在该标志下直接返回 `success=true` + `ErrorCode::BudgetExhausted`（跳过 Unmet 检查）；公开 `ExecutionResult` 增 `terminated_by_budget`（additive） | `execution_session.{h,cpp}` + `topo_scheduler.cpp` + `src/core/types/execution_result.h` |
| **D5** 重复路径 | `append_dynamic_graphs` 在**注册阶段**抛可读错误（含路径 + `Duplicate`）；新增成员 `registered_dynamic_paths_`（`dynamic_graphs_` 会被 rebuild 的 `assign(move)` 掏空，不能用来判重）；`node_executor` 不再吞掉注册异常（否则只是 LOG 后继续 → 下游误导性 `Unmet`） | `topo_scheduler.{h,cpp}` + `src/modules/executor/node_executor.cpp` |

**验证**: `tests/test_generate_subgraph_e2e.cpp` **9/9 cases、118 assertions 全绿**（A/D/E/F 从 `KNOWN_DEFECT` 转为普通 `[regression]` 守卫）；
`tests/test_dsl_semantics.cpp` 30 cases → 29 passed + 1 failed-as-expected（仅剩 `assert-jump`）；
`tests/DSL_KNOWN_DEFECTS.md` 的 D1/D2/D3/D5 移入「已修复」，登记表只剩 `assert-jump`；
全量 `ctest -LE must_realllm` **271/271 PASS**。

**未完成（诚实边界）**:
- 第一阶段第 4 项：`max_llm_calls` 统计 `generate_subgraph` 的生成调用（今天只消耗 `max_subgraph_depth`）；
- AC「缺 `graph_type: subgraph` 时返回可读格式错误」（修 parser 侧，不在本批）；
- AC「长链 ≥20 轮无崩溃/内存暴涨」（性能验证）；
- 第二阶段（迭代协议 / prompt 注入工具 schema / 事件 / 成本账本）全部未启动。

**补完记录（2026-11-28，第一阶段 6/6）**:
- 第 4 项 `max_llm_calls` 计生成调用：`execution_session.cpp` 的 GENERATE_SUBGRAPH 分支在消耗
  `max_subgraph_depth` 之前先 `try_consume_llm_call()`（耗尽 → `LLM call limit reached (generate_subgraph)`）。
- 可读格式错误（A2）：`execute_generate_subgraph` 在「响应含 `### AgenticDSL` 块但未注册任何
  `/dynamic/**` 图」时抛可读错误（点名 `graph_type: subgraph` + `/dynamic/<id>`）；响应完全无 DSL 块
  则视为模型主动停止（沿用旧行为，不报错）。
- 长链验证（e2e L）：20 hops 生成链全绿（`/dynamic/d20/a` 执行 + 上下文落地）。
  ⚠️ 仅验证「不崩溃、不 Unmet」；**耗时/内存未定量记录**（AC 的定量部分仍缺）。
  ⚠️ 观察：长链中 snapshot 预算会先耗尽（WARN `Cannot save snapshot, budget exceeded`），
     即 >~15 跳后不再保存快照（省内存，但失去回放点）—— 留作 caller 侧调 `max_snapshots` 的注意项。

**E2E 用例清单（12）**: A(D1) / B / C 自繁殖 / D(D2) / E(D3) / F(D5) / G / H fork-join / I 重复 5 次 /
J `max_llm_calls` / K 缺 `graph_type` / L 20-hop 长链。
