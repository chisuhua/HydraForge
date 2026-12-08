# Spec — `--yolo` / `host_callback_` 的真 turn-loop e2e

## ADDED Requirements

### Requirement: demo 的审批接线 MUST 可复用且被生产与测试共用

demo 的 `kModelOnly` 审批门与 `host_callback_` 审批回调 MUST 由
`console_approval.h` 的 `make_demo_approval_gate` / `make_demo_host_callback` 构造，
`main.cpp` 与 e2e 测试 MUST 调用同一对函数（MUST NOT 各写一份复制品）。
抽取 MUST NOT 改变审批语义。

#### Scenario: 生产与测试共用同一接线

- GIVEN 抽取后的 `make_demo_approval_gate` / `make_demo_host_callback`
- WHEN `main.cpp` 装配审批门与 e2e 测试装配 `CoordinatorBackend`
- THEN 两者 MUST 引用同一对函数
- AND `--yolo` 语义 MUST 与抽取前逐字一致（`yolo && !force_approval_always` 才直接放行）

### Requirement: 安全底线 MUST NOT 被 `--yolo` 绕过

`force_approval_always == true` 的工具 MUST 在 `--yolo` 关与开两种状态下都进入询问；
transport 拿不到答复时 MUST 拒绝。该工具的 handler MUST NOT 被执行。

#### Scenario: 底线工具在 `--yolo` 开时仍被拒

- GIVEN 一个 `force_approval_always = true` 的工具，`exposure = kDirect`
- AND 注入的 transport 恒返回 `nullopt`（headless）
- WHEN 在真 turn loop 中以 `--yolo` **开**运行一次原生工具调用
- THEN 工具结果 MUST 为 `ok == false` 且 `error_code == PermissionDenied`
- AND transport MUST 被询问恰好 1 次
- AND 该工具 handler MUST NOT 被执行

#### Scenario: 底线工具在 `--yolo` 关时被拒

- GIVEN 同上工具
- WHEN 以 `--yolo` **关**运行
- THEN 结果 MUST 为拒绝
- AND transport MUST 被询问恰好 1 次

### Requirement: `--yolo` MUST 只对无底线工具省掉询问

`requires_approval_in_agent == true` 且 `force_approval_always == false` 的工具：
`--yolo` 关 ⇒ MUST 询问并（拿不到答复时）拒绝；`--yolo` 开 ⇒ MUST NOT 询问且 MUST 放行并真执行。

#### Scenario: 无底线工具在 `--yolo` 开时放行且不问

- GIVEN 一个 `requires_approval_in_agent = true`、`force_approval_always = false` 的工具
- WHEN 以 `--yolo` **开**运行
- THEN transport MUST 被询问 0 次
- AND 工具结果 MUST 为成功
- AND 该工具 handler MUST 被调用 1 次

#### Scenario: 无底线工具在 `--yolo` 关时被拒

- GIVEN 同上工具
- WHEN 以 `--yolo` **关**运行
- THEN transport MUST 被询问 1 次
- AND 工具结果 MUST 为拒绝
- AND handler MUST NOT 被执行

### Requirement: 免审批工具 MUST 从不进入询问

`requires_approval_in_agent == false` 且 `force_approval_always == false` 的 ReadOnly 工具
MUST 在任意 `--yolo` 状态下被直接放行，且 MUST NOT 触发询问。

#### Scenario: 只读工具不问即执行

- GIVEN 一个 ReadOnly 工具（两审批标志皆 false）
- WHEN 在真 turn loop 中调用
- THEN transport MUST 被询问 0 次
- AND 工具结果 MUST 为成功
- AND handler MUST 被调用 1 次

### Requirement: e2e MUST 覆盖真 turn loop 的 `host_callback_` 分支

证据用例 MUST 经 `AgentHarness` 的 turn 循环、以原生工具调用协议执行工具，
并 MUST 使非 `kModelOnly` 工具的审批经过 `CoordinatorBackend` 的 `host_callback_` 分支
（MUST NOT 依赖 legacy `loop/run` 的 child engine）。

#### Scenario: 非 `kModelOnly` 工具走宿主回调

- GIVEN 测试工具的 `exposure` 为默认 `kDirect`
- AND `CoordinatorBackend` 注入了非空的 `host_callback`
- WHEN harness 执行该工具
- THEN 审批 MUST 由 `host_callback` 决定（而非 `gate_`）
- AND 结果 MUST 与 `host_callback` 的判定一致
