# ADR-0072 v1.1 amendment：D1 scope 收敛（`ToolResult` 不承载活跃流 + 覆盖矩阵 + 流式脱敏现状）

## 状态

**✅ Approved**（2026-12-10 作者批准）

> **签批依据**：
> 1. **oracle 两轮** REJECT（4 + 5 个 BLOCKER）—— 已逐条闭合；
> 2. **critic 两轮** REJECT（3 + 2 个 BLOCKER + 10 + 5 个 SHOULD_FIX）—— 已逐条闭合，
>    且 B1（编号唯一性）/ B2（伪决策）的闭合**已做成机判**（守卫判据 ⑩ / ⑪，突变体 7 / 8 各实测变红）；
> 3. **守卫实测**：文本层 11 判据 / 0 违规 · `--self-test` 9/9 突变体变红 + 空变异对照绿 ·
>    `--self-test-compile` 2/2 变红 · 语义层 3 cases / 35 assertions PASS；
> 4. **签批前置（B5）**：两个后续提案已进索引；H 项由作者裁决另立第三份提案；
> 5. **作者裁决 2026-12-10**：「批准」，并裁定「H 另立提案」。
>
> 留痕见 `.rddf/reviews/adr-0072-d1-scope.md`（含两轮 oracle / 两轮 critic 的逐条闭合表）。
> ⚠️ 本节**不承载版本史**：签批过程只留证据指针，变更历史在 git 与审稿记录里。
> ⚠️ **"已批准" ≠ "已落地"**：决策（D1–D7）已签批生效；组 A 的**语义守卫与文本守卫已实跑**
> （11 判据 + 9/9 文本突变体 + 2/2 编译级突变体），组 B 的文档同步由 change
> `2026-12-09-adr-0072-d1-scope-closure` 承担。⚠️ **签批前置已满足**：两个后续提案已进索引（见 B5）。

---

## 元数据

| 项 | 值 |
|---|---|
| Status | **✅ Approved**（2026-12-10；oracle 2 轮 + critic 2 轮 REJECT 的 BLOCKER 已全部闭合且已机判） |
| Date | 2026-12-09 |
| Author | HydraForge（草案由 builder 会话产出，签批人 = 作者） |
| Parent | ADR-0072（`docs/adr/adr-0072-dsl-node-extensions.md`）§D1 —— 本 amendment **收敛其实现清单的 scope**，**不推翻其技术目标**（工具输出实时可见） |
| 关联 change | `2026-12-09-adr-0072-d1-scope-closure`（已归档）。签批前置的两个后续提案：`backlog: adr-0072-d1-stream-redaction`（规范序 ③ 的代码、4 外发面与风险 owner）、`backlog: tool-execution-event-contract-unification`（事件契约统一 = ① payload 归一 ② DSL 补发射 ③ `dsl_call` 实时化）。**选项 H 的 owner**（2026-12-10 作者裁决）：`backlog: adr-0072-d1-stream-sensitive-tool-optout` |
| 影响 baseline | Pi #35（`tool.execution.update`）—— 事件面不变，仅登记矩阵、payload 形态与脱敏现状 |
| AC 映射 | change `2026-12-09-adr-0072-d1-scope-closure` 的 **AC-1…AC-9** → §Verification 组 A（A1–A5）与组 B（B1–B7） |

---

## 背景与问题

**一句话**：ADR-0072 §D1 的清单写于 2026-08-03，此后**落地形态与清单分叉**且**从未在决策层被裁决**
⇒ 同一处被反复重吵（2026-12-09 同批内两次），且仓里还留着**第二条相反指令**（ADR-0060:276，修改前）。

> **⚠️ 本 amendment 的 ①②③④ 一律指下列「规范序」（唯一定义，全文一致）**：**①** `ToolResult.stream_handle`
> （拉式句柄）· **②** `tool.execution.stream.chunk`（旧事件名）· **③** post-hook 收 stream ·
> **④**「复用 `ILLMProvider::generate_stream()` 模式」。⚠️ **仓内另有四套不同排序**（§D1「实施」清单是
> **另一组 4 项**、附录 A 的 as-built 表、ADR-0072 §状态表 D1 行的摘要括注、早期口头清单）⇒
> **不要用「第 N 项」或裸序号跨文档指代**，一律用**名称**（守卫判据 ⑩ 机判：`docs/` 下不得出现
> 「裸序号 + 状态断言」这类跨文档指代）。

