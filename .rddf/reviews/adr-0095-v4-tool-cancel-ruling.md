# ADR-0095 V4「工具执行中停止 run」不可达子项裁决记录（architect · 2026-12-29）

> **裁决者**: architect（HydraForge Solo Dev 单人开发模式下由 agent 代拟）
> **触发**: ADR-0095 v1.1 amendment AC-13 生效后的收尾治理项 —— V4 取消域证据切片已归档，但其验收报告
> 把 V4 的「在 harness **工具执行中**停止 run」判为**不可达** ⇒ V4 整条无法闭合 ⇒ Gate 3 条件②
> （「取消无回归（ADR-0095 V4 证据）」）被卡。
> **输入**: ① `.rddf/reviews/loop-harness-cancel-domain-evidence-verify.md` §一「V4 逐子项 → 证据行映射表」（第 5 行标「❌ 不可达」）
> ② `.rddf/improvements/loop-harness-cancel-domain-evidence.md` AC-V4-12（禁止以该不完整报告为唯一输入回填 V4 `[x]`）
> ③ oracle 咨询/审查（会话 `ses_d42621d07ffejVVsjkuhTR3k8Y`）**判定: REJECT**（否决原 A/B/C 三选项，采纳方案 D）
> ④ 本记录落盘前的**代码链路实测抽查**（见 §二，6 处锚点全部吻合）

---

## 一、裁决结论

**采纳方案 D：保留 V4 原判据句（一个字不改）+ 纠正「不可达」误判 + 具名纯测试补证切片闭合根树缺口后再勾 `[x]`。**

- **否决 A（移出到 future tracker）**：其前提「当前不可达」被代码链路与既有测试**直接证伪**（§二）；移出还会把**可达**的取消回归面从默认 CI 机械门禁降级为「无机械守卫」的人读 tracker（ADR-0096 v1.1 自认该缺口，`:168`），在阶段 B 默认翻转前豁免工具阶段取消回归 ⇒ **降低** D4 / `L-C9` 已签批强度；且改 V4 Verification 条目须走 **v1.2 amendment + 作者批准 + 24h cooling-off**，architect 无权代落。
- **否决 B（限定为「不可达」）**：同样改判据含义、同样需 v1.2 程序；且把**事实错误**的「不可达」留在读者第一眼，易被读成「实现有不可修复缺陷」或「V4 未闭合」，与已勾 `[x]` 的 ADR-0096 V2「工具中已闭合」表面冲突。
- **否决 C（改 `IToolExecutionBackend::execute` 收 `stop_token`）**：其技术前提错误 —— 取消 token **已经**经 `ToolCallContext.cancel_token` 抵达工具（3 参重载 + 默认 registry 路径，§二）；给 2 参纯虚签名加形参是**不必要的破坏性改动**（该接口自述 additive 兼容契约，`tool_execution_backend.h:33-39`），换不来增量能力，却让 Gate 3 条件② 被无谓的生产改造与重新观察拖住。
- **D 的边界**：不改生产代码、不改 V4 判据原句、不改 D1–D5 / V1–V3 / V5–V7、不碰 Gate 3 四条件文本、不碰 T1 / T2 与 demo pin。**本次只回填 V4 的证据状态括注，V4 保持 `[ ]`。**

## 二、根因：「不可达」是误判 —— 代码链路与既有测试（6 处锚点，architect 本轮实测）

