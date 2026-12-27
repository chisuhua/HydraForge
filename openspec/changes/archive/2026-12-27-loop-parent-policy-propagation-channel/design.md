# loop-parent-policy-propagation-channel — Design

- **change**: `loop-parent-policy-propagation-channel`（ADR-0099 D1–D8 实施）
- **日期**: 2026-12-26
- **角色**: builder（rdd-builder P1）
- **上游**: `.rddf/improvements/loop-parent-policy-propagation-channel.md`（5 段 + metis 结论）
- **架构依据**: ADR-0099（✅ 2026-12-25）· ADR-0098（前置：默认审批面收紧 + 唯一显式 callback 注入 API + `DenialReason::denied_by_policy`）· ADR-0097（D1–D5 不改）· ADR-0092 · ADR-0096 D5 · ADR-0023 v1.1

## 1. 目标与范围

把生产 `loop/*` 三条路径（`loop/meta_loop` · `loop/run` · `loop/execute_plan`）的子引擎创建从「`policy=nullptr` + `transport=nullptr` ⇒ 需审批调用一律 `no_transport`」扩成「宿主**显式**注入两轴时，子内需审批调用由父侧策略 + 父侧审批通道**逐次**裁决」；默认路径（未显式注入）逐字节不变。

- 实施依据 = ADR-0099 D1–D8；测试判据 = ADR-0099 V1–V8（AC-A1..A10 ↔ V1..V8）。
- 不改 ADR-0097 D1–D5 决策；不开放宿主工具转发；不恢复 auto-approve / inherit / uncensored；不新增逃生口 / env / 配置开关。

## 2. 现状（as-built，2026-12-26）

