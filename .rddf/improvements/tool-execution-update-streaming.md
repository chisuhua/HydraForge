# tool-execution-update-streaming

**优先级**: 🟠 P1 | **来源**: Pi 对齐剩余任务 E（`.rddf/handoffs/2026-12-08-pi-alignment-remaining-tasks.md` §E）+ ADR-0072 D1 治理漂移订正（2026-12-09 实测）
**阶段**: pi-alignment Phase 4 后（E 组） | **分类**: agent-runtime / event-contract | **类型**: feature
**主题**: 让工具执行产出**实时增量**——把 ADR-0072 D1 已 ship 但**生产从未接线**的流式通道真正接上，并让 Pi #35 的 `tool.execution.update` 有真实生产者
**Baseline items**: #35（工具生命周期 start/update/end）、#53（完整生命周期事件面）

## Status: ✅ SHIPPED（2026-12-09，change `2026-12-09-tool-execution-update-streaming` 归档）

**实施结果（与提案的偏差必须在同一行可见）**：
- 通道路线走 **R1**（`ToolCallContext::stream_chunk` + `IToolRegistry` 两个带默认实现的入口），
  **不是**提案倾向的 R2（线程局部 sink + 新头）：实测 TLS 不跨 `.so` 统一、host 设 sink 插件读到空
  （`/tmp/opencode/tlsprobe`：`got=[]`）⇒ R2 对独立编译的 `shell_tools` 恒失效。
  ⇒ 无新 contract 头，`PDK_CONTRACT_DEPS` **仍 17**（提案 AC-10 的 R1 分支条件满足）。
- `shell/exec` 逐块推送（UTF-8 尾字节暂存）；`tool.execution.update` 由 ToolCoordinator / 执行回路
  **同源单点发射**（payload `tool`/`chunk`/`seq` + 有则 `tool_call_id`），登记进 ADR-0068 附录 A v2.2，
  **不进** session jsonl 投影。
- `DSLEngine::set_stream_sink()`（默认关闭）接线到 `NodeExecutor`；`stream: true` 工具节点优先真流式，
  无增量时回退 V1 切片回放。
- 守卫：`tests/test_tool_stream_update` **7 cases / 47 assertions**；AC-4/AC-5 突变体探针各变红一次并还原。
- ⚠️ ADR-0072 D1 的 4 项 ❌（`ToolResult.stream_handle` / `tool.execution.stream.chunk` / post-hook /
  复用 `generate_stream`）**仍未实现** ⇒ D1 仍 `🟡 Partial`。


## Why

### 层 1：现状（全部实测，2026-12-09）

**ADR-0072 D1 的 ✅ 是虚的。** D1 在 ADR 头部「翻牌时点状态分类」表里标 `✅ 阶段 A + 阶段 B ship`，但实测：

| 事实 | 证据 |
|---|---|
| `set_stream_sink` **生产侧零调用** | `grep -rn "set_stream_sink" src/ include/ pdk/ examples/` → 空（仅 `tests/` 命中） |
| 两个 stream handle **生产零实例化** | 实例化点（构造对象）grep：`grep -rnE "(BufferedStreamHandle\|CallbackStreamHandle)[[:space:]]+[a-zA-Z_]\w*[[:space:]]*[;({]\|make_unique<(BufferedStreamHandle\|CallbackStreamHandle)>" --include=*.cpp --include=*.h src/ include/ pdk/ examples/` → **空**。⚠️ 注意：不用 `grep ... \| grep -v stream_handle.h` 那种写法 —— 它滤不掉 **`.cpp`**（`stream_handle.cpp` 里有 19 行定义），会得出「空」的**假证据**（oracle 2026-12-09 指出）。两个 handle 的符号只出现在：定义处（`stream_handle.{h,cpp}`）、`src/common/runtime/CMakeLists.txt:3` 的注释、`i_stream_handle.h:45` 的注释 |
| 引擎层**零** stream 概念 | `grep -n "stream\|Stream" src/core/engine.h` → 空 |
| ⇒ 真实运行里 DSL 写 `stream: true` | 命中 `node_executor.cpp:135` `LOG_WARN("stream:true ignored: no sink registered for node: ...")`，然后**照常同步执行** |

