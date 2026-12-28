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
4b. **D-A7 落点**（已补充签批 2026-12-27 15:47 UTC，见 §六）：objective「窗口事实」段与 Gate 4 定义段**逐字替换**（D-A7(a)）+ ADR-0095 实施顺序句末追加 v1.1 注（D-A7(c)）+ objective 旧「Gate 4 状态（2026-12-25 更新）：未开」行替换为历史快照行 + 「在裁决落盘前不得按任一方案实施兼容矩阵」警示行失效标注（D-A7(c)；引文按 objective 实文逐字，勿简写）；
5. `python3 tools/adr_lint.py` / `python3 tools/check_adr_status_parity.py` / `python3 tools/doc_metrics.py` 实测通过 + `docs/active-status.md` **按实测输出**同步（不手填计数）+ `docs/adr-management/relationships.md` 重生成。

**到期前的硬边界（当前仍生效）**：不得改 ADR-0095 V1 现行文本、不得把 amendment 标 Approved、不得改生产默认值（`chat_session.h:174` / `chat_session.cpp:167`）、不得落测试代码、不得实施 T1。

**两项范围外澄清的处置状态**：已于 2026-12-27 形成 D-A7 并获作者同日 15:46 UTC 补充签批（见 §六），不再属于「未回复、留待后续裁决」事项；其生效随上方第 4b 项进入同一原子动作。

## 六、D-A7 补充口径审查（2026-12-27，oracle REJECT → 按意见修订）

**触发**：作者于 2026-12-27 就上述两项范围外澄清给出方向性裁决（同意按建议推进）⇒ 起草 **D-A7**（objective 两处逐字替换块 + V6 文档同步时点拆分）送审。

**oracle 判定（ses_d47d9353bffefO5kCHjo7aE2mP）：REJECT**（针对草案原样文本；分轨方向与 (b) 切片方向正确）。主要 finding：

1. 草案 A 段把豁免挂在「D4 明文」括号句上，而 D4 只逐字豁免「完整 E1/E2」、**未逐字提 E3** ⇒ 论证挂点错误；「当前不构成阻塞」的条件式残影与规范句互相拉扯；「E1/E2/E3.5 全 SHIPPED」遗漏 E3 主体与 ADR-0097 V3/V4 的**范围限定**闭合；原句「demo/config …… 或默认翻转」还可能误伤**单个 demo 显式 `enable_turn_loop: true`**（阶段 A 本就允许）。
2. 草案 B 段未明文禁止**阶段 B 翻转 commit 顺带解 demo pin** ⇒ demo（`config.json` 的 `agent.tools` 已含 `loop/meta_loop`、无 `enable_turn_loop` 键）会在无人单独裁决的情况下被动滑入默认暴露，撞 objective `:132` 与 V7 首句。
3. A/B **不在**原生效清单（amendment 头部 / V-A2 / V-A6、improvement AC-13、审稿记录原子动作清单）⇒ 「生效了但没改 A/B」或「改了 A/B 被判清单外」；另 `:92`/`:93` **实施顺序注**被多份清单要求执行却全文无替换文本；objective §9.2 的旧 Gate 4 未开状态行与「待裁决 / 未做」快照仍在当前正文；多份历史 improvement 与 §11 台账里的「E1/E2/E3 是阶段 B 前置」字样缺判据优先级兜底。
4. D-A7(b) 只「登记归属」不足以消除与 Gate 3 条件 4「V6 **逐条处置完毕**」的字面冲突（V6 含文档同步）⇒ 须在 amendment 内写明**条件 4 的核验解释**（不改条件 4 文字）；另 T1 的 C 类行若「按翻转后语义更新期望」会在翻转前变红 ⇒ T1 只允许显式 pin 当前有效值，其余改标 T2。
5. **D-A7 不在 5 项打包签批范围内** ⇒ 须作者**补充签批**；cooling-off 到期时刻（沿用原起点 / 自补充签批重算 24h）只能由作者定。

