# 扩展事件面规范（Pi #53 / #54）

> **状态**：本仓实现（`include/agenticdsl/contract/iextension_registry.h` +
> `src/common/extensions/extension_registry.{h,cpp}`）。
> **范围**：扩展面（`.so` 插件）的**订阅 / 组合 / 失败**语义。**不是** bus 观测面的规范
> （bus 侧见 ADR-0068 附录 A）。

## 一、两层模型

扩展事件有两层正交的属性，混用会读不懂代码：

| 层 | 谁决定 | 取值 | 回答的问题 |
|----|--------|------|-----------|
| **主题级** | **目录**（`extension_event_catalog()`，固定） | 通知类 / 门控类 | 「这个点位**允许**被否决吗？」 |
| **订阅级** | **每个订阅自己**（`subscribe_extension_event` 的参数） | 通知 / 就地变更 / 链式 / 门控 / 覆盖 | 「同一主题上**多个** handler 怎么叠加？」 |

推导关系（`default_handler_kind` / `default_failure_policy`）：
门控类主题 ⇒ 默认 `kGate` + `kFailClosed`；通知类主题 ⇒ 默认 `kNotify` + `kFailOpen`。

## 二、规则（实现即判据）

- **R1（主题级否决权）**：只有**门控类主题**上的取消请求有否决效力；
  通知类主题上的取消请求**一律丢弃**。
  ⇒ 「通知」的语义是**知情**，不是「否决」；一个通知型订阅卡不住整条链路。
- **R2（订阅级组合语义）**：见下表。
- **R3（失败策略）**：见下表。
- **R4（链式认领）**：`kChain` 订阅用 `event.chain_resolved = true` 认领链条；
  认领后**后续 handler 不再执行**（链式语义 = 首个产出结果者胜出）。
- **R5（门控理由）**：多个门控 handler 都拒绝时，**第一条理由保留**，
  后续理由追加进 `event.warnings`（诊断不丢信息）。
- **R6（失败 handler 无效果）**：handler 抛异常 ⇒ 它已做的改写被**回滚**
  （该 handler 视为「没有发生」）。

## 三、五类组合语义

| 语义 | 枚举 | 多个 handler 的叠加方式 | payload | 取消请求 |
|------|------|------------------------|--------|---------|
| **通知** | `kNotify` | 全部按注册顺序执行 | 本 handler 的改写被**回滚**（知情不改） | 丢弃 |
| **就地变更** | `kTransform` | 全部按注册顺序执行；后一个看到前一个的改写 | 改写**累积** | 丢弃 |
| **链式** | `kChain` | 按序执行；**首个认领者**（`chain_resolved`）之后**不再执行** | 认领者可改写 | 丢弃 |
| **门控** | `kGate` | 全部按注册顺序执行（否决理由可叠加） | 可改写 | **有否决效力**（门控类主题上） |
| **覆盖** | `kOverride` | 按序执行；**最后一个实际写入 payload 的** handler 胜出 | 只有一个版本生效 | 丢弃 |

> **为什么「覆盖」以「实际写入」为准**：一个什么都不做的 handler 不该把前一个的改写抹掉。
> 「最后一个**写入者**胜出」比「最后一个**执行者**胜出」更符合直觉，也更安全。

## 四、失败策略

| 策略 | 枚举 | handler 抛异常时 |
|------|------|------------------|
| **fail-open** | `kFailOpen` | 记 `warnings`、跳过该 handler、**事件结果不受影响** |
| **fail-closed** | `kFailClosed` | **门控类主题**上 ⇒ 事件被拒（`cancel_reason` 记录异常）；**通知类主题**上 ⇒ 退化为「该 handler 无效果」（主题不允许否决 ⇒ 无处可拒） |

> **为什么门控点的缺省是 fail-closed**：门控扩展点是**治理**面（可阻断一次工具调用）。
> 若插件崩溃就放行 ⇒ 治理意图被一个 bug 静默作废 ⇒ 与 ADR-0069 §8.1「谁拥有治理路径，
> 谁负责它的开关」同源。通知点没有治理语义 ⇒ fail-open 是正确的缺省。

## 五、派发算法（实现即顺序）

```
对同一主题的订阅（按注册顺序）：
  1. 若该订阅是 kChain 且链条已被认领 ⇒ 跳过
  2. 快照 payload / cancelled / cancel_reason
  3. 调用 handler（异常 ⇒ 回滚快照 + 按失败策略处理 + 继续下一个）
  4. 按订阅语义收尾：
       kNotify    ⇒ 回滚 payload；丢弃取消请求
       kTransform ⇒ 保留（累积）
       kChain     ⇒ 保留 chain_resolved（认领 ⇒ 后续跳过）
       kGate      ⇒ 保留取消；理由按 R5 处理
       kOverride  ⇒ 若 payload 变了 ⇒ 记为「覆盖版本」
派发结束：
  5. 若有覆盖版本 ⇒ payload = 该版本
  6. 若主题是通知类 ⇒ 丢弃取消（cancelled = false）
  7. 返回 !cancelled
```