**但 D1 不是「没做」** —— 下列**已 ship**（⇒ D1 的正确状态是 `🟡 Partial` 而非 ❌）：
`IStreamHandle` L1 契约（5 虚函数，contract 层）+ `BufferedStreamHandle` / `CallbackStreamHandle`
两个参考实现 + `NodeExecutor::set_stream_sink()` 注入点 + 2 类节点（tool_call / dsl_call）
的 V1 切片回放 + `utf8_chunks` UTF-8 安全切片（⚠️ 但它返回 `std::vector<std::string>`，**全量物化**
⇒ 更硬地证明「非实时」）；
`tests/test_stream_runtime.cpp` **实测 2026-12-09：19 cases / 75 assertions 全绿**
（原文档记的「15 PASS / 4 已知限制」是 2026-09-04 的过时快照）。

**ADR-0072 D1 的 as-built 与决策文本本身也差 4 项 ❌**（逐项核对见该 ADR §附录 A）：
`ToolResult.stream_handle`（拉）未实现（实际是 `set_stream_sink()` 注入点，**推**，方向相反）、
`tool.execution.stream.chunk` 事件未实现（全仓 0 命中）、
ToolCoordinator post-hook 收 stream 事件未实现、
「流式协议复用 `ILLMProvider::generate_stream()`」完全没复用（`generate_stream` 只出现在 `execute_yield`）
—— 这一条才是「为什么不可能实时」的根因。
另有 4 项 ⚠️ 载体或机制不同：`ToolCall` 字段载体（ADR 引用的 `include/agenticdsl/types/tool_call.h` 根本不存在）、
`stream_handle` 路径与命名、`stream_chunk_size`（default 1024 → 实际固定 `kStreamChunkSize = 64`）、
3 处分流少 `shell.exec` 一类（`shell.exec` NodeType 不存在）+ 背压机制（进程内有界队列 vs ADR 的 event-driven）。

**⚠️ 勿与 YIELD 节点混淆**：「`stream: true` 未接线」**仅指这条路径**。
引擎的 **token 级流式是真实在产的** —— `YIELD` 节点（`YieldMode::NEXT` / `CONTINUE`）
在 `node_executor.cpp:715-750` 直接调 `llm_provider_->generate_stream(req, token)`。
⇒ **YIELD（LLM 的 token 流）与 D1 的 `stream: true`（调用类节点的输出流）是两个不同原语**；
本提案做的是后者。

**Pi #35 `tool.execution.update` 今天零生产者。** `start` / `end` 有（`ToolCoordinator` 单点发射 + `ExecutionEndGuard` 保证每条必有 end），`update` 连 ADR-0068 附录 A 都没登记；`IToolRegistry::call_tool` 返回完整 json（`itool_registry.h:92`），工具 handler 签名 `ToolFunc = json(const map<string,string>&)`（`itool_registry.h:70`）**无 emit 通道**；全仓工具域 `progress` / `partial` 概念 = **0 命中**。

**四条实测结论（决定了本提案的真实价值边界）**：

1. **生产者物理存在、只缺出口** —— `pdk/shell_tools/src/pdk_entry.cpp:126-168` 已是 `poll()` + `read()` 逐块循环，块在手上却只 `output.append(...)`。
2. **「输出丢失」不成立** —— `pdk_entry.cpp:182-188` 超时/被杀时**照样返回已捕获的 `output`**（带 `timed_out` / `signaled`）⇒ **不需要 update 来防丢失**。
3. **「是否在运行」不成立** —— `tool.execution.start` 已在 TUI 渲染工具名（`examples/pdk_chat_demo/event_handler.cpp:76-77`）⇒ **不需要 update 来表示运行中**。
4. **静默窗口有界** —— `pdk_entry.cpp:70` `timeout_ms` 默认 **30000** ⇒ 最坏静默 30s。

⇒ **结论：#35 的正当性不来自 checklist，而来自 shell 的实时输出 UX。** 反过来说，本提案**不修**「输出丢失」与「运行中可见」（两者已成立）。

### 层 2：为什么值得做（两条独立的理由）

