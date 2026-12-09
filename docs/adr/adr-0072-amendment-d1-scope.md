# ADR-0072 v1.1 amendment：D1 scope 收敛（`ToolResult` 不承载活跃流 + 覆盖矩阵 + 流式脱敏现状）

## 状态

**🔍 Proposed**（2026-12-09 起草；oracle 第 1 轮 **REJECT** → 已按 4 个 BLOCKER 修订，待复核 + critic + 作者签批）

> **签批依据**：待填（oracle 复核 / critic 结论 + 作者裁决）。留痕见 `.rddf/reviews/adr-0072-d1-scope.md`。
> ⚠️ **"已批准" ≠ "已落地"**：决策（D1–D6）签批即生效；§Verification 组 A 的语义守卫与组 B 的文档同步
> 由 change `2026-12-09-adr-0072-d1-scope-closure` 落地。
> ⚠️ **签批前置**：两个后续提案 MUST 先进入索引（见 B5）——「无 owner 的风险契约留后」不可接受。

---

## 元数据

| 项 | 值 |
|---|---|
| Status | **🔍 Proposed**（起草 2026-12-09；oracle 第 1 轮 REJECT 后修订，待复核） |
| Date | 2026-12-09 |
| Author | HydraForge（草案由 builder 会话产出，签批人 = 作者） |
| Parent | ADR-0072（`docs/adr/adr-0072-dsl-node-extensions.md`）§D1 —— 本 amendment **收敛其实现清单的 scope**，**不推翻其技术目标**（工具输出实时可见） |
| 关联 change | `2026-12-09-adr-0072-d1-scope-closure`（进行中）。签批前置的两个后续提案：`backlog: adr-0072-d1-stream-redaction`（④ 代码、4 外发面与风险 owner）、`backlog: tool-execution-event-contract-unification`（事件契约统一 = ① payload 归一 ② DSL 补发射 ③ `dsl_call` 实时化） |
| 影响 baseline | Pi #35（`tool.execution.update`）—— 事件面与命名不变，仅登记矩阵、payload 形态与脱敏现状 |
| AC 映射 | change `2026-12-09-adr-0072-d1-scope-closure` 的 **AC-1…AC-9**（proposal.md §Acceptance Criteria）→ 本文件 §Verification 组 A（A1–A5）与组 B（B1–B7） |

---

## 背景与问题

**一句话**：ADR-0072 §D1 的「实施」清单写于 2026-08-03，此后**落地形态与清单分叉**，
而分叉**从未在决策层被裁决** ⇒ 同一处被反复重吵（2026-12-09 同批内已两次），
且仓里还留着**第二条相反指令**（ADR-0060:276，修改前）。

| # | 分叉点 | 现状（2026-12-09 实测；证据表见 change `design.md` §D0） |
|---|---|---|
| F1 | `ToolResult.stream_handle`（拉式句柄） | **未实现**；ADR-0060:276（修改前）仍写着「可以在 `call_tool` 返回值上加 `stream_handle` 字段」 |
| F2 | `tool.execution.stream.chunk` 事件 | **未实现**；实际事件名是 `tool.execution.update`（ADR-0068 附录 A v2.2）。⚠️ ADR-0072 附录 A 的「LLM 训练数据价值」段**至今仍写旧事件名** |
| F3 | post-hook 收 stream | **未实现**；`apply_post_hooks` 只在工具返回后跑一次，`PostHook` 无流参数 |
| F4 | 「复用 `ILLMProvider::generate_stream()` 模式」 | **只在形状上参照**：consumer pull 形状（`next/is_active/error`）相同，但 `i_stream_handle.h:4` 明写「**独立于** IGenerationStream（per ADR-0001）」，工具推送实际是 `std::function<void(std::string)>` ⇒ **不是代码复用** |
| F5 | 覆盖口径 | 事件与 sink 的覆盖面**都带必要条件**（事件需 `bus != nullptr`；`dsl_call` **不经 coordinator** ⇒ 无事件，且其流式分支仍是**同步 `call_llm_tool` 后切片回放**，非实时） |
| F6 | 流式脱敏 | **当前零保证**：生产者原样推（`pdk/shell_tools/src/pdk_entry.cpp:135-148` 只处理 UTF-8 边界）；Coordinator **先向 bus 发、再调 sink**（`tool_coordinator.cpp:749-763`）；agent 回路直发原 chunk（`tool_call_executor.h:368-375`）；post-hook 在工具返回后才跑 ⇒ **两消费通道都可能在 post-hook 前看到原文**，已渲染/已记录即不可撤回 |