| # | 分叉点 | 现状（2026-12-09 实测；证据表见 change `design.md` §D0） |
|---|---|---|
| F1 | `ToolResult.stream_handle`（拉式句柄） | **未实现**；ADR-0060:276（修改前）仍写着「可以在 `call_tool` 返回值上加 `stream_handle` 字段」 |
| F2 | `tool.execution.stream.chunk` 事件 | **未实现**；实际事件名是 `tool.execution.update`（ADR-0068 附录 A v2.2）。⚠️ ADR-0072 附录 A 的「LLM 训练数据价值」段**至今仍写旧事件名** |
| F3 | post-hook 收 stream | **已裁决并落地**（2026-12-12）：补充 ADR `adr-0072-d1-post-hook-stream-contract.md` 的 **D1/D2/D4/D5**；实现 change `2026-12-12-adr0072-post-hook-stream-impl`。~~**未实现**；`apply_post_hooks` 只在工具返回后跑一次，`PostHook` 无流参数~~（该 as-built 仍成立；补充 ADR 裁决 post-hook **不参与**流，只能读 `stream_counters`） |
| F4 | 「复用 `ILLMProvider::generate_stream()` 模式」 | **只在形状上参照**：consumer pull 形状（`next/is_active/error`）相同，但 `i_stream_handle.h:4` 明写「**独立于** IGenerationStream（per ADR-0001）」，工具推送实际是 `std::function<void(std::string)>` ⇒ **不是代码复用** |
| F5 | 覆盖口径 | 事件与 sink 的覆盖面**都带必要条件**（事件需 `bus != nullptr`；`dsl_call` **不经 coordinator** ⇒ 无事件，且其流式分支仍是**同步 `call_llm_tool` 后切片回放**，非实时） |
| F6 | 流式脱敏 | ~~**当前零保证**~~（2026-12-10 闸口落地后**降级为 best-effort**：跨块不保证、已流出不可撤回、终态仍进模型与落盘 ⇒ **不**等于「已保证」）：生产者原样推（`pdk/shell_tools/src/pdk_entry.cpp:135-148` 只处理 UTF-8 边界）；Coordinator **先向 bus 发、再调 sink**（`tool_coordinator.cpp:749-763`）；agent 回路直发原 chunk（`tool_call_executor.h:368-375`）；post-hook 在工具返回后才跑 ⇒ **两消费通道都可能在 post-hook 前看到原文**，已渲染/已记录即不可撤回 |

**外部事实**（librarian，2026-12-09）：工具输出的增量在 MCP / A2A / OpenAI / Anthropic / LangChain /
LlamaIndex / Agents SDK **全部是 push**；唯一 pull 反例（Semantic Kernel `InvokeStreamingAsync`）要求函数本身是
流式函数且 auto-invoke 仍走单结果 ⇒ **没有一家把 pull 句柄挂在「工具结果」上**；另**查无**「不阻塞生产者」条文。

---

## 决策

### D1 — `ToolResult` 是**终态值信封**：保持可拷贝，**不承载活跃消费资源**

`ToolResult` MUST 保持可拷贝值类型，MUST NOT 承载**活跃消费资源**（流句柄、订阅游标等）。

- **理由 1（终态语义）**：`ToolResult` 有 `to_json`/`from_json` **round-trip 契约**（`src/core/types/tool_result.h:139-146`）⇒ 它是**可序列化的终态结果**，不是活跃会话。
- **理由 2（独立持有）**：事件 payload 须能**独立持有**（`event_builder.h:43-48`、`:101-107`；
  `bus_event.h:22-27`），会话按值保存（`session.h:117/142`）⇒ 同一信封会被**复制到多处**。
- **理由 3（单消费者 / 生命周期不清）**：句柄被复制到 N 个持有者后，「谁 `next()`」「谁 `close()`」
  不可判定。⚠️ `shared_ptr` **可拷贝** ⇒ 绕过「值语义」论据，但带来**共享消费状态 + 竞争 `next()` +
  生命周期** ⇒ 同样不可接受。
- **理由 4（monorepo 内 PDK 插件的 ABI 面）**：`core/types/tool_result.h` 不在 17 头清单，却经 4 条**可核实**链进入插件 ABI 面（`itool_hook_registry.h:9`；`iinteraction_bus.h:11→bus_event.h:12`； `iagent_hook_registry.h:16→itool_hook_registry.h:9`；`ievaluator.h:5→execution_trace.h:4`）
  ⇒ 布局/拷贝性是 ABI 面的一部分。⚠️ **不覆盖独立 PDK 仓**（该头不在 `PDK_HEADER_DEPS`；
  独立仓用**脚本生成的桩** `sync-pdk.sh:197-198`）⇒ 理由 4 **不是承重墙**，理由 1–3 已独立成立。

> **落点（防复发）**：若确需「先返回任务元数据、随后继续读输出 / 查状态 / 取消」，MUST 走**独立的
> ToolOperation**（终态结果 + 流 + 状态查询/取消，独立生命周期），**MUST NOT 回塞进 `ToolResult`**。
> **「永不引入」的准确含义**：这是**本信封的局部不变量**；组 C 失效条件触发时**重审**，不是禁止未来一切「结果式流 API」。

