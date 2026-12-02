# ADR-0091 §二.7（V5/V7/V8 实施契约）审稿记录（oracle → critic）

**对象**: `docs/adr/adr-0091-native-tool-calling-protocol.md`（新增 §二.7.1–2.7.4 / §五 V5·V7·V8 机判化 / §七.2 同步义务 / §二.4:138 就地订正 / 撤回错误取证）
**日期**: 2026-12-02
**档位**: arch
**状态**: 审稿留痕（过程日志不进 ADR 正文）

> 本轮**不重开决策**。作者 2026-12-02 批准：Q1-A / Q2-A / Q3-A + V8 能力位走装配期 `optional<bool>`。
> 审的是「写进 ADR 后实施者会不会做错」以及是否与既有契约冲突。

---

## 一、oracle 第 1 轮（2026-12-02）

**判定**: REJECT（按裁决请求的字面措辞）—— 四条决策方向正确，但含 **1 处物理不可实现条款 + 5 处规范空洞**。

| ID | 严重度 | finding | 处置（已落 ADR 文本） |
|----|--------|---------|------------------------|
| **R1** | 🔴 硬错误 | 「`current_call_` 改 `thread_local` **非静态数据成员**」是**非法 C++**。`[dcl.stc]` 不允许 `thread_local` 修饰非静态数据成员 | ✅ 已修并**本机实测验证**：`g++-14 -std=c++17/-std=c++23` 均报 `error: storage class specified for 'cur'`。§二.7.2 改为「**namespace 作用域 `thread_local` 指针 + RAII save/restore**（保存旧值、析构恢复，**不是**置 `nullptr`）」，并**明文禁止**退化成普通 `static`。RAII 形态亦经 g++-14 实测通过 |
| **R2** | 🔴 高 | Q1-A 只说「payload 增 `tool_call_id`」，但 **Coordinator 路径物理上拿不到 `ToolCall`**（`ToolCoordinator::execute` 签名是 `(meta, ctx, args, token)`）⇒ 实施者最顺手的替代是拿 `request_id`（`tool_coordinator.cpp:57-61` 生成的 `tc-<ts>-<n>`）冒充，而它与 `harness.turn.end` 的 `tool_results[].tool_call_id`（`agent_harness.cpp:464-466`）**不同源** ⇒ 配对目的直接落空 | ✅ 已修：§二.7.1 钉死「取值 = provider 的 `ToolCall.id`」+ **明文禁止 `request_id` 冒充** + 传递管线（`ToolCallContext` 增 **additive** `tool_call_id` 字段，`execution_policy.h:127-134`）+ 澄清「只加一个 string，不是把整个 `ToolCall` 塞进 ctx（那是 §三 已否的 Q2-B）」 |
| **R3** | 🔴 高 | Q2-A 三个未封口面：① **审批互斥递归**（嵌套在同线程，`NestingGuard` 允许 depth ≤ 2 ⇒ 普通 `std::mutex` 会**同线程自死锁**）；② **超时口径**（等锁时间若计入 300s 超时 ⇒ 排队的审批被误拒）；③ **gate 依赖主线程推进** ⇒ 并行后 worker 跑 gate、主线程 `join` ⇒ 真死锁 | ✅ 已修：§二.7.2「审批互斥三条款」—— ① `std::recursive_mutex`（或按线程 id 放行），**同时覆盖** `gate_` 与 `host_callback_`；② 超时**从回调被调用时起算**，不含等锁；③ gate 实现**不得依赖 harness 主线程推进**（并诚实标注：现状 demo 未注入 gate，故这是契约约束而非修活 bug） |
| **R3b** | 🟠 中 | 并行 worker 是**新线程** ⇒ `tls_nesting_depth` / `tls_active_call_stack`（`tool_coordinator.cpp:33-34`）**每代清零**，把 ADR-0051 v1「跨线程 cycle 不可检测」的**已接受限制**升级为**可跨代际无限递归**的洞 | ✅ 已修：§2.7.2 增「嵌套守卫跨代际**播种**」条款（spawn worker 时把父线程两个 tls 结构播种进起始状态；若选择不播种须在此登记并给出替代上界） |
| **R4** | 🟠 中 | V8 布尔的两个空洞：① **管线断裂** —— `HarnessConfig` 是 PDK 内部结构（`agent_harness.h:41`，由 `ChatSession` 从 `AgentConfig` 派生，`chat_session.cpp:376-379`），**宿主摸不到**；`ChatSession::set_provider` 只收 `ITurnProvider`，看不到 `available_models()`；② **默认值陷阱** —— 裸 `bool=false` ⇒ 宿主忘填时**静默**走 free_text（正是 §二.6 要消灭的静默退化），`=true` ⇒ 无能力 provider 每轮 `InvalidRequest` | ✅ 已修：§二.7.4 钉「管线 = 宿主装配点读 `available_models()` → 经 ChatSession 新增配置入口 → 拷入 `HarnessConfig`」+ 类型用 **`std::optional<bool>`，`nullopt` ⇒ run 启动即 fail-fast**（把代价留在装配期而非转嫁最终用户） |
| **R4b** | 🟠 中 | 能力位会随运行期 provider 切换变陈旧 ⇒ 「唯一触发源」退化为静态猜测 | ✅ 已修：§二.7.4 登记**不变量**（能力位 = 能力表的**装配期投影**，能力表仍是唯一触发源；禁止从 config/env 直填；未来接线 provider 运行期切换时**必须**重算或重建会话）。并如实记录：今天不失效（`request_model_switch` 只记偏好、provider 切换尚未接线；`set_model` 只换同 provider 的模型名） |
| **R5** | 🟠 中 | Q3-A 未规定**覆盖范围**：本地拒绝路径（hidden / 审批拒绝 / 未注册）的 meta 只有 `error_code`+`error_message`（`tool_call_executor.h:191-195`）⇒ 实施者会只给成功路径打标；且 `protocol_stage` 的**取值域未钉** | ✅ 已修：§二.7.3 表格 —— 打标位置 = 执行回路**收尾处统一打标**（backend 返回后、截断前），成功/失败/本地拒绝**全覆盖**；回路外的 `ToolResult` 键**缺席 = 不适用**（不是 native）；`protocol_stage` 值域写死单值 `"stage_f"`，与 `protocol` **互斥** |
| **R6** | 🟠 中（治理面） | Q1-A 改了 payload，但 `tool.execution.start/end` 的 payload **登记在 ADR-0068 附录 A**（`adr-0068-event-emission-contract.md:198-199`）⇒ 不同步即两份 ADR 漂移。本次范围声明不改 ADR-0068 | ✅ 已修：§七.2 加一行登记该义务（「实施 change **同批**在 ADR-0068 附录 A 登记 `tool_call_id`」）—— 在范围约束内履行登记责任，不代改 |
| — | 追问 | 用户问「并行下 `emit_here` 判定会不会破坏单点发射 / 出现半配对」 | ✅ oracle 直答：**不会**。`emit_here` 是 per-call 的（`tool_call_executor.h:179`）；start（`tool_coordinator.cpp:470`）与 end（`ExecutionEndGuard` 析构）在**同一 worker 线程的同一同步作用域**，RAII 覆盖异常路径 ⇒ 不存在跨线程半配对。真正会错的是 **R2 的配对键来源**，不是配对完整性 |
| — | 追问 | 用户问「还有哪条既有测试会因事件顺序变化而红」 | ✅ 只有 **1 处**断言**跨调用**顺序：`tests/test_coordinator_backend.cpp:199-202`。`test_tool_coordinator.cpp:141-165` / `test_tool_execution_events.cpp:82-85` 断言的是**单调用内** start→end 次序，并行不破坏；`test_llm_tool_protocol.cpp:441-446` 断言回填顺序（ADR 真正的要求），不受影响 |

