# ADR-0095: ChatSession 默认控制路径收敛与 legacy 隐式 fallback 处置

**日期**: 2026-12-21
**状态**: ✅ Approved（2026-12-21 作者批准（用户裁决）；oracle + critic 审稿及对齐核对见 `.rddf/reviews/loop-decision-package-2026-12-21.md`）
⏳ tracking: shipped（T1 切片归档；T2 默认翻转待 Gate 3）
**作者**: HydraForge Solo Dev（build agent 代拟）
**父决策**: [ADR-0090](adr-0090-turn-loop-ownership-cpp-harness.md)（turn loop 归 harness）、[ADR-0091](adr-0091-native-tool-calling-protocol.md)（能力位 fail-fast）、[ADR-0094](adr-0094-meta-loop-harness-bridge.md)（meta 桥接；2026-12-21 as-built 签批）
**关联文档**: [loop-architecture-2026-12.md](../architecture/loop-architecture-2026-12.md)、[loop-cleanup-plan-2026-12.md](../architecture/loop-cleanup-plan-2026-12.md) `L-C1`/`L-C2`/`L-C9`
**关联 change**: `openspec/changes/archive/2026-12-31-loop-default-path-convergence/`（T1：矩阵+V3 信号+V6 T1 已归档；T2：默认值翻转待 Gate 3 放行）
**AC 映射**: 本文 Verification V1–V7 ↔ 实施 change 的 AC（立项后回填）
**审稿记录**: [.rddf/reviews/loop-decision-package-2026-12-21.md](../../.rddf/reviews/loop-decision-package-2026-12-21.md)
**修订记录**: [ADR-0095 v1.1 amendment](adr-0095-v1-1-amendment-verification-routing-matrix.md)（✅ **Approved**（批准日期 2026-12-27；24h cooling-off 于 2026-12-28 12:50 UTC 到期后**已生效**：已逐字替换本文 §五 V1 的**断言形式**为 4 态路由真值表（126 格）+ 测试字面量常量 `kExpectedDefaultTurnLoop` 驱动缺省格期望，并同步 `objective-loop-runtime-hardening.md` §9.2 Gate 3 条件 2/3 与 §10 切片归属；**D1–D5 决策正文与原签批日 `2026-12-21` 均不变**；**V1 整条闭合仍待阶段 B 翻转 commit**，Gate 3 放行只验矩阵全绿、不预勾）；**2026-12-29 architect 裁决**：V4 ⑥「工具执行中停止 run」确认为协作式可达、根树缺口归补证切片 `loop-harness-tool-cancel-evidence`（V4 保持未勾，D1–D5 与 V1–V3/V5–V7 未动）；详见 V4 行括注与 `.rddf/reviews/adr-0095-v4-tool-cancel-ruling.md`）。审稿记录 `.rddf/reviews/adr-0095-v1-1-amendment-routing-matrix-review.md`（§七 = 生效执行审稿）；**2026-12-31 architect 回填**：V4 改 `[x]`（⑥ 根树补证切片 `loop-harness-tool-cancel-evidence` 已归档闭合，见 V4 行括注；V4 `[x]` ≠ Gate 3 开））

---

## 背景与问题

- 当前 `ChatSession::chat()` 按 `enable_turn_loop && turn_provider_ && harness_` 后者分流：`true` 走 harness（3a），否则走 legacy `loop/run`（3b）；默认 `AgentConfig.enable_turn_loop=false`（`include/agenticdsl/pdk/chat_session.h`、`pdk/chat_session/src/chat_session.cpp`）。
- 结果是：**默认配置实际不是 ADR-0090 的 harness 主循环**；且 `enable_turn_loop=true` 但缺 provider/harness 时**静默落回 legacy**，调用方无法判断真实执行语义。
- `ChatSession::request_stop()` 当前停止 registry 中的 `stop_source`，harness 却使用未与其链接的 `current_token_`（仅在外部 token 可停止时赋值）⇒ 默认切到 harness 会引入**取消回归**（`L-C9`）。`ADR-0094` 的桥接实现已落地，并于 2026-12-21 经作者 as-built 签批（限制条款见该 ADR 状态行）。
- 需要单独裁决的是 **ChatSession 的控制路径默认与 legacy 兼容策略**；不是重开 ADR-0090 的循环归属，也不是决定是否默认暴露 `loop/meta_loop`。