### D2 — ④「复用 `generate_stream` 模式」记为「解释偏差」：**形状参照，非代码复用**

「复用 `generate_stream` 模式」（规范序 ④）在**consumer pull 形状**上被参照（F4），但**未发生代码复用**。
逐分支封口：
- **a. 工具节点走 LLM 的实时语义 ⇒ 不适用（无需实现）**：工具增量的实时传递由**推式通道**
  `ToolCallContext::stream_chunk` 承担（见 D3 矩阵）⇒ 记为**解释偏差 + 不适用**，不是「待补」。
- **b. `dsl_call` 实时化（当前仍是同步 `call_llm_tool` 后切片回放）⇒ 未落地，owner 明确**：
  归 `tool-execution-event-contract-unification` 提案（与 payload 归一、DSL 补发射同属「事件契约统一」
  工作项）；其实现路径为**既有 provider 侧通路**（`YIELD` 已在用 `generate_stream`），
  而**不是**把工具侧拉成 pull。

### D3 — 覆盖矩阵：**按执行路径 × 通道**如实登记（as-built 已知缺口，**不是**被接受的目标设计）

| 执行路径 | `tool.execution.update` 事件 | `stream_sink` | 实时性 | **该路径应发事件吗** |
|---|---|---|---|---|
| agent 回路（`tool_call_executor.h`） | ✅（**需 `bus != nullptr`**） | ❌（无 sink 概念） | 实时（工具产增量时） | **是**（事件是它唯一的跨会话观察面） |
| DSL `tool_call` + coordinator + bus | ✅（coordinator **包裹** `ctx.stream_chunk`，sink 仍收到） | ✅（需 `stream:true && sink!=nullptr`） | 工具产增量时实时，否则回退回放 | **是** |
| DSL `tool_call` + coordinator，**无 bus** | ❌（coordinator 仅在 `bus_` 非空时包装回调） | ✅（同上） | 工具产增量时实时，否则回退回放 | **否**（设计决定，**非缺陷**） |
| DSL `tool_call`，**无 coordinator** | ❌ | ✅（同上） | 工具产增量时实时，否则回退回放 | **否**（设计决定，**非缺陷**） |
| DSL `dsl_call` | ❌（不经 coordinator） | ✅（同上） | **真流式**（若该 LLM 工具支持；否则一次性交出 ≡ 回放） | **否**（设计决定，**非缺陷**） |

⇒ **「边跑边看」由 `stream_sink` 承担**；事件通道覆盖面取决于 `bus` 与 coordinator 两个条件。

**决策（2026-12-11，change `2026-12-11-dsl-no-event-path-decision`）**：上表「否」的三行
**不补发射**，且**不是缺陷** —— 理由三条：
1. **单点发射**是 ADR-0068 的核心契约（执行侧**单点**发射；执行回路 MUST NOT 重复发射）⇒
   若 `NodeExecutor` 也发，就有两个发射点：要么重复（违反契约），要么引入仲裁机制（复杂度远超收益）。
2. 事件的**价值**在跨会话 / 跨进程的观察（审计 / 多订阅方 / TUI）；DSL 单进程内的实时输出由
   `stream_sink` 提供 ⇒ 事件**不是**唯一通道。
3. 「无事件」≠「无观察」：该路径仍有 sink（增量）+ 工具结果（写上下文）+ trace。
⇒ **不是**被接受的目标设计缺口，也**不是**待补 TODO —— 明确登记为**设计决定**。

payload 的 `session_id`：✅ **2026-12-10 已归一**（工作项 ① / change
`2026-12-10-tool-event-payload-unification`）—— **唯一位置 = `meta`**（回到 §决策 4 的字面口径），
缺省语义 = **空则省略键**；此前 agent 回路放 `args`、Coordinator 放 `meta` 的「两位置」形态**已消除**。

### D4 — ③ post-hook 收 stream / 流式脱敏：~~**当前零保证**~~（**已订正** 2026-12-10：闸口落地后为 **best-effort**，非「已保证」）

