# 任务 — Phase 4.1：MCP 客户端

> **TDD 5 步**：每批次 = ① 写失败用例（RED）② 最小实现（GREEN）③ 回归 ④ 守卫补齐 ⑤ commit。
> **协议口径**：规范修订 `2025-11-25`（只支持该修订）｜ 协议细节见 design D2 / D3（**逐条有规范出处**）。

## Phase 1：配置与协议骨架（core，`src/common/mcp/`）

- [ ] T1.1 `McpServerConfig{ name, enabled, transport(stdio|http), command/args/env/cwd 或 url/headers,
      timeout_ms, exposure }` + `McpConfig{ servers[] }` 解析（nlohmann json）
- [ ] T1.2 **配置加载器**：`~/.hydraforge/mcp.json`（先例 = `src/common/tools/tool_exposure_policy_file.cpp`
      的 `default_tool_exposure_policy_path()` + `load_tool_exposure_policy_file()` 形态）
      ⇒ 文件不存在 ⇒ **空配置、零影响**（不报错）；JSON 损坏 ⇒ 可读错误
- [ ] T1.3 `McpTransport` 抽象（`send(json)` / `receive()` / `close()`）+ `McpClient`（协议解析 + 握手 + 请求 id）
- [ ] T1.4 握手：`initialize`（`params.protocolVersion="2025-11-25"` / `capabilities={}` / `clientInfo`）
      → 校验响应 `protocolVersion` ∈ 支持集，否则**可读失败**
      → 发 `notifications/initialized`
- [ ] T1.5 守卫：`tests/test_mcp_protocol.cpp`（新增）——
      ① 握手序列正确（**顺序**断言：initialize → initialized → tools/list）
      ② 版本不被支持 ⇒ 可读失败且**不发** `tools/list`
      ③ 客户端能力声明为空对象

## Phase 2：stdio transport

- [ ] T2.1 子进程拉起（`posix_spawn` + 管道 ⇒ 先例 `src/modules/skill_interpreter/`）
- [ ] T2.2 **帧格式 = 换行分隔**（每条消息一行、**不得**用长度头分帧；⚠️ 不套 skill_interpreter 的头分帧）
- [ ] T2.3 stderr ⇒ 只当日志（可转发/忽略，**不得**当错误信号）；stdout ⇒ 只允许 MCP 消息
- [ ] T2.4 超时（server 级 `timeout`）与读失败 ⇒ 可读错误（不崩宿主）
- [ ] T2.5 守卫：`tests/test_mcp_stdio_transport.cpp`（新增）——
      ① 发出/收到的消息逐行（断言换行帧）
      ② stderr 有输出时**不**判失败
      ③ server 不回应 ⇒ 超时 ⇒ 可读错误

## Phase 3：Streamable HTTP transport

- [ ] T3.1 单端点 POST；请求头 `Accept: application/json, text/event-stream`；
      body = 单条 JSON-RPC 消息；后续请求带 `Mcp-Session-Id` + `MCP-Protocol-Version: 2025-11-25`
- [ ] T3.2 响应**两种形态**都要支持：`text/event-stream`（SSE）与 `application/json`（单对象）
- [ ] T3.3 session 404 ⇒ **重新握手**；400（缺/错 session id 或协议版本）⇒ 可读错误
- [ ] T3.4 守卫：`tests/test_mcp_http_transport.cpp`（新增）——
      ① 请求头齐备（Accept / session id / protocol version）
      ② SSE 形态能取到响应 ③ JSON 形态能取到响应 ④ 404 ⇒ 重新握手

## Phase 4：工具拉取、命名与注册

- [ ] T4.1 `tools/list` + **分页游标循环**（`nextCursor` ⇒ 必须跟完，否则静默漏工具）
- [ ] T4.2 **命名**：`mcp__<server>__<tool>`；非法字符 → `_`；超长/冲突 ⇒ **稳定可复现**的 hash 后缀
      （取 `server + "\0" + tool` 的短 hash）⇒ 清洗与 hash 均为**纯函数**
- [ ] T4.3 元数据映射：`description`/`title` → description；`inputSchema` → `input_schema`（**必需**）；
      `outputSchema` → `output_schema`；server 级 `exposure` → `exposure`；`timeout` → `timeout_ms`
- [ ] T4.4 **注解按不可信提示处理**（design D4.4）：缺失 `destructiveHint` ⇒ `destructive = true`；
      缺失 `openWorldHint` ⇒ `open_world = true`；`readOnlyHint` 缺失 ⇒ false；
      ⇒ 外部 MCP 工具**默认走审批门**
