# loop-runtime-execution-scope-e1 — Design

> 配套：`proposal.md`（生成自 improvement `loop-runtime-execution-scope` 的 5 段）、`specs/loop-runtime-execution-scope/spec.md`（4 条 ADDED requirement）、`tasks.md`（9 个 Task）、实施计划 `.rddf/plans/loop-runtime-execution-scope-e1.md`。
> 架构依据：ADR-0096（✅ Approved 2026-12-21）D1/D2/D5 + V1/V2/V5/V6；ADR-0094（as-built，迁移对象）；ADR-0023 v1.1（wire code 信封，已随 `19313ef9` 落地）。

## 1. 目标与范围

**目标**：让 `loop/meta_loop` 在**默认 harness 路径**上可用（不手工装配 `loop/set_parent_provider`），并把本次 run 的取消域贯通到 provider / 工具执行 / 子引擎 / 并行 worker。

**In Scope**（ADR-0096 V1/V2/V5/V6）：

1. 根 run scope（provider 解析 + 取消域）在 `chat()` 内构造，生命周期 = 本次 `chat()`。
2. 显式 provider resolver/bundle，区分 L3 `ITurnProvider` 与 L1 `ILLMProvider`；scope 命中即唯一权威。
3. 取消域贯通到工具执行、调度器节点、子引擎、并行 worker。
4. 旧签名与 `loop/meta_loop` 入参 schema 保持可用；回滚不得回退 TLS 权威路径。
5. ADR-0094 的旧断言**逐条改写**（保留回归覆盖），矩阵见 §6。

**Out of Scope**：E2 的预算/账本切片（ADR-0096 V3/V4）、ADR-0097 的审批/审计/工具面、ADR-0095 阶段 B 默认翻转、宿主工具转发、硬实时取消/强杀 provider、结构化并发与 `DomainWorkerPool` 行为变更。

## 2. 架构决策

### D1 — 作用域载体：`RunScope`（provider 解析器 + 取消 token）

```cpp
// src/common/policy/execution_policy.h（**已发布头** ⇒ 只允许 additive）
class ILLMProvider;                       // 前向声明（发布面不依赖 internal src 头）
using LlmProviderResolver = std::function<ILLMProvider*()>;

struct RunScope {
  LlmProviderResolver llm_provider;       ///< 空 ⇒ 无 L1 视图
  std::stop_token cancel_token{};         ///< 空 token ⇒ 旧语义（不可取消）
};

struct ToolCallContext {
  /* …既有字段… */
  std::stop_token cancel_token{};         ///< ADR-0096 D1 additive
  LlmProviderResolver llm_provider_resolver;  ///< ADR-0096 D2 additive（非裸指针）
};
```

**为什么用解析器而不是裸指针**：ADR-0096 D2 要求「provider 生命周期由宿主/执行作用域持有」；裸 `ILLMProvider*` 字段无法表达「谁持有、活多久」，且会把生命周期责任推给每个消费者。解析器（`std::function`，按值拷贝）让**宿主**持有 provider、让**作用域**只持有解析规则 ⇒ 悬垂不可能发生（宿主先死 ⇒ 会话已失效）。

### D2 — 取消 token 的注入点：`RunScopeProvider`（非拥有转发装饰）

```cpp
// src/common/llm/run_scope_provider.h（新建，internal src ⇒ 不进发布面）
class RunScopeProvider final : public ILLMProvider {
  // 转发到宿主 provider，并把 **run 的 token** 注入每次 generate / generate_stream
};
```

**为什么不用「逐层加 token 参数」**：子引擎内部的 `generate_subgraph`（`src/modules/executor/node_executor.cpp:596,639`）自己传的是**空 token**，而调度器层（`src/modules/scheduler/topo_scheduler.cpp:270,377,528`）与 `ExecutionSession` 都没有 token 通道 ⇒ 逐层加参数要改 4 个内部模块 + `DSLEngine` 构造签名。改为在**provider 边界**注入 token 后：子引擎拿到的是 run scope 的 provider ⇒ 其内部任何 `generate()` 都落在同一取消域，**零内部模块改动**。

