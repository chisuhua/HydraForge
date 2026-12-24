# loop-subengine-policy-audit Specification

## Purpose
子引擎（`loop/meta_loop` / `loop/run` / `loop/execute_plan`）的安全契约（ADR-0097 V1–V6）：工具面与审批面两轴独立、工具面默认 `isolated`、审批面 fail-closed（无策略/无元数据/无可答复 transport 一律拒绝）、生成图 `permissions` 不得自签放大能力、无 bus 仍需可断言审计；错误码按有效注册表存在性单点裁决（未注册 `ToolNotRegistered`、已注册但被拒 `PermissionDenied`）。

## Requirements

### Requirement: 工具面与审批面 MUST 是两条独立轴

工具面三态（isolated/restricted/inherit）与审批面（继承父策略/无策略/无可答复 transport）MUST NOT 合并为单一三态；`exposure` 只负责可见性、不承担审批判据

#### Scenario: 同一子引擎调用在两轴组合下的判定

- **WHEN** 子引擎内的工具调用被判定
- **THEN** 工具面与审批面各自给出结论，MUST NOT 由其中一轴代替另一轴

### Requirement: 工具面默认 MUST 为 `isolated`

`restricted` 与 `inherit` 本轮存在但一律确定性拒绝（固定错误码 + 可读原因），MUST NOT 静默回落 `isolated`

#### Scenario: 子引擎契约显式声明 restricted 或 inherit

- **WHEN** 子引擎被创建且声明非 isolated 工具面
- **THEN** 以固定错误码拒绝，MUST NOT 静默降级为 isolated

### Requirement: 审批判定 MUST 只由策略与注册元数据与 transport 可答复性决定

判定入口唯一为 `IExecutionPolicy::requires_approval` 加注册表 `ToolMetadata.approval`；`exposure` MUST NOT 参与审批

#### Scenario: 无策略或无注册元数据或无可答复 transport

- **WHEN** 子引擎内发生需审批的工具调用
- **THEN** 一律 fail-closed 拒绝，MUST NOT 因默认值看起来可执行而放行

### Requirement: 子引擎路径 MUST NOT 继承 `make_test_auto_callback(true)`

子引擎审批面 MUST 经显式注入的契约获得；全局 `DSLEngine` 默认 auto-approve 保持不变，仅子引擎路径改

#### Scenario: 子引擎内触发需审批调用

- **WHEN** 无可答复 transport
- **THEN** 调用被拒绝且审计记录 policy_result 为拒绝，MUST NOT 存在自动批准回调生效

### Requirement: 生成图自声明 `permissions` MUST NOT 放大能力

授权 MUST 只读注册表元数据与父策略，`permissions` 仅作声明与兼容检查

#### Scenario: 生成图声明 `permissions: ["tool:fs/read"]` 而注册表或策略未授权

- **WHEN** 生成图内的工具调用
- **THEN** 仍被拒绝，MUST NOT 因图内自声明而放行

### Requirement: 错误码 MUST 按有效注册表存在性裁决

未在有效注册表 MUST 返回 `ToolNotRegistered`，已注册但被工具面或审批面或策略拒绝 MUST 返回 `PermissionDenied`，二者 MUST 携带 ADR-0023 canonical `meta.error_code`

#### Scenario: 子引擎调用宿主 `fs/read`（本轮不转发，子 registry 未注册）

- **WHEN** 该调用被拒
- **THEN** 返回 `ToolNotRegistered` 且 wire code 与结果码一致，MUST NOT 降级为 `Unknown`

### Requirement: 无 bus 不等于免审计

子引擎的危险或被拒调用 MUST 产出含 caller/source、tool、policy_result、trace_id、tool_call_id 的审计记录；审计写失败时危险操作 fail-closed

#### Scenario: 子引擎无 `IInteractionBus` 但配置了审计 sink

- **WHEN** 触发危险调用
- **THEN** 仍产出字段齐备的审计记录，sink 写失败则拒绝执行

### Requirement: 回滚 MUST 只能退到更严格的 `isolated` 与 fail-closed

MUST NOT 恢复 auto-approve、inherit 或 `uncensored`；MUST NOT 引入 `uncensored` 逃生口

#### Scenario: 回滚到上一版本配置

- **WHEN** 子引擎路径被回滚
- **THEN** 工具面仍为 `isolated`、审批面仍 fail-closed，且无自动批准回调