- **理由 A（能力）**：`shell/exec` 这类长命令今天在 TUI 上静默最多 30 秒；Pi 用 `tool_execution_update` 承载**流式部分输出**（`docs/research/2026-12-04-pi-capability-resweep.md:190` 逐字），本仓的对应能力缺失。
- **理由 B（治理）**：ADR-0072 D1 的 ✅ 与实际不符，是 **Pattern #10（文档/实现漂移）** 的实例。不修 ⇒ 任何人按 ADR 状态做决策都会被误导（本次已实测踩到：`tools/adr_relationships.py` 因正则不容忍 `**`，把 ADR-0072 索引成 `🔍 Proposed`，实际是 `🟡 Partial`）。

### 层 3：Pi 的做法（参照，不照抄）

Pi 的工具执行序列（`docs/research/pi-agent-vs-pdk-chat-demo-analyze.md:193`）：

```
tool_execution_start → tool_call(可 block) → tool_execution_update → tool_result(可修改) → tool_execution_end
```

本提案取其中**本仓能承载的部分**：`start` / `update` / `end` 三段 + `update` 承载部分输出。`tool_call`（可 block）与 `tool_result`（可修改）**不在本提案范围**（本仓的 block 能力在 `IToolHookRegistry` 的 pre-hook、modify 在 post-hook，已存在但不是本议题）。

### 层 4：**本提案是 spec 自己承诺的 V2**（不是新需求）

`docs/specs/dsl.md` REQ-W4-001-B 逐字写着：

> **V1 语义**：节点仍走同步执行路径，流式触发指完成后切片回放（post-hoc pseudo-streaming）。
> **真流式（incremental）依赖 IToolRegistry streaming API，V2 阶段交付**

⇒ 本提案的**工作项 2 就是这条 spec 承诺的 V2**（把「完成后切片回放」升级为真流式），
**工作项 1 是把已 ship 的 V1 在生产里接上**。⇒ 本提案不是新造需求，而是**兑现既有 spec + ADR 承诺**。

⚠️ 但**兑现 V2 需要动 `IToolRegistry` 的调用面**（sink 到达 handler）⇒ 这是唯一的真 ABI 问题（见「What Changes」工作项 2 的 R1 / R2 两条路线）。

## What Changes

### 工作项 1 — ADR-0072 D1 生产接线（**先做**，兑现已 ship 的承诺）

1. `DSLEngine` 增加一个**可选**的流式出口（默认关闭 ⇒ 零行为变化）：创建 `CallbackStreamHandle`（已有实现，`src/common/runtime/stream_handle.h`）→ `NodeExecutor::set_stream_sink(&handle)`。
2. `CallbackStreamHandle` 的 `on_chunk` 回调接到事件面（见工作项 3 的主题）。
3. **默认值必须保持关闭**：不开启 ⇒ 现有 DSL 行为逐字节不变（`drop_ratio = 0%`）。

> ⚠️ 这一项**不引入真流式**（生产者是「完成后切片回放」）。它的价值是：兑现 ADR 承诺 + 让 `on_chunk` 渲染回路第一次在生产里跑起来 + 为工作项 2 提供落点。

### 工作项 2 — 工具执行中产出增量（真流式）

`shell/exec` 的 read 循环里，每读到一块就推给 sink ⇒ 用户在 30s 内看到滚动。

**唯一的真 ABI 问题：sink 如何到达 tool handler。** 两条路线，实施前需择一：

| 路线 | 做法 | 对**已发布**接口的影响 |
|---|---|---|
| **R1 显式** | `ToolCallContext` 加 additive 字段（它在 dispatch 时已被构造）+ 新 handler 类型 `ToolFuncStreaming = json(args, ToolCallContext&)` + `register_tool_function_streaming`（**必须带默认实现** ⇒ 非破坏） | `itool_registry.h` **在** `PDK_CONTRACT_DEPS` 17 头里 ⇒ 需同步独立仓，但加默认实现 ⇒ **非破坏性** |
| **R2 隐式** | 线程局部的 scoped sink（coordinator 调用前后 RAII 设置「当前 sink」）；工具从**新头**取 | `i_stream_handle.h` **不在** 17 头里 ⇒ 新增是**纯新增** ⇒ **零已发布头改动、零 PDK ABI 破坏** |

