# loop-runtime-execution-scope

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: loop run 级执行作用域（E1）：provider resolver/bundle + 取消域贯通（不含 E2 预算账本）
**Baseline items**: （无）
**架构依据**: [ADR-0096](../../docs/adr/adr-0096-loop-execution-scope-authority.md)（✅ Approved 2026-12-21；D1–D5 / V1、V2、V5、V6 为本提案依据，V3、V4 归 E2）、[ADR-0094](../../docs/adr/adr-0094-meta-loop-harness-bridge.md)（as-built；D4/D6/V7 限制断言待迁移）、[ADR-0023 v1.1 amendment](../../docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md)（wire code 信封）；objective：[objective-loop-runtime-hardening](../roadmap/objectives/objective-loop-runtime-hardening.md)（E1→E2→E3 顺序与 Gate 1–5）
**delta**: added loop-runtime-execution-scope
**语义要求**: run 级执行作用域 MUST 是 provider 的唯一权威 | 每次 chat() 创建的根 run scope MUST 持有本次 run 的 provider 解析结果；scope 命中时 scope 为唯一权威，MUST NOT 依赖 thread_local tls_parent_provider；仅注册 L3 ITurnProvider 时 meta-loop MUST 返回 ProviderNotConfigured 原文而非 Unknown | scope 命中时不得回退 TLS | 同一 run 同时设置 TLS provider 与 scope provider 后发起子引擎调用 | 请求 MUST 走 scope provider，MUST NOT 走 TLS provider ;; 取消域 MUST 贯通到工具执行、调度器、子引擎与并行 worker | 根 run scope 的取消域 MUST 传播到工具执行、调度器节点、子引擎与并行 worker；取消或异常结束后 CancellationRegistry 活跃条目数 MUST 归零；取消为协作式，MUST NOT 承诺强杀不配合的 provider | 外部取消与 request_stop() 都能取消在途子调用 | provider 调用、工具执行、generate_subgraph 生成中或并行 worker 中在途时触发外部 stop_token 或 request_stop() | ChatResult.success MUST 为 false 且 harness.run.error 的 error_code MUST 为 Cancelled，且取消结束后注册项 MUST 为 0 ;; provider 错误码 MUST 无损穿过失败信封、tool message 与事件/审计 | 失败信封的权威 wire code MUST 为 meta.error_code；tool message、tool.execution.end 与 tool.audit.completed MUST 携带同一 wire code，MUST NOT 降级为 Unknown，MUST NOT 新增 ErrorCode 枚举值以表达扩展码 | ProviderNotConfigured 原文保留 | meta-loop 因未配置 provider 失败后检查 tool message、tool.execution.end 与 tool.audit.completed 的 error_code | 三处 MUST 均为 ProviderNotConfigured ;; 旧契约 MUST 保持兼容且回滚 MUST NOT 依赖 TLS 权威 | set_llm_provider 与 set_provider 的旧签名 MUST 保持可用；loop/meta_loop 的入参 schema MUST 保持 prompt 与 context 不变；回滚路径 MUST NOT 退回 TLS 权威路径；ADR-0094 的旧断言 MUST 改写而非删除 | 旧签名与旧入参 schema 不破 | 既有调用方不改动而重新编译并运行既有测试 | 既有测试 MUST 全部通过，且 loop/meta_loop 的 input_schema MUST 仍只声明 prompt 与 context

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-22：AC-E1-1..AC-E1-7 全部通过（verdict 26/26 pass，cache codebase_commit e34a5c9a）；实现 commit e34a5c9a；归档 openspec/changes/archive/2026-12-22-loop-runtime-execution-scope-e1/；守卫 ctest -LE must_realllm 390/390 PASS）

