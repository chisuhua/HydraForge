# execution-policy Specification

## Purpose
ADR-0031 Sprint 13 C3 P1-P2 IExecutionPolicy 5-method 接口重写(替换原 8 方法 stub):`requires_approval` / `should_execute` / `can_skip` / `get_layer` / `request_approval` (sync callback,transport 可插拔);3 个默认实现(PlanPolicy/AgentPolicy/YoloPolicy) + `PolicyFactory` + 审批机制 via IInteractionBus 桥接用户响应;P3-P4 ToolCoordinator 延期至 C4。

## Requirements

### Requirement: execution-policy-interface-5-method

`IExecutionPolicy` MUST 包含**恰好 5 个纯虚函数** (Oracle 推荐版, 替换现有 8 方法 stub):

```cpp
class IExecutionPolicy {
 public:
  virtual ~IExecutionPolicy() = default;
  virtual bool requires_approval(const ToolMetadata&, const ToolCallContext&) const = 0;
  virtual bool should_execute(const ToolMetadata&, const ToolCallContext&) const = 0;
  virtual bool can_skip(const ToolMetadata&, const ToolCallContext&) const = 0;
  virtual LayerProfile get_layer(const ToolMetadata&) const = 0;
  virtual bool request_approval(const ToolMetadata&, const ToolCallContext&,
                                const ToolPreview&,
                                ApprovalCallback) const = 0;
};
```

#### Scenario: 头文件含 5 纯虚函数

- **WHEN** `grep "= 0" include/agenticdsl/policy/iexecution_policy.h`
- **THEN** MUST 返回 5 (仅 5 个纯虚函数)
- **AND** MUST NOT 含原 stub 的 8 方法 (`should_auto_execute` / `should_show_plan` / `should_show_result_summary` / `should_auto_decide_retry` / `should_show_reflection` / `fleet_max_concurrency`)

#### Scenario: 接口纯虚签名一致

- **WHEN** 任何 IExecutionPolicy 子类
- **THEN** MUST 实现全部 5 方法 (override 关键字)
- **AND** 缺失任一方法 MUST 导致编译错误 (因纯虚)

### Requirement: execution-policy-three-defaults

`PlanPolicy` / `AgentPolicy` / `YoloPolicy` 3 个默认 Policy 实现 MUST 可用, factory.create() MUST 接受 `PolicyMode` 枚举并返回对应实例。

#### Scenario: Policy 工厂创建三种 mode

- **WHEN** `policy_factory::create(PolicyMode::Plan)`
- **THEN** MUST 返回 `PlanPolicy` 实例 (类型断言: `dynamic_cast<PlanPolicy*>(...) != nullptr`)
- **WHEN** `policy_factory::create(PolicyMode::Agent)`
- **THEN** MUST 返回 `AgentPolicy` 实例
- **WHEN** `policy_factory::create(PolicyMode::Yolo)`
- **THEN** MUST 返回 `YoloPolicy` 实例

#### Scenario: AgentPolicy 是默认

- **WHEN** `policy_factory::create()` 无参数调用 (或 PolicyMode 默认值)
- **THEN** MUST 返回 `AgentPolicy` (Oracle 决议: Agent 是默认 mode)

### Requirement: execution-policy-agent-default-behavior

`AgentPolicy` MUST 遵循"读操作自动, 写操作需审批"原则 (ADR-0004 §"为什么 Ask 是默认而非 Deny?"):

#### Scenario: AgentPolicy 读操作自动执行

- **WHEN** `meta.category == ReadOnly` (如 file::read_file)
- **THEN** `requires_approval(meta, ctx)` MUST 返回 false
- **AND** `should_execute(meta, ctx)` MUST 返回 true
- **AND** `can_skip(meta, ctx)` MUST 返回 true

#### Scenario: AgentPolicy 写操作需审批

- **WHEN** `meta.category == Write` 且 `meta.approval_policy == "always"`
- **THEN** `requires_approval(meta, ctx)` MUST 返回 true
- **AND** `get_layer(meta)` MUST 返回 `LayerProfile::Bash`
- **AND** `request_approval(...)` MUST 同步阻塞 5min 等待用户响应

