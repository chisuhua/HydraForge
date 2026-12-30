# loop-default-path-convergence

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: runtime | **类型**: runtime
**主题**: ADR-0095 阶段 B：兼容矩阵（V1 四态真值表）+ V3 弃用信号 + V6 迁移清单 + 默认值翻转（Gate 3 前 T1 / Gate 3 后 T2）
**Baseline items**: （无）
**架构依据**: [ADR-0095](../../docs/adr/adr-0095-default-loop-path-convergence.md)（✅ Approved 2026-12-21；D1–D5 / V1–V7 为本提案依据；**V1 断言形式待 ADR-0095 v1.1 amendment（🔍 Proposed，`docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md`）批准后生效**）+ [ADR-0095 v1.1 amendment](../../docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md)（🔍 Proposed，2026-12-27 起草；oracle APPROVE 方案 D，审稿 `.rddf/reviews/adr-0095-v1-1-amendment-routing-matrix-review.md`；**作者批准 + 24h cooling-off 前不得生效正文替换、不得改生产默认值、不得先落测试代码**）（**2026-12-29 注**：已 `✅ Approved` 并于 2026-12-28 生效，见 Status）+ [ADR-0090](../../docs/adr/adr-0090-turn-loop-ownership-cpp-harness.md)（turn loop 归 harness）+ [ADR-0091](../../docs/adr/adr-0091-native-tool-calling-protocol.md)（能力位 fail-fast / `CapabilityUnknown`）+ [ADR-0094](../../docs/adr/adr-0094-meta-loop-harness-bridge.md)（meta-loop 默认暴露分离，Gate 4 议题）+ [ADR-0098](../../docs/adr/adr-0098-global-approval-default-tighten.md) / [ADR-0099](../../docs/adr/adr-0099-loop-parent-policy-propagation-channel.md)（Gate 4 技术前置，已 SHIPPED）；objective：[objective-loop-runtime-hardening](../roadmap/objectives/objective-loop-runtime-hardening.md)（Gate 3 四条件、Gate 4 已开、§10 本条目）
**delta**: added loop-default-path-convergence
**语义要求**: `enable_turn_loop` 缺省/显式取值 × provider（缺失/L1/L3）× 能力位（缺失/true/false）× mock/real 的路由结果 | 观测到的路由**必须**落入 4 态之一（`kLegacy` / `kFailFastNoProvider` / `kFailFastCapabilityUnknown` / `kHarnessRun`），且与有效开关值的真值表逐格相等；**不得**只判二态“走 harness 还是 legacy”（`provider=缺失` 与 `能力位缺失` 在两态下均不可判） | 任一组合 | 126 格路由矩阵用例运行后 | 每格归入且仅归入 4 态之一（未归类计数 == 0），且与有效开关值的真值表逐格相等
**语义要求**: 缺省格期望 | 驱动缺省路由的常量**必须**是测试内字面量 `constexpr bool kExpectedDefaultTurnLoop`（阶段 B 前 `false`），**严禁**由 `AgentConfig{}` 或 `ChatConfig::from_json` 结果初始化（否则期望与实参同源退化为恒真式）；并须有独立 DefaultContract 用例对拍生产三处缺省来源（`chat_session.h:174` / `chat_session.cpp:148,157` 绕过 `:167` / `chat_session.cpp:167`） | 缺省格的期望值判定 | DefaultContract 用例运行时 | 常量与三处生产缺省源四处相等（常量为字面量）
**语义要求**: 有效开关为 `false` 的 `chat()` | 每次调用**必须**产生可断言的弃用信号且 legacy 路径仍可用；信号判据**按有效值是否为 `false`**（不按「调用方是否显式传了 false」，因 D1 `bool` 不区分未设置与显式 false）；有效值为 `true` 时**不得**发该信号 | 有效开关为 `false` 的 `chat()` 调用 | `chat()` 返回并 drain 后 | 总线出现弃用信号 1 次且不改 `success`/`error_message`/`error_code`/路由；有效值为 `true` 时 0 次
**语义要求**: 阶段 B 翻转 | **必须**在**同一 commit** 翻转三处（`chat_session.h:174` + `chat_session.cpp:167` + 测试常量 `kExpectedDefaultTurnLoop`）并回填 V6/V7 证据后才勾 ADR-0095 V1 `[x]`；**不得**在 Gate 3 放行前翻转任一生产默认值 | 默认值翻转动作 | T2 切片提交时 | 三处同 commit 一致翻转且 V1 才 `[x]`；T1 的 diff 不含这些默认值

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-31：ADR-0095 v1.1 amendment T1 切片归档 —— 实现 commit `ad28f094`（根树 `tests/test_pdk_chat_session_route_matrix.cpp`：126 格四态路由矩阵 + `kExpectedDefaultTurnLoop=false` 字面量 + DefaultContract 四处对拍 + V3 弃用信号断言，3 cases / 509 assertions；V3 信号 `chat.turn_loop.deprecated` 在 `harness_requested==false` 时发总线事件 + `docs/adr/adr-0068` Appendix A 登记；V6 T1 前置：`examples/pdk_chat_demo/config.json` pin `enable_turn_loop:false` + 42 个 C 类构造点显式 pin + `docs/architecture/loop-default-path-v6-migration-list.md` 机读清单；EXP-1..4b 实测 54/36/18/90/45 格失败）；验收报告 `.rddf/reviews/loop-default-path-convergence-verify.md`（15/15 AC 机判 + 403/403 `-LE must_realllm` + no-examples 构建）；归档 `openspec/changes/archive/2026-12-31-loop-default-path-convergence/` + `openspec/specs/loop-default-path-convergence/spec.md`；**T2（翻转三处默认值 + ADR-0095 V1 `[x]` + V6 收尾）不在本次范围，Gate 3 放行后另切片**）

