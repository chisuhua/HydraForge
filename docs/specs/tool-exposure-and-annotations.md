# 工具暴露度、注解与输出截断（当前行为）

> **状态**：本仓**当前实现**的行为规范（不是设计目标）。
> **决策依据**见 `docs/adr/adr-0004-toolregistry-security.md`（安全模型）/
> `docs/adr/adr-0091-native-tool-calling-protocol.md` §2.5（声明集 = 暴露度策略的输出）/
> `docs/adr/adr-0073-tool-json-schema-contract.md`（校验层）。
> 本文只回答「**当前是什么行为、怎么核对**」；「**为什么这么定**」不在本文。
> **维护**：改变下列任一事实的改动 MUST 同步本文件（与 `docs/security.md` 同体例）。

---

## 一、暴露度四档

`ToolMetadata::exposure`（`src/common/policy/execution_policy.h` 的 `enum class ToolExposure`）：
工具作者声明的**静态默认**。宿主策略可覆盖（见 §三）。

| 档位 | 进模型声明集？ | 带完整 schema？ | 按名调用？ | 语义 |
|---|---|---|---|---|
| `kDirect`（**默认**） | ✅ | ✅ | ✅ | 等同引入该字段之前的行为 |
| `kDeferred` | ❌ | ❌ | 需先激活 | 只进「可用工具索引」（name + description）；按需激活后按 `kDirect` 下发 |
| `kHidden` | ❌ | ❌ | ❌ | 不进任何模型可见产物；**错误码与「未注册」相同**（防枚举） |
| `kModelOnly` | ✅ | ✅ | ✅（**执行前必须过审批门**） | 模型可见，但执行前需授权；**未注入审批门 ⇒ 默认拒绝** |

**组装落点**：`build_tool_declarations()`（`include/agenticdsl/tools/tool_declarations.h`）把
四档分派成四个账：`declared`（direct + model_only + 已激活的 deferred）/ `deferred`（索引）/
`hidden`（含策略排除）/ `model_only`（单独记账，便于审计）。

### 按需激活（`kDeferred`）

激活是**会话级**状态（由调用方持有），不是元数据变更：`build_tool_declarations(..., activated)`
命中激活集合的工具**按 `kDirect` 下发完整 schema**，不再进索引。

### ⚠️ 三条容易被读错的事实

1. **`kModelOnly` 的 fail-closed 只在 `CoordinatorBackend` 路径上成立**
   —— 裸 `ToolCoordinator` 没有 exposure 分支，同一种 `kModelOnly` 工具接在
   「裸 Coordinator + 放行回调」上**会被执行**。由 `tests/test_mcp_tool_registry.cpp` 的
   `MCP governance boundary` 两 SECTION 对照钉住。
2. **`kHidden` 不提供任何审批属性** —— 它是**可见性**轴（"模型看不见"≠"更安全"）。
   它的执行闸口只有 harness 的**可选谓词** `is_model_hidden`，默认不启用 ⇒ 在未启用该谓词的
   路径上，`hidden` 工具**照样能被按名调用**。守卫：
   `tests/test_hidden_exposure_boundary.cpp`（3 SECTION，含"启用谓词后被拒"的对照面）。
3. **`exposure` MUST NOT 承担审批语义**（ADR-0092 §D2）。需要人工批准的工具，其 fail-closed
   必须来自「策略说需要审批 + 回调对需审批工具缺省拒绝」，不能来自"把 exposure 设成
   `model_only` 从而落进某个 `if` 分支"。

---

## 二、工具注解（四键）

`ToolMetadata` 末尾的四个 `bool`（**默认全 `false`**），语义对齐 MCP tool annotations：

| 字段 | 含义 | 消费方 |
|---|---|---|
| `read_only` | 不改变外部状态 | 审批门（**仅对宿主自有工具**可据此免批 —— 见下方路径限定）+ `tool.execution.start` 审计 payload |
| `destructive` | 可能删除 / 覆盖 | 审批门（应据此收紧） |
| `idempotent` | 重复执行结果相同 | 安全重试判定 |
| `open_world` | 与外部世界交互（副作用不可控） | 审批门 |

⚠️ **`read_only` 免批的路径限定**（ADR-0092 §D1/§D2）：`read_only` **不得**让**外部来源**的工具
免批 —— 外部工具的审批判据只有一条：`force_approval_always`（MCP 注册的
`ApprovalPolicy{true,true,false,true}` 第 4 位恒 `true`）⇒ 即使 `read_only` 也**必须**问。
"`readOnlyHint=true` ⇒ 免批"是被 ADR-0092 选项对比**明确否决**的写法
（`execution_policy.h:107` 的旧注释亦须按此读）。对**宿主自有**工具，免批来自策略
（`AgentModePolicy::can_skip`：`category == ReadOnly && !force_approval_always`）。