> 决策倾向 **R2**：本仓已发布的 contract 头是外部插件的 ABI 边界（ADR-0021 §3.5），能不碰就不碰；代价是「工具作者知道去哪儿拿 sink」这一层隐式性。
> ⚠️ R2 的并发安全前提：sink 必须是**每线程一份**（工具若自起线程则不跟随）——须在头文件里写死这条边界。

### 工作项 3 — `tool.execution.update` 事件

1. **ADR-0068 附录 A 新增 1 行**（该 topic 今天不存在）：发射方 = 与 start/end 同源的执行侧；载荷 = `tool` / `tool_call_id`（**复用 ADR-0091 §二.7.1 已有的配对键**，不新造）/ `chunk` / `seq`。
2. **投影决策**：`tool.execution.update` **不进** `SessionWriter::whitelisted_topics()`（`src/core/session_writer.cpp:33-49` 当前 13 个 topic）⇒ 避免 jsonl 膨胀。**这个「不进」的决定必须写进 ADR-0068 附录 A 那一行**，不留隐式。
3. **TUI 消费**：`examples/pdk_chat_demo/event_handler.cpp` 订阅并渲染增量。

### 工作项 4 — 负向对照与门禁

见下方 Acceptance。

### 明确不做（范围边界）

- ❌ 不改 ADR-0072 的 **D1 决策本身**（决策仍是「所有调用类节点支持流式输出」）。
- ❌ 不改 `ToolCoordinator` 的**单点发射**架构（start/end 的唯一发射点保持唯一；update 挂在同源位置）。
- ❌ 不做 MCP `notifications/progress` 接入 —— 实测 `mcp_client.h:75` 的读循环**按 id 匹配并跳过 notification** ⇒ MCP 侧要 progress 得先扩客户端，属独立议题。
- ❌ 不做 `tool_call`（可 block）/ `tool_result`（可修改）的 Pi 对齐（已有 pre-hook / post-hook，不属本议题）。
- ❌ 不动其余 ~75 个工具注册点（只改 `shell/exec`）。
- ❌ 不改 `tools/doc_metrics.py` 的同类状态解析缺陷（独立跟进，见「关联」）。

## Acceptance

- [ ] **AC-1（接线生效）**：DSL 节点写 `stream: true` 时，生产运行**不再**出现 `LOG_WARN("stream:true ignored: no sink registered")`；sink 收到 ≥1 个 chunk。
- [ ] **AC-2（默认不变）**：不开启流式出口时，既有 DSL 行为**逐字节不变**；`drop_ratio = 0%`（既有 ctest 全绿 + 用例数不变）。
- [ ] **AC-3（真流式判别力）**：`shell/exec` 跑一个**产出多段输出**的命令（如 `sh -c 'for i in 1 2 3; do echo chunk$i; sleep 0.2; done'`）⇒ 断言 **首个 chunk 在命令结束前到达**（⇒ 与「完成后切片回放」可区分）。
- [ ] **AC-4（负向对照 A）**：把 `shell/exec` 的 read 循环改回「跑完再一次性 push」⇒ **AC-3 MUST 变红**（否则 AC-3 无判别力）。
- [ ] **AC-5（负向对照 B）**：把 sink 的 `on_chunk` 接线断开 ⇒ **AC-1 MUST 变红**。
- [ ] **AC-6（事件契约）**：`tool.execution.update` 在 ADR-0068 附录 A 有 1 行登记，含**投影决策**（不进 session jsonl）；实际发射的 payload 含 `tool` / `tool_call_id` / `chunk` / `seq`。
- [ ] **AC-7（配对）**：并行 2 个工具调用时，update 的 `tool_call_id` 与各自 start/end 的**同一值** ⇒ 可配对（ADR-0091 §二.7.1 口径）。
- [ ] **AC-8（不越界）**：update **不在** `SessionWriter::whitelisted_topics()` 里 ⇒ 会话 jsonl 不因 update 增长（断言：跑带 update 的会话 ⇒ jsonl 行数与不带 update 相同）。
- [ ] **AC-9（边界）**：命令超时（`timeout_ms` 很小）⇒ update 停止推送、`tool.execution.end` 仍发（**每条必有 end** 不被破坏）、已捕获的部分输出仍出现在最终 result 里（不得因引入 update 而回归「输出丢失」）。
- [ ] **AC-10（非破坏）**：若走 R1 ⇒ `itool_registry.h` 的新增虚函数**带默认实现** ⇒ 既有 `ToolRegistry` / `SecureToolRegistry` / 全部测试 mock **零改动**仍编译；`PDK_CONTRACT_DEPS` 头数变化必须显式声明（新增头 ⇒ 17 → 18，且独立仓同步 + 重建通过）。
- [ ] **AC-11（门禁）**：根 scope `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter` **零回归**（基线 340）；examples 子 scope 零回归（基线 51）；`tools/adr_lint.py` ✓；`tools/docs_drift_audit.py` = 0 DRIFT 0 WARNING；`tools/gen-improvement-index.py --check` ✓；`openspec validate --strict` ✓。
- [ ] **AC-12（ADR 订正）**：ADR-0072 的 D1 行 + as-built 块落地后，D1 状态与实测一致（生产接线前 = `🟡 Partial`，接线完成后可再评估）；ADR-0072 **整体 Status 保持 `🟡 Partial`**。