- **As-built（当前事实）**：流式路径**不执行任何 redaction** ⇒ **单块内也不保证**；两个消费通道
  （bus 订阅方、sink 消费方）都可能在 post-hook 之前看到原文，已渲染/已记录**不可撤回**。
  ⚠️ 这是**登记既有现状**，不是本次引入的风险。
  ✅ **2026-12-10 更新（闸口已落地）**：change `2026-12-10-stream-redaction-gate` 落地了脱敏闸口 ——
  1 个汇聚点（覆盖全部增量路径）+ 2 处回放（`tool_call` 回退 / `dsl_call`），拒绝语义为「该块不出现」，
  敏感工具 + 无 redactor ⇒ fail-closed（不产流**且**禁止两类回放）。
  ⚠️ **但本条的「零保证」只降级为「best-effort」，不是「已保证」**：跨块不保证、已流出不可撤回、
  终态仍进模型回填 / 截断落盘 / 会话 JSONL、规则集只覆盖 `credential::scan` 能识别的形态。
- **目标契约（实现落地后才成立）**：只保证**单块内可判定**的替换；**不保证跨块**；**已流出不可撤回**。
- **外发面清单（4 个，不是 2 个）**：① Coordinator→bus；② Coordinator→outer sink；③ agent 回路→bus；
  ④ NodeExecutor→`stream_sink_`（增量 push + 回退 push 两处）⇒ 闸口必须覆盖**全部 4 个**，否则必漏
  （回退路径**绕过** `stream_chunk`）。
- ⚠️ **跨块理由**：UTF-8 carry 只保证**码点完整**，与**敏感词跨块**是两个不同问题 ⇒ **不得**用
  「carry 归生产者」推出「敏感词跨块也归生产者」。
- ⚠️ **fail-closed**：逐块拒绝**不必然**削弱 fail-closed；真正未决的是「流被终止时，工具的终态与审计
  语义尚未定义」（见 D7）。
- ⚠️ **与 ADR-0069 的关系**：ADR-0069 的「审计必须反映**真实生效结果**」**只约束终态**（`audit.completed`
  记 post-hook 后的最终结果、`tool.execution.end` 在 post_hooks 之后）；**chunk 通道不适用**它
  ⇒ 二者不冲突，但**不得**读成「chunk 也被审计覆盖」。
- **风险 owner**：`adr-0072-d1-stream-redaction`（4 外发面、**已 ship 2026-12-10** ⇒ 闸口已落地；残余：跨块不保证 / 已流出不可撤回 / 终态仍外流）。

### D5 — 复活文本 MUST 同 batch 清除（3 处）

① ADR-0060:276（修改前）的肯定句；② ADR-0072 附录 A「LLM 训练数据价值」段的旧事件名
`tool.execution.stream.chunk`；③ ADR-0072 **§D1「实施」清单**与**§影响范围**两处的旧
`stream_handle` 路径标注（实际在 `contract/i_stream_handle.h` + `src/common/runtime/stream_handle.*`）。
⇒ 三处 MUST 在本 change 内改掉；守卫 MUST 覆盖它们（组 A A5 / 组 B B2、B6）。

### D6 — 本 amendment **不改变** ADR-0072 的整体 Status

ADR-0072 维持 **🟡 Partial**：规范序 **③（post-hook 收 stream）** 未决（**这是唯一剩余理由**）。
⚠️ 2026-12-10 更新：原并列的「ADR-0074 Evidence Gate 真实 3 模型重测未做」**已完成**（`parse_valid` 38% ⇒ FAIL，
见 [baseline](../../audits/2026-12-10-execution-baseline-real.md)）⇒ 该理由消除，但 **post-hook 未决仍成立**
⇒ **不得**因 scope 收敛或 Evidence Gate 完成而顺手翻 ✅。

> **订正（2026-12-12）**：上述「唯一剩余理由」**已消除**。③ 已由补充 ADR
> [`adr-0072-d1-post-hook-stream-contract.md`](adr-0072-d1-post-hook-stream-contract.md)
> （✅ Approved 2026-12-12）裁决 —— **D1** 分三路径定义时序、**D2** hook 可观测性 = `stream_counters` 五态 +
> 禁止逃逸、**D4** 流终止语义（现行 / 目标两表）、**D5** `on_stream_end` 的四调用点矩阵；
> 其中 D4.2 / D5 已由 change `2026-12-12-adr0072-post-hook-stream-impl` **落地**（commit `41c13108`）。
> ⇒ 本 amendment 的「维持 Partial」**不再成立**；ADR-0072 的整体状态由作者裁决（见本文件末「状态裁决待办」）。
>
> **订正（2026-12-12 作者签批）**：作者已于 **2026-12-12** 批准 ADR-0072 翻为 `✅ Approved`
> （依据见 `adr-0072-dsl-node-extensions.md` §2026-12-12 翻牌记录：post-hook 收 stream 已由补充 ADR
> [`adr-0072-d1-post-hook-stream-contract.md`](adr-0072-d1-post-hook-stream-contract.md) 裁决 +
> change `2026-12-12-adr0072-post-hook-stream-impl` 落地（commit `41c13108`）/ D2 达终态 N/A（触发条件未达）/
> D3·D4·D5 已 ship / D6 维持 OFF）。⇒ 本 amendment §D6 的「维持 Partial」结论**最终失效**；
> 上文 2026-12-09 更新与 2026-12-12 订正两段**原文保留不改**，仅作历史留痕。

