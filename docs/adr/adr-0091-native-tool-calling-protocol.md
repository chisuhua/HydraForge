# ADR-0091: 工具调用协议以原生 function calling 为默认，自由文本解析降级为 fallback

**日期**: 2026-11-28
**状态**: 🟡 Partial（2026-11-30 翻牌，**2026-12-02 增补 §二.7 实施契约** —— 决策方向未变；协议层 / 声明集 / 参数校验（V2，1.7 接线）/ 混合调用（V9）/ 截断（V4a/V4b，1.6）均已落地；**§五 判据已全部兑现** —— V8（能力表驱动）与 V7（协议标注）于 2026-12-02 落地、V5（并行执行）于 2026-12-03 落地，见 §五 V8 / V7 / V5；状态仍为 🟡 Partial —— **待作者裁决是否翻牌**（2026-12-03：§二.7.2 已补 hook / 扩展 handler 并发条款 H1–H7 ⇒ 「hook 回调并发契约无 ADR 归属」这条边界**已关闭**；剩余边界 = 工具级 USD 预算未覆盖，见「实现现状」）
**作者**: HydraForge Solo Dev（AI agent 代拟；审稿记录见 `.rddf/reviews/adr-0091.md`）
**父决策**: [adr-0090-turn-loop-ownership-cpp-harness.md](adr-0090-turn-loop-ownership-cpp-harness.md)（turn 循环归属；本 ADR 定义 turn 体内的「模型 → 工具」协议）
**法律关系**: 本 ADR **登记并裁决** ADR-0058（✅ Approved，校验执行点 = `call_tool` 入口）与 ADR-0073 D3（✅ Approved，执行点 = ToolCoordinator pipeline）之间**既有的不一致**（§二.2.3）；与 ADR-0087 决策 3（`SerializingDecorator` 为 OPT-IN）一致；与 ADR-0074 D7 的重试阶梯边界见 §二.3。
**关联 change**: `coding-agent-tool-protocol`（`.rddf/improvements/coding-agent-tool-protocol.md`（🟡 PARTIAL：1.2 协议层已落地，剩余判据见该文件 Status 与本文「实现现状」小节）
**AC 映射**: `coding-agent-tool-protocol` 的 AC-1…AC-6 ↔ 本 ADR §五 Verification 的 **A 阶段**判据（V1/V2/V3/V5/V9/V10）；**F 阶段**判据见 §五阶段映射表（V-F1）。
**同批签批**: 与 ADR-0090 同批评审、同批签批（两 ADR 互为前置）

---

## 状态

🟡 Partial（2026-11-30 翻牌 —— 决策未变；协议层与声明集已落地，参数校验 / 并行 / fallback 能力表 / 混合调用用例未落地（截断已于 1.6 收口））

> **翻牌依据**（2026-11-30，作者批准）：§二.1（provider 承载 `messages`/`tools`/`tool_calls`）、§二.2.1（工具声明下发）、
> §二.2.4（工具事件单点发射）、§二.5（声明集 = 暴露度策略的输出）、§二.6（`IToolRegistry::list_metadata()` 通路）
> 与 §五 的 V-F1 / V1 / V3 / V6 / V10 均已落地并有行为测试；**决策内容一字未改**，仅事实登记与勾选兑现。
> 逐条复评见下方「实现现状（2026-11-30 复评）」；审稿留痕见 `.rddf/reviews/adr-0091.md` §七。

> **修订记录 2026-12-02（新增实施契约，方向未反转）**：作者裁决 V5/V7/V8 的实施细节
> （Q1-A 事件配对 / Q2-A 并发安全 / Q3-A 标注键 / V8 能力位进 harness 的管线）→ 新增 **§二.7**，
> 并把 §五 的 V5 / V7 / V8 改写为**可机判**表述。§一-§四 与 §二.1-§二.6 的决策内容**一字未改**。
> 同批**撤回**本文上一版把「`available_models()` 在撒谎」写成 V8 前置的错误取证（见「实现现状」V8 行的更正）。
> 裁决请求：`.rddf/state/decisions/2026-12-02-adr0091-parallel-and-fallback-judgement.md`；
> 审稿留痕：`.rddf/reviews/adr-0091-v5-v7-v8-amendment.md`。
>
> **修订记录 2026-12-03（§二.7.2 补 hook / 扩展 handler 并发条款，方向未反转）**：3.2a 后 hook 真执行、
> V5 后 hook 在 worker 线程并发跑插件代码，但 §二.7.2 只字未提 hook、ADR-0069 §4 只说「同步钩子 only」
> ⇒ 并发契约**无 ADR 归属**。本修订补 **H1–H7**（可重入 / 查找只读 / 卸载前置 / 共享状态自负责 /
> warnings per-call / 扩展 handler 同理 / 顺序非契约），**关闭**状态行里登记的「hook 回调并发契约无 ADR
> 归属」这条剩余边界。§一–§四 与 §二.1–§二.6 的决策内容**一字未改**。
> 审稿留痕：`.rddf/reviews/adr-0091-hook-concurrency-amendment.md`。
> **遗留（不在本修订内）**：正文已 370 行，超「arch 档」≤250 行的目标 —— §二.7 偏实施规格，
> 待实施 change 立项时把 §二.7.1/§二.7.2 的落地细节下沉到该 change 的 design.md，正文只留决策与禁令。

**签批依据**（2026-11-28）：oracle 1 轮 + critic 2 轮（记录见 `.rddf/reviews/adr-0091.md`）。critic 终评 **APPROVE_WITH_CONDITIONS**（mergeable: yes）；8 项 SHOULD_FIX 与 5 项 NITS 已全部处置。作者裁决：Q1 fallback = 能力表 / Q2 #43 注解并入本项 / Q3 预算预扣 = call-count 粒度 / Q4 落地顺序 = 1.2 先、1.4 收窄。

**签批同批已完成**（§七.1 全部 5 项）：ADR-0058（适用范围 + 状态行改为部分落地）、ADR-0073 D3（接线状态登记）、ADR-0068 附录 A（payload 增 `error_code` + 失败路径 + 发射方改派）、ADR-0074 D7（边界登记）、ADR-0087 决策 3（无需修订，已确认一致）。

**实现前置**（§六 —— 指**实施前置**，不含 §五 的**验收判据**）：`GenerationRequest`/`GenerationResult` 扩展、messages 数组改造、`IToolRegistry` metadata 通路、fs/shell 的 `input_schema`、`parse_react_decision` 抽取 —— **全部已完成**（2026-11-29）。§五 判据的兑现情况见下方「实现现状」。

> **2026-11-29 事实订正（architect，无决策变更）**：§二.2.3 / §二.2.4 / §二.5 / §七 中关于 `ToolCoordinator` 实例化状态与 `AgentConfig::tools` 行号的登记已过期，按可复核证据订正（见各处「事实订正」标注）。**Status 行与全部决策条目未变**。

### 实现现状（2026-11-30 复评）

**已兑现的判据**（勾选见 §五；每条都有行为测试）：

| 判据 | 证据 |
|------|------|
| V-F1 | `2f89345` + `tests/test_llm_tool_protocol.cpp`（「request carries messages array and tools declaration set」断言请求体含 `tools` 每项的 `name` + `parameters`；`description` 的断言见该用例扩展） |
| V1 | `include/agenticdsl/tools/tool_call_executor.h`（按调用顺序执行 + `role:"tool"` 回填）+ `test_llm_tool_protocol.cpp`「order preserved, failures are results not exceptions」 |
| V3 | `tool_call_executor.h`（未注册工具 ⇒ `ok=false` + `ToolNotRegistered`，**不 throw**；失败路径仍发 `tool.execution.end`） |
| V6 | 同 V-F1（`HttpMockServer` 断言**真实 HTTP 请求体** JSON，CI 无 key 可跑 —— 比 Recording Provider 更强：验的是实际发出去的报文） |
| V10 | `include/agenticdsl/tools/tool_declarations.h`（声明集唯一入口：暴露哪些 + deferred/hidden 分档；无 schema ⇒ 显式降级；未暴露者不入 `tools` 字段）+ 1.4a/1.4b1/1.4b3 |
| V4a | `include/agenticdsl/tools/tool_output_truncation.h`（`ToolOutputLimit{50KB, 2000 行}` 均可配）+ `execute_tool_calls(..., output_limit)`；`tests/test_tool_output_truncation.cpp`（7 例 / 34 assertions：超字节 / 超行 / 单行硬切） |
| V4b | 同文件：落盘 `<dump_root>/<session>/tool-<seq>-<tool>.txt`（净化 + `PathPolicy::check`）；测试断言「落盘内容 == 原始完整输出」+「`..` 与子目录被净化」+「PathPolicy 拒绝 ⇒ 不落盘」 |
| V2 | **2026-11-30 接线到位**：`src/common/tools/coordinator_backend.{h,cpp}` 把 `ToolCoordinator` 作为 chat 主路径的执行后端（§二.2.3 校验执行点）⇒ schema 校验 + coercion 生效，拒绝以 `InvalidParams` + 可读原因回模型；`tests/test_coordinator_backend.cpp`（schema 违规拦在工具之前 + 参数展平到达工具）。⚠️「重试一次成功」依赖模型下一轮行为，未单独构造场景 |
| V9 | 同文件用例「mixed batch keeps one end per call and pairs by call id」：1 成功 + 1 未知 + 1 非法参数 ⇒ **3 条 end**（按 `tool_call_id` 配对 + 计数）、回填消息 `tool_call_id` 顺序一致。⚠️ **2026-12-03 事实订正（无决策变更）**：用例名里的「preserves order」已去掉 —— ADR-0091 §二.7.1 明确并行下**跨调用的事件发射顺序不再是契约**（只保证配对 + 计数）|

