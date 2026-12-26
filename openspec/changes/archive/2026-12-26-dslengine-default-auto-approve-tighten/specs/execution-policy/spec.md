## MODIFIED Requirements

### Requirement: execution-policy-engine-integration

DSLEngine MUST 持有 `IExecutionPolicy` 成员, 构造函数默认 `AgentPolicy`, Tool 调用前 MUST 查 policy + 调用 ApprovalHandler。

**默认审批通道 MUST 为空**: 构造器与 `set_execution_policy(PolicyMode)` 两处 MUST NOT 装配测试夹具 `make_test_auto_callback(true)` ⇒ 非测试路径下需审批调用 MUST fail-closed（无通道 ⇒ 拒绝）。宿主路径的拒绝 MUST 抛 typed `ToolCallDeniedError`（`src/modules/executor/node_executor.h:58`）⇒ 引擎层 `ExecutionResult.error_code` MUST 为 `PermissionDenied`。

#### Scenario: DSLEngine 构造默认 AgentPolicy

- **WHEN** `DSLEngine::from_markdown(...)` 无参数构造
- **THEN** `engine.policy()` MUST 返回 `AgentPolicy` 实例
- **AND** 默认审批 callback MUST 为空（构造器与 `set_execution_policy` 两处 MUST NOT 装配 `make_test_auto_callback(true)`）
- **AND** 此时调用需审批工具 MUST 被拒（`invoked == 0`、归因 `no_transport`、`ExecutionResult.error_code == PermissionDenied`）
- **AND** ReadOnly 且不需 `force_approval_always` 的工具 MUST 仍放行（默认收紧 MUST NOT 误伤既有放行面）

#### Scenario: NodeExecutor Tool 调用前查 policy

- **WHEN** NodeExecutor 准备调用 `tool::call(name, args)`
- **AND** `engine.policy().requires_approval(meta, ctx)` 返回 true
- **THEN** MUST 调用 `ApprovalHandler.process_request(meta, ctx, preview)`
- **AND** 拒绝时 MUST 抛 `ToolCallDeniedError`（typed 错误信封；`ExecutionSession` 以 `dynamic_cast<const ToolCallDeniedError*>` 捕获）
- **AND** 引擎层 `ExecutionResult.error_code` MUST 为 `PermissionDenied`（`map_denial_to_error_code`）
- **AND** MUST NOT 再抛裸 `std::runtime_error`（既有主 spec 写的 `ToolApprovalDenied` / `ToolApprovalTimeout` 在代码中不存在，本条予以更正）

### Requirement: execution-policy-sync-callback-approval

审批机制 MUST 采用 **sync callback 接口** (不可用 EventBus async), 且 MUST 返回**结构化审批结果**而非裸 bool:

```cpp
enum class ApprovalOutcome {
  approved,            // 放行
  denied_by_policy,    // 策略判定拒绝
  no_transport,        // 无可答复 transport（callback 缺失）
  denied_by_approval,  // callback 明确拒绝 / 超时 / 不可答复
};

using ApprovalCallback = std::function<bool(const ApprovalRequest&, int timeout_ms)>;
```

`ApprovalHandler::process_request` MUST 返回 `ApprovalOutcome`; 归因 MUST 由该 outcome 单点提供（`approved ⇒ 放行`、`denied_by_policy ⇒ DenialReason::denied_by_policy`、`no_transport ⇒ DenialReason::no_transport`、`denied_by_approval ⇒ DenialReason::denied_by_approval`）; 执行器 MUST 只消费 outcome, MUST NOT 自行重算 policy（避免出现 ADR-0092 D6 禁止的第三处审批判据）。

#### Scenario: ApprovalHandler 调用 callback

- **WHEN** `ApprovalHandler::process_request(meta, ctx, preview)`
- **AND** policy.requires_approval(meta, ctx) == true
- **THEN** MUST 构造 `ApprovalRequest{tool_name=meta.name, meta, ctx, preview, request_id=uuid}`
- **AND** MUST 调用 `cb(req, 5000)` (5min timeout)
- **AND** MUST 返回 `ApprovalOutcome::approved` 当 cb 返回 true
- **AND** MUST 返回 `ApprovalOutcome::denied_by_approval` 当 cb 返回 false

#### Scenario: callback 超时返回拒绝

