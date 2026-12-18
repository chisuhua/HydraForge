# Chat Agent CLI 使用指南（`pdk_chat_demo`）

> **适用对象**：想跑起来、想接自动化、或要把本仓当库嵌入的开发者。
> **事实源**：本文的每个参数与行为都在 `examples/pdk_chat_demo/{main.cpp,cli_args_parser.cpp,cli_options.h}`
> 有落点；`--help` 的文案由代码生成（不是手写）。**两者不一致时以代码为准**，并回来订正本文。
> **不覆盖**：MCP 配置（见 [`../specs/mcp-client.md`](../specs/mcp-client.md)）、
> 工具暴露度（见 [`../specs/tool-exposure-and-annotations.md`](../specs/tool-exposure-and-annotations.md)）。

---

## 一、先跑起来

```bash
# 零依赖（无网络）：CI 与首次验证都该先跑这个
./build/examples/pdk_chat_demo/pdk_chat_demo --mock

# 真实 LLM（需环境变量；模型名见下方"陷阱"）
export DEEPSEEK_API_KEY=sk-...
./build/examples/pdk_chat_demo/pdk_chat_demo --print "把所有 TODO 列出来"
```

**构建**：`cmake -S . -B build -DAGENTICDSL_BUILD_TESTS=ON && cmake --build build -j`。
产物在 `build/examples/pdk_chat_demo/pdk_chat_demo`。

---

## 二、参数表

> 全部参数（`--help` 实测 18 项）：`--mock` `--session` `--print` `--provider` `--mode`
> `--fork` `--name` `--system-prompt` `--append-system-prompt` `--allow-training-capture`
> `--tools` `--no-tools` `--transcript` `--no-context-files` `--trust` `--yolo` `--enable-streaming` `--help`

| 参数 | 值 | 作用 |
|---|---|---|
| `--mock` | — | 用 `MockLLMProvider`，**不发网络请求** |
| `--session <ID>` | session id | 加载已持久化的会话（恢复上下文） |
| `--print` | — | 一次性执行，只打印最终 assistant 文本（等价 `--mode print`） |
| `--provider <NAME>` | `deepseek` / `openai` / `anthropic` / `mock` | 覆盖 `config.json` 的 `agent.provider` |
| `--mode <NAME>` | `interactive` / `print` / `json` / `rpc` | 输出模式，见 §三 |
| `--fork <NODE_ID>` | 节点 id | 启动时从该节点派生**新会话** |
| `--name <NAME>` | 名称 | 为**新**会话持久化人类可读名（`--session` 加载既有会话时忽略） |
| `--system-prompt <TEXT>` | 文本 | **替换**默认 system prompt |
| `--append-system-prompt <TEXT>` | 文本 | 在默认 system prompt **之后追加**（以一个换行分隔） |
| `--allow-training-capture` | — | 开启 Training 模式的蒸馏捕获（**需真实 LLM**，mock 下被拒） |
| `--tools <LIST>` | 逗号分隔 | 工具**白名单**（覆盖 `config.json` 的 `agent.tools`） |
| `--no-tools <LIST>` | 逗号分隔 | 工具**排除名单**（名字或前缀，前缀以 `*` 结尾） |
| `--transcript` | — | 写会话 transcript 到 `<persist_dir>/transcripts/` |
| `--no-context-files` | — | 不读 `AGENTS.md` / `SYSTEM.md` / `APPEND_SYSTEM.md` 进 system prompt |
| `--trust <trusted\|untrusted>` | `trusted` / `untrusted` | 显式信任 / 不信任当前项目（跳过已存决策查找）。**非法值 fail-fast**（退出码 1） |
| `--yolo` | — | 跳过危险工具的审批询问（**显式逃生口，默认关**） |
| `--enable-streaming` | — | 显式 opt-in 流式桥接（**默认关** ⇒ 行为逐字不变）；见下方「流式工具轮」 |

### 流式工具轮（`--enable-streaming`）

`TurnProviderAdapter` 的流式桥接默认关闭；开启后带 `tools` 的轮次在 provider 宣告
`ModelCapability::ToolUseStreaming` 且装饰链 forwarding 完整时走流式（文本增量 + 工具调用聚合）。

