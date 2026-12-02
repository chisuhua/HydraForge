# 提案 — ADR-0091 §二.7.4：V8 能力表驱动的 fallback（装配期能力位）

## Why

ADR-0091 §二.4 裁决「**能力表是 fallback 的唯一触发源**」，但落地被两件事卡住：

1. **harness 物理上拿不到能力表** —— `ITurnProvider`（`include/agenticdsl/contract/illm_turn.h`）
   只有一个虚函数 `generate`；`available_models()` 在 L1 的 `ILLMProvider` 上，
   而 harness 依 ADR-0090 §二.4 只能依赖 `contract/*.h`。
2. **free_text fallback 的解析器只存在于插件的匿名 namespace** ——
   `pdk/loop_agent/src/pdk_entry.cpp` 的 `parse_react_decision`；harness 路径拿不到它，
   于是「能力表判定不支持时走自由文本 fallback」在 harness 上无路可走。

两者都不是「先修能力表撒谎」能解决的（2026-12-02 取证已撤回那个错误前置：
`cloud_adapter.cpp:574-588` 已解析 `tool_calls`，能力表按 backend 今天是诚实的）。

## What Changes

1. **装配期能力位**（ADR-0091 §二.7.4 已裁定的形态）：
   - `HarnessConfig` 增 `std::optional<bool> supports_native_tool_calls`；
   - `ChatSession` 增公开入口 `set_model_capabilities(std::optional<bool>)`（宿主不能直接构造
     `HarnessConfig` —— 它是 PDK 内部结构，由 `ChatSession` 从 `AgentConfig` 派生）；
   - `AgentHarness` 增 `set_model_capabilities(...)`；
   - 宿主在**持有 `ILLMProvider` 的装配点**读 `available_models()` ⇒ 经
     `agenticdsl::native_tool_capability()` 得出结论 ⇒ 传给 `ChatSession`。
2. **`nullopt` ⇒ run 启动即 fail-fast**，错误信息点名 `available_models()`
   （代价留在装配期；裸 `bool` 已被 ADR 明确否决）。
3. **free_text fallback 在 harness 侧可用**：
   - 把三级 fallback 解析器从插件匿名 namespace **下沉**为公共单一实现
     （`include/agenticdsl/tools/free_text_tool_call.h` + `src/common/tools/free_text_tool_call.cpp`），
     **插件与 harness 共用同一份代码**（不是两份拷贝）；
   - 能力位 = `false` ⇒ 不下发 `tools` 字段，改用 system 消息告知工具名，
     并用该解析器把自由文本还原成工具调用 ⇒ **模型仍能成功调用一次工具**。
4. **能力表是唯一触发源**：`native_tool_capability()` 是能力位的唯一合法产生方式；
   禁止从配置文件 / 环境变量直填。

## Acceptance

- [x] **V8-1** capable stub provider 装配 ⇒ `TurnRequest.tools` **非空**。
- [x] **V8-2** incapable stub provider 装配 ⇒ `TurnRequest.tools` **为空**、走 free_text 路径，
      且**工具被真实执行一次**（结果回填进下一轮上下文）。
- [x] **V8-3** 能力位未填（`nullopt`）⇒ **run 启动即 fail-fast**、错误信息含 `available_models`、
      **任何 provider 调用都没发生**。
- [x] **V8-4** `native_tool_capability()` 的口径被钉住：空表 ⇒ false；只宣告 `Chat`（llama / 本地）
      ⇒ false；宣告 `ToolUse` ⇒ true。
- [x] 插件的 `parse_react_decision` 改为委托公共实现，**输出形状逐字不变**。
- [x] 全量 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter` 不降；
      examples 树 `ctest -LE must_realllm` 不降。

## Capabilities

- agent-runtime：协议选择（native / free_text）由**装配期事实**决定，不再由「模型输出碰巧像什么」决定。
- 公开 API 变化：`ChatSession` 新增一个方法（`set_model_capabilities`），**不破坏**任何既有签名。
- 事件面：新增 `harness.run.error` 的 `error_code = "CapabilityUnknown"`（沿用既有主题，不新增主题）。

## Impact

- 受影响文件：`pdk/chat_session/src/agent_harness.{h,cpp}`、`include/agenticdsl/pdk/chat_session.h`、
  `pdk/chat_session/src/chat_session.cpp`、`src/common/llm/llm_types.h`、
  `include/agenticdsl/tools/free_text_tool_call.h`（新）、`src/common/tools/free_text_tool_call.cpp`（新）、
  `pdk/loop_agent/src/pdk_entry.cpp`、`examples/pdk_chat_demo/main.cpp`（装配点）。
- **宿主义务**：任何走 harness 路径的宿主 MUST 在装配期调用 `set_model_capabilities(...)`，
  否则 harness run 会 fail-fast（本仓内所有 harness 使用点已同步）。
- 关联 ADR：ADR-0091 §二.4 / §二.7.4 / §五 V8；ADR-0090 §二.4（契约层依赖边界）。
