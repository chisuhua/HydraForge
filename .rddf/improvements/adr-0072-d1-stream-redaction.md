# adr-0072-d1-stream-redaction

**优先级**: 🟠 P1 | **来源**: [ADR-0072 v1.1 amendment — D1 scope 收敛](../../docs/adr/adr-0072-amendment-d1-scope.md) §D4（签批前置**已满足**：amendment ✅ Approved 2026-12-10）
**阶段**: ADR-0072 D1 收尾 | **分类**: agent-runtime / security | **类型**: feature
**主题**: 流式路径的**敏感输出脱敏闸口** —— 当前流式通道**零 redaction**（单块内也不保证），本提案定义闸口落点、redaction 契约与可验收出口
**Baseline items**: （无 Pi baseline 条目；属 ADR-0072 D1 的实现债）

## Status: ✅ SHIPPED（2026-12-10，change `2026-12-10-stream-redaction-gate` 已归档）

> **已落地**：闸口接口（`IStreamRedactor`，contract 层）+ **1 个汇聚点**（`ToolRegistry::call_tool_with_context`
> 包裹 `stream_chunk`，覆盖全部增量路径）+ **2 处回放**（`tool_call` 回退 / `dsl_call`）+
> **fail-closed**（敏感 + 无 redactor ⇒ 不产流**且**禁止两类回放）+ 拒绝语义 + 流状态摘要 +
> 最小凭证规则集（复用 `credential::scan`，**遮蔽**而非整块拒绝）+ 性能门槛（闸口自身 ≤500µs/1k 块，实测 218–283µs）。
> 守卫：`tests/test_stream_redaction_gate`（11 cases / 43 assertions）+ 4 个突变体实测变红 +
> `housekeeping_stream_redaction_perf`。
>
> ⚠️ **残余风险（已登记，非本提案可解）**：① 跨块敏感词**不保证**；② 已流出**不可撤回**；
> ③ **终态**仍进模型回填 / 截断落盘 / 会话 JSONL ⇒ 本闸口只消除「post-hook 前的实时侧信道」，
> **不**等于「敏感工具不泄密」（该目标需「敏感工具默认不产流」，属 H 的 B 部分）；
> ④ 规则集不覆盖裸值 / base64 / hex / JSON 转义后的私钥形态；
> ⑤ 「流终止时 tail 语义」当前 **vacuous**（最小实现无跨块 carry）。

> ✅ **签批前置已满足**（2026-12-10）：曾作为 ADR-0072 v1.1 amendment 的 B5 前置（「无 owner 的风险契约留后」
> 不可接受），现已落盘并进索引；amendment 已 **✅ Approved**。
> ⇒ 本提案现在是**独立风险项**，不再阻塞任何东西，但仍**未被处置** ——「当前零 redaction」依旧成立。

## Why

**现状（2026-12-09 实测，必须写实）**：流式路径**不执行任何 redaction** ⇒ **单块内也不保证**。

| 外发面 | 证据 | 后果 |
|---|---|---|
| ① 生产者原样推 | `pdk/shell_tools/src/pdk_entry.cpp:135-148`（只处理 UTF-8 码点边界） | 密钥/令牌原文进 chunk |
| ② Coordinator → bus | `src/common/tools/tool_coordinator.cpp:749-763`（**先发 bus，再调 sink**） | 订阅方先于任何 hook 看到原文 |
| ③ Coordinator → sink | 同上（`outer(chunk)`） | sink 消费方看到原文 |
| ④ agent 回路 → bus | `include/agenticdsl/tools/tool_call_executor.h:368-375` | 同 ② |
| ⑤ post-hook 时机 | `tool_coordinator.cpp:765-791`（**工具返回后**才跑） | hook 只能改最终 `ToolResult`，**改不了已发出的 chunk** |

⇒ **已渲染/已记录的 chunk 不可撤回**。

**目标契约（amendment D4，已签批）**：只保证**单块内可判定**的替换；**不保证跨块**；已流出不可撤回。
⚠️ **UTF-8 carry ≠ 敏感词跨块** —— carry 只保证**码点完整**，与敏感词被切成两块是**两个不同问题**
⇒ 不得用「carry 归生产者」推出「敏感词跨块也归生产者」。

## What Changes

1. **闸口落点（4 个外发面全覆盖）**：redaction MUST 施加在**所有** chunk 外发面之前
   （①②③④），含 `NodeExecutor` 的**回退路径**（`node_executor.cpp:293-300` 的 `utf8_chunks` 回放，
   它**绕过** `stream_chunk`）—— 只堵一处 = 必漏。
