# compaction-v2 Specification

## Purpose
TBD - created by archiving change 2026-12-01-compaction-v2-adr0079. Update Purpose after archive.

## Requirements

### Requirement: 会话 entry 的类型与载荷分离

`SessionNode` MUST 支持顶层 `type` 与 `meta` 两个字段。`type` 缺省值 MUST 为 `message`；
`message` 类型 MUST NOT 写出 `type` 键（消息行逐字节不变）。非 `message` 类型 MUST 以
`content == null` 落盘，其载荷 MUST 放在 `meta`。`meta` 为 `null` 时 MUST 省略该键。

#### Scenario: 消息行逐字节不变

- GIVEN 一条 `type` 为缺省的 `message` 节点，`meta` 为 `null`
- WHEN 序列化为 JSONL 一行
- THEN 该行 MUST 只含 `id` / `parent_id` / `branch_id` / `content` 四个键
- AND MUST NOT 出现 `type` 或 `meta` 键

#### Scenario: 非消息 entry 的落盘形状

- GIVEN 一条 `type == "usage"` 且 `meta == {"usage": {...}}` 的 entry
- WHEN 序列化并重新 `load_jsonl()`
- THEN `type` MUST 读回 `"usage"`，`meta` MUST 读回原对象
- AND `content` MUST 为 `null`

#### Scenario: 老文件零迁移

- GIVEN 一个没有任何 `type` 键的老 JSONL 文件
- WHEN 新读取器 `load_jsonl()`
- THEN 每个 entry 的 `type` MUST 为 `"message"`
- AND `meta` MUST 为 `null`

### Requirement: 表驱动的上下文投影

系统 MUST 提供 `SessionManager::project_context(leaf_node_id)`，返回**投影后的消息序列**；
`build_context_entries()` MUST 保留原始链语义（两者并列，不互相替代）。

投影 MUST 按 `type` 分派：`message` 原样输出；`compaction` 的摘要置顶并跳过被压缩区；
`branch_summary` 按链上位置输出为一条摘要消息；`context_edit` 只改投影；
`model_change` / `usage` / `session_meta` / 未知 type MUST NOT 进入上下文。

#### Scenario: 摘要置顶且被压缩区不可见

- GIVEN 链 `m1 m2 m3 compaction(K=m3) m4`
- WHEN `project_context(m4)`
- THEN 投影 MUST 为 `[摘要(user), m3, m4]`
- AND `m1` / `m2` MUST NOT 出现在投影里
- AND `m1` / `m2` MUST 仍能被 `build_context_entries()` 查到

#### Scenario: 摘要以 user 角色并带固定前后缀

- GIVEN 一条 `compaction` entry，`meta.summary == "S"`
- WHEN 投影
- THEN 摘要消息的 `role` MUST 为 `user`
- AND 其 `content` MUST 以固定前缀开头、以固定后缀结尾

#### Scenario: system 快照排在摘要之前

- GIVEN 一条 `compaction` entry 同时带 `meta.system_message == "SYS"` 与 `meta.summary == "S"`
- WHEN 投影
- THEN 投影 MUST 以 `role == "system"` 的 `SYS` 开头
- AND 摘要消息 MUST 紧随其后

#### Scenario: 非消息类型不进上下文

- GIVEN 链中含 `usage` / `model_change` / `session_meta` 三类 entry
- WHEN 投影
- THEN 这三类 MUST NOT 出现在投影里
- AND `usage` 的 `meta.usage` MUST 仍可由 `load_jsonl()` 读到

#### Scenario: 未知 type 跳过并告警

- GIVEN 一条 `type == "from_the_future"` 的 entry
- WHEN 投影
- THEN 该 entry MUST NOT 进入投影
- AND 系统 MUST 发一条未知类型告警（不得静默丢弃）

#### Scenario: 兼容 content 级 session_meta

- GIVEN 一条 `type` 缺省为 `message`、但 `content.type == "session_meta"` 的 entry
  （`rename_session` 的现状形状）
- WHEN 投影
- THEN 该 entry MUST NOT 进入投影

### Requirement: 压缩 entry 的语义与不可达兜底