**下发范围**：**不**下发到 provider —— OpenAI / DeepSeek 的 tools schema 无对应字段，
下发会 400。
**MCP 侧例外**：MCP server 声明的注解映射到这四个字段时遵循「**只收紧、不放松**」：
缺 `destructiveHint` / `openWorldHint` ⇒ 按 `true`；类型不符也按「没给」处理；
`readOnlyHint=true` **不**把 category 降成 ReadOnly（那会放松 layer 门禁）。
守卫：`tests/test_mcp_tool_registry.cpp` 的注解用例。

---

## 三、运行时覆盖：`~/.hydraforge/tools.json`

宿主级暴露度策略（`src/common/tools/tool_exposure_policy_file.{h,cpp}`）。
**文件不存在不是错误**（⇒ 空策略）。

```json
{
  "version": 1,
  "tools": { "fs/read": {"exposure": "deferred"}, "shell/*": {"exposure": "hidden"} },
  "exclude": ["internal/*"]
}
```

| 项 | 语义 |
|---|---|
| `tools` 的键 | 工具名，或前缀（**以 `*` 结尾**） |
| 值里的 `exposure` | ∈ {`direct`, `deferred`, `hidden`}（⚠️ 见下方"MCP 侧不同"） |
| 解析顺序 | **按 JSON 对象出现顺序**，后出现覆盖先出现 |
| `exclude` | 排除名单（名字或前缀）⇒ 视同 `hidden` |
| 未知顶层键 | 忽略（前向兼容） |
| `version` ≠ 1 | **报错** |

**失败语义**：非法 JSON / 非法 `exposure` / 不支持的 `version` ⇒ `ok=false` + 可读错误，
**不静默忽略**（策略文件是用户显式写的；静默忽略会让"以为生效"与"实际没生效"不一致）。

**优先级**（低 → 高）：工具自身 `exposure` → 策略 `tools` 规则 → 策略 `exclude`。

---

## 四、工具输出截断

`truncate_tool_output()`（`include/agenticdsl/tools/tool_output_truncation.h`）。
模型看到的是**被截断的原文前段**（不是摘要），并附一条标记行指向落盘文件。

### 默认阈值（先到者生效）

| 阈值 | 默认值 |
|---|---|
| `max_bytes` | **50 KB** |
| `max_lines` | **2000 行** |

两者**任一**超限即截断（`over_bytes || over_lines`）。

### 落盘

| 字段 | 语义 |
|---|---|
| `ToolOutputLimit::dump_root` | 落盘根目录；**空 ⇒ 只截断、不落盘**（`dump_path` 为空） |
| `ToolOutputLimit::policy` | 路径校验（可 `nullptr`；文件名已净化，无穿越风险） |
| `ToolOutputTruncation::dump_path` | 完整输出的落盘路径 |
| `dump_skipped_reason` | 未落盘的原因：`dump_root` 为空 / PathPolicy 拒绝 / 写文件失败 |

`ToolOutputTruncation` 同时记录 `original_bytes` / `original_lines` / `kept_bytes` / `kept_lines`
—— 截断**可核对**，不是"看起来短了"。

---

## 五、MCP 工具的额外约束（与上面不同，别混用）

MCP server 级 `exposure` 的**允许集合只有** `model_only` / `hidden`（`mcp_types.cpp`）。
`direct` / `deferred` 在配置加载期被**可读拒绝**（不是静默改写）。

理由与解除条件见 ADR-0092 §D2（那是决策）；此处只记事实：
- ⚠️ 子约束：MCP 的 `exposure` **来自用户配置文件** `~/.hydraforge/mcp.json`，
  **不是** server 自己的声明 —— 被限制的是配置作者，不是不可信 server。
- MCP 工具的来源判据是 **`meta.domain` 前缀 `mcp:`**（ADR-0092 作者裁决），
  守卫 `tests/test_mcp_tool_registry.cpp` 的 `ADR-0092 A5/A6` 用例。

MCP 客户端本身的行为见 [`mcp-client.md`](mcp-client.md)。

---

## 六、可核对的守卫

| 行为 | 守卫 |
|---|---|
| 四档分派 / 激活 / 排除名单 | `tests/test_tool_exposure_tiering.cpp`（声明集断言，含 MCP 工具）× `tests/test_tool_exposure_policy.cpp`（策略文件） |
| `kModelOnly` 仅 Backend 路径 fail-closed | `tests/test_mcp_tool_registry.cpp::MCP governance boundary` |
| `kHidden` 不带审批属性 | `tests/test_hidden_exposure_boundary.cpp` |
| 策略文件加载（含失败语义） | `tests/test_tool_exposure_policy.cpp` |
| 截断阈值与落盘 | `tests/test_tool_output_truncation.cpp` |
| 注解映射与「只收紧」 | `tests/test_mcp_tool_registry.cpp`（注解用例） |