2. **redaction 接口形态**：新增 **core 层** `IStreamRedactor`（`std::string& → bool`：
   允许就地改写 + 可拒绝），**不改** `ToolCallContext::stream_chunk` 的签名
   （`std::function<void(std::string)>` 不可拒不可改；改它要动 `PDK_HEADER_DEPS` + 4 个 17 头 + 插件，
   **成本大于** amendment D1 反对的改动 ⇒ 明确不改）。
3. **敏感性来源**：`ToolCallContext` 当前**没有** sensitivity 字段 ⇒ 需明确来源
   （工具元数据 / 会话上下文 / 调用方显式传入），**不得**假设「有 R13.4 那样的 sensitivity 字段」。
   ⚠️ R13.4 的 `redact_trace_fields` 实现在 **example** 内（`examples/pdk_chat_demo_evolution/evolution_session.cpp:582`，
   输入是 `json + sensitivity`）⇒ **不被复用**；两者最多**共享敏感性分级词表**。
4. **裸指针 sink 的权利问题**：`NodeExecutor::stream_sink_` 是**调用方注入的裸指针**
   （UAF 契约见 `node_executor.h:83-90`）⇒ 闸口若放在 sink 侧，redactor 的生命周期与 sink 的
   所有权**不对齐** ⇒ 需显式设计（谁拥有 redactor、何时失效）。
5. **回退路径与增量路径的差异**：增量路径只有碎片（64B~工具自定义大小）⇒ 识别不了跨块 secret；
   回退路径有全文（`data.dump()`）⇒ 能识别 ⇒ **同一工具「有无增量」两种行为下泄漏面不同**，
   而「工具是否产出增量」是实现细节 ⇒ 必须在契约里写明。
6. **性能判据**：发射点做字符串扫描/正则会随 chunk 频率线性放大 ⇒ MUST 有实测门槛
   （例：`tail -f` 类高频场景下 `tool.execution.update` 发射总耗时增幅 ≤ X%），不许「应该很快」。
7. **流终止语义**：流被中断/超时时，redactor 的 carry 缓冲是否 flush、工具终态与审计事件如何发
   —— 当前**未定义**（amendment D4 记录）⇒ 本提案必须给出。

## Out of Scope

- ❌ 改 `ToolCallContext::stream_chunk` 签名（理由见 What Changes 2）。
- ❌ 把 R13.4 的 `redact_trace_fields` 提升为 core 层实现（输入形态不同，见 What Changes 3）。
- ❌ 跨块敏感信息的**保证**（目标契约明确「不保证」；跨块语义归生产者）。
- ❌ 「敏感工具默认关闭流式」的运行时默认变更（属独立 change；amendment 选项 H 标 ⏸ 暂不）。
- ❌ `dsl_call` 实时化 / payload 归一 / DSL 补发射（归 `tool-execution-event-contract-unification`）。

## Acceptance

- [ ] 4 个外发面（①②③④）+ 回退路径**全部**被闸口覆盖，且**有守卫证明**（不是靠人读）。
- [ ] `IStreamRedactor` 的**拒绝**语义端到端可验（拒绝后该 chunk 不出现在 bus / sink）。
- [ ] **跨块不保证**写入生效契约（`docs/specs/dsl.md` + ADR-0072 amendment §D4 的对齐检查）。
- [ ] 性能判据有**实测数字**（高频场景发射耗时增幅），并记入验收证据。
- [ ] 「流终止时工具终态 + 审计事件」的行为被定义并有守卫。
- [ ] 全量门禁零回归；`openspec validate --strict` 通过。

## Capabilities

不新增 Pi baseline 条目（属 ADR-0072 D1 的实现债）。间接影响：Pi #35 的
`tool.execution.update` 事件面在**敏感输出**场景下的可治理性。

## Impact

- **改动面**：core 层新增 1 个 redaction 接口 + 4~5 处发射点接闸口 + 回退路径 + 契约文档 + 守卫。
- **风险**：① 闸口漏一处 = 泄漏面仍在（⇒ 必须有结构性守卫，不能靠人读）；② 性能回归（高频 chunk）；
  ③ 裸指针 sink 的生命周期错配；④ 拒绝语义与工具终态的交互未定义。
- **成本**：估 **1–2 天**（不含性能压测与契约同步）。
- **owner**：本提案即 owner（amendment D4 的「风险 owner」条款指向它）。

## 关联

- `docs/adr/adr-0072-amendment-d1-scope.md` —— §D4（目标契约 + 4 外发面 + 当前零保证）与 §附 已知残留 4
- `docs/adr/adr-0072-dsl-node-extensions.md` —— §D1 / 附录 A（as-built 事实）
- `docs/specs/dsl.md` REQ-W4-001-B —— 「当前流式路径不执行任何 redaction」
- `.rddf/improvements/tool-execution-update-streaming.md` —— 推式通道的来源 change
- `.rddf/improvements/tool-execution-event-contract-unification.md` —— 姊妹提案（事件契约统一）
