# coding-agent-mcp-client

**优先级**: 🟢 P2 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §E42
**阶段**: pi-alignment P4（4.1 + 4.4） | **分类**: ecosystem | **类型**: feature
**主题**: MCP client（stdio + Streamable HTTP），工具进入统一工具管道
**Baseline items**: #42（全局配置；项目级配置在 4.4，依赖项目信任）

## Status: ✅ SHIPPED（2026-12-08 全部收口）

**Baseline #42 = ✅**（两段都落地并归档）：
- **全局段**（Phase 4.1，`archive/2026-12-05-phase4-mcp-client/`）：`~/.hydraforge/mcp.json`
  + 两种 transport + 握手/版本协商（只认 `2025-11-25`）+ `tools/list`（分页/游标去重/页数上限）
  + `mcp__<server>__<tool>` 命名 + 注册进宿主 `IToolRegistry` + 启动期并发拉取 + 全局预算；
- **项目级段**（Phase 4.4，`archive/2026-12-08-phase4-mcp-project-config/`）：
  `<项目根>/.hydraforge/mcp.json` —— **仅在项目被信任时加载**（复用 4.3 的**同一次**决策）；
  合并 = **同名项目级整条覆盖** + 异名并集 + 被取代的名字**点名打印**；
  项目级相对 `command` / `cwd` 按**项目根**解析；未信任 ⇒ 不加载也不解析 + 响亮告警；
  项目级损坏 ⇒ 只降级项目级。

⇒ 覆盖率：**65.5/81 = 80.9% / O1 60**（as-built §三，唯一权威）⇒ **Phase 4 出口两门同时达线**。

**守卫**：`test_mcp_config` / `test_mcp_protocol` / `test_mcp_stdio_transport` / `test_mcp_http_transport`
/ `test_mcp_tool_registry` / `test_mcp_tool_call` / `test_mcp_startup_concurrency` / `test_mcp_host_e2e`
（4.1 的 8 binary）+ `test_mcp_project_config`（core 8 cases）+ `test_mcp_project_config_e2e`
（真进程 5 cases）；负向对照 5 条实测变红（同名不覆盖 / `cwd` 缺省 / `command` 不归一 /
未信任也加载 / 覆盖诊断去掉）。critic 第 1 轮 **APPROVE_WITH_CONDITIONS / 0 BLOCKER**，
4 SHOULD_FIX + 3 NITS 当批全处置（报告 `.rddf/reviews/2026-12-08-phase4-mcp-project-config-arch-review.md`）。

⚠️ **仍未做**（属提案自带的**显式不做清单**，不影响 #42 判定）：resources / prompts / sampling /
elicitation 主题、legacy HTTP+SSE transport、GET 监听 / DELETE 终止、「可信 server」标记、
资源工具（`list_mcp_resources` / `read_mcp_resource`）。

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

> 逐条**带证据**才勾（先例：2026-10-06 C4 deferred ack / 2026-10-15 Case 4 descope）。
> 无证据的 AC 一律不勾、Status 不写 SHIPPED。

- [x] 接一个公开 MCP server（stdio），`tools/list` 拉取成功并注册。
      ⚠️ **等价替代（已降级，不是原样达成）**：本环境**无外网**（AGENTS.md §NOTES
      「sandbox bash 网络限制：curl/wget 无外网」）⇒ 无法接**公开** server。
      替代证据 = **真子进程 + 真管道**的本地假 server fixture
      （`tests/support/mcp_fake_server.cpp`，走 posix_spawn，不是 fake transport）：
      `test_mcp_stdio_transport`（18 cases，含 handshake / 分页 / env / cwd / 超时 / EOF）、
      `test_mcp_startup_concurrency`（真 stdio server 拉取并注册进宿主表）。
      ⇒ 协议交互、帧格式、注册链路都是真的；**唯一没验的是公网 TLS/代理与真实第三方 server 的行为差异**。
- [x] 模型调用 `mcp__server__tool` 成功，结果进上下文。
      ⇒ **宿主级 e2e**（不是客户端级）：`examples/pdk_chat_demo/tests/test_mcp_host_e2e.cpp`
      的 AC-2 用例 —— AgentHarness turn 体 + 真 stdio 假 server + 自建放行型审批门，
      断言第 2 次 provider 请求的上下文里出现 `role:"tool"` 回填、`ok=true`，
      且按结构剥两层信封后 `value` 仍是 JSON 整数。
      ⚠️ 这条**原先没有对应任务**（交接 §五 点名「最容易被 T5.4 的客户端级绿勾掉」）
      ⇒ 已补为 `tasks.md` T6.5。