**未兑现的判据**（**决策已定，实现未做** ⇒ 状态不能是 ✅）：

| 判据 | 现状 | 归属 |
|------|------|------|
| V5（并行执行） | ✅ **已落地（2026-12-03）** —— 轻量 `std::jthread` + index 槽位并行，回填顺序 == 调用顺序；`tool_call_id` 配对键；§二.7.2 三条款（tls save/restore / 递归审批互斥 / 跨代际播种）| ~~1.2 剩余项~~ ⇒ **已 ship**（change `2026-12-03-tool-protocol-v5-parallel`）。**2026-12-02 作者已裁决 Q1-A / Q2-A**，实施契约见 **§二.7**；判据机判化见 §五 V5 |
| V7（fallback 的 `protocol=free_text` 标注键） | ✅ **已落地（2026-12-02）** —— `ToolResult.meta["protocol"]` 在执行回路收尾处统一打标（native / free_text 二选一）；回路之外**键缺席**；阶段 F **不适用**（阶段 A 已落地 ⇒ F 从未实现） | ~~1.2 剩余项~~ ⇒ **已 ship**（change `2026-12-02-tool-protocol-v7-protocol-label`）。**2026-12-02 作者已裁决 Q3-A**：键名与值域已写死，见 **§二.7**；自由文本解析路径在 harness 侧仍不存在（§二.4 指定阶段 F 落点 = harness turn 体）|
| V8（能力表驱动的 fallback） | ✅ **已落地（2026-12-02）** —— 能力位经 `ChatSession::set_model_capabilities(...)` 进 `HarnessConfig`（`optional<bool>`）；`native_tool_capability()` 是唯一合法产生方式；未填即 run 启动 fail-fast；free_text 解析器已下沉为公共单一实现（插件 + harness 共用） | ~~1.2 剩余项~~ ⇒ **已 ship**（change `2026-12-02-tool-protocol-v8-capability`）。⚠️ **2026-12-02 取证更正（撤回我 2026-12-02 上一版的错误表述）**：原写「§二.4 要求先修的 `available_models()` 撒谎仍在」——**不成立**：`cloud_adapter.cpp:574-588` 已解析 `tool_calls`、`:361-372` 已发送（1.2 / `2f89345` 落地），且 `llama_adapter_provider.cpp:85-90` 与 `http_adapter.cpp:78-84` 都**不宣告** `ToolUse` ⇒ **能力表按 backend 今天是诚实的**。真正的阻塞是 §二.7 的 E1/E2（无消费者 + harness 拿不到），修撒谎**不是前置**。残留 per-model 粒度（`cloud_adapter.cpp:617`）记 refinement |

**未随本 ADR 覆盖**（§六.1 已登记）：#35 的 `update` 事件、#36 调用前 block/改参 —— 均需新提案或 ADR-0091 §七.2 的接线。
（**2026-11-30 事实订正**：#37 的 details/usage 与 #38 的嵌套链 ID 已落地，见 §6.1 两行。）

> **⚠️ 2026-12-15 订正（上一行的「未随本 ADR 覆盖」已部分过期）**：该行写于 2026-12-03 之前，
> 当时 #35 / #36 确实都未落地。现状（**逐条取证**）：
> - **#35 `update` 事件 ⇒ 已闭合（2026-12-09）**：change `2026-12-09-tool-execution-update-streaming`，
>   `tool_coordinator.cpp:788` 实测发射 `tool.execution.update`；
>   守卫 `tests/test_tool_stream_update` 7 例 / 47 断言。
> - **#36 调用前 block/改参 ⇒ 已闭合（2026-12-03）**：change
>   `2026-12-03-extension-hook-wiring`（3.2a hook 通路）——
>   `ExtensionRegistry::transform_context`（`extension_registry.cpp:189`）可**就地改写**请求消息，
>   `tool.before_call` 门控可**阻断**一次工具调用（被拒调用仍回填错误结果 ⇒ 协议不断裂）。
> - 连带后果：提案 `coding-agent-tool-protocol` 的残余清单（同样把 #35/#36 列为未落地）
>   **已于 2026-12-15 一并纠正**，该提案转 ✅ SHIPPED。
>
> ⇒ 「均需新提案或 §七.2 的接线」这句话**对 #35 / #36 已不成立**；§七.2 的**事件/审计族统一**
> （`tool.audit.*` 与 `harness.turn.*` 的归属）仍是**独立的、未完成**的工作项
> —— 它不在 #35/#36 的定义范围内。

---

## 一、背景与问题

### 1.1 现象（**已按 oracle 取证修正**）

今天**不是**「只取 `tool_calls[0]`」——代码里根本没有 `tool_calls` 这个概念。真实断点有三层：

1. **provider 抽象层零承载**（**签批时取证，2026-11-29 现状订正**）：`GenerationRequest{prompt, params}`（`src/common/llm/llm_types.h:69-75`）与 `GenerationResult{text, prompt_tokens, completion_tokens, finish_reason}`（`:77-82`）**都没有** `tools` / `tool_calls` 字段；`LLMConfig`（`llm_config.h:28-116`）也没有能力开关。
   - **2026-11-29 现状**：协议层已承载 —— `GenerationRequest::messages`（`llm_types.h:89`）、`::tools`（`:91`）、`GenerationResult::tool_calls`（`:104`）均已落地（V-F1 `2f89345`）。
2. **请求侧从不发工具清单**（**签批时取证，2026-11-29 现状订正**）：`cloud_adapter.cpp:165-183` / `http_adapter.cpp:102-118` 的 `build_request_body` 只发 model/messages/temperature/max_tokens/stream/top_p/stop——**无 `tools`**。`loop/run` 的 `tools` 参数被传入却从不使用（`pdk/chat_session/src/chat_session.cpp:492` 传入，`pdk/loop_agent/src/pdk_entry.cpp:701-802` 的 `str_arg` 列表中无此项）。
   - **2026-11-29 现状**：请求侧已下发 `tools`（`src/common/llm/cloud_adapter.cpp:184-197`、`http_adapter.cpp:127-136`）；`loop/run` 已真正消费该参数（`pdk/loop_agent/src/pdk_entry.cpp:779-798`，V-F1 `2f89345` / B1.2 `d044290`）。
3. **响应侧根本不识别原生信封**（**签批时取证，2026-11-29 现状订正**）：`cloud_adapter.cpp:341-344` 读 `choice["message"]["content"].get<std::string>()`；原生 tool-calling 响应里 `content` 为 `null` ⇒ nlohmann `type_error` ⇒ `:358-362` 转成 `LLMError{InvalidRequest, "Response parse error: …"}`。即使绕过它，`parse_react_decision`（`pdk_entry.cpp:220-301`）的 L1 分支要求**顶层单对象**且含 `name`+`arguments`（或 `tool`+`args`）——**`tool_calls` 信封不匹配**，L2 正则也不匹配 ⇒ L3 输出 `final=true` + `action_tool="finish"`（`:295-300`），整包被当成最终答案。
   - **2026-11-29 现状**：响应侧已解析原生 `tool_calls[]`（`src/common/llm/cloud_adapter.cpp:366-393`），且 `content:null` 不再误报 `InvalidRequest`；`parse_react_decision` 仍只服务**文本回退**路径（原生协议不经过它）。

结论：**多工具调用丢失的根因是「整包不识别」，不是「只取第 0 个」**；且今天连一次原生工具调用都发不出去。

### 1.2 后果

| 现象 | 影响 |
|---|---|
| 模型不知道有哪些工具、参数长什么样 | 不可能可靠调用；真实 LLM 经常「幻觉」出不存在的工具名 |
| 原生响应整包被静默当作 final answer | 模型想调工具却被当成「已回答」 |
| 只有一条 `role:"user"` 消息（`cloud_adapter.cpp:171-172`） | 原生 function calling 是**协议级闭环**：必须回填 `{"role":"assistant","tool_calls":[…]}` + `{"role":"tool","tool_call_id":…}`，单条 user 消息结构上做不到 |
| 自由文本解析 | 工具名拼写、参数格式靠模型自觉；解析失败没有可诊断契约 |
| 无参数校验 | 缺必填 / 类型错 → 工具侧才炸，模型拿不到可读反馈 |
| 无输出截断契约 | 大输出直接进上下文，撑爆窗口 |