| 环节 | 锚点 | 实测 |
|---|---|---|
| 取消源同一 | `pdk/chat_session/src/chat_session.cpp:692-701`（`request_stop()` 停 registry 中的 source）；`:710-715`（`dispose()` 第一步即 `request_stop()`）；`:837-844`（外部 `chat(token)` 经 `stop_callback` 桥接同一 `source->request_stop()`） | 三条取消入口同源 |
| token 进 run scope | `chat_session.cpp:830`（`run_scope.cancel_token = source->get_token();`） | ✅ 实测吻合 |
| run scope 进 harness | `chat_session.cpp:943-944`（`harness_->run(..., turn_token, &run_scope, run_ledger)`） | ✅ 实测吻合 |
| run scope 进工具 | `pdk/chat_session/src/agent_harness.cpp:860`（`scope != nullptr ? scope->cancel_token : std::stop_token{}` 传入 `execute_tool_calls`）；`include/agenticdsl/tools/tool_call_executor.h:401,432`（两条路径均 `tool_ctx.cancel_token = cx.cancel_token`）；`:631,653`（executor 收 `cancel_token`） | ✅ 实测吻合 |
| backend 接口 | `include/agenticdsl/tools/tool_execution_backend.h:31-39` —— 2 参纯虚 + **3 参 additive 重载**（默认委托 2 参 ⇒ 既有实现零改动） | ✅ 实测吻合 |
| 停止 run 的检查点 | `agent_harness.cpp:398-407` —— 工具批次返回后循环顶部 `if (token.stop_requested()) { out.ok=false; out.stop_reason="cancelled"; emit("harness.run.error", {"error_code","Cancelled"}); return out; }`（不发 `harness.run.done`） | ✅ 实测吻合 |