## metis 结论（2026-12-27 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 交付物不是“写一批测试”而是一组**可证伪的翻转判据机器**：`kExpectedDefaultTurnLoop` 字面量 + DefaultContract 三方对拍 + 5 个判别力实验必须证明“改变默认值时矩阵确实会变红、且变得恰到好处”，否则 Gate 3 条件 ③ 的“全绿”是空集绿/恒真绿；第二个未说出口的交付物是**解环的流程约定**（T0/T1/T2 切片 + objective 同步），属于处理方案性质的质量项 | AC-1/2/3/4/8/9 把“证据机器”拆成可机判件；AC-11/12/13 锁切片边界与零生产语义变更；DefaultContract **独立存在**（不与矩阵互相校验） |
| 隐藏意图（与 objective 字面冲突） | objective 原 `§10`“只筹备不提前实施”与 `§11` 台账“不得实施兼容矩阵测试”与 oracle“Gate 3 前可实施切片”直接矛盾；且“在此之前”指向不明 | 本提案显式采用 **T0/T1/T2** 三阶段：T0=批准前仅文本/issue/行表设计（零测试/零生产代码）；T1=批准生效后、Gate 3 放行前可实施切片（矩阵+V3 信号+V6 前置+EXP）；T2=Gate 3 放行后仅翻转 3 处常量+V6 收尾。**objective §10「阶段 B 筹备」条目已在 2026-12-27 台账同批次订正为 T0/T1/T2 口径**；amendment 批准生效时须再同步 §9.2 条件 2/3（逐字替换块已在 amendment D-A5 给出） |
| 歧义（P0） | ① “126 格”的粒度未定义（126 TEST_CASE 不可维护；裸 for 循环失败无定位）② `mock/real` 未定义 ③ 四态观测面未定型（只看 `loop/run` 调用数无法区分 `kFailFastNoProvider` vs `kFailFastCapabilityUnknown`，`ChatResult.error_code` 两者均为空串）④ `kLegacy` 未断言 `loop/run` 实参真值表 ⇒ EXP-4b 无法产生 45 格失败 ⑤ V3 弃用信号三选一未定 ⑥ T2 归属未定 | ① 表驱动 126 行 + `assert_route(cell)` + 每格 `CAPTURE(cell_id)`（形如 `S3/L1/CapMissing/mock`），按维度计数断言 ② `mock/real` = `AgentConfig.provider` 字符串是否为 `"mock"`，与真实 LLM 无关；`real` = 非 `"mock"` 字面量（如 `"deepseek"`）+ 脚本化假 provider，**不带** `[realllm]`/`must_realllm` ③ 三元组判据 `(loop_run_calls, provider_generate_calls, harness.run.*.error_code)` + 4 态真值表（见 AC-3）④ `kLegacy` 必断言 `args["mock_fallback"] == (provider=="mock"?"true":"false")` ⑤ 采用**总线事件**（日志/stderr 在 `ctest -j` 下不可断言；返回字段动 `ChatResult` 语义且 `error_code` 已被 fail-fast 空串占用），触发条件=**有效值为 `false`**，每次 chat 1 次 ⑥ 同一 improvement、两切片（T1 / T2），T2 不在本次实施范围但边界写死 |
| 歧义（P1） | ⑦ “三处来源”枚举粒度 ⑧ V6 前置/收尾切法未落清单 ⑨ V1 复选框何时/谁勾 ⑩ `registry==nullptr` 格 ⑪ capability true/false 同态 | ⑦ DefaultContract 断言**四处相等**：常量 == `AgentConfig{}.enable_turn_loop` == `from_json(无 agent).agent.enable_turn_loop` == `from_json(空 agent).agent.enable_turn_loop`，且常量为字面量 ⑧ AC-7 给“路径/当前来源/处置/阶段/机判”表 ⑨ V1 `[x]` 仅 T2 完成后由 architect 回填，本 change **不勾** ⑩ `registry==nullptr` **不入** 126 格（`chat_session.cpp:1033` 无空指针检查会崩溃默认态格；且 `if(registry)` 才建 harness）；若覆盖，单立 `TEST_CASE` 且仅测 `eff=true` fail-fast（记为第 5 态，不入 4 态穷尽性）⑪ cap true/false 在 RouteClass 维度同态（都 `kHarnessRun`），其区分靠 `TurnRequest` 形状（非本矩阵 RouteClass 断言）；保留是为固定“翻转后不改语义”回归面 |
| AI slop 风险 | “实现兼容矩阵测试，确保默认路径收敛”式空话；126 个 TEST_CASE 复制粘贴；裸 for 循环无 `CAPTURE`；把 Gate 4/V7/meta_loop 暴露/tri-state 顺手带入；顺手改生产默认值；新立 ADR 而非按 amendment 路径 | AC 全部绑定文件路径/计数/失败格数/退出码；矩阵形式强制表驱动+CAPTURE（AC-1）；“不在本提案范围”硬清单（AC-13）；T1 零生产语义变更（AC-11，`git diff` 不触 `chat_session.h:174` / `chat_session.cpp:167`） |
| 缺失的验收标准 | 缺：CI 注册与重 configure；126 格覆盖与分维计数；4 态三元组判据；DefaultContract；5 个判别力实验（含精确失败格数）；V3 信号 schema；V6 前置迁移清单；门禁与 SKIP/[.] 禁令；T1 零生产语义变更；切片边界与 amendment 依赖；回滚；objective 引文锚点（行号会漂移） | AC-1..AC-15（见下）逐条补齐；并写明“AC 编号仅为本提案内索引，落 ADR 时以 ADR-0095 V1–V7 / amendment V-A1..V-A7 为准” |
| 边界情况 | provider 缺失 + 能力位缺失同发；`registry==nullptr`；`provider=="mock"` 字面量不注入 `turn_provider_`；`compaction_enabled`/`session_manager` 污染计数；`finish_reason="length"` 触发截断重跑；跨格状态泄漏；两条 fail-fast 路径 `ChatResult.error_code` 为空串；真 LLM 不可作离线前置；总线并行时序；cap true/false 同态；mock/real 在 legacy 下桩必须记录实参；`set_model_capabilities(std::nullopt)` 等价未调用；既有显式 pin 测试 | 全部写入“边界与夹具约束”（见下）并映射到 AC-1/3/4/5/8/10/15 |
| 建议修改 | P0 6 条 / P1 6 条 / P2 4 条（见 metis 原文，已折叠进 AC 与边界段） | 本提案按 P0 全采纳、P1 全采纳；P2-13/14/15/16 采纳为 AC-14/AC-15 与“不在范围”/回滚段 |

## Why

**现状事实（可复核，2026-12-27）**：

- **Gate 3 未开**（objective §9.2）：条件 ① 时间窗未到（ADR-0095 签批 2026-12-21）；② 阶段 A 观察窗未满 5 工作日（`19313ef9` 2026-12-21，工作日 12/22、23、24、25、**12/28** 计满）且 ADR-0095 V4 取消证据未勾；③ **兼容矩阵 V1/V2/V3 未绿且存在循环依赖**（见下）；④ V6 迁移清单未做（`examples/pdk_chat_demo/config.json` 无 `enable_turn_loop` 键，靠 C++ 默认值隐式兜底）。
- **Gate 4 技术前置已全部闭合**（objective §9.2 2026-12-27 状态行）：ADR-0099（R1）/ ADR-0098（R2）/ ADR-0094 / ADR-0096 E1/E1.5/E2 均已 SHIPPED 且有归档证据 ⇒ Gate 4 **开**；但 Gate 4 开 **≠** 允许翻转 `enable_turn_loop` 默认值（那是 Gate 3）。
- **循环依赖（oracle 2026-12-27 裁决）**：ADR-0095 V1（`:82`）写死“缺省与 `true` 走 harness，显式 `false` 走 legacy”，而当前三处缺省均为 `false`（`chat_session.h:174`、`chat_session.cpp:167`、`from_json` 无 `agent` 节时走 `:148,157` → `:174`）⇒ 按字面实现矩阵在翻转前必红；且 V1 的二态断言在 `provider=缺失` / `能力位缺失` 两类格上**翻转后也为假**（前者走 `chat_session.cpp:889-904` ChatSession fail-fast，既不进 harness 也不调 `loop/run`；后者走 `agent_harness.cpp:335-345` `CapabilityUnknown`，provider `generate` 计数为 0）。同时 `ChatResult.error_code` 在两条 fail-fast 路径均为空串（唯一赋值 `chat_session.cpp:968`），`harness.run.error` 两条路径都会发。
- **V3 未落地**：`loop-cleanup-plan-2026-12.md:102` 明写“显式 false 弃用信号尚未实施”；代码无该信号。D1 `bool` 不区分“未设置”与“显式 false” ⇒ 信号断言须按**有效值是否为 `false`**写。
- **V6 未落地**：无迁移清单；demo `config.json` 无 `enable_turn_loop` 键；迁移清单与条件 ④ 存在同型时序张力（翻转前改 `chat_session.h` 注释会与代码矛盾）⇒ 须拆“前置迁移项 / 随翻转收尾项”。
- **本 improvement 的载体此前不存在**：`.rddf/improvements/loop-default-path-convergence.md` 无（2026-12-27 实测）⇒ A/B 两项无处挂载。

## What Changes

### T0（批准前，筹备；零测试代码、零生产代码）

- 起草 ADR-0095 v1.1 amendment 同步文本（已起草：`docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md` 🔍 Proposed）+ 审稿记录（`.rddf/reviews/adr-0095-v1-1-amendment-routing-matrix-review.md`）+ objective 台账/状态订正（已落盘）。
- 设计 126 行矩阵表（cell_id / S1–S7 / provider / capability / mock / 期望 RouteClass / 断言三元组）与 V6 迁移清单草稿（仅文本文档，不落测试代码）—— **已落盘**：见本文件末「T0 筹备产物（设计稿 · 批准前冻结）」（126 格行表 + V6 分类口径与清单）。
- 开 GitHub issue + Self-Review Checklist，请作者一次性签批 5 项（V1 四态真值表与字面量常量口径 / V1 `[x]` 推迟到阶段 B / objective §9.2 条件 2+3 同步文本 / §10「阶段 B 筹备」条目拆 T0/T1/T2 / **原签批日 2026-12-21 不变**）。

### T1（amendment 批准 + 24h cooling-off 后，Gate 3 放行前）—— 本提案的主要实施切片

- 新增 `tests/test_pdk_chat_session_route_matrix.cpp`（**根 `tests/` 树**）：126 格路由矩阵 + 独立 DefaultContract 用例；四态真值表；字面量常量 `kExpectedDefaultTurnLoop=false`；记录型 `loop/run` 桩；隔离 fixture。
- 实施 V3 `false` 分支弃用信号（总线事件；触发条件=有效值为 `false`；不改 `success/error_message/error_code`；不复活 `loop.*`）。
- 落 V6 **不依赖新默认值**的迁移前置项（显式 pin / 清单）。
- 跑 5 个判别力实验（EXP-1..4b），存档命令与报告，恢复后 `git diff` 干净。
- 同步 ADR-0095 `:82` V1 逐字替换 + `:92` 注 + objective §9.2 条件 2/3 + §10 切片归属 + `loop-cleanup-plan-2026-12.md:101` + **D-A7(a) A/B 逐字替换 + D-A7(c) 实施顺序注追加 + objective 旧 Gate 4 状态行替换与警示行失效标注**（**同一原子动作内**，批准后）。