**已按意见修订**（D-A7 (a)/(b)/(c) 全文 + V-A7 + 生效挂接清单：amendment 头部 / V-A2 / V-A6 / §五、improvement AC-13 / AC-7 / T1 同步项 / V6 清单口径与分组、审稿记录 §五 原子动作清单）。

**作者补充签批（2026-12-27 15:47 UTC）**：D-A7 全文 **批准**（含 (b) 的 Gate 3 条件 4 核验解释与 (c) 的实施顺序注、判据优先级条款）；**cooling-off 沿用原起点**（issue #30 创建 2026-12-27 12:50 UTC ⇒ 到期 **2026-12-28 12:50 UTC**；范围扩展经作者明确确认，不重算 24h）。凭据：issue #30 评论 `issuecomment-8124148911`（请求）+ `issuecomment-8124182170`（裁决）。**签批分离记录（不倒签）**：5 项打包签批 = 2026-12-27 14:52 UTC（`issuecomment-8123091120`）；D-A7 补充签批 = 2026-12-27 15:47 UTC；ADR-0095 原签批日 `2026-12-21` **不变**（Gate 3 条件 1 不重计时）。

**当前状态**：D-A7 已获签批 ⇒ 原 5 项 + D-A7 在**同一原子动作**内于 cooling-off 到期（2026-12-28 12:50 UTC）后生效；到期前 amendment 维持 🔍 Proposed、ADR-0095 V1 现行文本不变、不改生产默认值、不落测试代码、T1 不开工。

**闭合复审后的 6 处非决策语义修正（作者 2026-12-27 16:22 UTC 确认接受，issue 评论 `issuecomment-8124888944`）**：

| # | 落点 | 修正（逐字，oracle 指定） |
|---|---|---|
| F4(ii) | improvement `:293`（V6 清单「分类口径（机判）」C 类定义行） | 消除「或按翻转后语义更新期望」⇒ 改为「默认归 T1，T1 只允许显式 pin `false`；需按新默认值改期望的行必须先改标 T2」 |
| N1 | improvement `:310`（C 类汇总行的机判方式） | 改为「仅对机读清单中「阶段」字段等于 `T1` 的 C 类**明细行**逐行断言（按表格列解析，禁止全行 `grep true`）」—— 原写法自匹配且误伤合法 T1 登记行 |
| N2 | amendment `:200`（§五 范围外相邻卡点条）/ 审稿记录 `:84`、`:89` | 状态词改为「已由 D-A7 裁决 + 已获补充签批」（原文保留在括号内作历史登记） |
| N3 | amendment V-A7 / V-A2 | V-A7「Gate 3 四条件与 Gate 4 三项前置逐字未变」⇒「**未被本条改动**（核验基准：条件 2/3 与 D-A5 替换块逐字相等，条件 1/4 与 Gate 4 三项前置对拍生效前原文逐字相等）」（原写法会被同 commit 的 D-A5 改条件 2/3 自相否决）；V-A2「（D-A7 生效后追加）」⇒「（D-A7 同批生效核验）」 |
| N4 | amendment `:13`、`:158`、improvement `:24` | AC 映射索引 `V-A1..V-A6` ⇒ `V-A1..V-A7`（新增 V-A7 后索引不留缺口） |

**定向自检（oracle 指定，已跑全绿）**：`或按翻转后语义更新期望` 在 improvement 中 0 命中；amendment / 审稿记录中 `待补充签批` / `本次不裁决` / `仍未回复` 仅余历史引述行；amendment 中 `V-A1..V-A6` 0 命中；V-A7 含「条件 2/3 与 D-A5 替换块逐字相等」；`adr_lint` / `docs_drift_audit` / `check_adr_status_parity` / `gen-improvement-index --check` / `check_improvement_ledger` / `check_rddf_status` 全 exit 0。

**签批时刻分离记录（不倒签，以凭据评论落盘时刻为准）**：5 项打包 = 2026-12-27 14:52 UTC（`issuecomment-8123091120` @14:52:19）；D-A7 补充签批 = 2026-12-27 15:47 UTC（`issuecomment-8124182170` @15:47:04；请求 `issuecomment-8124148911` @15:45:24）；6 处修正确认 = 2026-12-27 16:22 UTC（`issuecomment-8124888944` @16:22:06；请求 `issuecomment-8124305210` @15:53:14）。