**既有测试（说明「无对象可断言」不成立）**：
- 根 `tests/` 树：`tests/test_chat_session_llm_scope.cpp:168-214`（`RunScope.cancel_token` 透传到工具 `ctx.cancel_token`）、`:388-435`（`request_stop()` 取消并行在途 tool workers）——**未**断言 `result.stop_reason` / `harness.run.error` / `result.success`。
- examples 树（CI 默认不构建）：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1295-1352`（`request_stop()` 在工具中取消，端到端断言）、`:1744-1797`（外部 `chat(token)` 在工具中取消）。

⇒ **结论**：工具执行中停止 run = **协作式可达**（token 贯通 + 工具返回后由下一 turn 检查点以 `cancelled` 停止 run）；真实残余边界 = **根 `tests/` 默认门禁内缺「工具执行中外部 `chat(token)`」用例 + 工具中用例的 run 级取消断言** ⇒ 属 ADR-0096 v1.1 的「**可测必测（补测试）+ 跨切片具名归属**」，**不是**「不可达移出」。

## 三、本案真实边界（不得反向 overclaim）

- **协作式 ≠ 抢占**：不抢占不配合 `ctx.cancel_token` 的工具执行体（`src/common/tools/registry.cpp:221-224` 的非 contextual 工具退回 `call_tool(name, args)` 拿不到 `ctx`；`tool_call_executor.h:657-660,681-686` 的认领循环两次认领之间不查 `cancel_token`）。
- **检查点顺序**：`agent_harness.cpp:387-396` 的 `out.turns >= max_turns` 判定**先于** `:399` 的取消检查 ⇒ 工具批次恰为第 `max_turns` 轮时表现为 `max_turns` 而非 `cancelled`；这属 `max_turns` 既有语义边界（V5/D1「`max_turns` 用尽非错误」），**不属** L-C9 回归豁免，也不在本裁决偷改。
- **工具批次返回后到下一圈检查之间**仍会执行 `tool.after_call` 与发 `harness.turn.end`（`agent_harness.cpp:895-959`）。

## 四、选项对比（可直接作 ADR 选项表行）

| 选项 | 结论 | 理由（带锚点） |
|---|---|---|
| **D. 保留 V4 原判据句 + 纠正「不可达」误判 + 具名纯测试补证切片闭合根树缺口后勾 `[x]`** | ✅ **采纳** | token 经 `RunScope.cancel_token` → `ToolCallContext.cancel_token` 与 `:399` 检查点已可达且部分已测（`chat_session.cpp:830,944`、`agent_harness.cpp:860,399-407`、`test_meta_loop_bridge.cpp:1295,1744`、`test_chat_session_llm_scope.cpp:388`）；缺的只是根树 CI 门禁内的外部 token 工具中用例与 run 级断言 ⇒ ADR-0096 v1.1「可测必测 + 具名归属」（`:35-37`）。零生产改动、不降低 `L-C9`/D4 强度、不降低机械门禁强度（补证用例直接进根树 target） |
| **A. 移出「工具执行中停止 run」到 future tracker，V4 按移出后范围勾 `[x]`** | ❌ 否决 | 前提被证伪（§二）；违反 ADR-0096 v1.1 D1「不可达须证据、不得由窄路径推及同族」（`:48`）；把可达回归从 CI 机械守卫降级为无人读 tracker（`:168`）；须 v1.2 amendment + 作者批准 + cooling-off |
| **B. 保留原文加括注「工具执行中取消当前不可达，不构成本条闭合前置」** | ❌ 否决 | 同改判据含义、同样需 v1.2 程序；把事实错误的「不可达」放在第一眼；与 ADR-0096 V2 已勾「工具中」表面冲突 |
| **C. 另立生产改动：`IToolExecutionBackend::execute` 收 `stop_token` + harness 工具执行后检查点** | ❌ 否决（作为 V4 前置与现技术方案） | token 已经 `ToolCallContext.cancel_token` 抵达工具（3 参重载 + 默认 registry 路径）；改 2 参纯虚签名是破坏性且无增量能力；「工具返回后检查点」若真要做只是 `agent_harness.cpp:864` 局部几行，不依赖 backend 接口变更；按 C 推进则 V4 保持 `[ ]`、条件②继续被卡，且新生产改动扰动阶段 A 观察基线 |

**另排除的变体**：仅凭现有跨树证据 + 代码追踪就立即勾 V4 `[x]`（不补根树用例）—— 会让条件② 拿到「非默认 CI 门禁 + 断言不全」的证据；把工具中取消塞进 T1 / 把取消检查点塞进 T2 —— 范围蔓延与翻转 commit 纯净性冲突；改写已归档验收报告 / 已归档 improvement 的「不可达」历史行使其看似从未误判 —— 篡改审计链（正确做法 = 本记录 + 当前生效文档与 append-only 台账追加纠正指针）。

## 五、本次落盘（architect 写集内）

| 落点 | 内容 |
|---|---|
| `docs/adr/adr-0095-default-loop-path-convergence.md:96` | V4 行追加**证据状态括注**（保持 `- [ ]`；冒号后原判据句**逐字节不变**）⇒ 记录 5 个已证子项、⑥「工具执行中」经本裁决确认为**可达（协作式取消）**、根树证据缺口归属具名补证切片 `loop-harness-tool-cancel-evidence`、协作式语义边界与 `max_turns` 优先级边界 |
| `docs/adr/adr-0095-default-loop-path-convergence.md:12` | 头部「修订记录」行追加**纯记录注**（不重置原签批日 `2026-12-21`、不改状态行） |
| `.rddf/reviews/adr-0095-v4-tool-cancel-ruling.md` | 本记录 |

**不得触碰**：ADR-0095 的 D1–D5、选项对比原表、状态行、V1（v1.1 已生效的 126 格矩阵）、V2/V3/V5/V6/V7；objective 的 Gate 3 四条件正文与 Gate 4 三项前置；demo 既有 pin；objective §11 历史台账行（只准 append）；已归档的验收报告与已归档 improvement 的历史事实段。

## 六、后续动作（本次不做）

1. **objective 两处「不可达」误述的订正** ⇒ **planner / `rdd-planner` 域**（objective `owner: rdd-planner`，architect 的临时扩权已在 `c5fb7a3e` 收回）：① `.rddf/roadmap/objectives/objective-loop-runtime-hardening.md` §10「V4 取消域证据」条末尾追加纠正指针注（不改写原句历史表述）；② §11 append-only 台账末尾追加一行（记录本裁决纠正「不可达」误判、V4 保持 `[ ]` 待补证）。**时序约束**：①② 两项订正须在 **Gate 3 放行评审前**落盘（与补证切片同批或更早）；未落则 Gate 3 放行评审视为材料不全 —— 否则评审现场会同时读到 objective `:168`「⚠ 已登记的不可达项…移出/限定」（该两个备选已被本裁决否决）与 ADR-0095 `:96`「确认为可达」⇒ 矛盾在评审时点复活。**逐字文本见下（planner 可直接粘贴）**：

   ① §10「V4 取消域证据」条末尾追加：
   > **2026-12-29 architect 裁决订正**：本条「工具执行中不可达」系只查 2 参 `execute` 与工具前检查点所致的误判 —— `ToolCallContext.cancel_token` 与 `:399` 检查点已使协作式工具中取消**可达**；V4 不移出、不设 future tracker，根树证据缺口归具名补证切片 `loop-harness-tool-cancel-evidence`，见 `.rddf/reviews/adr-0095-v4-tool-cancel-ruling.md`。

   ② §11 append-only 台账末尾追加（**只追加，不改任何旧行**）：
   > | sprint-2026-12 | governance | **ADR-0095 V4「工具执行中停止 run」不可达误判纠正（architect 裁决 2026-12-29）**：实测 6 处锚点证实取消 token 经 `RunScope.cancel_token` → `ToolCallContext.cancel_token` 贯通至工具、工具批次返回后由 `agent_harness.cpp:398-407` 检查点以 `cancelled` 停止 run ⇒ 该子项**可达（协作式取消）**，原「不可达」判定作废；V4 **不移出、不设 future tracker**，保留判据句并登记「根树证据缺口归 `loop-harness-tool-cancel-evidence`」，V4 保持 `[ ]` 待补证；裁决记录 `.rddf/reviews/adr-0095-v4-tool-cancel-ruling.md`（含 4 行选项对比表与后续动作） | ① 纠正误判（oracle REJECT A/B/C + 采纳方案 D）；② 客观依据 = 代码链路实测 + `tests/test_chat_session_llm_scope.cpp:388`（根树）与 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1295,1744`（examples 树）既有测试；③ 不改 ADR-0095 D1–D5 / V1–V3 / V5–V7 / Gate 3 四条件文本 / demo pin |