- **三条创建路径共用同一映射点**：`pdk/loop_agent/src/pdk_entry.cpp:248-265` `apply_loop_subengine_contract` 统一写 `approval_mode = deny_without_parent_policy`、`policy = nullptr`、`transport = nullptr`；三处调用点 `:543`（execute_plan）、`:739`（meta_loop）、`:1149`（run）。
- **`LoopScopeBinding`**（`pdk_entry.cpp:213-228`）：`resolver` / `token` / `scope_hit` / `audit_sink`；由 `binding_from_tool_context(ctx)` 从 `ToolCallContext` 只读取值。
- **`ToolCallContext`**（`src/common/policy/execution_policy.h:252+`，已发布 `PDK_HEADER_DEPS`）：已有 `llm_provider_resolver` / `cancel_token` / `subengine_audit_sink`（additive 先例）；**无审批传播载荷**。
- **`ApprovalRequest` / `ApprovalCallback`**（`include/agenticdsl/policy/approval_types.h:50,102`）不在发布清单；`IExecutionPolicy`（`include/agenticdsl/policy/iexecution_policy.h`）亦不在。
- **ADR-0098 已落地**：`DSLEngine` 有 `set_approval_callback(ApprovalCallback)`（`src/core/engine.cpp:505`）、`has_explicit_approval_callback_` + `explicit_approval_callback_`（引擎成员）；默认构造 / `set_execution_policy` 的默认 callback 为空（默认 fail-closed）。**尚无** `policy_explicit_` 标志（`set_execution_policy` 未区分「显式设置」与默认构造）。
- **`apply_subengine_contract`**（`engine.cpp:528-563`）只回 `bool`；`validate_subengine_contract(contract, &reason)` 已支持 `out_reason`（`src/common/policy/subengine_contract.h:158-169`）；`apply_subengine_contract` 未把 `out_reason` 外传（只 LOG_WARN）。
- **`request_id`**（`src/common/policy/approval_handler.cpp:62-64`）：非空 `session_id` 走 `session_id + "-" + call_count_this_session`（跨子引擎撞号）；空 session 走 `generate_request_id("req")`。
- **`ApprovalOutcome`** 四值（`approval_types.h:77+`，ADR-0098 D2）；执行器三格优先级 = `node_executor.cpp:935-943`（`deny_without_parent_policy` ⇒ `no_transport`、`!has_transport` ⇒ `no_transport`、`!has_policy` ⇒ `no_policy`）—— 不改。
- **子注册工具需审批实例**：`calculate`（`ApprovalPolicy{true,true,false,false}`，`pdk_entry.cpp:662-668`）；子内还注册 `loop/execute_plan`（可套娃）；既有 2 级生产用例 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1575-1623`。
- **审计复合键现状**：`caller_source` = `origin.parent_tool + ":" + subengine_kind`（`node_executor.cpp:1058-1061`）、`tool_call_id` = 节点路径（`:1068`）⇒ 多层同名 `execute_plan` / 相同 `/home/...` 路径会撞键。
- **静态基线**：`grep -rn "make_test_auto_callback(true)" src/ pdk/ include/` = **0**（2026-12-26 实测）；ctest 总数 413 / `-LE must_realllm` 有效 399。

## 3. 架构决策（ADR-0099 D1–D8 的实施落点）

### D1 — 两轴独立传播；缺轴语义分创建期 / 执行期

- 传播两轴：**策略轴**（`std::shared_ptr<IExecutionPolicy>`）与 **transport 轴**（完整 `ApprovalCallback`）；任一轴缺失 ⇒ 该轴 fail-closed，另一轴**不得**补齐。
- `apply_loop_subengine_contract` 是三条路径**唯一**映射点（禁只塞 `policy` 不改 `approval_mode` 的静默 no-op）：

| 宿主显式注入状态（D3） | 子契约 `approval_mode` | `contract.policy` | `contract.transport` | 子内需审批调用 |
|---|---|---|---|---|
| 两轴都未显式注入（默认） | `deny_without_parent_policy` | `nullptr` | `nullptr` | `no_transport`（现状不变） |
| 两轴都显式 | `inherit_parent_policy` | 父 policy | 父 callback（完整保真） | 走父三步策略；需审批 ⇒ 父 callback：`true` ⇒ 执行；`false`/抛异常 ⇒ `denied_by_approval` |
| 只显式策略轴 | `inherit_parent_policy` | 父 policy | 空 | `can_skip`/`requires_approval=false` ⇒ 放行；需审批 ⇒ `no_transport` |
| 只显式 transport 轴 | —（创建期拒绝） | — | — | `validate_subengine_contract` ⇒ `out_reason=no_policy`；`invoked==0`；JSON `error_code=PermissionDenied` + `reason=no_policy` |

- `propagation_requested = policy_explicit_ || transport_explicit_`；`!propagation_requested` ⇒ 第一行（默认不变）。
- `DSLEngine::apply_subengine_contract` 追加**非发布面**可选参数 `std::string* out_reason = nullptr`（源码兼容；`engine.h` 内部头）；loop/* 按 `out_reason` 分支：`no_policy` / `max_nesting_depth` ⇒ `PermissionDenied` + `reason`，其余注入失败 ⇒ 既有 `InvalidParams`。
- 策略三方法语义（实现为准）：`should_execute=false` ⇒ 拒绝 `denied_by_policy`；`can_skip=true` ⇒ 放行；`requires_approval=false` ⇒ 放行。

### D2 — 通道 = `ToolCallContext` 追加一个 additive 聚合成员（完整保真 + 发布面 C′）

- 载具 = `ToolCallContext` 上单个 additive 聚合成员（如 `ParentApprovalPropagation parent_approval;`），字段：
  1. `std::shared_ptr<IExecutionPolicy> policy`（**前向声明** `class IExecutionPolicy;`）；
  2. `ApprovalCallback transport`（完整 `std::function<bool(const ApprovalRequest&, int timeout_ms)>`）；
  3. `bool policy_explicit` / `bool transport_explicit`（D3 provenance）；
  4. `int depth`（D5）；
  5. `std::optional<std::chrono::steady_clock::time_point> deadline`（D7）；
  6. 传播链 `chain`（D6）。
- **完整保真**：子 `ApprovalHandler` 构造的 `ApprovalRequest`（tool_name / 完整 `meta` / 完整 `ctx` / preview / request_id / created_at）**原样**到达父回调；不做摘要/重建。
- **发布面 C′**：在已发布的 `execution_policy.h` 中前向声明 `struct ApprovalRequest;`，并把 `ApprovalCallback` 别名定义在该头（`approval_types.h` 复用同一别名，单一定义）；`PDK_CONTRACT_DEPS` 17 头**不变**。若独立仓编译探针失败 ⇒ `approval_types.h` 加入 `PDK_EXTRA_PUBLIC_HEADERS`（不改 17）；`IExecutionPolicy` 前向声明失败同理走 `iexecution_policy.h`。**实施前置探针**先跑，结果写进 `.rddf/reviews/<change>-abi.md`。
- **门控只作用于审批两轴**：`depth` / `chain` 结构元数据**不受两轴门控**（默认链同样受 D5 深度上限 / D6 复合键约束）；`deadline` 仅当 transport 轴显式时填充。
- **填充点**：`NodeExecutor` 构造 per-invocation `ToolCallContext` 处（`node_executor.cpp:883-901`）—— 宿主填两轴（来自自身 provenance）+ `depth`/`chain`（宿主 depth=0、空链）；子引擎填两轴（来自 `SubEngineRuntimeContext`，契约注入时写入）+ `depth`/`chain`（来自 `SubEngineOrigin`）；`binding_from_tool_context` 只读不写。
- **沿嵌套链复制**：子引擎把收到的载荷原样传给下一层（per-invocation 复制，不共享可变状态）。

### D3 — 两轴 provenance；默认夹具永不可传播

- 宿主 `DSLEngine` 新增两个独立 provenance 标志：
  - `policy_explicit_`：**仅**由显式 `set_execution_policy(PolicyMode)` 置位（构造器默认 `PolicyFactory::create(Agent)` 不算显式）；
  - `transport_explicit_`：**仅**由 `set_approval_callback(非空)` 置位；空 callback = 重置且清 `false`。
- 默认构造（两标志均 false）⇒ `propagation_requested=false` ⇒ 不传播（子契约 `deny_without_parent_policy` + `nullptr`）；默认夹具永不可成为传播源。
- 与 ADR-0098 D3 的 4 条组合规则逐条对齐：契约绑定的引擎上调 setter/`set_execution_policy` ⇒ 失败且不改状态；`set_execution_policy` 保持已有显式 callback 且置 `policy_explicit_=true`；重复注入 = 覆盖；空 callback = 重置；只允许无在途 `run()` 时修改；先 callback 后 policy（或反之）最终两标志都 true 才能两轴同时传播；只显式 callback、未显式 policy ⇒ 按 D1 第四行**创建期拒绝 `no_policy`**（不得静默回落构造器默认策略）；只显式 policy、未显式 callback ⇒ D1 第三行。
- `PolicyMode::Yolo` **不视为** opt-in（保留 `force_approval_always` floor）。
- 前置：ADR-0098 已落地（本 change 开工前核对 `set_approval_callback` 存在 + 非测试面 `make_test_auto_callback(true)` = 0，实测已满足）。

### D4 — 归因与错误码（逐行定死）

| 触发条件 | 层 | `DenialReason` | wire `error_code` | 审计 `policy_result` |
|---|---|---|---|---|
| 两轴都未显式注入（默认） | 执行期 | `no_transport` | `PermissionDenied` | `no_transport` |
| 只显式 transport 轴（策略缺） | 创建期 | 无（子未创建；`out_reason=no_policy`） | loop/* JSON `PermissionDenied` + `reason=no_policy` | `no_policy`（写父侧 `binding.audit_sink`） |
| 只显式策略轴（transport 缺）+ 需审批 | 执行期 | `no_transport` | `PermissionDenied` | `no_transport` |
| 只显式策略轴（transport 缺）+ `should_execute=false` | 执行期 | `no_transport`（既有 `!has_transport` 先命中） | `PermissionDenied` | `no_transport` |
| 父回调返回 `false`（含协作式超时） | 执行期 | `denied_by_approval` | `PermissionDenied` | `denied_by_approval` |
| 父回调抛异常 | 执行期 | `denied_by_approval`（捕获 → 视为拒绝，不崩溃） | `PermissionDenied` | `denied_by_approval` |
| 父策略 `should_execute=false`（两轴均显式） | 执行期 | `denied_by_policy` | `PermissionDenied` | `denied_by_policy` |
| 父策略 `can_skip=true` 或 `requires_approval=false` | 执行期 | 放行（不调用 callback） | — | `executed` |

- 错误码四处一致：`loop/*` 顶层 JSON `error_code`、`ToolResult.meta.error_code`、`tool.execution.end` args、`tool.audit.completed` args+meta。
- 既有三格优先级（`node_executor.cpp:935-943`）**不改**；`denied_by_policy` 仅在 `approval_mode=inherit_parent_policy` + `has_policy` + `has_transport` 均成立且 `outcome=denied_by_policy` 时取（ADR-0098 D2 同口径）。
- 创建期两类拒绝（`no_policy` / `max_nesting_depth`）写 `SubEngineAuditRecord` 到 `binding.audit_sink`（若提供；否则新建 per-invocation `InMemoryAuditSink`）：`tool` = 当前 `loop/*` 工具名、`policy_result` = reason、`caller_source` = 完整链、`trace_id` = `run_scope_id`、`tool_call_id` = `node_path`；sink 写失败 ⇒ 仍 fail-closed、不创建子引擎。

### D5 — 嵌套深度上限（`kMaxLoopSubengineDepth = 4`）

- `depth` 宿主 = 0，每个创建的子引擎 = 父 depth + 1；对所有 `loop/*` 创建生效（含默认链）；缺 `depth` 字段（非经 `NodeExecutor` 的直调路径）按 0。
- `kMaxLoopSubengineDepth = 4`（**编译期常量**，写入实现与 ADR）；深度 4 再调用 `loop/*`（所求 depth 5）⇒ 创建期拒绝 `max_nesting_depth`；**检查顺序**：先深度检查 ⇒ 再 `validate_subengine_contract`。
- 拒绝形态：`apply_loop_subengine_contract` 返回固定 reason `max_nesting_depth`；loop/* JSON `ok:false` + `error_code:"PermissionDenied"` + `reason:"max_nesting_depth"`；**不创建**下一层子引擎（`invoked==0`）；写审计记录（`policy_result=max_nesting_depth`）。
- 不得提供 runtime 配置 / env 放宽；不得复用 `max_subgraph_depth` 预算语义（后者耗尽时 `success=true` 优雅收尾，本上限是创建期 fail-closed 拒绝）。
- N=4 ≥ 2：既有 2 级生产用例必须继续可用。

### D6 — `request_id` 唯一化 + 审计复合键

- `ApprovalHandler` **所有**路径（含非空 session）一律用 `generate_request_id("req")`（`steady_clock` + 原子计数，`approval_handler.cpp:15-22`）；**废止** `session_id + "-" + call_count_this_session` 分支（`:62-64`）。`session_id` / `run_scope_id` / 传播链作独立归因字段保留。
- 审计复合键 = `(run_scope_id, caller chain, node_path)`；`caller_source` 携带完整传播链（含深度，如 `loop/run:run#1 -> loop/execute_plan:execute_plan#2`）；`trace_id` = `run_scope_id`；`tool_call_id` = `node_path`。
- 审批去重沿用既有 per-node memo（`in_flight` / `audit_in_flight`，`node_executor.cpp:858-880,1036-1070`），**不新增**第三套去重机制。
- 同步更新 `include/agenticdsl/policy/approval_types.h:48` 的过期注释（`request_id` 生成口径）。
- 范围：进程内唯一（sync callback 同进程）；跨进程不受约束。

### D7 — 协作式超时（deadline 沿链取较小者）

- 传播载荷携带绝对 `deadline`（`steady_clock::time_point`）：每层 `new_deadline = min(parent_deadline, now + layer_limit)`；子 `ApprovalHandler` 的 `default_timeout_ms = max(0, min(contract.approval_timeout_ms, remaining_until_deadline))`。
- transport 实现 MUST 遵守 `timeout_ms` 上界（`approval_transport.h:39-46`）；**不保证**硬超时 / watchdog（不配合的永久阻塞回调不会被救回，登记为残余）。

### D8 — 工具面零变更 + 实施前置 + 基线

- 工具面不动：`ToolFaceMode::restricted`/`inherit` 仍确定性拒绝；宿主 `fs/*`·`shell/*` 仍不转发。
- 发布面 / ABI：`ToolCallContext` additive 成员 ⇒ **ABI breaking**（`sizeof` 变，源码兼容）⇒ 出 `.rddf/reviews/<change>-abi.md` 判定 + 独立仓编译探针 + 独立仓构建 / ctest / examples + `tests/test_sync_pdk_contract.sh` 4/4（`PDK_CONTRACT_DEPS` 17 头不变）+ `tools/check_pdk_closure.py` + `scripts/verify_pdk_contract_face.sh`。
- 静态基线：`make_test_auto_callback(true)` 非测试面 = **0**（ADR-0098 落地后）；全量 ctest 基线 = **413/399**（实测 2026-12-26），只增不减。

## 4. 文件改动清单（预估）

| 文件 | 改动 |
|---|---|
| `src/common/policy/execution_policy.h` | `struct ApprovalRequest;` 前向声明 + `ApprovalCallback` 别名定义 + `ToolCallContext` 单个 additive 聚合成员（`parent_approval`） |
| `include/agenticdsl/policy/approval_types.h` | 复用 `ApprovalCallback` 别名（单一定义）；`:48` 过期注释更新 |
| `src/core/engine.h` / `src/core/engine.cpp` | `policy_explicit_` 标志；`set_execution_policy` 置位；`set_approval_callback` 置/清 `transport_explicit_`；`apply_subengine_contract(contract, out_reason=nullptr)`；`SubEngineRuntimeContext` 记录注入的 `depth` / `chain` / `deadline` |
| `src/common/policy/subengine_contract.h` | 若需常量：`kMaxLoopSubengineDepth = 4`（或放 `pdk_entry.cpp` 同址）；`SubEngineContract` 是否需新字段由实现定（禁平行结构） |
| `src/common/policy/approval_handler.cpp` | `request_id` 全路径 `generate_request_id("req")` |
| `src/modules/executor/node_executor.cpp` | 填 `ToolCallContext.parent_approval`（宿主 / 子引擎两形态）；`caller_source` 完整链；`denied_by_policy` 归因分支（仅在四条件均成立时）；不动三格优先级 |
| `pdk/loop_agent/src/pdk_entry.cpp` | `apply_loop_subengine_contract` 读 `binding.parent_approval` ⇒ 按 D1 真值表写 `approval_mode` / `policy` / `transport`；深度检查（先于 `validate_subengine_contract`）；`out_reason` 分支 + 创建期审计 |
| `tests/` | 新增生产路径 E2E + 并发 + 多层嵌套 + 归因四处一致 + 默认不变负向；更新 `test_subengine_security_defaults` / `test_subengine_policy_matrix` 的断言（如有） |
| `.rddf/reviews/<change>-abi.md` | 发布面 / ABI 判定 + 独立仓编译探针结果（`<change>` = `loop-parent-policy-propagation-channel`） |

## 5. 测试策略（ADR-0099 V1–V8 逐条）

- **V1（↔ AC-A1）**：真实需审批子注册工具（`calculate`，禁 mock-only）逐行真值表：两轴显式 + callback true ⇒ 成功；false ⇒ `denied_by_approval` + `invoked==0`；只策略轴 ⇒ `no_transport` / `requires_approval=false` ⇒ 放行 / `can_skip=true` ⇒ 放行；`should_execute=false` ⇒ `denied_by_policy` + `invoked==0`；只 transport 轴 ⇒ 创建期 `no_policy`；两轴都未注入 ⇒ `no_transport` + `invoked==0`。
- **V2（↔ AC-A2）**：归因拆分（空 transport / false / 抛异常 / `should_execute=false`）+ 四处一致 + 审计 `policy_result` + 消融（改回归因 ⇒ 原因测试必红）。
- **V3（↔ AC-A3 + AC-A4）**：默认不变（三路径 `deny_without_parent_policy`、`no_transport`）；静态守卫基线 = 0；默认构造子引擎不得自动批准（`invoked==0`）。
- **V4（↔ AC-A5）**：真实 2 级嵌套（`loop/run` → `loop/execute_plan`）允许第 1 层编排工具、拒绝最深层叶子；另两用例分别在第 1/2 层拒绝；审计断言完整 caller chain；深度三态 + 默认链同样受深度上限；创建期 `no_policy`/`max_nesting_depth` 各写审计。
- **V5（↔ AC-A6）**：两路并行（`std::barrier` + 短 timeout ≤200ms + 总耗时 <5s）；`request_id` 在两组场景互不相同；审计复合键无碰撞。
- **V6（↔ AC-A7）**：空 transport / false / 抛异常 / 超时（`timeout_ms == max(0, min(parent_remaining, child_limit))` 且单调不增）；组合用例只策略轴 + `should_execute=false` ⇒ `no_transport`。
- **V7（↔ AC-A8 + AC-A9）**：工具面零变更回归 + ABI 判定文件 + `test_sync_pdk_contract.sh` 4/4 + `check_pdk_closure.py` + `verify_pdk_contract_face.sh` + 独立仓构建/ctest/examples + 编译探针。
- **V8（↔ AC-A10）**：`ctest --test-dir build-test -LE must_realllm` 总数 ≥ 413、有效 PASS ≥ 399；新测试数写入验收报告。

## 6. 风险与回滚

- **风险**：ABI breaking（`ToolCallContext` 尺寸）；`request_id` 唯一化影响面超子引擎路径（审批相关用例须回归）；深度上限改变可达行为（现有生产最深 2 层）；完整 `ApprovalCallback` 的 `std::function` 拷贝成本（可接受）。
- **回滚**：保留已发布的 ABI 成员（不回退 `ToolCallContext` additive 成员）；只**停止填充 / 停用**传播 ⇒ 回到 `deny_without_parent_policy` + `no_transport`（更严）；不得以「保留传播但放宽默认」回滚；深度上限只能改本 ADR，不得 runtime 放宽。
