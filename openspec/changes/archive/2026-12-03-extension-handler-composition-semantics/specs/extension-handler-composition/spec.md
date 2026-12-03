# Spec — 扩展 handler 组合语义与失败策略（Pi #54）

## ADDED Requirements

### Requirement: 订阅 MUST 能声明自己的组合语义

每个扩展事件订阅 MUST 能声明其**组合语义**（通知 / 就地变更 / 链式 / 门控 / 覆盖），
并据此决定它与**同一主题上其他订阅**的叠加方式。

通知类订阅 MUST NOT 改写事件载荷（其改写 MUST 被回滚）；
就地变更订阅的载荷改写 MUST **累积**（后续订阅 MUST 能看到前一个的改写）；
链式订阅 MUST 能**认领**事件（认领后后续订阅 MUST NOT 再执行）；
门控订阅 MUST 能拒绝事件；
覆盖订阅的载荷 MUST 由**最后一个实际写入**的覆盖订阅决定。

#### Scenario: 通知订阅的改写被回滚

- GIVEN 一个通知语义的订阅，它把事件载荷的 `injected` 置为真
- WHEN 派发该主题
- THEN 事件载荷 MUST NOT 含 `injected`

#### Scenario: 就地变更订阅的改写累积

- GIVEN 两个就地变更订阅，第一个写入 `first`，第二个写入 `second`
- WHEN 派发该主题
- THEN 事件载荷 MUST 同时含 `first` 与 `second`
- AND 第二个订阅 MUST 能观察到 `first`（链式传递）

#### Scenario: 链式认领后后续订阅不再执行

- GIVEN 一个链式订阅（认领事件）与另一个链式订阅（计数）
- WHEN 派发该主题
- THEN 计数订阅 MUST NOT 被执行
- AND 事件载荷 MUST 保留认领者写入的内容

#### Scenario: 覆盖订阅以最后一个写入者为准

- GIVEN 三个覆盖订阅：第一个写 `who=first`，第二个写 `who=second`，第三个不写
- WHEN 派发该主题
- THEN 事件载荷的 `who` MUST 为 `second`（第三个未写入 ⇒ 不构成覆盖）

### Requirement: 订阅 MUST 能声明自己的失败策略

每个扩展事件订阅 MUST 能声明其**失败策略**（fail-open / fail-closed）。

fail-open MUST 表现为：异常被记录、该订阅被跳过、事件结果不受影响。
fail-closed MUST 表现为：**门控类主题**上事件被拒绝且拒绝理由含异常信息；
**通知类主题**上 MUST 退化为「该订阅无效果」（主题不允许否决）。

#### Scenario: fail-open 不影响事件结果

- GIVEN 一个 fail-open 的门控订阅，它总是抛异常
- WHEN 派发该主题
- THEN 派发 MUST 放行
- AND 事件 MUST 记录一条诊断

#### Scenario: fail-closed 拒绝门控类主题

- GIVEN 一个 fail-closed 的门控订阅，它总是抛异常
- WHEN 派发该主题
- THEN 派发 MUST 不放行
- AND 拒绝理由 MUST 含异常信息

#### Scenario: fail-closed 在通知类主题上退化为无效果

- GIVEN 一个 fail-closed 的通知订阅，它总是抛异常
- WHEN 派发该主题
- THEN 派发 MUST 放行
- AND 事件 MUST 记录一条诊断

### Requirement: 主题级否决权 MUST 与订阅级组合语义正交

只有**门控类主题**上的取消请求 MUST 有否决效力；通知类主题上的取消请求 MUST 被丢弃。
订阅的组合语义 MUST NOT 改变这一条（组合语义决定叠加方式，不决定主题可否被否决）。

未显式声明组合语义与失败策略的订阅 MUST 采用**缺省值**：门控类主题 ⇒ 门控语义 +
fail-closed；通知类主题 ⇒ 通知语义 + fail-open。

#### Scenario: 通知类主题上的取消请求被丢弃

- GIVEN 一个通知类主题上的门控订阅，它把事件标记为已取消
- WHEN 派发该主题
- THEN 派发 MUST 放行
- AND 事件的取消标记 MUST 被清除

#### Scenario: 缺省语义由主题属性推导

- GIVEN 目录里的一个门控类主题与一个通知类主题
- WHEN 查询它们的缺省组合语义与缺省失败策略
- THEN 门控类主题 MUST 得到门控语义与 fail-closed
- AND 通知类主题 MUST 得到通知语义与 fail-open

### Requirement: 组合语义 MUST 有可执行的规范文档

扩展事件面 MUST 有一份规范文档，明确写出：两层模型、规则集（R1–R6）、五类组合语义、
失败策略、派发算法、点位表、与工具 hook 面的关系、并发说明与扩展作者示例。

#### Scenario: 规范文档存在且覆盖要点

- GIVEN 扩展事件面的规范文档
- WHEN 阅读它
- THEN 它 MUST 含两层模型、规则集、五类语义表、失败策略表、派发算法、点位表
- AND 它 MUST 说明与工具 hook 面的正交关系
- AND 它 MUST 给出扩展作者示例
