# coding-agent-tool-protocol

**优先级**: 🔴 P0 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §E (32-43)
**阶段**: pi-alignment P1（1.2） | **分类**: agent-runtime | **类型**: feature
**主题**: 原生 tool calling（schema 下发 + tool 角色回填 + 并行 + 校验 + 截断 + 生命周期事件）
**Baseline items**: #32（声明集部分）#34 #35 #37 #39 #43（#32 的活动集在 `coding-agent-tool-discovery-tiering`）

## Status: 🟡 PARTIAL（2026-11-30：1.2 已落地协议层与执行回路；ADR-0091 已翻牌 🟡 Partial）

> **2026-11-30 事实订正**：本行原文「ADR-0091 … ❌ Not Implemented」已过期 —— ADR-0091 于 2026-11-30
> 由 ❌ Not Implemented 翻为 **🟡 Partial**（决策未变）。已落地：provider 承载 `messages`/`tools`/`tool_calls`
> （两个 adapter 的请求体与解析）、协议类型下沉 contract、`IToolRegistry::list_metadata()` 通路、声明集唯一入口、
> 工具执行回路（顺序执行 + `role:"tool"` 回填 + 失败也发 end）、1.4 的声明集/暴露度/审批缝。
> **未落地**：V5（并行执行）、
> V7（fallback 的 `protocol=free_text` 标注键）、V8（能力表驱动的 fallback —— `available_models()` 目前无消费者）；
> #35 的 `update` 事件、#37 的 content blocks/details/usage、#38 嵌套链 ID 需新提案或 ADR-0091 §七.2 的接线。
> **已补**（2026-11-30，#34 接线）：V2（schema 校验 + coercion + `InvalidParams` 回模型）与 V9（3 调用混合）
> —— `ToolCoordinator` 作为 chat 主路径执行后端（`src/common/tools/coordinator_backend.{h,cpp}`）；
> 同时 #35 的 `update` 判定「不适用」（无流式工具生产者）、`end` 已覆盖全部退出路径。
> **已补**（2026-11-30，1.6 收口）：V4a/V4b（输出截断 50KB/2000 行 + 落盘受 PathPolicy）——
> `openspec/changes/archive/2026-11-30-tool-output-truncation/`；#43 四注解（`ToolMetadata` 末尾 + 审批门/审计消费，
> 不下发到 provider）—— `openspec/changes/archive/2026-11-30-tool-annotations/`。
> **已补**（2026-11-30，#37/#38）：`ToolResult` 末尾追加 `usage`/`details`/`chain_id`；工具调用链 ID
> （`include/agenticdsl/tools/tool_chain.h` thread-local 作用域：顶层 `<session>:<tool_call_id>`，嵌套继承父链、
> 用量经作用域析构向父帧合并）；`NodeExecutor::dispatch_to_tool` 在链内时继承父链 ——
> `openspec/changes/archive/2026-11-30-tool-result-chain/`；测试 `tests/test_tool_result_chain.cpp`。
> **仍缺**：V5（并行执行）、V7（fallback 的 `protocol=free_text` 标注键）、V8（能力表驱动的 fallback）、
> #36（调用前 block/改参）、#35 的 `update`（判定不适用）。
> **2026-12-02 裁决请求已提出**：V5 / V7 / V8 的实施期缺口（事件 payload 无 call id ⇒ 并行下 start/end 不可配对；
> `CoordinatorBackend::current_call_` 共享可变且其安全性显式依赖串行；能力表当前仍在撒谎）已逐条取证，
> 见 `.rddf/state/decisions/2026-12-02-adr0091-parallel-and-fallback-judgement.md`（Q1–Q3 + 选项对比）——
> **裁决前不实施**（V7 的标注键本身属决策条款，builder 不单方面定）。
> 逐条现状见 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二/§四 与 ADR-0091「实现现状」小节。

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


---

## 实施记录（2026-11-28 起，1.2 第一条 P0 前置）

**已完成 —— provider 抽象承载（ADR-0091 §二.1）**:

| 项 | 内容 | 落点 |
|----|------|------|
| 类型网格 | `ChatMessage{role,content,tool_call_id,tool_name}` / `ToolCall{id,name,arguments}` / `ToolSpec{name,description,input_schema}` | `src/common/llm/llm_types.h` |
| 请求 | `GenerationRequest.messages`（非空时**优先于** `prompt`）+ `GenerationRequest.tools`（空 = 不下发） | 同上 |
| 响应 | `GenerationResult.tool_calls`；**`content:null` 不再被当成解析错误**（旧代码无条件 `get<std::string>()` → 误报 `InvalidRequest`） | 同上 + `cloud_adapter.cpp` / `http_adapter.cpp` |
| 两个 adapter | `build_request_body` 改为 messages 数组（含 `role:"tool"` + `tool_call_id` 回填）；`tools` 按 OpenAI/DeepSeek 兼容格式下发；响应解析 `tool_calls[]` | `cloud_adapter.cpp` / `http_adapter.cpp` |
| 测试 | `tests/test_llm_tool_protocol.cpp`（label `tool-protocol`）：① messages+tools 真实 HTTP 请求体断言（含 tool 消息回填、prompt 不被注入）② 无 messages 时保持旧单条 user 形态 ③ `content:null` + 2 个 tool_calls 正常解析 | 3 cases / 31 assertions |

**2026-11-28 追加 —— fs/shell 的 input_schema + mock tool_calls（已完成）**:
- `pdk/fs_tools`（4 个工具：read/write/list/exists）与 `pdk/shell_tools`（2 个：exec/which）的
  `ToolMetadata.input_schema` 已补齐（各含 properties/required），即 ADR-0091 §二.7 的「真实缺口 2」。
- `MockLLMProvider::enqueue_tool_calls()`：让「模型返回 tool_calls」（content 空）在无 key 的 CI 上可测
  —— V-F1 / V1 的前置。`test_llm_tool_protocol` 增至 5 cases / 43 assertions。

**2026-11-28 追加 —— `IToolRegistry::list_metadata()` 纯虚通路（已完成）**:
- 契约新增 **纯虚** `list_metadata()`（返回 `vector<pair<string, ToolMetadata>>`），
  按 ADR-0091 §二.6 不做默认 no-op（避免「未 override ⇒ 静默空声明集」）。
- 实现：`ToolRegistry`（原有实现加 `override`）、`SecureToolRegistry`（委托 wrapped registry）+ **23 个测试 stub**
  逐个 override（纯虚的必然代价；stub 返回空集可接受，它们不是模型侧数据源）。
- 测试：`test_llm_tool_protocol` 增至 **7 cases / 49 assertions** —— 覆盖「经 `IToolRegistry&`
  取到带 `input_schema` 的元数据」与「`SecureToolRegistry` 委托」。

**2026-11-29 追加 —— 声明集组装 + 真实下发（已完成，V-F1 达成）**:
- 新增 `include/agenticdsl/tools/tool_specs.h`：`build_tool_specs(registry, names)` —— 声明集的**唯一**来源。
  语义：`names` 空 = 全部工具；有 schema 直传；**无 schema ⇒ 显式降级**（仍下发 + 描述标注
  "no schema available" + 记入 `degraded`）；**请求名不存在 ⇒ 进 `missing`、不伪造 spec**。
- `pdk/loop_agent` 的 `loop/run` 已接线：解析 `tools` 参数 → `build_tool_specs` → 传给
  `ProviderLLMTool`；同时把 `system_prompt` / `history` / `prompt` 组装成 `messages` 一并下发。
  ⇒ 模型侧**第一次真正看到工具清单 + schema**（此前 `tools` 参数被丢弃）。
- 测试：`test_llm_tool_protocol` 8 cases / 60 assertions（含 `build_tool_specs` 的三个 section：
  按名取 / 缺失 / 全部）；`test_loop_agent_plugin` 新增 **V-F1** 用例——断言 `loop/run` 之后
  mock provider 的 `call_history()` 里真的带 `tools`（含 schema）与 `messages`。

**2026-11-29 追加 —— 工具执行回路（已完成，可被 1.1 的 turn 体直接复用）**:
- 新增 `include/agenticdsl/tools/tool_call_executor.h`：`execute_tool_calls(registry, calls, session_id, bus)`
  * 按**调用顺序**执行；回填 `role:"tool"` 消息，`tool_call_id` 原样带回（协议闭环）
  * **未注册工具 ⇒ `ToolResult{ok=false, error_code=ToolNotRegistered}`，不抛**
  * **工具抛异常 ⇒ `ok=false` + `error_code=Unknown` + 可读 `error_message`，不抛**
  * 发 `tool.execution.start` / `tool.execution.end`（**失败也发 end**），走 ADR-0068 已登记主题
  * 顺序回填天然满足 ADR-0091 §二.3；并行化只需改本文件（接口不变）
