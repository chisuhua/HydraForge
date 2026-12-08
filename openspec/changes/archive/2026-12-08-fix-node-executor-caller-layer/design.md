# Design — `node_executor` 的 `caller_layer` 缺失修复

> **一句话**：在**生产侧单点**补上 `caller_layer = "workflow"`，让
> 「DSL `tool_call` 节点 + 裸 `ToolCoordinator`」这条路径从「恒失败」变回「可用且受审」；
> 并补上 ADR-0092 B2 至今没有的 **coordinator 分支守卫**。

---

## D1 — 修在**生产侧**，不修在消费侧

**决策**：在 `NodeExecutor::dispatch_to_tool` 构造 `ToolCallContext` 的那一处
（`src/modules/executor/node_executor.cpp:548-550`）补 `tool_ctx.caller_layer = "workflow";`。

**为什么不改 `parse_layer`**（让空串默认成 `workflow`）：

| 维度 | 生产侧补值 | 消费侧默认化 |
|---|---|---|
| 语义正确性 | 只有 DSL 这一个生产者**确实该是** workflow 层 | 把「忘填」与「显式填 workflow」**混为一谈** |
| fail-closed | 其它生产者若忘填，仍会**响亮失败**（可读错误） | 静默放行 ⇒ 丢掉 ADR-0092 D6 的 fail-closed 性质 |
| 审计 | `tool.audit.*` 的 `caller_layer` **真实**反映调用层 | 审计里出现一个**编造的**层 |
| 改动面 | 1 行 + 1 处生产者 | 改**所有**调用点的公共语义 |

⇒ **消费侧默认化是「把 bug 藏起来」，生产侧补值是「把 bug 修掉」。**

## D2 — 取值 `"workflow"`（作者 2026-12-08 裁定）

**决策**：`caller_layer = "workflow"`。

**依据**（全部现场核实）：

1. **全仓另外 5 处构造 `ToolCallContext` 全部填 `"workflow"`**
   （`fork/clone/branch_command.cpp`、`rpc_handler.cpp:324`、`main.cpp:977`）。
   ⇒ 新增的第 6 处**必须**与它们同口径，否则同一仓库里出现两种调用层语义。
2. **ADR-0004 §8 矩阵**（`layer_profile.cpp:36-49`）：
   `workflow`(L2)=完全允许 / `thinking`(L3)=只许 `ReadOnly` / `cognitive`(L4)=禁所有 `tool_call`。
   DSL 引擎本身就是 ADR-0004 五层里的 **L2 workflow 编排层** ⇒ 填 `workflow` 与层模型自洽。
3. **安全性不受影响**：真正的门是 `ToolCoordinator::execute` 的 **Step 2 审批**，
   它读**注册表元数据**（`meta.approval`）⇒ 与本项无关、行为不变。
   `check_layer_permission(workflow, *)` 恒 true 只说明「L2 允许调任何类别工具」，
   类别是否需审批由 Step 2 独立判定。
4. **替代值被否**：
   - `"thinking"` ⇒ 只许 `ReadOnly` ⇒ 会挡住合法的 DSL 写文件类 `tool_call`；
   - 「从 `ExecutionSession` / 节点元数据推导」⇒ **本仓无现成来源**（已现场核实），
     需要新增参数/成员传导 ⇒ 范围与风险显著变大，**推迟到有真实需求时**。

### D2.1 — `min_layer` / `allowed_layers` 在**调用期不生效**（避免误读层检查的作用面）

**必须知道的边界**（critic 2026-12-08 指出，已现场核实）：

`ToolCoordinator::execute` 的 Step 1 **只**查
`check_layer_permission(ctx.caller_layer, meta.category)`（`tool_coordinator.cpp:680-702`）。
注册表侧的另两个层级声明 —— `meta.min_layer` 与 `meta.allowed_layers` ——
**在调用期不被查**，它们只出现在：

| 位置 | 作用 |
|---|---|
| `registry.cpp:130-134` | 注册期校验 |
| `layer_profile.cpp:79-108` | 注册期 layer × category 兼容校验 |
| `tool_coordinator.cpp:242-245` | preview JSON 的展示字段 |

⇒ 因此 `caller_layer = "workflow"` 相对这两个声明是**最宽松取值**（L2 允许任何 category）。
这**不是**本 change 引入的：ADR-0031 §8 已把该组字段标为 **deferred / advisory**
（ADR-0031 状态为 🟡 Partial）。

⚠️ **不要**误以为「层检查 + `min_layer` 会挡住不兼容的层」—— 调用期没有这一层。
真正的门是 Step 2 的审批（读注册表元数据）。

## D3 — 守卫形态：三条断言，把「能跑通」与「值是对的」分开

新增 `tests/test_node_executor_caller_layer.cpp`：

| # | 断言 | 为什么需要它 |
|---|---|---|
| 1 | 工具 handler **被调用一次** + `ok=true` | 复现 AC-1 的反面 ⇒ 修好了吗 |
| 2 | `tool.audit.invoked` 事件的 `meta.caller_layer == "workflow"` | **钉住值**。只断言 1 的话，将来有人改成 `"thinking"`（只许 ReadOnly）会让写工具用例红，但若只测 ReadOnly 工具就**假绿** |
| 3 | `force_approval_always=true` 的工具：审批回调**被调用** + 拒绝 ⇒ 工具未执行 + `PermissionDenied` | 证明修复**没有绕开审批**（AC-4）—— 这是安全侧的关键一条 |