```bash
./build/examples/pdk_chat_demo/pdk_chat_demo --enable-streaming --print "查一下 TODO"
```

SDK 侧构造方式：

```cpp
auto adapter = std::make_shared<agenticdsl::TurnProviderAdapter>(
    *engine->get_llm_provider(), /*enable_streaming=*/true);
```

⚠️ **预算口径提示**：开启流式后，工具轮暂按 `max_tokens` 扣减预算
（`CostTrackingDecorator::TrackingStream` 的既有口径），而非实际用量；
该口径不在本 change 修正范围内。

---

## 三、四种 `--mode`

**默认值由 stdin 是否 TTY 决定**（`resolve_cli_mode(..., isatty(STDIN_FILENO))`）：
TTY ⇒ `interactive`；非 TTY ⇒ `print`（与 Pi 的「非 TTY 自动降级」一致）。

| mode | stdout 内容 | 适用 |
|---|---|---|
| `interactive` | 人类可读的事件流 + 提示符 | 终端交互 |
| `print` | **只有**最终 assistant 文本 | 脚本一次性调用 |
| `json` | **严格 JSONL 协议**（一行一个对象） | 程序化消费 |
| `rpc` | 请求-响应 + 事件流（带 `id` 关联） | 长驻进程 / IDE 集成 |

⚠️ **非 `interactive` 模式下，诊断输出被重定向到 stderr**
（`if (!interactive_mode) std::cout.rdbuf(std::cerr.rdbuf())`）⇒ `print`/`json`/`rpc` 的 stdout 可安全用于管道。

### `--mode json`

每行一个 JSON 对象，每行都带 `seq`（单调递增）与 `ts_ms`（epoch 毫秒）。
assistant 文本**只以 `message_update` 的 `delta` 出现**（只带增量，从不重发全文）。

**流式 token（harness 路径）**：当 `ITurnProvider` 实现 `generate_stream()` 时（默认实现返回
`false` = 不支持），harness 对每个增量发总线事件 `harness.token.delta`
（payload：`turn` / `index` / `delta`，带 `session_id`）；`message_update` 仍是 delta-only（增量文本，
不重发全文）。非流式 provider（默认）行为逐字不变，不发该事件。

**工具参数进度（harness 路径）**：当 provider 走流式且本轮带 tools 时，harness 在参数生成期间发
总线事件 `harness.tool_call.delta`（payload：必填 `turn` / `index`（tool_call 槽位）/ `arguments_delta`
（原始片段，可空串），可选 `tool_call_id` / `name`（空则省略键），带 `session_id`）。
该事件是**只读进度**（不代表本轮会执行工具），全部早于 `harness.turn.decision`；
消费方应忽略空 `arguments_delta`。非流式 / 无 tools / 未开启流式路径不发该事件。
此外 provider 须实现可选接口 `ITurnProviderToolCallDelta`（`TurnProviderAdapter` 已实现）；
未实现该接口的自定义 provider ⇒ 零事件，行为不变。

协议行 `type` 取值：`session` · `input` · `message` · `message_update` ·
`tool_execution_start` · `tool_execution_end` · `turn_start` · `turn_decision` · `turn_end` ·
`run_end` · `error` · `session_persisted` · `result` · `shutdown`。

### `--mode rpc`

```jsonc
// 请求（stdin）
{"id": "<任意字符串>", "method": "<命令名>", "params": { ... }}
// 响应（stdout）—— **必有 `id`**，原样回显
{"id": "...", "ok": true,  "result": { ... }}
{"id": "...", "ok": false, "error": {"code": "...", "message": "..."}}
// 事件（stdout）—— **没有 `id`**，只有 type == "event"
{"type": "event", "topic": "...", "data": { ... }, "seq": N, "ts_ms": T}
```

**判别规则**：响应行必有 `id`；事件行没有。

**并发模型**（为什么这样分——决定了你能在什么时候发什么）：