2. **具名补证切片 `loop-harness-tool-cancel-evidence`**（planner/builder 后续执行；按 Gate 5 独立 improvement + change + commit）：
   - 范围严格限定 `tests/test_pdk_chat_session_cancel_domain.cpp`（**新增 2 条 TEST_CASE**：工具中 `request_stop()`、工具中外部 `chat(token)`）+ `tests/test_helpers/lc9_cancel_domain.h`（**新增并列断言函数**，不动现有 4 用例断言 ⇒ 保住跨树单源与 examples 薄壳不动）+ 新验收报告与台账登记；**不改** CMake（自动挂上既有 `test_pdk_chat_session_cancel_domain` target）、**零生产改动**。
   - AC 至少锁：① 2 条新用例在根 `build-test` 注册存在（`AGENTICDSL_BUILD_EXAMPLES=OFF` 亦然）；② 6 组断言全过（工具侧观测到取消、`result.success == false`、`stop_reason == "cancelled"`、`harness.run.error` 的 `error_code == "Cancelled"` 计数 1、`harness.run.done == 0`、工具后轮 provider `generate` 调用数不增、`loop/run` spy == 0、`active_count()` 回基线）；③ 阻塞工具用 `condition_variable` + `std::stop_callback` 唤醒，**禁** `sleep_for` 轮询（不照抄 `test_meta_loop_bridge.cpp:1310`）；④ `agent.max_turns` 留有下一 turn 余量（≥4）以避开 §三 的 `max_turns` 优先级边界；⑤ 禁 `SKIP` / `[.]` / `[!shouldfail]` / `must_realllm`；⑥ `--repeat until-fail:20` 无 flake；⑦ 全量 `ctest --test-dir build-test -LE must_realllm` 绿；⑧ `git diff -- <生产路径前缀>` 为空。