**为什么从事件里取 `caller_layer` 而不是从实现里读**：
从实现里读（`grep "workflow"`）是**同义反复**——改了实现断言也一起变，永远绿。
事件里的 `caller_layer` 是**运行时可观测的事实**，由 `ToolCoordinator` 自己写
（`audit_meta(...)`，`tool_coordinator.cpp:66-78`）⇒ 有判别力。

## D4 — B2 的 coordinator 分支守卫放哪

**决策**：加在**既有**的 B2 守卫文件 `tests/test_dispatch_metadata_from_registry.cpp`
里（不新开文件）。

**理由**：ADR-0092 §Verification 组 B 的 B2 行**点名**了那个文件作为 B2 的守卫载体。
把 coordinator 分支的用例另开文件 ⇒ B2 的守卫就散成两处，未来的读者只会看其中一个。
⇒ 「B2 的守卫」必须**一处**能看完两条分支。

## D5 — TDD 与负向对照

1. **RED**：先写 `tests/test_node_executor_caller_layer.cpp` ⇒ 实测 3 条用例红
   （工具未被调用 / 事件里没有 `caller_layer="workflow"` / 审批回调未被调用）。
2. **GREEN**：补生产那一行 ⇒ 3 条绿。
3. **负向对照**：把那一行去掉 ⇒ **3 条同时红**；还原 ⇒ 全绿
   ⇒ 证明守卫不是恒绿断言。

⚠️ 注意：`tests/CMakeLists.txt:296` 是 `file(GLOB "test_*.cpp")` ⇒ **新增测试文件后必须重新
configure**，否则新用例根本不进 ctest（数字看着「没多」，不是没写进去）。

## D6 — 边界（不做的事，逐条对齐）

| 不做 | 依据 |
|---|---|
| 改 `parse_layer` 让空串默认化 | D1 —— 会丢掉 fail-closed |
| 改 `check_layer_permission` 的层矩阵 | ADR-0004 §8 已签批 |
| 在 `node_executor` 里另写审批判据 | **ADR-0092 D6 明令禁止**（第三套判据） |
| 让 `DSLEngine` 默认注入 coordinator | 装配策略变更，超出本 change |
| 改 `mutation_governor.cpp:49` 的 `"mutation_governor"` | ⚠️ 核实过：那条走 `IApprovalHandler`（**从不** `parse_layer`）⇒ 只是显示用字符串，**无影响**。**但**它是个陷阱：若将来那条路径改走 `ToolCoordinator`，会撞同一个坑 |

## D7 — 影响面（哪些路径**行为会变**）

**唯一会变的行为**：「DSL `tool_call` 节点 + 注入裸 `ToolCoordinator`」：

| | 修复前 | 修复后 |
|---|---|---|
| 结果 | `ErrorCode::Unknown`，工具**未执行**，且**在审批判定之前** | 工具按注册表元数据 + 审批门**正常执行** |
| 事件 | 无 `tool.audit.*` | 有 `tool.audit.invoked` / `tool.execution.start` / `.end` |
| 可观测性 | 失败原因被吞成 `Unknown`（看不出是层缺失） | 失败原因是**审批被拒**等**可读**原因 |

⇒ 这是**从「恒失败」到「按设计工作」**的变更，**不是**「放松门禁」。

### D7.1 — 「唯一会变的行为」这句话的核验范围（critic 指出，已补）

`tool_ctx` 在**三个分支之前**构造（`node_executor.cpp:548-560`；分支在 `:570` / `:575` / `:590`），
⇒ 新值**也会**被 `approval_handler_` 分支与 D6 fallback 分支拿到。

已核实**没有第二个消费者**（⇒ 分支行为不变）：

| 核验对象 | 结果 |
|---|---|
| `src/` 内读 `ctx.caller_layer` 的地方 | 只有 `tool_coordinator.cpp`（`audit_meta` / layer check / preview） |
| `AgentModePolicy::requires_approval` / `can_skip` | `ctx` 形参**未使用**（`agent_mode_policy.cpp:10,17`） |
| `FailClosedReadonlyPolicy` | 同（不读 `caller_layer`） |
| `pdk/`、`examples/` | 零读取 |

⚠️ **将来若给某个 policy 加 `ctx.caller_layer` 判断，本节「唯一」会静默失效**
⇒ 那时 MUST 重新评估本 change 的取值。

## D8 — 回滚路径

**回滚 = 删掉 `src/modules/executor/node_executor.cpp` 里的那一行赋值**
（`tool_ctx.caller_layer = "workflow";`）⇒ 立刻回到「修复前」状态
（= tasks.md 执行记录里**实测过**的负向对照状态：DSL + 裸 coordinator 路径恒失败、
错误码 `Unknown`、工具不执行）。

⇒ 回滚是**单行、无副作用**的（不涉及 schema / 不涉及持久化 / 不涉及事件格式）。
⚠️ 回滚后 MUST 同步把 ADR-0092 §Verification 组 B 的 B2 行「两条分支都有守卫」改回去，
否则文档会声称一条**不存在**的守卫。

## D9 — 覆盖率口径

**不动**。本 change 不新增/关闭任何 Pi baseline 条目（这是既有缺陷修复，
不是 Pi 对齐任务）⇒ as-built §三.2 的 `65.5/81 = 80.9%` / `O1 60` 保持不变。
