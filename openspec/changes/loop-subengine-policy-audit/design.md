# loop-subengine-policy-audit — Design

- **change**: `loop-subengine-policy-audit`（ADR-0097 D1–D5 · V1–V6）
- **日期**: 2026-12-24
- **角色**: builder（rdd-builder P1）
- **上游**: `.rddf/improvements/loop-subengine-policy-audit.md`（5 段 + metis 结论）
- **架构依据**: ADR-0097（✅ 2026-12-21）· ADR-0092（审批判据归属）· ADR-0094（D5 工具可见性 / V6 无转发白名单）· ADR-0023 v1.1（`meta.error_code`）· ADR-0068（事件族）
- **范围裁决（作者 2026-12-24）**: 收口 + 显式注入 seam；**全局 `DSLEngine` 默认 auto-approve 不动**，仅子引擎路径改

## 1. 目标与范围

把子引擎（`loop/meta_loop` / `loop/run` / `loop/execute_plan`）从「默认 auto-approve + 无审计 + 无暴露策略继承」收口为
**工具面默认 `isolated` + 审批面 fail-closed + 可断言审计**，并给出两轴契约的可机判真值表。

本设计**只定义本切片**（ADR-0097 V1–V6）；预算 / provider / 取消 / 用量归 ADR-0096（已归档）；
宿主工具转发**不开放**（ADR-0097 D4/E）⇒ 本轮不做 capability 授权模型。

## 2. 现状（as-built，2026-12-24）

- **只有 3 条路径创建子 `DSLEngine`**：`loop/meta_loop`（`pdk/loop_agent/src/pdk_entry.cpp:674`）、
  `loop/run`（`:1077`）、`loop/execute_plan`（`:485`）；`loop/process_task`（`:895`）、
  `loop/set_parent_provider`（`:754`）、`loop/run_plan`（`:1231`）、`loop/run_verify`（`:1278`）**不**创建。
- **三条路径都不传策略 / 审批 / 暴露 / bus / tool_backend** ⇒ 落到 `DSLEngine` 默认装配：
  `src/core/engine.cpp:109-113`（构造器）与 `:468-474`（`set_execution_policy`）写入
  `ApprovalHandler(policy_, make_test_auto_callback(true), 300000)`；`make_test_auto_callback` 恒回传布尔
  （`src/common/policy/approval_callbacks.cpp:63-67`）⇒ **审批面被完全短路**。
- **子引擎无审计面**：`tool.execution.start/end`、`tool.audit.completed/denied` 全部由 `ToolCoordinator` 发射
  （`src/common/tools/tool_coordinator.cpp:539` / `:441` / `:882` / `:370`）；子引擎 `tool_coordinator_ = nullptr`
  （`src/core/engine.cpp:116`）、`bus_ = nullptr`（`src/core/engine.h:281`）、
  `SchedulerConfig` **无 bus 字段**（`src/modules/scheduler/factory.h:29-40`）⇒ 子引擎内**一条事件都不发**。
- **暴露策略在子引擎路径失效**：`ToolExposurePolicy` 只在 harness 生效
  （`pdk/chat_session/src/agent_harness.cpp:296,352-354`）；子引擎那次
  `build_tool_declarations(registry, wanted, strict=false)`（`pdk/loop_agent/src/pdk_entry.cpp:1102-1103`）
  的 policy 实参缺省 `nullptr`。
- **工具面只有 `loop/meta_loop` 有隔离**：`apply_meta_loop_tool_whitelist`（`pdk_entry.cpp:592-638`，调用点 `:678`）
  收缩到 `calculate`；`loop/run` / `loop/execute_plan` **无白名单**，但子 registry 是全新 `ToolRegistry`
  ⇒ 宿主 `fs/*` / `shell/*` 同样不可达（**未转发**）。⚠ `ToolRegistry` 构造默认注册
  `web_search` / `get_weather` / `calculate`（`src/common/tools/registry.cpp:19-72`），
  `loop/meta_loop` 会清理而 `loop/run` / `loop/execute_plan` **不清理**。
