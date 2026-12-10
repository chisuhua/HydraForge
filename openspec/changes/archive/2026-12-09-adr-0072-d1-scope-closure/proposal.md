# ADR-0072 §D1 未实现项收敛（`adr-0072-d1-scope-closure`）

**来源**：作者 2026-12-09 裁决（同意「A′/B′/C′/D′」建议）；建议本身经 **librarian**（外部事实）
与 **metis**（隐藏意图/歧义/边界，6 个 deal-breaker）复审后修订，再经 **oracle** 两轮（REJECT → REJECT，
形态 SHIP-with-fixes）修订。
**能力**：`adr-d1-scope`（新建）
**权威文本**：[`docs/adr/adr-0072-amendment-d1-scope.md`](../../docs/adr/adr-0072-amendment-d1-scope.md)
—— 本 change 的实现面必须与它**逐条一致**；本文件若有旧口径残留，**以 amendment 为准**。

## Why

ADR-0072 §D1（2026-08-03 签批）要求「工具节点支持流式」，其「实施」清单里 **4 项 ❌ 至今未实现**，
而每碰一次 D1 就要重吵一次「到底算不算实现」——**2026-12-09 同一批已咬两次**。根因不是缺实现，
是**决策文本与落地形态长期并存、且仓里还有第二条相反指令**。

实测（2026-12-09，逐条可复跑；完整证据表见 `design.md` §D0）：

| # | 事实 | 证据 |
|---|---|---|
| F1 | ADR-0060 写着「如果未来需要 yield 式 API，可以在 `call_tool` 返回值上加 `stream_handle` 字段」 | `docs/adr/adr-0060-agent-composition.md:276`（修改前） |
| F2 | **DSL `stream: true` 路径不发任何事件**（只有 sink）；事件需 `bus != nullptr`，`dsl_call` **不经 coordinator** | `grep -c tool.execution src/modules/executor/node_executor.cpp` = 0；`node_executor.cpp:586-590` |
| F3 | 流式路径**不执行任何 redaction** ⇒ **单块内也不保证**：生产者原样推、coordinator **先发 bus 再调 sink**、post-hook 在工具返回后才跑 | `pdk/shell_tools/src/pdk_entry.cpp:135-148`；`tool_coordinator.cpp:749-763`、`:765-791` |
| F4 | `IStreamHandle` 与 `IGenerationStream` **只在 consumer pull 形状上相同**（`i_stream_handle.h:4` 明写「独立于 IGenerationStream」）⇒ 「复用模式」是**形状参照，非代码复用** | `include/agenticdsl/contract/i_stream_handle.h:4` |
| F5 | `ToolResult` 是**可 JSON round-trip 的终态信封**（`to_json`/`from_json`），且被事件与会话**独立持有** ⇒ 它不应承载**活跃消费资源** | `src/core/types/tool_result.h:139-146`；`event_builder.h:43-48`；`bus_event.h:22-27` |
| F6 | `ToolResult` 经**4 条可核实链**进入发布面（17 头传递 include） | `itool_hook_registry.h:9`；`iinteraction_bus.h:11→bus_event.h:12`；`iagent_hook_registry.h:16→itool_hook_registry.h:9`；`ievaluator.h:5→execution_trace.h:4` |

**外部事实（librarian）**：工具输出的增量在 MCP / A2A / OpenAI / Anthropic / LangChain /
LlamaIndex / Agents SDK **全部是 push**；唯一 pull 反例（Semantic Kernel `InvokeStreamingAsync`）
要求**函数本身写成流式函数**，且 auto-invoke 仍走单结果 ⇒ **没有任何一家把 pull 句柄挂在「工具结果」上**。

## What Changes

1. **A′｜`ToolResult` 是终态值信封**：保持可拷贝、**不承载指针式所有权成员**；
   理由 = 终态语义（round-trip）+ 独立持有（事件/会话）+ 单消费者与生命周期 + 发布面（4 条链）；
   **落点** = 独立的 `ToolOperation`（终态结果 + 流 + 状态查询/取消），**不得回塞 `ToolResult`**。
2. **B′｜覆盖矩阵 + payload 两位置如实登记**（0 代码）：矩阵按**执行路径 × 通道**，含必要条件
   （事件需 `bus != nullptr`；sink 需 `stream:true && sink!=nullptr`；`dsl_call` **仅回放**）；
   payload 的 `session_id` 有**两个位置 + 缺省语义差异**（agent 空则省略键 / coordinator 总是写空串）。