**critic 审稿（ses_d47b24768ffePxuryHdVUvh1Vk）：APPROVE_WITH_CONDITIONS / mergeable=yes / scope_exceeded=false / BLOCKER 0** —— 三个 focus 逐条核对通过（与 D4/D3/V7 逐字相符；ADR-0094/0096/0097 全文无「阶段 B / 默认翻转」类表述可被推翻；判据优先级未留「无人负责」空白；生效链挂接完整，且与 D-A5 / D-A6 的目标段落互不重叠）。**SHOULD_FIX（已处置）**：§五「D-A7 补充签批」条补「已闭合」状态括注（原文保留，避免生效执行者把「原 5 项单独生效」误读为仍可选）。**NIT（已处置）**：审稿记录 §五 4b 的警示行引文补「按任一方案」（按 objective 实文逐字，否则 grep 定位 0 命中）；amendment `:200`「（原文保留：…）」括号补配对闭合。**NIT（留 notes，不改）**：amendment 头部 ⚠ 行内联枚举 D-A7 全部落点（约 200 字），与 V-A6 / §五 4b / AC-13 共 4 份副本存在漂移面 —— 改指针可降漂移，但头部显式枚举是生效前的安全网，本轮**保留**（V-A7 逐落点判据可兜底）。**cooling-off 到期沿用原起点 = 2026-12-28 12:50 UTC**（作者 15:53 UTC 明确确认，不重算 24h）。

---

## 七、生效执行审稿（2026-12-28 · ADR-0095 v1.1 amendment 生效原子动作）

> **本节是「生效执行」环节的审稿落痕**（architect 在收口时从审查者输出誊写；审查者一律只读）。
> **本路径未启用 `rdd-planner`**（oracle 条件④ 留痕）：本次为 architect 执行**作者已签批**的 ADR-0095 v1.1 AC-13
> 跨文件原子生效（7 个落点须同一 commit 落地，缺一不算生效），**非 planner 阶段** ⇒ objective 的 frontmatter
> `owner: rdd-planner`、§11 append-only 台账历史行**均不变**；按用户裁决**临时**纳入**单一** objective 文件
> 于 `arch_paths`（精确文件路径，非目录），**下一 commit 立即收回**。

### 7.1 oracle（治理面审查 · 扩写集决策）

**治理面判定: PASS-WITH-NOTES**（会话 `ses_d4297ebf9ffeCGUcL2CX6vBHsX`）。四条提问的结论：

| 提问 | 结论 | 落地 |
|---|---|---|
| Q1 双写者冲突 | **不构成不变式违例**（「同一工件单一写入者」的判定体管 agent 角色 vs skill `owns` 的执行路径仲裁，非角色 allow 集合不得相交——builder 的 `**` 本就与所有角色写集相交且被明文接受）；最小处置三件套 = ①按**文件**而非目录收窄 ②动作后 1 commit 收回 ③留痕（本节 + commit message） | 3→4 条精确路径；收回 commit 见 7.4；本节即留痕 |
| Q2 状态看板 / 生成物归属 | **不会失去归属**（`arch_paths` 只对 architect 做增量并集，不剥夺 builder 写权）；`relationships.md` **只许脚本重生成、禁手编**；`active-status.md` 只按 `doc_metrics.py` 实测改计数 | `python3 tools/adr_relationships.py` 重生成 ✓；active-status 只改实测计数 ✓ |
| Q3 更小替代（拆 active-status/relationships 到动作后独立 commit） | **排除**：①偏离签批清单第 5 项字面 ②`docs_drift_audit.py` 场景 6 会判 DRIFT ⇒ commit 门拒；改「不 stage」则落出自红 HEAD ③objective 逼你扩 `arch_paths` 一步也省不了 ④成本反而更高 | 不拆 ✓ |
| Q4 后续漂移 | `--refresh` 会冲掉手写条目 ⇒ **窗口内禁跑**；`--check` 对文件路径报 STALE 属**目录型 schema 误报**，勿据此 refresh；「临时 + 立即收回」不是长期缺陷 | `arch-docs.json` 的 `notes` 字段已逐条标注 ✓ |