### Requirement: execution-policy-plan-mode-no-execute

`PlanPolicy` MUST 仅生成计划, 不实际执行:

#### Scenario: PlanPolicy 写操作需审批且不执行

- **WHEN** `meta.category == Write`
- **THEN** `should_execute(meta, ctx)` MUST 返回 false (Plan 模式不执行, 仅展示)
- **AND** `requires_approval(meta, ctx)` MUST 返回 true (强制审批)
- **AND** `get_layer(meta)` MUST 返回 `LayerProfile::Workflow`

### Requirement: execution-policy-yolo-defense-in-depth

`YoloPolicy` MUST 保留 approval_policy=="always" 工具的强制审批 (defense-in-depth), 但跳过其他审批:

#### Scenario: YoloPolicy 跳过 approval_policy=="conditional" 审批

- **WHEN** `meta.approval_policy == "conditional"`
- **THEN** `requires_approval(meta, ctx)` MUST 返回 false (Yolo 跳过条件审批)
- **AND** `should_execute(meta, ctx)` MUST 返回 true
- **AND** `can_skip(meta, ctx)` MUST 返回 true

#### Scenario: YoloPolicy 保留 approval_policy=="always" 审批

- **WHEN** `meta.approval_policy == "always"` (如 fs::rm_rf 等破坏性操作)
- **THEN** `requires_approval(meta, ctx)` MUST 返回 true (defense-in-depth floor, Yolo 也不跳过)
- **AND** `request_approval(...)` MUST 仍弹确认 (不可绕过)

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

### Requirement: execution-policy-mode-switch-yolo-confirmation

`ModeSwitchDialog` MUST 强制 YOLO 切换用户确认 (Oracle 决议: defense-in-depth, 防误操作):

#### Scenario: Plan↔Agent 切换可静默

- **WHEN** `set_execution_policy(Agent)` 当前为 Plan
- **THEN** MUST 静默切换 (无对话框)
- **WHEN** `set_execution_policy(Plan)` 当前为 Agent
- **THEN** MUST 静默切换 (无对话框)

#### Scenario: Agent→Yolo 切换需确认

- **WHEN** `set_execution_policy(Yolo)` 当前为 Agent
- **THEN** MUST 调用 `confirm_yolo_switch("Agent")` 弹出 "Switch to YOLO mode? All non-essential approvals will be skipped. [y/N]"
- **AND** 用户输入 "y" → 切换; 输入 "n" 或 timeout → 拒绝

#### Scenario: Yolo→任何 mode 切换可静默

- **WHEN** `set_execution_policy(Agent)` 当前为 Yolo
- **THEN** MUST 静默切换 (回退到安全 mode 不需确认)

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

### Requirement: execution-policy-mode-config-non-virtual

per-mode 常量 (`show_plan` / `show_result_summary` / `auto_decide_retry` / `show_reflection` / `fleet_max_concurrency` / `mode_name`) MUST 移出虚接口, 改为 `ModeConfig` 值结构体 (Oracle 决议):

#### Scenario: ModeConfig 是值结构体

- **WHEN** `include/agenticdsl/policy/mode_config.h`
- **THEN** MUST 定义 `struct ModeConfig { bool show_plan; bool show_result_summary; bool auto_decide_retry; bool show_reflection; int fleet_max_concurrency; std::string mode_name; }`
- **AND** MUST 提供 `PlanModeConfig` / `AgentModeConfig` / `YoloModeConfig` 三个 `static constexpr ModeConfig` 常量

#### Scenario: stub 现有 8 方法被删除

- **WHEN** C3 实施完成
- **THEN** `grep "should_auto_execute\|should_show_plan\|should_show_result_summary\|should_auto_decide_retry\|should_show_reflection\|fleet_max_concurrency" include/agenticdsl/policy/iexecution_policy.h`
- **THEN** MUST 返回 0 命中 (全部删除)

### Requirement: execution-policy-adr-revision

ADR-0031 (`docs/adr/adr-0031-execution-policy.md`) MUST 同步修订以匹配新接口:

#### Scenario: §决策 1 重写为 5 虚函数

- **WHEN** C3 实施完成
- **THEN** ADR §决策 1 MUST 含 5 虚函数 (`requires_approval` / `should_execute` / `can_skip` / `get_layer` / `request_approval`)
- **AND** MUST NOT 含原 8 方法描述

#### Scenario: §附录"议题5最小集成" 标记 SUPERSEDED

- **WHEN** C3 实施完成
- **THEN** ADR §附录 MUST 含 "议题5最小集成: SUPERSEDED by C3 (Sprint 13), 新接口见 C3 proposal.md"

### Requirement: execution-policy-test-coverage

ctest MUST 含 ≥ 11 新测试 (覆盖 3 Policy × 5 方法 + callback + dialog):

#### Scenario: 新测试 ≥ 11 个

- **WHEN** `ctest -R "test_(execution_policy|mode_switch|approval)" --output-on-failure`
- **THEN** MUST ≥ 11 pass
- **AND** MUST 覆盖:
  - PlanPolicy 写操作 requires_approval=true, should_execute=false
  - AgentPolicy 读操作自动, 写操作需审批
  - YoloPolicy approval_policy=="always" 仍强制审批
  - policy_factory 默认 Agent
  - ApprovalHandler sync callback 调用 + 超时拒绝
  - 3 种 callback 实现 (stdin / event_bus / test_auto) 可互换
  - ModeSwitchDialog Yolo 切换确认 + Plan↔Agent 静默
  - engine integration: 默认 AgentPolicy, Tool 调用前查 policy

#### Scenario: 回归测试零退化

- **WHEN** `ctest --output-on-failure` 全量
- **THEN** MUST ≥ 47/47 + 11 新 = 58/58 PASS
- **AND** `cmake --preset tsan && ctest` MUST 0 race
- **AND** `cmake --preset asan && ctest` MUST 0 leak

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

### Requirement: node-executor-approval-abstraction

`src/modules/executor/node_executor.h` MUST NOT include `common/policy/approval_handler.h`。所有 ApprovalHandler 引用 MUST 通过 `IApprovalHandler*` 抽象类型持有。

#### Scenario: 头文件无具体类 include
- **WHEN** 编译 `src/modules/executor/node_executor.h`
- **THEN** `grep -n 'approval_handler.h' src/modules/executor/node_executor.h` 输出 0 行
- **AND** `grep -n 'iapproval_handler.h' src/modules/executor/node_executor.h` 输出 ≥1 行
- **AND** 成员 `approval_handler_` 类型为 `IApprovalHandler*`

#### Scenario: set_approval_handler 签名更新
- **WHEN** 检查 `NodeExecutor::set_approval_handler` 签名
- **THEN** 参数类型为 `IApprovalHandler*`
- **AND** 实现中 `approval_handler_` 持有 `IApprovalHandler*`
- **AND** 调用方 5 处 (engine.cpp + 4 测试) 全部更新

#### Scenario: DSLEngine 集成保持
- **WHEN** `src/core/engine.cpp` 调用 `node_executor_->set_approval_handler(...)`
- **THEN** 传 `approval_handler_.get()` (自动 upcast `ApprovalHandler*` → `IApprovalHandler*`)
- **AND** DSLEngine 仍持有 `unique_ptr<ApprovalHandler>` (具体类不变)

### Requirement: test-call-sites-migrated

所有 `set_approval_handler(...)` 调用方 MUST 更新签名。零调用方 MUST 继续传 `ApprovalHandler*` 直接参数。

#### Scenario: 调用方零残留
- **WHEN** 运行 `grep -rn 'set_approval_handler(' src/ tests/`
- **THEN** 所有调用方传 `IApprovalHandler*` (编译时强制)
- **AND** 编译 0 错误 (c++20 strict)

#### Scenario: 行为完全保持
- **WHEN** 运行 48 个 ctest
- **THEN** 100% PASS
- **AND** 重点测试 `test_tool_coordinator` 18 assertions / `test_executor_with_mock_provider` 20 assertions / `test_layer_profile` X assertions 全 PASS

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