## 六、点位表（目录 = 单一真源）

| 主题 | 类别 | 门控 | 派发点 | 被拒后果 |
|------|------|------|--------|---------|
| `session.start` | session | 否 | harness run 入口 | —— |
| `session.end` | session | 否 | harness run 出口 | —— |
| `session.before_compact` | session | **是** | 压缩路径 | 拒绝压缩 |
| `input.received` | input | 否 | harness run 入口 | —— |
| `turn.start` | turn | 否 | 每轮开始 | —— |
| `turn.decision` | turn | **是** | 决策点 | run 以 error 结束（可改写 `decision` ⇒ 本轮不执行工具） |
| `turn.end` | turn | 否 | 每轮结束 | —— |
| `message.assembled` | message | **是** | 请求组装后（provider 调用前） | run 以 error 结束（`ExtensionDenied`） |
| `tool.before_call` | tool | **是** | 工具执行前（逐调用） | 该调用不执行，但仍回填错误结果 |
| `tool.after_call` | tool | 否 | 工具执行后 | —— |
| `model.selected` | model | 否 | provider 调用前 | —— |
| `model.response` | model | 否 | provider 响应后 | —— |
| `compact.before` | compact | **是** | 压缩执行前 | 拒绝压缩 |
| `compact.after` | compact | 否 | 压缩执行后 | —— |

> ⚠️ **目录只列已接线的主题**。计划中未接线的主题（如 `session.before_fork` /
> `session.before_switch`）**不进目录** ⇒ 插件订阅它们会被**拒绝**（返回 token 0），
> 而不是订阅到一个永远沉默的主题（假绿的主要来源）。

## 七、与 hook 面的关系（正交）

| | hook 面（ADR-0069） | 扩展事件面（本规范） |
|---|-------------------|-------------------|
| 粒度 | **一次工具调用**（pre / post） | **生命周期点位**（turn / message / tool / model / session） |
| 能力 | 改参 / 拒绝 / 改结果 | 拒绝 / 改写 payload / 修剪上下文 |
| 载体 | `IToolHookRegistry` | `IExtensionRegistry` |
| 失败策略 | `HookErrorPolicy{FailClosed, FailOpen}` | `ExtensionFailurePolicy{kFailClosed, kFailOpen}` |
| 归属 | 宿主拥有，loader 转发 | 宿主拥有，loader 转发（**同一条规则**） |

两者**正交且可同时使用**：hook 改「这一次调用怎么执行」，扩展事件改「这次生命周期怎么走」。

## 八、并发

订阅表加锁；handler 在**锁外**调用（handler 可再订阅/退订 ⇒ 不自锁）。

⇒ **并行工具批次**（ADR-0091 §二.3）里 handler **可能并发执行** ⇒ handler 实现必须
线程安全。

> ✅ **并发契约已有 ADR 归属（2026-12-03）**：**ADR-0091 §二.7.2 H1–H7**
> （可重入 / 查找只读 / 卸载前置条件 / 共享状态自负责 / warnings per-call /
> 扩展 handler 同理 / 顺序非契约）。本节描述的是**可观测行为**，
> 契约条款以该 ADR 为准（**含扩展侧的卸载前置条件**，与上面「生命周期」段同款纪律）。

## 九、扩展作者示例

```cpp
#include <agenticdsl/contract/iextension_registry.h>

// 插件侧：经 canonical ABI 注册（声明在 contract 头，勿自行 extern "C"）
extern "C" void pdk_register_extension(agenticdsl::IExtensionRegistry& registry) {
  // 门控：阻断一次危险工具调用（失败策略 fail-closed ⇒ 插件崩了不放行）
  registry.subscribe_extension_event(
      "tool.before_call",
      agenticdsl::ExtensionHandlerKind::kGate,
      agenticdsl::ExtensionFailurePolicy::kFailClosed,
      [](agenticdsl::ExtensionEvent& event) {
        const auto tool = event.payload.value("tool", std::string());
        if (tool == "fs/write") {
          event.cancelled = true;
          event.cancel_reason = "fs/write is not allowed by policy";
        }
      });

  // 就地变更：给 payload 加一个字段（累积语义）
  registry.subscribe_extension_event(
      "turn.decision",
      agenticdsl::ExtensionHandlerKind::kTransform,
      agenticdsl::ExtensionFailurePolicy::kFailOpen,
      [](agenticdsl::ExtensionEvent& event) { event.payload["audited"] = true; });

  // 上下文修剪：把 system 消息剔掉（模型看不见）
  registry.subscribe_context_transform(
      [](std::vector<agenticdsl::ChatMessage>& messages) {
        messages.erase(std::remove_if(messages.begin(), messages.end(),
                                       [](const agenticdsl::ChatMessage& m) {
                                         return m.role == "system";
                                       }),
                       messages.end());
      });
}
```

> **生命周期**：handler 是插件 `.so` 内的可调用体 ⇒ 宿主在 `dlclose` **之前**必须清空
> 订阅（`ExtensionRegistry::clear()`），否则卸载后调用即跳进已释放的代码。
