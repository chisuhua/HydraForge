# Spec — Phase 3.1 前半（interfaces-json）

## ADDED Requirements

### Requirement: 三种输出模式共用同一 agent 与 session

系统 MUST 提供 `interactive` / `print` / `json` 三种输出模式，且三者 MUST 共用同一
`ChatSession`、同一事件总线与同一会话持久化路径；模式差异 MUST 仅限「输入从哪来、结果写到哪」。

模式解析优先级 MUST 为：显式 `--mode <NAME>` > `--print` / `-p` > stdin 是否为 TTY
（TTY ⇒ `interactive`；非 TTY ⇒ `print`）。非法 `--mode` 值 MUST 被拒绝且给出可用值列表。

`interactive` 模式下 stdin 读线程 MUST 启用；`print` / `json` 模式下 MUST NOT 启用
（避免与主线程抢 stdin）。

#### Scenario: 非 TTY 自动降级

- GIVEN stdin 不是 TTY 且未指定 `--mode` / `--print`
- WHEN 运行
- THEN 输出 MUST 与显式 `--print` 逐字节一致

#### Scenario: 非法模式被拒绝

- GIVEN `--mode rpc`（本 change 未实现）
- WHEN 解析 CLI
- THEN MUST 解析失败
- AND 诊断 MUST 列出 `interactive|print|json`

#### Scenario: 位置参数不被前置 flag 吞掉

- GIVEN 命令行 `-p hello world`
- WHEN 解析 CLI
- THEN `print` MUST 为真
- AND 位置参数 MUST 为 `["hello", "world"]`

### Requirement: `--print` 只输出最终 assistant 文本

`--print` MUST 一次性执行：prompt 取自位置参数（多段以空格拼接），无位置参数时取整个 stdin
（去掉尾随换行）。

stdout MUST 只含最终 assistant 文本（一次写入 + 换行），MUST NOT 含启动诊断、事件日志或提示符。
所有诊断 MUST 写 stderr。

成功 MUST 退出码 0；运行失败 MUST 非零退出；prompt 为空 MUST 以用法错误（退出码 2）退出。

#### Scenario: 成功路径

- GIVEN `--print "say hi"` 且 provider 正常
- WHEN 运行
- THEN stdout MUST 只含 assistant 文本
- AND stdout MUST NOT 含 `[main]` / `[INFO]` / `User>`
- AND 退出码 MUST 为 0

#### Scenario: 空 prompt

- GIVEN `--print` 且无位置参数、stdin 为空
- WHEN 运行
- THEN MUST 以退出码 2 退出
- AND stderr MUST 说明需要 prompt

### Requirement: `--mode json` 是严格 JSONL 协议

`--mode json` 的 stdout MUST 只含协议：每行一个 JSON 对象，按 LF 切分，行内 MUST NOT 含裸换行；
每行 MUST 含 `seq`（从 0 连续递增）与 `ts_ms`。

首行 MUST 是会话头（`type == "session"`，含 `session_id` / `provider` / `model` / `cwd` / `protocol`）。

assistant 文本 MUST 只以 `message_update` 的 `delta` 出现，MUST NOT 重发历史文本。
每轮结束 MUST 有 `result`（含 `ok` / `text` / `steps` / `tokens` / `cost_usd`）。
进程退出前 MUST 有 `shutdown`（`reason` 为 `eof` 或 `signal`）。

同一轮内 `message_update` 的 `seq` MUST 小于 `result` 的 `seq`。

#### Scenario: 逐行可解析

- GIVEN `--mode json` 且输入一行
- WHEN 运行结束
- THEN stdout 的每一行 MUST 能被严格 JSON 解析为对象
- AND 首行 `type` MUST 为 `session`
- AND `seq` MUST 从 0 起连续递增

#### Scenario: 顺序保证

- GIVEN 一轮产生 assistant 文本
- WHEN 解析协议
- THEN `message_update` 的 `seq` MUST 小于同轮 `result` 的 `seq`

#### Scenario: 一行一轮

- GIVEN stdin 有两行
- WHEN 运行结束
- THEN `input` 事件 MUST 为 2 条
- AND `result` 事件 MUST 为 2 条

#### Scenario: stdout 无诊断

- GIVEN `--mode json`
- WHEN 运行
- THEN stdout MUST NOT 含 `[main]` 或 `[INFO]`

### Requirement: 有序关闭

EOF（stdin 关闭）MUST 触发优雅退出（`shutdown.reason == "eof"`，退出码 0）。
第一次 `SIGINT` / `SIGTERM` MUST 触发优雅退出（`reason == "signal"`）。
第二次信号 MUST 立即退出（不等待清理）。

信号处理器 MUST 只做 async-signal-safe 操作（置标志 / 立即退出）。

#### Scenario: 二次信号立即退出

- GIVEN 进程已收到一次信号且正在优雅退出
- WHEN 收到第二次信号
- THEN MUST 立即以非零码退出

### Requirement: SDK `dispose()` 边界

`ChatSession` MUST 提供幂等的 `dispose()`：取消在途 run、关闭输入线程、释放 provider 与 harness
引用，并发出**一次** `session.disposed` 事件。

`dispose()` 之后 `chat()` MUST 返回失败（`error_message == "session disposed"`），且 MUST NOT
调用 provider、MUST NOT 产生对话事件。

运行期替换 provider（`set_provider`）MUST NOT 使已释放的会话恢复可用。

#### Scenario: 幂等且阻断后续 chat

- GIVEN 会话已完成一轮
- WHEN 调用 `dispose()` 两次
- THEN 两次调用 MUST 都不崩溃
- AND 之后的 `chat()` MUST 返回 `session disposed`
- AND provider 的调用次数 MUST 不再增加

#### Scenario: 事件只发一次

- GIVEN 订阅了 `session.disposed`
- WHEN 调用 `dispose()` 两次
- THEN 该事件 MUST 只出现一次

## REMOVED Requirements

### Requirement: `--offline` flag

**Reason**：当前无本地模型路径（`LlamaAdapter` 已 `[[deprecated]]`，`llama_engine` 插件
`EXCLUDE_FROM_ALL`），该 flag 解析后零消费 —— 保留只会让 `--help` 撒谎。

**Migration**：删除该 flag；`--offline` 现在 MUST 被当作未知选项拒绝（非零退出 + 诊断）。
未来本地引擎接入时由 roadmap 4.2 恢复。