**外部事实**（librarian，2026-12-09）：工具输出的增量在 MCP / A2A / OpenAI / Anthropic / LangChain /
LlamaIndex / Agents SDK **全部是 push**；唯一 pull 反例（Semantic Kernel `InvokeStreamingAsync`）要求函数本身
写成流式函数，且 auto-invoke 仍走单结果 ⇒ **没有一家把 pull 句柄挂在「工具结果」上**；另**查无**「流式必须
不阻塞生产者」的规范条文。

---

## 决策

### D1 — `ToolResult` 是**终态值信封**：保持可拷贝，**不承载活跃消费资源**

`ToolResult` MUST 保持可拷贝值类型，MUST NOT 承载**活跃消费资源**（流句柄、订阅游标等）。

- **理由 1（终态语义）**：`ToolResult` 有 `to_json` / `from_json` **round-trip 契约**
  （`src/core/types/tool_result.h:139-146`）⇒ 它是**可序列化的终态结果**，不是活跃会话。
- **理由 2（独立持有）**：`EventBuilder` 要求 payload 能被事件**独立持有**
  （`event_builder.h:43-48`、`:101-107`）；`BusEvent` 独立持有结果（`bus_event.h:22-27`）；
  会话按值保存（`session.h:117/142`）⇒ 同一信封会被**复制到多处**。
- **理由 3（单消费者 / 生命周期不清）**：流句柄被复制到 N 个持有者后，「谁来 `next()`」「谁负责
  `close()`」不可判定。⚠️ `shared_ptr` **是可拷贝的** ⇒ 它能绕过「值语义」论据，但会把
  **共享消费状态 + 竞争 `next()` + 生命周期**一并带进来 ⇒ 同样不可接受。
- **理由 4（发布面）**：`tool_result.h` **不在** 17 头清单里，但它经下列**可核实的传递链**进入发布面 ——
  `itool_hook_registry.h:9` · `iinteraction_bus.h:11 → bus_event.h:12` ·
  `iagent_hook_registry.h:16 → itool_hook_registry.h:9` · `ievaluator.h:5 → execution_trace.h:4`
  （四个入口头本身都在 17 头清单内）⇒ `ToolResult` 的布局/拷贝性是**发布面**的一部分
  （移出某一个头不改变这一点）。

> **落点（防复发）**：若确需「先返回任务元数据、随后继续读输出 / 查状态 / 取消」，MUST 走**独立的
> `ToolOperation`**（终态结果 + 流 + 状态查询/取消，独立生命周期），**MUST NOT 回塞进 `ToolResult`**。
> **「永不引入」的准确含义**：这是**本信封的局部不变量**；组 C 失效条件触发时**重审**，不是禁止未来一切「结果式流 API」。

### D2 — ② 记为「解释偏差」：**形状参照，非代码复用**

「复用 `generate_stream` 模式」在**consumer pull 形状**上被参照（F4），但**未发生代码复用**。
逐分支封口：
- **① 工具节点走 LLM 的实时语义 ⇒ 不适用（无需实现）**：工具增量的实时传递由**推式通道**
  `ToolCallContext::stream_chunk` 承担（见 D3 矩阵）；「复用 `generate_stream` 模式」只在
  **consumer pull 形状**上被参照，**不需要**在工具侧再实现一遍 provider 侧通路 ⇒ 记为
  **解释偏差 + 不适用**，不是「待补」。
- **② `dsl_call` 实时化（当前仍是同步 `call_llm_tool` 后切片回放）⇒ 未落地，owner 明确**：
  归 `tool-execution-event-contract-unification` 提案（与 payload 归一、DSL 补发射同属「事件契约统一」
  工作项）；其实现路径为**既有 provider 侧通路**（`YIELD` 已在用 `generate_stream`），
  而**不是**把工具侧拉成 pull。