- **WHEN** callback 阻塞 > timeout_ms
- **THEN** MUST 返回 `ApprovalOutcome::denied_by_approval` (拒绝, defense-in-depth)
- **AND** MUST 记录 `WARN: approval timeout, tool=meta.name, request_id=...`

#### Scenario: callback 实现可插拔

- **WHEN** `make_tui_stdin_callback()` (阻塞 stdin 读 /apply 命令)
- **WHEN** `make_event_bus_callback(bus)` (内部用 IInteractionBus 桥接 TUI, 复用 ADR-0004 §request_confirmation 模式)
- **WHEN** `make_test_auto_callback(true)` (测试立即返回)
- **THEN** 三种 callback MUST 满足 `ApprovalCallback` 签名, 可互换
- **AND** `make_test_auto_callback` MUST NOT 被装配为任何非测试路径的默认审批通道（仅 `tests/**` 与 `examples/*/tests/**` 可见）

### Requirement: iapproval-handler-interface

`include/agenticdsl/policy/iapproval_handler.h` MUST 定义 `class IApprovalHandler` 抽象接口，至少 1 个纯虚函数 `process_request(ToolMetadata, ToolCallContext, ToolPreview)`，其返回值 MUST 为结构化 `ApprovalOutcome`（不再是 `bool`）。

#### Scenario: 接口定义
- **WHEN** 编译 `include/agenticdsl/policy/iapproval_handler.h`
- **THEN** `class IApprovalHandler` 存在
- **AND** 至少 1 个纯虚函数 `process_request` 签名
- **AND** `process_request` 返回类型 MUST 为 `ApprovalOutcome`（四值：`approved` / `denied_by_policy` / `no_transport` / `denied_by_approval`）
- **AND** 虚析构 `virtual ~IApprovalHandler() = default;` 存在

#### Scenario: 值类型复用
- **WHEN** `IApprovalHandler::process_request` 签名
- **THEN** 参数使用 `ToolMetadata` + `ToolCallContext` (来自 `iexecution_policy.h`)
- **AND** preview 以 `const ToolPreview&` 传入（避免 string copy）
- **AND** 既有 bool 实现 MUST 由适配器映射为保守 outcome（`true ⇒ approved`；`false ⇒ denied_by_approval`）⇒ 过渡期只有一个权威 outcome 来源

### Requirement: approval-handler-implements-iapproval-handler

`ApprovalHandler` (具体类 in `src/common/policy/approval_handler.h`) MUST 实现 `IApprovalHandler` 接口。`process_request` MUST 添加 `override` 标记，且返回类型 MUST 由 `bool` 改为 `ApprovalOutcome`；既有 4 个公开方法（构造 / `process_request` / `set_callback` / 默认 timeout）中其余 3 个签名 MUST 不变。

#### Scenario: 继承关系
- **WHEN** 检查 `class ApprovalHandler` 定义
- **THEN** 继承 `: public IApprovalHandler`
- **AND** `process_request` 方法有 `override` 标记
- **AND** 现有 4 个公开方法 (构造 / process_request / set_callback / 默认 timeout) 数量不变（其中 `process_request` 的返回类型由 `bool` 改为 `ApprovalOutcome`）

#### Scenario: 行为保持
- **WHEN** 运行既有 4 个相关测试 (`test_tool_coordinator` + `test_layer_profile` + `test_executor_with_mock_provider` + `test_pdk_macros`)
- **THEN** 100% PASS
- **AND** 同一 callback 下放行面与变更前一致（bool 实现经适配器映射：`true ⇒ approved`；`false ⇒ denied_by_approval`）
- **AND** 变更仅体现为归因可区分（`no_transport` 与 `denied_by_approval` 不再混同）与错误信封类型化（`ToolCallDeniedError` ⇒ `PermissionDenied`）

---

## ADDED Requirements

### Requirement: execution-policy-default-approval-surface

全局默认审批面 MUST fail-closed：未显式注入审批通道时，需审批调用 MUST 被拒。宿主直接 handler 路径的唯一显式 transport 注入 API MUST 为 `DSLEngine::set_approval_callback(ApprovalCallback)`；MUST NOT 存在第二入口（环境变量 / 配置文件 / CLI flag / 全局豁免名单 / per-tool 白名单 / `auto_approve` / `uncensored` 形态开关）。`PolicyMode::Yolo` MUST NOT 被当作审批 opt-in（保留 `force_approval_always` floor）。

#### Scenario: 默认无审批通道时需审批调用被拒

