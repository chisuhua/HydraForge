# 提案 — Phase 4.1：MCP 客户端（#42 全局部分）

## Why

baseline **#42**「MCP（stdio / streamable HTTP，`mcp__server__tool`）」= **❌**：仓库**零实现**
（`grep -i mcp` 在 `*.h/*.cpp` 仅 3 处注释级命中：`execution_policy.h:106` 的注解语义说明、
`tool_coordinator.h:124` 的 `map_to_jsonrpc` 字段名、ADR-0076 的 **server** 方向文档）。

⇒ 没有 MCP，coding agent 无法接入外部工具生态；已实现的 1.4 暴露度分层 / 审批门 / hook / 审计
这一整套治理管道，**对外部生态工具完全用不上**（只能治理本仓自己的工具与插件工具）。

⚠️ **边界**：本期只做 **client**。**MCP server 方向是 ADR-0076**（🔍 Proposed，gated）⇒
**不得**用 ADR-0076 当本期凭证；项目级配置（依赖项目信任）属 **4.4**。

## What Changes

1. **两种 transport**：
   - **stdio**：拉起子进程（`command` / `args` / `env` / `cwd`），JSON-RPC 2.0 over
     stdio（帧格式与规范版本见 design D2 —— 以**锁定的规范版本**为准）；
   - **Streamable HTTP**：`url` / `headers`，JSON-RPC over HTTP（响应可能是 SSE）。
   ⚠️ **legacy SSE transport 不做**（规范已废弃该形态）。
2. **生命周期握手**：`initialize` → `notifications/initialized` → 之后才 `tools/list`。
   版本协商按规范规则；**不支持的能力不声明**（本期只声明 `tools`）。
3. **工具注册进宿主 `IToolRegistry`**：工具名 `mcp__<server>__<tool>`（非法字符替换 + 超长 hash 后缀，
   **稳定可复现**）；元数据**完整填齐** ⇒ MCP 工具与本仓工具**同权受治理**：
   - `inputSchema` ⇒ 直接映射为 `ToolMetadata::input_schema` ⇒ **schema 校验生效**；
   - MCP **工具注解**（readOnlyHint / destructiveHint / idempotentHint / openWorldHint）⇒ **1:1** 映射到
     本仓既有 4 注解（`execution_policy.h:106-117` 已声明「语义对齐 MCP tool annotations」⇒ **无需新字段**）；
   - server 级 `exposure` ⇒ 写入 `ToolMetadata::exposure` ⇒ 复用 1.4 的分档 / 按名激活 / hidden 闸口；
   - server 级 `timeout` ⇒ 写入 `ToolMetadata::timeout_ms`。
   ⇒ 审批 / hook / 审计 / 截断**全部自动生效**（因为它们本来就走 `ToolCoordinator` 管道）。
4. **配置**：`~/.hydraforge/mcp.json`（**全局**；先例 = `~/.hydraforge/tools.json` 的加载器
   `src/common/tools/tool_exposure_policy_file.cpp`）。项目级 `.hydraforge/mcp.json` 属 **4.4**。
5. **启动期并发拉取** `tools/list`：**慢 server 不阻塞主流程**（未就绪的 server 其工具**不可见**，
   就绪后出现）—— 不做「先返回再补注册」的半吊子。
6. **结果转换**：MCP `tools/call` 的响应 ⇒ 本仓工具结果（文本内容拼接；非文本内容本期**只取 text**
   并记 WARN；`isError` ⇒ 工具失败）。

## Non-goals

- **legacy SSE transport**、**MCP server**（ADR-0076 保持 Proposed）。
- **resources / prompts / sampling / elicitation / roots**：本期**只做 tools**（能力声明里也只声明 tools）。
- **项目级配置**（4.4，依赖项目信任）。
- **不**新建工具治理通道：MCP 工具**进既有 `IToolRegistry`**，不另立一套审批 / 审计 / 截断。
- **不**改 `ILLMProvider` / `IToolRegistry` 的接口签名（只用既有 `register_tool_function` + metadata）。

## Acceptance

- 接一个公开 MCP server（stdio）⇒ `tools/list` 成功 ⇒ 工具**注册进宿主工具表**；
- 模型调用 `mcp__server__tool` 成功 ⇒ 结果进上下文；
- 慢 server **不阻塞**主流程（其工具晚到，其它工具照常可用）；
- 工具名冲突/超长 ⇒ hash 后缀**稳定且可复现**；
- **MCP 工具受同一套治理**：schema 违规被拦、危险注解触发审批、hook 能改参、审计事件带注解；
- 非文本内容 / 协议错误 / transport 失败 ⇒ **可读失败**，不崩宿主。

## Capabilities

- 外部工具生态接入；治理管道对外部工具同样生效。

## Impact

- **改动面**：新增 `src/common/mcp/`（client / transport / config / 工具映射）；
  `src/common/tools/registry.*`（只读，不改签名）；宿主装配（demo `main.cpp` 的**宿主拥有**区，
  同 ADR-0069 §8.1 的 hook / extension registry 模式）；配置加载器一个。
- **风险**：① MCP 规范演进 ⇒ **锁定一个版本** + 明确不支持项（design D2）；
  ② 外部 server 不可信 ⇒ 工具必须**按不可信对待**（注解驱动审批收紧）；
  ③ 本仓工具参数接口是 `map<string,string>` ⇒ **结构化参数需还原为 JSON**（design D6）；
  ④ stdio server 可能**永不返回** ⇒ 超时 + 熔断（design D5）。
- **估时**：≈5 天（roadmap 4.1 = 5 天），分 5 个 TDD 批次。
- **依赖**：工具管道（ADR-0091 V2 已在）、暴露度策略（1.4 已在）。**不依赖** 4.3 / 项目信任。
