# coding-agent-tool-protocol

**优先级**: 🔴 P0 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §E (32-43)
**阶段**: pi-alignment P1（1.2） | **分类**: agent-runtime | **类型**: feature
**主题**: 原生 tool calling（schema 下发 + tool 角色回填 + 并行 + 校验 + 截断 + 生命周期事件）
**Baseline items**: #32（声明集部分）#34 #35 #37 #39 #43（#32 的活动集在 `coding-agent-tool-discovery-tiering`）

## Status: ✅ SHIPPED（2026-12-15 收口：§五 全部判据已逐条核对兑现、#35/#36 残余已闭合 —— 详见下方；此前状态为 🟡 PARTIAL，其最后一条增量记录：**V8 已落地** —— 装配期能力位（`optional<bool>` + 未填即 run 启动 fail-fast，错误信息点名 `available_models`）+ free_text 解析器**下沉为公共单一实现**（插件与 harness 共用，不是两份拷贝）+ harness 侧 free_text 路径（不下发 `tools`、system 消息列工具名、自由文本还原成调用并真实执行）；change `2026-12-02-tool-protocol-v8-capability` 已归档（`--strict` valid），守卫 `test_agent_harness_capability` 4 例 / 23 断言 ⇒ core 298/298 + examples 39/39。**V7 亦已落地**（执行回路收尾处统一打标 `meta["protocol"]` = native_tool_call / free_text；回路之外键缺席；阶段 F 不适用；「不得降级」= 解析器调用计数可观测；change `2026-12-02-tool-protocol-v7-protocol-label` 已归档，守卫 7 例 / 36 断言 ⇒ core 299/299 + examples 39/39）。**V5 亦已落地**（并行工具执行：轻量 `std::jthread` + index 槽位，回填顺序 == 调用顺序；`tool_call_id` 配对键进两个发射点；§二.7.2 三条款 + 链帧跨线程播种；`parallel=false` 逃生阀；change `2026-12-03-tool-protocol-v5-parallel` 已归档，守卫 6 例 / 53 断言 ⇒ core 300/300 + examples 39/39 + TSan 0 warning）。**本提案 §五 判据（V1/V2/V3/V4a/V4b/V5/V6/V7/V8/V9/V10）已全部兑现** —— **2026-12-15 逐条核对**：5 个未勾的框（V1/V2/V3/V4a/V4b/V6）均已补上**守卫证据**并勾选（V6 按 ADR-0091 §五 已降级为非阻断观察 ⇒ N/A）；**残余的 #35 / #36 亦已闭合**（#35 `tool.execution.update` 2026-12-09 落地；#36 调用前 block/改参 2026-12-03 的 3.2a hook 通路落地）⇒ **本提案无残余，转 ✅ SHIPPED**（判定依据逐条见 §Acceptance Criteria 各条的守卫引用）