### T2（Gate 3 四条件满足后）—— 仅边界声明，不在本次实施

- 同一 commit 翻转三处：`chat_session.h:174` + `chat_session.cpp:167` + 测试常量 `kExpectedDefaultTurnLoop` → `true`；V6 收尾（注释/README/架构文档）；回填 V6/V7 证据并勾 ADR-0095 V1 `[x]`；commit 带 `[Reverse Indicator]` 五字段。

### 不在本提案范围（硬边界）

- T2 的三处常量翻转与 V1 勾选（Gate 3 放行后另切片/另 commit）。
- Gate 4 相关：默认暴露 `loop/meta_loop`（ADR-0095 V7 / D3）、demo `tools` 列表变更、ADR-0094/0096/0097/0098/0099 语义。
- tri-state `enable_turn_loop` 设计（ADR-0095 D1 已否决）。
- `registry==nullptr` 纳入 126 格主循环（见边界 #2）。
- 真实 LLM 接入矩阵（离线确定性矩阵，不带 `[realllm]`）。
- 新增公共 API（若 V3 信号需要新增公共头/类型 ⇒ 先回 architect 裁决并附 ABI 判定；当前方案选总线事件，预期零公共头增量）。

## 边界与夹具约束（必须遵守）

- **隔离 fixture（每格新建）**：`persist_dir=""`；`session_manager=nullptr`；`compaction_enabled=false`；`load_context_files=false`；`include_project_scope=false`；`resource_roots` 空；`tools`/registry 仅注册 `demo/echo` + 记录型 `loop/run` 桩；脚本化 provider 返回 `stop_reason="stop"`（非 `"length"`，避免 `chat_session.cpp:947-955` 截断重跑翻倍计数）且 `kHarnessRun` 断言 `requests.size() == 1`。
- **禁止跨格复用 `ChatSession`**（`set_provider`/`set_llm_provider`/`set_model_capabilities` 为 per-session 状态，会污染“provider 缺失”格）。
- **观测面**：`kLegacy` 主判据 = `loop/run` 桩被调次数 == 1 且 `args["mock_fallback"]` 真值表正确（`== (provider=="mock"?"true":"false")`）+ `harness.run.done == 0`；**不得**用 “provider 未被调用” 当 legacy 判据（真实 legacy 在有 L1 时会调 provider）。两条 fail-fast 的错误码从总线 `harness.run.error` 的 `payload.data["error_code"]` 读，**不得**读 `ChatResult.error_code`（两条路径上均为空串，唯一赋值 `chat_session.cpp:968`）。总线断言须在 drain 后进行（若使用 `InMemoryBus`），**禁 `sleep`**。
- **`registry==nullptr` 不入 126 格**：`chat_session.cpp:423-424` 仅在 registry 非空时建 harness；`:1033` 直接 `registry->call_tool` 无空指针检查 ⇒ 默认态格会崩溃。若覆盖，单立 `TEST_CASE` 且仅测 `eff=true` fail-fast。
- **provider 缺失 + 能力位缺失** ⇒ 期望 `kFailFastNoProvider`（`:886-904` 先于 harness 能力位预检短路）。
- **cap true/false 同态**（RouteClass 都是 `kHarnessRun`）；保留维度用于固定“翻转后不改语义”回归面，不宣称它们在 RouteClass 上可区分。

## 关键场景

1. **DefaultContract（常量与三处缺省源四方对拍）**：`constexpr bool kExpectedDefaultTurnLoop = false`（字面量，非由 `AgentConfig{}` 或 `from_json` 初始化）== `AgentConfig{}.enable_turn_loop`（S1，`chat_session.h:174`）== `ChatConfig::from_json(无 agent 节).agent.enable_turn_loop`（S2）== `ChatConfig::from_json({"agent":{}}).agent.enable_turn_loop`（S3，`chat_session.cpp:167`）—— 任一漂移即 FAIL。
2. **126 格路由矩阵（每格新建隔离 fixture）**：7 开关形态 S1–S7 × 3 provider（NoProvider / L1 `set_llm_provider` / L3 `set_provider`）× 3 能力位（CapMissing / CapTrue / CapFalse）× 2 mock（`agent_cfg.provider=="mock"` / 非 mock）；每格唯一 `cell_id`（如 `S3/L1/CapMissing/mock`）+ 非中止 `CHECK` + `CAPTURE`；按 T1 基线期望 (`kExpectedDefaultTurnLoop=false`) 归类为 `kLegacy` / `kFailFastNoProvider` / `kFailFastCapabilityUnknown` / `kHarnessRun` 四态之一（`kLegacy` = `loop/run` 调 1 次 + `args["mock_fallback"]` 真值表匹配 + `harness.run.done==0`；两条 fail-fast 从总线 `harness.run.error` 的 error_code 判，**不读** `ChatResult.error_code`）；分维计数（S 各 18 / provider 各 42 / 能力位各 42 / mock 各 63 / 总 126）与「循环 0 次即失败」守卫。
3. **V3 `false` 分支弃用信号**：有效开关（`agent_cfg.enable_turn_loop`）为 `false` 时每次 `chat()` 发一条可断言总线弃用信号（topic + payload schema 固定）；有效值为 `true` 时不发；信号**不改变** `success` / `error_message` / `error_code` / 路由，也不复活 `loop.*` 主题。T1 基线（缺省 false）下缺省格与显式 false 格都带信号 = 预期（断言按「有效值是否为 false」写）。
4. **V6 T1 前置迁移项**：`examples/pdk_chat_demo/config.json` 显式 pin `"enable_turn_loop": false`（键存在且值为 false）；已显式 pin 的既有测试仅登记；**不改** `chat_session.h:174` / `chat_session.cpp:167` 默认值（T2 才改），不把任何文档/注释改写为「默认 true」。
5. **判别力实验 EXP-1..4b（记录命令 + 失败格数 + `cell_id` 列表；恢复后 `git diff` 干净）**：EXP-1 常量翻 `true` ⇒ 54 格失败；EXP-2 仅 `chat_session.h:174` 翻 `true` ⇒ 36 格；EXP-3 仅 `chat_session.cpp:167` 翻 `true` ⇒ 18 格；EXP-4a `harness_requested` 恒 `true` ⇒ 90 格；EXP-4b `mock_fallback` 恒 `"true"` ⇒ 45 格。任一不符 ⇒ 本切片不得报通过。
6. **T2 边界（不在本切片）**：默认值翻转（三处常量同 commit）+ ADR-0095 V1 勾选 + V6 文档/注释收尾 —— 全部留给 Gate 3 放行后的 T2 切片，本切片 `git diff` 不触碰默认值与 ADR-0095 D1–D5 正文。

## Acceptance Criteria