## metis 结论（2026-12-22 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 要的是「ADR 条款 ↔ 改动 ↔ AC ↔ 测试载体 ↔ 文件」的可勾选对照，不是 ADR 正文复述；且真实缺口比「并行 worker 拿不到 provider」**更大** | AC 全部改写为「载体 + 断言 + 正/负向」三段式并点名测试文件；Why 补主线程根因（`ChatSession` 从不调 `loop/set_parent_provider`） |
| 歧义（P0） | ①「L-C9 取消域断裂」事实过时（`chat_session.cpp:756-768` 已链接）；②「L1+L2」中 L2 无 ADR 定义；③ resolver 抵达工具的接口方案未定；④ `loop/set_parent_provider` 去留未定；⑤ 取消接口穿透清单缺；⑥ `dispose()` 与「无残留」定义缺；⑦ 同一 session 并发 `chat()` 语义缺 | ① 事实改正：L-C9 已修，E1 只补「贯通到 Tool/Scheduler/子引擎/并行 worker」+ 注册项释放 ② 删掉 L2，只保留 L3/L1 ③ 接口**不在提案定死**（ADR-0096 明令留给 design.md），但锁死 4 条硬约束 ④ 语义写死：scope 命中时 scope 唯一权威，TLS 降级为 legacy 直调装配入口 ⑤ 新增「取消接口穿透清单 + additive 缺省语义」子项 ⑥ dispose = 请求取消 + 不等待在途 run；「残留」以 CancellationRegistry 活跃条目数 == 0 计 ⑦ 定义 run = 一次 `chat()`；同 session 并发 `chat()` 不在本轮范围（登记为风险） |
| 歧义（P1） | E1/E2 所有权交叉（AC-E1-3 含 E2 的账本/预算项）；真值表缺父 `max_duration_sec`/`max_cost_usd` 行；重试口径缺；并发用例依赖 E1 | **E1/E2 拆开**：本提案只覆盖 E1，E2 另立 `loop-runtime-execution-scope-e2`（Gate 1 后）；E2 项全部移入 Out of Scope + 「E2 承接的接口约束」小节（只锁边界防跑偏） |
| 缺失 AC | 多数 AC 停在行为描述、未指定载体、未覆盖负向断言 | 重写为 7 条（AC-E1-1..AC-E1-7），每条含载体/断言/正负向/命令 |
| AI slop 风险 | 三份事实源（ADR 原文 → 提案 → design 真值表）；空话 AC；范围蔓延高发点（通用 ExecutionContext / 改 ITurnProvider / 顺手删 set_parent_provider / 双模式预算 / 估算填 0 / 顺手 push 独立仓 / 并发测试用 sleep） | What Changes 只写范围边界 + 载体指针，**不复述 ADR 条款正文**（真值表只在 design.md 一处定义）；新增 AC-E1-6「明确不做的判定句」（8 条可机判否定式）；并发用例禁用 sleep（沿用本仓确定性构造口径） |
| 边界情况 | 并发/重入、取消时序、零负超大预算、边界差 1（`exceeded()` vs `try_consume_*`）、重试、流式估算补记、嵌套子引擎实际不可达、多 run、异常路径泄漏 | E1 域（取消/生命周期/异常释放/并发 chat）逐条落 AC；E2 域（预算边界/重试/流式估算/账本归因）落 Out of Scope + E2 接口约束；「嵌套子引擎」在 E1 只保留可达路径（`generate_subgraph` 动态图 `llm_call`） |
| 建议修改 | 14 条（P0 7 / P1 5 / P2 2） | 全部处置：P0-1 事实改正 / P0-2 拆 E1E2 / P0-3 依赖矩阵（写入改动面）/ P0-4 接口约束（非定死）/ P0-5 set_parent_provider 语义 / P0-6 取消穿透清单 / P0-7 AC 机判化 / P0-8 迁移矩阵表；P1-9 E2 spec 定义（落 E2 约束小节）/ P1-10 并发不依赖 E1（落 E2）/ P1-11 不做项判定句（AC-E1-6）/ P1-12 治理补齐（架构依据/估时/依赖/priority 对齐 P1）；P2-13 去重 + Capabilities 收敛 / P2-14 独立仓验证不自动 push（AC-E1-5） |

## Why

**现状事实（可复核，2026-12-22）**：