> ### metis 结论（2026-12-02，批量 1 轮，见 `coding-agent-extension-surface` 的 metis 段）
>
> | # | finding | 处置 |
> |---|---|---|
> | **P0-4** | 🔴 **同一文件内两版本判据并存**：Status/实施顺序段已按 ADR-0091 §五 更新，但 **AC 段仍是旧版** —— AC-3 写 `isError=true` 与下划线事件名 `tool_execution_end`（ADR §七.2 早已登记「立项前重写」，未执行）；AC-5 写「各 sleep 100ms 总 < 180ms」**绝对阈值**（ADR §五 V5 已明确否决并改自校准比值）；AC-6「真实 LLM 错误率下降」仍是阻断项（ADR V6 已降级为非阻断观察）⇒ **对着 AC 实施会做出与 ADR 不一致的「完成」** | ✅ **AC 段整段重写**：`ok`+`error_code`、事件名点分、自校准比值、补 V7/V8 的可机判 AC、V6 显式降级；并加醒目警示说明为何重写 |
> | 歧义 | V7 的「本地拒绝（hidden / 审批拒绝 / 未注册）」在**两份物理代码**里：执行回路 `local_reject`（`tool_call_executor.h:177`）与 Coordinator 的 `ExecutionEndGuard` 拒绝分支。「收尾处统一打标」是同一位置还是各打一次？⇒ 会卡住或漏标/重标 | ✅ 登记为**立项时必须产出的映射表**（哪条路径 + 哪种拒绝 + 在哪打标），并指出重标会覆盖 `protocol` 值 |
> | 隐藏意图 | step 3 的「harness free_text 路径 ≈1 人日」假设 `parse_react_decision` 可直接复用 —— 实际它在插件的**匿名 namespace** 里，是**搬迁 + 接线**；且过渡期「同一解析器两份」无退出判据（ADR §三只写 F 与 A 不并存） | ✅ 上调为 1.5-2 人日并写明原因与缺失的退出判据 |
> | 隐藏意图 | 「V8 ≈1 人日」建立在「装配入口已存在一半」的未说出口假设上；撤回「修撒谎」前置后，V8 的真实工作量变成改 `HarnessConfig` + `ChatSession` 公开入口 + 装配管线，**比原想象大** | ✅ 在工时表标注该假设待实施验证 |
> | 边界 | 两份顺序建议（3.2a<V5 与 V8→V7→V5）**逻辑不冲突**但**没有任何一处写出合并全序**；且文件冲突不止一处 | ✅ 补合并全序 `3.2a → dtor-race → V8 → V7 → V5` + 三处文件冲突清单（`main.cpp` 装配区 / `tool_call_executor.h` / `coordinator_backend.*`） |
> | 顺序理由 | 公开的「归因」理由弱；**更强的理由是 V5 会改变 V7 打标代码的执行上下文（worker 线程）** —— 只按「归因」理解会让实施者在 V7 上过度设计 | ✅ 已补进顺序段 |
> **2026-11-30 事实订正**：本行原文「ADR-0091 … ❌ Not Implemented」已过期 —— ADR-0091 于 2026-11-30
> 由 ❌ Not Implemented 翻为 **🟡 Partial**（决策未变）。已落地：provider 承载 `messages`/`tools`/`tool_calls`
> （两个 adapter 的请求体与解析）、协议类型下沉 contract、`IToolRegistry::list_metadata()` 通路、声明集唯一入口、
> 工具执行回路（顺序执行 + `role:"tool"` 回填 + 失败也发 end）、1.4 的声明集/暴露度/审批缝。
> **未落地**：无（V5 / V7 / V8 已分别于 2026-12-03 / 2026-12-02 / 2026-12-02 落地）；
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
> **仍缺**：#36（调用前 block/改参）、#35 的 `update`（判定不适用）——
> V5 / V7 / V8 已落地（见 Status）。
> **2026-12-02 裁决请求已提出 → 同日已裁定**（作者选 **Q1-A / Q2-A / Q3-A** + V8 能力位走装配期
> `optional<bool>`）。四组决策已写成**可机判的实施契约**：
> **`docs/adr/adr-0091-native-tool-calling-protocol.md` §二.7.1–2.7.4**，
> 且 §五 的 V5 / V7 / V8 判据已机判化。审稿留痕
> `.rddf/reviews/adr-0091-v5-v7-v8-amendment.md`（oracle 2 轮 + critic 1 轮）。
> ⇒ **不再阻塞实施**。三条实施注意（都是 oracle/critic 抓出来的坑，别重犯）：
> ① **配对键必须是 provider 的 `ToolCall.id`**，禁止拿 `request_id` 冒充（两者不同源）；
> ② **「`thread_local` 修饰非静态数据成员」是非法 C++**（g++-14 实测拒绝），
>    正确形态是 namespace 作用域 `thread_local` + RAII save/restore；
> ③ 审批互斥必须 `std::recursive_mutex` 且**超时从回调被调用时起算**（否则嵌套审批自死锁 / 排队审批被误拒）。
> ⚠️ **本提案此前的前置已作废**：原写「V8 前必须先修 `available_models()` 的撒谎」——
> 2026-12-02 补取证发现该撒谎**不存在**（`cloud_adapter.cpp:574-588` 已解析 `tool_calls`、
> `:361-372` 已发送；llama / http adapter 均不宣告 `ToolUse`）⇒ 能力表按 backend 已诚实。
> 真正的 V8 阻塞是 **harness 拿不到能力表**（`illm_turn.h:57-65` 的 `ITurnProvider` 只有一个虚函数），
> 解法见 ADR-0091 §二.7.4。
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

