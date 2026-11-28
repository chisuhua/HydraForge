# coding-agent-mcp-client

**优先级**: 🟢 P2 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §E42
**阶段**: pi-alignment P4（4.1 + 4.4） | **分类**: ecosystem | **类型**: feature
**主题**: MCP client（stdio + Streamable HTTP），工具进入统一工具管道
**Baseline items**: #42（全局配置；项目级配置在 4.4，依赖项目信任）

## Status: 🔴 OPEN

## Why

MCP 是当前工具生态的事实标准；HydraForge 零实现（`grep -i mcp` 在 `*.h/*.cpp` 零命中），ADR-0076（MCP server）仍是 Proposed 且被 gated。没有 MCP，coding agent 无法接入外部工具生态。

注意：只做 **client**。ADR-0076 的「DSL Engine as MCP server」不在本提案范围。

## What Changes

1. MCP client：stdio（`command/args/env/cwd`）与 Streamable HTTP（`url/headers`）；不支持 legacy SSE。
2. 工具命名：`mcp__<server>__<tool>`，非法字符替换 + 长名 hash。
3. 工具经统一管道（`ToolCoordinator`）：审批、hook、审计、截断全部生效。
4. 配置：`~/.hydraforge/mcp.json` + 项目 `.hydraforge/mcp.json`（需项目信任，见 `coding-agent-session-ux-trust`）。
5. server 级 `timeout` / `enabled` / `exposure`；启动并发拉取 `tools/list`，首个请求不被慢 server 阻塞。
6. 资源工具（可选）：`list_mcp_resources` / `read_mcp_resource`。

## Acceptance Criteria

- [ ] 接一个公开 MCP server（stdio），`tools/list` 拉取成功并注册。
- [ ] 模型调用 `mcp__server__tool` 成功，结果进上下文。
- [ ] server 超时不阻塞主流程（其他工具仍可用）。
- [ ] 工具名冲突时 hash 后缀稳定且可复现。
- [ ] 审批策略对 MCP 工具生效（危险注解触发询问）。

## Capabilities

- 外部工具生态接入。
- 与既有插件工具同权治理。

## Impact

- **改动面**：新增 `pdk/mcp_client`（或 `src/common/mcp`）、`ToolRegistry`、配置加载。
- **风险**：MCP 协议版本演进；先锁定一个版本 + 明确不支持项。
- **估时**：6 天。
- **依赖**：`coding-agent-tool-protocol`（工具管道）、`coding-agent-tool-discovery-tiering`（server 级 exposure）；**项目级配置依赖 `coding-agent-session-ux-trust` 的项目信任 → 排在其后（路线图 4.4）**，全局配置不依赖信任。
