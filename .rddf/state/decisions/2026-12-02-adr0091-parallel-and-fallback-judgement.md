# 裁决请求 —— ADR-0091 剩余判据 V5 / V7 / V8 的实施期缺口（builder 提出）

- **日期**：2026-12-02
- **产出角色**：builder（**本文件是裁决请求，不是 ADR**；ADR-0091 属 architect 产出，builder 不单方面改已签批 ADR 的决策内容）
- **触发**：ADR-0091 §五 的 3 条判据（V5 并行执行 / V7 `protocol=free_text` 标注键 / V8 能力表驱动 fallback）**决策已定但实现路径存在未覆盖的契约面**；强行实施会改既有事件契约或改既有测试断言。
- **关联**：`docs/adr/adr-0091-native-tool-calling-protocol.md`（§二.3 并行执行边界 / §二.4 fallback 判定机制 / §五 V5 / V7 / V8）、`docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md`（§五 V7，2026-12-02 已兑现）、`docs/adr/adr-0068-event-emission-contract.md`（附录 A 事件 payload 登记）
- **状态**：待裁决（Q1–Q3）。**裁决前不实施 V5 / V7 / V8**（V5 触及事件契约 + 既有测试断言；V7 的标注键本身未钉死）。

---

## 一、为什么必须先裁决

ADR-0091 §二.3 已经把**并行**与**fallback 的机制**定死（并行用 `std::jthread` + 结果槽位；fallback 的唯一触发源是能力表、运行期不得自动降级）。但三条判据各自留了一个**未覆盖的契约面**，builder 侧无法在不越权的情况下自行拍板：

| 判据 | 决策已定的部分 | 未覆盖的契约面 |
|---|---|---|
| **V5** | 并行方式（jthread + index 槽位）、回填顺序 = 调用顺序 | **`tool.execution.*` 事件在并行下如何配对**（payload 无 call id）+ 既有测试断言事件顺序 |
| **V7** | fallback 路径必须有 `protocol=free_text` 标注；provider 支持但调用失败**不得**降级；F 阶段取值单列 | **标注落在 `ToolResult.meta` 的哪个键** —— ADR 说「必须写死」，但没写死 |
| **V8** | 能力表是 fallback 的唯一触发源；本地路径永久不支持 | **能力表本身当前撒谎**（§二.4 要求「必须先修正」），且 harness 侧完全没有自由文本解析路径 |

---

## 二、证据基线（逐条可复核，2026-12-02 实测）

### V5（并行执行）

| # | 事实 | 证据 |
|---|------|------|
| E1 | 工具执行现在是**串行** | `include/agenticdsl/tools/tool_call_executor.h:146`（`for (const auto& call : calls)`） |
| E2 | 该头自己写明「并行作为后续优化（改这里即可，**接口不变**）」 | `tool_call_executor.h:13-14` |
| E3 | `CoordinatorBackend::current_call_` 是**共享可变成员**，其安全性**显式依赖串行** | `src/common/tools/coordinator_backend.h:50-51`（原文：「执行回路按调用顺序**串行**执行（ADR-0091 §二.3「先串行」）⇒ 同一时刻只有一次调用」）；写入点 `coordinator_backend.cpp:96`/`:98`，读点 `:73-74` |
| E4 | `tool.execution.start` / `end` 的 payload **没有 call id** | 执行回路侧 `tool_call_executor.h:62`（`{"tool", ok, "duration_ms", [error_code], [session_id], [annotations]}`）；Coordinator 侧 `tool_coordinator.cpp:93-97`（`{"tool", "layer", "ok", "duration_ms"}` + `meta{request_id, session_id}`）⇒ 并行后**无法按 id 配对 start/end** |
| E5 | **既有测试断言事件顺序 == 调用顺序** | `tests/test_coordinator_backend.cpp:199-202`（`REQUIRE(ends[0] == "demo/needs_path"); ends[1] == "demo/nope"; ends[2] == "demo/needs_path"`） |
| E6 | 链作用域是 **thread_local** | `include/agenticdsl/tools/tool_chain.h:36`（`inline thread_local std::vector<Frame> g_frames;`）⇒ 每个 jthread 有独立帧；嵌套用量仍正确汇入该帧，但**调用方帧不再收到聚合值**（串行模式下会收到） |
| E7 | 生产调用方只有一处，且是**顶层**（无外层 Scope） | `pdk/chat_session/src/agent_harness.cpp:429` ⇒ E6 的语义差异当前不可观测，但差异真实存在 |
| E8 | 审批门是**用户交互**的 | `include/agenticdsl/contract/tool_approval.h:26`（`std::function<bool(const ToolCall&, const ToolMetadata&)>`）⇒ 并行下两个需审批工具会**并发弹窗** |
| E9 | `InMemoryBus::emit` 是**互斥保护**的（并发安全） | `src/common/contract/inmemory_bus.cpp:60`（`std::lock_guard<std::mutex> lock(mtx_)`） |
| E10 | `ToolRegistry::call_tool` 只做**只读查找**（并发安全，前提是无并发注册） | `src/common/tools/registry.cpp:73-83`（`tools_.find(name)` + 调用 func） |