### 1.3 决策要解决的问题

选一个默认的工具调用协议，并写清：承载结构（messages 数组）、fallback 判定机制、参数校验执行点与模式、并行边界、事件与错误语义、退出路径。

---

## 二、决策

**原生 function calling（provider 的 `tools` / `tool_calls`）为默认协议（阶段 A）；自由文本解析保留为 fallback，仅在 provider 能力表判定为「不支持」时启用；两者之间允许一个「临时形态」（阶段 F，见 §三 F）。**

### 2.1 请求/响应承载：messages 数组是**协议必需**

- `GenerationRequest` 增 `std::vector<ChatMessage>`（`ChatMessage{role ∈ {system,user,assistant,tool}, content, tool_call_id?}`）与 `tools`（声明集）；`GenerationResult` 增 `tool_calls`。
- `cloud_adapter.cpp` / `http_adapter.cpp` 的 `build_request_body` 从「单 user 消息」改为「messages 数组」⇒ **公开行为变更，需回归全部 provider 测试**（`tests/test_http_adapter.cpp`、`test_cloud_adapter*`、`test_llm_provider_factory*`）。
- 工具结果以 `role:"tool"` + `tool_call_id` 回填，模型才看得到结果。**没有这一条，§二.5 与 V1/V2/V5/V9 全部不可达。**
- **turn 计数映射（供 ADR-0090 V1 使用）**：**同一响应内的 N 个 tool call 属同一 turn**（turn = provider 响应次数，见 ADR-0090 §2.1）；「3 工具串行」在 ADR-0090 的 mock 脚本中定义为 **3 次带工具的 assistant 响应 = 3 turn**（脚本另加 1 次收尾文本响应 ⇒ 共 4 turn；⚠️ 2026-11-30 事实订正：签批时写的「3 工具串行 = 3 次 assistant 响应 = 3 turn」措辞有歧义，**决策口径「turn = provider 响应次数」未变**）。

### 2.2 默认路径（阶段 A）的行为

1. **声明集随请求下发**：工具清单（名称 + 描述 + JSON Schema）随请求发给 provider；模型返回的 `tool_calls` **全部**执行。
2. **参数校验在类型擦除之前**：`IToolRegistry::ToolFunc` 是 `unordered_map<string,string>`（`include/agenticdsl/contract/itool_registry.h:70-71`），**擦除发生在 `call_tool_json` 默认实现**（`itool_registry.h:108-114`；`ToolFuncJson` 路径本身不擦除，`:141-145` 自述 v1 不单独存储）⇒ schema 校验必须在 stringify 之前用 JSON 原生参数完成。
3. **校验层归属裁决**（登记两份已签批 ADR 的既有不一致）：
   - **既有不一致**：ADR-0058（✅ Approved，`:44-87`）把执行点定在 `IToolRegistry::call_tool` 入口、用 `ValidationLevel{Off,Warn,Strict}`（默认 Warn）；ADR-0073 D3（✅ Approved，`:165-201`）把执行点定在 **ToolCoordinator 4 步 sanitization pipeline**（Schema validate → Layer check → Approval → call_tool）、用 `ValidationMode{Strict,Warn,Ignore}`（`src/common/policy/execution_policy.h:85`）。两者从未被调和，且 ADR-0058 描述的实现**从未落地**（实际 pipeline 在 `src/common/tools/tool_coordinator.h:103-148`，而 `ToolCoordinator` 在 **engine 默认路径不创建**（`src/core/engine.cpp:115-116`，opt-in 兼容），**但 demo 已实例化并注入**（`examples/pdk_chat_demo/main.cpp:523-532`）⇒ `node_executor` 走 coordinator pipeline（`src/modules/executor/node_executor.cpp:537-541`）（**2026-11-29 事实订正**：原文「生产零实例化，grep 仅命中 tests/」已过期）。
   - **本 ADR 裁决**：**原生协议路径的校验执行点 = ToolCoordinator 4 步 pipeline（ADR-0073 D3）**；协议路径**固定 Strict**（校验失败 ⇒ 可读错误回模型 + 允许一次重试）；旧路径维持 ADR-0058 的 Warn 默认。⇒ 两份已签批 ADR 的**执行点分歧以 ADR-0073 D3 为准**，ADR-0058 需按 §七 修订或标注适用范围。
   - **强制转换（coercion）**：基线 #34 含「宽松强制转换」⇒ **协议路径开启 coercion**（int/bool/数字字符串按 schema 转换）；coercion 失败 ⇒ deny（`InvalidParams`）并回模型。
4. **执行结果终态事件**：每个工具调用都有终态事件 `tool.execution.end`（本仓**点分**命名，`src/common/tools/tool_coordinator.cpp:574,709`），未知工具也必须发（`ToolResult{ok=false, error_code=ToolNotRegistered}`，`src/core/types/tool_result.h:75-97`）。
   - **单点发射纪律**：工具事件的生产者**二选一** —— harness **或** `ToolCoordinator`，另一方不得发（否则同一 session 两份 tool 事件）。本 ADR 选择 **harness**（与 ADR-0090 §二.6 的 turn 事件纪律一致）；`ToolCoordinator` 若被接线进 chat 主路径，则由它发、harness 不发（须二选一并写进实现 change）。
     - **2026-11-29 交叉引用（事实层，不改本条纪律）**：demo 注入 coordinator 后，`ToolCoordinator`（`tool_coordinator.cpp:574,709`）与 harness 的执行回路（`include/agenticdsl/tools/tool_call_executor.h:86,133`）**在 demo 宿主上可同时触发** ⇒ 「二选一」是**部署选择**而非现状事实；该接线归属见 `openspec/changes/archive/2026-11-29-tool-exposure-tiering/design.md`（D6，`model_only` 门控落点）。
   - **附录 A 需增补**（**2026-11-29 现状订正，拆成两句**）：`tool.execution.end` 的 payload 现登记为 `tool`/`ok`/`duration_ms`（ADR-0068 `:192-193`）。① **payload 侧已含 `error_code`**（`src/common/tools/tool_coordinator.cpp:98`；失败时另带 `tool.error`，`:713-714`；ADR-0068 `:197` 已登记 `error_code?`）；② **失败路径仍不发 end** —— `tool_coordinator.cpp:709` 仅成功路径发射，校验/审批拒绝等早退分支（`:371` 起共 12 处）全部先于它返回 ⇒ 仍需扩展为「失败路径也发 end」。
5. **输出截断**：**阈值 = 50KB 或 2000 行（先到者），均可配**；超限则截断并落盘，**落盘根目录受 ADR-0004 PathPolicy 约束**（会话/scratch 目录，不得任意写），文件名规则 `<session_id>/tool-<seq>-<tool_name>.txt`。⚠️ 现状：全仓**没有** 50KB 常量（`docker_backend.cpp:234-240` 默认 64KB，`local_backend.cpp:166-174` 仅 shell 后端有 `max_output_bytes`），落盘机制也**不存在** ⇒ 阈值与落盘契约是本 ADR 需要**新建**的。切点白名单由 compaction v2（Phase 2）后续补齐。

### 2.3 并行执行边界

- 同一响应里的多个工具调用允许并行，**结果回填顺序必须与调用顺序一致**。
- **provider 层默认不串行**：ADR-0087 决策 3（✅ Approved，`:49-53`）已把 `SerializingDecorator` 降为 **OPT-IN fail-safe**，`src/common/llm/llm_provider_factory.cpp:122-127` 默认**不注入**（仅 `opts.serializer=true` 时注入并 WARNING）⇒ 并行收益同时存在于 provider 调用与工具执行两层。
- **预算预扣粒度（已决策）**：现有原语只有 `try_consume_node()` / `try_consume_llm_call()`（计数）与 `record_llm_call(tokens, model)`（事后记录）（`src/modules/budget/budget_controller.h:23-46`），**没有按 token 预扣的原语** ⇒ **本期 = call-count 粒度**（复用 `try_consume_llm_call()`）。「按 token 预扣」作为**独立后续决策**（需新增 API），不阻塞本 ADR。
- **工具级 USD 预算无落点**：`ToolMetadata.cost_estimate`（`src/common/policy/execution_policy.h:79`）存在，但 `IToolRegistry::set_cost_callback`（`itool_registry.h:178`）签名是 `(int tokens, const std::string& model)`——**LLM 工具专用** ⇒ 本期**不覆盖**工具级 USD 预算（登记为缺口）。
- **不复用 `DomainWorkerPool`**（ADR-0087 的 4-worker）：worker-pool + queue 语义不保证「按调用顺序归并」（需额外 index 映射），且它是 cognitive 域组件 ⇒ 并行在 harness 侧用轻量 `std::jthread` + 结果槽位（index）实现。
- **与 ADR-0074 D7 的重试阶梯边界**：ADR-0074（✅ Approved，`:405-421`）的失败事件码含 `ERR_SCHEMA_VALIDATION` + `hint`，回收策略 = 自动 retry 最多 3 次 → fallback model → 人工标注。**本 ADR 的「一次重试」属协议层的一次纠正**，走 harness 的 tool-call 回路，**不叠加** ADR-0074 的 retry 阶梯；且协议路径**不发** `llm.dsl.schema_validation_failed`（避免同一次失败被两套机制各重试一次）。