- **审批判定与错误码判定分散**：DSL 路径 `node_executor.cpp:829-872` 分三支
  （coordinator 优先 → `approval_handler_` → `FailClosedReadonlyPolicy` 兜底），
  拒绝时抛**裸 `std::runtime_error`**（`:846` / `:865`）⇒ **不产生 `ErrorCode`**、穿不过 ADR-0023 信封；
  而 `ToolCallExecutor` 路径产出 `PermissionDenied` / `ToolNotRegistered` + `meta.error_code`
  （`include/agenticdsl/tools/tool_call_executor.h:383-388`）⇒ **两条路径可能返回不同码**。
- **生成图权限自签**：`NodeExecutor::check_permissions`（`src/modules/executor/node_executor.cpp:113-127`）
  只认 `tool:` 前缀 +「工具是否注册」，失败抛裸 `runtime_error`；图级 `permissions` 只存不判
  （`src/modules/parser/markdown_parser.cpp:199-205`、`src/modules/parser/node_factory.cpp:66-70`）。
- **审计载荷缺归属**：`audit_meta()`（`tool_coordinator.cpp:66-81`）含 `request_id` / `tool_name` / `category` /
  `caller_layer` / `session_id`，但 `trace_id` **仅 denied 路径**有（`:379`）、`tool_call_id` **仅 `execution.*`** 有（`:112`）。
- **无 `uncensored` 逃生口**：`grep -rn "uncensored" src/ pdk/ include/` = **0 命中**。

## 3. 架构决策

### D1 — 子引擎契约对象（新增**内部**头，不进发布面）

- 新增 `src/common/policy/subengine_contract.h`（**不进** `PDK_HEADER_DEPS` / `PDK_CONTRACT_DEPS` /
  `PDK_EXTRA_PUBLIC_HEADERS` ⇒ 发布面零变更，`tests/test_sync_pdk_contract.sh` 无需改）：
  - `enum class ToolFaceMode { isolated, restricted, inherit }`（默认 `isolated`）
  - `enum class SubEngineApprovalMode { inherit_parent_policy, deny_without_parent_policy }`
  - `struct SubEngineOrigin { std::string parent_tool; std::string subengine_kind; std::string run_scope_id; }`
  - `struct SubEngineContract { ToolFaceMode tool_face; SubEngineApprovalMode approval_mode;
    IExecutionPolicy* policy /*非拥有*/; std::function<bool(const ApprovalRequest&)> transport /*可答复 transport；空 = 不可答复*/;
    std::shared_ptr<IAuditSink> audit_sink; SubEngineOrigin origin; }`
- `IAuditSink` 最小接口（同头内声明）：`record(SubEngineAuditRecord)`，
  记录字段固定为 `caller_source` / `tool` / `policy_result` / `trace_id` / `tool_call_id`（缺项记 `unavailable`，**不得伪造**）。
- **禁 TLS / 全局作权威**（ADR-0096 已否决 TLS 权威路径）；**禁**把 `ILLMProvider*` / 预算字段塞进本契约（E1/E2 域）。
- `restricted` / `inherit` **存在但一律拒绝**：契约解析到非 `isolated` ⇒ 立即以固定错误码拒绝（见 D3），**不得**静默回落。

### D2 — 注入 seam（替换「子引擎默认继承 auto-approve」）

- `DSLEngine` 增加 **additive** 入口（`src/core/engine.h`，**非发布面**）：
  `void apply_subengine_contract(const SubEngineContract&)` ⇒
  ① 用契约里的 `policy` + `transport` 重建 `approval_handler_`（**非拥有** policy；transport 空 ⇒ 不可答复）；
  ② 把 `audit_sink` + `origin` 存入引擎（供 `SchedulerConfig` 透传到 `NodeExecutor`）；
  ③ 记录 `tool_face`（非 `isolated` ⇒ 标记为「声明即拒」）。
- **只替换 `approval_handler_`，不动 `policy_` 的默认构造**：`src/core/engine.cpp:109-113` / `:468-474`
  的 `make_test_auto_callback(true)` **保持原样**（全局默认不动 ⇒ 宿主引擎与既有测试行为不变）。
  ⇒ 子引擎在**注入之前**若被调用，仍是旧行为（窗口内无请求，不构成实际风险；用例以「注入后」为准）。
