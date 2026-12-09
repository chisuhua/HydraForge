# Design — tool-execution-update-streaming

## D1. 通道路线：R1（context 传参），不是提案倾向的 R2（线程局部）

**提案的判断**：R2（scoped thread-local sink + 新 contract 头）「零已发布头改动」。

**实测驳倒了它**（探针 `/tmp/opencode/tlsprobe`）：

| 形态 | 结果 |
|---|---|
| `inline` 函数内 `thread_local Node*`：host 安装 → `.so` 内 `emit` | `got=[]`（插件看不到） |
| `inline` 函数内 `static Registry*`（非 TLS）：host 安装 → `.so` 内 `emit` | `got=[]` |
| 同上但 exe 加 `-rdynamic` | 依赖宿主导出符号，生产二进制/测试二进制都不满足 ⇒ 不可作为契约 |

根因：**TLS 不跨 DSO 统一**；非 TLS 的 inline 静态量只有在宿主把符号放上动态符号表时才统一。
`pdk/shell_tools` 是独立 `.so`，所以「header-only 的线程局部 sink」在真实运行里**恒为空**。

**采用 R1**（提案表格里的另一条，且 AC-10 已给出非破坏判据）：

- `ToolCallContext` **末尾**追加 `std::function<void(std::string)> stream_chunk`（默认空）。
  结构体注释已写死「新字段追加在末尾 + 有默认值」的兼容纪律，本次遵守。
- `IToolRegistry` 追加（**带默认实现**）：
  - `register_tool_function_contextual(name, meta, ToolFuncContextual)`
  - `call_tool_with_context(name, args, const ToolCallContext&)`
  ⇒ 既有实现 / 测试 mock 不实现也能编译；不 override 时退化到旧行为（工具照跑、无增量）。
- `ToolRegistry` override 两者：`Snapshot` 追加 `tools_ctx` 表（与 `tools` 同一份 COW 快照 ⇒
  读写并发保证不变）。注册 contextual handler 时**同时**写一份忽略 context 的 shim 进 `tools`
  （保证 `has_tool` / `list_tools` / 旧 `call_tool` 仍工作 ⇒ 降级不炸）。
- 无新头、无 `PDK_CONTRACT_DEPS` 变化（仍 17）。`ToolCallContext` 已在
  `itool_registry.h` 的 include 闭包里，PDK 侧可见。

## D2. `tool.execution.update` 的发射点 = 与 start/end 同源

- `ToolCoordinator::execute`：在 `registry_.call_tool_with_context(...)` 的**同一步**安装
  `effective_ctx.stream_chunk`（包裹调用方已有回调）。start/end 仍由本类单点发射。
- `tool_call_executor.h` 的**无后端**分支：同样在 `call_tool_with_context` 前构造。
  注入后端时由后端（`CoordinatorBackend` → `ToolCoordinator`）发射，回路**不重复发**
  （沿用现有 `emit_here` 判定：`cx.backend == nullptr || local_reject`）。
- `seq` 每调用从 0 递增（调用内单调；跨调用不承诺顺序，配对靠 `tool_call_id`）。

payload（args）：`tool`、`chunk`、`seq`、`tool_call_id?`（空则键缺席，与 start 同口径）。
meta：coordinator 路径 `request_id` + `session_id`；回路路径 `session_id` 进 args（与它自己的 start 一致）。

## D3. `shell/exec`：UTF-8 安全的分块推送

read 循环拿到 4096 字节块后立即推给 `ctx.stream_chunk`（不再等进程结束）。块边界可能切断
多字节码点 ⇒ 用本地 `utf8_safe_prefix_len()` 暂存尾部 1–3 字节，下一次拼接后再发；循环结束
（含超时/SIGKILL 路径）**flush 残余**。未给回调时该函数直接返回 ⇒ 零行为变化。

不加缓冲、不做行切分：语义是「已产生的字节尽快到达消费方」，行切分属 TUI 责任。

## D4. DSL 侧接线（ADR-0072 D1）

- `DSLEngine::set_stream_sink(IStreamHandle*)`（默认 `nullptr`）→ `SchedulerConfig::stream_sink`
  → `TopoScheduler::Config::stream_sink` → `ExecutionSession::set_stream_sink`
  → `NodeExecutor::set_stream_sink`。
- `execute_tool_call` 的 `stream: true` 分支：把 `stream_sink_->push` 适配成 `stream_chunk`
  传给 `dispatch_to_tool`；**收到过 ≥1 块**则视为真流式，不再回放；否则回退 V1 切片回放
  （保证不产出增量的工具行为不变）。`close()` 时机不变。
- 所有权契约不变（sink 非 owning；调用方保证生命周期）——`node_executor.h` 现有注释已写明。

## D5. 投影：`tool.execution.update` 不进 session jsonl

`SessionWriter::whitelisted_topics()` 维持 13 个 topic（不加 update）。
ADR-0068 附录 A 的新行**必须**写明该投影决策，避免「为什么没进 jsonl」变成隐式知识。

## D6. TUI 渲染策略

`event_handler.cpp`：更新行**不带**每块时间戳前缀（否则一块一行会把滚动输出打碎）。
`seq == 0` 时打印一次 `[HH:MM:SS] tool.execution.update: <tool>: `，后续块原样写出并 flush；
`tool.execution.end` 到达时若该调用仍处于「流式中」则先补一个换行再输出常规行。
按 `tool_call_id`（无则 `tool`）记录流式状态 ⇒ 并行工具交错仍可读。

**不做 `json_event_handler.cpp`**：它是「一行一个 JSON」的机读流，增量块要么破坏行协议、要么需要
批量缓冲（另一个背压/延迟权衡）—— 属独立议题，本批只做人类可读 TUI。

## D7. 非破坏性

- `ToolCallContext` 追加字段（有默认值）；`IToolRegistry` 追加两个带默认实现的虚函数。
- `SecureToolRegistry` 追加两个委托 override（否则经它调用会丢掉增量，但不损失功能）。
- 所有测试 mock（不 override 新入口）走默认 ⇒ 仍编译、行为不变。

## D8. 已知限制（写明，不假装）

- 回调只在**调用线程**上被调用；工具若自起线程推送，需要自己转发（本批 `shell/exec` 不需要）。
- `tool.execution.update` 只对**注册为 contextual 且主动推送**的工具产生；其余工具没有 update。
- MCP `notifications/progress` 不接入（`mcp_client` 按 id 匹配、跳过 notification，属独立议题）。
