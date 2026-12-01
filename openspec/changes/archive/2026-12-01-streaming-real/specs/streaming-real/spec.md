# Spec — 真实流式（Phase 2.3）

## ADDED Requirements

### Requirement: provider 层增量传输

流式生成 MUST 在响应字节到达时产出增量，MUST NOT 等整个响应体下载完再切片回放；
在服务端分批发送时，首段增量的到达时间 MUST 显著早于完整响应时间。

#### Scenario: 首段增量早于完整响应

- GIVEN 服务端把 8 段 SSE 增量 + 结束哨兵按每批 50ms 的节奏发出
- WHEN 消费方拉取流
- THEN 首段增量的到达时间 MUST 小于完整响应时间的 30%
- AND 完整响应时间 MUST 大于 300ms（证明服务端确实是分批发送，而不是一次性给全文）

#### Scenario: 增量内容完整

- GIVEN 服务端发送 8 段可辨识的增量
- WHEN 消费方把全部增量拼起来
- THEN MUST 依次包含第一段与最后一段的内容

### Requirement: 取消立即停止上游读取

取消 MUST 让下一次拉取立即返回「流结束」，MUST NOT 等待剩余批次；
取消后流 MUST NOT 再处于活跃状态。

#### Scenario: 已取消的令牌

- GIVEN 一个正在产出增量的流
- WHEN 以「已请求取消」的令牌拉取下一段
- THEN 该次拉取 MUST 返回空（流结束）
- AND `is_active()` MUST 为 false
- AND 返回 MUST 在 200ms 内发生（不得等待剩余批次）

### Requirement: 错误以 error() 暴露而非静默空流

非 2xx 响应 MUST 让流以「无增量」结束，且 MUST 通过错误查询返回对应的错误码；
MUST NOT 让消费方看到一个没有任何错误信息的空流。

#### Scenario: 5xx 响应

- GIVEN 服务端返回 500
- WHEN 消费方拉取增量
- THEN 拉取 MUST 返回空
- AND `is_active()` MUST 为 false
- AND 错误查询 MUST 返回 `ServerError`

#### Scenario: 鉴权失败

- GIVEN 服务端返回 401
- WHEN 消费方拉取增量并查询错误
- THEN 错误码 MUST 为 `AuthenticationError`

### Requirement: UTF-8 码点边界安全切片

按字节上限切片时 MUST NOT 切断 UTF-8 多字节码点：每块的块尾 MUST 落在码点边界上，
把各块按序拼回 MUST 逐字节等于原文。单个码点长于上限时，该块 MAY 超过上限（但 MUST 推进至少一个码点）。
非法或截断的字节序列 MUST 按 1 字节推进（MUST NOT 吞掉其后的合法文本，MUST NOT 抛异常）。

#### Scenario: CJK 文本不产生半个字符

- GIVEN 一段全由 3 字节码点组成的文本，切片上限 64 字节（不是 3 的倍数）
- WHEN 按上限切片
- THEN 每块 MUST 不超过 64 字节
- AND 每块的块尾 MUST 落在码点边界
- AND 拼回 MUST 逐字节等于原文

#### Scenario: 单个码点长于上限

- GIVEN 上限为 1 字节，文本含一个 3 字节码点
- WHEN 切片
- THEN 该码点 MUST 单独成块（允许超过上限）
- AND 切片进程 MUST 终止（不得死循环）

#### Scenario: 非法字节不吞掉后续文本

- GIVEN 文本中混入非法/孤立续字节
- WHEN 切片并拼回
- THEN 结果 MUST 逐字节等于原文

### Requirement: 流式接收端的所有权契约

流式接收端（sink）的注入接口 MUST 写明所有权契约：执行器不拥有、不延长其生命周期，
调用方 MUST 保证其在执行期间存活，并在用后置空。

#### Scenario: 契约可查

- GIVEN 执行器的流式注入接口
- WHEN 阅读其文档注释
- THEN MUST 明确「不拥有 / 不延长 / 调用方保证存活 / 用后置空」
- AND MUST 说明「出现跨执行的长生命周期消费者时应改为共享所有权」