3. **补证验收通过后的 V4 终态回填**（architect）：V4 行改 `[x]` + 填入实测的补证 commit 与报告路径；并提醒 verifier：**V4 `[x]` ≠ Gate 3 开**（四条件仍须同时满足：① Sprint 窗口 ② 5 工作日窗口 + V4 证据 + 条件 3 同一矩阵 target 持续全绿 ③ V1 矩阵在 `kExpectedDefaultTurnLoop` 当前值下全绿 + V2/V3 全绿 ④ T1 迁移清单 + 独立仓构建通过），且**不授权**解除 demo pin 或提前翻默认值。
4. **若将来**确需为「非配合工具执行体中止 / 末轮取消优先级」登记 future tracker，触发条件必须写成**可观察的代码/契约变化**（如 `AgentHarness::run` 新增位于 `max_turns` 判定之前、且在工具批次返回后 `tool.after_call` / `harness.turn.end` 之前生效的取消检查点；或 `IToolExecutionBackend` 契约新增「取消请求可中止在途工具执行体」的强制语义）—— **不得**以「以后需要时」或「加 `stop_token` 形参」作触发器（3 参重载已存在，改形参既不准确又破坏 additive 契约）。**本次不落该 future tracker**（对可达项挂 future tracker 反而违反「禁止无归属挂起」，ADR-0096 v1.1 `:47`）。
5. **若作者**希望把「协作式」写进 V4 **规范判据句**本身 ⇒ 须另立 **ADR-0095 v1.2 amendment**（开 GitHub issue 附 Self-Review Checklist → 作者批准 + 24h cooling-off → 同一原子 commit 落地 + 同步 `docs/README.md` / `relationships.md` / `active-status.md`；走临时精确 `arch_paths` 扩权 → 同 commit 落地 → 下一 commit 收回）。**oracle / architect 均不得代作者翻 Approved**（`adr-0095-v1-1-amendment-verification-routing-matrix.md:197-198`）。

---

## 七、审稿结论与逐条 finding 处置（2026-12-29）

### 7.1 oracle（会话 `ses_d42621d07ffejVVsjkuhTR3k8Y`）

**判定: REJECT** —— 原 A（移出 future tracker）/ B（限定为不可达）/ C（改 `IToolExecutionBackend::execute` 收 `stop_token`）**三选项全否决**，
采纳**方案 D**（保留判据句 + 纠正误判 + 具名纯测试补证切片）。oracle 并给出 V4「第一步」逐字回填文本（本次采用）与
「第二步」文本（补证通过后改 `[x]`）、future tracker 触发条件的写法原则、补证切片 AC 要点、不得触碰清单。
其「A/B/C 否决理由」已逐字进入本记录 §四 的选项对比表。

### 7.2 critic（会话 `ses_d42549ca7ffeLBj71fKDzb13RZ`，`review_profile: arch`）

**APPROVE_WITH_CONDITIONS / mergeable: yes / scope_exceeded: false / BLOCKER 0**。

**独立验证基础（critic 自述，未全信 architect 自报）**：`git diff` 全量核对（3 文件 4 行改动）；
V4 判据句与旧文**逐字节比对**一致且 checkbox 保持 `- [ ]`；「可达」事实反转的 6 处锚点**独立抽查**（含 `registry.cpp:221-224`
非 contextual 工具退回 `call_tool` 无 ctx）；**误判叙事核实** —— 已归档报告 `:18` 引用 `agent_harness.cpp:795-804`（工具执行**前**
补一次取消检查）而漏了循环顶部 `:399`（工具批次返回后必经）⇒ 确系不完备抽样；引用判据源核对（ADR-0096 `:103-104`
V3/V4 已 `[x]`、v1.1 `:35-37`/`:47`/`:48`/`:168`/`:177`、amendment `:197-198`、objective `:168`/`:215`）。

