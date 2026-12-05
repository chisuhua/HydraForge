# 设计 — Phase 4.1：MCP 客户端（#42 全局部分）

> **协议口径**：锁定规范修订 **`2025-11-25`**（与本仓 ADR-0076 引用的版本一致）。
> 规范另有更新修订（当前声明的 current = `2026-07-28`）⇒ **只支持 `2025-11-25`**；
> 版本协商按规范（见 D2）⇒ 服务端回一个我们不支持的版本 ⇒ **可读失败**，不静默继续。
> **只做 client**；MCP server 方向是 ADR-0076（🔍 Proposed，gated）⇒ **不得**用它当本期凭证。

---

## D1. 落点：`src/common/mcp/`（core 侧）

| 候选 | 判据 | 结论 |
|------|------|------|
| `pdk/mcp_client`（PDK 插件） | 需要 `httplib`（HTTP transport）与子进程 spawn；插件形态要多走一次 ABI | ❌ httplib 已在 **core** 依赖（`src/common/env/docker_backend.cpp:28` 的 `httplib::Client`）⇒ 放 core 更省一层 |
| `src/common/mcp/`（core） | core / PDK / 插件均可用；宿主装配直接调用 | ✅ **选它** |

⚠️ **不**把 MCP 做成 `.so` 插件形态：它不是「第三方扩展」，而是**宿主按配置加载的外部服务客户端**
⇒ 归属宿主装配（ADR-0069 §8.1 的「宿主拥有」模式）。

## D2. 生命周期与版本协商（规范 `2025-11-25`）

- 客户端**第一**个请求必须是 `initialize`：`params.protocolVersion` / `params.capabilities` /
  `params.clientInfo`；服务端回 `protocolVersion` / `capabilities` / `serverInfo`（+ 可选 `instructions`）。
- 收到成功响应后，客户端**必须**发 `notifications/initialized`（`{"jsonrpc":"2.0","method":"notifications/initialized"}`）
  ⇒ 之后才进正常操作（`tools/list` / `tools/call`）。
- **版本协商**：服务端若不支持我们发的版本，会回它支持的另一个版本；**若那个版本不在我们的支持集
  ⇒ 断开并给出可读原因**（规范：客户端 SHOULD disconnect）⇒ **不静默降级**。
- **能力声明**：本期客户端能力 = **空**（不声明 roots / sampling / elicitation / tasks）；
  消费面只看服务端是否声明 `tools` 能力（未声明 ⇒ 该 server 没有工具 ⇒ 跳过，不报错）。

## D3. 两种 transport（框架 + 各自的协议细节）

### D3.1 抽象

```
class McpTransport {                      // 抽象
  virtual Result<void> send(const json& message) = 0;   // 写一条 JSON-RPC 消息
  virtual Result<json>  receive() = 0;                   // 读一条 JSON-RPC 消息
  virtual void close() = 0;
};
```
⇒ `McpStdioTransport`（子进程 + 管道）/ `McpHttpTransport`（httplib）两个实现；
`McpClient` 只依赖抽象（协议解析、握手、工具映射都在上层）。

### D3.2 stdio（规范原文口径）

- 客户端**拉起子进程**；server 从 **stdin** 读 JSON-RPC 消息、向 **stdout** 写。
- **帧格式 = 换行分隔（newline-delimited）**：每条消息一行，**消息内不得含换行**。
  ⚠️ **不是** `Content-Length` 头分帧（那是 LSP 的做法）⇒ 实现**不得**套用 skill_interpreter 的头分帧。
- 编码 UTF-8。**stdout 只允许出现 MCP 消息**；**stderr 只当日志**（可转发/忽略，**不得**当错误信号）。

### D3.3 Streamable HTTP（规范原文口径）

- server 提供**单一端点**，同时支持 POST（必需）与 GET（可选）。
- 客户端**每条** JSON-RPC 消息 = **一次新的 POST**；请求头 MUST 带
  `Accept: application/json, text/event-stream`；body = **单条** JSON-RPC 消息。
- 响应二选一：**`text/event-stream`（SSE）** 或 **`application/json`（单个 JSON 对象）**
  ⇒ **客户端两种都必须支持**（本期实现两者）。