**oracle 对本仓库既有理由的两处更正（已照改）**：
1. 我在裁决请求里用「§二.6 反对默认 no-op」论证「不给 `ITurnProvider` 加纯虚能力查询」——
   oracle 指出该理由**不适用**（纯虚 bool 不存在静默空值）。⇒ ADR 改用两条**成立**的理由：
   ① 两条路线**重算义务等价**（`TurnProviderAdapter` 包固定 `ILLMProvider&`，切换后照样要重建+重填）；
   ② 能力是**装配期事实**，挂在 per-turn 契约上是概念错位。
2. 「Q2-B 被否」≠「不许碰 `ToolCallContext`」—— Q1 的配对键管线需要给它加一个 string 字段，
   与 Q2-B（塞整个 `ToolCall`）是两回事。⇒ 已在 §二.7.1 显式区分。

**oracle 排除的替代方案（记录以免日后重翻）**：
- Q1-B（join 后聚合器补发事件）：违反单点发射 + `start` 语义变成「执行完才发」，审计价值归零。
- 审批移到主线程统一执行：把「两个都需审批 ⇒ 退化串行」写成结构性复杂度 + 两条执行路径；
  `recursive_mutex` 一行契约即可达到同等效果。
- 线程池替代 jthread-per-call：池化复用会让 per-thread tls（帧栈 / 嵌套栈 / `current_call_`）
  在**无亲缘**调用间泄漏，播种/清理契约比 jthread 复杂一个量级。
