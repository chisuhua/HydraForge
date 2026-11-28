# coding-agent-tool-protocol

**优先级**: 🔴 P0 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §E (32-43)
**阶段**: pi-alignment P1（1.2） | **分类**: agent-runtime | **类型**: feature
**主题**: 原生 tool calling（schema 下发 + tool 角色回填 + 并行 + 校验 + 截断 + 生命周期事件）
**Baseline items**: #32（声明集部分）#34 #35 #37 #39 #43（#32 的活动集在 `coding-agent-tool-discovery-tiering`）

## Status: 🟡 DRAFT — ADR-0091 已起草（🔍 Proposed，oracle+critic 评审），签批后转 OPEN 并立项

> **决策载体**: `docs/adr/adr-0091-native-tool-calling-protocol.md`（D2 工具协议）。
> **前置依赖**: `docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md`（D1 循环归属）—— 同批签批。
> ⚠️ oracle 取证发现三项**签批前必须知道的现状**（ADR-0091 §一.1/§二.1/§二.7）：
> ① provider 抽象层零承载 `tools`/`tool_calls`（`GenerationRequest`/`GenerationResult` 都要改）；
> ② `messages` 数组 + `role:"tool"` 回填是**协议必需**，不是可选增强（今天永远只发一条 `role:user`）；
> ③ `ToolMetadata.input_schema` 已存在（ADR-0073 D2）+ schema 生成器已 ship —— 真实缺口是
>    `IToolRegistry` 无 metadata 通路 + fs/shell 两族工具零 schema。
> ⚠️ 本提案把 #40（工具注解）列入范围，但 ADR-0091 §6.1 标注为**未覆盖** ⇒ 归属需裁决。

## Why

当前工具调用是「模型自由文本 + 三级 fallback 解析」：
- 工具清单从不发给模型（`loop/run` 忽略 `tools` 参数），模型只能猜工具名。
- 一次响应只处理 `tool_calls[0]`，其余丢弃。
- 参数无 JSON Schema 校验；错误没有回给模型。
- 输出无统一截断；工具事件无 `update`，未知工具路径不保证 `end`。

这是「模型不知道能做什么」的根因，也是 agent 可靠性的上限。

## What Changes

1. 工具声明：`ToolMetadata.input_schema` → provider `tools`（OpenAI / Anthropic / OpenAI-compatible 三种适配）。
2. 响应解析：`tool_calls` → 参数校验（JSON Schema）+ 宽松强制转换（数字字符串、`"true"`、单值→数组、`null` 可选属性丢弃）；错误作为 `isError` tool result 回给模型。
3. `tool` 角色消息回填（不再把结果拼进 user 文本）。
4. 一次响应内多工具：默认并行，按原序归并；单工具可声明 `sequential`。
5. 统一截断：2000 行 / 50KB（可配）；完整输出落盘并给路径；截断标记字段。
6. 生命周期事件 `tool_execution_start / update / end`；**每条定稿调用必有 end**（未知工具、非法参数、被 block、被 abort 路径）。
7. 保留自由文本解析作为 fallback（provider 不支持 tools 时）。

## Acceptance Criteria

- [ ] mock provider 返回 2 个 `tool_calls` → 2 个都执行，结果顺序与调用顺序一致。
- [ ] 非法参数（缺必填/类型错）→ 模型收到可读错误；重试一次可成功。
- [ ] 未知工具 → `tool_execution_end` 仍发出且 `isError=true`。
- [ ] 大输出（>50KB）→ 截断 + 落盘路径存在 + 文件内容完整。
- [ ] 并行两工具：总耗时显著小于串行（mock 各 sleep 100ms，总 < 180ms）。
- [ ] 真实 LLM：模型不再调用不存在的工具（对比基线错误率下降）。

## Capabilities

- 工具选择由模型基于 schema 决定，而不是靠 prompt 猜。
- 并行工具、错误自纠、输出可控。
- MCP / 动态工具 / 工具搜索的接入面。

## Impact

- **改动面**：`src/common/llm/*`（请求体）、`src/common/tools/*`（执行/事件）、`pdk/loop_agent`（act 节点）。
- **兼容性**：`cloud_adapter` 现在只发单条 user message，需扩为 messages 数组；这是行为变更，需回归全部 provider 测试。
- **估时**：7 天。
- **依赖**：`coding-agent-turn-loop`（循环要先存在）。