## Capabilities

| Baseline | 变化 | 说明 |
|---|---|---|
| **#35** `tool.execution.update` | 🟡 → ✅ | 从「无生产者」到「有真实生产者 + 承载部分输出」；**前置**：工作项 1–3 全落地 |
| **#53** 完整生命周期事件面 | 🟡 → 🟡（微增） | 工具生命周期补齐第三态；本仓仍缺 session/model/tool_call 门控（不在本提案） |
| ADR-0072 **D1** | ✅(虚) → 🟡 Partial（真实）→ 视 AC-1..AC-11 结果再评估 | D1 的 ✅ 本身是治理漂移；本提案让它名副其实 |
| （新增）工具增量输出通道 | 无 → 有 | `IStreamHandle` 从「参考实现」变成「生产在用」；`CallbackStreamHandle` 的 `on_chunk`（注释原写「用于 UI 实时渲染」）首次在生产里被使用 |
| （不变）输出不丢 | ✅ → ✅ | `shell/exec` 超时仍返回已捕获 `output`（AC-9 守护，不得回归） |
| （不变）运行中可见 | ✅ → ✅ | `tool.execution.start` 已在 TUI 渲染（不依赖本提案） |

## Impact

- **受益面（真实）**：今天 = **1 个工具**（`shell/exec`）+ 未来任何「长任务」工具（接上 sink 即得增量）。
- **公开接口影响**：R2 路线 ⇒ **零已发布 contract 头改动**；R1 路线 ⇒ `itool_registry.h` 加**带默认实现**的虚函数（非破坏）但需 PDK 同步 + 独立仓重建。
- **行为影响**：默认关闭 ⇒ 零。开启时 ⇒ 事件面多一个 topic（不进 session jsonl ⇒ 存储零增长）。
- **风险**：
  - R2 隐式通道的**并发边界**（工具自起线程则 sink 不跟随）必须写进头文件，否则会被误用。
  - TUI 渲染增量与 LLM 流式输出**争用终端**（`\r` 覆盖 / 换行策略）——需在实现期定策略。
  - 并行工具的 update 会交错 ⇒ 依赖 `tool_call_id` 配对（已有键，见 AC-7）。
- **成本**：**2–3 天**（工作项 1 约 0.5 天 / 工作项 2 约 1 天 / 工作项 3 约 0.5 天 / 工作项 4 约 0.5 天）。相比最初估计的 3–4 天减少约 1.5 天，因为通道抽象、传输实现、UTF-8 安全切片（`utf8_chunks`）**全部已存在**。
- **与 Pi 的差距（诚实）**：Pi 的 `tool_call`（可 block）与 `tool_result`（可修改）不在本提案；MCP `notifications/progress` 不在本提案。

## 关联