### D3 — 覆盖矩阵：**按执行路径 × 通道**如实登记（as-built 已知缺口，**不是**被接受的目标设计）

| 执行路径 | `tool.execution.update` 事件 | `stream_sink` | 实时性 |
|---|---|---|---|
| agent 回路（`tool_call_executor.h`） | ✅（**需 `bus != nullptr`**） | ❌（无 sink 概念） | 实时（工具产增量时） |
| DSL `tool_call` + coordinator + bus | ✅（coordinator **包裹** `ctx.stream_chunk`，sink 仍收到） | ✅（需 `stream:true && sink!=nullptr`） | 工具产增量时实时，否则回退回放 |
| DSL `tool_call` + coordinator，**无 bus** | ❌（coordinator 仅在 `bus_` 非空时包装回调） | ✅（同上） | 工具产增量时实时，否则回退回放 |
| DSL `tool_call`，**无 coordinator** | ❌ | ✅（同上） | 工具产增量时实时，否则回退回放 |
| DSL `dsl_call` | ❌（不经 coordinator） | ✅（同上） | **仅回放**（同步 `call_llm_tool` 后切片，**非实时**） |

⇒ **「边跑边看」由 `stream_sink` 承担**；事件通道覆盖面取决于 `bus` 与 coordinator 两个条件。
⚠️ 表中 ❌ 是 **as-built 已知缺口**，**不是**被接受的目标设计（缺口归属见 §附）。

payload 的 `session_id` 有**两个位置 + 缺省语义差异**：
agent 回路在 `args.session_id` 且**空则省略键**（`tool_call_executor.h:108`、`:373`）；
Coordinator 在 `meta.session_id` 且**总是写（可为空串）**（`tool_coordinator.cpp:108-110`、`:759-760`）。
⇒ ADR-0068 附录 A MUST 把 `session_id` **写进 payload 栏**并注明两位置；**代码归一另立提案**。

### D4 — 流式脱敏：**写实当前零保证**，目标契约待实现

- **As-built（当前事实）**：流式路径**不执行任何 redaction** ⇒ **单块内也不保证**。
  两个消费通道（bus 订阅方、sink 消费方）都可能在 post-hook 之前看到原文；
  已渲染/已记录**不可撤回**。⚠️ 这是**登记既有现状**，不是本次引入的风险。
- **目标契约（实现落地后才成立）**：只保证**单块内可判定**的替换；**不保证跨块**；
  **已流出不可撤回**。
- **外发面清单（4 个，不是 2 个）**：① Coordinator → bus；② Coordinator → outer sink；
  ③ agent 回路 → bus；④ NodeExecutor → `stream_sink_`（增量 push + 回退 push 两处）。
  ⇒ 闸口必须覆盖**全部 4 个**，否则必漏（回退路径**绕过** `stream_chunk`）。
- ⚠️ **跨块理由修正**：UTF-8 carry 只保证**码点完整**，与**敏感词跨块**是两个不同问题
  ⇒ **不得**用「UTF-8 carry 归生产者」推出「敏感词跨块也归生产者」。
- ⚠️ **fail-closed 措辞**：逐块拒绝本身**不必然**削弱 fail-closed；真正未决的是
  **「流被终止时，工具的终态与审计语义尚未定义」**。
- **风险 owner**：后续提案 `adr-0072-d1-stream-redaction`（含 4 外发面、当前零保证、可验收出口）。

### D5 — 复活文本 MUST 同 batch 清除（3 处）

① ADR-0060:276（修改前）的肯定句；② ADR-0072 附录 A「LLM 训练数据价值」段仍写旧事件名
`tool.execution.stream.chunk`；③ ADR-0072 §影响范围仍把 `src/common/llm/stream_handle.h/cpp`
标为「D1 强制」（实际路径是 `contract/i_stream_handle.h` + `src/common/runtime/stream_handle.*`）。
⇒ 三处 MUST 在本 change 内改掉；守卫 MUST 覆盖它们（组 A A5 / 组 B B2、B6）。

### D6 — 本 amendment **不改变** ADR-0072 的整体 Status

ADR-0072 维持 **🟡 Partial**：D1 的 ④ 未决 + ADR-0074 Evidence Gate 真实 3 模型重测未做
（后者是翻 ✅ 的硬前置，与本 amendment 无关）。**不得**因 scope 收敛而顺手翻 ✅。

