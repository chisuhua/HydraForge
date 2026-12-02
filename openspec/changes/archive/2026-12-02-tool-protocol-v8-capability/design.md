# 设计 — V8 能力位与 free_text fallback

> 决策依据：ADR-0091 §二.7.4（能力位形态与管线）+ §二.4（fallback 语义）+ §五 V8（可机判判据）。
> 本设计**不反转**任何 ADR 决策，只把已裁定的契约落到代码。

## D1 — 能力位的形态：`std::optional<bool>`

`HarnessConfig::supports_native_tool_calls` 用 `std::optional<bool>`（ADR-0091 §二.7.4 已裁定）：

| 值 | 语义 |
|---|---|
| `true` | provider 支持原生工具调用 ⇒ 下发 `tools` 字段，走原生协议路径 |
| `false` | provider 不支持 ⇒ **不下发** `tools` 字段，走自由文本 fallback |
| `nullopt` | **未填** ⇒ `run()` 启动即 fail-fast（错误信息点名 `available_models()`） |

裸 `bool` 被 ADR 明确否决：`= false` 会让「宿主忘装配」**静默**退化成 free_text
（有能力却不用 = §二.6 要消灭的静默退化）；`= true` 会让无能力的 provider 每轮 `InvalidRequest`。

## D2 — 管线：宿主读能力表 → ChatSession 入口 → HarnessConfig

ADR-0091 §二.7.4 明确：**宿主不能直接构造 `HarnessConfig`**（PDK 内部结构，
由 `ChatSession` 从 `AgentConfig` 派生）⇒ 必须有中间入口。

```
宿主（持有 ILLMProvider）
  └─ provider->available_models()
       └─ agenticdsl::native_tool_capability(models)   ← 能力位的唯一合法产生方式
            └─ ChatSession::set_model_capabilities(bool)
                 └─ AgentHarness::set_model_capabilities(bool)  → config_.supports_native_tool_calls
```

**为什么 `set_model_capabilities` 单独存在而不是塞进 `set_provider`**：
provider 的注入与「这个 provider 支不支持原生协议」是**两个事实** ——
`TurnProviderAdapter` 包的是 `ILLMProvider&`，能力位来自**能力表**（`available_models()`），
二者可以来自不同来源（例如 adapter 包了一个装饰器链）。分开也让「忘填」可被检测。

**运行期变更的义务**（ADR-0091 §二.7.4 已登记）：今天 `request_model_switch` 只记偏好、
provider 切换尚未接线 ⇒ 本位暂不失效；**接线运行期 provider 切换时 MUST 重算能力位或重建会话**。

## D3 — 能力位的唯一产生方式：`native_tool_capability()`

```cpp
// src/common/llm/llm_types.h
inline bool native_tool_capability(const std::vector<ILLMProvider::ModelInfo>& models);
```

口径（被测试钉住）：

| 能力表 | 结果 | 现实对应 |
|---|---|---|
| 空表 | `false` | 没有模型宣告支持 |
| 只宣告 `Chat`（+`Completion`） | `false` | llama / http（本地）adapter |
| 宣告 `ToolUse` | `true` | cloud adapter / mock provider |

⚠️ **禁止**从配置文件 / 环境变量直填能力位 —— 那会让「能力表」退化成装饰品（§二.4）。

## D4 — fail-fast 的位置与形态

失败点 = `AgentHarness::run()` 的**最开头**（provider 检查之后、任何 provider 调用之前）：

- `out.ok = false`；`out.stop_reason = "error"`；
- `out.error_message` MUST 含 `available_models` 字样（ADR-0091 §五 V8 的机判要求）；
- 发 `harness.run.error`，`error_code = "CapabilityUnknown"`（沿用既有主题，不新增主题）。

**为什么不在 `ChatSession` 构造期失败**：`ChatSession` 构造**不能返回错误**；
把失败留在 run 起点是 ADR §二.7.4 明文规定的位置（「run 启动即 fail-fast」）。
代价仍落在**装配期**：宿主漏了 `set_model_capabilities(...)`，第一次 run 就报出可读的装配错误，
而不是「工具突然不工作了」。

## D5 — free_text 解析器下沉为公共单一实现

**问题**：`parse_react_decision` 只在 `pdk/loop_agent` 的匿名 namespace ⇒ harness 拿不到。

**决策**：下沉到 `include/agenticdsl/tools/free_text_tool_call.h` +
`src/common/tools/free_text_tool_call.cpp`（进 `agenticdsl_common`），
**插件与 harness 共用同一份实现**。

这同时消掉了 metis 命中的过渡期隐患：「同一解析器存在两份」需要退出判据 ——
**不存在两份**，无需退出判据。

插件侧 `parse_react_decision` 改为委托（输出形状逐字不变：
`final` / `action_tool` / `action_args` / `response`）。

⚠️ L1 的 `name`/`tool` 字段**不是字符串**时抛 `nlohmann::json::type_error` —— 与迁移前一致；
harness 侧另加 try/catch 兜底（视为「没有工具调用」），插件侧行为不变。

## D6 — harness 的 free_text 路径

能力位 = `false` 时，turn 体做三件事：

1. **不下发 `tools` 字段**（`req.tools` 保持空）—— ADR-0091 §二.4 的硬要求。
2. **用 system 消息告知工具名**（名字 + 一行描述，无 schema，与 deferred 索引同一口径）
   —— 否则模型无从知道能调用什么，fallback 就不是「正向可用」。
3. **用公共解析器把自由文本还原成工具调用**：
   `{"name": ..., "arguments": {...}}`（L1）/ `<tool>..</tool><args>..</args>`（L2）
   ⇒ 合成为一个 `ToolCall`（`id` 合成 `free_text_<turn>_0`，因自由文本没有 provider 调用 ID）
   ⇒ 走**同一个** `execute_tool_calls` 执行回路（事件 / 审批 / 截断 / 回填全部复用）。

⚠️ **原生路径绝不碰自由文本解析器**（`!native_mode` 守卫）——
这是 ADR-0091 §二.6「不得静默降级」的可观测形式（V7 会用 spy 断言它）。

解析失败（L3：没有工具调用）⇒ 视为模型的最终回答 ⇒ settle（`out.response` = 抽取后的文本，
与既有 `parse_react_decision` 的 L3 语义一致）。