- [ ] **AC-1（落点与注册）**：新增 `tests/test_pdk_chat_session_route_matrix.cpp`（根 `tests/`，命中 `tests/CMakeLists.txt:267` 的 `^test_pdk_chat_session` 规则 + GLOB 自动注册）。`cmake --build build-test -j4` 后 `ctest --test-dir build-test -N | grep -c "test_pdk_chat_session_route_matrix"` **== 1**；在 `AGENTICDSL_BUILD_EXAMPLES=OFF` 的干净顶层构建目录下该 target 仍存在并通过。**新增 .cpp 后已重跑顶层 cmake configure**（证据写入报告）。
- [ ] **AC-2（126 格覆盖 + 分维计数）**：表驱动 **126 行**（7 开关形态 S1–S7 × 3 provider × 3 能力位 × 2 mock）；S1–S3 共 54，S4–S7 共 72；每格有稳定 `cell_id`（如 `S3/L1/CapMissing/mock`）且唯一（去重后 126）；每格用非中止 `CHECK` + `CAPTURE(cell_id)`；每组末尾断言实际执行格数 == 18，DefaultContract 断言 3 条全执行；**循环 0 次即失败**。
- [ ] **AC-3（4 态真值表）**：每格归类且仅归类为 `kLegacy` / `kFailFastNoProvider` / `kFailFastCapabilityUnknown` / `kHarnessRun`；未归类计数 == 0。判据三元组：`kLegacy` = `loop/run` 调 1 次 + `args["mock_fallback"]` 匹配 + `harness.run.done==0`；`kFailFastNoProvider` = `loop/run` 0 次 + `result.success==false` + `error_message` 非空含 `enable_turn_loop` + 总线 `harness.run.error.error_code==ProviderNotConfigured` + `harness.run.done==0`；`kFailFastCapabilityUnknown` = `loop/run` 0 次 + provider generate 调 0 次 + `result.success==false` + 总线 `harness.run.error.error_code==CapabilityUnknown` + `harness.run.done==0`；`kHarnessRun` = `loop/run` 0 次 + provider generate ≥1 + `harness.run.done≥1` + `result.success==true`。**禁止**用 `ChatResult.error_code` 断言 fail-fast 错误码；**禁止**用 “provider 未被调用” 判 legacy。
- [ ] **AC-4（字面量常量 + DefaultContract 三方对拍）**：测试内声明 `constexpr bool kExpectedDefaultTurnLoop = false;`（字面量，**不得**由 `AgentConfig{}` 或 `from_json` 结果初始化）；独立 `TEST_CASE("DefaultContract ...")` 断言该常量 == `AgentConfig{}.enable_turn_loop`（S1，`chat_session.h:174`）== `ChatConfig::from_json(<无 agent 节>).agent.enable_turn_loop`（S2，经 `:148,157` 绕过 `:167`）== `ChatConfig::from_json(<空 agent 节>).agent.enable_turn_loop`（S3，`:167`）——四处相等，任一漂移即失败。
- [ ] **AC-5（5 个判别力实验，失败集合/数量逐一相符）**：在 `kExpectedDefaultTurnLoop=false` 基线上各**只临时改一处**并记录命令+报告（Catch2 XML/JUnit 的 `failures` 计数 + 按 `cell_id` 列表）；恢复后 `git diff` 为空。期望：**EXP-1** 仅改常量为 `true` ⇒ 恰 **54** 格失败（S1/S2/S3 各 18，S4–S7 0）；**EXP-2** 仅改 `chat_session.h:174` 为 `true` ⇒ 恰 **36** 格失败（S1+S2，S3 仍 0）；**EXP-3** 仅改 `chat_session.cpp:167` 为 `true` ⇒ 恰 **18** 格失败（仅 S3）；**EXP-4a** 仅把 `chat_session.cpp:886` 的 `harness_requested` 恒置 `true` ⇒ 恰 **90** 格失败（S1/S2/S3/S6/S7，S4/S5 0）；**EXP-4b** 仅把 `chat_session.cpp:1031` 的 `mock_fallback` 恒置 `"true"` ⇒ 恰 **45** 格失败（5 形态 × 3 provider × 3 能力位 × 非 mock 1 = 45）。任一不符 ⇒ 本切片不得报通过。
- [ ] **AC-6（V3 `false` 分支弃用信号）**：有效开关为 `false` 的 `chat()` 发出可断言弃用信号（总线事件；topic 与 payload schema 在实现中固定并在测试中按名断言）；有效开关为 `true` 时不发；信号**不改变** `success` / `error_message` / `error_code` / 路由；**不复活** `loop.*` 主题。判据按“**有效值是否为 `false`**”写（兼容 D1 `bool` 不区分未设置/显式 false）。翻转前缺省 false 与显式 false 均发信号 = 预期行为（测试按“有效值”断言，不按“调用方是否显式传参”断言）。
- [ ] **AC-7（V6 前置迁移清单）**：提交一份机读清单（表：路径 / 当前来源 / 处置 / 阶段 T1|T2 / 机判方式），至少覆盖 `examples/pdk_chat_demo/config.json`（无 `enable_turn_loop` 键 ⇒ T1 显式 pin `false`）、`tests/test_pdk_chat_session_compaction.cpp`（已显式 `false`，标记“已 pin，无需改”）、`tests/test_pdk_chat_session_transcript.cpp`（同）、`chat_session.h:172` 注释（T2）、`README`/架构文档（T2）。T1 行不得包含“把默认值改为 true”的动作；**T1 的 C 类行只允许「显式 pin 当前有效值（`false`）」一种处置**，不得以「提前改为期待新默认值 `true`」充当 T1 处置（否则翻转前测试变红）；凡改为依赖或期待新默认值的夹具收尾**一律改标 T2**（清单草稿中此类行须先改标 T2 再实施）。
- [ ] **AC-8（门禁绿 + 无豁免）**：`ctest --test-dir build-test -LE must_realllm --output-on-failure` exit 0；矩阵 binary 无 `SKIP` / `[!mayfail]` / `[.]` / `[realllm]` / `must_realllm` 标签；`-N` 可见该 target。
- [ ] **AC-9（T1 零生产语义变更）**：T1 切片的 `git diff` **不修改** `include/agenticdsl/pdk/chat_session.h:174` 的默认值、**不修改** `pdk/chat_session/src/chat_session.cpp:167` 的默认值、**不修改** ADR-0095 D1–D5 正文；amendment 保持 🔍 Proposed（除非作者本人明确批准）。
- [ ] **AC-10（切片边界与依赖声明）**：proposal/design 顶部写明“依赖 ADR-0095 v1.1 amendment 由 🔍 Proposed → ✅ Approved（作者批准）+ 24h cooling-off 到期后方可实施 T1；未批准前仅允许 T0 筹备”；T2（翻转 3 处常量 + V1 `[x]` + V6 收尾）明确列为**不在本次实施**。
- [ ] **AC-11（回滚）**：T1 为纯增量（新增测试 + 信号实现 + 清单文档），单 commit revert 后 `ctest --test-dir build-test -LE must_realllm --output-on-failure` 全绿。
- [ ] **AC-12（V6 文档时序无矛盾）**：T1 不把 `chat_session.h` 注释/README/架构文档改写为“默认 true”；此类改写仅出现在 T2 翻转 commit。
- [ ] **AC-13（amendment 同步原子性，批准后执行）**：amendment 状态翻牌 + ADR-0095 V1 逐字替换 + `:92` 注 + objective §9.2 条件 2/3 + §10 切片归属 + `loop-cleanup-plan-2026-12.md:101` + **D-A7(a) A/B 逐字替换 + D-A7(c) 实施顺序注追加 + objective 旧 Gate 4 状态行替换与警示行失效标注**在**同一原子动作**内完成；`python3 tools/adr_lint.py` / `python3 tools/check_adr_status_parity.py` / `python3 tools/doc_metrics.py` 通过，且 `docs/active-status.md` 按实测输出同步（不手填计数）；**原签批日 2026-12-21 不变**。
- [ ] **AC-14（证据落盘）**：判别力实验报告（命令/期望失败集/实测/恢复后 `git diff --stat` 为空）落 `.rddf/reviews/` 或 change 内 `experiments.md`；矩阵行表（126 行）随测试源码入库（表驱动静态数组）。
- [ ] **AC-15（行号不作锚点）**：本提案与后续 amendment/issue 正文引用 objective/源码位置时使用**逐字引文锚点**或稳定标题/符号名，不把易漂移行号作为唯一定位（行号仅作“撰写时快照”可括注，但不得作为机判/验收唯一依据）。

## Capabilities

- Gate 3 条件 ③ 从“字面不可满足（翻转后判据当翻转前前置）”变为**可机判且翻转前后皆绿**的四态矩阵。
- 翻转动作具备**可证伪**护栏：改常量/漏改任一默认源/旁路路由开关/空转 mock_fallback 都会产生**精确数量**的失败。
- V3 “显式 false 弃用信号”从缺失变为有守卫，且判据不依赖 tri-state。
- V6 迁移从“无清单”变为可逐行勾选的 T1/T2 清单，解开“change 归属二次互锁”。

## Impact

- **改动面**（T1 预期）：`tests/test_pdk_chat_session_route_matrix.cpp`（新增）；`pdk/chat_session/src/chat_session.cpp`（V3 弃用信号，局部）；可能的 `tests/CMakeLists.txt`（通常不需，GLOB 自动拾取；仅当需显式标签/分组时才动）；V6 清单/迁移文档；amendment/ADR/objective/loop-cleanup-plan 同步（批准后原子动作）。**不改** `chat_session.h:174` / `chat_session.cpp:167` 默认值（T2 才改）。
- **风险**：① 126 格 × 断言 = 较大测试体积（用表驱动+helper 控制）；② `kFailFastCapabilityUnknown` 格需 provider spy 观测“generate 调用数==0”（L1 经 `TurnProviderAdapter` 同步调 `generate`，L3 看 spy）—— 夹具要对齐现有 harness 测试写法；③ 总线 drain 时序；④ V3 信号 topic 命名若与既有契约冲突需 architect 确认（但不复活 `loop.*`）。缓解：EXP-1..4b 作为强制判别力门；T1 零生产默认值变更。
- **估时**：T0 0.5 人日（已基本完成起草）；T1 1.5–2.5 人日（矩阵+信号+清单+实验+报告）；T2 0.5 人日（翻转+收尾+回填）。总计 2.5–3.5 人日（不含 24h cooling-off 等待）。
- **依赖**：ADR-0095 v1.1 amendment **作者批准 + 24h cooling-off**（T1 硬前置）；Gate 3 条件 1/2 自然到期（T2 前置）；Gate 3 条件 4 的 V6 前置项由本提案 T1 承接；无代码前置缺口（阶段 A 已落地）。**阻塞声明**：amendment 未批准/未满 cooling-off ⇒ 仅 T0，禁止 T1/T2。