## 决策

### D1 — 默认路径：默认走 harness；`enable_turn_loop=true` 要求 harness

- 默认配置走 **harness turn loop**：实现上把 `AgentConfig.enable_turn_loop` 的**默认值翻为 `true`**（JSON 配置缺省同样按 `true` 解析）；只有在 C++ 字段显式设 `false` 或配置显式写 `"enable_turn_loop": false` 时才进入**显式 legacy 兼容**模式。现有 `bool` 无法区分“未设置”与“显式 false”，本 ADR 不引入 tri-state（`optional<bool>`）语义。
- `enable_turn_loop=true` 时，若缺 provider、缺 harness 实例或能力位未知 ⇒ **fail-fast**，不得因 `use_harness` 条件不满足而静默回退到 `loop/run`。
- 能力位未知沿用 ADR-0091 的 `CapabilityUnknown` 语义，不重新选择 free-text 或 legacy；`max_turns` 用尽仍不是错误（ADR-0090 §2.10）。

### D2 — 弃用边界：只弃用 ChatSession 隐式 fallback，不弃用 direct `loop/run`

- 本次弃用对象是 **ChatSession 在没有显式选择时隐式落到 3b 的行为**；显式 `enable_turn_loop=false` 仍可用，但带可断言的弃用信号与迁移提示。
- 直接调用 `loop/run` 仍是 ADR-0090 支持的**单 turn DSL API**，不整项标 deprecated，也不要求修改描述性 `entry_tool`（ADR-0052/0053/0090 §2.11）。
- 不恢复已退役的 `loop.*` 事件族（ADR-0090 §2.6）；不改 C++ loop class 的 ADR-0089 v1.4 软停用结论。

### D3 — 默认 harness 与默认暴露 meta-loop 分离

- 开启 harness **不等于**默认把 `loop/meta_loop` 暴露给模型；工具暴露集仍由 `AgentConfig.tools` / exposure policy / 宿主配置决定。
- `loop/meta_loop` 作为默认暴露项（尤其 demo/推荐配置）的前提单独列出：ADR-0094 状态处置完成、ADR-0096 的 E1/E2 就绪（provider/cancel/budget/ledger）、ADR-0097 的最小安全闭环（子引擎策略/审批）。在满足前，相关 demo/config 应显式 pin `enable_turn_loop=false` 或从默认工具集移除 `loop/meta_loop`。

### D4 — 切换前置与迁移

- **前置硬条件**：先修 `L-C9`（`request_stop()` 与外部 token 链接到同一取消域）并通过 harness 取消回归测试；再修 `L-C1` 阶段 A（显式 true 缺配置 fail-fast）；最后执行默认翻转（阶段 B）。
- **阶段 B 时间窗**：默认翻转不早于本 ADR 签批后 1 个 Sprint，且阶段 A 观察窗口不少于 5 个工作日（取消/兼容矩阵无回归）；满足全部前置后可翻转，**不需要等待完整 E1/E2**（完整 E1/E2 只在默认暴露 `loop/meta_loop` 时成为前置）。
- 迁移清单必须覆盖：`examples/pdk_chat_demo/config.json`、示例、测试夹具、外部默认配置、依赖 `mock_fallback` 的 legacy 测试；迁移方式见 Verification V6。
- 失败恢复：配置恢复 `enable_turn_loop=false` 即回退到显式 legacy；`fold_turns=false` 已产生的逐 turn 历史不做反向折叠；不回退到已退役事件/C++ class。

### D5 — 不在本 ADR 内的决策

- 不决定 `ITurnProvider`/`ILLMProvider` 双接口与 run 级预算/取消模型（→ ADR-0096）；
- 不决定子引擎策略继承/审批/审计与宿主工具转发（→ ADR-0097）；
- 不决定工具错误信封（→ ADR-0023 amendment）；
- 不决定 deprecated C++ loop 删除/迁移（按 ADR-0089 v1.4 既有轨迹）。

## 选项对比