### 2.4 fallback 判定机制（唯一触发源 = 能力表）

- **能力表按 backend 判定**，不放在 per-request 的 `LLMConfig` 里。
- 必须先**修正 `CloudLLMAdapter::available_models()` 的撒谎**（`cloud_adapter.cpp:365-370` 对所有 cloud backend 无条件宣告 `{Chat, ToolUse}`，而该 adapter 遇到 tool-calling 响应会 `InvalidRequest`）⇒ 能力标签必须与真实支持一致。
  > ⚠️ **2026-12-02 取证订正（无决策变更）——本句前提已不成立，「先修撒谎」作废**：
  > ① 该 adapter 现在**已支持**原生协议（`cloud_adapter.cpp:574-588` 解析响应里的 `tool_calls`、
  >    `:361-372` 在请求里发送 assistant 的 `tool_calls`；1.2 / `2f89345` 落地）⇒ 「遇到 tool-calling
  >    响应会 `InvalidRequest`」是 2026-11-28 签批时的状态，已过期（原引用的 `:365-370` 亦已移位）。
  > ② `llama_adapter_provider.cpp:85-90` 与 `http_adapter.cpp:78-84` 只宣告 `{Chat, Completion}`
  >    （**不宣告** `ToolUse`）⇒ 与本节下一条「llama / 本地永久不支持」一致。
  > ⇒ **能力表按 backend 今天是诚实的**，修撒谎**不是** V8 的前置。真正的 V8 前置是
  > **「能力如何进 harness」**（`ITurnProvider` 只有一个虚函数 `generate` ⇒ harness 拿不到能力表）
  > —— 已由 **§二.7.4** 裁定（装配期 `optional<bool>` + 未填即 fail-fast）。
  > 残留缺口只是 **per-model 粒度**（`cloud_adapter.cpp:617` 对所有 cloud 模型无条件宣告 `ToolUse`）
  > ⇒ 记 refinement，不阻塞。详见「实现现状」V8 行。
  > **本条仍有效的部分**：能力标签必须与真实支持一致（原则不变）、能力表按 backend 判定不放 per-request
  > `LLMConfig`（不变）、不存在运行期自动降级（不变，§二.7.4 的「装配期定一次」正是它的实现形态）。
- **llama / 本地路径永久不支持**：`llama_adapter_provider.cpp:103` 是裸 completion（无 chat template、无 tool grammar），`pdk/llama_engine` 是 `EXCLUDE_FROM_ALL` 的骨架 ⇒ fallback 对本地推理是**一等公民**。
- **不存在运行期自动降级**：只有能力表判定为「不支持」才走 fallback；`InvalidRequest`（含 415/400）一律上报，**不静默降级**（否则「上下文超长」与「协议不支持」不可区分）。
- **fallback 路径的实现位置**：`loop/run` 内的 `parse_react_decision` 保留为**自由文本 fallback 路径**（仅能力表判定不支持时走）；**阶段 F 的实现位置 = harness turn 体**（ADR-0090 §二.1），不放在 plugin 内（避免与 harness 路径形成两套协议实现）。

### 2.5 声明集来源：本 ADR 消费暴露度策略的**输出**，不定义其来源

- 「暴露哪些工具」由 `coding-agent-tool-discovery-tiering` 决定 ⇒ **依赖关系，不是正交**。
- `AgentConfig::tools` 今天只是 `std::vector<std::string>`（仅名字，`include/agenticdsl/pdk/chat_session.h:125`），且 `chat_session.cpp:585` 已把它当 `loop_args["tools"]` 传下去（**V-F1（`2f89345`）/ B1.2（`d044290`）起 `loop/run` 真正消费该参数**，`pdk/loop_agent/src/pdk_entry.cpp:779-798`）⇒ 落地原生协议时该结构必须能表达「暴露哪些 + deferred/hidden」，与 tiering 的活动集是**同一个数据结构**。
  > **2026-11-30 事实订正（就地指针，不改本决策）**：1.4 的实际分档载体是 `ToolMetadata::exposure`（4 档）+
  > `ToolExposurePolicy` + `HarnessConfig::tools`（`chat_session.cpp:376` 声明、`:379` 把 `agent_cfg.tools` 拷入 `hcfg.tools`；
  > ⚠️ **2026-12-02 锚点订正（无决策变更）**：原写 `:315` / `:318` 是 Phase 1 签批时的行号，
  > 已被后续提交推移 ⇒ 实际为 `:376` / `:379`（`HarnessConfig hcfg;` / `hcfg.tools = agent_cfg.tools;`））；
  > **活动集的唯一来源仍是 `AgentConfig::tools`**（经拷贝传递）⇒ 本决策的「同一来源」性质成立，
  > 差异只在「deferred/hidden 的表达位置」⇒ 载体表述订正见 §五 V10 的事实订正括注。
  > **读法**：本决策句里的「该结构」读作**声明集载体**（`tool_declarations.h` 的组装结果），不是 `AgentConfig::tools` 本身。
- **落地顺序（已决策）**：**1.2（本 ADR）先落地**，声明集 = **全部带 `input_schema` 的已注册工具**（不引入活动集/deferred，只打通 `AgentConfig::tools` 直通 + schema 下发）；**1.4（`coding-agent-tool-discovery-tiering`）再收窄**为活动集/分层/搜索，并把该结构扩为可表达 deferred/hidden。理由：1.2 不被 tiering 阻塞，「工具清单下发」的收益先兑现；tiering 的收窄是纯增量。

### 2.6 工具元数据的真实缺口

- ✅ 已有：`ToolMetadata.input_schema` / `output_schema`（`src/common/policy/execution_policy.h:83-84`，ADR-0073 D2 已 ship）+ schema 生成器（`include/agenticdsl/tools/schema_generation.h`，`DECLARE_TOOL_V3` 自动生成）。
- ❌ 缺口 1：**contract 层无 metadata 通路** —— `IToolRegistry::list_tools()` 只返回名字（`itool_registry.h:115`），`ToolRegistry::list_metadata()`（`src/common/tools/registry.h:84`）**不在 contract 上**；而 `chat_session.cpp:502` 与 `pdk_entry.cpp` 拿到的都是 `IToolRegistry&`。
  - **改法**：在 contract 上新增**纯虚**方法（生产实现 2 个：`ToolRegistry` / `SecureToolRegistry`；测试 stub 23 个——本仓有 25 文件批量 override 先例）⇒ **不用默认 no-op**：默认 no-op 会让未 override 的实现**静默返回空声明集**，正是本 ADR 要消灭的症状（#1「模型不知道有哪些工具」）。
  - **兜底纪律**：调用方在「实现不支持 metadata」时**必须显式降级**为「仅名字 + 一句话描述」，**禁止静默发送空 `tools`**。
- ❌ 缺口 2：**coding agent 要用的工具零 schema** —— `pdk/fs_tools/src/pdk_entry.cpp:61-95`（`fs/read`）、`pdk/shell_tools/src/pdk_entry.cpp:46+` 均无 `input_schema`。
- ⚠️ chat 主路径**在未注入 coordinator 时**绕过 `ToolCoordinator`（`src/modules/executor/node_executor.cpp:537-541` 只有注入 coordinator 才走审批/校验/审计；**demo 已注入** ⇒ demo 走 pipeline，**其他宿主默认不注入**）⇒ 原生调用若由 harness 直调 registry，将**继承**「无 ApprovalHandler 门 + 无 ADR-0073 D3 校验 + 无 ADR-0069 审计」的既有缺口。本 ADR **不承担**该缺口（另立 change），但必须显式承认（§七登记）。

---


### 2.7 V5 / V7 / V8 的实施契约（2026-12-02 修订，作者已裁）

裁决请求：`.rddf/state/decisions/2026-12-02-adr0091-parallel-and-fallback-judgement.md`；
审稿留痕：`.rddf/reviews/adr-0091-v5-v7-v8-amendment.md`。本节把已批准的四选项写成**可实施、可机判**的条款。

#### 2.7.1 V5 事件配对（Q1-A）

