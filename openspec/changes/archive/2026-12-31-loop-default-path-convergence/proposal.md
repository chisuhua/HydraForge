# loop-default-path-convergence

**ac_sharing**: full
**source_improvement**: loop-default-path-convergence
**siblings**: []

> **依赖声明（AC-10）**：本切片（T1）依赖 ADR-0095 v1.1 amendment 由 🔍 Proposed → ✅ Approved（作者批准）+ 24h cooling-off 到期后方可实施 T1；未批准前仅允许 T0 筹备。
> **已满足**：amendment 于 2026-12-28 12:50 UTC cooling-off 到期后经同一原子动作生效（状态 ✅ Approved，`docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md`）。
> **T2**（翻转 `chat_session.h:174` + `chat_session.cpp:167` + 测试常量三处常量 + ADR-0095 V1 `[x]` + V6 收尾）**不在本次实施**。

## Why

**现状事实（可复核，2026-12-27）**：
…

> 完整 Why 见 `.rddf/improvements/loop-default-path-convergence.md`

## What Changes

**In Scope**:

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

### 关键场景

1. **DefaultContract（常量与三处缺省源四方对拍）**：`constexpr bool kExpectedDefaultTurnLoop = false`（字面量，非由 `AgentConfig{}` 或 `from_json` 初始化）== `AgentConfig{}.enable_turn_loop`（S1，`chat_session.h:174`）== `ChatConfig::from_json(无 agent 节).agent.enable_turn_loop`（S2）== `ChatConfig::from_json({"agent":{}}).agent.enable_turn_loop`（S3，`chat_session.cpp:167`）—— 任一漂移即 FAIL。
2. **126 格路由矩阵（每格新建隔离 fixture）**：7 开关形态 S1–S7 × 3 provider（NoProvider / L1 `set_llm_provider` / L3 `set_provider`）× 3 能力位（CapMissing / CapTrue / CapFalse）× 2 mock（`agent_cfg.provider=="mock"` / 非 mock）；每格唯一 `cell_id`（如 `S3/L1/CapMissing/mock`）+ 非中止 `CHECK` + `CAPTURE`；按 T1 基线期望 (`kExpectedDefaultTurnLoop=false`) 归类为 `kLegacy` / `kFailFastNoProvider` / `kFailFastCapabilityUnknown` / `kHarnessRun` 四态之一（`kLegacy` = `loop/run` 调 1 次 + `args["mock_fallback"]` 真值表匹配 + `harness.run.done==0`；两条 fail-fast 从总线 `harness.run.error` 的 error_code 判，**不读** `ChatResult.error_code`）；分维计数（S 各 18 / provider 各 42 / 能力位各 42 / mock 各 63 / 总 126）与「循环 0 次即失败」守卫。
3. **V3 `false` 分支弃用信号**：有效开关（`agent_cfg.enable_turn_loop`）为 `false` 时每次 `chat()` 发一条可断言总线弃用信号（topic + payload schema 固定）；有效值为 `true` 时不发；信号**不改变** `success` / `error_message` / `error_code` / 路由，也不复活 `loop.*` 主题。T1 基线（缺省 false）下缺省格与显式 false 格都带信号 = 预期（断言按「有效值是否为 false」写）。
4. **V6 T1 前置迁移项**：`examples/pdk_chat_demo/config.json` 显式 pin `"enable_turn_loop": false`（键存在且值为 false）；已显式 pin 的既有测试仅登记；**不改** `chat_session.h:174` / `chat_session.cpp:167` 默认值（T2 才改），不把任何文档/注释改写为「默认 true」。
5. **判别力实验 EXP-1..4b（记录命令 + 失败格数 + `cell_id` 列表；恢复后 `git diff` 干净）**：EXP-1 常量翻 `true` ⇒ 54 格失败；EXP-2 仅 `chat_session.h:174` 翻 `true` ⇒ 36 格；EXP-3 仅 `chat_session.cpp:167` 翻 `true` ⇒ 18 格；EXP-4a `harness_requested` 恒 `true` ⇒ 90 格；EXP-4b `mock_fallback` 恒 `"true"` ⇒ 45 格。任一不符 ⇒ 本切片不得报通过。
6. **T2 边界（不在本切片）**：默认值翻转（三处常量同 commit）+ ADR-0095 V1 勾选 + V6 文档/注释收尾 —— 全部留给 Gate 3 放行后的 T2 切片，本切片 `git diff` 不触碰默认值与 ADR-0095 D1–D5 正文。

**Out of Scope**:

- (no items specified)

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

## Acceptance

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

