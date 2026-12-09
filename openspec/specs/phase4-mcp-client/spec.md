# phase4-mcp-client Specification

## Purpose
TBD - created by archiving change 2026-12-05-phase4-mcp-client. Update Purpose after archive.

## Requirements

### Requirement: MCP client MUST 按规范完成握手并协商版本

客户端 MUST 以 `initialize` 作为**第一个**请求（携带协议版本 / 客户端能力 / 客户端信息），
并在服务端成功响应后 MUST 发送 `notifications/initialized`，之后才可进行正常操作。

若服务端返回的协议版本不在客户端支持集内，客户端 MUST **断开并给出可读原因**，
MUST NOT 静默继续。

客户端能力声明 MUST 只包含本期实际支持的能力（本期为空）。

#### Scenario: 握手成功后才拉工具

- GIVEN 一个 MCP server
- WHEN 客户端连接该 server
- THEN 客户端 MUST 先发 `initialize`
- AND 在收到响应后 MUST 发 `notifications/initialized`
- AND 只有之后才 MAY 发 `tools/list`

#### Scenario: 版本不被支持 ⇒ 可读失败

- GIVEN 服务端在 `initialize` 响应中返回一个客户端**不支持**的协议版本
- WHEN 客户端处理该响应
- THEN 连接 MUST 以可读原因失败
- AND MUST NOT 继续发送 `tools/list`

### Requirement: MCP server 的暴露度取值 MUST 限于会过审批门的那一档

配置文件里 server 级 `exposure` 的**允许集合 MUST 只有** `model_only` 与 `hidden`。
出现其它取值（含 `direct` / `deferred`）时，加载器 MUST **可读拒绝**整份配置，
MUST NOT 静默改写或静默丢弃该 server。

已注册进宿主表的外部 MCP 工具，其暴露度 MUST NOT 落在免审批档：
若配置绕过了加载器，注册层 MUST 收紧到会过审批门的那一档并留下告警。

> 本条把 design **D4.4 规则 3**（外部工具一律过审批门）与 **D5**（曾允许 1.4 的四档）之间的
> 冲突按「只收紧不放松」定下来。D5 文本本身**未改** —— 放开 `direct`/`deferred` 属
> 作者裁定事项（见 tasks.md §七.2），不由实施会话决定。

#### Scenario: 免审批档被可读拒绝

- GIVEN 配置文件里某 server 的 `exposure` 写成 `direct` 或 `deferred`
- WHEN 加载器解析该配置
- THEN 加载 MUST 失败并给出可读原因
- AND 原因 MUST 点名允许集合与被拒的取值（不得只说「无效配置」）

#### Scenario: 绕过加载器的配置在注册层被收紧

- GIVEN 一个 `exposure` 落在免审批档的 server 配置（未经加载器构造）
- WHEN 它的工具被注册进宿主工具表
- THEN 注册所用暴露度 MUST 是会过审批门的那一档
- AND MUST 记录一条可见告警

### Requirement: 客户端 MUST 支持 stdio 与 Streamable HTTP 两种传输

客户端 MUST 支持：
- **stdio**：拉起子进程，JSON-RPC 消息以**换行分隔**（每条消息一行，消息内不得含换行）经 stdin/stdout 传输；
- **Streamable HTTP**：向**单一端点**逐条 POST JSON-RPC 消息（请求头 MUST 同时声明接受
  `application/json` 与 `text/event-stream`），并 MUST 同时支持**单个 JSON 对象**与 **SSE 流**两种响应形态。

服务端的 stderr MUST 只被当作日志处理，MUST NOT 被当作错误信号。

若服务端在 `initialize` 响应中给了会话标识，客户端 MUST 在后续每个请求带上该标识；
若服务端以「会话不存在」拒绝该请求，客户端 MUST 重新握手。

#### Scenario: stdio 帧格式是换行分隔

- GIVEN 一个 stdio server
- WHEN 客户端发送一条 JSON-RPC 消息
- THEN 该消息 MUST 以**单个换行**结尾
- AND MUST NOT 使用长度头分帧

#### Scenario: HTTP 两种响应形态都能处理

- GIVEN 一个 Streamable HTTP server
- WHEN 服务端以 SSE 流回应
- THEN 客户端 MUST 能从流中取出该请求的 JSON-RPC 响应
- WHEN 服务端以单个 JSON 对象回应
- THEN 客户端 MUST 同样能取出该响应

#### Scenario: 会话标识必须回带

