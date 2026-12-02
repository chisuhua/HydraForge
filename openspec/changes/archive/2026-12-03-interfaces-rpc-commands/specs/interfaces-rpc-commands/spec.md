# Spec — RPC 命令面补齐（#67）

## ADDED Requirements

### Requirement: RPC 命令面 MUST 有逐条清单与显式 N/A 集

命令面补齐 MUST 以**清单**为依据：清单 MUST 列出参考实现的全部命令，并为每条给出
本仓的落点与状态。不适用（本仓**无对应数据模型 / 机制 / 落点**）的命令 MUST 进入
**显式 N/A 集**并附**可核对的理由**（不得以「没时间」为由隐去）。

#### Scenario: 清单与 N/A 集齐备

- GIVEN 参考实现的 RPC 命令清单
- WHEN 盘点本仓的命令面
- THEN 清单 MUST 逐条给出落点与状态
- AND 每条 N/A MUST 附可核对的理由

### Requirement: 新增命令 MUST 保持 id 回显与可诊断错误

每条命令的响应 MUST 回显请求的 `id`；参数非法或执行失败 MUST 返回可读的
`ok:false` + 错误码，**不得**抛异常到调用方。

#### Scenario: 参数非法给出可读错误

- GIVEN 一个需要非空参数的命令
- WHEN 提交缺失该参数的请求
- THEN 响应 MUST 回显 `id`
- AND 响应 MUST 为 `ok:false` 且错误码可读

### Requirement: 命令 MUST 按会话面的并发模型归类

改会话状态（消息 / 分支树 / 模型名 / 会话 id）的命令 MUST 排队串行执行；
只碰自带锁的独立面或只读快照的命令 MUST 在读线程立即处理（长跑中的 prompt 期间亦可生效）。

#### Scenario: 带外命令立即回响应

- GIVEN 一个带外命令
- WHEN 提交请求且**不**等待队列排空
- THEN 响应 MUST 已经可见

### Requirement: 后台路径 MUST NOT 让异常逃逸

排队与带外两条路径 MUST 捕获异常并转成错误响应；**未捕获异常导致进程终止**是禁止的。

#### Scenario: 命令执行抛异常仍回错误响应

- GIVEN 一条会抛异常的命令
- WHEN 提交该命令
- THEN 进程 MUST 继续存活
- AND 响应 MUST 为 `ok:false` 且错误信息可读

### Requirement: 队列清空 MUST 归还被清的文本

清空 steering / follow-up 队列的命令 MUST 返回**被清掉的文本**（客户端据此放回编辑框），
且队列长度归零、待处理计数不变量保持。

#### Scenario: 清空队列返回文本

- GIVEN 队列里有一条 steering 与一条 follow-up
- WHEN 执行清空命令
- THEN 响应 MUST 包含两条被清的文本
- AND 两个队列的长度 MUST 归零

### Requirement: 会话切换 MUST 能落到空会话

开新会话的命令 MUST 把上下文切到**空**（不依赖目标会话已有内容），
并回报新的会话标识；切到不存在的会话 MUST 给出可读错误。

#### Scenario: 新会话清空上下文

- GIVEN 会话里已有消息
- WHEN 执行新会话命令
- THEN 上下文 MUST 为空
- AND 响应 MUST 回报新的会话标识
