# loop-subengine-policy-audit Specification

## Purpose
子引擎（`loop/meta_loop` / `loop/run` / `loop/execute_plan`）的安全契约（ADR-0097 V1–V6）：工具面与审批面两轴独立、工具面默认 `isolated`、审批面 fail-closed（无策略/无元数据/无可答复 transport 一律拒绝）、生成图 `permissions` 不得自签放大能力、无 bus 仍需可断言审计；错误码按有效注册表存在性单点裁决（未注册 `ToolNotRegistered`、已注册但被拒 `PermissionDenied`）。

## Requirements

### Requirement: 工具面与审批面 MUST 是两条独立轴

工具面三态（isolated/restricted/inherit）与审批面（继承父策略/无策略/无可答复 transport）MUST NOT 合并为单一三态；`exposure` 只负责可见性、不承担审批判据。审批面内部 MUST 再分两轴并分轴独立传播：策略轴（`IExecutionPolicy`：`requires_approval` / `can_skip` / `should_execute`）与 transport 轴（`ApprovalCallback`）；任一轴缺失 ⇒ 该轴 fail-closed，另一轴 MUST NOT 补齐（`approval_mode=inherit_parent_policy` + `policy == nullptr` ⇒ 创建期 `no_policy` 拒绝；缺 transport 轴 ⇒ 需审批调用执行期 `no_transport` 拒绝）。

#### Scenario: 同一子引擎调用在两轴组合下的判定

- **WHEN** 子引擎内的工具调用被判定
- **THEN** 工具面与审批面各自给出结论，MUST NOT 由其中一轴代替另一轴；审批面内部策略轴与 transport 轴亦各判各的，任一轴缺失 MUST NOT 被另一轴补齐

### Requirement: 工具面默认 MUST 为 `isolated`

`restricted` 与 `inherit` 本轮存在但一律确定性拒绝（固定错误码 + 可读原因），MUST NOT 静默回落 `isolated`

#### Scenario: 子引擎契约显式声明 restricted 或 inherit

- **WHEN** 子引擎被创建且声明非 isolated 工具面
- **THEN** 以固定错误码拒绝，MUST NOT 静默降级为 isolated

### Requirement: 审批判定 MUST 只由策略与注册元数据与 transport 可答复性决定

判定入口唯一为 `IExecutionPolicy::requires_approval` 加注册表 `ToolMetadata.approval`；`exposure` MUST NOT 参与审批。归因 MUST 与真因一致：空/缺失 transport ⇒ `no_transport`；非空 callback 返回 false 或抛异常（捕获视为拒绝）⇒ `denied_by_approval`；策略 `should_execute=false`（两轴均显式）⇒ `denied_by_policy`；`can_skip=true` 或 `requires_approval=false` ⇒ 放行（不调用 callback）。既有三格优先级先于 outcome 映射（`deny_without_parent_policy` ⇒ `no_transport`、`!has_transport` ⇒ `no_transport`、`!has_policy` ⇒ `no_policy`）MUST 保持不变。

#### Scenario: 无策略或无注册元数据或无可答复 transport

- **WHEN** 子引擎内发生需审批的工具调用
- **THEN** 一律 fail-closed 拒绝，MUST NOT 因默认值看起来可执行而放行
- **AND** 归因 MUST 为 `no_transport` / `no_policy`，MUST NOT 虚构为 `denied_by_approval`

### Requirement: 子引擎路径 MUST NOT 继承 `make_test_auto_callback(true)`

子引擎审批面 MUST 经显式注入的契约获得。宿主 `DSLEngine` 默认构造（两轴 provenance 标志 `policy_explicit_` / `transport_explicit_` 均为 false）⇒ `propagation_requested=false` ⇒ 三条 `loop/*` 路径维持 `deny_without_parent_policy` + `policy=nullptr` + `transport=nullptr`（与现状逐字节一致）。仅当宿主**显式**注入（`set_execution_policy` 置 `policy_explicit_`；`set_approval_callback(非空)` 置 `transport_explicit_`）时，生产 `loop/*` 子引擎才走 `inherit_parent_policy` 并分别复制两轴；宿主默认夹具 `make_test_auto_callback(true)` 永不可成为传播源。