| 类别 | 命令 | 行为 |
|---|---|---|
| **带外**（读线程立即处理） | `abort` `shutdown` `get_state` `steer` `follow_up` `clear_queue` `get_available_models` `get_commands` | 能在一次长跑的 `prompt` **进行中**生效（否则没法取消/插话） |
| **排队**（单 worker 串行） | `prompt` `get_messages` `compact` `set_model` `get_tree` `fork` `branch` `clone` `new_session` `switch_session` `cycle_model` `set_session_name` `get_session_stats` `get_entries` `get_fork_messages` `get_last_assistant_text` | 会读写会话状态 ⇒ 必须串行（`ChatSession` 不可重入） |

⇒ `{"id":"1","method":"prompt"}` 还在跑时发 `{"id":"2","method":"get_state"}` 会**立刻**回响应，
两者互不串扰。完整命令面（33 条 Pi 命令 + 逐条 N/A 理由）见
[`../research/2026-12-03-pi-rpc-command-inventory.md`](../research/2026-12-03-pi-rpc-command-inventory.md)。

---

## 四、配置文件 `examples/pdk_chat_demo/config.json`

| 键 | 默认 | 说明 |
|---|---|---|
| `agent.provider` | `deepseek` | LLM 提供方 |
| `agent.model` | `deepseek-chat` | 模型名 |
| `agent.loop_type` | — | `react` / `plan_execute` / `fork_join` |
| `agent.max_turns` | **50** | turn 上限；**必须 > 0**（否则抛错）。用尽**不是失败**，见 §五 |
| `agent.tools` | — | 工具白名单（`--tools` 覆盖它） |
| `agent.timeout_ms` | — | 单次 LLM 调用超时 |
| `agent.budget_limit_usd` | — | 预算上限 |
| `session.persist_dir` | `~/.hydraforge/sessions/` | 会话 JSONL 落点（`~` 会被展开） |
| `session.compact_threshold_tokens` | **8000** | 触发压缩的 token 阈值 |
| `session.branch_on_user_request` | `true` | 用户主动要求时开分支 |

---

## 五、turn / run 语义（读日志时会用到）

- **turn** = 一次 provider 响应（同一响应内的 N 个 tool call 仍计 **1 turn**）。
- `max_turns` **用尽不是失败**：返回 `ok=true` + `stop_reason="max_turns"` + 已完成的部分结果。
- `stop_reason` 取值：`max_turns` / `cancelled` / `error`（成功收敛时为空）。
- 未 settled 就终止（`cancelled` / `error` / `max_turns`）时，**排队里还没轮到消费的消息会回吐给宿主**
  （不静默吞掉）。
- 事件：`harness.turn.start` / `harness.turn.decision` / `harness.turn.end` / `harness.run.done` / `harness.run.error`。

---

## 六、陷阱（每条都实测踩过）

1. **`deepseek-v4-flash` 会触发 reasoning mode** —— 该模型名让 `reasoning_content` 吃掉全部 token，
   `content` 永远是 `""`。用 **`deepseek-chat`** 别名（映射到同一引擎但不触发）。
2. **`--print` 下的 stdout 只有最终文本** —— 想看过程要 `--mode json` 或看 stderr。
3. **`--mock` 不能与 `--allow-training-capture` 同用**（Training 捕获需真实 LLM）。
4. **`--session` 与 `--name` 的交互**：`--session` 加载既有会话时 `--name` 被忽略
   （那是"给新会话命名"）。
5. **会话 JSONL 落盘前会扫描凭证形态并告警**（`sk-` / GitHub token / AWS key / Slack token / PEM 私钥块）。
   ⚠️ **只告警，不改内容** —— 落盘字节**逐字节不变**；分享该文件前请自行脱敏。
6. **`rust` 风格的 `~` 展开**：`persist_dir` 写 `~/.hydraforge/sessions/` 会被展开；
   **别在代码里拼字面 `~/`**（本仓踩过：cwd 下出现了字面 `~` 目录）。
