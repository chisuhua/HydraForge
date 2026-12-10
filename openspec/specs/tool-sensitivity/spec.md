# tool-sensitivity Specification

## Purpose

为「工具的输出**是否可能**含秘密」提供**可机判**的判定依据，供流式脱敏闸口
（`.rddf/improvements/adr-0072-d1-stream-redaction.md`）与「敏感工具默认方向」
（`.rddf/improvements/adr-0072-d1-stream-sensitive-tool-optout.md` 的 B 部分）共同消费。

**三条不可省略的边界**：

1. **未表态 ⇒ 按敏感处理**（fail-safe）。唯一的放行通道是显式 `sensitive_output = false`。
   **不**按 `category` / `read_only` / `open_world` 推断 —— `fs/read` 与 `shell/env` 都是只读，
   而它们最可能读出秘密。
2. 两个结论都**不是**安全保证：`kUndeclared` ≠ 已验证敏感；`kExplicitFalse` ≠ 已证明安全。
   本能力**不做内容审计**。
3. 守卫的覆盖范围**只**含 contextual（真流式生产者）的注册点；**V1 切片回放**
   （任何工具经 `stream: true` 节点都会把结果切片写出）不在其内 ⇒ 那条外发面归 redaction 闸口。

> 决策来源：change `2026-12-10-stream-sensitive-tool-classification`（归档 2026-12-10）；
> 父决策 ADR-0072 v1.1 amendment（✅ Approved 2026-12-10）§D4 与选项 H。

## Requirements

### Requirement: 工具 MUST 能声明「输出可能含秘密」这一维度

`ToolMetadata` MUST 提供**显式**的「输出敏感性」表态位（`sensitive_output`，三态 `std::optional<bool>`），
语义为「本工具的输出**可能**包含秘密（凭据 / 令牌 / 私钥 / 个人数据）」。

该字段 MUST 是**末尾追加**且默认**未声明**（`nullopt`；既有注册点零修改仍编译、既有行为不变）。
该字段 MUST NOT 被解释为「有副作用」（那是 `destructive`）或「与外部交互」（那是 `open_world`）。

#### Scenario: 既有注册点零修改仍可用

- GIVEN 既有工具注册（`fs_tools` / `shell_tools` / `chat_session` / `engine` 的内置注册）都不写新字段
- WHEN 编译整个项目
- THEN MUST 全部编译通过，且既有注解（`read_only` / `destructive` / `idempotent` / `open_world`）语义不变

#### Scenario: 只读工具的输出仍可能敏感

- GIVEN `shell/env` 声明 `read_only = true` 且 `open_world = false`
- WHEN 询问其输出敏感性
- THEN MUST 判为敏感（显式 true），**不得**因 `read_only == true` 被判为非敏感

### Requirement: 敏感性判定 MUST 是唯一入口、返回依据，且未表态时落保守侧

系统 MUST 提供唯一判定入口 `classify_tool_sensitivity(const ToolMetadata&)`，返回
「是否敏感」+「判定依据」。MUST NOT 让调用方各自实现判定逻辑，也 MUST NOT 只返回 bool。

判定规则 MUST 固定为：① 显式表态有值 ⇒ 按该值（true ⇒ `kExplicitTrue`；false ⇒ `kExplicitFalse`）；
② **未表态 ⇒ 判敏感**（`kUndeclared`）。MUST NOT 存在「按 `category` / `read_only` / `open_world`
推断为非敏感」的分支 —— 那会把「只读但输出即秘密」的工具（`fs/read` / `shell/env`）静默放行。

#### Scenario: 显式表态决定两个方向

- GIVEN 一个 `category == Execute` 的工具显式声明 `sensitive_output = false`
- WHEN 判定
- THEN MUST 返回「非敏感」且依据为 `kExplicitFalse`（证明显式表态对兜底有效）
- AND 反向：一个 `ReadOnly` 工具显式声明 `true` ⇒ MUST 返回「敏感」+ `kExplicitTrue`

#### Scenario: 未表态一律敏感（不按 category 猜）

- GIVEN 五个未表态的工具，`category` 分别为 `ReadOnly` / `WriteFile` / `Execute` / `Network` / `StateModify`
- WHEN 判定
- THEN **每一个** MUST 返回「敏感」且依据为 `kUndeclared`
- AND `open_world == true` MUST NOT 产生新的「非敏感」路径

### Requirement: 判定的两个结论都 MUST NOT 被表达为安全保证

`kUndeclared` MUST 被表述为「未表态 ⇒ 默认按敏感处理」，**MUST NOT** 表述为「已验证敏感」；
`kExplicitFalse` MUST 被表述为「作者已确认」，**MUST NOT** 表述为「已证明安全」。
两者都 MUST NOT 被表述为内容审计结果（本能力不做内容审计）。

#### Scenario: 文档不会把两个结论读成保证

- GIVEN 阅读 `docs/specs/dsl.md` 与 `classify_tool_sensitivity` 的注释
- WHEN 查找 `kUndeclared` / `kExplicitFalse` 的说明
- THEN MUST 能找到上述两条限定语

### Requirement: 「contextual 生产者未表态敏感性」MUST 被机判点出

任何注册为 **contextual**（真流式生产者）的工具，其 `ToolMetadata` 块内 MUST 显式写出
`sensitive_output`（true 或 false 都要写）；未写出者 MUST 由静态守卫点出（非零退出），
MUST NOT 仅依赖人工 review，MUST NOT 只做全文关键字匹配（声明写在块外必须判红）。

**覆盖边界（MUST NOT 越界宣称）**：本 Requirement **只**覆盖 contextual 生产者。
V1 切片回放路径（任何工具经 `stream: true` 节点都产出 chunk，见生效 spec
`openspec/specs/adr-0072-stream-runtime`）**不**在本 Requirement 的范围 —— 那条外发面由
`adr-0072-d1-stream-redaction` 的闸口负责。

#### Scenario: 新增 contextual 生产者漏表态被判红

- GIVEN 有人新增一个 `register_tool_function_contextual(...)` 调用且其 `ToolMetadata` 块内无 `sensitive_output`
- WHEN 运行守卫
- THEN MUST 非零退出并点名该调用点

#### Scenario: 声明写在块外不算表态

- GIVEN 有人把 `sensitive_output` 写在 `ToolMetadata` 块**之外**（例如 lambda 之后）
- WHEN 运行守卫
- THEN MUST 非零退出（判据是「块内」，不是「全文出现过该词」）

#### Scenario: 既有表态齐备时保持绿

- GIVEN 现有唯一 contextual 生产者 `shell/exec` 已显式表态
- WHEN 运行守卫
- THEN MUST 通过
- AND 空变异对照（不改动源码）MUST 保持通过，证明守卫不是恒红

### Requirement: 本能力 MUST NOT 改变任何运行时默认行为与既有事件载荷

引入敏感性判定 MUST NOT 改变 `stream: true` 的既有行为、MUST NOT 改变任何工具的默认开关、
MUST NOT 给 `tool.execution.start` 的 `annotations` payload 增加键、MUST NOT 让既有流式测试的断言发生变化。

#### Scenario: 既有流式行为逐字节不变

- GIVEN 本能力已落地
- WHEN 运行既有流式测试（`test_tool_stream_update` / `test_stream_runtime` / `test_tool_annotations`）
- THEN MUST 全部通过且断言无需修改
- AND `shell/exec` 的流式输出内容 MUST 与改动前一致（本能力只提供判定，不做拦截）