- **provider 权威只存在于 TLS，且主线程同样拿不到**：`pdk/loop_agent/src/pdk_entry.cpp:344` 的 `static thread_local ::agenticdsl::ILLMProvider* tls_parent_provider` 是 `loop/run`/`loop/execute_plan`/`loop/meta_loop` 唯一的 provider 来源（`:380-391`、`:597-606`、`:923-1048`、`:1141-1198`）；`ChatSession` **从不调用** `loop/set_parent_provider`（该调用只出现在 `examples/turn_loop/turn_loop.cpp:379`、`examples/pdk_chat_demo/main.cpp:751` 与测试里），`set_llm_provider()` 只构造 L3 适配器（`pdk/chat_session/src/chat_session.cpp:612-614`）⇒ **主线程**调 `loop/meta_loop` 同样返回 `ProviderNotConfigured`，不只是「并行 worker 拿不到」。
- **取消只到 harness/provider 边界**：L-C9 **已修**（`chat_session.cpp:756-757` 把 registry source 的 token 交给 harness；`:761-768` 用 `stop_callback` 把外部 token 桥到同一 `stop_source`；回归见 `examples/pdk_chat_demo/tests/test_agent_harness.cpp:571-612`、`docs/architecture/loop-architecture-2026-12.md:157`）⇒ 但取消**未贯通**到工具执行、调度器、子引擎与并行 worker：`ToolCallExecutor::execute_tool_calls` 无 token 参数（`include/agenticdsl/tools/tool_call_executor.h:597-606`）、`NodeExecutor::execute_generate_subgraph` 无 token 且内部用空 token 调 provider（`src/modules/executor/node_executor.cpp:596,639`）、`TopoScheduler` 调 `execute_node` 无 token（`src/modules/scheduler/topo_scheduler.cpp:270,377,528`）、`ProviderLLMTool` 构造点一律空 token（`pdk_entry.cpp:606,428,1048,1149,1198`）。
- **接口层没有「scope」概念**：provider/取消域只存在于局部参数与 TLS；`ToolCallContext`（`src/common/policy/execution_policy.h:233`）没有 provider/budget/stop_token 字段；`IToolExecutionBackend::execute(const ToolCall&, const ToolMetadata&)` 无 ctx 参数（`include/agenticdsl/tools/tool_execution_backend.h:31`）⇒ 子引擎/工具拿不到「本次 run 的上下文」。
- **异常路径泄漏注册项**：`chat()` 的 catch 块（`chat_session.cpp:1017-1034`）没有 `unregister` ⇒ provider 抛异常时 `CancellationRegistry` 残留活跃条目。
- **预算/用量域属 E2（不在本提案范围）**：子引擎 `/__meta__` 预算 per-invocation 重置、父 `BudgetController` 只记账不拦截、`max_cost_usd` 在 `include/`/`src/` **不存在**、`AgentConfig.budget_limit_usd` 只在 chat 结束后告警（`chat_session.cpp:963-979`）、`ExecutionBudget::move` 重置计数器（`src/core/types/budget.h:41-74` + `src/core/engine.cpp:397-407`）⇒ 单账本与父子预算真值表归 E2。

**为什么现在做**：ADR-0095/0096/0097 + ADR-0023 v1.1 已于 2026-12-21 全部签批，但 ADR-0096/0097 的「关联 change」仍是 `backlog:` 占位；ADR-0095 阶段 A（显式 `enable_turn_loop=true` 缺 provider/harness ⇒ fail-fast，不再静默回落 legacy）已随 commit `19313ef9` 落地 ⇒ 阶段 B（默认翻转）的时间窗开始计时，而阶段 B 的前置（E1/E2/E3）尚未立项；objective 的 Gate 1 要求 E1 先落地。

## What Changes

### In Scope（E1 切片 = ADR-0096 V1/V2/V5/V6；本提案的 AC 只覆盖本块）