- **WHEN** 新建 `DSLEngine` 且未显式注入审批 callback，调用 `requires_approval_in_agent=true` 或 `force_approval_always=true` 的工具
- **THEN** MUST 被拒：`invoked == 0`、`meta.error_code == PermissionDenied`、归因 `DenialReason::no_transport`
- **AND** `set_execution_policy(PolicyMode::Agent)` 之后同样成立（两条默认路径 MUST 都测）
- **AND** ReadOnly 且不需强制审批的工具 MUST 仍放行（未误伤）

#### Scenario: 唯一显式 opt-in 生效

- **WHEN** 注入 allow-all callback（`set_approval_callback`）
- **THEN** 需审批工具 MUST 执行成功
- **WHEN** 注入 deny callback
- **THEN** MUST 被拒且归因 `denied_by_approval`、`invoked == 0`
- **WHEN** 注入空 callback
- **THEN** MUST 重置为「无通道」（等价于未注入）
- **AND** `set_execution_policy` 在已有显式 callback 时 MUST 保持该 callback（不覆盖）
- **AND** 契约绑定的引擎上调用宿主 setter / `set_execution_policy` MUST 失败且不改状态（有在途 `run()` 时同样失败且不改状态）

#### Scenario: 无逃生口静态守卫

- **WHEN** 扫描源代码 / env / 配置解析面（`src/`、`pdk/`、`include/`、`scripts/`、`tools/` 的解析面；**排除**文档与守卫脚本自身，避免自匹配死判据）
- **THEN** 非测试面 `make_test_auto_callback` **调用点计数** MUST 为 0（定义处 `src/common/policy/approval_callbacks.*` 不计调用）
- **AND** `src/core/engine.cpp` 的 `make_test_auto_callback` 命中 MUST 为 0
- **AND** `AUTO_APPROVE` 形态命中 MUST 为 0
- **AND** `auto_approve` / `uncensored` 形态开关命中 MUST 为 0（基线 0）

### Requirement: execution-policy-default-approval-migration-and-rollback

默认收紧 MUST 分四段实施（① 加显式 opt-in API（行为不变）→ ② 迁移受影响调用点为显式注入 → ③ 切默认 → ④ 全量回归 + examples + 真 LLM 面登记），每段独立 commit 且全量绿。MUST 产出可机判迁移清单。第 ② 段仍保留隐式 auto-approve 默认 ⇒ **不是合法部署回滚点**。回滚 MUST 只能退到同等或更严格，MUST NOT 存在任何配置/开关能重新开启全局自动批准。

#### Scenario: 四段分期

- **WHEN** 实施默认收紧
- **THEN** MUST 依次经历 ① 加 opt-in API（行为不变）② 迁移调用点显式注入 ③ 切默认（默认 callback 置空 + 结构化 outcome 归因 / typed 信封）④ 全量回归 + examples + 真 LLM 面登记
- **AND** 每段 MUST 独立 commit 且全量绿

#### Scenario: 迁移清单可机判

- **WHEN** 审查 change 内迁移清单
- **THEN** MUST 覆盖四类构造点：`from_markdown` / `from_file` / 默认构造 / vector 构造
- **AND** 每个条目 MUST 含「文件 + 稳定符号或测试名 + 处置 + 登记日期 + 运行时证据」（行号仅作生成信息）
- **AND** 清单 MUST 区分三类：受影响调用点 / 显式注入点（不在影响面）/ 不受影响但须登记
- **AND** ctest 判据 MUST 比较**排序后的测试名集合** + exit code（禁止用新增测试数掩盖删除旧测试）；总数 MUST ≥ 411、有效 PASS MUST ≥ 397
- **AND** `bash tests/test_sync_pdk_contract.sh` MUST 4/4；发布面头清单 MUST 不变

#### Scenario: 回滚只能更严

- **WHEN** 收紧后出现问题需要回滚
- **THEN** MUST NOT 存在任何配置 / 开关 / 环境变量能重新开启全局自动批准
- **AND** 允许的回滚仅限「保持空默认 callback 不变，仅回滚结构化 outcome / typed 信封实现」或「禁用 opt-in」这类同等或更严格的退路
- **AND** MUST 实际执行一次允许的回滚（或禁用 opt-in）并重跑默认负向测试，证明回滚制品没有恢复隐式自动批准；无演练 MUST NOT 声称已具备回滚路径
