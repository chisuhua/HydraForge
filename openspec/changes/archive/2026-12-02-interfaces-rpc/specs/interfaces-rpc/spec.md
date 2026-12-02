# Spec — Phase 3.1 后半（interfaces-rpc）

## ADDED Requirements

### Requirement: `--mode rpc` 提供命令面并与其他模式共用同一 agent 与 session

系统 MUST 提供第四种输出模式 `rpc`：从 stdin 逐行读取 JSON 请求，向 stdout 写出 JSONL 响应与事件。
该模式 MUST 与 `interactive` / `print` / `json` 共用同一 `ChatSession`、同一事件总线与同一会话
持久化路径；模式差异 MUST 仅限「命令从哪来、结果写到哪」。

支持的命令 MUST 至少包含：`prompt` / `steer` / `follow_up` / `abort` / `get_state` /
`get_messages` / `compact` / `set_model` / `get_tree` / `fork` / `clone` / `shutdown`。

stdout MUST 只放协议；诊断 MUST 走 stderr。

#### Scenario: rpc 是合法的 `--mode` 值

- GIVEN 命令行 `--mode rpc`
- WHEN 解析 CLI
- THEN 解析 MUST 成功
- AND `options.mode` MUST 等于 `rpc`

#### Scenario: 非法模式值仍被拒绝且列出全部可用值

- GIVEN 命令行 `--mode bogus`
- WHEN 解析 CLI
- THEN MUST 解析失败
- AND 诊断 MUST 列出 `interactive|print|json|rpc`

### Requirement: 响应 MUST 原样回显请求的 id，且错误不抛异常

每条响应 MUST 携带与请求**逐字相同**的 `id`。失败 MUST 表达为
`{"id", "ok": false, "error": {"code", "message"}}`，MUST NOT 向调用方抛异常。

事件行 MUST NOT 携带 `id`（以 `type == "event"` 与响应行判别）。

#### Scenario: 未知命令仍回显 id

- GIVEN 请求 `{"id":"r2","method":"no_such_method"}`
- WHEN 处理该行
- THEN MUST 写出一条响应
- AND 该响应的 `id` MUST 等于 `r2`
- AND `ok` MUST 为 false
- AND `error.code` MUST 为 `unknown_method`

#### Scenario: 非法 JSON 不导致进程失败

- GIVEN 一行内容为 `this is not json`
- WHEN 处理该行
- THEN MUST NOT 抛异常
- AND MUST 写出一条 `ok:false` 且 `error.code == "invalid_json"` 的响应

### Requirement: 长跑命令在执行中，带外命令 MUST 仍可被回答

`abort` / `shutdown` / `get_state` / `steer` / `follow_up` MUST 由读取命令的线程立即处理并立即回响应，
使它们在一次 `prompt` **执行期间**依然生效。会读写会话状态的命令 MUST 由**单个** worker 线程
串行执行（`ChatSession` 不可重入）。

#### Scenario: 并发两个请求不串话

- GIVEN 已提交 `{"id":"p1","method":"prompt",...}` 且其 provider 仍在执行
- WHEN 提交 `{"id":"s1","method":"get_state"}`
- THEN `s1` 的响应 MUST 出现在 `p1` 的响应**之前**
- AND 两条响应 MUST 各自携带自己的 `id`
- AND `p1` 的 `result.text` MUST 等于模型返回的文本（未被 `s1` 的响应污染）

#### Scenario: abort 在 prompt 在途时生效

- GIVEN 已提交一个仍在执行的 `prompt`
- WHEN 提交 `{"id":"a1","method":"abort"}`
- THEN `a1` 的响应 MUST 先于该 prompt 的响应
- AND `a1` 的 `result.aborted` MUST 为 true

#### Scenario: get_state 不读取会话消息列表

- GIVEN 一次 `prompt` 正在执行
- WHEN 处理 `get_state`
- THEN 响应 MUST 只包含自带锁的字段（`session_id` / `shutdown_requested` / `inflight` /
  `pending_commands` / `queued_steering` / `queued_follow_up`）
- AND MUST NOT 读取 `messages`（避免与执行线程构成 data race）

### Requirement: 停止来源 MUST 可判别且关闭有序

`shutdown` 命令、EOF 与外部信号三种停止来源 MUST 在收尾行里以 `reason` 字段区分
（`"command"` / `"eof"` / `"signal"`）。退出前 MUST 依次：取消在途 run、停止 worker、
等待在途命令收尾，然后才写收尾行。

#### Scenario: shutdown 命令停止循环

- GIVEN stdin 依次含 `{"id":"x1","method":"shutdown"}` 与 `{"id":"x2","method":"get_state"}`
- WHEN 运行 RPC 循环
- THEN MUST 回显 `x1` 的响应且 `result.shutdown` 为 true
- AND MUST NOT 执行 `x2`（无该 id 的响应）
- AND 收尾行的 `reason` MUST 为 `command`

### Requirement: 生产级输入注入 MUST 有公开 API

`ChatSession` MUST 提供公开的 `push_steering(text)` / `push_follow_up(text)`，
其语义 MUST 与既有队列注入路径**完全一致**（同一把队列锁、同一容量上限、同一唤醒行为），
使 RPC 命令通道能作为生产输入源，而不必借用 `_for_test` 命名的接口。

#### Scenario: steer 落到 steering 队列

- GIVEN 一个 ChatSession
- WHEN 提交 `{"id":"st1","method":"steer","params":{"text":"do it differently"}}`
- THEN 响应 `result.queued` MUST 为 true
- AND `queue_size(Steering)` MUST 增加 1