- **ADR-0072**（`docs/adr/adr-0072-dsl-node-extensions.md`）—— D1 决策 + as-built 订正；本提案承接 D1 的**接线与实时化**。
- **ADR-0068**（事件发射契约）—— 附录 A 需新增 `tool.execution.update` 一行（含投影决策）。
- **ADR-0091 §二.7.1** —— `tool_call_id` 配对键（本提案直接复用，不新造）。
- **ADR-0021 §3.5** —— PDK 头文件依赖限制（R2 路线「不碰已发布头」的依据）。
- **ADR-0021 / `scripts/sync-pdk.sh`** —— `PDK_CONTRACT_DEPS` 17 头清单（若 R1 路线 + 新增 `i_stream_handle.h` ⇒ 17 → 18）。
- **`docs/specs/dsl.md` §5.5.3 + REQ-W4-001** —— `stream: true` 的现状口径（与本提案同批订正）。
- **Pi 侧参照**：`docs/research/2026-11-27-pi-capability-baseline.md` §#35、`docs/research/2026-12-04-pi-capability-resweep.md` §4、`docs/research/pi-agent-vs-pdk-chat-demo-analyze.md` §三。
- **本提案同批已落地的漂移订正（2026-12-09）**：
  - `docs/adr/adr-0072-dsl-node-extensions.md` —— D1 状态行 `✅` → `🟡 Partial（契约+实现 ship，生产未接线）` + §D1 **as-built 逐项对照块**（8 行）+ 治理漂移段 + **YIELD 区分段**（避免「ADR 说没流式，可 YIELD 明明有」的无谓回环）。
  - `tools/adr_relationships.py` + `tools/adr_lint.py` —— 状态正则**逐分支**加 `\**`（容忍「emoji 与状态词之间」的 `**`；原式只容忍 emoji 前 / 词后）。⚠️ **不能用「emoji 组 × 状态词组」的合并式** —— 会造出 `📋 Partial` 这类**白名单外**标签（实测会命中 adr-0073 / adr-0082），甚至 `✅ Proposed` / `🔍 Approved` 这种无意义组合。
    **判别力实测**：穷举 6 emoji × 7 状态词 × 5 种分隔 × 3 种加粗/尾缀 = **1260 组合** ⇒ 逐分支版**交叉误配 0**，且 `📋 Partial` / `📋 **Partial**` / `**📋 Partial (…)**` 一律**不匹配**；反向对照（我第一版的合并式）对这三者**全部误配**。
    修复后全仓 111 个 ADR 的索引状态列**恰 3 行变化**：`adr-0072`（🔍 Proposed → 🟡 Partial）、`adr-0086` 与 `adr-0088`（🔍 Proposed → ✅ Approved）；索引计数随之 Approved 79→81、Partial 14→15、Proposed 12→9。
  - `docs/specs/dsl.md` §5.5.4 —— 加「现状澄清」块 + 「执行器行为」4 条标 as-designed 并补 as-built 对照表（`generate_stream` 仅 YIELD 在用 / 整段赋值非逐 token / `streamed_tokens` 0 命中）。
  - `docs/active-status.md` —— W4 阶段 B ship 记录后**追加**复核注记（不改历史断言；含「19 cases / 75 assertions 实测全绿」订正原「15 PASS / 4 已知限制」的过时快照）。
- **独立跟进（不在本提案）**：
  - `tools/doc_metrics.py` 的状态解析同缺陷（全文 `search` 会命中 prose）⇒ 影响 `docs/active-status.md` 的 ADR 计数口径。
  - `tools/adr_relationships.py` 的**日期列**口径缺陷：`DATE_IN_STATUS` 要求日期后紧跟 `)`，而 ADR-0072 的状态行是 `(2026-09-02 — 翻牌依据：…)` ⇒ 取不到 ⇒ 落到「首个含状态关键词且带括号日期的行」。实测放宽该正则会改动 **58 行** ⇒ 属独立口径变更。
  - `tools/adr_relationships.py` 缺 `📋\s*Audit` 分支（`adr_lint.py` 有）⇒ 36 个 `*-impl-scope.md` 审计文档的索引状态取到**父 ADR** 的状态（31 个）或 `Unknown`（1 个）；而 `STATUS-GLOSSARY.md` 又只列了 11 个 `📋 Audit` ⇒ 两处口径需重新裁决（实测加该分支会改 **37 行**）。
  - 上条两项的**过渡态声明**：本 patch 修好后，`docs/adr-management/relationships.md` 与 `docs/active-status.md` 的 ADR 计数口径**仍不一致**（后者由未修的 `doc_metrics.py` 产出）⇒ 已在 commit message 显式声明，避免下一个人把它当成本次引入的 bug。