压缩 MUST 以**追加一条 `compaction` entry** 表达，MUST NOT 重写或截断主文件。
该 entry 的 `meta` MUST 承载 `summary` / `first_kept_entry_id` / `tokens_before`，
MAY 承载 `usage` 与 `system_message`。

#### Scenario: 压缩只追加

- GIVEN 一个含 N 条 entry 的会话文件
- WHEN 执行一次压缩
- THEN 文件行数 MUST 变为 N + 1
- AND 原有 N 条 entry MUST 仍可按 id 查到

#### Scenario: 切点不可达 ⇒ 保留区为空

- GIVEN `first_kept_entry_id` 指向一个不在链上的 id
- WHEN 投影
- THEN 保留区 MUST 为空（压缩点之前的 entry 一律不进投影）
- AND 摘要 MUST 仍然产出
- AND MUST NOT 抛异常

#### Scenario: 切点指向非消息 entry

- GIVEN `first_kept_entry_id` 指向一条 `usage` entry
- WHEN 投影
- THEN 保留区 MUST 从该 entry 起
- AND 该 entry 本身 MUST NOT 产出消息
- AND 其后所有消息 MUST 完整保留

#### Scenario: 迭代压缩只有一条摘要

- GIVEN 链上先后有两条 `compaction` entry
- WHEN 投影
- THEN 投影 MUST 只含**一条**摘要消息（最新那条）
- AND 更早那条的摘要 MUST NOT 出现

### Requirement: 切点选择与摘要模板

系统 MUST 从链尾向前累计估算 token 到 `keepRecentTokens` 为止选择切点；
切点 MUST 落在 `user` 或 `assistant` 消息上，MUST NOT 落在 tool result 上，
MUST NOT 使 tool call 与其 result 分处两侧。找不到合法切点时 MUST 放弃本次压缩。

摘要 MUST 使用固定分段模板（Goal / Constraints / Progress / Decisions / Next Steps /
Files read / Files modified）。

#### Scenario: 尾部累计到 keepRecentTokens

- GIVEN 链尾三条消息各 10000 token，`keepRecentTokens == 20000`
- WHEN 选择切点
- THEN 切点 MUST 是倒数第三条（保留区含这三条）
- AND 切点 MUST 不早于满足累计阈值的位置

#### Scenario: 不切在 tool result 上

- GIVEN 链尾是 `assistant(tool_calls) → tool(result)`，且阈值落在 `tool` 上
- WHEN 选择切点
- THEN 切点 MUST 前移到 `assistant(tool_calls)` 或更早
- AND 投影 MUST NOT 出现「有 call 无 result」或「有 result 无 call」

#### Scenario: 无合法切点则放弃

- GIVEN 链只有一条 user 消息
- WHEN 选择切点
- THEN 结果 MUST 为空
- AND 调用方 MUST NOT 追加 `compaction` entry

### Requirement: 压缩在 chat 路径的检查点与溢出恢复

`ChatSession` MUST 在「新 prompt 前」与「每轮 provider 调用前（工具批次后）」两个检查点
按 `compaction_threshold_tokens(model, reserve)` 判断是否需要压缩。
`stop_reason == "length"` 时 MUST 做**一次**溢出恢复（压缩后重跑一次）；
第二次仍被截断 MUST NOT 继续重试。

#### Scenario: 阈值未达不压缩

- GIVEN 投影 token 数小于阈值
- WHEN 检查点触发
- THEN MUST NOT 追加 `compaction` entry
- AND MUST NOT 发压缩事件

#### Scenario: 批次终止且无排队时跳过

- GIVEN 一次 run 已 settled 且输入队列为空
- WHEN 运行结束
- THEN MUST NOT 因「工具批次后」检查点触发压缩

#### Scenario: 截断恢复一次

- GIVEN provider 返回 `finish_reason == "length"`
- WHEN 本次 run 结束
- THEN 系统 MUST 先持久化本次消息、再压缩、再重跑一次
- AND 若重跑仍被截断，MUST 返回失败且不再重试

#### Scenario: 无 provider 时压缩不静默