- 能力位默认 `true`（乐观 native）：看似「loud > silent」，实则把「宿主忘填」的代价转嫁给**最终用户**
  （每轮报错）；`optional` + fail-fast 把代价留在**装配期**。

---

## 二、oracle 第 2 轮（闭合复核，2026-12-02）

**判定**: REJECT —— 仅 **1 项未闭合**：

| ID | finding | 处置 |
|----|---------|------|
| **A-②** | 撤回「`available_models()` 在撒谎」只落在卷首注 `:26` 与「实现现状」`V8` 行 `:62`，但 **§二.4 决策正文 `:138` 仍是旧表述原文**（无作废标注、无指针）。§二.4 是实施者当**决策正文**读的部分 ⇒ 同一文件两处给出相反指令 | ✅ **已修**：`:138` 就地加「⚠️ 2026-12-02 取证订正（无决策变更）」标注，格式与同文件 `:147-149` 的既有订正一致；并写明「本条仍有效的部分」（能力标签须与真实支持一致 / 按 backend 判定不放 per-request / 不存在运行期自动降级） |

**撤回的根据**（本轮补取证，推翻了本仓库 2026-12-02 上一批的判断）：
`cloud_adapter.cpp:574-588` 已解析响应 `tool_calls`、`:361-372` 已在请求发送 assistant `tool_calls`
（1.2 / `2f89345` 落地）；`llama_adapter_provider.cpp:85-90` 与 `http_adapter.cpp:78-84`
只宣告 `{Chat, Completion}`（**不宣告** `ToolUse`）⇒ **能力表按 backend 今天是诚实的**，
「先修撒谎」**不是** V8 前置。残留只是 **per-model 粒度**（`cloud_adapter.cpp:617`）⇒ 记 refinement。
⇒ 真正的 V8 阻塞改成两条：**无消费者** + **harness 拿不到能力表**（`illm_turn.h:57-65` 单虚函数）。