另：**`exclude_paths` 不被写集实现读取**（`lib/`、`plugins/` 零引用）⇒ 不能用它做局部豁免或 carve-out；
**靠 shell 绕过 `edit`/`write` 门控不可行**（commit 门对**每个暂存文件**仍调 `decideWrite`）。

### 7.2 critic（arch 档审稿）

**APPROVE_WITH_CONDITIONS / mergeable: yes / scope_exceeded: true / BLOCKER 0**（会话 `ses_d42866d27ffePc8YHOGcGo025C`，
`review_profile: arch`）。focus 三条：①逐字落地 vs 签批文本 —— **通过**（D-A2 / D-A5 条件 2·3 / D-A6 / D-A7(a) A·B /
D-A7(c) 快照行·顺序注 与落地文本**逐字相等**（机判），三处构造性落地均未越签批范围）②文档内自洽与快照口径 ——
**不构成 BLOCKER**（D-A7(c) 明文预先授权「快照行保留 + 判据优先级」，Gate 3 条件 1/4 与 Gate 4 三项前置未被改动）
③临时扩写集口径 —— **有据的临时豁免**（决策有据四要件齐：精确文件路径 / notes 申明 / 回滚路径 / oracle 裁决 + 备选排除留痕）。

### 7.3 逐条 finding 处置（5 SHOULD_FIX + 3 NITS，全部已处置或已登记）

| # | finding | 处置 | 落点 |
|---|---|---|---|
| SHOULD_FIX 1 | 审稿记录缺 §七，而 3 处已指向它（悬空引用） | **已修**：本节落盘，含生效执行逐条 finding 处置 + 三处构造性落地改写前后对照 + oracle 条件④ 留痕 | 本节 |
| SHOULD_FIX 2 | `docs/README.md` 缺 `adr-0095-v1-1-amendment` 行（`STATUS-GLOSSARY.md:43-44` 规则 2 = MUST 同 commit 同步） | **已修**（用户裁决「扩第 4 条并同 commit 补登」）：`arch_paths` 临时加第 4 条精确路径 `docs/README.md`，在**翻牌的同一 commit** 补 2 行 —— 本轮 `adr-0095-v1-1-amendment` + **存量缺口** `adr-0096-v1-1-amendment`（该 amendment 于 2026-12-22 翻牌时同样未登记 ⇒ 同一 MUST 规则的存量违例，一并补齐）；第 4 条随其余 3 条在下一 commit 一并收回 | `docs/README.md` + `.rddf/config/arch-docs.json` |
| SHOULD_FIX 3 | objective `:130` 现行口吻警告行与已生效 D-A5 条件 3 同屏拉扯；`:121` 同时引用已不存在的旧 `:82` V1 文本 | **已修**：`:130` 加与 `:126` 同型的**快照/失效标注**（循环依赖已由 D-A5 消解；条件 ①/②/④ 未变；verifier 只读四条件正文与当前证据；本行按 D-A7(c) 的快照刷新时点随 T1 完成一并更新）；`:121` 的 ③ 加「本行为 2026-12-27 快照口径；所引 `:82` V1 旧断言已被 D-A2 逐字替换」括注 | `.rddf/roadmap/objectives/objective-loop-runtime-hardening.md:121,130` |
| SHOULD_FIX 4 | 边界口径澄清登记：V4 证据切片测试代码于 2026-12-28 13:5x UTC 落地（cooling-off 已到期、但 amendment 当时仍 🔍 Proposed）⇒ 边界字面被越过 | **已登记**（见 7.5）。实质判断：本边界（amendment §五「未 Approved 前……不得先落测试代码」）的目的条款是「避免**未批判据**先落成事实」，而 V4 判据属 ADR-0095 **已决**文本（2026-12-21 签批）、本 amendment **未修订 V4** ⇒ 不构成该边界所指情形。**范围澄清登记**：该边界所指「测试代码」= 本 amendment 修订/引入的判据（V1 矩阵 + V3 `false` 分支弃用信号 + D-A4 两段切片），不含 V4 取消域证据。**待作者确认**（登记动作，非新决策） | 本节 7.5 |
| SHOULD_FIX 5 | oracle 条件④ 留痕 + 收回纪律无机判保障 | **已修**：留痕在本节 + commit message；**收回验收判据**见 7.4（`arch_paths` 收回后仅剩 3 目录 + `git diff <动作前 commit> HEAD -- .rddf/config/arch-docs.json` 为空） | 本节 7.4 + commit message |
| NIT 1 | impl-scope 配套件 `:4` 自述「评审通过 2026-12-27」时序易误读 | **已修**：加括注「**评审通过 2026-12-27 指父 amendment 的评审**；…**本配套件生成于 2026-12-28**，本身未经独立评审」 | impl-scope 配套件 `:4` |
| NIT 2 | `SKIP` 假阳性的**根因修法**（`tools/docs_drift_audit.py` 的 `NON_IMPLEMENTED_SYMBOLS` 增 `SKIP` 具名豁免）属 **builder 写集** | **已登记待移交**（写在配套件的「根治修法」段；`tools/**` 不在 architect 写集 ⇒ architect 不可写）。本次按工具提示的既有解法（impl-scope 配套件）落地 | impl-scope 配套件 |
| NIT 3 | `relationships.md`（Approved 70 / Proposed 7）与 `doc_metrics`（78 / 11）计数域不同 | **已记录**（扫描范围有意不同，勿跨文件互抄口径） | 本节 |