- GIVEN 未注入 turn provider
- WHEN 检查点触发且超过阈值
- THEN MUST 发 `context.compact.failed`（可读原因）
- AND MUST NOT 抛异常、MUST NOT 伪造摘要

### Requirement: 压缩可被拦截与替换

宿主 MUST 能在压缩前拦截（取消）本次压缩，MUST 能替换摘要正文的生成方式。
取消时 MUST 发 `context.compact.failed` 且 MUST NOT 追加 `compaction` entry。

#### Scenario: gate 取消

- GIVEN 宿主 gate 返回 cancel
- WHEN 检查点触发
- THEN MUST NOT 追加 `compaction` entry
- AND MUST 发 `context.compact.failed`

#### Scenario: 自定义摘要

- GIVEN 宿主注入自定义 summarizer 返回 `"CUSTOM"`
- WHEN 压缩成功
- THEN 落盘 `meta.summary` MUST 为 `"CUSTOM"`

### Requirement: Layer B entry 形状

系统 MUST 提供 `usage` / `model_change` / `context_edit` / `branch_summary` 四类 entry 的
追加 API，其形状 MUST 与投影规则一致。

#### Scenario: context_edit 只改投影

- GIVEN 一条消息 entry 与一条指向它的 `context_edit`（replacement 非空）
- WHEN 投影
- THEN 投影里该消息的内容 MUST 为 replacement
- AND `build_context_entries()` 里该 entry 的原始内容 MUST 不变

#### Scenario: replacement 为 null 则目标消失

- GIVEN 一条 `context_edit`，`replacement == null`
- WHEN 投影
- THEN 目标消息 MUST NOT 出现在投影里

#### Scenario: 同一目标多条 edit 后者胜

- GIVEN 两条指向同一 `target_id` 的 `context_edit`
- WHEN 投影
- THEN 结果 MUST 取**后一条**的 replacement

#### Scenario: 分支摘要进入新枝上下文

- GIVEN 一条 `branch_summary`（`parent_id` = 换枝点，`meta.from_id` = 被弃路径的叶）
- WHEN 投影新枝的叶
- THEN 投影 MUST 含该摘要，且 `role` MUST 为 `user`

### Requirement: 跨进程 id 唯一与分支叶确定性

`open()` / `load_jsonl()` MUST 从文件内容 seed 节点与分支计数器，
使 `next_node_id()` / `next_branch_id()` 不与文件内任何既有 id 冲突。
分支叶 MUST 是**该分支文件序最后一条** entry；`append_to_branch` MUST 接受显式 parent。

#### Scenario: 重开进程后 id 不重用

- GIVEN 文件里已有 `node_1` / `node_2`
- WHEN 新进程 `open()` 同一 session 后调用 `next_node_id()`
- THEN 结果 MUST 不等于 `node_1` / `node_2`

#### Scenario: 多叶时叶是文件序最后一条

- GIVEN 某分支有两个无子节点的 entry，后者在文件里更靠后
- WHEN 取该分支的叶
- THEN 结果 MUST 是文件序更靠后的那一条

### Requirement: 旧重写式压缩退役

`SessionManager::compact()` MUST 被标记为废弃并在运行时抛错（不得再重写文件）。
`/compact` 命令 MUST 改走「摘要 + 追加 entry」的新路径，MUST NOT 调用旧重写路径。

#### Scenario: compact 拒绝执行

- GIVEN 一个打开的 session
- WHEN 调用 `compact()`
- THEN MUST 抛 `std::runtime_error`
- AND 文件 MUST 未被修改

### Requirement: 压缩事件面

系统 MUST 在压缩前、成功后、失败时分别发 `context.compact.before` / `.success` / `.failed`；
`session.persisted` 的 args MUST 含 `type` 以区分非消息 entry。

#### Scenario: 成功事件带前后 token 数

- GIVEN 一次成功压缩
- WHEN 事件被订阅方收到
- THEN `context.compact.success` MUST 含 `tokens_before` / `tokens_after` / `first_kept_entry_id`

#### Scenario: 持久化事件可区分 entry 类型

- GIVEN 追加一条 `compaction` entry
- WHEN 收到 `session.persisted`
- THEN 其 args MUST 含 `type == "compaction"`