- **根 run scope（ADR-0096 D1）**：每次 `chat()` 创建根 run scope；外部 `stop_token` 与内部 `stop_source` 链接同一取消域（**不重做 L-C9 的链接逻辑**，只补「子调用继承 + 注册项释放 + `dispose()` 语义」）；父 scope 生命周期长于所有已 join 的子调用；退出/取消时释放对应注册项（含 `chat()` 异常路径 ⇒ 清理改 scope guard / RAII）。
- **显式 provider resolver/bundle（ADR-0096 D2）**：执行作用域内以显式 resolver/bundle 提供能力并区分 L3 `ITurnProvider` 与 L1 `ILLMProvider`；`set_llm_provider()` 同时满足两者（保留 L1 句柄或可解析来源）；只 `set_provider(ITurnProvider)` 时 harness 可用、meta-loop 明确返回 `ProviderNotConfigured`（**不新增反向 L3→L1 适配器**）。
  - **接口方案不在本提案定死**（ADR-0096 明令字段/布局留给 OpenSpec design），但 design.md 必须收敛且满足 4 条硬约束：① 不把裸 `ILLMProvider*` 塞进 `ToolCallContext`；② 不给 `ITurnProvider` 新增虚函数（`include/agenticdsl/contract/illm_turn.h` ∈ `PDK_CONTRACT_DEPS`，加虚函数已定性 breaking）；③ scope 必须能抵达**工具执行**（含 `CoordinatorBackend` 与无 backend 两条路径）；④ 若新增 contract 头，须同步 `tests/test_sync_pdk_contract.sh` 的发布头清单断言。
- **取消域贯通（additive 签名；缺省 = 旧语义，旧调用零编译破坏）**：下列接口新增可选 scope/token 透传，未传入时保持旧行为：`ToolCallExecutor::execute_tool_calls`、`ToolCallContext`、`IToolExecutionBackend::execute`（additive 重载或默认回退）、`NodeExecutor::execute_generate_subgraph`、`TopoScheduler`→`ExecutionSession::execute_node`、`ProviderLLMTool` 构造点。
- **兼容与回滚（ADR-0096 D5）**：旧签名 `set_llm_provider(ILLMProvider&)` / `set_provider(shared_ptr<ITurnProvider>)` 保持可用；`loop/meta_loop` 入参 schema 不变（`prompt`/`context`，`pdk_entry.cpp:797-803`）；`loop/set_parent_provider` 语义定死为「legacy 直调装配入口」——**scope 命中时 scope 是唯一权威，TLS 不参与裁决**；harness/chat 路径不得依赖该工具；回滚路径 = 显式 provider + per-invocation 独立预算，**不得回退 TLS 权威**。
- **ADR-0094 迁移矩阵（禁止删断言）**：逐条给出「条款 → file:line → 旧断言 → 新断言 → 归属 E1/E2」；改写后原断言仍须在同一测试文件中存在（保留回归覆盖）。

### Out of Scope（明确不做）

- **E2 预算/账本切片全部不在本提案**（ADR-0096 V3/V4）：单 run ledger、多投影、父子预算真值表、原子预留/释放、usage 不双计/不伪造、`constraint_scope`/`constraint_kind`/`constraint_also` ⇒ Gate 1 通过后另立 `loop-runtime-execution-scope-e2`。
- 不做硬实时取消/强杀 provider（`std::stop_token` 是协作取消，不承诺强杀不配合的 provider）。
- 不改 `max_turns` 语义、不改事件族（`loop.*` 已退役）、不改 Replay/ContextProjection。
- 不开放宿主工具转发（ADR-0097 D4，另立 ADR）；不夹带 ADR-0097 范围（工具面/审批/审计）。
- 不做 ADR-0095 阶段 B 默认翻转（`enable_turn_loop` 默认值仍为 `false`）。
- 不改 `loop/meta_loop` 入参 schema、不改 `IBudgetController` 既有虚函数签名、不新增 `ErrorCode` 枚举值、不引入 `uncensored` 逃生口。
- 不做结构化并发 / `DomainWorkerPool` 固定 worker 行为变更；不删改 ADR-0094 旧断言（只改写，不删）。
- 不自动执行 `scripts/sync-pdk.sh` 的 commit/push 分支（独立仓发布需用户确认）。
- 不支持同一 `ChatSession` 并发 `chat()`（`current_token_`/`current_cancellation_id_` 是单值无锁）。

- **E2 承接的接口约束（Gate 1 后另立提案；此处只锁边界防跑偏）**：E2 复用 E1 的根 run scope 与 provider resolver，**不得另起一套临时上下文**；E2 必须处理的既有落点：父 run 限额字段（`max_cost_usd` 现不存在；`AgentConfig.budget_limit_usd` 只在 `chat_session.cpp:963-979` 告警）、`ExecutionBudget` move/reset（`src/core/types/budget.h:41-74` + `src/core/engine.cpp:397-407`）、`exceeded()` 与 `try_consume_*` 的边界差（`budget.h:81-122`）、三处既有记账点（`src/core/engine.cpp:122-126`、`src/common/llm/cost_tracking_decorator.cpp:37-45`、`pdk_entry.cpp:140`）、`constraint_*` 字段与 ADR-0023 v1.1 字段优先级的对齐。