**为什么不用 `ILLMProviderDecorator` 基类**（`include/agenticdsl/contract/i_llm_provider_decorator.h:50`）：它 `unique_ptr` 接管 inner 的**所有权**，而宿主持有的是 `ILLMProvider&`（非拥有）⇒ 语义不匹配。

### D3 — scope 的传递路径（4 跳，尾部默认参数 ⇒ 既有调用点零改动）

```
ChatSession::chat()                     ← 构造 RunScope（cancel_token = source->get_token()）
  └─ AgentHarness::run(..., token, &run_scope)          （尾部新增默认参数）
       └─ execute_tool_calls(..., cancel_token, llm_provider_resolver)  （尾部新增默认参数）
            └─ detail::execute_one_call → ToolCallContext{ cancel_token, llm_provider_resolver }
                 ├─ 无 backend 路径：registry.call_tool_with_context(name, args, tool_ctx)
                 └─ 有 backend 路径：backend->execute(call, meta, &tool_ctx)   ← 新增**带默认实现**的重载
                      └─ loop/meta_loop（register_tool_function_contextual）
                           └─ scope provider 优先 → TLS 仅 legacy 直调兜底
                                └─ RunScopeProvider 注入取消 token → 子引擎内 generate_subgraph 同域
```

**关键既有能力复用**：`register_tool_function_contextual` / `call_tool_with_context` **已存在**（`include/agenticdsl/contract/itool_registry.h:30-31,94,167`；`include/agenticdsl/tools/secure_tool_registry.h:158,160`）⇒ 本 change 不新增工具注册机制，只换 `loop/meta_loop` 的注册形态。

### D4 — `loop/meta_loop` 的 provider 解析优先级

| 场景 | provider 来源 | 期望结果 |
|---|---|---|
| harness/chat 路径（scope 命中） | `ctx.llm_provider_resolver()` | 成功；**TLS 不参与裁决** |
| legacy 直调（`loop/set_parent_provider` 后 `call_tool`） | `tls_parent_provider`（兜底） | 与既有行为逐字一致（既有测试不破） |
| 两者都无 | — | `ProviderNotConfigured`（原文保留，不降级 `Unknown`） |

**TLS 降级为兜底的含义**：`tls_parent_provider` 仍在 `pdk/loop_agent/src/pdk_entry.cpp:344` 存在，但**不再是 harness/chat 路径的权威** ⇒ 满足 ADR-0096 D5「不得退回 TLS 权威路径」。

**AC-E1-1(e) 分支清单**（`grep -n tls_parent_provider pdk/loop_agent/src/pdk_entry.cpp` 全部命中的归属）：

| 命中行 | 归属分支 | 说明 |
|---|---|---|
| `:346` | 定义（`thread_local` 存储） | 仅存储；不是裁决点 |
| `:382-393` | `run_process_task`（`loop/process_task` 的 legacy 直调） | legacy 直调路径（无 scope 入口） |
| `:415-430` | `run_execute_plan`（`loop/execute_plan` 的 legacy 直调） | legacy 直调路径 |
| `:604` | **`run_meta_loop` 的 legacy fallback**（`if (provider == nullptr)` 才读） | scope 命中时该行**不执行**；scope 是唯一权威 |
| `:724-728` | `loop/set_parent_provider` 工具本体（legacy 装配入口） | 不改语义；harness/chat 不依赖它 |
| `:939-986,1064` | `loop/run` 的 legacy 直调 | legacy 直调路径（本 change 不改） |
| `:1157-1165,1204-1214` | `loop/process_task` / 另一 legacy 工具直调点 | legacy 直调路径 |

⇒ scope 命中分支的 provider 取值**唯一来源** = `tool_ctx.llm_provider_resolver()`（`pdk_entry.cpp:603`）；TLS 只在 `:604` 的 legacy fallback（resolver 缺或返回 null）被读。

### D5 — `IToolExecutionBackend` 的带 ctx 重载（additive）

```cpp
virtual ToolResult execute(const ToolCall& call, const ToolMetadata& meta,
                           const ToolCallContext* scope) {
  (void)scope;
  return execute(call, meta);     // 默认委托 ⇒ 既有实现零改动
}
```

