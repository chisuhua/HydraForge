# from-roadmap-phase-7-control-tools

## Status: ⏸ GATED by ADR-0076 翻牌（+ 服务化路线未决，2026-12-15）

> 历史说明：GATED by Phase 7a 不启动 (2026-09-02, 3/6 FAIL) — 2026-09-02 cleanup.
> MCP tools schema 依赖 Phase 7a 启动.
> 复评时机: Sprint 25+ U4 完成后.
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


**优先级**: P0 | **来源**: from-roadmap (phase-7/control-tools)
**阶段**: phase-7 | **分类**: control-tools
**类型**: feature
**主题**: tools/list；tools/call；inputSchema零转换

## 架构依据

ADR-0079 Control Plane 启动条件 `control-tools` 要求 MCP tools/* 暴露就绪：

- MCP 协议核心是 `tools/list` 与 `tools/call` 两方法，是客户端调用 server 能力的主路径。
- 现有 `IInteractionBus` + `IToolRegistry` 已形成完整工具执行栈，MCP 仅是协议适配层。
- ADR-0073 Tool JSON Schema 已 ship（Phase 6b 部分 ship / Phase 6c C8 提前 ship），inputSchema 是 MCP 协议层契约。
- "零转换"指 MCP JSON Schema 与 DECLARE_TOOL V3 自动生成的 inputSchema 字节级一致（不重写、不翻译）。

## 范围

- **In Scope**:
  - `pdk/mcp_stdio_server/` 注册 MCP `tools/list` 与 `tools/call` 方法。
  - `tools/list` 返回 `IInteractionBus::list_tools()` 的所有注册工具 + 各自 inputSchema（从 `IToolRegistry` 读）。
  - `tools/call` 接收 method=`tools/call` params={name, arguments}，经 ToolCoordinator.execute 路径调用（layer check + ApprovalHandler + adr-0069 hooks 全程生效）。
  - inputSchema 零转换：DECLARE_TOOL V3 自动生成的 JSON Schema 直接作为 MCP inputSchema 返回，禁止二次构造。
  - 4 类测试：tools/list 返回正确数 / tools/call 调用成功 / tools/call 参数校验失败（schema 不符） / ToolCoordinator 治理路径生效。
- **Out of Scope**:
  - resources/* / prompts/* 暴露（→ control-resources / control-prompts Phase 7b）。
  - tool output schema 强制（ADR-0073 D3 仍 defer）。
  - tool streaming 响应（依赖 MCP streaming extension，留独立 follow-up）。
  - external client 拉取外部 server 工具（→ control-client）。

## 关键场景

- GIVEN pdk_chat_demo 启动 + 注册 3 个工具（shell/exec, fs/read, fs/write）
  WHEN 外部 MCP client 发送 `tools/list`
  THEN 返回 3 个 tool description，每个含 name + description + inputSchema（与 DECLARE_TOOL 一致）。

- GIVEN 同上 + 外部 client 发送 `tools/call` name=`shell/exec` arguments=`{"cmd": "echo hi"}`
  WHEN MCP server 处理
  THEN 经 ToolCoordinator.execute 路径调用（layer check + ApprovalHandler + hooks），返回 `result.content`。

- GIVEN 外部 client 发送 `tools/call` arguments 不符 inputSchema
  WHEN server 校验
  THEN 返回 JSON-RPC error `-32602 Invalid params`（无调用进入 ToolCoordinator）。

- GIVEN `shell/*` 工具被 layer check 拒绝（来自 Cognitive 层）
  WHEN 外部调用
  THEN 返回 JSON-RPC error `-32002 Permission denied`，不暴露工具存在性。

## 技术约束

- MUST inputSchema 零转换（直接从 `IToolRegistry::get_tool_metadata(name).input_schema` 透传，禁止 JSON 重写）。
- MUST tools/call 全程经 ToolCoordinator 治理路径，禁止绕过 ApprovalHandler。
- MUST tools/list 输出不暴露 layer=internal 的工具（避免信息泄露）。
- MUST NOT 在 MCP 层重复实现 tool 注册逻辑（复用现有 IToolRegistry 单源）。
- MUST 工具调用结果以 MCP `content` 数组形式返回（text/image/resource），禁止自定义返回结构。

## 验收标准

- tools/list 返回 ≥ 3 个工具，inputSchema 字节级等于 DECLARE_TOOL 生成。
- tools/call 调用成功路径 + 失败路径（参数错误 / layer 拒绝）测试通过。
- ToolCoordinator 治理路径验证（layer check + ApprovalHandler 触发计数）。
- ctest 全量零回归。
- 阻塞 phase-7 启动评估 `control-tools` 项 ✅。\n\n## Status: ⏸ GATED by Phase 7a 不启动 (2026-09-02, 3/6 FAIL)\n\n**Status 段补全** (per Pattern #10 hygiene):\n\n**5-维判定**:\n- 维度 1: header GATED 已标注\n- 维度 2: 无 archive\n- 维度 3: 911d19f 命中\n- 维度 4: 关联 ADR-0079\n- 维度 5: 6c-control-plane-eval C2 实证\n\n**判定结论**: ⏸ GATED (Phase 7a 不启动 → 7b 阻塞 → 本提案保留作 Phase 7+ 启动时设计意图参考)\n\n**Pattern 沉淀**: 7 个 Phase 7 control-* 提案头注 GATED + ## Status 段标准化批量补全中.