## Acceptance Criteria

- [ ] **AC-E1-1 provider 权威：scope 命中即唯一权威（正 + 负 + 对抗）** —— 载体：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（新增 SECTION）或新增 `tests/test_chat_session_provider_scope.cpp`。
  - (a) 主线程：`ChatSession::set_llm_provider(mock)` + `enable_turn_loop=true` + `AgentConfig.tools={"loop/meta_loop"}`，**不调用** `loop/set_parent_provider` ⇒ `loop/meta_loop` 的 tool message `data.ok==true` 且 `data.dynamic_paths` 非空（现状该路径必然 `ProviderNotConfigured` ⇒ 判别力来源）。
  - (b) 并行批次：`execute_tool_calls(..., parallel=true)` 且 `parallel_tool_workers(2,true)==2` ⇒ 并行分支的 `loop/meta_loop` 同样 `data.ok==true`。
  - (c) 仅 L3：只 `set_provider(ITurnProvider)` ⇒ harness 可用（tool 消息回填正常），`loop/meta_loop` 的 `meta.error_code=="ProviderNotConfigured"`（**原文保留，不得为 `Unknown`**），且 tool message / `tool.execution.end` / `tool.audit.completed` 三处一致（ADR-0023 v1.1 D2/V4）。
  - (d) 对抗：同一 run 同时设 TLS provider A 与 scope provider B（mock 返回不同文本）⇒ 实际请求走 B（按 mock call_history 的请求内容断言）。
  - (e) 静态判定：`grep -n "tls_parent_provider" pdk/loop_agent/src/pdk_entry.cpp` 的命中处必须全部落在明示 legacy 直调分支内；scope 命中分支的 provider 取值来源唯一（design.md 给出该分支清单）。
  - (f) 不串 provider：session A、B 各自 provider ⇒ 各自请求走各自 provider（按 session 归属断言 call_history）。
- [ ] **AC-E1-2 取消域贯通与注册项零残留** —— 载体：同上测试文件 + 复用 `tests/test_tool_cancel_semantics.cpp` 的既有取消语义。
  - (a) 四个取消注入点（外部 `stop_token` / `request_stop()`）× 三个位置（provider 中 / 工具执行中 / `generate_subgraph` 生成中）⇒ 可观测结果一致：`ChatResult.success==false` 且 `harness.run.error` 的 `error_code=="Cancelled"`（若 E1 不新增 `ChatResult.stop_reason`/`error_code` 字段，以此二者为判据；新增则 AC 同步更新）。
  - (b) 并行 worker 中取消：并行批次进行中 `request_stop()` ⇒ 批次内 provider 调用收到「已请求取消」的 token（以 mock provider 记录的 token 状态断言）。
  - (c) 注册项零残留：`CancellationRegistry` 活跃条目数在 4 条路径（正常完成 / 外部 token / `request_stop()` / provider 抛异常）后均 == 0 ⇒ **E1 必须含把 `chat()` catch 路径缺失的 `unregister`（`chat_session.cpp:1017-1034`）改为 scope guard**。
  - (d) `dispose()`：定义为「请求取消 + 不等待在途 run」；断言 dispose 后新 `chat()` 返回可诊断的 disposed 错误；在途 run 结束后 `harness_.reset()` 不产生 UAF（ASan 构建下无报告）。
  - (e) 协作取消边界：不配合 token 的 provider 仍不被打断（保留 ADR-0094 D6 语义），并有测试与文档说明。