- GIVEN 服务端在握手响应中给了会话标识
- WHEN 客户端发送后续请求
- THEN 该请求 MUST 带会话标识头
- AND MUST 带协议版本头

### Requirement: MCP 工具 MUST 注册进宿主工具表并受同一套治理

客户端 MUST 把服务端声明的每个工具注册进**宿主的工具注册表**（**不是**另建一套注册通道），
并 MUST 填齐元数据（描述 / 输入 schema / 输出 schema / 注解 / 暴露度 / 超时），
使 MCP 工具与宿主自有工具**同权**受治理（声明集、参数校验、审批、hook、审计、输出截断）。

工具名 MUST 为 `mcp__<server>__<tool>` 形态；非法字符 MUST 被替换；超长或冲突时
MUST 追加**稳定且可复现**的 hash 后缀。

服务端的工具注解 MUST 被视为**不可信提示**：缺失的破坏性/开放世界注解 MUST 按「是」处理，
使工具**默认需要审批**；注解 MUST NOT 让审批要求变松。

#### Scenario: 工具进宿主表并带上 schema

- GIVEN 一个 MCP server 声明了带 `inputSchema` 的工具
- WHEN 客户端完成拉取
- THEN 该工具 MUST 出现在宿主工具注册表里
- AND 其输入 schema MUST 等于服务端声明的 schema
- AND 宿主对该工具的参数校验 MUST 生效

#### Scenario: 注解缺失 ⇒ 默认收紧

- GIVEN 一个 MCP 工具**没有**声明破坏性注解
- WHEN 客户端注册它
- THEN 该工具 MUST 被登记为**具破坏性**
- AND MUST NOT 被登记为「只读 / 免审批」

#### Scenario: 名字超长 ⇒ 稳定 hash 后缀

- GIVEN 一个 server + tool 组合产生的名字**超出长度上限**
- WHEN 客户端注册该工具
- THEN 注册名 MUST 追加**可复现**的 hash 后缀
- AND 同样的输入 MUST 每次得到同样的名字

#### Scenario: 工具受审批门约束

- GIVEN 一个 MCP 工具（默认需审批）
- WHEN 宿主执行它而审批被拒
- THEN 该调用 MUST 被拒绝
- AND MUST NOT 执行工具

### Requirement: 客户端 MUST 完整拉取工具列表

客户端 MUST 跟随服务端返回的分页游标，直到没有后续游标为止（否则 MUST 视为失败）。

未就绪的 server MUST NOT 阻塞其它 server 或主流程；其工具在就绪前 MUST NOT 出现在声明集里。

#### Scenario: 分页必须跟完

- GIVEN 服务端分两页返回工具列表
- WHEN 客户端拉取
- THEN 客户端 MUST 跟随游标取完两页
- AND 两页的工具 MUST 都被注册

#### Scenario: 慢 server 不阻塞主流程

- GIVEN 一个响应很慢的 server 与一个正常的 server
- WHEN 客户端并发拉取两者
- THEN 正常 server 的工具 MUST 先可用
- AND 慢 server 未就绪前 MUST NOT 阻塞主流程

### Requirement: MCP 调用的参数与结果 MUST 正确往返

客户端 MUST 把宿主工具参数（字符串形态）**还原为 JSON 值**后再发给服务端；
参数还原失败时 MUST 按原字符串送出。

服务端返回的内容块中，客户端 MUST 取其中的**文本块**；
非文本块 MUST 被忽略并记录告警。结构化内容（若存在）MUST 以 JSON 形式附在结果中。

#### Scenario: 结构化参数不被破坏

- GIVEN 一个 MCP 工具的参数 schema 声明了整数参数
- WHEN 模型传入该整数参数
- THEN 客户端发给服务端的参数 MUST 仍是 JSON 整数
- AND MUST NOT 是字符串形态的数字

#### Scenario: 工具执行错误可被模型自纠

- GIVEN 服务端以「工具执行错误」返回（结果里标记为错误）
- WHEN 客户端转换结果
- THEN 宿主侧 MUST 呈现为**工具失败**
- AND 失败原因 MUST 包含服务端的原文（供模型自纠）

#### Scenario: 协议级错误可读

- GIVEN 服务端返回协议级错误（未知工具等）
- WHEN 客户端处理该错误
- THEN 宿主侧 MUST 呈现为工具失败
- AND 失败原因 MUST 可读
- AND MUST NOT 使宿主崩溃

> **协议口径**：规范修订 `2025-11-25`（只支持该修订）。本期只做 **client** + 只做 **tools**。
> （本段附于文末：openspec 的 delta 只取 `### Requirement:` 段。）
