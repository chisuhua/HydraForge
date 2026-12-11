# Proposal — `dsl_call` 真流式（工作项 ③）

> 来源：`.rddf/improvements/tool-execution-event-contract-unification.md` **工作项 ③**
> （「`dsl_call` 的流式分支当前是**回放**（非实时）⇒ 决定是否实时化；若实时化 ⇒ 走**既有 provider 侧通路**，
> **不是**把工具侧拉成 pull；若不实时化 ⇒ 契约里显式标注『`dsl_call` = 回放语义』」）。
> 父决策：ADR-0072 v1.1 amendment §D2-b（该条已写明「其实现路径为**既有 provider 侧通路**
> （`YIELD` 已在用 `generate_stream`），**而不是**把工具侧拉成 pull」）。

## Why

**现状**：`dsl_call` + `stream: true` ⇒ 同步调 LLM 工具拿**全文** → `text.dump()` → 按 UTF-8 切片推 sink
⇒ **回放**。长回答要等**全部生成完**才看到第一块。

**瓶颈定位（2026-12-11 实测）**：**不在 provider 层**（`ILLMProvider::generate_stream` 已存在，`YIELD`
已在用），而在**LLM 工具层没有流式接口** —— `ILLMTool` 只有 `generate()`（一次性），
`ToolRegistry::call_llm_tool` 直接调它。

⇒ 真流式**可达**，缺的只是一层接口。

## What Changes

1. **`ILLMTool` 加 `generate_stream(prompt, params, on_chunk)`**，**默认实现** = 调 `generate()` 后一次性交出
   ⇒ 既有实现（`LlamaTool` / examples / 测试 mock）**零改动**。
2. **`IToolRegistry` 加**非纯**虚 `call_llm_tool_stream(...)`**，默认实现同上 ⇒ 独立仓插件实现零破坏
   （**纯虚会破坏**它们）。
3. **`LlamaTool::generate_stream` 覆盖为真流式** → 走 `adapter_->generate_stream`（provider delta 流）。
4. **`NodeExecutor` 的 `dsl_call` 流式分支**改走 `call_llm_tool_stream`：delta 块**立即**推 sink；
   累加 delta 得全文写 `output_key`；空响应检查挪到累加之后；流内容**同样过脱敏闸**。
5. **契约写明能力依赖**：真流式**依赖 LLM 工具提供流式能力**；否则退化为「一次性交出」（≡ 今天的回放）
   ⇒ **不得**宣称「`dsl_call` 一定实时」。

## 与既有主 spec 的关系（MODIFIED delta 的理由）

主 spec `openspec/specs/adr-0072-stream-runtime/spec.md` 的 Requirement「2 类节点 (tool_call / dsl_call)
运行时流式触发」里写着「**V1 诚实化语义**：节点仍走同步执行路径 … 真流式 (incremental) 依赖
IToolRegistry streaming API, **V2 阶段交付**」—— **本 change 就是那个 V2** ⇒ 归档时必须同时提供
`## MODIFIED Requirements`，否则两个主 spec 会互相否定（一个说「同步 + 切片回放」，一个说「边生成边推」）。

## Out of Scope

- 把工具侧拉成 pull（`IStreamHandle`）—— **违反** amendment D1/D2 的落点。
- 改事件面（`dsl_call` 不经 coordinator ⇒ 无 `tool.execution.update` 事件；已由
  `2026-12-11-dsl-no-event-path-decision` 裁决为设计决定）。
- 改 LLM 工具的注册 / 选择机制、prompt 模板、参数合并。
- 改 `tool_call` 的流式路径（已是工具自产增量的真流式）。

## Acceptance

- [ ] **AC-1** `ILLMTool::generate_stream` 的**默认实现** = 一次性交出 ⇒ **既有实现零改动仍编译**，
      且行为退化为「一次性交出」。
- [ ] **AC-2** `IToolRegistry::call_llm_tool_stream` 为**非纯**虚；独立仓插件实现零破坏；
      `tests/test_sync_pdk_contract.sh` 仍绿（清单 17 头不变）。
- [ ] **AC-3** `LlamaTool` 走 provider `generate_stream` ⇒ **真流式**（首个 chunk 早于终态）。
- [ ] **AC-4** `dsl_call` 流式分支**边生成边推**（判别力点）+ 累加 delta 得**正确全文**
      （终态语义不变）+ 空响应检查仍在（挪到累加之后）。
- [ ] **AC-5** `dsl_call` 的 chunk **过脱敏闸**（注入标记串 ⇒ sink 里不得出现）。
- [ ] **AC-6** 契约写明「真流式**依赖 LLM 工具提供流式能力**，否则退化为一次性交出」；
      调用方能**区分**该 LLM 工具是真流式还是一次性。
- [ ] **AC-7** **突变体**：把流式分支改回「先拿全文再切片」⇒ 「首个 chunk 早于终态」断言必须变红。
- [ ] **AC-8** 零回归：既有流式 / LLM 工具 / DSL 测试零断言修改。
