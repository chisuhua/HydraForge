# Spec — V5 并行工具执行

## ADDED Requirements

### Requirement: 同一响应里的多个工具调用 MUST 允许并行执行

执行回路 MUST 能在多个 worker 线程上并行执行同一批次里的工具调用，且**结果回填顺序 MUST
等于调用顺序**（与完成先后无关）。每个调用 MUST 写入自己的结果槽位。

并行 MUST NOT 改变单次调用的失败语义（未注册 / 抛异常 ⇒ 失败结果，不抛）。

宿主 MUST 能关闭并行（工具实现非线程安全时），关闭后语义与并行前逐字一致。

#### Scenario: 两个慢工具在同一批次里重叠执行

- GIVEN 一个 registry 含一个「睡 N 毫秒」的工具
- AND 一个批次含 2 个各睡 200ms 的调用
- WHEN 执行该批次
- THEN 批次总耗时 MUST 小于单个 200ms 调用耗时的 1.5 倍（**自校准比值**）
- AND 同时在飞的调用数 MUST 达到 2（确定性重叠证据）
- AND 关闭并行后，总耗时 MUST 回到约 2 倍且同时在飞数 MUST 为 1

#### Scenario: 回填顺序等于调用顺序而非完成顺序

- GIVEN 一个批次含「先 250ms 的慢调用」与「后 10ms 的快调用」
- WHEN 执行该批次
- THEN 回填消息的第 0 条 MUST 对应慢调用、第 1 条 MUST 对应快调用
- AND 每条回填消息的内容 MUST 是**自己那次**调用的结果

### Requirement: 工具执行事件 MUST 携带 provider 的调用 ID 作为配对键

`tool.execution.start` 与 `tool.execution.end` 的 payload MUST 携带 `tool_call_id`，
其值 MUST 等于 provider 给的 `ToolCall.id`。MUST NOT 用 Coordinator 内部生成的
`request_id` 充当该键。

每条定论调用 MUST 恰好产生 1 条 start 与 1 条 end（含本地拒绝路径与异常路径）。

跨调用的**发射顺序** MUST NOT 被视为契约；配对 MUST 按 `tool_call_id` 进行。

#### Scenario: 每个调用恰好一对 start/end

- GIVEN 一个批次含成功调用、未注册调用、hidden 调用与审批拒绝调用
- WHEN 执行该批次
- THEN 每个 `tool_call_id` MUST 恰好对应 1 条 start 与 1 条 end
- AND 事件的 `ok` MUST 与该调用的结果一致

#### Scenario: 不提供调用 ID 的路径不带该键

- GIVEN 一条不经过协议层的工具调用路径
- WHEN 发射 `tool.execution.start`
- THEN payload MUST NOT 含 `tool_call_id` 键

### Requirement: 并行执行 MUST NOT 破坏审批路径的互斥与嵌套

审批回调 MUST 由同一把**递归**互斥锁串行化，且 MUST 同时覆盖 `kModelOnly` 的 gate 与
其余工具的宿主回调。同线程重入审批 MUST NOT 自死锁。

审批超时的计时 MUST 从回调被调用时起算，MUST NOT 包含等待互斥锁的时间。

#### Scenario: 同线程重入审批不自死锁

- GIVEN 一个需要审批的工具，其审批回调在**仍处于回调内部**时再次触发一次需要审批的调用
- WHEN 执行该调用
- THEN 内层调用 MUST 成功返回
- AND 两层审批 MUST 同时处于回调中（最大嵌套层数为 2）

#### Scenario: 每个线程的当前调用在内层返回后被恢复

- GIVEN 审批回调在内部触发了一次嵌套调用
- WHEN 嵌套调用返回
- THEN 本线程的「当前调用」 MUST 恢复为外层调用（不是空指针）

### Requirement: 并行 worker MUST 继承父线程的嵌套守卫状态

执行回路 MUST 在 spawn worker 前捕获父线程的嵌套深度预算与活动调用栈，并 MUST 在 worker
起始时安装。未继承该状态时，跨代际的深度上限与 cycle 检测 MUST 仍然生效。

#### Scenario: worker 继承深度预算

- GIVEN 父线程的嵌套深度预算已达上限
- WHEN worker 执行一个调用
- THEN 该调用 MUST 被拒绝并给出可读原因（深度超限）

#### Scenario: worker 继承调用栈

- GIVEN 父线程的活动调用栈中含某工具名
- WHEN worker 执行同名工具
- THEN 该调用 MUST 被判定为 cycle 并给出可读原因

#### Scenario: 播种作用域退出后状态复原

- GIVEN 一次带播种的批次执行完毕
- WHEN 父线程再次执行同名工具
- THEN 该调用 MUST 正常执行（播种不残留污染）