`include/agenticdsl/tools/tool_execution_backend.h` **不在**发布面集合（`PDK_HEADER_DEPS` / `PDK_CONTRACT_DEPS` / `PDK_EXTRA_PUBLIC_HEADERS` 均无它）⇒ vtable 变更不构成发布面破坏。

### D6 — 取消域贯通清单（additive；缺省 = 旧语义）

| 接口 | 改动 | 缺省行为 |
|---|---|---|
| `ToolCallExecutor::execute_tool_calls` | 尾部新增 `cancel_token` / `llm_provider_resolver` | 不传 ⇒ 旧语义 |
| `detail::BatchContext` / `execute_one_call` | 搬运到 `ToolCallContext` | 同上 |
| `IToolExecutionBackend::execute` | 新增带默认实现的 3 参重载 | 同上 |
| `AgentHarness::run` | 尾部新增 `const RunScope* scope = nullptr` | 同上 |
| `ChatSession::chat` | 构造 `RunScope`；`harness_->run(..., &run_scope)` | 旧签名（`set_llm_provider` 未调用 ⇒ scope 无 L1 视图） |
| `loop/meta_loop` | contextual 注册 + scope provider + `RunScopeProvider` | scope 未命中 ⇒ TLS 兜底 |
| 子引擎内 `generate_subgraph` | **零改动**（由 `RunScopeProvider` 覆盖） | 无 scope ⇒ 传空 token（旧语义） |

### D7 — 注册项零残留（RAII 守卫）

`chat()` 现有三处内联 `unregister`（`pdk/chat_session/src/chat_session.cpp:889-894,898-903,923-928`）在**异常路径**（`:1017-1034` 的 catch）不执行 ⇒ `CancellationRegistry` 残留活跃条目。改为 `CancellationRegistrationGuard`（析构兜底）+ 正常路径显式 `release()`（保持「正常返回立刻释放」语义）。

## 3. 四条硬约束的核对表（来自 improvement AC-E1-3 / delta）

| # | 约束 | 本设计的落实点 | 机械判据 |
|---|---|---|---|
| ① | 不把裸 `ILLMProvider*` 塞进 `ToolCallContext` | D1：`LlmProviderResolver` = `std::function<ILLMProvider*()>` | `grep -n "ILLMProvider\* " src/common/policy/execution_policy.h` ⇒ 无裸指针字段 |
| ② | 不给 `ITurnProvider` 新增虚函数 | D1–D5 全程未触碰 `include/agenticdsl/contract/illm_turn.h` | `git diff include/agenticdsl/contract/illm_turn.h` ⇒ 空 |
| ③ | scope 必须能抵达工具执行（含 CoordinatorBackend 与无 backend 两条路径） | D3：`execute_one_call` 填 ctx；backend 走带 ctx 重载 | 新增用例断言两条路径都收到 scope |
| ④ | 若新增 contract 头须同步发布头清单断言 | **本设计不新增 contract 头**（`RunScope` 落在已发布的 `execution_policy.h`，`RunScopeProvider` 落在 internal src） | `git diff --name-only` 无新 contract 头；`bash tests/test_sync_pdk_contract.sh` PASS |

## 4. 错误码面（不新增能力，只做断言）

ADR-0023 v1.1 的 lossless wire code 已随 `19313ef9` 落地（`extract_error_fields` / `ensure_error_envelope` / `apply_extracted_error`；`meta.error_code` 权威、顶层 `error_code` 仅 typed mirror）。本 change **不改**错误码机制，只要求：

- `loop/meta_loop` 的 `ProviderNotConfigured` 以**原文**出现在 `meta.error_code`（不得为 `Unknown`）；
- tool message / `tool.execution.end` / `tool.audit.completed` 三处携带同一 wire code（ADR-0023 v1.1 V4）。

⇒ 断言写在新用例里，**不改** `src/core/types/tool_result.h`（不新增 `ErrorCode` 枚举值）。

## 5. 回滚步骤（可执行、可演练）