#### Scenario: 子引擎内触发需审批调用

- **WHEN** 无可答复 transport
- **THEN** 调用被拒绝且审计记录 policy_result 为拒绝，MUST NOT 存在自动批准回调生效
- **AND** 宿主默认夹具（`make_test_auto_callback(true)`）非测试面调用点 = 0，永不可成为传播源

### Requirement: 生成图自声明 `permissions` MUST NOT 放大能力

授权 MUST 只读注册表元数据与父策略，`permissions` 仅作声明与兼容检查

#### Scenario: 生成图声明 `permissions: ["tool:fs/read"]` 而注册表或策略未授权

- **WHEN** 生成图内的工具调用
- **THEN** 仍被拒绝，MUST NOT 因图内自声明而放行

### Requirement: 错误码 MUST 按有效注册表存在性裁决

未在有效注册表 MUST 返回 `ToolNotRegistered`，已注册但被工具面或审批面或策略拒绝 MUST 返回 `PermissionDenied`，二者 MUST 携带 ADR-0023 canonical `meta.error_code`。父侧拒绝（`denied_by_approval` / `denied_by_policy`）与缺轴拒绝（`no_transport` / `no_policy`）的 wire code MUST 均为 `PermissionDenied`，并在 `loop/*` 工具返回顶层 JSON `error_code`、`ToolResult.meta.error_code`、`tool.execution.end` args、`tool.audit.completed` args+meta 四处一致；创建期拒绝（`no_policy` / `max_nesting_depth`）的 loop/* JSON MUST 为 `error_code=PermissionDenied` + `reason=<out_reason>`。

#### Scenario: 子引擎调用宿主 `fs/read`（本轮不转发，子 registry 未注册）

- **WHEN** 该调用被拒
- **THEN** 返回 `ToolNotRegistered` 且 wire code 与结果码一致，MUST NOT 降级为 `Unknown`

### Requirement: 无 bus 不等于免审计

子引擎的危险或被拒调用 MUST 产出含 caller/source、tool、policy_result、trace_id、tool_call_id 的审计记录；审计写失败时危险操作 fail-closed。`caller_source` MUST 携带完整传播链（含深度，如 `loop/run:run#1 -> loop/execute_plan:execute_plan#2`），`trace_id` = `run_scope_id`，`tool_call_id` = `node_path`。创建期拒绝（`no_policy` / `max_nesting_depth`）MUST 同样写一条审计记录（`policy_result` = reason）。审计复合键 `(run_scope_id, caller chain, node_path)` MUST 无碰撞。

#### Scenario: 子引擎无 `IInteractionBus` 但配置了审计 sink

- **WHEN** 触发危险调用
- **THEN** 仍产出字段齐备的审计记录，sink 写失败则拒绝执行

### Requirement: 回滚 MUST 只能退到更严格的 `isolated` 与 fail-closed

MUST NOT 恢复 auto-approve、inherit 或 `uncensored`；MUST NOT 引入 `uncensored` 逃生口

#### Scenario: 回滚到上一版本配置

- **WHEN** 子引擎路径被回滚
- **THEN** 工具面仍为 `isolated`、审批面仍 fail-closed，且无自动批准回调

### Requirement: 生产 `loop/*` 子引擎路径 MUST 经宿主显式注入传播父策略与父审批通道

三条生产路径（`loop/meta_loop` · `loop/run` · `loop/execute_plan`）MUST 共用 `apply_loop_subengine_contract` 唯一映射点：两轴都显式注入 ⇒ 子契约 `approval_mode=inherit_parent_policy` + 父 policy + 父 callback；只显式策略轴 ⇒ `inherit_parent_policy` + 策略，需审批调用执行期 `no_transport`；只显式 transport 轴 ⇒ 创建期 `no_policy` 拒绝（子未创建，`invoked==0`）；两轴都未注入 ⇒ `deny_without_parent_policy`。

#### Scenario: 宿主两轴显式注入后生产 loop/* 子引擎走父裁决

- **WHEN** 宿主以 `set_approval_callback(非空)` 与 `set_execution_policy(mode)` 显式注入两轴，再经 `loop/*` 工具创建子引擎
- **THEN** 子契约 `approval_mode == inherit_parent_policy`、`policy != nullptr`、`transport` 完整保真，需审批调用逐次走父 `IExecutionPolicy` 与父 callback 裁决
- **AND** 三条 `loop/*` 路径同源生效

#### Scenario: 两轴未显式注入时生产路径维持默认拒绝

- **WHEN** 宿主为默认构造（未显式注入任一轴）时经 `loop/*` 创建子引擎
- **THEN** 子契约维持 `deny_without_parent_policy`、`policy == nullptr`、`transport == nullptr`，需审批调用被拒且 reason=`no_transport`

### Requirement: 传播载荷 MUST 完整保真且沿嵌套链复制

传播载体 MUST 是 `ToolCallContext` 的单个 additive 聚合成员（含策略轴、完整 `ApprovalCallback`、两轴 provenance、depth、deadline、传播链）。子 `ApprovalHandler` 构造的 `ApprovalRequest`（tool_name / 完整 `meta` / 完整 `ctx` / preview / request_id / created_at）MUST 原样到达父回调，MUST NOT 做字段摘要或重建。子引擎 MUST 把收到的载荷沿嵌套链原样传给下一层（per-invocation 复制，MUST NOT 共享可变状态），MUST NOT 使用 TLS / 静态 / 全局注册表。

#### Scenario: 父回调收到完整 ApprovalRequest

- **WHEN** 子引擎内需审批调用触发父 callback
- **THEN** 父回调收到的 `ApprovalRequest` 字段与宿主直接调用同保真度（含 `meta.approval.force_approval_always` 等）

### Requirement: 嵌套深度 MUST 有编译期上限

传播载荷 MUST 携带 `depth`（宿主=0，每层 +1），对**所有** `loop/*` 子引擎创建生效（不论两轴是否注入；默认链同样受限）。`kMaxLoopSubengineDepth = 4`：允许创建的子引擎深度 ≤ 4；深度 4 再调用 `loop/*`（所求 depth 5）MUST 在创建期拒绝，reason=`max_nesting_depth`、`error_code=PermissionDenied`、`invoked==0`、写审计（`policy_result=max_nesting_depth`）。检查顺序 MUST 先深度检查再 `validate_subengine_contract`。上限 MUST NOT 提供 runtime 配置 / env 放宽。

#### Scenario: 深度三态

- **WHEN** 逐层创建 `loop/*` 子引擎
- **THEN** depth ≤ 4 成功；所求 depth 5 被创建期拒绝且不创建子引擎

### Requirement: 审批 request_id MUST 进程内唯一

`ApprovalHandler` 的所有路径（含非空 `session_id`）MUST 一律用进程内唯一生成器（`steady_clock` + 原子计数）；MUST 废止 `session_id + "-" + call_count_this_session` 分支。`session_id` / `run_scope_id` / 传播链只作独立归因字段，MUST NOT 作唯一性来源。

#### Scenario: 两个子引擎并行审批 request_id 互不相同

- **WHEN** 两路同 `node_path` 的并行审批触发（以及同一非空 session 相同 call_count 的连续两次审批）
- **THEN** 两个 `ApprovalRequest.request_id` MUST 互不相同

### Requirement: 审批超时 MUST 为协作式且 deadline 沿链取较小者

传播载荷 MUST 携带绝对 `deadline`（`steady_clock` time_point）；每层传播 `new_deadline = min(parent_deadline, now + layer_limit)`；子 `ApprovalHandler` 的 `default_timeout_ms = max(0, min(contract.approval_timeout_ms, remaining_until_deadline))`。MUST NOT 承诺硬超时 / watchdog；不配合的永久阻塞回调不受保护。

#### Scenario: timeout_ms 沿嵌套链单调不增

- **WHEN** 子引擎需审批调用进入父回调
- **THEN** 回调收到的 `timeout_ms == max(0, min(parent_remaining, child_limit))` 且沿链条单调不增
