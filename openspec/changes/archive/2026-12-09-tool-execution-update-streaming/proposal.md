# 工具执行增量输出（`tool.execution.update`）+ ADR-0072 D1 生产接线

**来源**：`.rddf/improvements/tool-execution-update-streaming.md`（P1）
**能力**：`tool-execution-update-streaming`（新建）；Baseline #35（🟡 → ✅）、#53（微增）

## Why

三件事同批：

1. **`shell/exec` 这类长命令在 TUI 上静默最多 30 秒**（`pdk_entry.cpp` 的 `timeout_ms` 默认 30000），
   而生产者（`pdk_entry.cpp:126-168` 的 `poll()+read()` 循环）**已经把块拿在手上**，只差一个出口。
2. **`tool.execution.update` 今天零生产者**：`start`/`end` 有真实发射点（ToolCoordinator /
   执行回路），`update` 连 ADR-0068 附录 A 都没登记。
3. **ADR-0072 D1 的 ✅ 是治理漂移**（生成本提案时已在同一批文档订正里实现）：
   `set_stream_sink` 生产侧零调用；`stream: true` 在真实运行里只打 `LOG_WARN` 后照常同步执行。
   本 change 兑现它的**生产接线**（默认关闭）。

**范围边界（明确不做）**：不改 ADR-0072 的决策本身；不改 `ToolCoordinator` 的单点发射架构；
不做 MCP `notifications/progress`；不做 `tool_call`（可 block）/`tool_result`（可修改）；
不动其余工具注册点（只改 `shell/exec`）。

## What Changes

1. **增量通道（R1，非 R2）**：`ToolCallContext` **末尾追加** `std::function<void(std::string)> stream_chunk`
   （空 = 无消费者）；`IToolRegistry` 追加两个**带默认实现**的入口
   （`register_tool_function_contextual` / `call_tool_with_context`）⇒ 既有实现与测试 mock **零改动**。
   `ToolRegistry` 在 COW 快照里维护 contextual handler 表（`Snapshot` 追加一张 map）。
2. **`shell/exec` 真流式**：read 循环每读到一块就推给 `stream_chunk`（UTF-8 尾字节暂存，结束时 flush）；
   未注册 contextual handler 或调用方不给回调时**零行为变化**。
3. **`tool.execution.update` 事件**：由**与 start/end 同源**的执行侧单点发射
   （`ToolCoordinator::execute` / `tool_call_executor.h` 的无后端回路），payload
   `tool` / `chunk` / `seq` + 有则 `tool_call_id`；**不进** session jsonl 投影白名单（ADR-0068 附录 A 登记该决策）。
4. **ADR-0072 D1 生产接线**：`DSLEngine::set_stream_sink(IStreamHandle*)`（默认 `nullptr`）→
   `SchedulerConfig` → `TopoScheduler` → `ExecutionSession` → `NodeExecutor`。
   `stream: true` 的 tool_call 节点优先把工具增量直接推给 sink；生产者不产出增量时**回退** V1 切片回放。
5. **TUI 消费**：`examples/pdk_chat_demo/event_handler.cpp` 订阅 `tool.execution.update` 并逐块渲染。
6. **负向对照**：AC-3 的实时性、AC-1 的接线可被突变体打红（见 tasks.md 探针表）。

## Acceptance

- [ ] **AC-1（接线生效）**：`stream: true` 节点 + 已注入 sink ⇒ 不再出现
      `stream:true ignored: no sink registered`，且 sink 收到 ≥1 chunk。
- [ ] **AC-2（默认不变）**：不注入 sink / 不注册 contextual handler 时行为不变；既有 ctest 全绿、用例数不变。
- [ ] **AC-3（真流式判别力）**：`shell/exec` 跑多段输出命令 ⇒ **首个 update 早于 `tool.execution.end`**。
- [ ] **AC-4（负向对照 A）**：把 `shell/exec` 改回「跑完一次性 push」⇒ AC-3 变红。
- [ ] **AC-5（负向对照 B）**：把执行侧的 update 发射断开 ⇒ AC-1/AC-6 的断言变红。
- [ ] **AC-6（事件契约）**：ADR-0068 附录 A 有 `tool.execution.update` 一行（含投影决策）；
      实际 payload 含 `tool` / `chunk` / `seq`。
- [ ] **AC-7（配对）**：并行 2 个调用时，update 的 `tool_call_id` 与各自 start/end 同值。
- [ ] **AC-8（不越界）**：`tool.execution.update` 不在 `SessionWriter::whitelisted_topics()`，
      且 `topic_to_type()` 返回空 ⇒ 会话 jsonl 不增长。
- [ ] **AC-9（边界）**：命令超时 ⇒ update 停止、`tool.execution.end` 照发、已捕获部分输出仍在 result 里。
- [ ] **AC-10（非破坏）**：`itool_registry.h` 新增入口带默认实现 ⇒ 既有 `ToolRegistry` /
      `SecureToolRegistry` / 全部测试 mock 仍编译；`PDK_CONTRACT_DEPS` **仍 17**（无新头）。
- [ ] **AC-11（门禁）**：根 scope / examples scope 零回归；`adr_lint`、`docs_drift_audit`、
      `gen-improvement-index --check`、`check_rddf_status`、`openspec validate --strict` 全绿。
- [ ] **AC-12（ADR 订正）**：ADR-0072 D1 行追加「生产接线已落」注记；整体 Status 仍 `🟡 Partial`。

## Impact

- 受益面：`shell/exec`（今天唯一产出增量的工具）；任何接 `ctx.stream_chunk` 的工具自动获得增量。
- 公开接口：`ToolCallContext` / `IToolRegistry` 追加**带默认值**的成员与**带默认实现**的虚函数；
  无新头、无 PDK 头数变化（17 不变）。
- 行为：默认关闭 ⇒ 零；开启 ⇒ 事件面多一个 topic（不进 jsonl ⇒ 存储零增长）。
- 风险：并行工具 update 会交错 ⇒ 靠 `tool_call_id` 配对（AC-7 守）；TUI 与 LLM 流式争用终端
  ⇒ 更新行内不带时间戳前缀、`end` 时补换行。
