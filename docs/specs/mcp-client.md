# MCP 客户端（当前行为）

> **状态**：本仓**当前实现**的行为规范（不是设计目标）。
> **决策依据**见 `docs/adr/adr-0092-external-tool-security-defaults.md`（审批判据归属）
> 与归档 change `openspec/changes/archive/2026-12-05-phase4-mcp-client/`（原始设计）。
> 本文只回答「**当前是什么行为、怎么核对**」。
> **维护**：改变下列任一事实的改动 MUST 同步本文件。

---

## 一、范围：只做 client

| 做 | 不做（**显式**） |
|---|---|
| stdio transport（拉起子进程） | MCP **server** 方向（ADR-0076 保持 Proposed） |
| Streamable HTTP transport | legacy SSE transport（规范已废弃该形态） |
| `initialize` → `notifications/initialized` → `tools/list` | `resources` / `prompts` / `sampling` / `elicitation` / `roots` |
| `tools/call` | GET 监听 / DELETE 终止会话 |

**项目级配置** `.hydraforge/mcp.json` **未实现**（属 Phase 4.4，依赖项目信任门控）。

---

## 二、配置：`~/.hydraforge/mcp.json`

默认路径 = `$HOME/.hydraforge/mcp.json`（`default_mcp_config_path()`）。

```json
{
  "version": 1,
  "servers": {
    "fs": {
      "type": "stdio",
      "command": "npx",
      "args": ["-y", "@modelcontextprotocol/server-filesystem", "/tmp"],
      "env": { "DEBUG": "1" },
      "cwd": "/tmp",
      "timeout": 30,
      "exposure": "model_only"
    },
    "remote": {
      "type": "http",
      "url": "https://example.com/mcp",
      "headers": { "Authorization": "Bearer ..." },
      "timeout": 30,
      "exposure": "hidden"
    }
  }
}
```

| 字段 | 语义 |
|---|---|
| `version` | 仅支持 `1`；其它值 ⇒ **报错** |
| `servers` | **缺失 ⇒ 空配置（非错误）**；非对象 ⇒ 报错 |
| `enabled` | `false` ⇒ 不启动、不拉工具、**不报错** |
| `type` | `stdio` 或 `http`；其它 ⇒ 报错（**不**静默跳过） |
| `command` | stdio **必填非空**（`enabled=false` 时不校验） |
| `url` | http **必填非空**（同上） |
| `args` / `env` / `headers` | 字符串数组 / 字符串映射 |
| `timeout` | **单位是秒**，范围 `(0, 86400]`；映射到 `ToolMetadata::timeout_ms` |
| `exposure` | **只接受 `model_only` / `hidden`**（缺省 `model_only`）；越界 ⇒ **整份配置可读拒绝**（不是跳过该 server） |

**失败语义**（与 `tools.json` 同体例）：文件不存在 ⇒ `ok=true, file_exists=false` + 空配置；
文件损坏 / 字段非法 / 版本不支持 ⇒ `ok=false` + **可读原因**，**不静默忽略**。

⚠️ **`exposure` 来自用户配置，不是 server 自己的声明** —— 被限制的是配置作者。
`direct`/`deferred` 为什么不被接受，见
[`tool-exposure-and-annotations.md`](tool-exposure-and-annotations.md) §五 与 ADR-0092 §D2。

---

## 三、协议口径

| 项 | 值 |
|---|---|
| 协议版本 | **只认 `2025-11-25`**（`kProtocolVersion`） |
| 版本不匹配 | **断开，且不发 `tools/list`** —— 不静默降级到别的版本 |
| 握手顺序 | `initialize` → `notifications/initialized`（无响应、不等）→ `tools/list` |
| 分页 | 跟完 `nextCursor`，**游标去重** + **页数上限**（防 server 重复回同一 cursor 死循环） |
| 会话头 | `initialize` **不带**版本头与会话头（正在协商）；之后必须回带 `Mcp-Session-Id` + `MCP-Protocol-Version` |
| 404 | 重握手后**只重试一次**（`take_rehandshake`：读取即清除） |
| 3xx | **拒绝且不跟随** |

### 两种 transport 的差异

| | stdio | Streamable HTTP |
|---|---|---|
| 分帧 | **换行分隔**（`message.dump()` 紧凑序列化 ⇒ 串内换行已转义），**CR / LF / CRLF 都认**，见 `mcp_line_framer.h` | 单端点逐条 POST；响应可能是 **SSE / 单 JSON / 数组**（三形态都吃） |
| 单帧上限 | `kMaxStdioLineBytes` = **8 MiB**（超限 ⇒ **判帧错误并断开**，不静默截断） | `kMaxHttpBodyBytes` = **8 MiB**（限的是**整个响应体**，一个体里可能含多条 SSE 事件） |
| stderr | 子进程**继承宿主 stderr**（建第三条管道必须有人排空，否则 server 写满 64KB 自锁） | N/A |
| 写时 SIGPIPE | **本线程临时屏蔽 + 消费挂起信号**（⚠️ `send(MSG_NOSIGNAL)` 在 pipe 上返回 ENOTSOCK，不可用；**不**设 process-wide handler） | N/A |

---

## 四、工具命名：`mcp__<server>__<tool>`