### D7 — 规范序 ③（post-hook 收 stream）**不在本 amendment 的 scope 内**（契约与代码均留后）

- **不裁决** post-hook 是否收 stream，也**不定义**它的契约边界。**明确未定义的两件事**：① chunk 与 post-hook
  的关系（post-hook 只能改**终态** `ToolResult`，改不了已发出的 chunk —— as-built 事实，见 D4）；
  ② **流被终止时**工具的终态与审计语义**尚未定义**。
- **owner（按「未定义的两件事」逐项对齐）**：
  - **①（chunk 与 post-hook 的关系）** → `adr-0072-d1-stream-redaction` 的**工作项 7「流终止语义」**
    （该提案 `Acceptance` 第 5 条已明确承担，见 `.rddf/improvements/adr-0072-d1-stream-redaction.md`）。
  - **②（流被终止时的工具终态 / 审计语义）** → 同归 `adr-0072-d1-stream-redaction` 工作项 7；
    **仅当**结论牵涉事件面（`tool.execution.end` 与 chunk 的先后）时，与之联动
    `tool-execution-event-contract-unification`。
- ⚠️ **不得**在任何文档写「规范序 ③ 的契约已定」——本 amendment 只定义**流式脱敏**的 as-built 与目标契约
  （D4），**不定义** post-hook 收 stream 的契约。

> **订正（2026-12-12）**：本节的两个未定义项**已各自有裁决** ——
> ① chunk 与 post-hook 的关系 → 补充 ADR 的 **D1/D2**；② 流终止 / 审计语义 → **D4/D5**（含 `on_stream_end`
> 的四调用点）。**owner 已改派**：从 `adr-0072-d1-stream-redaction` 工作项 7 改为
> `backlog: adr-0072-d1-post-hook-stream-contract`（已 ✅ SHIPPED，见
> `.rddf/improvements/adr-0072-d1-post-hook-stream-contract.md`）。
> ⚠️ 上述「不得写『③ 的契约已定』」的禁令**针对本 amendment 自身**（它确实没定义）；补充 ADR 已定义，
> 两者不冲突。

---

## 选项对比表

| 方案 | 结论 | 理由 |
|---|---|---|
| **A. scope 收敛 + 语义守卫（本 amendment）** | ✅ **采纳** | 把「待补 TODO」变成「已裁决 + 可机判」；不推翻技术目标；语义守卫（可拷贝 + 拷贝独立 + round-trip）+ 文本互斥守卫双层；作者 2026-12-09 裁决 |
| B. 实现 ①（`ToolResult.stream_handle`） | ❌ 否决 | 终态信封与活跃消费资源的所有权/序列化/复制语义冲突（终态语义 + 独立持有 + 单消费者 + 发布面 4 条理由）。⚠️ **确有反例场景**（长任务工具需先返回元数据、再继续读输出/查状态/取消）⇒ 但它应走**独立 operation API**，不是 `ToolResult` |
| C. 实现 ② 的**原事件名** | ❌ 否决 | 同一能力两个名字是纯负债；事件名以 ADR-0068 的 `tool.execution.update` 为准（**改名不是新增**） |
| D. 按原文实现 ③（per-chunk post-hook） | ❌ 否决 | `PostHookResult::modify_result` 语义崩（改这一块 vs 改整份结果）；**流终止时的工具终态与审计语义未定义**；签名变更成本 > D1 反对的改动 |
| E. 原地扩写 ADR-0072 §D1 决策块 | ❌ 否决 | §D1 已 53 行，附录 A 自引「Decision 章 ≤ 40 行」契约 ⇒ 原地长违反**它自己声明的规则**；仓内先例是独立 amendment 文件（ADR-0089 v1.4） |
| F. 连带把 ADR-0072 翻 ✅ | ❌ 否决 | **post-hook 收 stream 未决** ⇒ 翻 ✅ 无依据（与 D6 冲突）。⚠️ 2026-12-10 更新：原并列理由「Evidence Gate 未做」**已消除**（已做真实 3 模型重测 = FAIL） |
| G. 只写注释、不改文档、不加守卫 | ❌ 否决 | 仓内先例（ADR-0072 2026-12-09 的「注释不算工单」）证明注释不产生约束 |
| H. ~~因「当前零 redaction」⇒ 敏感工具**默认关闭流式**~~ | ✅ **已裁决（2026-12-10 作者）：默认方向 = B2（允许但强制过闸）+ fail-closed 降级**，owner = `adr-0072-d1-stream-sensitive-tool-optout` | 本 amendment **不处置**该风险：改运行时默认属代码变更，且「哪些工具算敏感」本身需先定义敏感性来源（见 D4）。⇒ **owner = `adr-0072-d1-stream-sensitive-tool-optout`**（作者 **2026-12-10 裁决「H 另立提案」**；该提案第一件事就是定义敏感性来源，再在三选一里裁决默认方向）。⚠️ 不指派给 `adr-0072-d1-stream-redaction`（其 Out of Scope 明确排除运行时默认变更 —— 硬指派会自相矛盾）：两者分工 = **它管「chunk 怎么脱敏」，H 管「要不要产生 chunk」** |