- `tool.execution.start` / `tool.execution.end` 的 payload **增 `tool_call_id`**（additive）。
- **配对键取值 = provider 给的 `ToolCall.id`**（不是内部生成的 `request_id`）。
  ⚠️ **明文禁止**用 `request_id`（`tool_coordinator.cpp:57-61` 生成的 `tc-<ts>-<n>`）冒充配对键 ——
  它与 `harness.turn.end` 的 `tool_results[].tool_call_id`（`agent_harness.cpp:464-466`）**不同源**，
  一旦冒充，两条事件流无法互相配对，本条款的目的直接落空。
- **Coordinator 路径的传递管线**（`ToolCoordinator::execute` 签名 `(meta, ctx, args, token)` ⇒ 拿不到 `ToolCall`）：
  `ToolCallContext` 增 **additive 字段 `tool_call_id`**（`execution_policy.h:127-134`），由
  `CoordinatorBackend::execute` 填、两个发射点（`tool_coordinator.cpp:470` + `ExecutionEndGuard`）消费。
  ⚠️ 只加一个 string 字段，**不是**把整个 `ToolCall` 塞进 ctx（那是 §三 已否的 Q2-B）。
- **事件顺序不再是契约**：只保证「每条定论调用必有 start + end」+「按 `tool_call_id` 可配对」；
  跨调用发射顺序在并行下不保证 ⇒ `tests/test_coordinator_backend.cpp:199-202` 改为按 call id 配对 + 计数，
  **不得**整段删掉（只此一处断言跨调用顺序；`test_llm_tool_protocol.cpp:441-446` 断言的是回填顺序，不受影响）。

#### 2.7.2 V5 并发安全（Q2-A）

- `CoordinatorBackend::current_call_` 的替代品：**namespace 作用域 `thread_local` 指针 + RAII save/restore**
  （进入 `execute` 保存旧值、析构恢复；**不是**析构时置 `nullptr`）。
  ⚠️ **不得**写成「`thread_local` 修饰非静态数据成员」—— **该形式是非法 C++**
  （GCC：`error: storage class specified for 'cur'`；2026-12-02 本机 g++-14 `-std=c++17/c++23` 实测拒绝）。
  也**不得**退化成普通 `static`（跨线程共享 ⇒ race 原样回来）。
  RAII save/restore 顺带修掉三个潜伏面：同线程嵌套覆写、`execute` 抛异常后留 stale 指针、同一次 execute 内二次读。
- **审批互斥三条款**：
  1. 用 **`std::recursive_mutex`**（或按线程 id 放行重入），**同时覆盖** `gate_` 与 `host_callback_`
     两条回调路径（`coordinator_backend.cpp:69-75`）—— 嵌套调用在**同线程**（`tool_chain.h:36` 的
     前提），且 `ToolCoordinatorNestingGuard` 允许 depth ≤ 2（`tool_coordinator.cpp:33-34`）
     ⇒ 普通 `std::mutex` 会在「A 需审批 → A 内部调 B 也需审批」时**同线程自死锁**。
  2. **审批超时从回调被调用时起算**，不含等锁时间（`ApprovalHandler` 默认 300s）—— 否则排队的审批被误拒。
  3. **gate 实现不得依赖 harness 主线程推进**（输入须来自独立线程）：并行后 gate 跑在 worker、主线程在 `join`，
     等主线程渲染即真死锁。现状 demo 未注入 gate（`grep set_approval_gate examples/pdk_chat_demo/main.cpp` = 0）
     ⇒ 本条是契约约束，不是修活 bug。
- **嵌套守卫跨代际播种**：`tls_nesting_depth` / `tls_active_call_stack`（`tool_coordinator.cpp:33-34`）是
  per-thread ⇒ 并行 worker 每代**深度预算清零**，把 ADR-0051 v1「跨线程 cycle 不可检测」的**已接受限制**
  升级为**可跨代际无限递归**的洞。**规定**：spawn worker 时把父线程这两个 tls 播种进 worker 起始状态；
  若不播种，须在此登记并给出替代上界（如 chain 深度上限）。

**hook 与扩展 handler 的并发契约（2026-12-03 补，作者已裁）**

§二.7.2 的三条款封了 `current_call_` / 审批互斥 / 嵌套守卫，但**只字未提 hook**；ADR-0069 §4 只说
「同步钩子 only」（= **不引入异步回调**，**不等于**单线程）。V5 之后 pre/post hook 在 worker 线程里执行
⇒ **插件代码进入并行面**，必须显式定契约。

- **H1 hook 必须可重入**：`ToolHookRegistry::apply_pre_hooks / apply_post_hooks` 在同一并行批次里被
  多个 worker **并发**调用 ⇒ hook 实现 MUST NOT 假设串行、MUST NOT 依赖「上一次调用的全局副作用」。
- **H2 注册表查找只读**：**生产路径**上注册只发生在插件加载期（`pdk_register_hooks`；examples 树零直接
  调用）⇒ 并发 `apply_*` 本身安全；**批次在飞时不得注册**（契约约束，实现侧不加锁）。
- **H3 卸载前置条件**：`ToolHookRegistry::clear()`（实现注释 `src/common/tools/tool_hook_registry.h:58`；
  测试示范 `tests/test_hook_wiring_e2e.cpp:226-256`；同款纪律见 `docs/specs/extension-events.md` 的
  「生命周期」段）**MUST 在无任何在飞批次时调用**（宿主先停会话 / join 再 `dlclose`）。
  ⚠️ `PluginLoader::unload_plugin`（`plugin_loader.cpp:580-616`）**不负责 clear** ⇒ **clear 是宿主责任**。
  当前实现无锁 ⇒ 并发 `clear()` 是数据竞争；但该风险的本质是**代码寿命**（`dlclose` 后函数指针悬垂），
  加锁治不了 ⇒ 本条把「先停再卸」从惯例升格为**契约**（静止点 = `execute_tool_calls` 的 jthread join）。
- **H4 共享状态自负责**：hook 读宿主共享状态（如 `budget_agent` 的 pre-hook 读
  `BudgetStore::remaining_usd()`）⇒ 该读 MUST 自带同步（现状：`BudgetStore` 内部 mutex ✓）。
  ⚠️ **check-then-act 不原子**：并行批次可能**同时**看到「预算未耗尽」而双双放行 ⇒ 超支是
  **已接受限制**（预算门是软门；硬上限需执行侧 reserve，归属 budget_agent / ADR-0031 §8，
  **不在本 ADR 范围**）。
- **H5 warnings 是 per-call**：`hook_warnings` 是每次 `execute` 的局部 vector（引用传参）⇒
  FailOpen 写 warning **不跨线程共享**（本条是澄清，不是新约束）。
- **H6 扩展 handler 同理**：`ExtensionRegistry::dispatch_extension_event` 复制订阅表后在**锁外**调用
  handler（handler 可再订阅/退订 ⇒ 不能持锁调用）⇒ 并行批次下 handler **可能并发执行**；
  `subscribe / unsubscribe / clear` 加锁 ⇒ 与 dispatch 并发安全。⇒ handler 实现 MUST 线程安全。
  ⚠️ **卸载前置条件同 H3**：加锁只保表安全，**不保代码寿命** ⇒ 宿主 MUST 在 `dlclose` 前
  `ExtensionRegistry::clear()`；且**无任何在飞 dispatch**（扩展事件的派发点不止工具批次 ——
  `turn.start` / `turn.decision` / `message.assembled` / `model.*` 在 harness 线程同步派发 ⇒
  静止点是「停会话」，不只是 join 工具批次）。
- **H7 顺序不是契约**：同一次调用内 hook 按 priority + 注册序**串行**、同一事件内 handler 按注册序
  **串行**；**跨调用 / 跨事件**在并行下**不保证**顺序（与 §二.7.1 的事件顺序口径一致）。

#### 2.7.3 V7 标注键（Q3-A）

| 项 | 规定 |
|----|------|
| 键名 | `ToolResult.meta["protocol"]` |
| 值域 | `{"native_tool_call", "free_text"}` —— 二选一，**不得混用** |
| F 阶段 | 用**另一个键** `meta["protocol_stage"]`，值域**写死单值** `"stage_f"`；同一结果**不得**同时含 `protocol` 与 `protocol_stage` |
| 打标位置 | 执行回路**收尾处统一打标**（backend 返回后、截断前）⇒ 成功 / 失败 / 本地拒绝（hidden、审批拒绝、未注册）**全覆盖**；只给成功路径打标 = 违反本条 |
| 键缺席语义 | 回路之外产生的 `ToolResult`（DSL / `loop_agent` 路径）键**缺席**；消费者须把缺席读作「**不适用**」，**不是** native |
| provider 支持但调用失败 | **不得**降级为 `free_text`（§二.4）：结果仍标 `native_tool_call` + 错误照上报 |

#### 2.7.4 V8 能力表如何进 harness（原 ADR 未覆盖，本次补齐）

**问题**：§二.4 定「能力表是唯一触发源」，但 harness 依 ADR-0090 §二.4 只能依赖 `contract/*.h`，
而 `available_models()` 在 `ILLMProvider` 上；`ITurnProvider` 只有 `generate` 一个虚函数
⇒ harness **物理上拿不到**能力表。