- [ ] **AC-E1-3 兼容、回滚与 `loop/set_parent_provider` 语义**。
  - (a) 旧签名可编译可用：`set_llm_provider(ILLMProvider&)`、`set_provider(shared_ptr<ITurnProvider>)` 的既有调用点全部编译通过且既有测试全绿（`git diff` 显示这两个签名未改）。
  - (b) `loop/meta_loop` 入参 schema 不变：tool 的 `input_schema` 仍只声明 `prompt`（必填）+ `context`（可选 JSON 字符串），既有断言不破。
  - (c) `loop/set_parent_provider`：scope 命中时 TLS 不参与裁决（由 AC-E1-1(d)(e) 覆盖）；legacy 直调用法（`tests/test_loop_agent_plugin.cpp` 等）仍绿；harness/chat 路径不依赖该工具（AC-E1-1(a) 即证据）。
  - (d) 回滚定义：design.md 写出回滚步骤（改哪个开关/配置、期望行为、库内对照组），且回滚**不得**回退 TLS 权威路径（负向：回滚步骤文本 + 对抗测试仍成立）。
- [ ] **AC-E1-4 ADR-0094 迁移矩阵闭合（禁止删断言）** —— design.md 内给出矩阵表（条款 / file:line / 旧断言 / 新断言 / 归属 E1|E2），至少覆盖：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:519-535`（worker 无 TLS → 新：有 scope 则成功）、同文件 `:594-615`（并行 batch `ProviderNotConfigured` → 新：成功且不串 provider）、同文件 `:617-644`（取消不打断不配合 provider → 拆成「不配合仍不打断」+「配合可取消」两条）、同文件 `:271-276`（`tokens_used==14`、`get_session_cost()` 增长 ⇒ **归属 E2，E1 标注 pending 不改**）、同文件 `:447-`（`max_duration_sec` 仅边界检查 ⇒ 标注不变）、`examples/turn_loop/turn_loop.cpp:379` 与 `examples/pdk_chat_demo/main.cpp:751` 的 `loop/set_parent_provider` 装配处置决策、ADR-0094 D4/D6/V7 文案 before→after（D4 与 usage 口径归 E2）。判定：矩阵逐行给出「旧断言 file:line → 新断言 file:line」，且**改写后原断言仍须在同一测试文件中存在**（`git diff` 对该测试文件只增不减）。
- [ ] **AC-E1-5 构建与依赖（发布头 / 独立仓 / 全量回归）**。
  - (a) `bash tests/test_sync_pdk_contract.sh` 通过；若新增 contract 头，同步更新该脚本的发布头清单断言（`tests/test_sync_pdk_contract.sh:37-47`）。
  - (b) `ITurnProvider` 未新增虚函数：`git diff include/agenticdsl/contract/illm_turn.h` 无虚函数新增（`virtual` 计数不增）。
  - (c) 独立仓构建验证在**本地工作目录**完成（`cmake -S . -B build && cmake --build build` + `ctest --test-dir build`）；**不执行** `scripts/sync-pdk.sh` 的 commit/push 分支（发布需用户确认）。
  - (d) 全量回归：`ctest --test-dir build-test -LE must_realllm` 全绿（含新增定向用例）；新增用例不得标 `must_realllm` 冒充已验。
- [ ] **AC-E1-6 明确不做的判定句（可机判否定式）** —— 每条给出判定命令：(a) 不新增 `ErrorCode` 枚举值 ⇒ `git diff src/core/types/tool_result.h` 无枚举新增行；(b) 不改 `max_turns` 语义 ⇒ `git diff pdk/chat_session/src/agent_harness.h` 中 `max_turns` 相关行未变；(c) 不翻转默认路径 ⇒ `include/agenticdsl/pdk/chat_session.h` 的 `enable_turn_loop` 默认值仍为 `false`；(d) 不改 `loop/meta_loop` 入参 schema（证据 = AC-E1-3(b)）；(e) 不改 `IBudgetController` 既有虚函数签名 ⇒ `git diff` 该头无既有虚函数签名变更；(f) 不引入 `uncensored` 逃生口 ⇒ `grep -rn "uncensored" src/ pdk/ include/` 命中数不增；(g) 不夹带 ADR-0097 范围（审批/审计/工具面）⇒ `git diff --name-only` 不触及审批/审计相关文件（design.md 列允许清单）；(h) 不删旧断言（证据 = AC-E1-4）。
- [ ] **AC-E1-7 治理回填与文档同步** —— (a) ADR-0096「关联 change」由 `backlog: loop-runtime-execution-scope` 回填为实际 change 名 + AC 映射（**architect 侧动作，需切 architect 角色**；本提案只登记待办）；(b) `docs/active-status.md` 的 ctest 计数以 `ctest -N` 实测更新；(c) design.md 必含：ADR-0094 迁移矩阵 + 回滚步骤 + scope 接口方案的 4 条硬约束核对表；(d) change 的 `## Acceptance` 与本提案 `## Acceptance Criteria` 逐条对应（rdd-builder P0 生成，ADR-0065 AC-2 逐字节一致）。

