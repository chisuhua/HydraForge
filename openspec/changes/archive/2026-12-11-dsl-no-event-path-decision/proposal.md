# Proposal — DSL 无事件路径的覆盖面：**决定**（不补发射）

> 来源：`.rddf/improvements/tool-execution-event-contract-unification.md` **工作项 ②**
> （「明确『DSL + 无 coordinator / 无 bus』是否**应当**有事件；若应当 ⇒ 补发射；若不应当 ⇒ 契约显式写明
> 该路径只有 sink，并给出理由」）。
> 本 change **只做决策登记**（零代码改动）。

## Why

**现状（2026-12-11 实测）**：DSL 路径的工具事件覆盖**取决于两个注入**：

| 条件 | 后果 |
|---|---|
| 无 `bus` | coordinator 的 start / end / update **全部不发**（`emit_tool_execution_event` 里 `if (!bus) return;`） |
| 无 coordinator | `NodeExecutor` 直连注册表（`node_executor.cpp:603`/`:623`）⇒ **零事件**（该路径不构造 `EventBuilder`） |

⇒ 「DSL 无事件」在 D3 矩阵里被登记为 **as-built 已知缺口**，但**从未在决策层回答过**
「它**应当**有事件吗」—— 这正是工作项 ② 要求补的。

## What Changes

1. **决策：DSL 无 coordinator / 无 bus 路径**不应当**发 `tool.execution.*` 事件**（**非缺陷**）。
2. **理由**（写进契约，三条）：
   - **单点发射**是 ADR-0068 的核心契约（执行侧**单点**发射，执行回路 MUST NOT 重复发射）。
     若 `NodeExecutor` 也发 ⇒ 两个发射点 ⇒ 要么重复（违反契约），要么引入仲裁机制
     （复杂度远超收益）。
   - 事件的**价值**在跨会话 / 跨进程的观察（审计 / 多订阅方 / TUI）。DSL 单进程内的实时输出
     由 `stream_sink` 提供 ⇒ 事件**不是**唯一通道。
   - 「无事件」≠「无观察」：该路径仍有 sink（增量）+ 工具结果（写上下文）+ trace。
3. **契约同步**：ADR-0072 v1.1 amendment §D3 矩阵加「**该路径应发事件吗**」一列；
   `docs/specs/dsl.md` REQ-W4-001-B 同步；ADR-0068 附录 A 注明「发射前提 = `bus != nullptr`」。
4. **守卫**：D3 矩阵 MUST 含「不应当发事件」的**决定 + 理由 + 「非缺陷」标注**（机判，防后人误读成待修缺口）。

## Out of Scope

- **工作项 ③**（`dsl_call` 实时化）—— 独立 change。
- **补发射**（本 change 的结论是**不补**）。
- `tool.execution.update` 的**覆盖矩阵其余格子**（agent 回路 / coordinator+bus 等已登记）。
- 事件命名与 payload 形状。

## Acceptance

- [ ] **AC-1** ADR-0072 amendment §D3 矩阵含「该路径应发事件吗」一列，且无 coordinator / 无 bus
      两行分别为「**否**（非缺陷）」+ 理由。
- [ ] **AC-2** `docs/specs/dsl.md` 的对应矩阵同步同一决定与理由（口径一致）。
- [ ] **AC-3** ADR-0068 附录 A 注明发射前提（`bus != nullptr`），使读者不会把「无事件」读成事件缺失。
- [ ] **AC-4** 守卫机判该决定与理由存在（**非空断言**：删掉「非缺陷」标注必须变红）。
- [ ] **AC-5** 零代码改动、零回归。