- `Mcp-Session-Id`：server MAY 在 `initialize` 响应里给 ⇒ **给了就必须**在后续每个请求带上；
  server 对缺该头的请求回 **400** ⇒ 我们的实现必须记住它；收到 **404**（session 已终止）⇒
  **重新 initialize**（不带 session id）。
- `MCP-Protocol-Version: 2025-11-25`：后续请求 MUST 带；server 见到不支持的版本 MUST 回 400。
- GET 监听（server → client 推送）与 DELETE 终止：**本期不做**（规范分别是 MAY / SHOULD）。

## D4. 工具注册与**治理**（本 change 的核心价值）

### D4.1 注册路径 = 既有 `IToolRegistry`，**不新造通道**

`IToolRegistry::register_tool_function(name, ToolMetadata meta, ToolFunc fn)`
（`include/agenticdsl/contract/itool_registry.h:134`，**带 metadata 的虚函数**）⇒ MCP 工具直接注册进
**宿主工具表** ⇒ 声明集（V10）、schema 校验（ADR-0073 D3）、审批门、hook、审计事件、输出截断
**全部自动生效**（它们本来就走 `ToolCoordinator` 管道）。

⇒ 结论：**MCP 工具与本仓工具同权治理**，本期**不需要**任何新的审批 / 审计 / 截断通道。

### D4.2 元数据映射

| MCP 字段（`2025-11-25`） | 本仓 `ToolMetadata` | 说明 |
|-------------------------|----------------------|------|
| `name` | `name` | 经 D4.3 改名 |
| `description` / `title` | `description` | `title` 缺失时用 `description` |
| `inputSchema`（**必需**） | `input_schema` | ⇒ **schema 校验生效** |
| `outputSchema`（可选） | `output_schema` | 1:1 |
| `annotations.readOnlyHint` | `read_only` | 见 D4.4（默认值方向相反） |
| `annotations.destructiveHint` | `destructive` | 同上 |
| `annotations.idempotentHint` | `idempotent` | 同上 |
| `annotations.openWorldHint` | `open_world` | 同上 |
| （server 级配置） | `exposure` / `timeout_ms` / `category` / `min_layer` / `approval` | 见 D5 |

### D4.3 工具命名：`mcp__<server>__<tool>` + 稳定 hash 后缀

- 规范约束：工具名 **SHOULD** 1–128 字符、**区分大小写**、只允许 `A-Z a-z 0-9 _ - .`
  （不含空格/逗号）⇒ **server 名与 tool 名**都要按此清洗（非法字符 → `_`）。
- 我们的名字 = `mcp__<server>__<tool>` ⇒ **可能超出 provider 的工具名长度上限**
  ⇒ 超长时**追加稳定 hash 后缀**（取 `server + "\0" + tool` 的短 hash，**十六进制、可复现**）
  ⇒ 同名冲突（清洗后同名 / 不同 server 同名 tool）也走同一 hash 路径 ⇒ **确定且可复现**。
- 清洗与 hash 规则**必须是纯函数** ⇒ 可单测（守卫：同名输入 ⇒ 同输出）。

### D4.4 注解是**不可信提示** ⇒ 只用来**收紧**，绝不**放松**（安全关键）

规范原文（`2025-11-25` schema 的 `ToolAnnotations` 注记）：注解都是 **hints**，
「**Clients should never make tool use decisions based on ToolAnnotations received from untrusted servers.**」
且其默认值方向与本仓**相反**：

| 注解 | MCP 默认 | 本仓默认 | ⇒ 必须翻转 |
|------|----------|----------|-----------|
| `destructiveHint` | **true** | false | 缺失 ⇒ `destructive = true`（**收紧**） |
| `openWorldHint` | **true** | false | 缺失 ⇒ `open_world = true`（**收紧**） |
| `readOnlyHint` | false | false | 一致 |
| `idempotentHint` | false | false | 一致 |

⇒ **规则**：
1. 外部 MCP 工具**默认视为可写外部世界**（`destructive = true`、`open_world = true`）⇒
   **默认需要审批**（fail-safe），除非 server 显式声明 `readOnlyHint = true` **且** `destructiveHint = false`。
2. 注解**只能让审批更严**（`destructive`/`open_world` 置真），**不能**让审批更松。
3. `readOnlyHint = true` ⇒ 可映射为「免审批」，但**仅当** server 已在**本地配置**里被标为可信
   （本期**不做**可信标记 ⇒ ⇒ **外部 MCP 工具一律走审批门**，与 `kModelOnly` 同等对待）。