3. **C′｜流式脱敏**：**写实现状（当前零保证，单块内也不保证）** + 目标契约（单块内尽力而为、
   跨块不保证、已流出不可撤回）；**4 个外发面**（coordinator→bus / coordinator→sink /
   agent 回路→bus / NodeExecutor→sink）；代码留后（归 `adr-0072-d1-stream-redaction`）。
4. **D′｜走 amendment，不就地改 §D1**：新写 `docs/adr/adr-0072-amendment-d1-scope.md`
   （照 ADR-0089 v1.4 先例）；§D1 决策块只加指针；**ADR-0060:276 同 batch 改**（消除相反指令）；
   ADR-0072 附录 A 的旧事件名与 §影响范围 的旧路径标注**同 batch 订正**。
5. **机判守卫**：语义层（编译期可拷贝 + 拷贝独立性 + JSON round-trip）+ 文本层（复活点标记）双层；
   ≥4 种负向对照实测变红。
6. 两个后续提案落盘：`adr-0072-d1-stream-redaction`、`tool-execution-event-contract-unification`。

## Out of Scope

- ❌ **④（post-hook 收 stream）的代码** ⇒ 归 `adr-0072-d1-stream-redaction`（**签批前置**）。
- ❌ **payload 代码归一 / DSL 补发射 / `dsl_call` 实时化** ⇒ 归 `tool-execution-event-contract-unification`。
- ❌ **改运行时默认**（如「敏感工具默认关闭流式」）⇒ 属代码变更，须另立 change。
- ❌ **Evidence Gate 真实 3 模型重测**（ADR-0072 翻 ✅ 的硬前置，仍未做）。
- ❌ 不改 D1 的**技术目标**（「工具输出实时可见」不变），只收敛**实现形态的表述**。
- ❌ 不动 `IStreamHandle` 契约、不动 `stream_chunk` 签名。

## Acceptance Criteria

- [ ] **AC-1** amendment 六段齐备；§D1 决策块**只加指针**（未就地扩写）；amendment ≤ 250 行、决策子节 ≤ 40 行。
- [ ] **AC-2** amendment 明写「**不改变 ADR-0072 整体 Status**」（仍 🟡 Partial：④ 未决 + Evidence Gate 未做）。
- [ ] **AC-3** **ADR-0060:276** 的祈使句已改为指向本决策，且**每一处** `stream_handle` 提及**带否定词**
      （`不得` / `不采用`）—— **不禁止该字面量出现**（否定句自然含它；按「字面量不存在」判会确定性变红）。
- [ ] **AC-4** ADR-0072 附录 A 的旧事件名 `tool.execution.stream.chunk` **每次出现都带取代标记**
      （不是「字面量为零」——那处是有意的历史说明）；§影响范围 的旧路径标注**带订正标记**。
- [ ] **AC-5** `docs/specs/dsl.md` REQ-W4-001-B 含：覆盖矩阵（含必要条件与 `dsl_call` 仅回放）+
      **「当前流式路径不执行任何 redaction」**（不得写成「只保证单块内可判定」——实现落地前那是假话）+
      payload 两位置与缺省语义差异。
- [ ] **AC-6** ADR-0068 附录 A：`session_id` **在 payload 栏**（不是只写在备注）+ 两位置与缺省差异 + 覆盖边界。
- [ ] **AC-7** 守卫：语义层（编译期 `is_copy_constructible` / 拷贝独立性 / JSON round-trip）+
      文本层（复活点标记）**双层**；**≥4 种负向对照实测变红**（注入 `unique_ptr` / 注入 `shared_ptr` /
      恢复 ADR-0060 肯定句 / 恢复 ADR-0072 旧事件名无标记 / 删除 amendment 指针）。
- [ ] **AC-8** 两个后续提案已落盘并进索引（`adr-0072-d1-stream-redaction` /
      `tool-execution-event-contract-unification`，后者含 3 个**独立**工作项）。
- [ ] **AC-9** 全量门禁零回归（root `ctest -LE must_realllm`、examples 51/51、evolution 9/9、
      `adr_lint` ✓、`docs_drift_audit` 0/0、`check_spec_baseline`、`rddf_status`、索引 `--check`、
      `openspec validate --strict`）。