1. **单点回滚开关**：把 `loop/meta_loop` 的 provider 解析改回「仅 TLS」分支（`pdk/loop_agent/src/pdk_entry.cpp` 的 `run_meta_loop` 一处 if）⇒ 行为回到 ADR-0094 as-built 形态。
2. **取消域回滚**：`AgentHarness::run` 不再传 scope ⇒ 工具/子引擎拿不到 token ⇒ 取消回到「只到 harness/provider 边界」（L-C9 已修的形态，不退更差）。
3. **库内对照组**：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 的 legacy SECTION（scope 未命中 ⇒ 走 TLS）即为对照组，回滚后仍应全绿。
4. **不得回退项**（ADR-0096 D5）：回滚路径**不得**引入「以 TLS 为权威」的双权威并存，也**不得**删除 ADR-0094 的旧断言（只允许改写）。

## 6. ADR-0094 迁移矩阵（旧断言改写，禁止删除）

**实测落点（2026-12-22 实施后，line 以本 worktree 为准）**：

| ADR-0094 条款 | 旧断言 file:line | 新断言 file:line（改写后） | 归属 | 处置 |
|---|---|---|---|---|
| D6（并行 TLS 限制） | `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:519-535` | `:660-706` 两条并存：(a) legacy 直调（无 scope 无 TLS）仍 `ProviderNotConfigured`；(b) scope 命中（worker 线程）`loop/meta_loop` 成功（`ok=true`、`dynamic_paths` 非空） | E1 | 改写为两条 SECTION（旧断言原文保留） |
| D6（并行 TLS 限制） | 同文件 `:594-615` | `:764-820` 两条 SECTION：(a) 无 scope ⇒ `ProviderNotConfigured`（旧断言保留）；(b) parallel batch + scope ⇒ 两个 outcome 均 ok、各自 graph 路径可区分 | E1 | 改写（旧断言保留在同一 TEST_CASE） |
| D6（取消） | 同文件 `:617-644` | `:821-893` 拆两条 SECTION：(a) legacy 直调（无 scope token）不打断 80ms blocking provider（旧断言保留）；(b) scope 命中 + 配合 token 的 provider 被取消 | E1 | 拆两条 |
| D4（per-invocation 预算） | 同文件 `:271-276`（`tokens_used==14`） | — | **E2** | 标注 pending E2，本 change 不改 |
| D6（usage 口径） | 同文件 `:273-276`（`get_session_cost()` 增长） | — | **E2** | 标注 pending E2，本 change 不改 |
| D6（`max_duration_sec` 边界） | 同文件 `:447-481`（now `:588-622`） | 不变（同一 TEST_CASE 未改） | E1 | 标注「不变」 |
| D5（宿主工具不转发） | 同文件 `:537-550`（now `:707-721`，`fs/read` ⇒ `ToolNotRegistered`） | 不变（同一 SECTION 未改） | E1 | 标注「不变」 |
| V7（已知限制断言） | ADR-0094 §五 V7 三条 | 逐条 before→after（见下表；**ADR 正文由 architect 改，本 change 不改 ADR**） | E1 | 条款文案同步改写（矩阵给出 before→after） |
| `loop/set_parent_provider` 装配点 | `examples/turn_loop/turn_loop.cpp:379` | — | E1 | **处置：保留（legacy 直调装配入口；harness/chat 路径已不依赖它——AC-E1-1(a) 证据）。本 change 不改示例。** |
| `loop/set_parent_provider` 装配点 | `examples/pdk_chat_demo/main.cpp:751` | — | E1 | **处置：保留（同上；`loop/set_parent_provider` 的语义定为「legacy 直调装配入口」，scope 命中时不参与裁决）。本 change 不改示例。** |

**V7 before→after（供 architect 同步 ADR-0094 §五 V7；本 change 不改 ADR 正文）**：

| # | before（ADR-0094 §五 V7 原文） | after（E1 后的可测事实） | 测试载体 |
|---|---|---|---|
| 1 | 「取消不打断进行中的 provider 调用」 | 「legacy 直调（无 scope）不打断进行中的 provider 调用；scope 命中且 provider 配合 `stop_token` 时可取消」 | `test_meta_loop_bridge.cpp:826-893` |
| 2 | 「`max_duration_sec` 仅在收尾/YIELD 检查」 | 不变 | `test_meta_loop_bridge.cpp:588-622` |
| 3 | 「并行 worker 线程 provider 缺失走 `ProviderNotConfigured` fail-fast」 | 「无 scope 时仍 `ProviderNotConfigured` fail-fast；scope 命中时并行 worker 经 scope provider 成功」 | `test_meta_loop_bridge.cpp:764-820` |