- [ ] T4.5 注册进**宿主** `IToolRegistry`（`register_tool_function(name, meta, fn)`，`itool_registry.h:134`）
      ⇒ 声明集 / schema 校验 / 审批 / hook / 审计 / 截断**自动生效**（不新造通道）
- [ ] T4.6 守卫：`tests/test_mcp_tool_registry.cpp`（新增）——
      ① 工具出现在宿主工具表 + schema 一致 ② 注解缺失 ⇒ destructive=true（**收紧**）
      ③ 名字超长 ⇒ hash 后缀**可复现**（同输入两次注册同结果）
      ④ 分页两页 ⇒ 工具全注册 ⑤ 工具受审批门约束（拒 ⇒ 未执行）

## Phase 5：调用往返与错误分层

- [ ] T5.1 **参数还原**：宿主给的是字符串形态 ⇒ 逐值 `json::parse` 还原（失败按原字符串）
      ⇒ 结构化参数不被破坏（先例：`itool_registry.h:98-106` 的 type-loss 警告）
- [ ] T5.2 **结果转换**：`content[]` 取 **text 块**拼接；非文本块 ⇒ 忽略 + **WARN**；
      `structuredContent` ⇒ 以 JSON 字符串附在结果尾部
- [ ] T5.3 **错误分层**：工具执行错误（`isError`）⇒ 工具失败 + **原文**（模型可自纠）；
      协议级错误（JSON-RPC error）⇒ 工具失败 + 可读原因；两者都**不崩宿主**
- [ ] T5.4 守卫：`tests/test_mcp_tool_call.cpp`（新增）——
      ① 整数参数到达服务端仍是整数 ② text 块拼接正确 ③ 非文本块被忽略且**有告警**
      ④ `isError` ⇒ 失败 + 含原文 ⑤ 协议错误 ⇒ 可读失败

## Phase 6：装配与启动期并发

- [ ] T6.1 **宿主装配**（demo `main.cpp` 的「宿主拥有」区，同 ADR-0069 §8.1 的 hook / extension registry 模式）：
      读配置 → 起 server → 注册工具 ⇒ 宿主**拥有** MCP client 生命周期
- [ ] T6.2 **启动期并发**拉取（多 server 并发）⇒ **慢 server 不阻塞主流程**；
      未就绪的 server 其工具**不出现**在声明集（不做「先返回再补注册」）
- [ ] T6.3 未配置 / 无 server ⇒ **零影响**（不 spawn、不注册、不报错）
- [ ] T6.4 守卫：`tests/test_mcp_startup_concurrency.cpp`（新增）——
      ① 慢 server 不阻塞正常 server 就绪 ② 未就绪 server 的工具不在声明集 ③ 无配置 ⇒ 零注册

## Phase 7：收口

- [ ] T7.1 门禁：core `ctest -LE must_realllm -j1 -E test_skill_interpreter`（**既有 310 不回归**）
      + examples `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm`（44/44）
      + （并发改动 ⇒ 另跑 **TSan**）
- [ ] T7.2 `openspec validate 2026-12-04-phase4-mcp-client --strict` **实跑** ⇒ 归档（`git add -f`）
- [ ] T7.3 as-built **§三.2 逐条矩阵**更新（#42 状态与证据）+ §三 复算 + §四.1 归属
- [ ] T7.4 improvement `coding-agent-mcp-client` 的 AC 勾选 + Status；
      `gen-improvement-index.py` + `docs/active-status.md` + roadmap §六/§十
- [ ] T7.5 commit（带 `[Reverse Indicator]`）⇒ **push 等作者确认**

## 遗留（**不在本 change 范围**）

- **legacy HTTP+SSE transport**：规范已用 Streamable HTTP **替换**（2024-11-05 那版），兼容指南存在
  ⇒ 本期**不做**。
- **resources / prompts / sampling / elicitation / roots**：2025-11-25 规范里都是**正式能力**
  （server 侧 resources/prompts/logging/completions；client 侧 roots/sampling/elicitation/tasks）
  ⇒ 本期**只做 tools**，客户端能力声明为空。
- **GET 监听 / DELETE 终止**：规范分别是 MAY / SHOULD ⇒ 本期**不做**。
- **项目级 `.hydraforge/mcp.json`**：属 **4.4**（依赖项目信任 ⇒ 依赖 4.3）。
- **MCP server 方向**：ADR-0076（🔍 Proposed，gated）⇒ 本 change **不改**它。
- **「可信 server」标记**（可让 `readOnlyHint` 免审批）：本期**不做** ⇒ 外部 MCP 工具一律走审批门。