纯函数（`src/common/mcp/mcp_tool_naming.{h,cpp}`），**可复现且与注册顺序无关**
（否则两次启动给同一工具分到不同名字，会话历史与审计里的工具名就会漂）。

| 规则 | 值 |
|---|---|
| hash 算法 | **FNV-1a 64 位**，取十六进制**低 8 字符**作短 hash |
| 冲突处理 | 8 → 12 → 16 **逐级加长**（同一个 64 位值的前 N 个字符）⇒ 仍是纯函数 |
| hash 输入 | **清洗前**的 `server + '\0' + tool`（清洗有损；用清洗后的串会把不同工具塌成同一 hash） |
| 长度阈值 | `kMaxRegisteredToolNameLength = **64**` —— 取的是 **provider 侧**上限（function name ≤ 64），**不是**规范对 server 自报名那个 SHOULD 1–128 |
| 同批同名 | **一组全加 hash**（⇒ 与 server 返回顺序无关） |
| 与宿主既有工具重名 | **可读错误**，不覆盖宿主工具（命名空间**不是**访问控制） |
| 同一 `(server,tool)` 重复注册（重握手刷新） | **允许**，视为更新 |

server 自报名超过 128 字符 ⇒ **不阻止注册**（清洗 + hash 后合法），只留诊断 note。

---

## 五、注册进宿主：治理自动生效

工具注册进**既有的** `IToolRegistry`（**不新造治理通道**）⇒ 声明集 / schema 校验 / 审批 /
hook / 审计 / 输出截断**全部走 `ToolCoordinator` 管道**。

### 元数据映射

| 来源 | 映射到 |
|---|---|
| `inputSchema` | `ToolMetadata::input_schema`（⇒ **宿主参数校验生效**） |
| `outputSchema` | `ToolMetadata::output_schema` |
| 四个注解 | `read_only` / `destructive` / `idempotent` / `open_world` —— **只收紧不放松** |
| server `exposure` | `ToolMetadata::exposure` |
| server `timeout` | `ToolMetadata::timeout_ms` |
| （无） | `ToolMetadata::domain` = **`"mcp:" + server 名`** ← **来源判据**（ADR-0092 裁决） |
| （固定） | `category` = `Network`（⚠️ **不**因 `readOnlyHint` 降成 `ReadOnly`，那会放松 layer 门禁） |
| （固定） | `min_layer` = `Workflow` |

### ⚠️ 审批门 fail-closed 的范围（最容易被读大的一条）

**只在 `CoordinatorBackend` 路径成立**。裸 `ToolCoordinator` 没有 exposure 分支 ⇒
同一种 `model_only` 工具接在「裸 Coordinator + 放行回调」上**会被执行**。
接入新宿主时必须先确认它走哪条路径。守卫：
`tests/test_mcp_tool_registry.cpp::MCP governance boundary`（两 SECTION 对照）。

---

## 六、结果转换

`extract_call_content()`（`mcp_registry.cpp`）：

| 情况 | 行为 |
|---|---|
| `content[]` 里的 `text` 块 | 拼接（块间以 `\n` 分隔） |
| 非文本块（`image` / `audio` / `resource_link` / `resource`） | **忽略 + WARN**（本期只暴露 text） |
| `structuredContent` 非 null | 以 **JSON 字符串**附在文本尾部 |
| `isError` | 工具**失败** + 原文原因 |
| JSON-RPC error | 工具**失败** + 可读原因 |
| 两者都不崩宿主 | ✅ |

---

## 七、启动期并发

多个 server 的 `initialize` + `tools/list` **并发**进行 ⇒ **慢 server 不阻塞主流程**。
未就绪的 server 其工具**不可见**（模型看不到）—— 不做「先返回再补注册」。

**有界性**：全局剩余额度**下传给每个操作** ⇒ `join` 必然回来 ⇒ **无需 detach 线程**。

⚠️ **已知边界**：404 重握手后工具集**可能变**，机制与守卫都在（resync / `take_pending_resync`），
但**demo 从不调用它们**（自动重注册会在工作线程里改读路径的注册表）。
⇒ 陈旧工具集是**已知边界**：调用已消失的工具会得到可读的协议级错误，不会崩。

---

## 八、可核对的守卫

**8 binary / 122 cases / 703 断言**（Phase 4.1 ship 时实测）：

| binary | 覆盖 |
|---|---|
| `test_mcp_protocol` | 握手 / 版本协商 / id 匹配 |
| `test_mcp_config` | `mcp.json` 加载与**失败语义**、`exposure` 允许集合 |
| `test_mcp_stdio_transport` | 分帧（CR/LF/CRLF/跨块）、单帧上限、SIGPIPE |
| `test_mcp_http_transport` | 三形态响应、响应体上限、会话头、404 重试 |
| `test_mcp_tool_registry` | 命名、注解只收紧、注册、`MCP governance boundary`、`ADR-0092 A5/A6` |
| `test_mcp_tool_call` | 参数还原、结果转换 |
| `test_mcp_startup_concurrency` | 启动期并发 + 线程归属 |
| `test_mcp_host_e2e`（在 **examples 树**：`examples/pdk_chat_demo/tests/`） | 宿主级 end-to-end（真 stdio server + 审批门） |

fixture：`tests/support/mcp_fake_server.cpp` + `tests/test_helpers/mcp_fake.h`。