**决策**：走**装配期布尔**，不给 `ITurnProvider` 加能力查询。

| 项 | 规定 |
|----|------|
| 管线 | 宿主在**持有 `ILLMProvider` 的装配点**读 `available_models()` → 经 `ChatSession` 新增的配置入口 → 拷入 `HarnessConfig`。⚠️ 宿主**不能**直接构造 `HarnessConfig`（PDK 内部结构，由 `ChatSession` 从 `AgentConfig` 派生，`chat_session.cpp:376-379`）⇒ **必须有中间入口**，否则实施者发现此路不通会回头推翻本决策 |
| 类型 | **`std::optional<bool>`**；`nullopt` ⇒ **run 启动即 fail-fast**，错误信息点名 `available_models()` |
| 为什么不用裸 `bool` | `= false` ⇒ 宿主忘填时**静默**走 free_text（有能力却不用，正是 §二.6 要消灭的静默退化）；`= true` ⇒ 无能力 provider 每轮 `InvalidRequest`。`optional`+fail-fast 把代价留在**装配期**而非转嫁最终用户 |
| **不变量** | 能力位是能力表的**装配期投影**，能力表仍是**唯一触发源**；禁止从 config 文件 / env 直填该位 |
| 运行期变更 | 今天不失效（`request_model_switch` 只记偏好、provider 切换**尚未接线**；`set_model` 只换同 provider 的模型名）。**但**接线运行期 provider 切换时**必须**重算能力位或重建会话，否则本位退化为静态猜测 —— 义务随本条登记 |
| llama / 本地 | 恒 `false`（§二.4 既有裁决不变） |

**被否**：给 `ITurnProvider` 加纯虚能力查询。理由（**更正**裁决请求里那条：§二.6 反对「用默认 no-op 代替纯虚」，其理由是「默认实现会静默返回空声明集」——该理由**不适用于**纯虚 bool，因为纯虚没有默认实现、不存在静默空值。改用以下两条成立的理由）：
① 两条路线**重算义务等价**（`TurnProviderAdapter` 包固定 `ILLMProvider&`，切换后照样要重建 + 重填）；
② 能力是**装配期事实**，挂在 per-turn 契约上是概念错位。

---

## 三、选项对比表

| 选项 | 结论 | 理由 |
|---|---|---|
| **A. 原生 function calling 为默认 + 文本解析 fallback（阶段 A，签名）** | ✅ 采纳 | 主流 provider 全部支持 `tools`/`tool_calls`；模型能看见工具清单与参数 schema ⇒ 可靠调用、并行、参数校验成为可能；文本解析保留为兼容路径 |
| B. 纯自由文本解析（保持今天） | ❌ 否决 | 工具清单不发 ⇒ 模型只能猜；原生响应整包被当 final answer |
| C. 纯原生 function calling（不留 fallback） | ❌ 否决 | llama / 本地模型是**裸 completion**，结构上不可能支持原生调用 ⇒ fallback 是本地推理的唯一路径，必须按一等公民维护 |
| D. 自研 DSL 指令协议 | ❌ 否决 | 本仓已有 DSL 编排层（parser + topo_scheduler），baseline #41 判定「DSL 图即等价物（结构化、可预算、可审计）」；自研协议与 DSL 重复，且丢掉模型的工具调用训练分布 |
| E. 用 MCP 作为唯一工具协议 | 🟡 后置（Phase 4） | MCP 是**跨进程**工具发现/调用机制，不是模型侧协议；引入 MCP 的真正前置是「工具声明集」抽象（§二.6 缺口 1） |
| **F. 阶段 F（临时形态）：provider 侧发 `tools`，响应侧把原生 `tool_calls` 序列化进 `GenerationResult.text`，复用 `parse_react_decision` 的 L1 分支** | 🟡 采纳为**阶段 A 之前的临时形态** | 省掉 `GenerationResult` 加字段与 `role:"tool"` 回填即可让模型「看得见工具清单 + schema + 可靠调用」。**明确不是等价替代**：丢掉真正的 `tool_calls` 语义与 `tool_call_id`；**且 L1 分支一次响应只承载 1 个 tool call**（`pdk_entry.cpp:220-256` 的 L1 命中即 `return` 单个 action）⇒ **F 阶段不满足 V1/V5/V9**；F 阶段的 `protocol` 取值须单列（既非 native 也非 free_text）。**落点 = harness turn 体**（不放在 plugin 内）；**退出条件** = 阶段 A 落地 |

---

## 四、后果 / 代价

### 正面

- 模型看得见工具清单与参数 schema ⇒ 工具调用从「猜」变成「声明」；
- 支持并行调用 + 参数校验 + 可读错误反馈；
- 工具执行事件面统一（未知工具也有终态、不再 throw 崩 turn），可观测；
- 输出截断契约让大工具输出不再撑爆上下文。

### 负面 / 代价

- **provider 抽象层要改**（`GenerationRequest` / `GenerationResult` / `LLMConfig` / 两个 adapter）⇒ 公开 API 变更 + provider 测试回归面；
- `messages` 数组改造是公开行为变更（今天永远一条 user 消息）；
- provider 差异（`strict`、`tool_choice` 等各家子集不同）⇒ 需要一层能力适配；
- contract 层要加 metadata 访问器（**纯虚** ⇒ 生产 2 个 + 测试 stub 23 个实现者需改）；
- fs/shell 两族工具要补 `input_schema` 与参数文档；
- fallback 路径必须长期维护（本地推理的唯一路径）；
- 工具级 USD 预算本期不覆盖（§二.3）。

### 风险

| 风险 | 缓解 |
|---|---|
| 模型返回未注册工具名 | §二.2.4：发 `tool.execution.end` + `ToolResult{ok=false, error_code=ToolNotRegistered}`，错误回模型，允许一次重试；**不再 throw**（今天 `node_executor.cpp:297` 直接 `throw std::runtime_error("Tool 'X' not registered for node: /path")`，且发生在 emit 之前） |
| 并行调用导致 budget 扣费顺序不确定 | §二.3：预扣粒度未决期间默认 call-count；结果回填按调用顺序；并发度受预算与资源管理器限制 |
| fallback 掩盖原生协议失败 | §二.4：fallback 触发源唯一 = 能力表，无运行期自动降级；`InvalidRequest` 一律上报 |
| schema 暴露泄露内部实现 | §二.5：schema 由暴露度策略过滤后生成；未暴露的工具不出现在 schema 里 |
| 参数校验过严导致模型反复失败 | 错误信息必须可读（含期望类型与实际值）；一次重试仍失败则终止并诊断；不与 ADR-0074 阶梯叠加（§二.3） |
| 校验层归属与两份已签批 ADR 分歧 | §二.2.3 已裁决（执行点 = ToolCoordinator pipeline / 协议路径固定 Strict），§七 登记 ADR-0058 的修订义务 |
| 事件双发（harness 与 ToolCoordinator 各发一份 tool 事件） | §二.2.4 单点发射纪律：生产者二选一 |
| `GenerationRequest` 加字段破坏既有测试 | `mock_provider.h:117` 的 `call_history()` 断言需回归；provider 测试全量回归 |
| 阶段 F 与阶段 A 判据混用 | §五「阶段 → 判据」映射表：F 阶段只 gate V-F1 |

### 回滚 / 退出路径

- **能力表整体（或按 backend）关闭** ⇒ 回退自由文本路径（`parse_react_decision`），不需要回滚任何代码路径。
- `GenerationRequest` / `GenerationResult` 新字段为 **additive** ⇒ **不回滚 ABI 即可关停**原生路径。
- **阶段 F 的退出条件**：阶段 A 落地（F 的全部收益被 A 覆盖）⇒ 移除 F 的序列化分支；F 与 A **不得并存**（否则同一响应有两种解析路径）。
- 不可回滚项：已按原生协议写入 provider 侧的消息历史（`role:"assistant"` + `tool_calls`）在切换回文本路径后需丢弃或转换（登记为迁移注意事项）。

---

## 五、Verification（可勾选验收判据）

> 前瞻判据（签批后由实施 change 逐条兑现）。**已勾选者的实测证据见下方「实现现状（2026-11-30 复评）」**；
> 未勾选者表示「决策已定、实现未做或环境不可达」—— 不是「判据不存在」。

### 5.1 阶段 → 判据映射

| 阶段 | 生效判据 | 备注 |
|------|----------|------|
| **F（临时形态）** | **V-F1** | F 一次响应只承载 1 个 tool call ⇒ V1/V5/V9 **不适用**；F 的 `protocol` 取值单列 |
| **A（签名形态）** | V1、V2、V3、V4a/V4b、V5、V6、V7、V8、V9、V10 | 全量生效 |