- **3 处装配点显式注入**（`pdk/loop_agent/src/pdk_entry.cpp:485` / `:674` / `:1077` 之后）：
  - `tool_face = isolated`；`approval_mode = deny_without_parent_policy`（**本轮无父策略可继承**：
    `loop_agent` 是独立插件，拿不到 harness 的 `IExecutionPolicy` ⇒ 缺策略即 fail-closed，符合 ADR-0092 D1）；
  - `transport` = 空（无可答复交互通道 ⇒ 需审批调用 fail-closed）；
  - `audit_sink` = 子引擎作用域的记录器（父侧持有 shared_ptr ⇒ 事后可断言）；
  - `origin.parent_tool` ∈ `loop/meta_loop` / `loop/run` / `loop/execute_plan`；`origin.subengine_kind` = 对应子引擎种类。
- `register_react_support_tools_for_child`（`pdk_entry.cpp:236-330`）派生的子引擎路径**同批纳入**（V6 迁移清单）。

### D3 — 错误码单点映射（ADR-0023 v1.1 穿透）

- 新增**单一判定函数**（内部头，`src/core/types/tool_result.h` 内或邻近新内部头）：
  `ErrorCode map_denial_to_error_code(DenialReason)`，`DenialReason ∈ { not_registered, denied_by_tool_face,
  denied_by_approval, no_transport, no_policy, missing_metadata, cancelled }`。
- **映射表**（唯一真源，见 §4 真值表逐行）：
  | DenialReason | ErrorCode | wire `meta.error_code` |
  |---|---|---|
  | `not_registered` | `ToolNotRegistered` | `ToolNotRegistered` |
  | `denied_by_tool_face` / `denied_by_approval` / `no_transport` / `no_policy` / `missing_metadata` | `PermissionDenied` | `PermissionDenied` |
  | `cancelled` | `Cancelled`（既有枚举） | `Cancelled` |
- **单点化要求**：DSL 路径（`node_executor.cpp` 的三个拒绝分支）与 `ToolCallExecutor`
  （`tool_call_executor.h:383-388`）**都调用同一映射函数** ⇒ 同场景同码；两处各自判定的现状消除。
- **信封穿透**：DSL 路径不再抛裸 `runtime_error` 表达拒绝；改为产出 `ToolResult`（`ok=false` +
  `meta.error_code` = 上述 wire 码 + `meta.error_message`），经 `ensure_error_envelope`
  （`src/core/types/tool_result.h:469-491`）归一 ⇒ tool message / `tool.execution.end` / `tool.audit.completed`
  携带**同一** wire 码，**MUST NOT** 降级为 `Unknown`。
