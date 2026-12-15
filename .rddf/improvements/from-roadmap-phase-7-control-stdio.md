# from-roadmap-phase-7-control-stdio

## Status: ⏸ GATED by ADR-0076 翻牌（+ 服务化路线未决，2026-12-15）

> 历史说明：GATED by Phase 7a 不启动 (2026-09-02, 3/6 FAIL) — 2026-09-02 cleanup.
> Phase 7a 启动条件 C1+C2+C5 FAIL (AgentForge 1-agent / Solo Dev 27h/周 / Evidence Gate Conditional).
> 复评时机: Sprint 25+ U4 (AgentForge 第 2 agent) 完成后.
> 详见 `proposal-suggestions.md` §3.3.
> ⚠️ **本块的「复评时机」已达成**（Sprint 25+ U4 于 2026-09-03 ship）⇒ 本次复评结论见下。

> **2026-12-15 复评：暂缓理由改写** —— 原理由「Phase 7a 3/6 FAIL（2026-09-02）」**已失效**
> （C1 2026-09-03 ✅ / C5 2026-12-11 ✅ ⇒ 现 **5/6 PASS**；唯一 FAIL 是 C2 Solo Dev 容量，
> 外部约束且 `--relaxed` 下非阻塞 ⇒ `scripts/control-plane-eval.py --dry-run --relaxed`
> 判定 = `Conditional`、exit 0）。
>
> 真正的阻塞是**架构面**的，不是门禁数字：
> ① **ADR-0076（DSL Engine as MCP Server）仍是 🔍 Proposed** —— 其 ship 门槛写的是
>    「AgentForge ≥ Sprint 25 milestone（**已达成**）+ Solo Dev 容量 ≥2 人（**未达成**）」；
> ② 本组要做的是 **MCP server 方向**（把引擎变成可被外部驱动的服务）⇒ 与 ADR-0050
>    「Phase 6 服务化（Candidate B）结构性暂缓」是同一件事的两种说法 ⇒ **服务化路线未决**。
>
> ⚠️ 现状核对（2026-12-15 实测）：核心**只有 MCP client**（`src/common/mcp/*`，已 ship），
> **server 侧完全未实现**（无 `src/modules/control`、无 `pdk/mcp_stdio_server`；
> JSON-RPC 在核心里只作为 client 的帧/错误格式出现）⇒ 本组**不是**已 ship 能力的重复。
>
> **复评触发条件**（二者满足即可启动）：① ADR-0076 由 Proposed 翻牌（oracle → critic 双审）；
> ② 作者裁定服务化路线（Phase 6 Candidate B 是否启动）。


**优先级**: P0 | **来源**: from-roadmap (phase-7/control-stdio)
**阶段**: phase-7 | **分类**: control-stdio
**类型**: feature
**主题**: JSON-RPC 2.0；stdio transport

## 架构依据

ADR-0079 (Control Plane / MCP) 在 Phase 7 启动条件满足后激活。本提案是 phase-7/control-stdio 分类的实施载体：

- MCP（Model Context Protocol）stdio transport 是 pi-agent 借鉴路径 §三 Phase 7 Control Plane 的入口。
- 当前 `pdk_chat_demo` 仅支持进程内 loop_agent，外部 MCP 客户端/服务端双向通信未实现。
- JSON-RPC 2.0 是 MCP 协议层基础（与 LSP 同源），stdio transport 是 MCP 0 默认传输（最高优先级）。
- 与现有 `IInteractionBus` 完全解耦：MCP 是外部边界抽象，Bus 是进程内事件抽象。

## 范围