| 选项 | 结论 | 理由 |
|---|---|---|
| **A. 默认 harness；显式 false 才 legacy；显式 true 缺配置 fail-fast** | ✅ 采纳 | 与 ADR-0090/0091 一致；调用方知道真实路径；迁移有明确开关与回滚 |
| B. 所有运行模式必须显式声明，无默认 | ❌ 否决 | 对现有调用方迁移更生硬；仍有“未声明=失败”的额外样板，且没有解决 ADR-0090 默认叙事 |
| C. 长期保留默认 legacy；harness 仅 opt-in | ❌ 否决 | 继续架空 ADR-0090；两条语义长期并存，观测/审批/预算分歧无法收口 |
| D. 默认 harness 但缺 provider/能力位时静默 fallback legacy | ❌ 否决 | 隐藏真实执行语义，违反 ADR-0091 装配期 fail-fast；与旧问题同类 |
| E. 直接把 `loop/run` 整项标 deprecated | ❌ 否决 | 误伤 ADR-0090 支持的单 turn DSL API；应只弃用 ChatSession 隐式 fallback |

## 后果 / 代价

**正面**
- 默认行为与 ADR-0090 的架构叙事一致；运维/观测/测试不需要为默认路径同时维护两套语义；
- 显式配置错误在装配期/首次 chat 即暴露，减少“看起来成功但走了 legacy”的排障成本。

**负面 / 风险**
- 缺 provider/能力位的旧调用方与测试夹具会在默认翻转后 fail-fast，需要迁移（尤其 mock/legacy fixtures 与 demo config）；
- 取消语义必须先解决 `L-C9`，否则默认翻转会导致用户取消无法停止在途 run；
- 若 demo 默认暴露 `loop/meta_loop`，默认翻转会提前暴露尚未完成的 meta provider/budget/policy 组合 ⇒ D3 明确分离并要求过渡期 pin。

**回滚**
- 配置恢复 `enable_turn_loop=false`；不改事件与 C++ class 退役结论；不恢复 `loop.*` 事件。
- 不因回滚重新引入静默 fallback；回滚后的 legacy 仍是显式模式。

## Verification（可勾选验收判据）