### V7 / V8（fallback）

| # | 事实 | 证据 |
|---|------|------|
| E11 | `free_text` 在**全仓零命中**（协议标注面不存在） | `grep -rn "free_text" src/ include/ pdk/ tests/` = 0 |
| ~~E12~~ | **⚠️ 2026-12-02 撤回**：本条原写「能力表当前撒谎：cloud 无条件宣告 `ToolUse`」—— **取证后发现不成立** |
  `cloud_adapter.cpp:574-588` 已解析响应里的 `tool_calls`、`:361-372` 已在请求里发送 assistant 的 `tool_calls`（1.2 / V-F1 `2f89345` 落地）⇒ ADR-0091 §二.4 那句「该 adapter 遇到 tool-calling 响应会 `InvalidRequest`」**已过期**；
  且 `llama_adapter_provider.cpp:85-90` 与 `http_adapter.cpp:78-84` 都只宣告 `{Chat, Completion}`（**不宣告** `ToolUse`）⇒ 与 §二.4「llama / 本地永久不支持」一致 ⇒ **能力表按 backend 今天是诚实的** |
| E13 | 残留的真实缺口**比原描述窄得多**：`cloud_adapter.cpp:617` 对**所有 cloud 模型**无条件宣告 `ToolUse`（缺 **per-model** 粒度，如不支持工具的模型会被误宣告） | 属 refinement，**不阻塞 V8**；真正的 V8 阻塞是 E14（**无消费者**）+ E14b（**harness 看不见能力表**） |
| E14b | 🔴 **harness 在物理上拿不到能力表**：`ITurnProvider` 只有**一个**虚函数 `generate`（`include/agenticdsl/contract/illm_turn.h:57-65`），而 `available_models()` 在 `ILLMProvider` 上；harness 依 ADR-0090 §二.4 只能依赖 `contract/*.h` | `illm_turn.h:65` ⇒ V8 需要一个新的「能力如何进 harness」决策，**ADR-0091 未覆盖** |
| E14 | `available_models()` **没有 fallback 消费者** | 非装饰器的调用方只有 `src/common/llm/orchestration_illm_provider.cpp:35`（模型路由）与 `pdk/loop_agent/src/pdk_entry.cpp:67`（路由）⇒ 能力表今天不是任何协议决策的输入 |
| E15 | harness 侧**没有自由文本解析路径** | `pdk/chat_session/src/agent_harness.cpp:422`（只消费 `resp.tool_calls`，拆成 search/exec 两组）；自由文本解析目前只存在于插件内（`pdk/loop_agent/src/pdk_entry.cpp` 的 `parse_react_decision`，**按 ADR §二.4 不作为阶段 F 的落点**） |
| E16 | 「provider 支持但调用失败不得降级」当前**自动成立**（无 fallback 逻辑可降级） | 同 E11/E15 ⇒ V7 的这条约束在补 fallback 时才会被真正检验 |

---

## 三、需要裁决的三个问题

### Q1（V5）并行下 `tool.execution.*` 事件如何配对？

ADR-0091 §二.3 只要求「**回填顺序** = 调用顺序」，对事件顺序未置一词；但既有测试（E5）断言了事件顺序，且 payload 无 call id（E4）⇒ 并行后 start/end 无法可靠配对。

| 选项 | 做法 | 代价 |
|---|---|---|
| **Q1-A** | payload **加 `tool_call_id`**（additive），事件顺序不再承担配对职责 | 触及 ADR-0068 附录 A 的 payload 登记 ⇒ 需 ADR-0068 同步；既有测试的事件顺序断言需改为「按 call id 配对」 |
| **Q1-B** | 并行**只用于执行**，事件由聚合器在 join 后**按调用顺序补发**（start/end 成对） | 「start」语义变成「执行完成后补发」；且**与后端路径冲突**（Coordinator 自己发事件，executor 不能代发 ⇒ 违反 §二.2.4 单点发射） |
| **Q1-C** | 并行**仅在不注入后端时启用**（`backend == nullptr`） | demo 注入 `CoordinatorBackend`（`examples/pdk_chat_demo/main.cpp:667`）⇒ **生产主路径仍是串行**，V5 在 demo 上不可观测 |

**builder 建议**：Q1-A（唯一既保住「回填顺序」语义、又让事件可配对、又不违反单点发射的选项），并同步修订 ADR-0068 附录 A + `tests/test_coordinator_backend.cpp` 的事件断言（从「顺序」改为「按 call id 配对 + 数量」）。

