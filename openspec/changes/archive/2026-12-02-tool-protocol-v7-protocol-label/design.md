# 设计 — V7 协议标注

> 决策依据：ADR-0091 §二.7.3（Q3-A 裁决）+ §二.4（不得静默降级）+ §三（阶段 F 退出条件）。
> 本设计**不反转**任何 ADR 决策。

## D1 — 打标位置：执行回路收尾处，唯一一次

`execute_tool_calls`（`include/agenticdsl/tools/tool_call_executor.h`）在
「结果产出之后、回填消息构造之前」打标：

```
结果产出（local_reject / backend / 内建回路）
  → latency / chain_id / usage
  → ★ protocol 标注（唯一一次）
  → tool.execution.end 事件
  → 回填消息（内容含 meta ⇒ 模型也能看到标注）
  → 输出截断（#39）
```

ADR-0091 §二.7.3 规定「backend 返回后、截断前」；本实现取该窗口的**最前点**，
额外收益：回填给模型的 `role:"tool"` 消息里也带标注（meta 透传）。

**metis 命中的「两份物理代码」风险如何被规避**：
- 执行回路的 `local_reject`（hidden / 审批拒绝 / 未注册）—— 三者都在**同一个** if/else 里
  产出结果 ⇒ 打标点覆盖它们；
- Coordinator 侧的拒绝分支 —— Coordinator 是**后端**（`backend->execute(...)`），
  其结果同样经过打标点 ⇒ 覆盖。
⇒ **只有一个打标点** ⇒ 不存在漏标；只打一次 ⇒ 不存在重标覆盖。

## D2 — 键与值域

```cpp
enum class ToolCallProtocol { kUnset = 0, kNativeToolCall, kFreeText };
inline constexpr const char* kToolProtocolKey = "protocol";
```

| 值 | `meta["protocol"]` | 何时产生 |
|---|---|---|
| `kNativeToolCall` | `"native_tool_call"` | 能力位 = true（原生协议） |
| `kFreeText` | `"free_text"` | 能力位 = false（自由文本 fallback） |
| `kUnset`（默认） | **键缺席** | 回路之外（DSL / `loop_agent` 路径） |

`kUnset` 是**默认值** ⇒ 既有调用点（`execute_tool_calls` 的其它调用者）零修改即保持
「键缺席」语义 ⇒ 符合 ADR-0091 §二.7.3「回路之外产生的 ToolResult 键缺席」。

## D3 — 阶段 F：不适用（不是「跳过」）

ADR-0091 §三：「**阶段 F 的退出条件** = 阶段 A 落地（F 的全部收益被 A 覆盖）⇒ 移除 F 的
序列化分支；F 与 A **不得并存**」。阶段 A 已于 2026-11-29 落地（`2f89345`）⇒
F 的序列化分支**从未实现**（全仓 `protocol_stage` 零命中）⇒ `protocol` 与 `protocol_stage`
两键互斥**天然成立**。

本 change MUST NOT 引入 `protocol_stage` 键（那等于把一个已过期的临时形态复活）。
判据记为「不适用 + 留证」（断言：无结果含 `protocol_stage`）。

## D4 — 「不得降级」的可观测形式

ADR-0091 §二.4：「provider 支持但调用失败 ⇒ **不得**降级为 free_text」。
纯行为断言不够（解析器被调用但结果被忽略，同样是违规），故给自由文本解析器加
**调用计数**（`free_text_parse_count()`，原子）：

- 原生路径（能力位 = true）**永不**调用解析器（实现上由 `!native_mode` 守卫）；
- 判据：capability=true + provider 返回 `InvalidRequest` ⇒
  ① 错误照上报（`ok=false`，`error_message` 含 `InvalidRequest`）；
  ② 解析器调用计数**不变**。

⚠️ 计数是**测试可观测性挂钩**：生产路径不读它（只有测试读）；写入是原子的。