- **In Scope**:
  - `include/agenticdsl/contract/imcp_transport.h` L3 契约：stdio transport interface (read_frame / write_frame / poll events)
  - `include/agenticdsl/contract/ijsonrpc.h` JSON-RPC 2.0 最小实现（request/response/notification/error 编码与解析）
  - `src/modules/control/mcp_stdio_transport.cpp` stdio transport（fork + pipe + JSON-RPC 帧）
  - `pdk/mcp_stdio_server/` plugin：1 个演示用 stdio MCP server（暴露 `mcp/echo` + `mcp/time`）
  - JSON-RPC 2.0 framing 测试（错误帧、超大帧、UTF-8）
  - stdio transport 父子进程 fork 测试 + EOF 检测测试
  - 与现有 `IInteractionBus` 解耦测试（同一消息经 MCP 转 Bus 0 副作用）
- **Out of Scope**:
  - HTTP+SSE transport（→ control-http-sse Phase 7c descoped）
  - 鉴权（→ control-token）
  - tools/list / tools/call 实际暴露（→ control-tools）
  - resources/* prompts/*（→ control-resources / control-prompts Phase 7b）
  - MCP 客户端拉取外部 server 工具（→ control-client）

## 关键场景

- GIVEN pdk_chat_demo 启动 MCP stdio server（plugin 加载）
  WHEN 外部进程 stdin 写入合法 JSON-RPC 2.0 `initialize` 请求
  THEN server 在 stdout 返回 `result.capabilities` 与 protocolVersion，握手完成。

- GIVEN 握手后外部进程发送 `tools/call`（method）
  WHEN server 解析请求
  THEN 经 ToolCoordinator.call_tool 路径执行，返回 JSON-RPC 2.0 `result` 或 `error`。

- GIVEN 父子进程 stdin/stdout 关闭
  WHEN EOF 事件触发
  THEN server 走有序清理路径（无 SIGSEGV，依赖 fix-tool-registry-signal-handler-shutdown ship 模式）。

- GIVEN 非法 JSON 输入或超大帧
  WHEN transport 解析
  THEN 返回 JSON-RPC `ParseError`(-32700) 不进入 MCP handler。

## 技术约束

- MUST MCP stdio transport 使用 pipe + 双进程（fork + execve），禁止单进程直连外部 stdin（stdin 冲突）。
- MUST JSON-RPC 2.0 framing 严格遵循规范（Content-Length header + UTF-8 body + \r\n 分隔）。
- MUST 与 `IInteractionBus` 解耦：MCP 消息不进 bus，bus 事件不进 MCP（独立传输层）。
- MUST fork 后进程顺序：MCP server fork → 子进程初始化 → 子进程 exec，避免 Init 状态泄漏到父进程。
- MUST ASan / TSan 全量零回归（pipe 双进程交互无 data race）。
- MUST NOT 引入第二套事件总线或第二套 tool 执行路径。

## 验收标准

- 1 个 MCP stdio server plugin ship（含 2 个演示工具）。
- JSON-RPC 2.0 framing 单元测试通过（合法帧 / 非法帧 / 超大帧 / UTF-8 边界）。
- stdio transport 父子进程 fork + EOF 测试通过。
- 与 IInteractionBus 解耦测试通过（消息不交叉）。
- ctest 全量零回归（pre-existing 失败保持不变）。
- 阻塞 phase-7 启动评估 `control-stdio` 项 ✅（4 项启动条件之一）。\n\n## Status: ⏸ GATED by Phase 7a 不启动 (2026-09-02, 3/6 FAIL)\n\n**Status 段补全** (per Pattern #10 hygiene):\n\n**5-维判定**:\n- 维度 1: header GATED 已标注\n- 维度 2: 无 archive\n- 维度 3: 911d19f 命中\n- 维度 4: 关联 ADR-0079\n- 维度 5: 6c-control-plane-eval C2 实证\n\n**判定结论**: ⏸ GATED (Phase 7a 不启动 → 7b 阻塞 → 本提案保留作 Phase 7+ 启动时设计意图参考)\n\n**Pattern 沉淀**: 7 个 Phase 7 control-* 提案头注 GATED + ## Status 段标准化批量补全中.