> ⚠️ **本段此前与 ADR-0091 §五 有两个版本的判据并存**（metis P0-4 命中：同文件 Status/实施顺序段
> 已更新，AC 段没跟上 ⇒ 对着 AC 实施会做出与 ADR 不一致的「完成」）。现已按 ADR-0091 §五 + §七.2
> 的既有登记重写（`isError` → `ok`+`error_code`；事件名 → **点分**；绝对阈值 → **自校准比值**）。

- [x] **（V1）** mock provider 返回 2 个 `tool_calls` → 2 个都执行，**回填消息顺序 == 调用顺序**、
      `tool_call_id` 原样带回。
      > **✅ 达成（守卫证据，2026-12-15 逐条核对补记）**：`tests/test_llm_tool_protocol.cpp:405`
      > `execute_tool_calls: order preserved, failures are results not exceptions`
      > —— 3 个调用全部执行（`outcomes.size()==3`）且顺序保持；
      > 同文件 `:108` / `:171` 断言 `role:"tool"` 回填**原样带回** `tool_call_id`
      > （`call_1` / `call_9`）。
- [x] **（V2）** 非法参数（缺必填 / 类型错）→ 模型收到可读错误（`ok=false` + `error_code=InvalidParams`）；
      重试一次可成功。⚠️「重试一次成功」依赖模型下一轮行为，mock 侧只断言「错误可读且可回」。
      > **✅ 达成（守卫证据，2026-12-15 逐条核对补记）**：`tests/test_llm_tool_protocol.cpp:763`
      > SECTION `invalid JSON is rejected with a readable InvalidParams error (tool not called)`
      > —— `:767` 断言 `error_code == InvalidParams`；`:772` 断言**回给模型的 tool 消息内容里
      > 含 "InvalidParams"**（⇒ 「可读且可回」）；「工具未被调用」由该 case 的前提保证。
- [x] **（V3）** 未知工具 → **`tool.execution.end` 仍发出**，且 `ToolResult{ok=false, error_code=ToolNotRegistered}`，
      **不抛异常**。（原写 `isError=true` 与下划线事件名 —— 均已按 ADR 订正）
      > **✅ 达成（守卫证据，2026-12-15 逐条核对补记）**：两条互补证据 ——
      > ① `tests/test_llm_tool_protocol.cpp:435`：`outcomes[1].result.error_code ==
      >    ErrorCode::ToolNotRegistered`（且落在「failures are results not exceptions」这个 case 里
      >    ⇒ **不抛异常**）；② 同文件 `:455` `execute_tool_calls emits tool.execution events
      >    including failures`：用**未注册名** `t/nope` 调一次 ⇒ `seen.size()==2`
      >    （**start + end 都发**）且 `seen[1].second["ok"] == false`。
- [x] **（V4a/V4b，已 ship）** 大输出（>50KB 或 >2000 行，先到者）→ 截断 + 落盘路径存在 + 落盘内容完整。
      > **✅ 达成（守卫证据，2026-12-15 逐条核对补记）**：`tests/test_tool_output_truncation.cpp`
      > —— bytes 超限截断+落盘（`:71`）· lines 超限即使 bytes 很小也截断（`:97`，= V4b 的 2000 行口径）·
      > 单行硬切（`:112`）· 落盘文件名净化（`:126`）· PathPolicy 拒绝时跳过落盘并报原因（`:144`）·
      > `execute_tool_calls` 截断 tool 消息但**保留全量数据**（`:164`）。
- [x] ~~真实 LLM「不再调用不存在的工具（错误率下降）」~~ → **降级为非阻断人工观察**
      （ADR-0091 §五 V6 已降级：无 key / 无余额时不可执行，且自由文本基线 ≈100% 无区分度）。
      > **✅ N/A（2026-12-15 核对确认）**：该条按 ADR-0091 §五 V6 **已被降级为非阻断人工观察**
      > ⇒ 不存在可机判的判据，故按「N/A」收口（不是「没做」）。