---

## 选项对比表

| 方案 | 结论 | 理由 |
|---|---|---|
| **A. scope 收敛 + 语义守卫（本 amendment）** | ✅ **采纳** | 把「待补 TODO」变成「已裁决 + 可机判」；不推翻技术目标；语义守卫（可拷贝 + 拷贝独立 + round-trip）+ 文本互斥守卫双层；作者 2026-12-09 裁决 |
| B. 实现 ①（`ToolResult.stream_handle`） | ❌ 否决 | 终态信封与活跃消费资源的所有权/序列化/复制语义冲突（终态语义 + 独立持有 + 单消费者 + 发布面 4 条理由）。⚠️ **确有反例场景**（长任务工具需先返回元数据、再继续读输出/查状态/取消）⇒ 但它应走**独立 operation API**，不是 `ToolResult` |
| C. 实现 ③ 的**原事件名** | ❌ 否决 | 同一能力两个名字是纯负债；事件名以 ADR-0068 的 `tool.execution.update` 为准（**改名不是新增**） |
| D. 按原文实现 ④（per-chunk post-hook） | ❌ 否决 | `PostHookResult::modify_result` 语义崩（改这一块 vs 改整份结果）；**流终止时的工具终态与审计语义未定义**；签名变更成本 > D1 反对的改动 |
| E. 原地扩写 ADR-0072 §D1 决策块 | ❌ 否决 | §D1 已 53 行，附录 A 自引「Decision 章 ≤ 40 行」契约 ⇒ 原地长违反**它自己声明的规则**；仓内先例是独立 amendment 文件（ADR-0089 v1.4） |
| F. 连带把 ADR-0072 翻 ✅ | ❌ 否决 | ④ 未决 + Evidence Gate 未做 ⇒ 翻 ✅ 无依据（与 D6 冲突） |
| G. 只写注释、不改文档、不加守卫 | ❌ 否决 | 仓内先例（ADR-0072 2026-12-09 的「注释不算工单」）证明注释不产生约束 |
| H. 因「当前零 redaction」⇒ 敏感工具**默认关闭流式** | ⏸ **暂不** | 属 `adr-0072-d1-stream-redaction` 的裁决范围；本 amendment 只**写实现状 + 目标契约边界**，不改运行时默认（改默认属代码变更，须另立 change）。⚠️ 现状的**风险归属**已由该提案接手，不留在本 ADR 悬空 |

---

## 后果 / 代价

**正面**：D1 的 4 项 ❌ 从「悬空的未实现」变成「已裁决（3 项不采用/取代/解释偏差 + 1 项留后）」；
ADR-0060 与 ADR-0072 不再并存相反指令；覆盖矩阵按**执行路径 × 通道 + 必要条件**登记；D1 的理由从
「≈15 处按值」换成**可复核的语义事实**（round-trip / 独立持有 / 单消费者 / 发布面）；守卫分**语义层**
（可拷贝 + 拷贝独立 + round-trip）与**文本层**（复活点清除）双层。

**负面 / 代价（必须承认）**

1. **「不承载活跃流」是本信封的局部不变量** ⇒ 未来确有「结果携带流」需求时**必须另开 amendment**
   并付出新代价（这正是 D1「落点」条款的用意：不是禁止，是**指路**）。
2. **覆盖矩阵暴露既有缺口**：DSL `dsl_call` 仅回放、DSL 无 coordinator/无 bus 路径无事件
   ⇒ 本 amendment **只登记、不修**（归 `tool-execution-event-contract-unification`）。
   ⚠️ 登记时 MUST 标明「as-built 已知缺口，非被接受的目标设计」，否则会被读成合理设计。
3. **payload 两位置 + 缺省语义差异短期共存**（agent 省略空键 / Coordinator 写空串）
   ⇒ 订阅方需按两套语义解析；ADR-0068 的登记行会比实现多两个字段。
4. **当前流式路径零 redaction** ⇒ 敏感工具输出的泄漏面是**已存在的现状**（本 amendment 不制造它，
   但也不修它）⇒ 修复归 `adr-0072-d1-stream-redaction`，其存在是**签批前置**。