---

## 后果 / 代价

**正面**：D1 的 4 项 ❌ 从「悬空的未实现」变成「已裁决（3 项不采用/取代/解释偏差 + 1 项留后）」；
ADR-0060 与 ADR-0072 不再并存相反指令；覆盖矩阵按**执行路径 × 通道 + 必要条件**登记；D1 的理由换成
**可复核的语义事实**；守卫分**语义层**与**文本层**双层。

**负面 / 代价（必须承认）**

1. **「不承载活跃流」是本信封的局部不变量** ⇒ 未来确有「结果携带流」需求时**必须另开 amendment** 并付新代价
   （D1「落点」条款的用意：不是禁止，是**指路**）。
2. **覆盖矩阵暴露既有缺口** ⇒ **只登记、不修**。⚠️ **2026-12-11 订正**：`dsl_call` 已改**真流式**
   （change `2026-12-11-dsl-call-realtime-streaming`，依赖 LLM 工具能力）；「无 coordinator / 无 bus 路径无事件」
   已**裁决为设计决定（非缺陷）**（change `2026-12-11-dsl-no-event-path-decision`）；
   ⚠️ 登记 MUST 标明「as-built 已知缺口，非被接受的目标设计」。
3. ~~**payload 两位置 + 缺省语义差异短期共存** ⇒ 订阅方需按两套语义解析。~~
   ✅ **2026-12-10 已归一**：`session_id` **唯一位置 = `meta`**、缺省语义 = **空则省略键**
   （change `2026-12-10-tool-event-payload-unification`；ADR-0068 附录 A 三行同步）。
4. **当前流式路径零 redaction** ⇒ 泄漏面是**已存在的现状**（不制造也不修）⇒ 修复归
   `adr-0072-d1-stream-redaction`，其存在是**签批前置**。
5. **守卫维护面新增**（1 脚本 + 1 ctest + 编译期断言）⇒ ADR-0060/0072 改动时须同步更新判据。
6. **不解决 ADR-0072 的整体 Partial**（规范序 ③ + Evidence Gate）⇒ 「D1 收敛」≠「D1 完整」。
7. **语义守卫不是形式化证明**（挡不住「把活跃资源藏进可拷贝包装里」）⇒ 判据强度 MUST 如实标注（A2/A4）。

---

## 回滚路径

**回滚 = revert 两个提交**：`81d16975`（amendment 与 4 处文档同步）+ `a5913f5f`（守卫、测试、两个后续
提案、计数口径）。⚠️ **守卫与 amendment 强耦合** ⇒ 回滚**不能只 revert 文档**：文本层判据 ④⑤⑥ 把
amendment 的**存在与措辞**写死 ⇒ 回滚 amendment 必然连带红 `housekeeping_adr0072_d1_scope`。
⇒ 回滚必须**同时**：① revert 两个提交；② 移除 `tests/CMakeLists.txt` 里 `housekeeping_adr0072_d1_scope`
的注册；③ 移除 `scripts/check-adr0072-d1-scope.sh` 与 `tests/test_tool_result_value_semantics.cpp`；
④ 恢复 `docs/active-status.md` 的 ADR 计数（91 → 90）与 `tools/docs_drift_audit.py` 的
「NON_IMPLEMENTED_SYMBOLS」。⚠️ **不可回滚的部分**：两个后续提案的**风险登记**（post-hook 收 stream 未决 + 零 redaction）
—— 回滚 amendment **不会**让风险消失，只会失去 owner ⇒ 回滚前必须先给它们换 owner。

## Verification

### 组 A｜当前成立、必须持续成立（**语义守卫**优先，词法判据只作辅助）

- [ ] **A1（语义）** `ToolResult` MUST 保持**可拷贝**。守卫：编译期
  `static_assert(std::is_copy_constructible_v<ToolResult> && std::is_copy_assignable_v<ToolResult>)`。
  **负向对照**：加 `std::unique_ptr` 成员 ⇒ **编译失败**（有判别力）。