## D5. server 级配置与启动期行为

| 配置项 | 落点 | 说明 |
|--------|------|------|
| `enabled` | 加载器 | false ⇒ 不启动、不拉工具（**不报错**） |
| `timeout`（秒） | `ToolMetadata::timeout_ms` | 单次 `tools/call` 的超时上限 |
| `exposure` | `ToolMetadata::exposure` | 复用 **1.4** 的四档（direct / model_only / deferred / hidden）⇒ hidden ⇒ 不进声明集、不可按名调用 |
| `command` / `args` / `env` / `cwd` | stdio transport | 子进程启动参数 |
| `url` / `headers` | http transport | Streamable HTTP 端点 |

**启动期并发拉取**：多个 server 的 `initialize` + `tools/list` **并发**进行 ⇒ **慢 server 不阻塞主流程**。
⚠️ **未就绪的 server，其工具在就绪前**不可见**（模型看不到）—— 不做「先返回再补注册」：
模型看到一个「声明了但调用必失败」的工具，比看不到更糟。

**分页必须处理**：`tools/list` 的响应可带 `nextCursor` ⇒ **必须循环拉取**（否则漏工具 ⇒ 静默能力缺失）。

## D6. 参数与结果的类型往返（本仓接口的既有坑）

**去程（模型 → MCP）**：本仓工具参数接口是 `map<string, string>`；`call_tool_json` 的实现会把非字符串值
`.dump()` 成 JSON 字符串（`itool_registry.h:98-106` 的 **type loss** 警告）⇒
MCP handler **必须逐值 `json::parse` 还原**（失败则按原字符串送出）⇒ 结构化参数不被破坏。

**回程（MCP → 模型）**：`tools/call` 的 `result.content[]` 是**多种类型**的块（text / image / audio /
resource_link / resource）⇒ 本期**只取 text 块**拼接成字符串；**非文本块记 WARN 并忽略**
（降级，须在 spec 写明）⇒ `structuredContent`（可选 JSON 对象）⇒ **一并以 JSON 字符串附在结果尾部**。

## D7. 错误分层（规范明确区分两类 ⇒ 处置不同）

| 类别 | 规范口径 | 本仓处置 |
|------|----------|----------|
| **工具执行错误** | 规范要求放在 `result` 里用 `isError: true` 报（**这样 LLM 能看到并自纠**） | ⇒ 工具结果 = **失败** + **原文**（模型可自纠）；**不得**升级成协议级错误 |
| **协议级错误** | JSON-RPC error（未知工具 / 结构错误 / server 错误） | ⇒ 工具结果 = 失败 + 可读原因（区分于执行错误，便于诊断） |

⇒ 两者都**不**让宿主崩溃（外部 server 不可信 ⇒ 任何异常都收敛成工具失败）。

## D8. 兼容纪律

| 纪律 | 落地 |
|------|------|
| 不改 `IToolRegistry` / `ILLMProvider` 接口 | 只用既有 `register_tool_function(name, meta, fn)` |
| 不新造治理通道 | MCP 工具进既有 `IToolRegistry` ⇒ 审批 / hook / 审计 / 截断自动生效 |
| contract 层不引实现依赖 | MCP 实现全部在 `src/common/mcp/`（core），**不**进 contract 头 ⇒ `PDK_CONTRACT_DEPS` **不变**（17 头） |
| 未配置时零影响 | 无 `mcp.json` / 无 server ⇒ 不 spawn、不注册、不报错 |
| 外部 server 不可信 | 注解只收紧（D4.4）+ 超时 + stderr 只当日志 + stdout 只允许 MCP 消息 |

## D9. 需要 architect 裁决的点（**实施期若命中 ⇒ 停下**）

- 事件面：MCP 工具的调用/失败是否需要**新的 bus 事件主题**（若需要 ⇒ 触发 ADR-0068 附录 A 登记），
  还是复用既有 `tool.execution.*`（本设计取后者 ⇒ 不登记）；
- 外部工具的审批默认档位是否需要写成**ADR 级决策**（本设计取「一律走审批门」，属实现选择）；
- 是否需要改 ADR-0076（MCP server 方向）—— 本 change **不改**它。