**第 2 轮同时判定为「合理、非放宽守卫」的一项**：`tools/docs_drift_audit.py` 的
`NON_IMPLEMENTED_SYMBOLS` 新增 `HarnessConfig`。理由：① 该类型**真实存在**
（`pdk/chat_session/src/agent_harness.h:41`），只是落在场景 4 的索引根（`src/`+`include/`）之外
⇒ 不豁免会产生**假阳性**，而假阳性会训练读者忽略审计（守卫真正的死法）；② 与既有
`EXTERNAL_DRIVEN_LOOP` 同类；③ 豁免是**逐符号 + 书面理由 + 退出条件**，不是通用规则
（脚本明确拒绝「排除全大写 token」式做法）；④ 自带 tripwire（「若将来 ADR 谎称其在 src/include 有实现，应移出本集」）。

---

## 三、critic（arch 档，2026-12-02，第 1 轮）

**判定**: 对 ADR-0091 **无 BLOCKER**（唯一 BLOCKER B1 落在 adr-0069 §8.3，见 `adr-0069-d3.md` 四）。

| 项 | 结论 |
|---|---|
| §二.4:138 就地订正 | ✅ critic 确认：「原句保留 + **就地**订正注（明写作废 + 仍有效部分），与「实现现状」V8 行、§二.7.4 三处同向，读者按订正注执行无二义」 |
| §二.7 事实基础 | ✅ critic 只读实测确认：`tool_coordinator.h:90-93` 的 execute 签名确无 `ToolCall`；`tool_coordinator.cpp:57-61` 的 `request_id` 确与 `ToolCall.id` 不同源；`coordinator_backend.h:47` 自构实例 + `:50-51` 串行注释属实 |
| `HarnessConfig` 豁免 | ✅ critic 判定「**合理、非放宽守卫**」（真实符号 / 索引根外 / 逐符号 + 书面理由 + 退出条件 / 自带 tripwire） |
| ADR-0068 同步义务 | ✅ 通过（§七.2 登记义务、不代改，流程自洽） |
| ADR-0051 已接受限制 | ✅ 通过（§二.7.2 是**收紧**而非反转） |
| **NIT** | ⚠️ §二.7.4「§二.6 的『默认 no-op』不适用于纯虚 bool」**压缩过度**，需回读 §二.6 才能解析 |

**NIT 处置**：✅ 已展开为完整表述 ——「§二.6 反对『用默认 no-op 代替纯虚』，其理由是『默认实现会静默返回空声明集』；该理由**不适用于**纯虚 bool，因为纯虚没有默认实现、不存在静默空值。改用以下两条成立的理由……」

**行数遗留**：critic 认定命中 arch SHOULD_FIX「决策陈述被稀释」，但**作者已申报 + 已给下沉路径**
（§二.7.1 / §二.7.2 的落地细节待实施 change 的 design.md 承接）⇒ 按「同一问题只报一次」不重复列条目。

---

## 四、V5/V7/V8 判据的机判化措辞（已写入 §五）

- **V5**：2 个各 200ms 的 sleep 工具同响应返回 ⇒ 批次总耗时 **< 1.5× 单个 sleep**（自校准比值，
  **不用绝对阈值** —— 绝对阈值在 ctest 并行 + CPU 竞争下会漂，AGENTS.md 模式 #7）；
  回填顺序 == 调用顺序；每个 `tool_call_id` 恰好 1 start + 1 end（**按 id 配对，不断言跨调用发射顺序**）；
  `build-tsan` 树 0 warning。
- **V7**：native 路径**所有经执行回路**的 `ToolResult`（含失败/本地拒绝）`meta["protocol"]=="native_tool_call"`；
  fallback `=="free_text"`；F 阶段含 `protocol_stage=="stage_f"` 且**不含** `protocol`；
  capability=true 的 stub 返回 `InvalidRequest` ⇒ 仍标 native + 错误上报 + spy 断言 free_text 解析器**未被调用**。
- **V8**：capable stub ⇒ `TurnRequest.tools` 非空；incapable ⇒ tools 为空且走 free_text 并**成功调用一次工具**；
  能力位未填（`nullopt`）⇒ **run 启动即 fail-fast** 且错误信息含 `available_models`。