- [x] **V-F1**（F 阶段唯一判据，CI 无 key 可跑）：provider 请求体含 `tools`，且每项含 `name` / `description` / `input_schema` —— 用 **Recording Provider** 断言请求体 JSON。
- [x] **V1**（AC-1，A 阶段）：mock provider 返回 2 个 `tool_calls` ⇒ 2 个都执行，且结果回填顺序与调用顺序一致。
      *子前置*：`GenerationResult` 增 `tool_calls` 字段 + `MockLLMProvider` 增 `enqueue_tool_calls()`。
- [x] **V2**（AC-2，A 阶段）：非法参数（缺必填 / 类型错）⇒ 模型收到可读错误；重试一次可成功。
      *子前置*：校验发生在 stringify 之前（§二.2.2）；协议路径固定 **Strict**（§二.2.3）；coercion 失败 ⇒ deny + 回模型。
- [x] **V3**（AC-3，A 阶段）：未知工具 ⇒ `tool.execution.end` 仍发出，且 `ToolResult{ok=false, error_code=ToolNotRegistered}`，**不再 throw**。
- [x] **V4a**（A 阶段）：截断阈值常量已定义且可配（50KB / 2000 行，先到者）。
- [x] **V4b**（A 阶段）：落盘文件内容完整，路径落在 PathPolicy 允许的会话/scratch 目录内，文件名符合 §二.2.5 规则。
- [x] **V5**（AC-5，A 阶段，**2026-12-02 机判化**）：mock 下 **2 个各 200ms 的 sleep 工具在同一响应里返回**⇒ 批次总耗时 **< 1.5× 单个 sleep 耗时**（**自校准比值**，不用绝对阈值 —— 单跑 <5ms 的断言在 ctest 并行 232 binary 下会漂到 100-300ms，AGENTS.md 模式 #7）；**回填消息顺序 == 调用顺序**；本批次每个 `tool_call_id` 恰好 **1 条 start + 1 条 end**（按 `args["tool_call_id"]` 配对，**不断言**跨调用的事件发射顺序）；`build-tsan` 树跑该用例 **0 warning**。契约见 §二.7.1 / §二.7.2
      > **✅ 达成（2026-12-03 实施登记，决策未变）**：并行形态 = **轻量 `std::jthread` + index 槽位**（`include/agenticdsl/tools/tool_call_executor.h`：原子游标认领 index，每个调用写自己的槽位 ⇒ **回填顺序恒等于调用顺序**；worker 数 = `min(调用数, clamp(hw, 2, 8))`；末尾带默认值的 `parallel=false` 可退回串行）；事件配对键 `tool_call_id`（= provider 的 `ToolCall.id`，**不是** `request_id`）由 `ToolCallContext` 传递，两个发射点（Coordinator 的 start + `ExecutionEndGuard`、回路自己的 `emit_tool_event`）都带；并发安全三条款按 §二.7.2 落地：`current_call_` ⇒ **namespace 作用域 `thread_local` 指针 + RAII save/restore**、审批回调用 **`std::recursive_mutex`** 同时覆盖 `gate_` 与 `host_callback_`（超时不含等锁时间）、嵌套守卫**跨代际播种**（worker 继承父线程深度预算与调用栈）+ 链帧播种（用量按 worker 独占槽位收集、join 后上汇）。**证据**：`tests/test_tool_parallel_execution.cpp`（6 例 / 53 断言，含消融对照 `parallel=false`）；门禁 core **300/300** + examples **39/39**；TSan 定向 10 个二进制 **0 warning**；OpenSpec change `2026-12-03-tool-protocol-v5-parallel`（已归档，`--strict` valid）
- [x] **V6**（AC-6，A 阶段，**改为可区分的确定性判据**）：provider 请求体含 `tools` 且每项含 `name` / `description` / `input_schema`（Recording Provider 断言请求体 JSON，CI 无 key 可跑）。真实 LLM 的「未知工具错误率下降」降级为**非阻断的人工观察记录**（无 key / 无余额时不可执行，且自由文本基线≈100% 无区分度）。
- [x] **V7**（A 阶段，协议标注粒度，**2026-12-02 机判化**）：native 路径下**所有经执行回路的** `ToolResult`（**含失败与本地拒绝**）满足 `meta["protocol"] == "native_tool_call"`；fallback 路径 `== "free_text"`；F 阶段结果含 `meta["protocol_stage"] == "stage_f"` 且**不含** `protocol` 键（两键互斥）；capability=true 的 stub provider 返回 `InvalidRequest` ⇒ 结果**仍标 native**、错误照上报，并用 spy 断言 free_text 解析器**未被调用**（=「不得降级」的可观测形式）。契约见 §二.7.3
      > **✅ 达成（2026-12-02 实施登记，决策未变）**：打标点 = **执行回路收尾处唯一一次**（`include/agenticdsl/tools/tool_call_executor.h` 的 `execute_tool_calls`：结果产出之后、截断之前）⇒ 成功 / 失败 / 本地拒绝（未注册 / 审批拒绝 / hidden）**全覆盖**；协议参数为**末尾带默认值**（`ToolCallProtocol::kUnset` ⇒ 键**缺席** = 回路之外「不适用」，既有调用点零修改）；harness 按能力位传 `kNativeToolCall` / `kFreeText`；**阶段 F 不适用** —— 按 §三「阶段 F 的退出条件 = 阶段 A 落地」，F 的序列化分支从未实现 ⇒ `protocol_stage` 全仓零命中（两键互斥天然成立，本 change 未引入该键）；「不得降级」的可观测形式 = 自由文本解析器**调用计数**（`free_text_parse_count()`，原子）。**证据**：`tests/test_pdk_chat_session_protocol_labeling.cpp`（7 例 / 36 断言）；门禁 core 299/299 + examples 39/39；OpenSpec change `2026-12-02-tool-protocol-v7-protocol-label`（已归档，`--strict` valid）
- [x] **V8**（A 阶段，fallback 正向可用性，**2026-12-02 机判化**）：capable stub provider 装配 ⇒ `TurnRequest.tools` **非空**；incapable stub provider 装配 ⇒ `TurnRequest.tools` **为空**且走 free_text 路径、模型**仍能成功调用一次工具**；能力位**未填**（`nullopt`）⇒ **run 启动即 fail-fast** 且错误信息含 `available_models` 字样。契约见 §二.7.4
      > **✅ 达成（2026-12-02 实施登记，决策未变）**：装配期能力位落地 —— `HarnessConfig::supports_native_tool_calls`（`std::optional<bool>`）+ `ChatSession::set_model_capabilities(...)` + `AgentHarness::set_model_capabilities(...)`；宿主装配点读 `available_models()` ⇒ `agenticdsl::native_tool_capability()`（能力位的唯一合法产生方式）；未填 ⇒ `run()` 起点 fail-fast（`harness.run.error` / `error_code=CapabilityUnknown`，错误信息含 `available_models`）；free_text 三级解析器**下沉为公共单一实现**（`include/agenticdsl/tools/free_text_tool_call.h` + `src/common/tools/free_text_tool_call.cpp`），**插件与 harness 共用同一份代码**（`pdk/loop_agent` 的 `parse_react_decision` 改为委托，输出形状不变）；harness 侧 free_text 路径：不下发 `tools`、system 消息列工具名、自由文本还原成 `ToolCall` 并走同一执行回路。**证据**：`examples/pdk_chat_demo/tests/test_agent_harness_capability.cpp`（4 例 / 23 断言：V8-1 capable 非空 / V8-2 incapable 空 + 工具真实执行一次 + 结果回填 / V8-3 未填 fail-fast + provider 未被调用 / V8-4 能力表三口径）；门禁 core 298/298 + examples 39/39；OpenSpec change `2026-12-02-tool-protocol-v8-capability`（已归档，`--strict` valid）。**运行期变更的义务随 §二.7.4 登记**：接线运行期 provider 切换时 MUST 重算能力位或重建会话 |
- [x] **V9**（A 阶段，混合并行）：3 个调用（1 成功 + 1 未知工具 + 1 非法参数）⇒ 3 条 `tool.execution.end` 全发，且回填顺序 = 调用顺序。
- [x] **V10**（A 阶段，声明集来源）：声明集（**`tool_declarations.h` 组装**；活动集唯一来源 = `AgentConfig::tools` → `HarnessConfig::tools`，`pdk/chat_session/src/chat_session.cpp:376` 声明 / `:379` 拷贝 —— ⚠️ **2026-12-02 锚点订正（无决策变更）**：原写 `:315` / `:318` 已被后续提交推移）**能表达**「暴露哪些 + deferred/hidden」（与 `coding-agent-tool-discovery-tiering` 协同），且未暴露的工具不出现在 provider 的 `tools` 字段里；实现不支持 metadata 时**显式降级**为「仅名字 + 一句话描述」，**不得静默发送空 `tools`**。
  > **2026-11-30 事实订正（判据载体，无决策变更，T3）**：谓词与条件一字未变；删掉的是错误的**主语括注**（`AgentConfig::tools` 只是名字列表，不承载分档）。
  > 分档载体 = `ToolMetadata::exposure`（4 档）+ `ToolExposurePolicy`（规则/排除）+ `HarnessConfig::tools`（点名活动集），
  > 由 `tool_declarations.h` 组装出声明集。**判据的功能要求全部兑现**（未暴露者不入 `tools` 字段 / 无 schema 显式降级 / 不静默发空 `tools`）。