## 与相邻提案的边界

- `objective-loop-runtime-hardening` / Gate 4（已开）：本提案**不**改变“默认暴露 `loop/meta_loop`”的裁决与 V7。
- `dslengine-default-auto-approve-tighten` / `loop-parent-policy-propagation-channel`：已 SHIPPED，仅作为 Gate 4 前置证据引用，不改其语义。
- ADR-0094 D4/D6（pending E2 头行陈述过时）：属 architect 回填扫尾，不在本提案。
- ADR-0023 v1.1（V1–V5 未勾 + 陈旧指针）：属 architect 回填扫尾，不在本提案。

## architect 待办（非本提案实施项，但阻塞链上）

1. 按 `.rddf/reviews/adr-0095-v1-1-amendment-routing-matrix-review.md` §四 清单开 issue + 请作者签批 5 项；
2. 批准后同一原子动作生效 ADR-0095 `:82`/`:92` + objective §9.2 条件 2/3 + §10 切片归属 + `loop-cleanup-plan-2026-12.md:101` + 跑 adr_lint/check_adr_status_parity/doc_metrics 并按实测同步 `docs/active-status.md`；
3. 单独回填 ADR-0023 v1.1（AC-10 已给出逐字替换文本）与 ADR-0094 `:4` 头行。

## T0 筹备产物（设计稿 · 批准前冻结）

> 口径：本节是 T0（批准前筹备）的**设计稿**，**不含测试代码、不含生产代码**；内容与
> [ADR-0095 v1.1 amendment](../../docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md)
> D-A2 的四态真值表逐条一致（126 格）。T1 实施时须把「126 格行表」逐行转写为
> `tests/test_pdk_chat_session_route_matrix.cpp` 的表驱动静态数组（AC-14），`cell_id` 字面量不变
> ⇒ 文档与代码可逐格对照。

### 维度定义

| 维度 | 取值 | 代号 |
|---|---|---|
| 开关形态 S | C++ 缺省 `AgentConfig{}` / JSON 无 `agent` 节 / JSON 空 `agent` 节 `{"agent":{}}` / C++ 显式 `true` / JSON 显式 `true` / C++ 显式 `false` / JSON 显式 `false` | S1 / S2 / S3 / S4 / S5 / S6 / S7 |
| provider | 缺失 / L1 `set_llm_provider` / L3 `set_provider` | NoProvider / L1 / L3 |
| 能力位 | 缺失 / `true` / `false` | CapMissing / CapTrue / CapFalse |
| mock | `agent_cfg.provider == "mock"` ⇒ `mock_fallback="true"` / 否则 `"false"` | mock / real |

**有效开关**：S4/S5 = `true`；S6/S7 = `false`；S1/S2/S3 = `kExpectedDefaultTurnLoop`（阶段 B 前 `false`）。

**断言三元组代号**（断言字段全表见 AC-3）：

| 代号 | 断言 |
|---|---|
| `L` | `loop/run` 调用 == 1、`harness.run.done` == 0、`args["mock_fallback"]` == 该格期望（mock ⇒ `"true"`，real ⇒ `"false"`） |
| `FNP` | `loop/run` == 0、provider `generate` == 0、`harness.run.done` == 0、总线 `harness.run.error` 的 `payload.data["error_code"] == "ProviderNotConfigured"`、`success == false` |
| `FCU` | `loop/run` == 0、provider `generate` == 0、`harness.run.done` == 0、总线 `harness.run.error` 的 `payload.data["error_code"] == "CapabilityUnknown"`、`success == false` |
| `HR` | `loop/run` == 0、provider `generate` ≥ 1、`harness.run.done` ≥ 1、`success == true` |

### 126 格行表（设计稿）