- [ ] **A2（语义）** 拷贝后**两份互不影响**。守卫：运行时「拷贝 → 通过副本改写 → 原不变」
  （`tests/test_tool_result_value_semantics.cpp`）。
  **成员类型白名单已落地**：同一文件对 11 个成员逐个 `static_assert(!is_smart_ptr_v<...>)` ⇒
  **已枚举成员**上的 `std::shared_ptr` / `std::unique_ptr`（**默认 deleter 拼写**）在编译期被拦下
  （此前只靠词法层）。⚠️ **偏特化不覆盖**：`std::unique_ptr<T, D>` / `std::shared_ptr<T, D>`
  带自定义 deleter 时**不匹配**白名单的偏特化 ⇒ 那一格仍靠文本层。
  ⚠️ **判别力边界（写实，实测得出）**：白名单是**枚举式**的 —— C++ 无反射 ⇒ 它守的是「**已枚举成员的
  类型**」，**覆盖不到新增成员**（注入 `std::shared_ptr<int> 新成员` 的突变体**编译通过**，实测确认）。
  ⇒ 检出「**任意**新增指针成员」只有文本层 **A4/判据 ①** 能做到（扫头文件全文）。
  两层**互补、缺一不可**，不得把任一层说成已覆盖另一层的格。
- [ ] **A3（语义）** MUST 保持 **JSON round-trip**（终态信封属性）。守卫：`to_json`→`from_json` 字段等价。
- [ ] **A4（词法，辅助）** 成员 MUST NOT 出现 `shared_ptr` / `unique_ptr` / `IStreamHandle`
  （`scripts/check-adr0072-d1-scope.sh` 判据 ①，扫 `tool_result.h` 全文）。
  ⚠️ 词法绊线**挡不住别名绕过**（`using P = std::shared_ptr<int>;` 一类）。
  ⚠️ 但**这一层是覆盖「新增成员」与「偏特化拼写」的唯一一层**：白名单（A2）只能枚举**已知成员 + 默认
  deleter 拼写** ⇒ 其余形态只有本判据扫全文才能拦。⚠️ 两处声明合读：本判据覆盖**面**最广，但**深度**最浅
  （别名 `/` 宏拼接 `/` 间接基类都能绕过）⇒ 结论是「两层互补」，不是「本判据已足够」。
- [ ] **A5（文本）** 复活点判据 = 「**旧指令每次出现都带取代标记**」（不是「字面量为零」——
  ADR-0072 附录 A 有一处**有意的历史说明**）：ADR-0060 每处 `stream_handle` 带否定词（见 B2）；
  旧事件名每次出现带「已被取代 / superseded」；ADR-0072 §D1 清单与 §影响范围 两处旧路径带订正标记。
### 组 B｜**签批后必须满足**（落地项，由 change `2026-12-09-adr-0072-d1-scope-closure` 承担）

- [x] **B1**（↔ AC-1/AC-2/AC-3）本 amendment 六段齐备；§D1 决策块**只加指针**（未就地扩写）。
- [x] **B2**（↔ AC-4）ADR-0060 每处 `stream_handle` 提及 MUST 带否定词 —— **不禁止该字面量**
  （否定句自然含它；按「字面量不存在」判会确定性变红）。
- [x] **B3**（↔ AC-5）`docs/specs/dsl.md` MUST 写实脱敏现状：~~「**当前零 redaction**」~~ ⇒ **2026-12-10 订正为「闸口已落地 + best-effort」**（跨块不保证 / 已流出不可撤回 / 终态仍外流；仍不得写成「只保证单块内可判定」—— 那仍是**假话**），并含 D3 的矩阵（`dsl_call` **真流式**（依赖工具能力）、事件需 `bus != nullptr`）。
- [x] **B4**（↔ AC-6）ADR-0068 附录 A：`session_id` MUST 进 **payload 栏** + ~~注明**两个位置 + 缺省语义差异**~~ ⇒ **2026-12-10 已归一：唯一位置 = `meta`、空则省略键**（三行同步 + 「已归一」标记）；
  `start`/`end` 同源偏差一并登记。
- [x] **B5**（↔ AC-8，**签批前置**）两个后续提案 MUST 先进索引：`adr-0072-d1-stream-redaction`
  （规范序 ③ 的代码、4 外发面、~~当前零保证~~（**已订正** 2026-12-10：闸口已落地 ⇒ best-effort）、可验收出口）与 `tool-execution-event-contract-unification`
  （① payload 归一 ② DSL 补发射 ③ `dsl_call` 实时化 —— 三项**独立**，不得合并）。
