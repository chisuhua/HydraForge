# Spec — 工具注解（#43）

## ADDED Requirements

### Requirement: 注解字段

`ToolMetadata` MUST 提供 `read_only` / `destructive` / `idempotent` / `open_world` 四个注解，默认 MUST 为 false。

#### Scenario: 默认关闭

- GIVEN 默认构造的 `ToolMetadata`
- WHEN 读取四个注解
- THEN 全部 MUST 为 false（既有工具的暴露行为不变）

### Requirement: 审批门可消费注解

审批门 MUST 能仅凭注解做放行/拒绝判定（注解随 `ToolMetadata` 传入）。

#### Scenario: 只读放行、破坏性拒绝

- GIVEN 两个 `kModelOnly` 工具：一个 `read_only=true`，一个 `destructive=true`
- AND 一个「`read_only && !destructive` 才放行」的门
- WHEN 两者各被调用一次
- THEN 只读的那次 MUST 执行成功
- AND 破坏性的那次 MUST 被拒绝（`ErrorCode::PermissionDenied`）

### Requirement: 审计携带注解

`tool.execution.start` 的 payload MUST 携带该工具的注解；无元数据（未注册工具）时 MUST NOT 伪造。

#### Scenario: 注解进审计

- GIVEN 一个 `read_only=true, idempotent=true, open_world=true` 的工具
- WHEN 它被调用（同时另一个未注册工具也被调用）
- THEN 第一条 start payload MUST 含 `annotations{read_only:true, idempotent:true, open_world:true}`
- AND 未注册工具的那条 MUST NOT 含 `annotations` 键

### Requirement: 内置工具族声明注解

pdk `fs/*` 与 `shell/*` 的每个工具 MUST 声明注解。

#### Scenario: 七个内置工具都有注解

- GIVEN `pdk/fs_tools/src/pdk_entry.cpp` 与 `pdk/shell_tools/src/pdk_entry.cpp`
- WHEN 检查每个工具的元数据块
- THEN 四个注解字段 MUST 全部显式出现（且值符合 design.md D5 的表格）