- [ ] **V1 路由兼容矩阵（4 态真值表，126 格）**：开关输入形态 **S1–S7**（S1 = C++ 缺省 `AgentConfig{}`；S2 = JSON **无** `agent` 节；S3 = JSON **空** `agent` 节 `{"agent":{}}`；S4/S5 = 显式 `true`（C++ / JSON）；S6/S7 = 显式 `false`（C++ / JSON））× provider（缺失 / L1 `set_llm_provider` / L3 `set_provider`）× 能力位（缺失 / `true` / `false`）× mock（`agent_cfg.provider == "mock"` ⇒ `mock_fallback="true"`，否则 `"false"`），共 **7 × 3 × 3 × 2 = 126 格**（缺省 S1–S3 共 54 格 + 显式 S4–S7 共 72 格），每格以 spy 断言实际路由属 **4 态**之一：
  - **`kLegacy`** —— 有效开关为 `false`（与 provider/能力位无关）：`loop/run` 记录替身被调 **恰好 1 次**，其 `args["mock_fallback"]` 等于该格期望（mock ⇒ `"true"`，非 mock ⇒ `"false"`），`harness.run.done` == 0。**主判据用 `loop/run` 调用次数**，不得用「provider 未被调用」当 legacy 判据（真实 legacy 在有 L1 时会调 provider）。
  - **`kFailFastNoProvider`** —— 有效开关为 `true` 且 `provider` 缺失：`loop/run` 调用 == 0，`result.success == false` 且 `error_message` 非空且含 `enable_turn_loop`，总线有 `harness.run.error` 且 `payload.data["error_code"] == "ProviderNotConfigured"`，`harness.run.done` == 0（此类**未进** `AgentHarness::run`）。
  - **`kFailFastCapabilityUnknown`** —— 有效开关为 `true`、`provider` ∈ {L1, L3}、`能力位` 缺失：`loop/run` 调用 == 0，底层 provider `generate` 调用数 == 0（能力位预检在首次 provider 调用前），`result.success == false`，总线 `harness.run.error` 的 `payload.data["error_code"] == "CapabilityUnknown"`，`harness.run.done` == 0（此类**已进** `AgentHarness::run`，靠错误码与 provider 计数与上一类区分）。
  - **`kHarnessRun`** —— 有效开关为 `true`、`provider` ∈ {L1, L3}、`能力位` ∈ {`true`, `false`}：`loop/run` 调用 == 0，底层 provider 被调 **≥ 1** 次，`harness.run.done` ≥ 1 且 `result.success == true`。

  **缺省格的期望值由测试内字面量常量 `kExpectedDefaultTurnLoop`（`constexpr bool`，阶段 B 前为 `false`）驱动**；该常量**严禁**由 `AgentConfig{}` 或配置解析结果初始化（否则期望与实参同源，退化为恒真式）。有效开关：S4–S7 取显式值；S1–S3 取 `kExpectedDefaultTurnLoop`。**无遮蔽性**：有效开关为 `false` 的格期望恒为 `kLegacy`，为 `true` 的格期望恒为非 `kLegacy` ⇒ 54 个缺省格在常量翻转时 **100% 改变期望类别**，无任何格被 provider/能力位组合遮蔽。
  另设**独立 DefaultContract 判据**（不依赖矩阵行公式）：把生产三处缺省来源与字面量常量 `kExpectedDefaultTurnLoop` 三方对拍 —— ① S1 `AgentConfig{}.enable_turn_loop`（`chat_session.h:174`）；② S2 `from_json` 空 JSON 对象的 `cfg.agent.enable_turn_loop`（经 `chat_session.cpp:148,157` 绕过 `:167`）；③ S3 `from_json` `{"agent":{}}` 的 `cfg.agent.enable_turn_loop`（`chat_session.cpp:167` 的 `a.value(..., false)` 字面量）。
  **V1 整条闭合（勾选 `[x]`）待阶段 B 翻转 commit**（生产缺省与 `kExpectedDefaultTurnLoop` 同翻 `true`）后；Gate 3 放行只验「126 格矩阵 + V2 + V3 全绿」，**不预勾**。
  **落地位置**：矩阵测试须位于**根 `tests/` 树**（如 `tests/test_pdk_chat_session_route_matrix.cpp`；命中 `tests/CMakeLists.txt:267` 的 `^test_pdk_chat_session` 规则 + GLOB 自动注册为独立 ctest target）；**不得**仅置于 `examples/pdk_chat_demo/tests/`（根 `CMakeLists.txt:7` 默认 `AGENTICDSL_BUILD_EXAMPLES=OFF`，CI 按 `tests`/asan/tsan preset 构建 ⇒ 仅置 examples 树则矩阵在 CI 上不编译不注册 ⇒ Gate 3 会拿「空集绿」放行）。新增 `.cpp` 后必须**重跑顶层 cmake configure**（GLOB 在 configure 期求值）。
  **禁项**：全部用例禁止 `SKIP` / `[.]` / `[!shouldfail]` / `must_realllm` 标签；每格用非中止的 `CHECK` 并拼显式格坐标字符串（组号 + provider + 能力位 + mock），每组末尾核对实际执行格数 == 18（DefaultContract 核对 3 条缺省断言全执行），防循环 0 次空转假绿。