## Capabilities

- **run 级执行作用域有唯一载体**：provider 与取消域由根 run scope 持有，harness/子引擎/并行 worker 不再依赖 TLS 权威（AC-E1-1）。
- **`loop/meta_loop` 在默认 harness 路径上可用**（不手工装配 `loop/set_parent_provider`）——这是当前**主线程也不可用**的能力（AC-E1-1(a)(b)）。
- **取消在 provider/工具/生成中/并行 worker 四处可观测，且注册项零残留**（AC-E1-2）。
- **provider 错误码在信封/消息/事件/审计四处无损**（`ProviderNotConfigured` 原文保留，不降级为 `Unknown`）（AC-E1-1(c)）。
- 明确**不计**新增契约覆盖：预算/用量域（E2）、审批/审计（ADR-0097）、默认路径翻转（ADR-0095 阶段 B）。

## Impact

- **改动面**（E1 预计，design.md 定稿）：`pdk/chat_session/src/chat_session.cpp`（根 run scope 创建 `:749-768`、provider 注入 `:612-614`、异常路径清理 `:1017-1034`、`dispose()` `:659-680`）、`pdk/chat_session/src/agent_harness.{h,cpp}`、`pdk/loop_agent/src/pdk_entry.cpp`（provider 取值与工具注册 `:578-606`、`:782-806`；`loop/set_parent_provider` `:681-722`）、`include/agenticdsl/tools/tool_call_executor.h`（scope/token 透传 `:410-439`、`:597-606`）、`include/agenticdsl/tools/tool_execution_backend.h:31`、`src/common/policy/execution_policy.h:233`（`ToolCallContext`）、`src/modules/executor/node_executor.{h,cpp}`（`:596,639`）、`src/modules/scheduler/topo_scheduler.cpp`（`:270,377,528`）、`include/agenticdsl/contract/itool_registry.h` 与 `include/agenticdsl/contract/illm_turn.h`（**仅在必要时；加虚函数禁止**）；测试：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` + 新增定向用例。
- **风险**：① `set_llm_provider()` 只构造 L3 适配器（`chat_session.cpp:612-614`），若在 `ChatSession` 内再包 `CostTrackingDecorator` 会与「调用方传已装饰 provider」的既有契约（`include/agenticdsl/pdk/chat_session.h:347-364`）叠加 ⇒ **E1 不得引入二次装饰**（属 E2 账本域）；② `ILLMProvider&` 是非拥有引用，与「provider 生命周期由宿主/执行作用域持有」需在 design.md 明确（只存非拥有指针 or 新增 shared_ptr 重载）；③ `execution_policy.h` ∈ `PDK_HEADER_DEPS`、`itool_registry.h`/`illm_turn.h` ∈ `PDK_CONTRACT_DEPS` ⇒ 只允许 additive，禁 breaking；④ 同一 `ChatSession` 并发 `chat()` 不安全（`current_token_`/`current_cancellation_id_` 单值无锁）⇒ 本轮不支持，AC 不覆盖；⑤ 取消为协作式，不保证强杀不配合的 provider。
- **估时**：3–5 天（E1 单切片：scope 载体 + provider resolver + 取消穿透 + 迁移矩阵 + 定向/全量验证 + 文档同步；不含 E2/E3/阶段 B）。
- **依赖**：ADR-0096（✅ Approved 2026-12-21）；ADR-0094（as-built，迁移对象）；ADR-0023 v1.1（wire code 信封，已随 `19313ef9` 落地）；objective `objective-loop-runtime-hardening`（Gate 1–5）；前置 change：无（E1 是本线首个实施切片）；E2/E3 依赖 E1 验收通过。