- [x] server 超时不阻塞主流程（其他工具仍可用）。
      ⇒ `test_mcp_startup_concurrency`：两个各需 ~2s 的 server 在 3500ms 全局预算下
      **都**就绪（串行实现必被截断 —— 探针 P69 靠这条转红）；三个 `--silent` server 在
      800ms 预算下整体被压住；`--slow-list` server 的工具**不出现在声明集**。
- [x] 工具名冲突时 hash 后缀稳定且可复现。
      ⇒ `test_mcp_tool_registry` 的 naming 组：同输入两次同结果、只有 tool 不同 ⇒ hash 不同、
      `("a_b","c")` 与 `("a","b_c")` 不塌缩（hash 输入是清洗前原值 + `\0` 分隔）、
      批内同名 ⇒ 一组全加 hash（**顺序无关**，探针 P47）、撞既有工具 ⇒ 可读拒绝不覆盖。
- [x] 审批策略对 MCP 工具生效（危险注解触发询问）。
      ⇒ 两处**自建拒绝型**证据（没有改 demo 的 auto-approve，那属未授权行为变更）：
      ① `test_mcp_tool_registry` T4.6⑤：拒绝型 `CoordinatorBackend` ⇒ MCP handler
      **一次都没被调用**；「无 gate」同样默认拒绝（`kModelOnly` 的 fail-closed 凭证）；
      ② `test_mcp_host_e2e` AC-5：拒绝型门 ⇒ server 侧**原始字节**日志里没有 `tools/call`
      （有 `initialize` ⇒ 证明这条证据不是空的），且放行型门下 gate 被问到过 1 次。
      ⚠️ 「询问」= **审批门被征询**。真正的交互式询问 UI 属 **D4（未签批）**范围 ⇒ 本提案不做。

## 已知边界（本批显式不做，不是遗漏）

- **项目级 `.hydraforge/mcp.json`** ⇒ 属 **4.4**，依赖 4.3 的项目信任（#60/#61 被 D4 门禁挡住）。
- resources / prompts / sampling / elicitation / roots：客户端能力声明为**空**。
- legacy HTTP+SSE transport、GET 监听 / DELETE 终止。
- 「可信 server」标记（可让 `readOnlyHint` 免审批）⇒ 外部 MCP 工具一律走审批门。
- HTTP 响应按**整块**读取：合规 server 回完本次响应会结束 SSE 流；长期挂流会走
  read timeout 给可读错误（真·增量 SSE 属后续项）。
- `map<string,string>` 已丢类型信息 ⇒ `"42"` 是整数还是字符串在该层**无法判定**，
  按 design D6 原文逐值 parse；要判对需按 `inputSchema` 定档（后续项）。
- design **D4.2 的 title 优先**：有 `title` 的 server 不会把长 `description` 下发给模型。
  本批**照设计实现并用测试钉住**，同时登记为**待作者裁决的可疑点**（未自行改设计）。
- **demo 路径上 MCP 工具今天会被默认拒绝**：demo 注入的是空审批门 + MCP 一律 `kModelOnly`。
  本批不改审批门策略（D4 未签批），改为在启动输出里明说。

## Capabilities

- 外部工具生态接入。
- 与既有插件工具同权治理。

## Impact

- **改动面**：新增 `pdk/mcp_client`（或 `src/common/mcp`）、`ToolRegistry`、配置加载。
- **风险**：MCP 协议版本演进；先锁定一个版本 + 明确不支持项。
- **估时**：6 天。
- **依赖**：`coding-agent-tool-protocol`（工具管道）、`coding-agent-tool-discovery-tiering`（server 级 exposure）；**项目级配置依赖 `coding-agent-session-ux-trust` 的项目信任 → 排在其后（路线图 4.4）**，全局配置不依赖信任。

## Phase 4.1 收口说明（2026-12-05，全局部分已 ship）

- **已落地**：AC-1..AC-5 逐条有证据（见上；AC-1 是**本地假 server 等价替代**，已显式降级）。
  OpenSpec change `2026-12-04-phase4-mcp-client` → 归档 `archive/2026-12-05-phase4-mcp-client/`。
- **未落地**：`What Changes` 第 4 项的**项目级** `.hydraforge/mcp.json` ⇒ 属 **4.4**
  （依赖 4.3 项目信任，而 4.3 的 #60/#61/#64 等 **D4 签批**）；
  第 6 项「资源工具（可选）」本期**不做**（客户端能力声明为空）。
- **Baseline #42 因此记 🟡 而非 ✅**（as-built §三.2 与 §四.1 同步）。
- 守卫合计：**8 个测试 binary / 122 cases / 703 断言**（逐个实测累加，非估算）
  + 72 次负向探针拦住（另 1 次如实记为**不可探**）+ TSan 定向 8 binary **0 warning**。