- [ ] **V2 显式 true fail-fast**：`enable_turn_loop=true` 且缺 provider/harness 时不调用 `loop/run`，返回可诊断错误；能力位缺失沿用 `CapabilityUnknown` 语义。
- [ ] **V3 显式 legacy 与 direct API**：`enable_turn_loop=false` 有可断言的弃用信号并可用；直接 `loop/run` 单 turn API 仍可用且未被标整项 deprecated；`entry_tool` 描述不改。
- [x] **V4 取消（`L-C9` 前置）**（**2026-12-31 architect 终态回填**：⑥ 根树补证已由具名纯测试切片 `loop-harness-tool-cancel-evidence` 在 Gate 3 放行评审前闭合 —— 落地 commit `0d784162`（根树 `tests/test_pdk_chat_session_cancel_domain.cpp` +2 条 `[lc9][v4][cancel][tool]` 用例 + 共享 helper `tests/test_helpers/lc9_cancel_domain.h` 的 `run_tool_cancel_case`/`assert_tool_cancel_case`）；验收报告 `.rddf/reviews/loop-harness-tool-cancel-evidence-verify.md`（`ctest -LE must_realllm` 402/402、`--repeat until-fail:20` 20/20、TSan 0 race）；归档 `openspec/changes/archive/2026-12-30-loop-harness-tool-cancel-evidence/`；**V4 `[x]` ≠ Gate 3 开**：四条件仍须逐条同时满足，不解除 demo pin、不授权提前翻默认值。以下为 2026-12-29 复核记录（其中 ⑥ 的「尚缺」已由上述切片闭合）：① provider 中 `request_stop()`、② 外部 `chat(token)`、③ `dispose()` 生效（含二次 `dispose()` 幂等、事件各 1）、④ 取消后无残留注册项、⑤ 重复取消幂等已证 ⇒ 根树 `tests/test_pdk_chat_session_cancel_domain.cpp` 用例①–④ + `tests/test_helpers/lc9_cancel_domain.h`（实现 commit `a3a53ebe`，验收报告 `.rddf/reviews/loop-harness-cancel-domain-evidence-verify.md` §一/§二；`--repeat until-fail:20` 与 `-LE must_realllm` 全绿）；⑥ 「工具执行中停止 run」经 2026-12-29 architect 裁决确认为**可达（协作式取消）**，不移出、不设 future tracker：token 经 `RunScope.cancel_token` → `ToolCallContext.cancel_token` 贯通（`pdk/chat_session/src/chat_session.cpp:830,944`、`pdk/chat_session/src/agent_harness.cpp:860`、`include/agenticdsl/tools/tool_call_executor.h:401,432`），工具返回后由下一 turn 检查点停止 run（`agent_harness.cpp:399-407`）；已有 `tests/test_chat_session_llm_scope.cpp:168-214,388-435`（机制与 `request_stop` worker 取消）及 examples 树 `test_meta_loop_bridge.cpp:1295-1352,1744-1797`（端到端）佐证，但根 `tests/` 默认门禁内尚缺「工具执行中外部 `chat(token)`」用例与工具中用例的 run 级取消断言 ⇒ 归属具名纯测试补证切片 `loop-harness-tool-cancel-evidence`（零生产改动），在 **Gate 3 放行评审前**闭合后本条方可改 `[x]`；边界：本条「工具执行中停止 run」为协作式语义，不承诺抢占不配合 `ctx.cancel_token` 的工具线程，测试在 `max_turns` 留有下一 turn 余量下断言（`agent_harness.cpp:387` 的 `max_turns` 判定先于 `:399` 取消检查，末轮同时触顶的优先级属 `max_turns` 既有语义边界，不属 L-C9 回归豁免也不在本条偷改））：`request_stop()` 与外部 `chat(token)` 均能在 harness 的 provider 调用/工具执行中停止 run；`dispose()` 同样生效；取消后无残留注册项。
- [ ] **V5 不变量**：`max_turns` 用尽非错误；native/free-text 选择服从 ADR-0091；退役 `loop.*` 事件族按 ADR-0090 V9 pattern（`grep -rn "loop\.turn\|loop\.decision\|loop\.done\|loop\.error" src/ pdk/ examples/`）为 0；`fold_turns` 默认与既有会话语义保持。
- [ ] **V6 迁移与构建**：迁移清单中全部 demo/示例/夹具/外部默认配置；legacy 依赖显式化；PDK 独立仓构建验证通过；文档同步（`chat_session.h` 注释、README、架构文档）。
- [ ] **V7 暴露分离**：默认 harness 不自动暴露 `loop/meta_loop`；demo/推荐配置在满足 ADR-0094 状态处置 + ADR-0096 E1/E2 + ADR-0097 最小闭环前保持显式禁用或 pin。

## 实施约束与后续

- 实施顺序：`L-C9` 取消修复（先）→ 阶段 A 显式 true fail-fast → 兼容矩阵与迁移 → 阶段 B 默认翻转；（v1.1 注）本条「兼容矩阵与迁移」在阶段 B 前指：兼容矩阵骨架（由 `kExpectedDefaultTurnLoop` 驱动缺省格期望）与 V3 信号落地全绿，以及 V6 的 Gate 3 前迁移准备项（清单 T1 行、显式 pin、legacy 依赖显式化、独立仓构建验证）完成；依赖新默认值的文档 / 注释 / 启动文案与 T2 夹具收尾随阶段 B 翻转 commit 同批完成。
- 默认翻转与 meta-loop 默认暴露分开排期；不得把 `L-C1` 与 `L-C3`/事件改造捆成同一 change；
- 关系声明：本 ADR **不修订** ADR-0090 的循环归属；如与 ADR-0090 §2.1「必须提供运行时开关」存在口径差异，按「开关默认值与显式模式」解释；如后续需要改归属，另立 ADR。
