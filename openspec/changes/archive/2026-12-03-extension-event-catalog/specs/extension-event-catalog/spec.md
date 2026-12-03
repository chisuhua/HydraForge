# Spec — 扩展事件目录与门控面（Pi #53）

## ADDED Requirements

### Requirement: 扩展事件目录 MUST 是订阅面的单一真源

宿主 MUST 提供一份**机器可读**的事件目录（`extension_event_catalog()`），
每个条目 MUST 含主题名、事件类别（session / turn / message / tool / model / compact / input）、
语义类别（通知类 / 门控类）与说明。目录 MUST 只列**已接线**（有真实派发点）的主题。

订阅一个**不在目录里**的主题 MUST 被拒（返回 token 0），MUST NOT 静默接受。

#### Scenario: 目录结构可判

- GIVEN 扩展事件目录
- WHEN 遍历全部条目
- THEN 主题名 MUST 唯一
- AND 7 个事件类别 MUST 全部出现
- AND 通知类与门控类 MUST 都存在

#### Scenario: 未知主题订阅被拒

- GIVEN 一个扩展注册对象
- WHEN 订阅主题 `no.such.topic`
- THEN 订阅 MUST 返回 token 0
- AND 注册对象 MUST NOT 记录该订阅

#### Scenario: 未知主题派发是可观测的 no-op

- GIVEN 一个扩展注册对象
- WHEN 派发主题 `no.such.topic`
- THEN 派发 MUST 放行（不阻断调用方）
- AND 事件 MUST 记录一条 warning（诊断可观测）

### Requirement: 扩展注册对象 MUST 由宿主拥有并被 loader 转发

扩展注册对象 MUST 由**宿主**创建与持有；插件加载器 MUST 只做符号查找与实参转发，
MUST NOT 自建注册对象。宿主未注入时，插件的注册 MUST NOT 发生，且加载 MUST NOT 失败。

插件 MUST 经 canonical ABI `pdk_register_extension(IExtensionRegistry&)` 注册
（声明 MUST 位于 contract 头，插件 MUST NOT 自行 `extern "C"` 声明）。

#### Scenario: 宿主注入时插件的订阅生效

- GIVEN 宿主创建扩展注册对象并注入插件加载器
- WHEN 加载一个导出 `pdk_register_extension` 的插件
- THEN 插件的订阅 MUST 出现在**该**注册对象上
- AND 加载器 MUST 报告「有插件导出了扩展注册符号」

#### Scenario: 宿主未注入时零行为变化

- GIVEN 宿主未向插件加载器注入扩展注册对象
- WHEN 加载同一个插件
- THEN 加载 MUST 成功
- AND 插件的订阅 MUST NOT 出现在宿主的注册对象上

### Requirement: 门控类事件 MUST 可被订阅方拒绝

门控类事件的订阅方 MUST 能拒绝该事件（设置取消标记与拒绝理由），
被拒绝时派发 MUST 返回「不放行」。通知类事件的订阅方取消请求 MUST 被忽略。

#### Scenario: 门控拒绝

- GIVEN 一个门控类主题的订阅者，它把事件标记为已取消并给出理由
- WHEN 派发该主题
- THEN 派发 MUST 返回 false
- AND 事件 MUST 带取消标记与拒绝理由

#### Scenario: 通知类的取消请求被忽略

- GIVEN 一个通知类主题的订阅者，它把事件标记为已取消
- WHEN 派发该主题
- THEN 派发 MUST 返回 true
- AND 事件的取消标记 MUST 被清除

### Requirement: 扩展 handler 失败 MUST 有确定的失败策略

通知类 handler 抛异常时 MUST **fail-open**（记录诊断、不中断 agent、事件仍放行）；
门控类 handler 抛异常时 MUST **fail-closed**（事件被拒、拒绝理由记录异常信息）。

#### Scenario: 通知类异常不中断

- GIVEN 一个会抛异常的通知类订阅者
- WHEN 派发该主题
- THEN 派发 MUST 返回 true
- AND 事件 MUST 记录一条诊断

#### Scenario: 门控类异常不放行

- GIVEN 一个会抛异常的门控类订阅者
- WHEN 派发该主题
- THEN 派发 MUST 返回 false
- AND 拒绝理由 MUST 含异常信息

### Requirement: 上下文变换 MUST 作用在发给 provider 的请求上

扩展 MUST 能注册上下文变换器；该变换器 MUST 就地改写**即将下发给 provider 的消息列表**，
从而使指定消息**不出现在**该请求中。

变换器抛异常时 MUST fail-open（消息列表保持当前状态、agent 不中断）。

#### Scenario: 变换器剔除的消息模型看不到

- GIVEN 一个变换器，剔除 role 为 `system` 的消息
- AND 一个 provider 记录它收到的每一条请求
- WHEN 发起一次请求（历史含一条 system 消息）
- THEN provider 收到的请求 MUST NOT 含任何 role 为 `system` 的消息

#### Scenario: 未注册变换器时消息原样下发

- GIVEN 未注册任何上下文变换器
- WHEN 发起一次请求（历史含一条 system 消息）
- THEN provider 收到的请求 MUST 含该 system 消息

### Requirement: 工具调用 MUST 可被门控阻断且协议不断裂

门控类主题 MUST 覆盖「工具调用之前」的点位；被拒绝的调用 MUST NOT 执行，
但 MUST 仍回填一条错误结果，使模型的每个工具调用都有对应回填。

#### Scenario: 被阻断的调用不执行但仍回填

- GIVEN 一个在工具调用之前把事件标记为已取消的订阅者
- AND 一个会被调用的工具
- WHEN 模型请求一次该工具调用
- THEN 工具 MUST NOT 被执行
- AND 本轮工具调用计数 MUST 仍为 1（回填了错误结果）

### Requirement: 未注入扩展注册对象时 MUST 零行为变化

未注入扩展注册对象时，扩展面 MUST 完全不生效：既有事件、工具执行、请求组装、
用量与停止原因 MUST 与未接入扩展面前一致。

#### Scenario: 未注入时不派发扩展事件

- GIVEN 一个未注入扩展注册对象的会话
- WHEN 发起一次请求
- THEN 请求 MUST 正常完成
- AND provider 收到的消息列表 MUST 与注入前的行为一致