- [x] **（V5）** 并行两工具：mock 下 **2 个各 sleep 200ms** 在同一响应返回 ⇒ 批次总耗时
      **< 1.5× 单个 sleep**（**自校准比值**；原「总 < 180ms」绝对阈值已被 ADR §五 V5 明确否决 ——
      单跑 <5ms 的断言在 ctest 并行 + CPU 竞争下会漂到 100-300ms，AGENTS.md 模式 #7）；
      每个 `tool_call_id` 恰好 1 条 start + 1 条 end（**按 id 配对，不断言跨调用发射顺序**）；
      `build-tsan` 树 0 warning。
      > **✅ 达成（2026-12-03）**：并行形态 = 轻量 `std::jthread` + **index 槽位**（原子游标认领；
      > 每调用写自己的槽位 ⇒ **回填顺序 == 调用顺序**）；`tool_call_id` 配对键进两个发射点的 payload；
      > §二.7.2 三条款落地（namespace `thread_local` + RAII save/restore / `recursive_mutex` 审批互斥 +
      > 超时不含等锁 / 嵌套守卫**跨代际播种**）+ 链帧播种；末尾带默认值的 `parallel=false` 可退回串行。
      > 守卫 `tests/test_tool_parallel_execution.cpp`（6 例 / 53 断言，含消融对照）；
      > `tests/test_coordinator_backend.cpp` 的跨调用顺序断言改为按 call id 配对 + 计数（未整段删除）；
      > 门禁 core **300/300** + examples **39/39**；TSan 定向 10 个二进制 **0 warning**；
      > change `2026-12-03-tool-protocol-v5-parallel`（已归档，`--strict` valid）。
- [x] **（V7）** native 路径所有经执行回路的 `ToolResult`（**含失败与本地拒绝**）
      `meta["protocol"]=="native_tool_call"`；fallback `=="free_text"`；
      F 阶段 `meta["protocol_stage"]=="stage_f"` 且**不含** `protocol` 键。
      > **✅ 达成（2026-12-02）**：守卫 `tests/test_pdk_chat_session_protocol_labeling.cpp`
      > （7 例 / 36 断言）；打标点 = 执行回路收尾处**唯一一次**（成功 / 失败 / 本地拒绝全覆盖）；
      > 回路之外**键缺席**；**阶段 F 不适用**（阶段 A 已落地 ⇒ F 从未实现 ⇒ `protocol_stage` 全仓零命中）；
      > 「不得降级」= 自由文本解析器调用计数（capability=true + `InvalidRequest` ⇒ 计数不变）。
      > change `2026-12-02-tool-protocol-v7-protocol-label`（已归档，`--strict` valid）。
- [x] **（V8）** capable stub ⇒ `TurnRequest.tools` 非空；incapable stub ⇒ tools 为空且走 free_text
      **并成功调用一次工具**；能力位未填（`nullopt`）⇒ **run 启动即 fail-fast** 且错误信息含 `available_models`。
      > **✅ 达成（2026-12-02）**：守卫 `examples/pdk_chat_demo/tests/test_agent_harness_capability.cpp`
      > （4 例 / 23 断言：V8-1 capable 非空 / V8-2 incapable 空 + 工具真实执行一次 + 结果回填 +
      > system 列出工具名 / V8-3 未填 fail-fast + provider 未被调用 + `error_code=CapabilityUnknown` /
      > V8-4 能力表三口径）；实施 change `2026-12-02-tool-protocol-v8-capability`（已归档，`--strict` valid）；
      > 设计见 `openspec/changes/archive/2026-12-02-tool-protocol-v8-capability/design.md`（D1–D6）。
- [ ] ~~真实 LLM「不再调用不存在的工具（错误率下降）」~~ → **降级为非阻断人工观察**
      （ADR-0091 §五 V6 已降级：无 key / 无余额时不可执行，且自由文本基线 ≈100% 无区分度）。

## 实施顺序与工时（2026-12-02，裁定后）

> 顺序不是随意排的：**V8 决定走哪条协议 → V7 给这条协议打标 → V5 才改执行并发度**。
> 先做 V5 会让「哪条路径产生的结果」无法归因（缺 protocol 标注），V7 的判据也就无从断言。
> ⚠️ metis 补的更强理由：V5 会**改变 V7 打标代码的执行上下文**（worker 线程）——
> 若按「只为归因」理解，实施者会在 V7 上过度设计。
>
> **全局位置**（合并全序见 roadmap §七）：
> **3.2a hook 接通 → chat-session-impl-dtor-race → V8 → V7 → V5**。
> **文件冲突**：V8 的装配入口与 3.2a 的宿主注入同改 `main.cpp:679/:705` 装配区；
> V7 打标与 V5 并行同改 `include/agenticdsl/tools/tool_call_executor.h`；
> V5 的 `current_call_` 改造与 3.2a 的 hook 透传同改 `coordinator_backend.*`。

