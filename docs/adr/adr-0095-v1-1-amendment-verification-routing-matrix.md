# ADR-0095 v1.1 amendment: 路由兼容矩阵的可机判形态（Route Matrix Verifiability）

**日期**: 2026-12-27
**状态**: 🔍 Proposed（2026-12-27 起草；**待作者批准 + 24h cooling-off**；oracle 口径裁决 APPROVE 见 `.rddf/reviews/adr-0095-v1-1-amendment-routing-matrix-review.md`）
**签批状态**: ✅ **作者已签批（2026-12-27 12:58 UTC，5 项打包全部同意；不覆盖 24h cooling-off）** —— issue [#30](https://github.com/chisuhua/HydraForge/issues/30) 评论 `issuecomment-8123091120`；签批记录见 `.rddf/reviews/adr-0095-v1-1-amendment-routing-matrix-review.md` §五。
⚠ **签批 ≠ 已生效**：状态翻转（🔍 Proposed → ✅ Approved）与正文替换（ADR-0095 V1 逐字替换 + objective §9.2/§10 + `loop-cleanup-plan-2026-12.md:101`）在**同一原子动作**内执行，**cooling-off 到期（2026-12-28 12:45 UTC）后**方可执行；**在此之前本 amendment 保持 🔍 Proposed、ADR-0095 V1 现行文本保持原文有效**、不改生产默认值、不落测试代码。
⏳ tracking: pending（amendment 文件名不含 0095- ⇒ ADR-TRACKING-01 占位；批准并归档后改 shipped）
**作者**: HydraForge Solo Dev（build agent 代拟）
**父决策**: [ADR-0095](adr-0095-default-loop-path-convergence.md)（ChatSession 默认控制路径收敛与 legacy 隐式 fallback 处置，✅ Approved 2026-12-21）
**关联文档**: [ADR-0096](adr-0096-loop-execution-scope-authority.md)、[ADR-0091](adr-0091-native-tool-calling-protocol.md)、[loop-cleanup-plan-2026-12.md](../architecture/loop-cleanup-plan-2026-12.md) `L-C1`
**关联 change**: `backlog: loop-default-path-convergence`（待 planner 立项；本 amendment 批准前不得实施）
**AC 映射**: 本文 §四 Verification V-A1..V-A6 ↔ 实施 change 的 AC（立项后回填）
**审稿记录**: `.rddf/reviews/adr-0095-v1-1-amendment-routing-matrix-review.md`

---

## 背景与问题

### 一、Gate 3 条件 3 与 ADR-0095 V1 构成循环依赖

`objective-loop-runtime-hardening.md` §9.2 **Gate 3（阶段 B 默认翻转）** 条件 3 要求：

> ADR-0095 阶段 A 的 fail-fast 路径 + 兼容矩阵（V1/V2/V3）在**默认配置下**全绿；

而 ADR-0095 `:82` **V1** 断言：

> … 均有 spy 断言实际走 harness 还是 legacy；**缺省与 `true` 走 harness，显式 `false` 走 legacy**。

当前三处生产缺省均为 `false`（`include/agenticdsl/pdk/chat_session.h:174`、`pdk/chat_session/src/chat_session.cpp:167`）⇒ **按 V1 字面实现矩阵，在阶段 B 翻转前缺省格必走 legacy、与 V1 的「缺省走 harness」矛盾 ⇒ 矩阵必红**。即：用「翻转后的判据」做「翻转的前置」。

同族文档拉扯：ADR-0095 `:92` 实施顺序把「兼容矩阵与迁移」排在阶段 B 之前，而 `loop-cleanup-plan-2026-12.md:101` 写「完整矩阵随阶段 B 迁移」。

### 二、V1 的二态断言本身与已签批 D1/D2 不自洽（比缺省期望值更深一层）

V1 尾句「走 harness 还是 legacy」是**二态**表述，但其笛卡尔积含 `provider=缺失` 与 `能力位=缺失` 两类格 —— 这两类格**既不走 harness 也不走 legacy**，且**翻转后仍然如此**：

| 格 | 实际行为 | 锚点 |
|---|---|---|
| `enable_turn_loop=true` 且 `provider` 缺失 | ChatSession 层 **fail-fast**：`success=false` + 可诊断 `error_message` + 总线 `harness.run.error`（`error_code=ProviderNotConfigured`）；**既不进入 `AgentHarness::run`，也不调用 `loop/run`** | `pdk/chat_session/src/chat_session.cpp:889-904` |
| `enable_turn_loop=true`、`provider` 已注入、`能力位` 缺失 | 进入 `AgentHarness::run` 后在**首次 provider 调用之前**以 `CapabilityUnknown` 返回；provider `generate` 计数为 0、不发 `harness.run.done` | `pdk/chat_session/src/agent_harness.cpp:335-345` |

⇒ 二态断言在**翻转前与翻转后都不成立** ⇒ 仅调整「缺省格期望值」（原方案 A）救不回来。

### 三、观测面存在两处实测陷阱

1. **`ChatResult.error_code` 在两条 fail-fast 路径上都是空串**：全文对 `result.error_code` 的唯一赋值在 `pdk/chat_session/src/chat_session.cpp:968`（拷贝 `hres.error_code`），而 `CapabilityUnknown`（`pdk/chat_session/src/agent_harness.cpp:335-345`）与 ChatSession 层 fail-fast（`pdk/chat_session/src/chat_session.cpp:889-904`）**只写 `error_message` 与总线事件**。⇒ 按 `result.error_code` 断言必假红；错误码必须读总线事件 `payload.data["error_code"]`。
2. **ChatSession 层 fail-fast 也会发 `harness.run.error`**（`pdk/chat_session/src/chat_session.cpp:899-903`）⇒ **不能**用「出现了 `harness.run.error`」判定「走了 harness」。

### 四、「在默认配置下」与 `mock/real` 的多解

- `AgentConfig.provider` 的缺省**字符串**是 `"mock"`（`include/agenticdsl/pdk/chat_session.h:165`），但这**不会自动注入 `turn_provider_`**（成员初值为空）⇒ 若把「在默认配置下」读成「只用未额外装配的裸默认 `AgentConfig{}` 跑一次 chat」，则翻转后缺省行因 `turn_provider_==nullptr` 永远落 `ProviderNotConfigured` fail-fast，「默认走 harness」在字面上仍不成立。
- `mock/real` 若指外部真 LLM，**不能**作为 Gate 3 的离线机判前置：CI 门禁明确 `-LE must_realllm`（`.github/workflows/ci.yml:99-100`），且近期实测真 LLM 有 10/14 因余额/网关环境失败（`.rddf/reviews/dslengine-default-auto-approve-tighten-verify.md:25`）。代码里对应的**确定旋钮**是 `pdk/chat_session/src/chat_session.cpp:1031` 的 `mock_fallback = (agent_cfg.provider == "mock")`。

### 五、V3 未落地 + change 归属构成第二层互锁

- 条件 ③ 含 V3，但 `loop-cleanup-plan-2026-12.md:102` 明写「显式 false 弃用信号尚未实施」，代码中确无该实现 ⇒ 只解 V1 不解 V3，条件 ③ 仍绿不了。
- ADR-0095 D1（`:26`）明确 `bool` **不区分「未设置」与「显式 false」** ⇒ `false` 分支的弃用信号在翻转前必然同时出现在「缺省 false」与「显式 false」上；翻转后缺省变 true，信号自然只剩显式 false 格。⇒ 断言须按「**有效值是否为 `false`**」写，不能按「调用方是否显式传了 false」写。
- **change 归属二次互锁**：objective §10「阶段 B 筹备」条目（原 `:163-164`，行号会随编辑漂移） 规定 `loop-default-path-convergence`（括号内含「迁移矩阵」）「只筹备不提前实施，须等 Gate 3 四条件同时满足」。若兼容矩阵测试归该 change 实施，则 Gate 3 条件 ③ 要求的矩阵在 Gate 3 通过前**没有任何合法实施载体** ⇒ 循环从判据层搬到工程归属层。

## 决策

### D-A1 — 修订范围：只改 V1 的**断言形式**，不动 D1–D5

- 本 amendment **只**逐字替换 ADR-0095 `:82` 的 V1 文本，使其成为与 D1/D2 严格等价的**四态真值表**；**D1–D5、选项对比、原批准状态与原签批日 `2026-12-21` 一律不变**。
- **原签批日 `2026-12-21` 不重置** —— Gate 3 条件 1 的「签批后 ≥1 Sprint」起算日不变（防止误从 amendment 批准日重算一个 Sprint，把阶段 B 再推迟一月）。
- 不拆 V1 编号（保持 `V1–V7` 各一条整数连续），不引入 V1a/V1b。
- 性质判定：**测试断言形式对齐已签批决策**（D1「显式 true 缺配置 ⇒ fail-fast」、D2「显式 false 带弃用信号」），**不是**判据语义弱化 —— 与 [ADR-0096 v1.1 amendment](adr-0096-v1-1-amendment-verification-testability.md) 同类（`判据可测性`修订），故须经作者批准 + 24h cooling-off。

### D-A2 — V1 新文本（逐字替换块，4 态真值表 + 字面量常量钉）

V1 替换为：

> - [ ] **V1 路由兼容矩阵（4 态真值表，126 格）**：开关输入形态 **S1–S7**（S1 = C++ 缺省 `AgentConfig{}`；S2 = JSON **无** `agent` 节；S3 = JSON **空** `agent` 节 `{"agent":{}}`；S4/S5 = 显式 `true`（C++ / JSON）；S6/S7 = 显式 `false`（C++ / JSON））× provider（缺失 / L1 `set_llm_provider` / L3 `set_provider`）× 能力位（缺失 / `true` / `false`）× mock（`agent_cfg.provider == "mock"` ⇒ `mock_fallback="true"`，否则 `"false"`），共 **7 × 3 × 3 × 2 = 126 格**（缺省 S1–S3 共 54 格 + 显式 S4–S7 共 72 格），每格以 spy 断言实际路由属 **4 态**之一：
>   - **`kLegacy`** —— 有效开关为 `false`（与 provider/能力位无关）：`loop/run` 记录替身被调 **恰好 1 次**，其 `args["mock_fallback"]` 等于该格期望（mock ⇒ `"true"`，非 mock ⇒ `"false"`），`harness.run.done` == 0。**主判据用 `loop/run` 调用次数**，不得用「provider 未被调用」当 legacy 判据（真实 legacy 在有 L1 时会调 provider）。
>   - **`kFailFastNoProvider`** —— 有效开关为 `true` 且 `provider` 缺失：`loop/run` 调用 == 0，`result.success == false` 且 `error_message` 非空且含 `enable_turn_loop`，总线有 `harness.run.error` 且 `payload.data["error_code"] == "ProviderNotConfigured"`，`harness.run.done` == 0（此类**未进** `AgentHarness::run`）。
>   - **`kFailFastCapabilityUnknown`** —— 有效开关为 `true`、`provider` ∈ {L1, L3}、`能力位` 缺失：`loop/run` 调用 == 0，底层 provider `generate` 调用数 == 0（能力位预检在首次 provider 调用前），`result.success == false`，总线 `harness.run.error` 的 `payload.data["error_code"] == "CapabilityUnknown"`，`harness.run.done` == 0（此类**已进** `AgentHarness::run`，靠错误码与 provider 计数与上一类区分）。
>   - **`kHarnessRun`** —— 有效开关为 `true`、`provider` ∈ {L1, L3}、`能力位` ∈ {`true`, `false`}：`loop/run` 调用 == 0，底层 provider 被调 **≥ 1** 次，`harness.run.done` ≥ 1 且 `result.success == true`。
>
>   **缺省格的期望值由测试内字面量常量 `kExpectedDefaultTurnLoop`（`constexpr bool`，阶段 B 前为 `false`）驱动**；该常量**严禁**由 `AgentConfig{}` 或配置解析结果初始化（否则期望与实参同源，退化为恒真式）。有效开关：S4–S7 取显式值；S1–S3 取 `kExpectedDefaultTurnLoop`。**无遮蔽性**：有效开关为 `false` 的格期望恒为 `kLegacy`，为 `true` 的格期望恒为非 `kLegacy` ⇒ 54 个缺省格在常量翻转时 **100% 改变期望类别**，无任何格被 provider/能力位组合遮蔽。
>   另设**独立 DefaultContract 判据**（不依赖矩阵行公式）：把生产三处缺省来源与字面量常量 `kExpectedDefaultTurnLoop` 三方对拍 —— ① S1 `AgentConfig{}.enable_turn_loop`（`chat_session.h:174`）；② S2 `from_json` 空 JSON 对象的 `cfg.agent.enable_turn_loop`（经 `chat_session.cpp:148,157` 绕过 `:167`）；③ S3 `from_json` `{"agent":{}}` 的 `cfg.agent.enable_turn_loop`（`chat_session.cpp:167` 的 `a.value(..., false)` 字面量）。
>   **V1 整条闭合（勾选 `[x]`）待阶段 B 翻转 commit**（生产缺省与 `kExpectedDefaultTurnLoop` 同翻 `true`）后；Gate 3 放行只验「126 格矩阵 + V2 + V3 全绿」，**不预勾**。
>   **落地位置**：矩阵测试须位于**根 `tests/` 树**（如 `tests/test_pdk_chat_session_route_matrix.cpp`；命中 `tests/CMakeLists.txt:267` 的 `^test_pdk_chat_session` 规则 + GLOB 自动注册为独立 ctest target）；**不得**仅置于 `examples/pdk_chat_demo/tests/`（根 `CMakeLists.txt:7` 默认 `AGENTICDSL_BUILD_EXAMPLES=OFF`，CI 按 `tests`/asan/tsan preset 构建 ⇒ 仅置 examples 树则矩阵在 CI 上不编译不注册 ⇒ Gate 3 会拿「空集绿」放行）。新增 `.cpp` 后必须**重跑顶层 cmake configure**（GLOB 在 configure 期求值）。
>   **禁项**：全部用例禁止 `SKIP` / `[.]` / `[!shouldfail]` / `must_realllm` 标签；每格用非中止的 `CHECK` 并拼显式格坐标字符串（组号 + provider + 能力位 + mock），每组末尾核对实际执行格数 == 18（DefaultContract 核对 3 条缺省断言全执行），防循环 0 次空转假绿。

### D-A3 — V3 的前置落法：挂在 `false` 分支，不引入 tri-state

- V3 的弃用信号实现归入「Gate 3 前可实施切片」，**不**改默认值、**不**引入 `optional<bool>`。
- 翻转前缺省 `false` 与显式 `false` **都**带信号；翻转后缺省 `true` 不带、只有显式 `false` 带。⇒ V3 断言统一写「**有效值为 `false` ⇒ 有可断言的弃用信号且 legacy 可用；有效值为 `true` ⇒ 无该信号**」，前后皆绿。

### D-A4 — 解除 change 归属二次互锁：拆两个具名切片

objective §10「阶段 B 筹备」条目（原 `:163-164`，行号会随编辑漂移） 的「`loop-default-path-convergence` 须等 Gate 3 四条件同时满足才实施」改为**两段**：

- **Gate 3 前可实施切片**（具名 change，批准时填实，禁止只写「后续切片」）：V1 路由矩阵测试 + V3 `false` 分支弃用信号 + V6 中**不依赖新默认值**的迁移准备项。
- **Gate 3 放行后切片**（另立）：仅翻转三处常量（`chat_session.h:174` + `chat_session.cpp:167` + 测试常量 `kExpectedDefaultTurnLoop`）与依赖新默认值的文档/夹具收尾。

本条**不改动翻转时机**（Gate 3 条件 1/2 仍逐条有效）。

### D-A5 — objective §9.2 条件 2/条件 3 / §10「阶段 B 筹备」条目的同步（与本 amendment 同批生效）

objective `:118` 条件 3 替换为：

> 3. ADR-0095（含 v1.1 amendment 口径）V2 全部子句、V3 全部子句（含 `false` 分支弃用信号与 direct `loop/run` 兼容），以及 V1 全量 126 格路由矩阵在测试字面量常量 `kExpectedDefaultTurnLoop` 等于**当前阶段默认值**（阶段 B 前为 `false`）下，于**离线 spy/Recording Provider 默认测试门禁**（根 `tests/` target，`-LE must_realllm`，无 `SKIP` / `[.]` / `must_realllm` 豁免）中全绿（V1 整条 ADR 勾选仍待阶段 B 后）；

objective `:117` 条件 2 消歧（把「兼容矩阵无回归」从「ADR-0095 V4 证据」下解绑，因 V4 是取消测试）：

> 2. 阶段 A 观察窗口 ≥ 5 个工作日，**取消无回归**（ADR-0095 V4 证据）**且条件 3 同一矩阵 target 持续全绿**；

objective §10「阶段 B 筹备」条目（原 `:163-164`，行号会随编辑漂移） 按 D-A4 拆两段（见上）。

### D-A6 — 与 `loop-cleanup-plan-2026-12.md:101` 同步

`:101` 的「完整矩阵随阶段 B 迁移」改为「**完整矩阵骨架随 Gate 3 前切片落地**（缺省格期望由 `kExpectedDefaultTurnLoop` 驱动），阶段 B 翻转常量至 `true` 后完成 V1 整条闭合」⇒ 消除与 ADR-0095 `:92` 的拉扯。

## 选项对比

| 选项 | 结论 | 理由 |
|---|---|---|
| **D. V1 单条四态真值表 + 字面量常量钉 + 分阶段勾选** | ✅ 采纳 | 唯一同时满足「翻转前后矩阵都绿」「翻转可判别」「不拆编号」「不改 D1–D5」「有可机判护栏」的形态；见 §四 V-A1..V-A6 |
| A. 仅在矩阵内加命名常量驱动缺省格期望，不改 V1 文本 | ❌ 否决（内核被 D 吸收） | 只改测试不改 ADR 原文 ⇒ V1 仍写死「缺省走 harness」，verifier 或判不闭合、或假勾；且保留二态断言 ⇒ `provider=缺失`/`能力位缺失` 格翻转前后仍与实现冲突 |
| B. 严格按 V1 字面实现（接受翻转前红），Gate 3 删条件 3 只留 1/2/4 | ❌ 否决 | 连自己的 Gate 3 都清不干净（条件 2 本身含「兼容矩阵无回归」）；显式 true/false 的 72 格与默认值无关却被推到翻转时才验；兑现不了承诺（翻转后二态断言在两类特殊格仍为假） |
| C. V1 拆 V1a（前后都绿）+ V1b（翻转后生效） | ❌ 否决（阶段分层意图被 D 吸收） | 若 V1b 用 `SKIP`/`[.]` ⇒ 「全绿」变跳过绿；若 V1b 不勾 ⇒ done-when #3 被人为拆出的子项永久卡住；`[!shouldfail]` 是滥用 known-defect 机制；破坏 `V1–V7` 编号与 AC 映射契约 |
| 补充：缺省行期望直接用 `probed_default`（读 `AgentConfig{}` 实际默认） | ❌ 否决 | 路由真值表前后免改且非恒真，但**不满足**「改常量 ⇒ 某一格由绿转红」的可判别力要求，矩阵自身永远无法报告「翻转未发生」；须完全依赖外部另一条断言 |
| 补充：把条件 ③ 从 Gate 3 删除、仅作阶段 B 产物 | ❌ 否决 | 同 B 的自残问题；且丢失 ADR-0095 `:92`「兼容矩阵 → 阶段 B」的观察窗内回归保护 |

## 后果 / 代价

**正面**
- Gate 3 条件 ③ 从「字面不可满足」变为「可机判且翻转前后皆绿」；循环依赖解除。
- 显式 true/false 的 72 格**今天就可测、可绿**（与默认值无关）⇒ 不必等翻转才获得回归保护。
- 生产三处缺省来源（`:174` / `:148,157` / `:167`）被独立对拍 ⇒ 翻转时「漏改一处」不可能静默通过（EXP-2 / EXP-3 判别力实验即为此设）。
- V1 的 `[x]` 推迟到阶段 B 后 ⇒ 不产生「凭测试绿就提前勾 ADR」的假绿。

**负面 / 风险**
- 126 格矩阵的**维护成本**高于原二态表述；每格多断言 + 显式格坐标字符串。
- 需新增一个**测试内字面量常量**并在阶段 B 翻转时与生产默认同改；漏改任一处 ⇒ 对应实验失败（这是有意的设计）。
- 本 amendment 需**作者批准 + 24h cooling-off** ⇒ 阶段 B 窗口（约 2027-01）不因此推迟（离窗口尚远，等待零成本）。

**回滚**
- 本 amendment 未批准 ⇒ 一切不生效（ADR-0095 `:82` V1 保持原文）。
- 批准并生效后若需回退 ⇒ 撤回 amendment、恢复 V1 原文；生产默认值与测试常量均未变动，无生产行为回退需求。

## 四、Verification（可勾选验收判据）

- [ ] **V-A1 文本一致性**：ADR-0095 `:82` V1 文本与本 amendment D-A2 的替换块**逐字相等**；且 ADR-0095 的 Verification 条目编号仍为整数序列 `V1..V7` 各一条（无 `V1a`/`V1b`）；且 V1 勾选状态仍为 `[ ]`。
- [ ] **V-A2 objective 同步**：objective `:118` 条件 3 与 `:117` 条件 2 的新文本在场、旧句消除（扫描**只取当前正文段**，不扫 §11 历史台账行）；objective §10「阶段 B 筹备」条目（原 `:163-164`，行号会随编辑漂移） 已按 D-A4 拆为两段且 Gate 3 前切片写明**具名 change**。
- [ ] **V-A3 矩阵落地与注册**：矩阵测试文件位于**根 `tests/` 树**且被注册为独立 ctest target；`ctest -N` 对该 target 名**非空匹配**；在 `AGENTICDSL_BUILD_EXAMPLES=OFF` 的**干净顶层构建目录**（`cmake -S . -B <独立顶层目录>`，遵守 `scripts/check-no-nested-configure.sh` 禁嵌套 configure 规则）下 target 仍存在并通过；新增 `.cpp` 后**已重跑顶层 cmake configure**。
- [ ] **V-A4 全绿与无豁免**：126 格矩阵在 `kExpectedDefaultTurnLoop=false` 基线上全绿；DefaultContract 3 条缺省断言全执行并通过；全部用例**无** `SKIP` / `[.]` / `[!shouldfail]` / `must_realllm` 标签；门禁为 `-LE must_realllm`。
- [ ] **V-A5 判别力实验**：5 个实验（EXP-1 常量假翻 ⇒ 恰 54 格失败；EXP-2 漏改 `:167` ⇒ S1+S2 共 36 格失败、S3 仍绿；EXP-3 漏改 `:174` ⇒ 仅 S3 18 格失败；EXP-4a 路由开关旁路 ⇒ S1/S2/S3/S6/S7 共 90 格失败、S4/S5 绿；EXP-4b `mock_fallback` 空转 ⇒ 精确 45 格失败）**实际失败集合与数量与预期逐一相符**；组级判定用标签过滤后 binary 的**退出码**，精确失败格数用 Catch2 XML/JUnit 报告的 `failures` 计数对拍（标准库 XML 解析，不 grep 文本）；每个实验**只临时改指定一处**，恢复后 `git diff` 干净、命令与报告存档。**任一实验的失败集合/数量与预期不符 ⇒ 该切片不得报 AC 通过。**
- [ ] **V-A6 批准与生效门**：本 amendment 状态由 🔍 Proposed 翻为 ✅ Approved 并记录**批准日期**与审稿报告路径；**原签批日 `2026-12-21` 未被重置**；生效动作与 ADR-0095 V1 逐字替换、objective `:117`/`:118`/`:163-164` 替换、`loop-cleanup-plan-2026-12.md:101` 同步在**同一原子动作**内完成；`python3 tools/adr_lint.py`、`python3 tools/check_adr_status_parity.py`、`python3 tools/doc_metrics.py` 实测通过，并按**实测输出**同步 `docs/active-status.md` 状态计数视图（不手填计数）。

## 五、实施约束与后续

- **批准前禁止落地**：cooling-off 未满或本 amendment 未 Approved 前，允许起草文本、开 issue、设计矩阵行表（筹备先行）；**不得**把 amendment 标 Approved、**不得**生效 ADR-0095 V1 正文替换、**不得**改生产默认值（`chat_session.h:174` / `chat_session.cpp:167`）、**不得**先落测试代码（避免未批判据先落成事实）。
- **签批人**：**作者本人**。oracle 已给出口径裁决（APPROVE 方案 D），但 **oracle 的 APPROVE ≠ 作者对最终规范文本 diff 的批准** ⇒ architect 不得自行把本 amendment 翻成 ✅ Approved。
- **cooling-off**：默认应等满 24h（起点 = amendment 以 🔍 Proposed 落盘 + GitHub issue 建好并附 Self-Review Checklist）；仓内虽有作者显式覆盖先例（[ADR-0096 v1.1 amendment](adr-0096-v1-1-amendment-verification-testability.md)），但**只能由用户本人明确指令覆盖**，oracle 无权代覆盖。
- **与 stage B 的边界**：本 amendment **不改动**翻转时机；阶段 B 翻转 commit 仍受 Gate 3 四条件约束，且须与生产两处缺省 + 测试常量**同 commit** 翻转。
- **范围外相邻卡点**（本次不裁决，建议另提作者澄清）：① ADR-0095 V6 的「文档同步（`chat_session.h` 注释、README、架构文档）」与 Gate 3 条件 ④ 存在**同型时序张力** —— 翻转前把 `chat_session.h` 注释改成「默认 true」会与代码矛盾；建议随 D-A4 一并把 V6 拆为「前置迁移项（Gate 3 前）」与「新默认值注释/文档断言（随翻转 commit）」。② objective `:32-33`/`:125` 与 ADR-0095 D3/D4 的张力（objective 写「E1/E2/E3 最小闭环前不得默认翻转」vs D4 写「不需要等待完整 E1/E2」）需在翻转前澄清，否则即便本次循环解除且 Gate 3 全绿，仍可能被字面拦住阶段 B。
- **关系声明**：本 amendment **不修订** ADR-0090 的循环归属、不改 ADR-0091 的能力位语义、不改 ADR-0095 D1–D5；仅修正 V1 的**可测形式**与 Gate 3 条件 ③ 的**放行口径**。