- 实测踩坑：`ToolRegistry::call_tool` 失败时返回 `{"error": ...}`（**不抛**），
  旧逻辑用 `json.value("ok", true)` 会把失败当成功 ⇒ 现在同时检查 `error` 键。
- 测试：`test_llm_tool_protocol` 增至 **10 cases / 83 assertions**
  （顺序/三类失败/回填消息/事件含失败路径）。

**2026-11-29 追加 —— B1.1 协议类型入 contract + ITurnProvider + 适配器（已完成）**:
- 新增 `include/agenticdsl/contract/llm_protocol.h`（L3）：`ChatMessage` / `ToolCall` / `ToolSpec`
  三个**纯数据结构**下沉到契约层；`src/common/llm/llm_types.h` **反向 include** ⇒ 既有
  92 个 TU 的 includer **零改动**（逐字搬迁，不改字段/默认值/构造函数）。
- 新增 `include/agenticdsl/contract/illm_turn.h`（L3）：`ITurnProvider` + `TurnRequest` /
  `TurnResponse` / `TurnUsage`。**不暴露 `LLMError`**（它在 L1 ⇒ 契约层会反向依赖 L1，
  违反 ADR-0021 §3.5 / ADR-0090 §二.4）⇒ 用 `ok` + `error_message` 保持契约自足。
- 新增 `src/common/llm/turn_provider_adapter.{h,cpp}`（L1）：`ILLMProvider` → `ITurnProvider`
  适配器，是**唯一的跨层点**。语义：失败**不抛**（provider error / 异常 / 空 messages
  ⇒ ok=false + 可读 message）；provider 给 token 则直传，全 0 时按字符数估算并标
  `estimated=true`（ADR-0090 §二.5「禁止写死常量」）；金额恒 0（由 CostTrackingDecorator
  记入 BudgetController，不穿过本契约）。
- 测试：`test_llm_tool_protocol` 增至 **13 cases / 108 assertions**（新增 3 case：
  请求侧 messages/tools/model 真的进了 `GenerationRequest` + 响应侧 tool_calls/usage 回填 +
  text 为空不算错误 / 失败不抛 / 空 messages 拒绝 / 零 token ⇒ estimated）。

**2026-11-29 追加 —— B1.2 工具活动集（唯一入口 + 显式错误语义）**:
- 新增 `include/agenticdsl/tools/tool_activity_set.h`：`resolve_tool_activity_set(registry, wanted, strict)`
  * 复用 `build_tool_specs`（声明集组装仍是唯一来源），在其上补两件调用方必须显式表态的事：
    - **未注册工具名 ⇒ 进 `missing`**（不伪造 spec、不静默丢弃）；`strict=true` 时
      `ok()==false` + `error_message()` 可读（列出缺失名）—— 供 harness 路径的显式错误用
    - **请求列表重复名 ⇒ 去重**（保持首次出现顺序），避免同一工具重复下发
  * `strict=false` ⇒ 缺失仍被回报但不算失败（legacy 路径语义）
- `pdk/loop_agent` 的 `loop/run` 已改走该入口（`strict=false`）⇒ 声明集解析**语义单源**，
  既有 WARN 行为不变（零回归）
- 测试：`test_llm_tool_protocol` 增至 **14 cases / 130 assertions**（按名取 + 顺序 /
  去重 / strict 报错 / non-strict 回报 / 无 schema 降级 / 空名单=全部）

**未完成（P0 剩余 + 后续）**
- fs / shell 两族的 `input_schema` 补齐（coding agent 真正要用的工具）
- `MockLLMProvider` 的 `enqueue_tool_calls()`（阶段 F/A 的 mock 判据 V-F1/V1 的前置）
- harness 侧的 tool-call 执行回路（协议层一次重试 / 并行 / 结果回填顺序）
- 输出截断（50KB / 2000 行 + 落盘受 PathPolicy）

**顺带发现（已立 P1 提案 `fix-httplib-ssl-macro-odr`）**: `cloud_adapter.cpp` 在 TU 内
`#define CPPHTTPLIB_OPENSSL_SUPPORT`，而 httplib 是 header-only ⇒ 与其他 include httplib 的 TU
构成 **ODR 违例**。实测：测试 TU include `httplib.h` + 链接 `cloud_adapter` 后调用
`CloudLLMAdapter::generate` 在 `ClientImpl` 析构里 SIGSEGV。因此本批测试用 `HttpLLMAdapter`
做协议断言（协议逻辑两个 adapter 都已实现），云 adapter 版本的回归守卫留到 ODR 根因修复后补。