| cell_id | S | provider | 能力位 | mock | 期望(常量=false · T1 基线) | 期望(常量=true · T2 翻转后) | 三元组 |
|---|---|---|---|---|---|---|---|
| `S1/NoProvider/CapMissing/mock` | S1 | NoProvider | CapMissing | mock | kLegacy | kFailFastNoProvider | L |
| `S1/NoProvider/CapMissing/real` | S1 | NoProvider | CapMissing | real | kLegacy | kFailFastNoProvider | L |
| `S1/NoProvider/CapTrue/mock` | S1 | NoProvider | CapTrue | mock | kLegacy | kFailFastNoProvider | L |
| `S1/NoProvider/CapTrue/real` | S1 | NoProvider | CapTrue | real | kLegacy | kFailFastNoProvider | L |
| `S1/NoProvider/CapFalse/mock` | S1 | NoProvider | CapFalse | mock | kLegacy | kFailFastNoProvider | L |
| `S1/NoProvider/CapFalse/real` | S1 | NoProvider | CapFalse | real | kLegacy | kFailFastNoProvider | L |
| `S1/L1/CapMissing/mock` | S1 | L1 | CapMissing | mock | kLegacy | kFailFastCapabilityUnknown | L |
| `S1/L1/CapMissing/real` | S1 | L1 | CapMissing | real | kLegacy | kFailFastCapabilityUnknown | L |
| `S1/L1/CapTrue/mock` | S1 | L1 | CapTrue | mock | kLegacy | kHarnessRun | L |
| `S1/L1/CapTrue/real` | S1 | L1 | CapTrue | real | kLegacy | kHarnessRun | L |
| `S1/L1/CapFalse/mock` | S1 | L1 | CapFalse | mock | kLegacy | kHarnessRun | L |
| `S1/L1/CapFalse/real` | S1 | L1 | CapFalse | real | kLegacy | kHarnessRun | L |
| `S1/L3/CapMissing/mock` | S1 | L3 | CapMissing | mock | kLegacy | kFailFastCapabilityUnknown | L |
| `S1/L3/CapMissing/real` | S1 | L3 | CapMissing | real | kLegacy | kFailFastCapabilityUnknown | L |
| `S1/L3/CapTrue/mock` | S1 | L3 | CapTrue | mock | kLegacy | kHarnessRun | L |
| `S1/L3/CapTrue/real` | S1 | L3 | CapTrue | real | kLegacy | kHarnessRun | L |
| `S1/L3/CapFalse/mock` | S1 | L3 | CapFalse | mock | kLegacy | kHarnessRun | L |
| `S1/L3/CapFalse/real` | S1 | L3 | CapFalse | real | kLegacy | kHarnessRun | L |
| `S2/NoProvider/CapMissing/mock` | S2 | NoProvider | CapMissing | mock | kLegacy | kFailFastNoProvider | L |
| `S2/NoProvider/CapMissing/real` | S2 | NoProvider | CapMissing | real | kLegacy | kFailFastNoProvider | L |
| `S2/NoProvider/CapTrue/mock` | S2 | NoProvider | CapTrue | mock | kLegacy | kFailFastNoProvider | L |
| `S2/NoProvider/CapTrue/real` | S2 | NoProvider | CapTrue | real | kLegacy | kFailFastNoProvider | L |
| `S2/NoProvider/CapFalse/mock` | S2 | NoProvider | CapFalse | mock | kLegacy | kFailFastNoProvider | L |
| `S2/NoProvider/CapFalse/real` | S2 | NoProvider | CapFalse | real | kLegacy | kFailFastNoProvider | L |
| `S2/L1/CapMissing/mock` | S2 | L1 | CapMissing | mock | kLegacy | kFailFastCapabilityUnknown | L |
| `S2/L1/CapMissing/real` | S2 | L1 | CapMissing | real | kLegacy | kFailFastCapabilityUnknown | L |
| `S2/L1/CapTrue/mock` | S2 | L1 | CapTrue | mock | kLegacy | kHarnessRun | L |
| `S2/L1/CapTrue/real` | S2 | L1 | CapTrue | real | kLegacy | kHarnessRun | L |
| `S2/L1/CapFalse/mock` | S2 | L1 | CapFalse | mock | kLegacy | kHarnessRun | L |
| `S2/L1/CapFalse/real` | S2 | L1 | CapFalse | real | kLegacy | kHarnessRun | L |
| `S2/L3/CapMissing/mock` | S2 | L3 | CapMissing | mock | kLegacy | kFailFastCapabilityUnknown | L |
| `S2/L3/CapMissing/real` | S2 | L3 | CapMissing | real | kLegacy | kFailFastCapabilityUnknown | L |
| `S2/L3/CapTrue/mock` | S2 | L3 | CapTrue | mock | kLegacy | kHarnessRun | L |
| `S2/L3/CapTrue/real` | S2 | L3 | CapTrue | real | kLegacy | kHarnessRun | L |
| `S2/L3/CapFalse/mock` | S2 | L3 | CapFalse | mock | kLegacy | kHarnessRun | L |
| `S2/L3/CapFalse/real` | S2 | L3 | CapFalse | real | kLegacy | kHarnessRun | L |
| `S3/NoProvider/CapMissing/mock` | S3 | NoProvider | CapMissing | mock | kLegacy | kFailFastNoProvider | L |
| `S3/NoProvider/CapMissing/real` | S3 | NoProvider | CapMissing | real | kLegacy | kFailFastNoProvider | L |
| `S3/NoProvider/CapTrue/mock` | S3 | NoProvider | CapTrue | mock | kLegacy | kFailFastNoProvider | L |
| `S3/NoProvider/CapTrue/real` | S3 | NoProvider | CapTrue | real | kLegacy | kFailFastNoProvider | L |
| `S3/NoProvider/CapFalse/mock` | S3 | NoProvider | CapFalse | mock | kLegacy | kFailFastNoProvider | L |
| `S3/NoProvider/CapFalse/real` | S3 | NoProvider | CapFalse | real | kLegacy | kFailFastNoProvider | L |
| `S3/L1/CapMissing/mock` | S3 | L1 | CapMissing | mock | kLegacy | kFailFastCapabilityUnknown | L |
| `S3/L1/CapMissing/real` | S3 | L1 | CapMissing | real | kLegacy | kFailFastCapabilityUnknown | L |
| `S3/L1/CapTrue/mock` | S3 | L1 | CapTrue | mock | kLegacy | kHarnessRun | L |
| `S3/L1/CapTrue/real` | S3 | L1 | CapTrue | real | kLegacy | kHarnessRun | L |
| `S3/L1/CapFalse/mock` | S3 | L1 | CapFalse | mock | kLegacy | kHarnessRun | L |
| `S3/L1/CapFalse/real` | S3 | L1 | CapFalse | real | kLegacy | kHarnessRun | L |
| `S3/L3/CapMissing/mock` | S3 | L3 | CapMissing | mock | kLegacy | kFailFastCapabilityUnknown | L |
| `S3/L3/CapMissing/real` | S3 | L3 | CapMissing | real | kLegacy | kFailFastCapabilityUnknown | L |
| `S3/L3/CapTrue/mock` | S3 | L3 | CapTrue | mock | kLegacy | kHarnessRun | L |
| `S3/L3/CapTrue/real` | S3 | L3 | CapTrue | real | kLegacy | kHarnessRun | L |
| `S3/L3/CapFalse/mock` | S3 | L3 | CapFalse | mock | kLegacy | kHarnessRun | L |
| `S3/L3/CapFalse/real` | S3 | L3 | CapFalse | real | kLegacy | kHarnessRun | L |
| `S4/NoProvider/CapMissing/mock` | S4 | NoProvider | CapMissing | mock | kFailFastNoProvider | kFailFastNoProvider | FNP |
| `S4/NoProvider/CapMissing/real` | S4 | NoProvider | CapMissing | real | kFailFastNoProvider | kFailFastNoProvider | FNP |
| `S4/NoProvider/CapTrue/mock` | S4 | NoProvider | CapTrue | mock | kFailFastNoProvider | kFailFastNoProvider | FNP |
| `S4/NoProvider/CapTrue/real` | S4 | NoProvider | CapTrue | real | kFailFastNoProvider | kFailFastNoProvider | FNP |
| `S4/NoProvider/CapFalse/mock` | S4 | NoProvider | CapFalse | mock | kFailFastNoProvider | kFailFastNoProvider | FNP |
| `S4/NoProvider/CapFalse/real` | S4 | NoProvider | CapFalse | real | kFailFastNoProvider | kFailFastNoProvider | FNP |
| `S4/L1/CapMissing/mock` | S4 | L1 | CapMissing | mock | kFailFastCapabilityUnknown | kFailFastCapabilityUnknown | FCU |
| `S4/L1/CapMissing/real` | S4 | L1 | CapMissing | real | kFailFastCapabilityUnknown | kFailFastCapabilityUnknown | FCU |
| `S4/L1/CapTrue/mock` | S4 | L1 | CapTrue | mock | kHarnessRun | kHarnessRun | HR |
| `S4/L1/CapTrue/real` | S4 | L1 | CapTrue | real | kHarnessRun | kHarnessRun | HR |
| `S4/L1/CapFalse/mock` | S4 | L1 | CapFalse | mock | kHarnessRun | kHarnessRun | HR |
| `S4/L1/CapFalse/real` | S4 | L1 | CapFalse | real | kHarnessRun | kHarnessRun | HR |
| `S4/L3/CapMissing/mock` | S4 | L3 | CapMissing | mock | kFailFastCapabilityUnknown | kFailFastCapabilityUnknown | FCU |
| `S4/L3/CapMissing/real` | S4 | L3 | CapMissing | real | kFailFastCapabilityUnknown | kFailFastCapabilityUnknown | FCU |
| `S4/L3/CapTrue/mock` | S4 | L3 | CapTrue | mock | kHarnessRun | kHarnessRun | HR |
| `S4/L3/CapTrue/real` | S4 | L3 | CapTrue | real | kHarnessRun | kHarnessRun | HR |
| `S4/L3/CapFalse/mock` | S4 | L3 | CapFalse | mock | kHarnessRun | kHarnessRun | HR |
| `S4/L3/CapFalse/real` | S4 | L3 | CapFalse | real | kHarnessRun | kHarnessRun | HR |
| `S5/NoProvider/CapMissing/mock` | S5 | NoProvider | CapMissing | mock | kFailFastNoProvider | kFailFastNoProvider | FNP |
| `S5/NoProvider/CapMissing/real` | S5 | NoProvider | CapMissing | real | kFailFastNoProvider | kFailFastNoProvider | FNP |
| `S5/NoProvider/CapTrue/mock` | S5 | NoProvider | CapTrue | mock | kFailFastNoProvider | kFailFastNoProvider | FNP |
| `S5/NoProvider/CapTrue/real` | S5 | NoProvider | CapTrue | real | kFailFastNoProvider | kFailFastNoProvider | FNP |
| `S5/NoProvider/CapFalse/mock` | S5 | NoProvider | CapFalse | mock | kFailFastNoProvider | kFailFastNoProvider | FNP |
| `S5/NoProvider/CapFalse/real` | S5 | NoProvider | CapFalse | real | kFailFastNoProvider | kFailFastNoProvider | FNP |
| `S5/L1/CapMissing/mock` | S5 | L1 | CapMissing | mock | kFailFastCapabilityUnknown | kFailFastCapabilityUnknown | FCU |
| `S5/L1/CapMissing/real` | S5 | L1 | CapMissing | real | kFailFastCapabilityUnknown | kFailFastCapabilityUnknown | FCU |
| `S5/L1/CapTrue/mock` | S5 | L1 | CapTrue | mock | kHarnessRun | kHarnessRun | HR |
| `S5/L1/CapTrue/real` | S5 | L1 | CapTrue | real | kHarnessRun | kHarnessRun | HR |
| `S5/L1/CapFalse/mock` | S5 | L1 | CapFalse | mock | kHarnessRun | kHarnessRun | HR |
| `S5/L1/CapFalse/real` | S5 | L1 | CapFalse | real | kHarnessRun | kHarnessRun | HR |
| `S5/L3/CapMissing/mock` | S5 | L3 | CapMissing | mock | kFailFastCapabilityUnknown | kFailFastCapabilityUnknown | FCU |
| `S5/L3/CapMissing/real` | S5 | L3 | CapMissing | real | kFailFastCapabilityUnknown | kFailFastCapabilityUnknown | FCU |
| `S5/L3/CapTrue/mock` | S5 | L3 | CapTrue | mock | kHarnessRun | kHarnessRun | HR |
| `S5/L3/CapTrue/real` | S5 | L3 | CapTrue | real | kHarnessRun | kHarnessRun | HR |
| `S5/L3/CapFalse/mock` | S5 | L3 | CapFalse | mock | kHarnessRun | kHarnessRun | HR |
| `S5/L3/CapFalse/real` | S5 | L3 | CapFalse | real | kHarnessRun | kHarnessRun | HR |
| `S6/NoProvider/CapMissing/mock` | S6 | NoProvider | CapMissing | mock | kLegacy | kLegacy | L |
| `S6/NoProvider/CapMissing/real` | S6 | NoProvider | CapMissing | real | kLegacy | kLegacy | L |
| `S6/NoProvider/CapTrue/mock` | S6 | NoProvider | CapTrue | mock | kLegacy | kLegacy | L |
| `S6/NoProvider/CapTrue/real` | S6 | NoProvider | CapTrue | real | kLegacy | kLegacy | L |
| `S6/NoProvider/CapFalse/mock` | S6 | NoProvider | CapFalse | mock | kLegacy | kLegacy | L |
| `S6/NoProvider/CapFalse/real` | S6 | NoProvider | CapFalse | real | kLegacy | kLegacy | L |
| `S6/L1/CapMissing/mock` | S6 | L1 | CapMissing | mock | kLegacy | kLegacy | L |
| `S6/L1/CapMissing/real` | S6 | L1 | CapMissing | real | kLegacy | kLegacy | L |
| `S6/L1/CapTrue/mock` | S6 | L1 | CapTrue | mock | kLegacy | kLegacy | L |
| `S6/L1/CapTrue/real` | S6 | L1 | CapTrue | real | kLegacy | kLegacy | L |
| `S6/L1/CapFalse/mock` | S6 | L1 | CapFalse | mock | kLegacy | kLegacy | L |
| `S6/L1/CapFalse/real` | S6 | L1 | CapFalse | real | kLegacy | kLegacy | L |
| `S6/L3/CapMissing/mock` | S6 | L3 | CapMissing | mock | kLegacy | kLegacy | L |
| `S6/L3/CapMissing/real` | S6 | L3 | CapMissing | real | kLegacy | kLegacy | L |
| `S6/L3/CapTrue/mock` | S6 | L3 | CapTrue | mock | kLegacy | kLegacy | L |
| `S6/L3/CapTrue/real` | S6 | L3 | CapTrue | real | kLegacy | kLegacy | L |
| `S6/L3/CapFalse/mock` | S6 | L3 | CapFalse | mock | kLegacy | kLegacy | L |
| `S6/L3/CapFalse/real` | S6 | L3 | CapFalse | real | kLegacy | kLegacy | L |
| `S7/NoProvider/CapMissing/mock` | S7 | NoProvider | CapMissing | mock | kLegacy | kLegacy | L |
| `S7/NoProvider/CapMissing/real` | S7 | NoProvider | CapMissing | real | kLegacy | kLegacy | L |
| `S7/NoProvider/CapTrue/mock` | S7 | NoProvider | CapTrue | mock | kLegacy | kLegacy | L |
| `S7/NoProvider/CapTrue/real` | S7 | NoProvider | CapTrue | real | kLegacy | kLegacy | L |
| `S7/NoProvider/CapFalse/mock` | S7 | NoProvider | CapFalse | mock | kLegacy | kLegacy | L |
| `S7/NoProvider/CapFalse/real` | S7 | NoProvider | CapFalse | real | kLegacy | kLegacy | L |
| `S7/L1/CapMissing/mock` | S7 | L1 | CapMissing | mock | kLegacy | kLegacy | L |
| `S7/L1/CapMissing/real` | S7 | L1 | CapMissing | real | kLegacy | kLegacy | L |
| `S7/L1/CapTrue/mock` | S7 | L1 | CapTrue | mock | kLegacy | kLegacy | L |
| `S7/L1/CapTrue/real` | S7 | L1 | CapTrue | real | kLegacy | kLegacy | L |
| `S7/L1/CapFalse/mock` | S7 | L1 | CapFalse | mock | kLegacy | kLegacy | L |
| `S7/L1/CapFalse/real` | S7 | L1 | CapFalse | real | kLegacy | kLegacy | L |
| `S7/L3/CapMissing/mock` | S7 | L3 | CapMissing | mock | kLegacy | kLegacy | L |
| `S7/L3/CapMissing/real` | S7 | L3 | CapMissing | real | kLegacy | kLegacy | L |
| `S7/L3/CapTrue/mock` | S7 | L3 | CapTrue | mock | kLegacy | kLegacy | L |
| `S7/L3/CapTrue/real` | S7 | L3 | CapTrue | real | kLegacy | kLegacy | L |
| `S7/L3/CapFalse/mock` | S7 | L3 | CapFalse | mock | kLegacy | kLegacy | L |
| `S7/L3/CapFalse/real` | S7 | L3 | CapFalse | real | kLegacy | kLegacy | L |

