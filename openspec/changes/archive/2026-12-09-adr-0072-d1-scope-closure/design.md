# Design — ADR-0072 §D1 未实现项收敛

> 本文件是**事实与取舍**的落点（供 architect 起草 amendment 与 oracle/critic 复核）。
> 每条事实都给出可复跑命令，避免下一轮重新考古。

## D0 事实清单（2026-12-09 实测）

| # | 事实 | 复跑命令 / 位置 | 用途 |
|---|---|---|---|
| F1 | ADR-0060 有相反祈使句：`call_tool` 返回值上加 `stream_handle` 字段 | `sed -n '276p' docs/adr/adr-0060-agent-composition.md` | amendment 必须**同 batch** 改它，否则两条相反指令并存 |
| F2 | DSL `stream: true` 路径**不发事件** | `grep -c "tool.execution" src/modules/executor/node_executor.cpp` → 0 | 覆盖矩阵的「❌」单元 |
| F3 | 事件只在注入 coordinator 时发；引擎默认不注入 | `node_executor.cpp:586-590`；`src/core/engine.cpp:115-116` | 同上 + 「默认路径零变化」 |
| F4 | `session_id` 键位两形态：agent 回路放 **args**、coordinator 放 **meta**；`start`/`end` 同样 | `tool_call_executor.h:104-120`；`tool_coordinator.cpp:100-111` | 只归一 `update` 会与自家 start/end 不一致 ⇒ 本批只**登记** |
| F5 | `IStreamHandle`（3 consumer + 2 producer）与 `IGenerationStream`（`next/is_active/error`）**同形** | `include/agenticdsl/contract/i_stream_handle.h:23-35`；`src/common/llm/llm_types.h:60-68` | ②「复用模式」= **解释偏差**，不是「不采用」 |
| F6 | `stream_handle` 全仓 10 命中全是既有运行时实现 | `grep -rn stream_handle src/ include/ pdk/ tests/` | 守卫**必须作用域化**（全仓 == 0 必红） |
| F7 | ④ 的现状：`apply_post_hooks` 只在结束时调一次；`PostHook` 无流参数 | `tool_coordinator.cpp:790`；`itool_hook_registry.h:36` | ④ 的实现代价与语义风险 |
| F8 | chunk 有 **2 个** sink 出口（增量 + 回退），回退路径**绕过** `stream_chunk` | `node_executor.cpp:280-285` / `:293-300` | C′ 的「2 汇点」而非「1 个发射点」 |
| F9 | R13.4 `redact_trace_fields` 在 **example** 内，输入 `json + sensitivity`；chunk 是裸 `string`，`ToolCallContext` 无 sensitivity | `examples/pdk_chat_demo_evolution/evolution_session.cpp:582` | 「与 R13.4 共用口径」不成立，只能「共享分级词表」 |
| F10 | `stream_chunk` 签名 `std::function<void(std::string)>`（不可拒不可改）；所在头在 `PDK_HEADER_DEPS`，且被 4 个 17-头 include | `src/common/policy/execution_policy.h:151`；`scripts/sync-pdk.sh:50` | 改签名 = 发布面变更 ⇒ C′ 明确**不改签名** |

## D1 为什么走 amendment 而不是就地改 §D1

- §D1 正文已 **53 行**（`adr-0072-dsl-node-extensions.md:95-147`），而附录 A 自己引用了
  architect 契约「Decision 章 ≤ 40 行」⇒ 就地长会**违反它自己声明的规则**。
- 仓内已有先例：`adr-0089-v1-4-amendment-soft-deprecate-cpp-agent-loops.md`（独立 amendment 文件，
  决策块只加指针）。
- ADR-0072 **没有 §Verification 章**（章节：状态/领域/关联/背景/决策/不变量/风险/替代方案/
  影响范围/后续/复审节点/附录 A）⇒ 判据**新增在 amendment**，不是「改 Verification」。

## D2 「不采用」的措辞模板（防第三次复活）

```
不采用（决策：ToolResult 保持可拷贝值类型；stream_handle 字段永不引入）
理由：① ≈15 处接口/成员级按值传递（itool_hook_registry.h / bus_event.h / event_builder.h /
      session.h / tool_execution_backend.h …）；② itool_hook_registry.h 属 PDK_CONTRACT_DEPS
      ⇒ 改 ToolResult 的拷贝性/布局 = 发布面 ABI 断；③ pull 的主流形态是「显式流式函数」
      （Semantic Kernel InvokeStreamingAsync），auto-invoke 仍走单结果。
替代：推送走 ToolCallContext::stream_chunk；拉取由 IStreamHandle（sink 侧 next()）承担。
若未来真的要「结果携带流」：走 <此处的落点>，不得塞进 ToolResult。
```

**关键是最后一行**：不给落点，下一次仍会有人往 `ToolResult` 里塞。

## D3 覆盖矩阵（进 amendment 与 `docs/specs/dsl.md`）

| 通道 | agent 回路（`tool_call_executor.h`） | DSL + coordinator 注入 | DSL 无 coordinator |
|---|---|---|---|
| `tool.execution.update` 事件 | ✅ | ✅（coordinator **包裹** ctx.stream_chunk，sink 仍收到） | ❌ **无事件** |
| `stream_sink` | ❌（无 sink） | ✅ | ✅ |
| 增量是否实时 | — | ✅（工具产增量时） | ✅（工具产增量时） |
| 回退切片回放 | — | ✅（无增量时） | ✅（无增量时） |

⇒ 结论句：**「边跑边看」由 `sink` 承担；事件通道只覆盖两条路径**，不能笼统说「已被覆盖」。

## D4 ④ 为何只写 spec、代码留后

- 语义风险：`apply_post_hooks` 是**一次调用返回一个 `ToolResult`**（`modify_result` 布尔）；
  per-chunk 调用会让「改这一块」与「改整份结果」混淆，fail-closed 会退化成「一个 chunk 出错即整调用失败」。
- 物理边界：跨 chunk 的敏感信息（密钥被切成两块）**逐块 redaction 物理上做不到**；
  而 UTF-8 carry 已由生产者（插件内 static `utf8_complete_prefix_len`）持有，宿主再加一层就是**切两次**。
- 成本：要「可拒/可改」就得改 `stream_chunk` 签名（F10）⇒ 发布面 + 双仓同步，**比 A′ 反对的改动更大**。
- 因此本批只落一条**诚实的契约**：「流式 redaction 尽力而为、不保证跨块、已流出不可撤回」，
  并把 2 汇点 + 决策点写进后续提案。

## D5 守卫为何作用域化

F6：`stream_handle` 是既有运行时实现的**文件名词根** ⇒ 全仓 `== 0` 必红。
判据必须落在「**信封（`ToolResult`）不携带流**」这一条上，另配 `ToolStreamHandle` 命名守卫
（防半成品命名复活）与「ADR 措辞 + 锚点」判据。

## D6 角色约束（决定分段）

`arch_paths = [docs/adr, docs/architecture, docs/specs]`（`.rddf/config/arch-docs.json`）⇒
amendment / ADR-0060 / ADR-0068 / `docs/specs/dsl.md` 在 **architect** 写集内；
`scripts/`、`tests/CMakeLists.txt`、`docs/active-status.md`、`openspec/changes/**` **不在**
⇒ 守卫与收口必须切回 **builder**。architect **不能勾 `tasks.md`**（那也在 builder 写集）。