### 7.4 临时扩写集的收回纪律（可机判验收）

| 项 | 判据 |
|---|---|
| 扩权范围 | `arch_paths` 临时加 **4 条精确文件路径**（objective 单文件 / `docs/active-status.md` / `docs/adr-management/relationships.md` / `docs/README.md`），**不含目录** ⇒ `matchesPattern` 只放行该文件本身 |
| 收回时机 | **下一 commit（同一会话内）** 立即收回 ⇒ 恢复 `arch_paths` = `docs/adr` / `docs/architecture` / `docs/specs` 三目录、`exclude_paths: []`、删临时 `notes` |
| 收回验收 | ① `git diff <动作前 commit> HEAD -- .rddf/config/arch-docs.json` **为空** ② `python3 -c "import json;print(json.load(open('.rddf/config/arch-docs.json'))['arch_paths'])"` 输出仅 3 个目录 ③ 窗口内**禁** `arch-docs-init.sh --refresh`（会用 survey 结果覆盖整份配置、静默丢失手写条目）；`--check` 对这 4 条文件路径报 STALE 属**目录型 schema 误报**，勿据此 refresh |
| planner 写权 | 扩权**不收回** planner / `rdd-planner` 对 objective 的写权（`arch_paths` 只对 architect 做增量并集）；收回后 objective 的唯一写入者恢复为 planner |

### 7.5 边界口径澄清登记（待作者确认）

ADR-0095 v1.1 amendment §五「批准前禁止落地」含「**不得**先落测试代码（避免未批判据先落成事实）」。V4 取消域证据切片
（`loop-harness-cancel-domain-evidence`，测试代码 commit `a3a53ebe`）于 **2026-12-28 13:5x UTC** 落地 —— cooling-off
（2026-12-28 12:50 UTC）已到期，但 amendment 当时仍 🔍 Proposed ⇒ **时间状语字面在效力中**。

**范围澄清（登记，非新决策）**：该边界所指「测试代码」= **本 amendment 修订/引入的判据**（V1 路由矩阵 + V3 `false`
分支弃用信号 + D-A4 两段切片），**不含** ADR-0095 V4 取消域证据 —— V4 条目文本属 2026-12-21 已决内容、本 amendment
**未修订 V4**（D-A1 明文「只改 V1 的**断言形式**，不动 D1–D5」），故 V4 断言不属「未批判据」⇒ 不构成该边界所要防的
「未批判据先落成事实」情形。**待作者确认**（若作者认为边界字面须从严，则需另行裁决 V4 切片证据的处置）。