**分维计数自检**（T1 断言用）：总数 126（`cell_id` 去重后 126）；按 S1..S7 各 18；按 provider 各 42；按能力位各 42；按 mock 各 63；按期望态（T1 基线）`kLegacy` 90 / `kFailFastNoProvider` 12 / `kFailFastCapabilityUnknown` 8 / `kHarnessRun` 16。

**翻转无遮蔽性自检**：S1/S2/S3 共 54 格的期望在常量翻转时 **100% 改变期望类别**（`kLegacy` ↔ 非 `kLegacy`）⇒ 无任何格被 provider/能力位组合遮蔽。

**判别力实验失败格数推导**（与 AC-5 逐一对应，基线 = 常量 `false`）：EXP-1 常量假翻 ⇒ **54**（S1+S2+S3）；EXP-2 仅改 `chat_session.h:174` ⇒ **36**（S1+S2 —— S2 经 `chat_session.cpp:148,157` 回落 `:174`；S3 走 `:167` 的 `a.value(..., false)` 字面量不受影响）；EXP-3 仅改 `chat_session.cpp:167` ⇒ **18**（仅 S3）；EXP-4a 路由开关旁路（`harness_requested` 恒 `true`）⇒ **90**（T1 基线下全部 `kLegacy` 格）；EXP-4b `mock_fallback` 恒 `"true"` ⇒ **45**（T1 基线下 5 个 `kLegacy` 形态 × 3 provider × 3 能力位 × 非 mock 1）。

### V6 迁移清单（草稿 · T1 / T2 拆分）

**分类口径（机判）**：

- **A 类（配置与文档面）**：手工清单，随默认值翻转同步 ⇒ 见下表；
- **B 类（已显式 pin）**：构造点后 25 行内已有 `enable_turn_loop` 赋值 ⇒ 翻转不改其路由 ⇒ **登记即可**；
- **C 类（隐式依赖缺省 `false`）**：构造 `AgentConfig` 但**无**邻近显式 `enable_turn_loop` 赋值 ⇒ 翻转后会改路由 ⇒ 默认归 **T1**，且 T1 只允许「显式 pin `false` 保持原语义」一种处置；需按新默认值更新期望语义的行必须**先改标 T2**（在 T2 随翻转 commit 处理），不得留在 T1。
  ⚠ 扫描口径（可复跑）：仅扫 `tests/` 与 `examples/` 下**引用 PDK `ChatSession`** 的 `.cpp`（core `agenticdsl::AgentConfig` 是另一个类型，不受影响）；构造点 = `AgentConfig <name>;` 或 `AgentConfig{`（排除注释 / `using` / 函数形参）。

