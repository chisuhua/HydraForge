# Proposal — 工具注解（Pi #43 / ADR-0091 §6.1）

## Why

审批与审计今天只能看 `ToolCategory` / `ApprovalPolicy` / `min_layer` 这类**粗粒度**字段：

- 「这个工具会写盘吗？」「它具备破坏性吗？」「重试安全吗？」「它会打网络吗？」**无法回答**；
- 审批门只能给工具绑定**静态**的 approval 策略，无法表达「只读的自动放行、破坏性的收紧」；
- 审计日志无法回答「本次会话发生过几次破坏性调用」。

Pi 的 `#43`（readOnly / destructive / idempotent / openWorld）就是为这四个问题提供结构化信号。
ADR-0091 §6.1 已裁决「并入本项」。

## What Changes

1. **`ToolMetadata` 末尾追加 4 个布尔注解**（默认 false ⇒ 全仓 115 处聚合初始化零改动）：
   `read_only` / `destructive` / `idempotent` / `open_world`（语义对齐 MCP 的 `*Hint`）。
2. **内置工具族声明**：pdk `fs/*`（4 个）与 `shell/*`（3 个）逐个标注 ——
   `fs/read|list|exists`、`shell/which|env` = 只读 + 幂等；`fs/write` = 破坏性；`shell/exec` = 破坏性 + openWorld。
3. **消费方接线**：
   - **审批门**（`ToolApprovalGate` 已收到整个 `ToolMetadata`）⇒ 可按 `read_only && !destructive` 自动放行；
   - **审计**：`tool.execution.start` 的 payload 增 `annotations{read_only,destructive,idempotent,open_world}`。
4. **不做**：下发到 provider（无标准字段）；注解驱动的策略**引擎**（本批只提供信号，策略仍由门自己写）。

## Out of Scope

- **注解下发到模型**：OpenAI/DeepSeek 的 tools schema 无该字段（发了会 400）；MCP 路线的注解下发归 Phase 4.1。
- **注解驱动的默认策略表**（如「read_only 一律免审批」）：属产品策略，须单独裁决（涉及安全默认值）。

## Acceptance Criteria

- [ ] `ToolMetadata{}` 默认 4 个注解均为 false（既有初始化点零改动）。
- [ ] 审批门可只凭注解做判定：`read_only && !destructive` 放行、`destructive` 拒绝（并有测试）。
- [ ] `tool.execution.start` 的 payload 携带 `annotations`，值与该工具元数据一致；未注册工具**不带**该键。
- [ ] pdk `fs/*` 与 `shell/*` 共 7 个工具都已声明注解（source guard，逐个断言四个字段）。
- [ ] 既有测试零回归（core 树 277/277）。
