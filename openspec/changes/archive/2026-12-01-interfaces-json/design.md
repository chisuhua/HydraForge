# Design — Phase 3.1 前半（print / json / 有序关闭 / dispose）

## D1 — 三种模式共用同一 `ChatSession`，只换「入口 / 出口」

模式差异被压到两件事：

| | 输入从哪来 | 结果写到哪 |
|---|---|---|
| `interactive` | stdin 读线程 → 队列（`pop_next_input`） | stdout（人类可读，含事件日志） |
| `print` | 位置参数或整段 stdin | stdout（**只有**最终文本） |
| `json` | 主线程逐行读 stdin | stdout（**只有**协议 JSONL） |

其余（engine / 插件 / `SessionManager` / `ToolCoordinator` / harness / 压缩）逐字共用 —— 这是
基线 #65 的判据「所有接口共用同一 agent 与 session 机制」，不是四套实现。

**实现要点**：`config.session.enable_input_thread = (mode == "interactive")`。否则读线程与主线程
会同时读 stdin 互相偷行。

## D2 — stdout 只放协议：重定向 + 保留原 buffer

demo 有 ~30 处 `std::cout << "[main] ..."`。逐处改成 `std::cerr` 会漏、会回退。做法：

```cpp
std::ostream proto_out(std::cout.rdbuf());      // 先抓住**原始** stdout
if (!interactive_mode) std::cout.rdbuf(std::cerr.rdbuf());  // 之后 cout 全走 stderr
```

`EventHandler`（人类可读事件日志）在非交互模式下显式绑 `&std::cerr`。

## D3 — JSONL 协议：`seq` + 类型化事件 + 顺序保证

每条：`{seq, ts_ms, type, ...}`；`seq` 从 0 连续递增（会话头 = 0）。

| type | 来源 | 关键字段 |
|---|---|---|
| `session` | 启动 | `session_id` / `provider` / `model` / `cwd` / `protocol` |
| `input` | 宿主读入一行 | `text` |
| `message` | `conversation.user_message` | `role=user` / `text`（**模板展开后**的文本） |
| `message_update` | `conversation.assistant_message` | `role=assistant` / `delta`（**delta-only**） |
| `tool_execution_start` / `_end` | `tool.execution.*` | `tool` / `ok` / `duration_ms` |
| `turn_start` / `turn_decision` / `turn_end` | `harness.turn.*` | `turn` / `step` / `decision` / `tool` |
| `run_end` | `harness.run.done` | `turns` / `tool_calls` / `stop_reason` |
| `error` | `harness.run.error` | `code` / `message` |
| `result` | `ChatResult`（宿主直写） | `ok` / `text` / `steps` / `tokens` / `cost_usd` |
| `shutdown` | 宿主 | `reason`（`eof` / `signal`）/ `exit_code` |

**顺序**：总线是**异步派发**的（`InMemoryBus`），同步 emit 之后立刻写 `result` 会让
`message_update` 排到后面。⇒ 写 `result` / `shutdown` 之前调 `bus->wait_for_drain()`
（ADR-0068 的既定契约，Pattern #9）。实测：不 drain 时 `result` 会拿到更小的 `seq`。

## D4 — `message_update` 的 delta-only 语义（诚实版）

消费方**累加** `delta` 即可得到完整 assistant 文本；服务端**从不重发历史**。
非流式 provider 下一轮只有一条 `delta`（= 该轮全部文本），语义仍然正确。

**为什么不做真增量**：`ITurnProvider::generate` 是同步契约，2.3 的 provider 流式至今零生产调用方。
把流式穿透到 harness 需要改契约层 + 处理 tool_calls 增量聚合 —— 独立 change，不在本 change 里
假装做到。

## D5 — 非 TTY 自动降级

`resolve_cli_mode(options, isatty(STDIN_FILENO))`：显式 `--mode` > `--print` > TTY 判定。
非 TTY ⇒ `print`。

**代价**：既有「管道喂多行 + 看事件日志」的用法会变成一次性。本 change 同步给
`scripts/acceptance/*.sh` 与 `test_pdk_chat_demo_stdin_e2e.cpp` 显式加 `--mode interactive`。

## D6 — 有序关闭

- EOF（stdin 关闭）⇒ 退出码 0（`shutdown.reason = "eof"`）；
- 第一次 `SIGINT` / `SIGTERM` ⇒ 置 flag，主循环在观察点退出（沿用既有 async-signal-safe 纪律：
  信号处理器里**不做**任何非 async-signal-safe 操作）；
- **第二次信号 ⇒ `std::_Exit(130)`**（用户已经在催了，就别再管 plugin 卸载顺序）。

## D7 — `dispose()` 的边界

```cpp
void ChatSession::dispose() {
  if (impl_->disposed_.exchange(true)) return;   // 幂等
  request_stop();                                 // 让 provider 的 stop_token 生效
  stop_input_thread_ = true; input_->close(); input_cv_.notify_all(); join();  // 关读线程
  harness_.reset(); turn_provider_.reset();       // 释放可能指向 plugin 的引用
  emit session.disposed
}
```

**不等待在途 `chat()` 结束**（文档明写调用方保证无并发 chat）—— 等待需要引入 join 语义，
而 `chat()` 可能在宿主自己的线程上跑，等它就是死锁风险。

`chat()` 开头检查 `disposed_` ⇒ 返回 `success=false` + `"session disposed"`，**不**产生事件。

## D8 — 删 `--offline` 而不是实现它

没有本地模型路径（`LlamaAdapter` 已 `[[deprecated]]`，`llama_engine` 插件 `EXCLUDE_FROM_ALL`）。
保留一个「看起来能离线」的 flag 只会误导。未来本地引擎接入时由 4.2 恢复。

## 风险

| 风险 | 缓解 |
|------|------|
| 非 TTY 降级破坏既有管道用法 | 本 change 内同步修 `scripts/acceptance/*.sh` + stdin E2E 测试；错误信息明确指向 `--mode interactive` |
| `wait_for_drain()` 在 DSL 路径下阻塞 | 它只等队列空 + in-flight 回调归零，已有 teardown 用途；json 模式每轮调用一次 |
| `dispose()` 与 `~ChatSession` 重复清理 | `disposed_` 幂等标记；析构路径不依赖 dispose 是否调用过 |
| stub cxxopts 的修复影响既有解析 | 修复只让 **flag 不再吞下一个参数**（与真实 cxxopts 一致）；既有用法里没有 flag 后紧跟位置参数的场景，且新增单测锁定 |

## 回滚

- 协议是**新增**输出面 ⇒ 不调用 `--mode json` 即回滚；
- `dispose()` 是新增 API ⇒ 不调用即回滚；
- `--offline` 删除是不可逆的**表面**变更，但它此前零消费 ⇒ 无功能损失；
- 非 TTY 降级：`--mode interactive` 可显式恢复旧行为。
