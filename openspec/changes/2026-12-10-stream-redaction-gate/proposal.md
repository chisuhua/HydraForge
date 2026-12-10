# Proposal — 流式输出的脱敏闸口

> 来源：[`.rddf/improvements/adr-0072-d1-stream-redaction.md`](../../../.rddf/improvements/adr-0072-d1-stream-redaction.md)
> （ADR-0072 v1.1 amendment §D4 的风险 owner）。路线：B → C → A，本 change = **B 的第 2 步**。
> 依赖：`2026-12-10-stream-sensitive-tool-classification`（敏感性来源，已归档）。

## Why

**问题**：流式路径**当前零 redaction**（amendment D4 已签批登记），**单块内也不保证**；
而流一旦流出（渲染 / 落盘 / 发到 bus）即**不可撤回**。今天 `shell/exec` 可执行任意命令，
`fs/read` 可经 V1 回放把文件内容切片写出 —— 两者都可能把凭据 / 私钥 / 令牌原样送出去。

**为什么现在做**：B1 已提供「工具输出是否可能含秘密」的判定（`classify_tool_sensitivity`），
闸口现在有了可判定的作用域依据；再往后（H 的 B 部分）也要消费它。

## What Changes

1. **闸口接口**：core 层新增 `IStreamRedactor`（**不改** `ToolCallContext::stream_chunk` 的签名 ——
   它已在 PDK 契约面，改它要动 17 头 + 插件，成本远大于收益）。
2. **闸口落点 = 1 个汇聚点 + 2 处回放**（oracle 咨询后修正；第一版的「2 个包裹点」是漏的）：
   - **汇聚点（单点覆盖全部增量路径）**：`ToolRegistry::call_tool_with_context`。所有调用链最终从这里
     dispatch ⇒ 在调 handler 前就地包一层 `stream_chunk` 即覆盖 ① Coordinator→bus、② Coordinator→sink、
     ③ agent 回路→bus、④ `NodeExecutor`→sink（含**无 coordinator 的两处直接调用** `:603`/`:623`）。
     **只包一次** ⇒ 不会出现「coordinator 与 tool_call_executor 双重脱敏」。
   - **回放（2 处，单独接）**：`tool_call` 回退（`streamed_chunks == 0`）**与 `dsl_call` 回放**
     （第一版漏了后者）。两处都绕过 `stream_chunk`。
3. **回退条件必须基于「是否提供过增量」**（否则 fail-closed 会被反向击穿）：
   `offered`（工具调过回调的次数）/ `emitted` / `rejected` / `suppressed` 分开计数；
   回放**仅**在 `offered == 0 && !suppressed` 时允许。⚠️ 否则「全部块被拒」或「敏感+无 redactor
   被抑制」都会被回退路径重新送出**终态原文** —— 那是本 change 最容易制造的反向泄漏。
4. **作用域与 fail-closed**：**有 redactor** ⇒ **所有工具**的流都过基础凭证扫描（不让「标 non-sensitive」
   成为绕过扫描的捷径）；**无 redactor** ⇒ 敏感工具**不产流**（且禁止两类回放），非敏感工具行为不变。
5. **拒绝语义**：`IStreamRedactor::redact(std::string&)` 返回 false ⇒ 该 chunk **不得**出现在任何外发面
   （不是「改写为空串继续发」）。
6. **流状态与工具终态分开**：`tool.execution.end` 的 `ok`/`error_code` **不改语义**；另加可选
   `stream{emitted,rejected,suppressed,ruleset}` 摘要，让下游能区分「自然空流 / 全部被拒 / 策略抑制 / 截断」。
7. **终止语义只承诺能兑现的**：redactor 的 carry 由 `on_stream_end` 处理；**工具自己的 UTF-8 carry
   闸口管不到**（生产者无条件 flush）⇒ **不**承诺「超时必丢 tail」。

## Out of Scope