5. **守卫维护面新增**（1 脚本 + 1 ctest + 编译期断言）⇒ ADR-0060/0072 改动时须同步更新判据。
6. **不解决 ADR-0072 的整体 Partial**（④ + Evidence Gate）⇒ 「D1 收敛」≠「D1 完整」。
7. **语义守卫不是形式化证明**：编译期断言 + 拷贝独立性 + round-trip 能挡「值语义被破坏」，
   但**挡不住**「把活跃资源藏进可拷贝包装里」⇒ 判据强度 MUST 如实标注（见 A4）。

---

## Verification

### 组 A｜当前成立、必须持续成立（**语义守卫**优先，词法判据只作辅助）

- [ ] **A1（语义）** `ToolResult` MUST 保持**可拷贝**。
      守卫：编译期 `static_assert(std::is_copy_constructible_v<ToolResult> && std::is_copy_assignable_v<ToolResult>)`。
      **负向对照**：加入 `std::unique_ptr<...>` 成员 ⇒ **编译失败**（⇒ 该断言有判别力）。
- [ ] **A2（语义）** `ToolResult` 拷贝后**两份互不影响**（值语义而非共享状态）。
      守卫：运行时用例「拷贝 → **通过副本改写** → 原不变」。
      **负向对照**：把成员换成 `std::shared_ptr<IStreamHandle>`，并**经该共享成员改写其指向对象**
      ⇒ 观察**原对象**是否被影响（受影响 ⇒ 用例失败）。
      ⚠️ 只改 `ok` / `data` / `meta` 等既有字段**发现不了**新增共享成员 ⇒ 负向对照必须经共享成员操作。
- [ ] **A3（语义）** `ToolResult` MUST 保持 **JSON round-trip**（终态信封属性）。
      守卫：运行时用例 `to_json` → `from_json` ⇒ 关键字段等价。
- [ ] **A4（辅助，词法）** `ToolResult` 成员 MUST NOT 出现 `shared_ptr` / `unique_ptr` / `IStreamHandle`。
      ⚠️ **如实标注**：这是词法绊线，**挡不住别名绕过**；A2 的语义用例才是主判据。
- [ ] **A5（文本）** 复活点判据 MUST 是「**旧指令每次出现都带取代标记**」，不是「字面量为零」——
      ADR-0072 附录 A 保留了一处**有意的历史说明**（标注「已被取代」）⇒ 字面量为零会误伤：
      · ADR-0060 中每一处 `stream_handle` 提及 MUST 带否定词（见 B2）；
      · 旧事件名 `tool.execution.stream.chunk` 每次出现 MUST 带「已被取代 / superseded」标记；
      · ADR-0072 §影响范围 的旧路径标注 MUST 带订正标记。

### 组 B｜**签批后必须满足**（落地项，由 change `2026-12-09-adr-0072-d1-scope-closure` 承担）

- [ ] **B1**（↔ AC-1/AC-2/AC-3）本 amendment 六段齐备；§D1 决策块**只加指针**（未就地扩写）。
- [ ] **B2**（↔ AC-4）ADR-0060 中**每一处** `stream_handle` 提及 MUST 带否定词（`不得` / `不采用`）
      —— **不禁止该字面量出现**（否定句自然含它）；守卫按「每处提及必须带否定词」判，不按「字面量不存在」判。
- [ ] **B3**（↔ AC-5）`docs/specs/dsl.md` REQ-W4-001-B MUST 写「**当前零 redaction**」
      （不得写成「只保证单块内可判定」——那在实现落地前是**假话**），并含 D3 的矩阵（含 `dsl_call` 仅回放、
      事件需 `bus != nullptr`）。
- [ ] **B4**（↔ AC-6）ADR-0068 附录 A：`session_id` MUST 进 **payload 栏**（不是只写在备注），
      并注明**两个位置 + 缺省语义差异**。
- [ ] **B5**（↔ AC-8，**签批前置**）两个后续提案 MUST 先进入索引：
      `adr-0072-d1-stream-redaction`（④ 代码、4 外发面、当前零保证、可验收出口）
      与 `tool-execution-event-contract-unification`（**事件契约统一**：① payload 归一
      ② DSL 无事件路径补发射 ③ `dsl_call` 实时化 —— 三项**独立工作项**，不得合并成一件）。