**E1 新增断言（非改写）**：`test_meta_loop_bridge.cpp:895-`（harness 路径 scope 权威 / 两 session 不串 provider / TLS vs scope 对抗 / L3-only 三处 wire code 一致 / input schema 不变 / cancel 域 4 路径 / 并行批次取消 token）；`tests/test_run_scope_provider.cpp`；`tests/test_tool_execution_scope.cpp`；`tests/test_chat_session_llm_scope.cpp`。

**机械判据**：`git diff --numstat examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 只增不减（实测 +711/-38，净 +673）；被改写的旧断言**仍须在同一测试文件中存在**（旧断言正文逐条保留在改写后的 SECTION 内）。

## 7. 风险与边界

| 风险 | 缓解 |
|---|---|
| `RunScopeProvider` 与宿主已装饰 provider 叠加导致**双计** | 该类**只做 token 注入**，不碰计费；并在 D2 的注释里写死「不得叠加计费装饰」 |
| `ILLMProvider&` 非拥有 ⇒ 宿主先析构 ⇒ 悬垂 | 解析器捕获的是**裸 L1 指针值**（非 `this` 捕获）⇒ 悬垂只可能来自宿主自身的生命周期错误（既有契约：宿主必须活过会话）；`set_llm_provider` 文档同步写明 |
| 同一 `ChatSession` 并发 `chat()` 不安全（`current_token_`/`current_cancellation_id_` 单值无锁） | 本轮**不支持**并发 chat（scope 随 chat 作用域，不做跨 chat 共享）⇒ 登记为已知限制，不在 AC 覆盖范围 |
| 取消为协作式，不保证强杀不配合的 provider | 保留 ADR-0094 D6 语义；`RunScopeProvider` 只传 token，不承诺中断 |
| 发布面（`execution_policy.h`）变更 ⇒ 独立仓副本需重新同步 | Task 8 在**本地工作目录**完成同步 + 独立仓构建验证；**不**自动 push（发布需用户确认） |
| 同一 session 连续两次 `chat()` 的 provider 切换 | scope 每次 chat 重新构造 ⇒ 天然按 run 隔离（AC-E1-1(f)） |

## 8. 与 E2 / E3 的接口边界

- **E2**（`loop-runtime-execution-scope-e2`，Gate 1 后）复用 E1 的 `RunScope` / provider resolver，**不得另起一套临时上下文**；E2 必须自行处理的既有落点（父 run 限额字段、`ExecutionBudget` move/reset、`exceeded()` vs `try_consume_*` 边界差、三处既有记账点、`constraint_*` 字段与 ADR-0023 v1.1 优先级对齐）见 improvement 的「E2 承接的接口约束」段。
- **E3**（`loop-subengine-policy-audit`，ADR-0097）依赖 E1 的 provider/取消上下文（子引擎策略测试需要真实 provider 注入路径），但其工具面/审批/审计**不在**本 change 范围。

## 9. 实施顺序与验证口径

实施按 `.rddf/plans/loop-runtime-execution-scope-e1.md` 的 9 个 Task 顺序执行（Task 1 → 9）。每个 Task 走 TDD 5 步（先写失败测试 ⇒ 验证失败 ⇒ 最小实现 ⇒ 验证通过 ⇒ defer commit）。

**验收口径**（= proposal 的 7 条 AC，ADR-0065 AC-2 逐字节来源）：

- `ctest --test-dir build-test -R '^(test_run_scope_provider|test_tool_execution_scope|test_chat_session_llm_scope|test_meta_loop_bridge)$' --output-on-failure` 全绿；
- `ctest --test-dir build-test -LE must_realllm` 全绿（基线 387 + 本 change 新增）；
- `bash tests/test_sync_pdk_contract.sh` PASS；独立仓本地构建 + ctest 通过；
- `python3 tools/docs_drift_audit.py` 0 drift；
- `openspec validate loop-runtime-execution-scope-e1 --strict` ⇒ valid。