- **跨块敏感词保证**（目标契约明确「不保证」；跨块语义归生产者）。
- **改 `ToolCallContext::stream_chunk` 的签名**（理由见 What Changes 1）。
- **复用 R13.4 的 `redact_trace_fields`**（它在 example 内、输入是 `json + sensitivity`，形态不同；
  最多共享分级词表）。
- **默认开关的**策略面与配置面**（如「敏感工具整体禁用流式」、`stream: true` 与默认的优先级）。
  ⚠️ 但 **H 裁决 B2 的「fail-closed 降级」半边在本 scope 内**（敏感 + 无 redactor ⇒ 不产流）——
  它是一条真实的行为变更，必须同批修订 ADR-0072 amendment §H 与 optout 提案 Status（design D10）。
- **具体脱敏规则集**（正则 / 词表 / 实体识别）—— 本 change 定义**接口 + 落点 + 语义**，
  规则集必须以**可配置**形态提供，首个实现可用最小规则（见 design D6），扩充属后续。

## 为什么必须同时改主 spec `tool-execution-update-streaming`

闸口引入后，该主 spec 的三条**无条件**措辞会与闸口能力直接矛盾：
① 「回调 MUST 在工具返回前被调用至少一次」vs 抑制时回调可能从不被调用；
② 「每个增量 MUST 以 `tool.execution.update` 发射」vs 被拒块不得外发；
③ 「sink MUST 收到至少一个 chunk」vs 敏感 + 无 redactor ⇒ 0 chunk。
⇒ 本 change 提供三份 `## MODIFIED Requirements`，把无条件语句限定为「**经闸口放行的**增量」。
不改则归档后两个主 spec 互相否定。

## Acceptance

- [ ] **AC-1** 全部外发路径被覆盖，**且每条路径有独立断言 + 正证据**（只断言「标记不出现」时，
      「把该路径整体抑制」的突变体也会变绿 ⇒ 每条路径 MUST 同时断言「该路径确实流过内容」
      （有 redactor + 非敏感标记 ⇒ `emitted > 0`））：
      ① Coordinator→bus ② Coordinator→sink ③ agent→bus ④ NodeExecutor 直接→sink（**无 coordinator**）
      ④′ `tool_call` 回退 ④″ `dsl_call` 回放。注入 `LEAK-<uuid>` 标记 ⇒ 六条路径都不得出现该标记。
- [ ] **AC-2** 拒绝语义：redactor 返回 false ⇒ 该块不出现在 bus payload、也不出现在 sink（且不是空串）。
- [ ] **AC-3** fail-closed 且**不被回退击穿**：
      - 敏感 + 无 redactor ⇒ **无增量**且**两类回放都不得发生**（断言优先于工具终态结果）
      - **全部块被拒**（`offered > 0 && emitted == 0`）⇒ **不得**回退送出终态原文
      - 非敏感 + 无 redactor ⇒ chunk 逐字节不变
- [ ] **AC-4** 有 redactor 时**所有工具**都过基础凭证扫描（含被标注 `false` 的工具）——
      防止「标 non-sensitive 绕过扫描」。
- [ ] **AC-5** 流状态摘要可区分四种状态（自然空流 / 全部被拒 / 策略抑制 / 截断），且 `ok`/`error_code` 语义未变。
- [ ] **AC-6** 并行调用（≥4 线程同名工具）**不串流**：每路的 emitted/rejected 计数与内容互不污染。
- [ ] **AC-7** 性能两组门槛（小块比值 ≤1.5×；闸口自身 ≤50µs/1k 块）；超门槛先优化不放宽。
- [ ] **AC-8** 「跨块不保证」「已流出不可撤回」「**这不是『敏感工具不泄密』的保证**」写入 `docs/specs/dsl.md`。
- [ ] **AC-9** 零回归：既有流式测试（`test_tool_stream_update` / `test_stream_runtime` /
      `test_tool_annotations` / `test_tool_coordinator` / `test_coordinator_backend`）零断言改动。
