# ADR-0095 v1.1 amendment（路由兼容矩阵可机判形态）审稿记录

**日期**: 2026-12-27
**审查对象**: `docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md`（🔍 Proposed）
**审查链**: oracle（口径裁决）→ critic（文本核对）
**产出归属**: architect（`.rddf/reviews/**`）

---

## 一、oracle 口径裁决（2026-12-27）

**判定**: APPROVE —— 批准**第四案 D** 作为落盘口径；原 A/B/C 三案**原样均不批准**。

**裁决依据（关键事实链，均已实测确认）**：

1. **主循环依赖属实**：Gate 3 条件 3（objective `:118`）要求 V1/V2/V3「在默认配置下全绿」，而 ADR-0095 `:82` V1 写死终态断言「缺省与 `true` 走 harness」；当前三处缺省均 `false`（`chat_session.h:174`、`chat_session.cpp:167`、`chat_session.cpp:148,157`）⇒ 翻转前缺省格必走 legacy，V1 按字面必红。
2. **更深一层根因（超出 A/B/C 的讨论面）**：V1 字面**不只在翻转前为假，翻转后也为假** ——
   - `provider=缺失` 且 `enable=true` ⇒ 走 `chat_session.cpp:889-904` 的 ChatSession 层 fail-fast，**既不进 `AgentHarness::run`，也不调 `loop/run`**；
   - `能力位=缺失` ⇒ 在首次 provider 调用前以 `CapabilityUnknown` 返回（`agent_harness.cpp:335-345`），provider `generate` 计数为 0。
   ⇒ 二态断言「走 harness 还是 legacy」装不下这两类格；仅调「缺省格期望值」救不回来。
3. **观测面两处陷阱**：`ChatResult.error_code` 在两条 fail-fast 路径上均为空串（唯一赋值点 `chat_session.cpp:968`）；ChatSession fail-fast 也发 `harness.run.error`（`:899-903`）⇒ 不能用该事件判「走了 harness」。
4. **「在默认配置下」与 `mock/real` 多解**：`AgentConfig.provider` 缺省字符串 `"mock"`（`chat_session.h:165`）**不自动注入 `turn_provider_`**；真 LLM 不可作离线前置（CI `-LE must_realllm`；实测真 LLM 10/14 因余额/网关失败）。离线确定旋钮是 `chat_session.cpp:1031` 的 `mock_fallback`。
5. **V3 未落地 + change 归属二次互锁**：V3 弃用信号未实施（`loop-cleanup-plan-2026-12.md:102`）；D1 的 `bool` 不区分「未设置」与「显式 false」⇒ 信号断言须按「**有效值是否为 false**」写；objective `:163-164` 的「须等 Gate 3 四条件同时满足」使条件 ③ 要求的矩阵在该 change 内无合法载体。

**方案 D 核心**：V1 单条不拆号 + D1–D5 不动 + 四态 `RouteClass` 真值表（126 格 = 7 开关形态 × 3 provider × 3 能力位 × 2 mock）+ 测试**字面量常量** `kExpectedDefaultTurnLoop` 驱动缺省格期望（严禁由 `AgentConfig{}`/解析结果初始化，否则退化为恒真式）+ 独立 DefaultContract 对拍生产三处缺省来源 + 阶段 B 前 V1 保持 `[ ]`（不预勾）+ 矩阵落**根 `tests/` 树**（仅置 examples 树则 CI 不编译不注册 ⇒ Gate 3 拿「空集绿」放行）+ 5 个判别力实验。

**签批与 cooling-off 裁决**：**签批人必须是作者本人**；**oracle 的 APPROVE ≠ 作者对最终规范文本 diff 的批准**；默认应走满 24h cooling-off（仓内虽有覆盖先例，但只能由用户本人原话指令覆盖，oracle 无权代覆盖）。批准前允许起草文本/开 issue/设计矩阵行表（筹备先行），**不得**标 Approved、**不得**生效 V1 正文替换、**不得**改生产默认值、**不得**先落测试代码。

**范围外相邻卡点（oracle 提出，本次不裁决）**：① ADR-0095 V6「文档同步」与 Gate 3 条件 ④ 的同型时序张力（翻转前改 `chat_session.h` 注释会与代码矛盾）；② objective `:32-33`/`:125` 与 ADR-0095 D3/D4 的张力（objective「E1/E2/E3 最小闭环前不得默认翻转」vs D4「不需要等待完整 E1/E2」）—— 若不在翻转前澄清，即便本次循环解除且 Gate 3 全绿，作者/verifier 仍可能被 `:125` 字面拦住阶段 B。

## 二、critic 文本核对（2026-12-27）

**结论**: 见 §三。

## 三、本次落盘对照

