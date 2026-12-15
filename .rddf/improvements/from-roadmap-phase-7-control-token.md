# from-roadmap-phase-7-control-token

## Status: ⏸ GATED by ADR-0076 翻牌（+ 服务化路线未决，2026-12-15）

> 历史说明：GATED by Phase 7a 不启动 (2026-09-02, 3/6 FAIL) — 2026-09-02 cleanup.
> Phase 7a 启动条件 C1+C2+C5 FAIL. 鉴权层依赖 stdio MCP server 启动.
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


**优先级**: P0 | **来源**: from-roadmap (phase-7/control-token)
**阶段**: phase-7 | **分类**: control-token
**类型**: feature
**主题**: 静态token；Bearer鉴权；0600权限

## 架构依据

ADR-0079 Control Plane 启动条件 `control-token` 要求静态 token 鉴权机制落地：

- MCP 协议本身无鉴权层，需 host-side 鉴权（Bearer / X-MCP-Token）。
- pi-agent 借鉴路径 §七 P0.3：control plane 必须有最小鉴权防滥用。
- 0o600 文件权限是 Linux 上 token 文件的标准做法（curl、ssh 沿用）。

## 范围

- **In Scope**:
  - `pdk_chat_demo` 启动 `--mcp-token-file <path>` flag，加载 token 后置 0600 权限校验。
  - `McpStdioTransport` 接收 `Authorization: Bearer <token>` 或 `X-MCP-Token: <token>` header 时与本地 token 字符串匹配。
  - token 不匹配返回 JSON-RPC 2.0 `error.code = -32001`（自定义 Unauthorized）。
  - token 文件缺失或权限 > 0600 启动失败（exit code 非零 + stderr 明确）。
  - token 字符串内存比较使用 constant-time（防御 timing attack）。
  - 4 个测试：合法 token 匹配 / 错误 token 拒绝 / token 文件权限错误 / constant-time 比较验证。
- **Out of Scope**:
  - OAuth / OIDC 鉴权（无需求，留独立 follow-up）。
  - token 刷新 / 撤销（静态 token 模式无）。
  - 进程间 token 传递（依赖 stdio transport 假设同机可信）。

## 关键场景

- GIVEN token 文件含 `secret-abc123` 且权限 0600
  WHEN 外部 client 在 `Authorization: Bearer secret-abc123` 头中传递
  THEN MCP stdio server 接受请求，正常执行。

- GIVEN 同上 token 文件
  WHEN client 发送 `Authorization: Bearer wrong-token`
  THEN server 返回 JSON-RPC error `-32001 Unauthorized，不进入 handler。

- GIVEN token 文件权限 0644
  WHEN pdk_chat_demo 启动加载
  THEN stderr 输出 `ERROR: token file permissions too loose (expect 0600, got 0644)` 并以 exit code 78（EX_CONFIG）退出。

- GIVEN 缺失 `--mcp-token-file` flag
  WHEN 启动
  THEN 走无鉴权路径（mcp server 仅本地 socket，依赖 0600 隐式信任）。

## 技术约束

- MUST 权限校验严格 0600（不允许其他任何 setuid bit 残留）。
- MUST constant-time 比较（防御 timing attack），禁止 `==` 或 `strcmp`。
- MUST token 字符串不写入日志或 bus 事件（防御 secret 泄露）。
- MUST token 文件路径解析支持相对/绝对路径，相对路径相对 cwd。
- MUST NOT 在 stderr 打印 token 内容（仅打印 mask `***` 形态）。

## 验收标准

- 4 类测试全部通过（合法 / 错误 / 权限 / constant-time）。
- token 不出现在 log 文件、stderr、bus 事件。
- pdk_chat_demo `--mcp-token-file` 启动 flag 注册并生效。
- ctest 全量零回归。
- 阻塞 phase-7 启动评估 `control-token` 项 ✅。\n\n## Status: ⏸ GATED by Phase 7a 不启动 (2026-09-02, 3/6 FAIL)\n\n**Status 段补全** (per Pattern #10 hygiene):\n\n**5-维判定**:\n- 维度 1: header GATED 已标注\n- 维度 2: 无 archive\n- 维度 3: 911d19f 命中\n- 维度 4: 关联 ADR-0079\n- 维度 5: 6c-control-plane-eval C2 实证\n\n**判定结论**: ⏸ GATED (Phase 7a 不启动 → 7b 阻塞 → 本提案保留作 Phase 7+ 启动时设计意图参考)\n\n**Pattern 沉淀**: 7 个 Phase 7 control-* 提案头注 GATED + ## Status 段标准化批量补全中.