- [x] **B6**（↔ AC-7）守卫 MUST 覆盖 **≥4 种负向对照**（注入 `unique_ptr` / `shared_ptr` /
  恢复 ADR-0060 肯定句 / 恢复旧事件名 / 删除 amendment 指针，**各实测变红一次**）；
  只测一种已知 mutant **不算**通过。
- [x] **B7**（↔ AC-9）全量门禁零回归（root `ctest -LE must_realllm`、examples、`adr_lint`、
  `docs_drift_audit` 0/0、`check_spec_baseline`、`rddf_status`、索引 `--check`）。

### 组 C｜失效条件（不是禁令，是「改了要回来重审」）

- **C1** `ToolResult` 出现**任何指针式所有权成员**（`shared_ptr` / `unique_ptr`）⇒ D1 的终态信封属性失效
  ⇒ 重审。⚠️ `shared_ptr` **可拷贝** ⇒ 问题不在「不可拷贝」，而在「共享消费状态 + 竞争 `next()` + 生命周期」。
- **C2** `ToolResult` 的**ABI 面暴露方式**变化（17 头的传递 include 关系变化，**或**独立仓脚本生成的
  `ToolResult` 桩结构变更）⇒ D1 理由 4 失效 ⇒ 重审。⚠️ `tool_result.h` **不在** 17 头清单，而是被 ≥4 个
  17 头**传递 include** ⇒ 「移出某个头」不等于脱离 ABI 面。
- **C3** 出现「结果返回后仍需继续读取 / 查状态 / 取消」的真实需求 ⇒ MUST 走 ToolOperation 落点；
  若 ToolOperation 也被证伪 ⇒ 重审 D1（不是回塞 `ToolResult`）。
- **C4** ADR-0068 的 `tool.execution.update` payload 栏被改成单一形态 ⇒ MUST **同时**完成代码归一。
- **C5** 出现「消费者需在工具执行**中途**介入（如回压）」⇒ D1 的替代路径（sink 侧 push + `IStreamHandle`）
  是否足够需重审。

## 附：已知残留（登记，不在本 amendment 修）

| # | 残留 | 归属 |
|---|---|---|
| 1 | ~~DSL `dsl_call` **仅回放**（不实时、不经 coordinator ⇒ 无事件）~~ ✅ **2026-12-11 已改真流式**（change `2026-12-11-dsl-call-realtime-streaming`；依赖 LLM 工具提供流式能力，否则退化为一次性交出） | ✅ 已闭 |
| 2 | ~~DSL **无 coordinator / 无 bus** 路径无 `tool.execution.update` 事件~~ ✅ **2026-12-11 已裁决：不补发射（非缺陷）** —— 理由见 §D3「决策」 | ✅ 已闭（原归工作项 ②） |
| 3 | ~~**payload 两位置 + 缺省语义差异**（agent 省略空 `session_id` 键 / Coordinator 写空串）~~ ✅ **2026-12-10 已归一**：唯一位置 = `meta`、空则省略键（change `2026-12-10-tool-event-payload-unification`） | ✅ 已闭（原归工作项 ①） |
| 4 | **当前流式路径零 redaction**（单块内也不保证） | `adr-0072-d1-stream-redaction`（**签批前置**） |
| 5 | DSL 路径 `tool_call_id` 缺席 ⇒ 并发同工具调用在 TUI 合并为一条流（`event_handler.cpp:56-58` 回退到 `tool` 名作 key） | 上述两个提案 |
| 6 | ~~Evidence Gate（真实 3 模型重测）未做~~ ✅ **2026-12-10 已做**（`parse_valid` 38% ⇒ FAIL，见 [baseline](../../audits/2026-12-10-execution-baseline-real.md)） | ✅ 已闭（原归 D6） |
| 7 | ~~两项 builder 段收口项~~ ✅ **已完成 2026-12-10**：ADR 计数 65 → **66 Approved**（`doc_metrics.py` 实测，同 ADR-0089 v1.4 先例）；`PDK_CONTRACT_DEPS` 已进 `docs_drift_audit.py` 的 「NON_IMPLEMENTED_SYMBOLS」（drift 0/0） | ✅ 已闭（原归 change 的 builder 段） |
| 8 | **选项 H**：敏感输出工具是否应默认关闭流式 ⇒ 已由作者裁决**另立提案**（⚠️ 本 amendment 只关闭「owner 待定」，**不**处置该风险） | `adr-0072-d1-stream-sensitive-tool-optout` |

---

*文档版本: v1.1（amendment；oracle 2 轮 + critic 2 轮 REJECT 的 BLOCKER 全部闭合，2026-12-10 作者批准）*
*创建日期: 2026-12-09 | 签批: 2026-12-10*
*作者: HydraForge 架构组（builder 会话起草，作者签批）*
*状态: 🔍 Proposed（待 oracle 复核 + critic + 作者签批）*