### Q2（V5）并行下 `CoordinatorBackend::current_call_` 与审批交互怎么处理？

- E3：`current_call_` 共享可变 ⇒ 直接并行 = data race + 审批拿到**错误的 ToolCall**。
- E8：审批门是交互式的 ⇒ 并行弹窗不可接受。

| 选项 | 做法 | 代价 |
|---|---|---|
| **Q2-A** | `current_call_` 改 `thread_local`（非静态成员支持）+ 审批调用加互斥（同一时刻只弹一个窗） | `thread_local` 成员每线程一份副本；审批串行化会让「两个都需审批」的工具退化为串行审批（可接受） |
| **Q2-B** | 审批桥改为**不经成员**：把 ToolCall 经 `ToolCallContext` 传到审批回调 | 触及 `ToolCallContext` 契约（`include/agenticdsl/contract/itool_registry.h`）⇒ 影响面更大 |
| **Q2-C** | 并行时**完全跳过**审批（不可接受 —— 破坏 1.4b3 的安全默认） | ❌ 否决 |

**builder 建议**：Q2-A。

### Q3（V7 / V8）`protocol=free_text` 落在 `ToolResult.meta` 的哪个键？能力表何时可信？

- V7 说「必须写死」但未写死（E11：该标注面全仓不存在）。
- V8 说「能力表是唯一触发源」但**能力表现在撒谎**（E12/E13）⇒ 按 ADR §二.4，**先修撒谎**才允许能力表驱动 fallback。

| 选项（Q3） | 做法 | 代价 |
|---|---|---|
| **Q3-A** | 键名 `meta["protocol"]`，取值域 `{"native_tool_call", "free_text"}`；F 阶段的取值单列（如 `meta["protocol_stage"]`）⇒ **两个键不混用**（V7 原文要求） | 需在 ADR-0091 §五 V7 补写死键名（决策条款 ⇒ architect） |
| **Q3-B** | 复用既有键承载（如 `meta["protocol"]` 之外再加 `meta["fallback"]`） | 两处来源 ⇒ 与 V7「不得混用」的意图相悖 |

**builder 建议**：Q3-A（键名写死）。
  > **2026-12-02 修订**：本条原建议「同一批把 `available_models()` 改为按 backend 真实支持判定」—— 取证后发现**该前提不成立**（见 E12 撤回）：能力表按 backend 已诚实。⇒ V8 的真实阻塞换成两条：
  > ① **无消费者**（E14）；② **harness 看不见能力表**（E14b，`ITurnProvider` 单虚函数）。
  > 建议解法：**`HarnessConfig` 增一个装配期布尔**（宿主读 `available_models()` 得出），而不是给 `ITurnProvider` 加纯虚能力查询 —— 后者会重演 §二.6 已否决的「默认 no-op ⇒ 静默空值」坑；且「装配期定一次」比「运行期每轮查」更贴 §二.4「不存在运行期自动降级」的原意。per-model 粒度（E13）另记 refinement，不混进本批。

---

## 四、裁决后的实施顺序（建议）

1. ~~先修能力表撒谎~~ **已作废（E12 撤回）**：能力表按 backend 今天已诚实。改为：
   1a. **让能力表可被 harness 使用**（E14b）：`HarnessConfig::supports_native_tool_calls`，宿主装配期填；
   1b. per-model 粒度（E13）记 refinement，不阻塞。
2. **V8**：harness turn 体按能力表选路（native / free_text）；free_text 路径解析自由文本里的工具调用。
3. **V7**：`meta["protocol"]` 标注 + 「provider 支持但调用失败不得降级」的守卫。
4. **V5**：并行执行（`std::jthread` + index 槽位）+ Q1/Q2 的落地 + 计时判据。

> V5 的计时判据按 ADR §五 V5 原文二选一：「并行组 < 串行组的 60%」**或**「绝对值 < 150ms」。
> 建议用**自校准**写法（跑 1 个 sleep 工具 vs 2 个 sleep 工具，比值 < 1.5）—— 不用改 `execute_tool_calls` 的签名
> （E2 要求「接口不变」），也不受 CI 负载抖动影响（比绝对阈值稳）。

---

## 五、不裁决的后果

- **V5** 保持未勾选 ⇒ ADR-0091 状态停在 🟡 Partial；Phase 3 的「插件阻断工具」验收（roadmap §五 Phase 3 出口）不受影响，但并行能力与 Pi 的差距保持。
- **V7 / V8** 保持未勾选 ⇒ 自由文本 fallback 对**本地推理**（llama / 本地路径永久不支持原生 tool calling）**完全不可用** ⇒ 能力表这条 ADR-0091 §二.4 的核心裁决目前是**死条款**。
- 三条都是**判据层**的未兑现项（ADR-0091 §五），不是覆盖率统计问题 —— coverage 表里它们不单独占 Pi 条目。