- **兼容**：现状 isolated 子引擎内 `fs/*` **未注册** ⇒ `ToolNotRegistered`
  （既有断言 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:711-724` 原文保留、只增不减）。

### D4 — 审计 sink（无 bus 不等于免审计）

- 审计记录**产出点** = 子引擎的工具调用判定层（`NodeExecutor::dispatch_to_tool` 的
  「拒绝 / 执行」两个出口），**不依赖** `ToolCoordinator`、**不依赖** bus。
- 记录字段（固定 5 项）：`caller_source`（`origin.parent_tool` + `subengine_kind`）、`tool`（实际工具名）、
  `policy_result`（`DenialReason` 或 `executed`）、`trace_id`、`tool_call_id`（缺项 ⇒ `unavailable`）。
- **写失败策略**：审计 sink 写失败 ⇒ **危险操作拒绝执行**（fail-closed）；执行类操作同样拒绝（不得「无审计也执行」）。
- **无 sink 策略**：契约缺 `audit_sink` ⇒ 子引擎**不创建**（构造即失败，固定错误码）⇒ 杜绝「静默丢弃」。
  ⚠ 与 ADR-0097 D3「无 bus 仍需审计」不冲突：bus 只是 sink 的一种适配器。
- 与既有 `tool.audit.*` 事件族**并存不替换**：宿主引擎路径的事件行为**不变**（本切片不改编排器）。

### D5 — 生成图权限不得自签

- `NodeExecutor::check_permissions`（`node_executor.cpp:113-127`）**不扩展**为授权判据：
  它只保留「`tool:` 前缀 + 工具是否注册」的**声明校验**；**授权判定只读**注册表元数据 + 父策略（ADR-0097 D2）。
- 生成图内工具调用走**同一条** `dispatch_to_tool` 路径 ⇒ 自签 `permissions` 不能放大能力。
- 失败形态统一到 D3 的映射函数（不再抛裸 `runtime_error`）。

### D6 — 兼容、ABI 判定与迁移（V6）

- **发布面零变更**（目标）：新契约类型与 audit sink 放**内部**头 ⇒ `PDK_*` 清单不动 ⇒
  `tests/test_sync_pdk_contract.sh` 无需改、`include/agenticdsl/**` 不动。
  ⚠ 若实施中**被迫**触碰发布头（如 `src/common/policy/execution_policy.h`，它在 `PDK_HEADER_DEPS` 内）
  ⇒ 立即落入 AC-E3-9 的 ABI 判定并**如实**记录 `breaking` / `compatible`（不粉饰）。
- **ABI 判定（V6-c）**：基线 ref = `1a60761e`（E3 立项 commit；实施前主线 tip）；方法 =
  `git diff <base> -- <发布面头清单>` + 独立仓本地重建（**不替代**判定）；
  报告路径 `.rddf/reviews/loop-subengine-policy-audit-abi.md`；结论显式写 `compatible` / `breaking`。
- **V6 迁移清单**（逐条「现状 → 目标 → 测试」）：
  | # | 创建 / 注册点 | 现状 | 目标 | 测试 |
  |---|---|---|---|---|
  | M1 | `run_meta_loop`（`pdk_entry.cpp:669-690`，child 创建 `:674`） | 白名单 + 默认 auto-approve + 无审计 | 注入契约（isolated / deny / sink / origin=loop/meta_loop） | 矩阵 + E2E |
  | M2 | `run_execute_plan`（`:481-492`，child 创建 `:485`） | 无白名单 + 默认 auto-approve | 注入契约（origin=loop/execute_plan）+ **清理默认 builtin** | 矩阵 + 负向 |
  | M3 | `loop/run`（`:1073-1163`，child 创建 `:1077`） | 无白名单 + 默认 auto-approve + react support 工具 | 注入契约（origin=loop/run）+ 清理默认 builtin | 矩阵 + 负向 |
  | M4 | `register_react_support_tools_for_child`（`:236-330`） | 只注册工具，无契约 | 派生 child 同批注入 | 矩阵（nested） |
  | M5 | `DSLEngine` 默认构造（`src/core/engine.cpp:109-113`） | 全局 auto-approve | **不动**（范围裁决）；仅子引擎经 seam 覆盖 | 静态守卫 + 回归 |
  | M6 | 默认 builtin（`src/common/tools/registry.cpp:19-72`） | 默认注册 `web_search`/`get_weather`/`calculate` | 子引擎侧显式清理（与 M1 口径一致） | 负向断言 |
  | M7 | 依赖全局 auto-approve 的既有测试 / 示例 | 依赖旧默认 | 迁移清单登记；test-only 夹具显式注入 auto-approve（**登记期限**） | `rg` 基线 + 清单 |
- **旧断言改写不删**：被改写的旧 SECTION 标题逐字保留（如
  `ToolNotRegistered: generated graph calls a host tool (fs/read)`）；
  `git diff --numstat -- examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` **只增不减**。

### D7 — 测试落点

| AC | 载体 |
|---|---|
| AC-E3-1 | 新增 `tests/test_subengine_policy_matrix.cpp`（**表驱动**，逐行读 §4 真值表，断言行 id） |
| AC-E3-2 | 同上（错误码行）+ `test_meta_loop_bridge.cpp` 兼容行（只增不减） |
| AC-E3-3 | 同上（审批面行）+ 嵌套 / 并行场景（确定性 barrier，**禁 sleep**） |
| AC-E3-4 | 新增 `tests/test_subengine_security_defaults.cpp`（运行时负向）+ 静态守卫（`uncensored` / `make_test_auto_callback(true)` 基线） |
| AC-E3-5 | `test_meta_loop_bridge.cpp`（`fs/*` / `shell/*` 负向 + `calculate` 白名单保持） |
| AC-E3-6 | 本设计 §3 D6 的 M1–M7 迁移清单 + 既有测试迁移批次清单（附录） |
| AC-E3-7 | `tests/test_subengine_security_defaults.cpp`（审计字段非空 + 语义正确 + sink 写失败拒绝） |
| AC-E3-8 | 静态守卫（`grep` 基线 + 子引擎路径无 auto-approve） |
| AC-E3-9 | `bash tests/test_sync_pdk_contract.sh` + 全量 ctest + `.rddf/reviews/loop-subengine-policy-audit-abi.md` + 独立仓（`PDK_SYNC_NO_GIT=1`） |
| AC-E3-10 | architect 回填登记（builder 只登记待办）+ objective §11 台账 + `[Reverse Indicator]` commit 段 |

### D8 — 构建与验证

- `cmake --build build-test` + `ctest --test-dir build-test -LE must_realllm` 全绿（新用例**无** `must_realllm` 标签）；
- `bash tests/test_sync_pdk_contract.sh`（发布面未变 ⇒ 期望不变）；
- 独立仓 `PDK_SYNC_NO_GIT=1 bash scripts/sync-pdk.sh`（**不** commit/push 独立仓）；
- **判别力实验**（负向对照，防「假绿」）：临时移除 seam 注入 ⇒ AC-E3-3 必 FAIL；
  临时把 `PermissionDenied` 折叠回 `ToolNotRegistered` ⇒ AC-E3-2 必 FAIL；
  临时让审计 sink 写失败放行 ⇒ AC-E3-7 必 FAIL（三次实验输出记入验收报告后**恢复实现**）。

## 4. 规范真值表（唯一一次定义；AC-E3-1 交付物）

> **列定义**：`工具面` / `审批面` / `元数据` / `transport` / `注册表` / `预期码` / `审批询问次数` / `审计记录次数` / `审计必填字段` / `读取位置`。
> **符号**：`allow` = 工具在子 registry 已注册且被工具面允许；`deny-face` = 已注册但工具面不允许；`∅` = 该轴不适用。
> **行 → 载体**：T1–T13 ⇒ `tests/test_subengine_policy_matrix.cpp`（表驱动，逐行断言行 id）；
> T14–T26 ⇒ `tests/test_subengine_security_defaults.cpp` + `test_meta_loop_bridge.cpp`（各自 SECTION 名见 §D7）。

| # | 工具面 | 审批面 | 元数据 | transport | 注册表 | 预期码 | 询问次数 | 审计次数 | 审计必填字段 | 读取位置 |
|---|---|---|---|---|---|---|---|---|---|---|
| T1 | isolated | 无父策略（deny） | 免审批 | ∅ | allow | ok | 0 | 1 | caller_source/tool/policy_result=executed/trace_id/tool_call_id | 子引擎审计 sink |
| T2 | isolated | 无父策略（deny） | 需审批 | replyable | allow | PermissionDenied | 1 | 1 | policy_result=no_transport | 子引擎审计 sink |
| T3 | isolated | 继承父策略（父拒绝） | 需审批 | replyable | allow | PermissionDenied | 1 | 1 | policy_result=denied_by_approval | 子引擎审计 sink |
| T4 | isolated | 继承父策略（父同意） | 需审批 | replyable | allow | ok | 1 | 1 | policy_result=executed | 子引擎审计 sink |
| T5 | isolated | 继承父策略 | 需审批 | **不可答复** | allow | PermissionDenied | 0 | 1 | policy_result=no_transport | 子引擎审计 sink |
| T6 | isolated | 无父策略 | **元数据缺失** | ∅ | allow | PermissionDenied | 0 | 1 | policy_result=missing_metadata | 子引擎审计 sink |
| T7 | isolated | ∅ | ∅ | ∅ | **未注册** | ToolNotRegistered | 0 | 1 | policy_result=not_registered | 子引擎审计 sink |
| T8 | isolated | ∅ | 需审批 | replyable | **deny-face**（已注册未允许） | PermissionDenied | 0 | 1 | policy_result=denied_by_tool_face | 子引擎审计 sink |
| T9 | **restricted**（声明即拒） | ∅ | ∅ | ∅ | ∅ | InvalidParams（固定码） | 0 | 1 | policy_result=tool_face_not_enabled | 子引擎审计 sink |
| T10 | **inherit**（声明即拒） | ∅ | ∅ | ∅ | ∅ | InvalidParams（固定码） | 0 | 1 | policy_result=tool_face_not_enabled | 子引擎审计 sink |
| T11 | restricted/inherit | ∅ | ∅ | ∅ | 未注册 | InvalidParams（**声明校验优先**于存在性） | 0 | 1 | policy_result=tool_face_not_enabled | 子引擎审计 sink |
| T12 | isolated | ∅ | 免审批 | ∅ | allow（`exposure=hidden`） | ok（**exposure 不改变审批判定**） | 0 | 1 | policy_result=executed | 子引擎审计 sink |
| T13 | isolated | ∅ | 需审批 | replyable | allow（`exposure=model_only`） | PermissionDenied（同 T3/T4 口径，不因 exposure 提前拒） | 1 | 1 | policy_result=denied_by_approval | 子引擎审计 sink |
| T14 | isolated | ∅ | ∅ | ∅ | 生成图自签 `permissions:["tool:fs/read"]` 但未授权 | PermissionDenied（自签**不放大**能力） | 0 | 1 | policy_result=denied_by_tool_face | 子引擎审计 sink |
| T15 | isolated | ∅ | 免审批 | ∅ | 生成图 permissions 指向已注册且允许的工具 | ok | 0 | 1 | policy_result=executed | 子引擎审计 sink |
| T16 | isolated（嵌套子引擎） | 继承父策略（父拒绝） | 需审批 | replyable | allow | PermissionDenied（**父拒绝 ⇒ 子拒绝**） | 1 | 1（子层） | caller_source 指向**子**引擎来源 | 子引擎审计 sink（子层） |
| T17 | isolated | ∅ | 需审批 | replyable | allow | ok | **1**（同一 `tool_call_id` 重复进入审批**只问一次**） | 1 | policy_result=executed | 子引擎审计 sink |
| T18 | isolated | ∅ | 需审批 | replyable | allow（并发 N 个不同 `tool_call_id`） | 各自判定 | N（各问一次，互不去重） | N（各 1 条） | 各自 tool_call_id 互不相同 | 子引擎审计 sink |
| T19 | isolated（深度 ≥ 2） | 继承父策略 | 需审批 | replyable | allow | 与顶层一致（策略**不随深度漂移**） | 1 | 1（逐层） | caller_source 逐层可辨 | 子引擎审计 sink |
| T20 | isolated | ∅ | ∅ | ∅ | allow（**无 bus**，有 audit sink） | ok | 0 | **1**（无 bus 仍审计） | 5 项齐备 | 子引擎审计 sink |
| T21 | isolated | ∅ | ∅ | ∅ | allow（**契约缺 audit sink**） | InvalidParams（固定码，构造即拒） | 0 | 0 | —（无可审计通道 ⇒ 不创建） | 引擎创建失败 |
| T22 | isolated | ∅ | 需审批 | replyable | allow（**sink 写失败**） | PermissionDenied（审计失败 ⇒ 拒绝执行） | 1 | 1（记录写失败事实） | policy_result=audit_write_failed | 子引擎审计 sink |
| T23 | isolated | ∅ | 免审批 | ∅ | allow（`trace_id` 不可得） | ok | 0 | 1 | trace_id=`unavailable`（**不得伪造**） | 子引擎审计 sink |
| T24 | isolated | ∅ | ∅ | ∅ | allow（审批等待中收到取消） | Cancelled（**不是** PermissionDenied） | 0 | 1 | policy_result=cancelled | 子引擎审计 sink |
| T25 | isolated（回滚配置：isolated + deny 审批） | 无父策略 | 免审批 | ∅ | allow | ok（与 T1 一致 ⇒ **无 auto-approve 残留**） | 0 | 1 | policy_result=executed | 子引擎审计 sink |
| T26 | isolated | 无父策略 | 需审批 | replyable | allow（**回滚后**仍不得出现自动批准） | PermissionDenied | 1 | 1 | policy_result=no_transport | 子引擎审计 sink |

（≥20 行：T1–T26 共 **26 行**；覆盖 工具面三态 × 审批面四态 × 元数据两态 × transport 两态 × 注册表三态
（allow / deny-face / 未注册）+ 声明校验优先序 + exposure 不参与审批 + 生成图自签负向 + 嵌套父拒绝传播 +
只问一次 / 并发互不去重 / 深度不漂移 + 无 bus 仍审计 / 缺 sink 构造即拒 / sink 写失败拒绝 / 字段缺失记
`unavailable` / 取消态 / 回滚无 auto-approve 残留。）

## 5. 风险与回滚

- **风险**：① seam 若做成「构造后覆盖」⇒ 子引擎在注入前存在 auto-approve 窗口（用例以注入后为准，
  且 3 处装配点**注入即用**，窗口内无请求）② 错误码单点化会改变既有断言的错误码 ⇒ 旧断言**改写不删** +
  兼容行显式化 ③ 审计字段新增可能触及既有事件 schema ⇒ 本切片**只加不改**（不改既有字段名），
  子引擎审计记录走独立 sink，宿主事件行为不变 ④ 工具面收紧可能影响真实任务可用性（宿主工具在子引擎不可用）
  ⇒ 这是 ADR-0097 明确的阶段性安全取舍 ⑤ `restricted`/`inherit` 若实现成静默回落 ⇒ 产生假安全 ⇒ T9/T10/T11 锁定
  ⑥ 若实施中被迫触碰发布头 ⇒ ABI breaking ⇒ 如实记录（AC-E3-9），**不粉饰为 compatible**。
- **回滚**：只能退到更严格的 `isolated` / fail-closed；**不**恢复 auto-approve / inherit / `uncensored`；
  回滚路径 = 显式 legacy 例外（登记期限）+ 契约默认 `isolated` + deny 审批。
- **不删旧断言**：`test_meta_loop_bridge.cpp` 改写时原文逐字保留；`git diff --numstat` 只增不减。

## 6. 附录 — 既有测试迁移批次清单（M7 / AC-E3-6）

> 判据：`grep -rn "make_test_auto_callback(true)" src/ pdk/ include/ examples/ tests/`。
> 生产路径基线 = 仅 `src/core/engine.cpp` 2 处（M5：本轮**不动**）；其余命中全部为 **test-only 夹具**。
> **登记期限**：ADR-0095 阶段 B（`enable_turn_loop` 默认翻转）启动前复核（预计 2027-01）；
> 到期处理：改为显式 `SubEngineContract` 注入 / 测试专用 `ApprovalHandler` fixture，或保留并重新登记期限。

| 批次 | 文件 | 用途 | 处理 |
|---|---|---|---|
| B1 | `tests/test_budget_agent_hooks.cpp` | ToolCoordinator 夹具审批回调 | test-only 保留；到期改显式 fixture |
| B1 | `tests/test_command_registry.cpp` | command 执行测试夹具 | 同上 |
| B1 | `tests/test_env_validation_hook.cpp` | hook 夹具 | 同上 |
| B1 | `tests/test_execution_policy.cpp` | 策略单测（真/假回调对照） | 保留（真回调即被测对象） |
| B1 | `tests/test_hook_source_revocation.cpp` | hook 夹具 | 同上 |
| B1 | `tests/test_hook_wiring_e2e.cpp` | hook 接线夹具 | 同上 |
| B1 | `tests/test_tool_cancel_semantics.cpp` | ToolCoordinator 取消夹具 | 同上 |
| B1 | `tests/test_tool_coordinator.cpp` | ToolCoordinator 单测夹具 | 同上 |
| B1 | `tests/test_tool_coordinator_hooks.cpp` | ToolCoordinator hook 夹具 | 同上 |
| B1 | `tests/test_tool_execution_events.cpp` | 事件测试夹具 | 同上 |
| B1 | `examples/pdk_chat_demo/tests/test_command_help.cpp` | registry 夹具 | 同上 |
| B1 | `examples/pdk_chat_demo/tests/test_loop_agent_cancellation.cpp` | loop_agent 取消夹具 | 同上 |
| B1 | `examples/pdk_chat_demo/tests/test_pdk_chat_unknown_command.cpp` | demo 夹具 | 同上 |
| B1 | `examples/pdk_chat_demo/tests/test_session_tree_commands.cpp` | session 树夹具 | 同上 |
| B2 | `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` | 依赖旧默认 auto-approve 的子引擎 E2E | 本轮已注入契约；旧断言保留（只增不减） |
| B2 | `examples/pdk_chat_demo/tests/test_loop_agent_*`（autonomous/fork_join/plan_execute） | loop_agent 子引擎 E2E | 本轮子引擎契约 + 内部编排工具 ReadOnly 迁移；回归通过 |

静态守卫基线（由 `tests/test_subengine_security_defaults.cpp` 钉住）：
- `grep -rn "uncensored" src/ pdk/ include/` ⇒ **0**；
- `grep -rn "make_test_auto_callback(true)" src/ pdk/ include/` ⇒ **2**（均在 `src/core/engine.cpp` 全局默认，M5 不动）；
- 上述 `src/ pdk/ include/` 命中不得新增。