7. **项目默认不信任** —— 项目里的 `.hydraforge/{skills,prompts}` 与 `plugins/*.so`
   **默认不加载**（`[main] NOTE: project <abs> is NOT trusted; ...`）。
   逃生口：`--trust trusted`（**会落盘**到 `~/.hydraforge/trust.json`，不是一次性）或交互回答。
   `AGENTS.md` **照读不误**（不受门控）。
   ⚠️ `--trust` 的值只能是 `trusted` / `untrusted`，其它字面量 **fail-fast**（退出码 1）。
8. **headless 下需审批的工具会被拒** —— 审批走 `/dev/tty`，拿不到答复 ⇒ **立即拒绝**
   （不是等 5 分钟超时）。CI / `--print` / 管道下这是**预期行为**。
9. **`--yolo` 不是"全放行"** —— 它只跳过**没有安全底线**的工具。`force_approval_always = true`
   的（`shell/exec` / `fs/write`，以及**全部 MCP 工具**）开了 `--yolo` **仍然要问**
   （ADR-0092 §D1 / §后果 1）。详见 [`../security.md` §四](../security.md)。
   ⚠️ **在 demo 的默认工具集（`config.json` 的 `agent.tools`）上，`--yolo` 没有可观测作用面**：
   白名单里需要审批的 `fs/write` / `shell/exec` 都带底线，`fs/read` 从不询问，
   `code_review/run` 在 `ToolRegistry` 里没有生产注册点 ⇒ 默认配置下开不开 `--yolo` 行为一致。
   它的作用面只在「需审批但无底线」（`requires_approval_in_agent=true, force=false`）的工具上
   可见（这类工具不在白名单，但**在注册表里** ⇒ 打开 turn loop 后可按名调用，那时才可观测）；
   行为矩阵由 `test_yolo_turn_loop_e2e` 用合成探针工具固定。
10. **项目级 MCP 配置受信任门控** —— `<项目根>/.hydraforge/mcp.json` 只在**项目被信任**时加载
    （与陷阱 7 同一个决策）；未信任时该文件**被忽略并告警**
    （`[main] project MCP config exists but project is NOT trusted; IGNORED: ...`）。
    合并规则：**同名 server 由项目级整条覆盖**全局的；异名并集；被取代的名字会**点名打印**
    （`[main] project MCP config overrides global server '<name>'`）—— 项目级一条
    `enabled:false` 就能停用你全局配的 server，所以这条诊断要看。
    ⚠️ `command` 必须是**路径**（`posix_spawn` 不查 `PATH` ⇒ 裸命令名如 `npx` 会失败）；
    项目级里的相对路径按**项目根**解析（`cwd` 缺省 = 项目根）。
    ⚠️ **项目级与全局的相对 `command` 基准不同**：项目级锚定**项目根**（与 `cwd` 无关）；
    全局的相对 `command` 由 `execve` 按 **chdir 之后的 cwd** 解析 ⇒ 同一段 JSON
    （`{"command":"bin/srv","cwd":"sub"}`）从全局搬到项目级会指向**不同的可执行文件**。
    ⚠️ 项目级配置**在仓库内** ⇒ 别把 `headers` / `env` 里的凭证写进去（会随 clone 分发）。
    详见 [`../security.md` §四](../security.md)。

---

## 七、相关文档

| 想了解 | 去哪 |
|---|---|
| 工具怎么暴露给模型、注解、输出截断 | [`../specs/tool-exposure-and-annotations.md`](../specs/tool-exposure-and-annotations.md) |
| MCP server 怎么接 | [`../specs/mcp-client.md`](../specs/mcp-client.md) |
| 安全边界（无沙箱 / 扩展同进程 / 凭证） | [`../security.md`](../security.md) |
| 架构定位与目标 | [`../architecture/2026-11-27-coding-agent-objective.md`](../architecture/2026-11-27-coding-agent-objective.md) |
| turn 循环归属与工具协议决策 | [`../adr/adr-0090-turn-loop-ownership-cpp-harness.md`](../adr/adr-0090-turn-loop-ownership-cpp-harness.md) · [`../adr/adr-0091-native-tool-calling-protocol.md`](../adr/adr-0091-native-tool-calling-protocol.md) |
| demo 自身的细节 | [`../../examples/pdk_chat_demo/README.md`](../../examples/pdk_chat_demo/README.md) |
