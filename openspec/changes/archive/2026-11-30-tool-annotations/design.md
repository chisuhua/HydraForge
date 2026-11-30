# Design — 工具注解

## D1 — 字段放 `ToolMetadata` 末尾（不加新结构）

`ToolMetadata` 已经是工具声明的唯一载体，且**全仓 115 处位置聚合初始化**依赖「前面字段顺序不变 +
新字段有默认值」。⇒ 追加在 `exposure`（1.4a）之后，默认全 false ⇒ 零调用点改动。

## D2 — 语义对齐 MCP 的 `*Hint`（而不是自造词汇）

`readOnlyHint` / `destructiveHint` / `idempotentHint` / `openWorldHint` 是 MCP 已标准化的措辞
⇒ 直接沿用，避免将来接 MCP（Phase 4.1）时再做一次映射。

## D3 — 消费方是「门 + 审计」，不是模型

- **门**：`ToolApprovalGate(call, meta)` 本来就拿到整个 `ToolMetadata` ⇒ 注解自动可用，无需改签名。
- **审计**：`tool.execution.start` 的 payload 加 `annotations` 子对象（附加字段，ADR-0068 允许）。
- **模型**：不下发 —— OpenAI/DeepSeek 的 `tools[].function` 没有注解字段，塞进去会被 400；
  MCP 的 `tools/list` 才带 `annotations`，那条路在 Phase 4.1。

## D4 — 只提供信号，不内建策略

「read_only 是否免审批」是**产品安全策略**，不该由本批偷偷决定（AGENTS.md 模式 #5：安全默认值必须显式）。
⇒ 本批只让信号可用 + 用一个测试演示「宿主可据此写策略」，不引入默认策略表。

## D5 — 内置工具族的标注依据

| 工具 | read_only | destructive | idempotent | open_world | 依据 |
|------|-----------|-------------|------------|------------|------|
| `fs/read` / `fs/list` / `fs/exists` | ✓ | | ✓ | | 只读；同参数多次调用结果相同 |
| `fs/write` | | ✓ | | | 覆盖目标文件 = 破坏性；不同内容结果不同 ⇒ 非幂等 |
| `shell/exec` | | ✓ | | ✓ | 任意命令（可能删文件）+ 可能访问网络 |
| `shell/which` / `shell/env` | ✓ | | ✓ | | 只读查询 |