**focus 三问结论**：① 事实反转在 ADR 正文内成立；与**已归档**验收报告 / improvement / objective 的「不可达」并存**不构成**
「文档内对同一决策自相矛盾」（对象角色不同：后者是 append-only 历史审计记录；本记录 §四明禁改写历史行、采用「纠正指针」模式，
与仓内先例 objective `:203` 同型）⇒ 跨文档滞后属**已登记的待订正状态**（§六.1 交 planner），不是无人认领的矛盾；
「协作式可达」+「根树证据未闭合」并存的措辞不会读成 V4 已闭合（明写「部分已证、暂保持未勾」+ checkbox 未勾）也不会读成不可达；
② 两条边界（协作式不抢占不配合工具 / `max_turns` 优先级）**足够**，且与代码实测及 V5/D1 自洽；③ **明确判定**：写入
「⑥ 确认为可达」**不需要** v1.2 amendment / 作者批准 / cooling-off —— 触发该程序的条件是**改规范判据句**（本次判据句逐字节不变），
「可达/不可达」属判据**可满足性**的事实认定 ⇒ 落 ADR-0096 v1.1 三分类中「可测必测 + 跨切片具名归属」的默认治理路径
（仓内先例：ADR-0096 V2 `:102` 的「2026-12-23 补证」证据括注即以此形态加入、未走 amendment）。

### 7.3 逐条 finding 处置（2 SHOULD_FIX + 1 NIT）

| # | finding | 处置 |
|---|---|---|
| SHOULD_FIX 1 | §六.1 的 objective 两处订正**无时序约束** ⇒ 若补证先闭合而 objective 订正未落，Gate 3 放行评审现场会同时读到 objective `:168`「不可达…移出/限定」（该两备选已被本裁决否决）与 ADR-0095 `:96`「可达」⇒ 矛盾在评审时点复活 | **已修**：§六.1 首句后加「**时序约束**：①② 两项订正须在 **Gate 3 放行评审前**落盘（与补证切片同批或更早）；未落则 Gate 3 放行评审视为材料不全」 |
| SHOULD_FIX 2 | ADR-0095 `:12` **元数据头膨胀**（~450 字符的 2026-12-29 注与 `:96` 括注、本记录三处重复承载同一裁决细节） | **已修**：`:12` 压缩为指针句「**2026-12-29 architect 裁决**：V4 ⑥「工具执行中停止 run」确认为协作式可达、根树缺口归补证切片 `loop-harness-tool-cancel-evidence`（V4 保持未勾，D1–D5 与 V1–V3/V5–V7 未动）；详见 V4 行括注与 `.rddf/reviews/adr-0095-v4-tool-cancel-ruling.md`」；根因叙述 / 边界 / 切片名只留在 `:96` 括注与本记录 |
| NIT 1 | 本记录 §三 第三条边界（工具批次返回后到下一圈检查之间仍执行 `tool.after_call` 与发 `harness.turn.end`，`agent_harness.cpp:895-959`）未进 ADR 括注 | **不改**（可选补强）：本记录 §三已承载，补证切片 AC 已覆盖相关断言，ADR 括注不因此增重 |

### 7.4 验证与补验

- 门禁四件套（`adr_lint` / `check_adr_status_parity` / `docs_drift_audit` / `doc_metrics`）落盘后复跑 **rc=0** ✓；`git diff --stat` 显示
  ADR-0094 仅 `:4` 一行、`grep -c "pending E2"` = 0；V4 行经自检确认仍为 `- [ ]` 且冒号后判据句逐字节不变。零代码改动 ⇒ 无需重跑业务测试。
- **architect 补验 critic 列为「未逐行验证」的 4 处锚点**（全部吻合）：`chat_session.cpp:692-701`（`request_stop()` 解析 source 并
  `source->request_stop()`）、`:710-715`（`dispose()` 第一步即 `request_stop()`）、`:837-844`（外部 token 经 `stop_callback`
  桥接**同一个** `source->request_stop()` ⇒ 三条取消入口同源）、`tool_call_executor.h:432`（`tool_ctx.cancel_token = cx.cancel_token`）/
  `:631`（`std::stop_token cancel_token = {}`）/`:653`（传入执行调用）✓。
- 补证切片落地后的复跑项（critic 验证建议）：`ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --output-on-failure`
  + `ctest --test-dir build-test -LE must_realllm` 全绿；`git diff -- src/ pdk/ include/` 为空（补证切片 AC⑧）；Gate 3 放行评审时核对
  objective `:168`/`:215` 是否已带纠正指针注（对应 §六.1 的时序约束）。