**两条实施前必须定的细节（metis 命中，ADR 未覆盖）**：
1. **V7「本地拒绝」是两份物理代码**：执行回路的 `local_reject`（`tool_call_executor.h:177`）
   与 Coordinator 侧 `ExecutionEndGuard` 的拒绝分支（`tool_coordinator.cpp`）。
   「收尾处统一打标」到底是**同一位置**还是**各打一次**？⇒ 立项时需一张
   「哪条路径 + 哪种拒绝 + 在哪打标」的映射表，否则漏标或重标（重标会让 `protocol` 值被覆盖）。
2. **step 3 的 harness free_text 路径 ≈1 人日偏乐观**：`parse_react_decision` 现在在插件的
   **匿名 namespace** 里（`pdk/loop_agent/src/pdk_entry.cpp`），搬到 harness 是**搬迁 + 接线**，
   且过渡期「同一解析器存在两份」需要退出判据 —— ADR-0091 §三只写了 F 与 A 不并存，
   **没写 harness 版与 plugin 版不并存**。建议按 1.5-2 人日排。

| 步 | 内容 | 关键落点 | 估时 |
|----|------|----------|------|
| **1** | **V8**：能力位进 harness —— `HarnessConfig` 增 `std::optional<bool> supports_native_tool_calls`；`ChatSession` 增装配入口；宿主在持有 `ILLMProvider` 处读 `available_models()` 填；`nullopt` ⇒ run 启动 fail-fast | `pdk/chat_session/src/agent_harness.{h,cpp}`、`include/agenticdsl/pdk/chat_session.h`、`chat_session.cpp`（`chat_session.cpp:376-379` 的派生点）、`examples/pdk_chat_demo/main.cpp`（装配点） | ≈1 人日 |
| **2** | **V7**：`meta["protocol"]` 统一在执行回路**收尾处**打标（成功 / 失败 / 本地拒绝全覆盖）；F 阶段用 `meta["protocol_stage"]="stage_f"` 且与 `protocol` 互斥；「provider 支持但调用失败不得降级」用 spy 断言 free_text 解析器未被调用 | `include/agenticdsl/tools/tool_call_executor.h`、harness 的 free_text 路径 | ≈1.5 人日 |
| **3** | **harness free_text 路径**（V8 的正向可用性 + V7 的标注对象）：能力位 false 时走文本解析并**成功调用一次工具**；落点 = harness turn 体（ADR-0091 §二.4 明确不放 plugin 内） | `agent_harness.cpp` | ≈1 人日 |
| **4** | **V5**：并行执行 —— jthread + index 槽位；`tool_call_id` 进 payload（+ `ToolCallContext` additive 字段）；`current_call_` → **namespace 作用域 `thread_local` + RAII save/restore**（⚠️ 不是「thread_local 非静态成员」，那是非法 C++，g++-14 实测拒绝）；`recursive_mutex` 审批互斥；超时从回调被调用时起算；tls 跨代际播种；**含 hook 的并行批次须一并 TSan**（hook 并发契约目前无 ADR 归属，见 extension-surface） | `tool_call_executor.h`、`coordinator_backend.{h,cpp}`、`execution_policy.h` 的 `ToolCallContext` | ≈2 人日 |
| **5** | 受影响断言改造：`tests/test_coordinator_backend.cpp:199-202`（跨调用顺序 → 按 call id 配对 + 计数）；核对 `test_tool_exposure_tiering.cpp:109/:206`；**新增** V5 计时用例（自校准比值）+ V7/V8 用例；`build-tsan` 复跑 | `tests/` | ≈0.5 人日 |

**合计 ≈6 人日**（原 1.2 剩余项估 3 天 —— 上调原因：V5 的并发安全封口（递归锁 / tls 播种 / 超时口径）
与 V8 的装配管线都是裁定时才暴露出来的、原本没算的工作）。

**同批义务**（ADR-0091 §七.2 已登记）：`tool_call_id` 进 payload 时，
**必须同批**在 `docs/adr/adr-0068-event-emission-contract.md` 附录 A 登记该字段。

**不在本提案**：per-model 能力粒度（`cloud_adapter.cpp:617` 对所有 cloud 模型无条件宣告 `ToolUse`）
—— ADR-0091 §二.7.4 记为 refinement，另议。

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