- [ ] **B6**（↔ AC-7）守卫 MUST 覆盖 **≥4 种负向对照**：注入 `unique_ptr` 成员 / 注入 `shared_ptr` 成员 /
      恢复 ADR-0060 肯定句 / 恢复 ADR-0072 旧事件名 / 删除 amendment 指针（**至少各一次实测变红**）。
      ⚠️ 只测一种已知 mutant **不算**通过。
- [ ] **B7**（↔ AC-9）全量门禁零回归（root `ctest -LE must_realllm`、examples、`adr_lint`、
      `docs_drift_audit` 0/0、`check_spec_baseline`、`rddf_status`、索引 `--check`）。

### 组 C｜失效条件（不是禁令，是「改了要回来重审」）

- **C1** `ToolResult` 出现**任何指针式所有权成员**（`shared_ptr` / `unique_ptr`）⇒ D1 的终态信封属性失效 ⇒ 重审。
  ⚠️ `shared_ptr` **可拷贝** ⇒ 问题不在「不可拷贝」，而在「共享消费状态 + 竞争 `next()` + 生命周期」；`unique_ptr` 则直接破坏可拷贝性。
- **C2** `ToolResult` 的**发布面暴露方式**变化（17 头的传递 include 关系变化）⇒ D1 理由 4 失效 ⇒ 重审。
  ⚠️ `tool_result.h` **不在** 17 头清单里，而是被 ≥4 个 17 头**传递 include** ⇒ 「移出某个头」不等于脱离发布面。
- **C3** 出现「结果返回后仍需继续读取 / 查状态 / 取消」的真实需求 ⇒ MUST 走独立 operation API 落点；
  若该 operation API 也被证伪 ⇒ 重审 D1（不是回塞 `ToolResult`）。
- **C4** ADR-0068 的 `tool.execution.update` payload 栏被改成单一形态 ⇒ MUST **同时**完成代码归一。
- **C5** 出现「消费者需在工具执行**中途**介入（如回压）」⇒ D1 的替代路径（sink 侧 push + `IStreamHandle`）
  是否足够需重审。

---

## 附：已知残留（登记，不在本 amendment 修）

1. **DSL `dsl_call` 仅回放**（不实时、且不经 coordinator ⇒ 无事件）⇒ 归 `tool-execution-event-contract-unification` 工作项 ③。
2. **DSL 无 coordinator / 无 bus 路径无 `tool.execution.update` 事件** ⇒ 同上工作项 ②。
3. **payload 两位置 + 缺省语义差异**（agent 省略空 `session_id` 键 / Coordinator 写空串）⇒ 同上工作项 ①。
4. **当前流式路径零 redaction**（单块内也不保证）⇒ 归 `adr-0072-d1-stream-redaction`；**签批前置**。
5. **DSL 路径 `tool_call_id` 缺席** ⇒ 并发同工具调用在 TUI 合并为一条流
   （`examples/pdk_chat_demo/event_handler.cpp:56-58` 回退到 `tool` 名作 key）⇒ 归上述两个提案。
6. **ADR-0072 的 Evidence Gate（真实 3 模型重测）未做** ⇒ 整体 Status 仍 🟡 Partial（D6）。
7. **两项 builder 段收口项**（architect 写集外）：① ADR 计数 +1（文件名以 `adr-0072-` 开头 ⇒ 被
   `doc_metrics.py` 计入，同 ADR-0089 v1.4 先例）⇒ `docs/active-status.md` 计数需更新；② 本文件提到的
   17 头发布面清单名（PDK_CONTRACT_DEPS，非类名）会被 `docs_drift_audit.py` Scenario 4「类提取」当成待实现
   的类 ⇒ 需加进 `NON_IMPLEMENTED_SYMBOLS`。**两项已登记在 change 的 builder 段。**

---

*文档版本: v1.0（amendment，oracle 第 1 轮 REJECT 后修订）*
*创建日期: 2026-12-09*
*作者: HydraForge 架构组（builder 会话起草，作者签批）*
*状态: 🔍 Proposed（待 oracle 复核 + critic + 作者签批）*