| 路径 | 当前来源 | 处置 | 阶段 | 机判方式 |
|---|---|---|---|---|
| `examples/pdk_chat_demo/config.json` | `agent` 节**无** `enable_turn_loop` 键 ⇒ 靠 C++ 缺省 `false` 隐式兜底 | 显式 pin `"enable_turn_loop": false` | T1 | JSON 解析后 `agent.enable_turn_loop == false` 且键存在 |
| `include/agenticdsl/pdk/chat_session.h:174` | `bool enable_turn_loop = false;` | 翻 `true`（与 `chat_session.cpp:167` + 测试常量**同 commit**） | **T2** | DefaultContract + 126 格矩阵 |
| `pdk/chat_session/src/chat_session.cpp:167` | `a.value("enable_turn_loop", false)` | 翻 `true`（同 commit） | **T2** | DefaultContract（S3）+ EXP-2/EXP-3 |
| `include/agenticdsl/pdk/chat_session.h:172` 附近注释 | 描述「默认 `false`」 | 随翻转 commit 更新 | **T2** | 注释不再声称默认 `false` |
| `examples/pdk_chat_demo/main.cpp:977-981` | 启动 NOTE 打印「默认 `enable_turn_loop=false`」 | 随翻转 commit 更新文案 | **T2** | 文案与代码一致 |
| `docs/architecture/loop-architecture-2026-12.md`（多处「默认 `false`」陈述） | 事实基线文档 | 随翻转 commit 更新 | **T2** | 文档陈述与代码一致 |
| `docs/architecture/loop-cleanup-plan-2026-12.md:85` | 阶段 B 目标描述 | 随翻转 commit 标记已实施 | **T2** | — |
| `docs/README.md`（ADR-0095 索引行） | 「默认翻转按阶段 A/B 条件门」 | 翻转后更新状态描述 | **T2** | — |
| `scripts/acceptance/phase1-coding-agent.sh:151`、`phase2-compaction.sh:93`、`check-mode-equivalence.sh:69` | 显式写 `enable_turn_loop = True` | 已显式 ⇒ 登记 | T1（登记） | `grep` |
| `scripts/verify_sdk_package.sh:256` | 显式 `agent.enable_turn_loop = true;` | 已显式 ⇒ 登记 | T1（登记） | `grep` |
| `examples/turn_loop/turn_loop.cpp:388` | 显式 `ac.enable_turn_loop = true;` | 已显式 ⇒ 登记 | T1（登记） | `grep` |
| `tests/test_pdk_chat_session_compaction.cpp:96-100` | Fixture 形参 `enable_turn_loop = true` 并显式赋值 | 已显式 ⇒ 登记 | T1（登记） | `grep` |
| **C 类构造点 42 处**（下表；T1 机读清单须逐点展开） | `AgentConfig` 缺省构造（无邻近显式赋值） | 留在 T1 的行统一显式 pin `false` 保持原语义；需按新默认值改期望的行先改标 T2 后在 T2 处理 | T1（或改标 T2） | 仅对机读清单中「阶段」字段等于 `T1` 的 C 类明细行逐行断言「处置字段为显式 pin `false`」（按表格列解析，禁止对本汇总行或其他 T1 登记行做全行 `grep true`） |

**C 类构造点（隐式依赖缺省 `false`，T1 逐点处置）**：

| 构造点 | 代码形态 |
|---|---|
| `tests/test_pdk_chat_session.cpp:107` | ChatSession session(nullptr, nullptr, nullptr, AgentConfig{}, SessionConfig{}); |
| `tests/test_pdk_chat_session.cpp:120` | ChatSession session(nullptr, f.bus, &f.registry, AgentConfig{}, f.cfg, nullptr, |
| `tests/test_pdk_chat_session.cpp:133` | ChatSession session(nullptr, f.bus, &f.registry, AgentConfig{}, f.cfg); |
| `tests/test_pdk_chat_session.cpp:152` | ChatSession session(nullptr, f.bus, &f.registry, AgentConfig{}, f.cfg); |
| `tests/test_pdk_chat_session.cpp:163` | ChatSession session(nullptr, f.bus, &f.registry, AgentConfig{}, f.cfg, nullptr, |
| `tests/test_pdk_chat_session.cpp:178` | ChatSession session(nullptr, f.bus, &f.registry, AgentConfig{}, f.cfg); |
| `tests/test_pdk_chat_session.cpp:190` | ChatSession session(nullptr, f.bus, &f.registry, AgentConfig{}, f.cfg); |
| `tests/test_pdk_chat_session.cpp:243` | ChatSession session(nullptr, f.bus, &blocking_registry, AgentConfig{}, f.cfg, registry); |
| `tests/test_pdk_chat_session.cpp:290` | ChatSession session(engine.get(), f.bus, &f.registry, AgentConfig{}, f.cfg); |
| `tests/test_pdk_chat_session.cpp:307` | ChatSession session(nullptr, f.bus, &f.registry, AgentConfig{}, f.cfg, |
| `tests/test_pdk_chat_session_dtor.cpp:22` | hydraforge::pdk::AgentConfig agent_cfg; |
| `tests/test_pdk_chat_session_dtor.cpp:56` | hydraforge::pdk::AgentConfig agent_cfg; |
| `tests/test_pdk_chat_session_recovery.cpp:91` | ChatSession session(nullptr, bus, &registry, AgentConfig{}, |
| `tests/test_pdk_chat_session_recovery.cpp:116` | ChatSession session(nullptr, bus, &registry, AgentConfig{}, |
| `tests/test_pdk_chat_session_recovery.cpp:280` | ChatSession session(nullptr, bus, &registry, AgentConfig{}, cfg, nullptr, nullptr, |
| `tests/test_pdk_chat_session_request_assembly.cpp:263` | AgentConfig cfg; |
| `tests/test_pdk_chat_session_transcript.cpp:83` | AgentConfig agent_cfg;  // enable_turn_loop 默认 false ⇒ 走 legacy loop/run |
| `tests/test_pdk_chat_session_transcript.cpp:179` | AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_budget_alert.cpp:113` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_budget_alert.cpp:164` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_budget_alert.cpp:192` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_budget_alert.cpp:248` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_chat_session_events.cpp:95` | AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_chat_session_events.cpp:126` | AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_chat_session_events.cpp:148` | AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_chat_session_events.cpp:178` | AgentConfig agent_cfg;   // enable_turn_loop 默认 false ⇒ 走 legacy loop/run |
| `examples/pdk_chat_demo/tests/test_chat_session_events.cpp:207` | AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_chat_session_events.cpp:247` | AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_chat_session_loop_result_ok.cpp:57` | hydraforge::pdk::AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_chat_session_loop_result_ok.cpp:77` | hydraforge::pdk::AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_command_compact.cpp:98` | hydraforge::pdk::AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_command_compact.cpp:122` | hydraforge::pdk::AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_e2e_mock.cpp:246` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_e2e_real_llm.cpp:192` | AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp:63` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp:93` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp:112` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp:149` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp:177` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp:255` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp:279` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp:315` | AgentConfig agent; |

**B 类构造点（已显式 pin，登记即可，T1 不改）**：

| 构造点 | 代码形态 |
|---|---|
| `tests/test_chat_session_llm_scope.cpp:137` | AgentConfig agent; |
| `tests/test_chat_session_llm_scope.cpp:281` | AgentConfig agent; |
| `tests/test_chat_session_llm_scope.cpp:443` | AgentConfig agent; |
| `tests/test_pdk_chat_session_compaction.cpp:90` | AgentConfig agent; |
| `tests/test_pdk_chat_session_dispose.cpp:64` | AgentConfig agent; |
| `tests/test_pdk_chat_session_request_assembly.cpp:319` | AgentConfig agent_cfg; |
| `tests/test_pdk_chat_session_request_assembly.cpp:359` | AgentConfig agent_cfg; |
| `tests/test_pdk_chat_session_skill_scope.cpp:353` | hydraforge::pdk::AgentConfig agent_cfg; |
| `tests/test_pdk_chat_session_token_streaming.cpp:125` | AgentConfig agent; |
| `tests/test_pdk_chat_session_toolcall_delta.cpp:173` | AgentConfig agent; |
| `tests/test_pdk_chat_session_toolcall_streaming.cpp:150` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_agent_harness.cpp:525` | hydraforge::pdk::AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_e2e_mock.cpp:142` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:316` | hydraforge::pdk::AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1106` | hydraforge::pdk::AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1165` | hydraforge::pdk::AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1321` | hydraforge::pdk::AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1390` | hydraforge::pdk::AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1770` | hydraforge::pdk::AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_model_physical_observability.cpp:241` | hydraforge::pdk::AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_model_physical_observability.cpp:336` | hydraforge::pdk::AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_commands.cpp:146` | AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_error_containment.cpp:127` | AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_mode.cpp:113` | AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp:340` | AgentConfig agent; |
| `examples/pdk_chat_demo/tests/test_session_tree_commands.cpp:123` | hydraforge::pdk::AgentConfig agent_cfg; |
| `examples/pdk_chat_demo/tests/test_usage_entry_persistence.cpp:116` | AgentConfig agent_cfg; |
| `examples/turn_loop/turn_loop.cpp:387` | pdk::AgentConfig ac; |