| 落点 | 状态 |
|---|---|
| `docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md` | ✅ 已起草（🔍 Proposed） |
| ADR-0095 头部修订指针行 | ✅ 已加（标 Proposed，未生效正文替换） |
| ADR-0095 `:82` V1 逐字替换 | ⏸ **未执行** —— 须作者批准 + 24h cooling-off 后与 objective 同步原子生效 |
| ADR-0095 `:92` 实施顺序注 | ⏸ 同上 |
| objective §9.2 条件 2/条件 3 替换 | ⏸ 同上 |
| objective §10「阶段 B 筹备」条目拆两段 + 具名切片 | ⏸ 同上（具名 change 名须在报批时填实） |
| objective `:9.2` Gate 4 / Gate 3 **状态**行 + §10 R1/R2/阶段B/指针条目 + §11 台账 | ✅ **已执行**（纯状态订正，不改任何 gate 判据语义、不动生产默认值） |
| `docs/architecture/loop-cleanup-plan-2026-12.md:101` 同步 | ⏸ 同上（批准后同批生效） |
| ADR-0023 v1.1 指针回填 + V1–V5 勾选 | ⏸ 待 architect 侧单独回填（与本 amendment 无关，无批准门） |
| ADR-0094 `:4` 头行「D4 / D6 仍 pending E2」订正 | ⏸ 待 architect 侧单独回填（同上） |

## 四、作者待裁决清单（提交 issue 一次性签批）

> **状态：已于 2026-12-27 14:52 UTC 签批（5 项全部同意；cooling-off 不覆盖）—— 详见 §五。**

1. V1 四态真值表与 `kExpectedDefaultTurnLoop` 字面量常量口径（126 格 / 4 态 / DefaultContract 三方对拍）；
2. V1 整条 `[x]` **推迟**到阶段 B 常量翻 `true` 后（Gate 3 只验全绿、不预勾）；
3. objective `:117` / `:118` 条件 2 与条件 3 的同步文本；
4. objective `:163-164` 拆出「Gate 3 前具名可实施切片」（含矩阵 + V3 `false` 弃用信号 + V6 前置迁移项）与「Gate 3 放行后切片」；
5. **原签批日 `2026-12-21` 不变**（防误从 amendment 批准日重算一个 Sprint 把阶段 B 再推一月）+ 24h cooling-off 计时与覆盖规则。

**同时请澄清（范围外相邻卡点，非本 amendment 阻塞项）**：
- V6 文档同步是否随 D-A4 一并拆为「前置迁移项」与「随翻转 commit 收尾项」；
- objective `:32-33`/`:125` 与 ADR-0095 D3/D4 的口径张力如何在翻转前消解。

## 五、作者签批记录（2026-12-27 14:52 UTC）

**裁决**：5 项打包签批 —— **全部同意**；**不覆盖 24h cooling-off**（等满 24h）。签批入口 = GitHub issue [#30](https://github.com/chisuhua/HydraForge/issues/30)（评论 `issuecomment-8123091120`）。

| # | 待裁决项 | 裁决 |
|---|---|---|
| 1 | V1 四态真值表 + 字面量常量 `kExpectedDefaultTurnLoop` 口径（126 格 / 4 态 / DefaultContract 三方对拍） | ✅ 同意 |
| 2 | V1 整条 `[x]` 推迟到阶段 B（Gate 3 只验全绿、不预勾） | ✅ 同意 |
| 3 | objective §9.2 条件 2 / 条件 3 同步文本 | ✅ 同意 |
| 4 | §10「阶段 B 筹备」拆两段（Gate 3 前具名切片 = `loop-default-path-convergence` / Gate 3 放行后切片） | ✅ 同意 |
| 5 | 原签批日 `2026-12-21` 不变 + cooling-off 计时与覆盖规则 | ✅ 同意（**不覆盖**） |

**cooling-off**：起点 = issue #30 创建时刻 **2026-12-27 12:50 UTC** ⇒ 到期 **2026-12-28 12:50 UTC**。

**到期后须执行的原子动作（AC-13，同一原子动作内完成，缺一不算生效）**：

1. `docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md` 状态 🔍 Proposed → **✅ Approved**（记录批准日期 2026-12-27 + 审稿报告路径；**原签批日 2026-12-21 不重置**）；
2. `docs/adr/adr-0095-default-loop-path-convergence.md` §五 **V1 逐字替换** = 本 amendment D-A2 的替换块（逐字相等）+ `:92` 实施顺序注 + 头部修订指针行更新；
3. `.rddf/roadmap/objectives/objective-loop-runtime-hardening.md` §9.2 条件 2 / 条件 3 同步（D-A5 逐字替换块）+ §10「阶段 B 筹备」按 D-A4 拆两段（具名 change = `loop-default-path-convergence`）；
4. `docs/architecture/loop-cleanup-plan-2026-12.md:101` 同步（D-A6）；
5. `python3 tools/adr_lint.py` / `python3 tools/check_adr_status_parity.py` / `python3 tools/doc_metrics.py` 实测通过 + `docs/active-status.md` **按实测输出**同步（不手填计数）+ `docs/adr-management/relationships.md` 重生成。

**到期前的硬边界（当前仍生效）**：不得改 ADR-0095 V1 现行文本、不得把 amendment 标 Approved、不得改生产默认值（`chat_session.h:174` / `chat_session.cpp:167`）、不得落测试代码、不得实施 T1。

**两项范围外澄清仍未回复**（不阻塞生效动作，留待作者后续裁决）：① V6 文档同步是否随 D-A4 拆为「前置迁移项 / 随翻转收尾项」；② objective `:32-33`/`:125` 与 ADR-0095 D3/D4 的口径张力。