---

## 六、关联与后续

- 本 ADR 只决策**协议**；schema 生成、暴露度过滤、并行执行的具体实现属 `coding-agent-tool-protocol` 的 change 范围。
- 与 [ADR-0090](adr-0090-turn-loop-ownership-cpp-harness.md) 互为前置、同批签批；**turn 计数映射**见 §二.1 末条。
- 工具「暴露给模型」的策略由 `coding-agent-tool-discovery-tiering` 决定（§二.5 是依赖关系）。
- MCP（Phase 4）在本协议之上；引入 MCP 的真正前置是「工具声明集」抽象（§二.6 缺口 1）。

### 6.1 Pi baseline §E（#32–#43）覆盖表

| 条目 | 本 ADR 覆盖 | 说明 |
|---|---|---|
| #32 声明集（工具清单下发） | ✅ | §二.2.1（部分随 tiering） |
| #34 参数校验 + 宽松强制转换 + 错误回给模型 | ✅ | §二.2.2/§二.2.3（执行点裁决 + coercion 开启）；**2026-11-30 已接线落地**：`ToolCoordinator` 作为 chat 主路径执行后端（`coordinator_backend.{h,cpp}`），4 步 pipeline 真正生效 |
| #35 生命周期事件 start/**update**/end | ✅ | start/end 已覆盖（§二.2.4），且 **2026-11-30 起覆盖全部退出路径**（`ExecutionEndGuard`：校验/layer/审批拒绝、异常也发 end）。**`update` 判定「不适用」**：它需要「长跑工具流式吐输出」的生产者，当前所有工具都是一次性返回 ⇒ 造这个主题只会得到没有生产者的死代码（同 #41 codemode 的处理口径） |
| #36 调用前 block / 改参 | ❌ | 未覆盖（与 ToolCoordinator 接线相关）→ 需新提案 |
| #37 错误结果（isError / content blocks / details / usage / nestedCalls） | ✅ **2026-11-30 落地** | 错误语义 = `ok=false` + `error_code`（**不引入 Anthropic 式 content blocks**：OpenAI/DeepSeek 的 `role:"tool"` 只接受字符串 content，改了会 400）；`ToolResult` 末尾追加 `usage{tokens_in,tokens_out}` + `details`（结构化附加信息，不回填模型）；嵌套调用清单由 `chain_id` + `details` 承载。实现见 `openspec/changes/archive/2026-11-30-tool-result-chain/` |
| #38 嵌套调用链 ID / usage 累加 | ✅ **2026-11-30 落地** | `include/agenticdsl/tools/tool_chain.h`（thread-local `Scope`）+ `execute_tool_calls` 每调用开/继承链：顶层 `chain_id` = `<session>:<tool_call_id>`，嵌套继承父链；子调用用量经作用域析构向父帧合并 ⇒ 父级 `ToolResult.usage` 含子调用。`NodeExecutor::dispatch_to_tool` 在链内时继承父链 ID（DSL 子引擎自动带链），**不**自造新链 |
| #39 大输出截断 | ✅ | §二.2.5（阈值 + 落盘需新建） |
| #40 工具搜索（发现未声明工具并激活） | 不适用 | 归 **1.4** `coding-agent-tool-discovery-tiering`（roadmap:111/383） |
| #41 脚本化调用层（codemode） | 不适用 | baseline 判定「DSL 图即等价物」 |
| #42 MCP | 🟡 | Phase 4 后置 |
| #43 工具注解（readOnly / destructive / idempotent / openWorld） | ✅ **本 ADR 裁决：并入本项** | roadmap:294 明确归 1.2；实现见 `openspec/changes/archive/2026-11-30-tool-annotations/`。**2026-11-30 事实订正**：注解落在 `ToolMetadata`（末尾 4 字段）+ 由**审批门**与 `tool.execution.start` 审计消费；**未**下发到 provider —— OpenAI/DeepSeek 的 `tools[].function` 无该字段（发了会 400），MCP 路线的 `tools/list` 自带 `annotations`，归 Phase 4.1 |

### 6.2 注解在 #43 之后的追加（**本节不是决策变更**，只登记事实与指针）

`ToolMetadata` 的注解族在 #43 落地后**又追加了一项**，它**不属于** #43 的四个 MCP 对齐注解：

| 字段 | 语义 | 出处 | 消费方（当前） |
|---|---|---|---|
| `sensitive_output`（`std::optional<bool>`） | 本工具的输出**可能**含秘密（凭据 / 令牌 / 私钥 / 个人数据）。三态：未表态 / 显式 true / 显式 false | change `2026-12-10-stream-sensitive-tool-classification`；决策见 [ADR-0072 v1.1 amendment](./adr-0072-amendment-d1-scope.md) §D4 与其选项 H | **暂无生产消费方**（本 change 只提供判定能力）；下游将是流式脱敏闸口与「敏感工具默认方向」 |

⚠️ 三条容易混淆的边界（写在注解真源处，避免下次又有人按 `read_only` 推断安全）：
1. **未表态 ⇒ 按敏感处理**（fail-safe）。唯一的放行通道是显式 `false`。
2. `read_only` **不**蕴含「输出安全」—— `shell/env` 与 `fs/read` 都是只读，而它们最可能读出秘密。
3. 本字段**不**进 `tool.execution.start` 的 `annotations` payload（change 明写不做，见其 design D7）。

---

## 七、被本 ADR 触及的既有契约

### 7.1 签批时同批修订

| 契约 | 位置 | 处置 |
|---|---|---|
| ADR-0058 校验执行点与模式 | `docs/adr/adr-0058-tool-schema-validation.md:44-87`（执行点）、`:89-105`（`ValidationLevel`） | 修订适用范围：执行点以 ADR-0073 D3 为准；协议路径固定 Strict（§二.2.3） |
| ADR-0073 D3 的「未接线」事实 | `docs/adr/adr-0073-tool-json-schema-contract.md:165-201` | 登记：ToolCoordinator **engine 默认不创建**（`src/core/engine.cpp:115-116`）；**demo 已实例化并注入**（`examples/pdk_chat_demo/main.cpp:523-532`）⇒ demo 的 chat 主路径走 pipeline、其他宿主不走；**2026-11-29 事实订正**（原文「生产零实例化」已过期） |
| ADR-0068 附录 A（事件 payload + 失败路径） | `docs/adr/adr-0068-event-emission-contract.md:196-197`（`tool.execution.start/end` payload） | 增补：`error_code` 字段 + 「失败路径也发 end」语义 |
| ADR-0087 决策 3（串行化 OPT-IN） | `docs/adr/adr-0087-cloud-adapter-threading-model.md:49-53` | 无需修订；本 ADR §二.3 与之一致（**默认不串行**） |
| ADR-0074 D7 重试阶梯边界 | `docs/adr/adr-0074-prompt-evidence-gate.md:405-421` | 登记：协议层「一次重试」不叠加该阶梯，且不发 `llm.dsl.schema_validation_failed`（§二.3） |

### 7.2 实施期同步

| 契约 | 位置 | 处置 |
|---|---|---|
| ADR-0068 附录 A 的 `tool.execution.start/end` payload | `docs/adr/adr-0068-event-emission-contract.md:198-199` | **实施 change 同批登记 `tool_call_id`**（§二.7.1 新增字段）——本 ADR 修订**不**代改 ADR-0068，但义务在此登记，避免两份 ADR 漂移 |
| 契约 | 位置 | 处置 |
|---|---|---|
| chat 主路径**在未注入 coordinator 时**绕过 ToolCoordinator（审批/校验/审计缺口） | `src/modules/executor/node_executor.cpp:537-541`；baseline #36 | 登记（另立 change），本 ADR 不承担；**demo 已注入 coordinator ⇒ 不走此缺口**（2026-11-29 事实订正） |
| 工具级 USD 预算无落点 | `include/agenticdsl/contract/itool_registry.h:178` | 登记为缺口，本期不覆盖 |
| 下游提案的旧 AC / Baseline items | `.rddf/improvements/coding-agent-tool-protocol.md:6`、`:32`、`:36`、`:43`、`:45` | 立项前按本文重写（`isError` → `ok`+`error_code`；事件名 → 点分；180ms → 60%/150ms；Baseline items 编号对齐 §6.1） |
| ADR-0090 V1 的 turn 数与 mock 脚本定义 | `docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md` §五 V1 | 与 §二.1 末条的计数映射对齐 |
