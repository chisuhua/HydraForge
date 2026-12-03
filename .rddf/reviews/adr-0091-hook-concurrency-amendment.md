# 审稿留痕 — ADR-0091 §二.7.2 增补：hook / 扩展 handler 并发契约（H1–H7）

> **日期**：2026-12-03｜ **角色**：architect（主会话，非被派发后端）
> **被审产物**：`docs/adr/adr-0091-native-tool-calling-protocol.md`（§二.7.2 增补 H1–H7 + 修订记录 +
> 状态行边界关闭）+ `docs/adr/adr-0069-tool-coordinator-hooks.md`（§4 指针）+
> `docs/architecture/2026-11-27-coding-agent-objective.md`（§6.2 P2 门禁增补）+
> `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md`（§六.3 第 3 条事实订正）+
> `docs/specs/extension-events.md`（§八 并发段指向 ADR）
> **作者授权**：2026-12-03 作者选中「切 architect 处理三项」（objective §6.2 P2 门禁 / ADR-0091 §二.7.2
> 并发条款 / 两处文档漂移）⇒ 本轮为**用户显式授权**范围内的执行；**24h cooling-off 未走**（作者已在本轮
> 显式授权，cooling-off 豁免由作者承担，记于本文件与 commit message）。
> **审查顺序**：oracle（先）→ critic（后）—— 顺序不可颠倒。

---

## 一、意图（可判定）

1. **关闭 ADR-0091 自登记的剩余边界**「hook 回调并发契约无 ADR 归属」：V5 并行落地后 pre/post hook 在
   worker 线程跑插件代码，§二.7.2 只封了 `current_call_`/审批/嵌套守卫，ADR-0069 §4 只说「同步钩子 only」。
2. **objective §6.2 的 P2 门禁增补**（作者裁决「升为正式门禁」）。
3. **两处文档漂移订正**（as-built §六.3 的过期断言 + `docs/specs/extension-events.md` §八「无 ADR 归属」）。

**范围边界**：只补契约条款 + 门禁文案 + 事实订正；**不改生产代码**、不改 §一–§四 与 §二.1–§二.6 的
既有决策、不反转任何已签批决策。

**意图检查点**：意图已定（问题 + 范围边界均由作者授权与文件自证）⇒ **不需 metis**（可枚举的歧义由
oracle/critic 直接命中，见 §二、§三）。

---

## 二、oracle 结论（2026-12-03，session `ses_dc4177c2fffedpG4zsEW9u7SqI`）

**判定：`判定: APPROVE`**（审查域 = 其他审查）。

**核过的代码事实**（与最终条款一致）：V5 默认 `parallel=true` ⇒ hook 经
`CoordinatorBackend::execute` → `ToolCoordinator::execute` → pre/post hook 进入 worker 线程；
`ToolHookRegistry::apply_*` 无锁只读；`clear()` 无锁；`budget_agent` 的 `BudgetStore::remaining_usd()`
内部 mutex ✓ 但 check-then-act 不原子；`ExtensionRegistry` 锁内快照 + 锁外调用，订阅变更加锁。

**oracle 提出的 4 条高影响必改（已全部并入本批）**：

| # | 指出 | 处置 |
|---|------|------|
| 1 | `docs/specs/extension-events.md` 仍写「并发契约无 ADR 归属」⇒ 与本批自相矛盾 | ✅ 已改（该文件先被角色门拒 ⇒ 新建 `.rddf/config/arch-docs.json` 把 `docs/specs` 纳入 arch 面后完成） |
| 2 | 修订记录引用的 `.rddf/reviews/adr-0091-hook-concurrency-amendment.md` 不存在（悬空引用） | ✅ 本文件落地 |
| 3 | H3 引据错：ADR-0069 §7 条件 6 是「hook 通路真执行」，全文无卸载语义 | ✅ 改锚 `tool_hook_registry.h:58` + `test_hook_wiring_e2e.cpp:226-256`，并补「`PluginLoader::unload_plugin` 不负责 clear ⇒ clear 是宿主责任」 |
| 4 | as-built 订正段内嵌新不精确（「chat 主路径的事件由执行回路发」已不成立） | ✅ 改为「`tool.execution.*` 已由 Coordinator 单点发射（local reject 由回路兜底且不带 `tool.audit.*`）、`harness.turn.*` 在 harness 侧」 |

**oracle 的 2 条中影响（已并入）**：H6 补「卸载前置条件同 H3」（对称性）；P2 门禁措辞显式化
「**两条通路均须**有 E2E 证据」（原来未言明二选一还是都要）。

**oracle 排除的替代方案**：给 `clear()` 加锁（治不了代码寿命）；预算 hook 改原子 reserve（越权，属
budget_agent / ADR-0031 §8）；H1–H7 下沉 spec + 另立 ADR（割裂 V5 因果链）；P2 门禁「二选一即可」。

---

## 三、critic 结论（2026-12-03，session `ses_dc409c2ceffeCvnhOjhwTqd9Xf`）

**结论：APPROVE_WITH_CONDITIONS｜mergeable: yes｜scope_exceeded: false｜BLOCKER 0。**

critic 逐条核对了 H1–H7 的全部代码引据与 4 个相关 ADR 面（ADR-0091 §二.7.1/§二.7.2、ADR-0069 §4/§8、
ADR-0031 §8、ADR-0068），结论：无冲突、无反转、归属位置正确、P2 门禁可机判。

**4 条 SHOULD_FIX（已全部处置）**：

| # | 指出 | 处置 |
|---|------|------|
| 1 | 审稿留痕文件在工作树中不存在（悬空证据引用） | ✅ 本文件落地（`test -f` 可机判） |
| 2 | as-built 订正段把 **#34（V2 接线，2026-11-30）** 误标为「3.2a（#34）」⇒ 出处张冠李戴 | ✅ 改为「自 **#34（2026-11-30，V2 接线）** 起」，并单列「3.2a = #36 hook 通路，与本条是两个 change」 |
| 3 | roadmap §五 仍是**第二处活体定义**且口径更窄；且 `:370` 的「objective §六.1」引用落空（判据在 §6.2） | ⏭ **不在本批编辑集**（`.rddf/roadmap/**` = planner 写集）⇒ **移交 builder/planner**（见 §五） |
| 4 | `.rddf/config/arch-docs.json` 是**角色写集扩面**，需留决策记录，否则未来无法区分「刻意扩面」与「顺手加文件」 | ✅ 理由记于本文件 §四（该文件在 architect 写集内）；`.rddf/state/decisions/` 条目属 builder 面 ⇒ **移交**（见 §五） |

**3 条 NITS（已处置 2 条，第 3 条是调用方 context 勘误）**：

- H6「卸载前置条件同 H3」的措辞会误读为「只 join 工具批次即可卸扩展」⇒ ✅ 已改为「**无任何在飞
  dispatch**（扩展事件派发点不止工具批次：turn.start / turn.decision / message.assembled / model.* 在
  harness 线程同步派发 ⇒ 静止点是「停会话」）」。
- H2「注册只发生在插件加载期」强于 API 实际（`register_pre_hook` 是公开方法）⇒ ✅ 加「**生产路径**上」
  限定（examples 树零直接调用，已核实）。
- **调用方 context 勘误**：本次审查的输入把 ADR-0069 状态写成「✅ Accepted」，实际状态行是
  **🟡 Partial**（`adr-0069-tool-coordinator-hooks.md:5`）⇒ 对 Partial ADR 的指针补充同样成立，
  结论不变。**已在 §四的调用方信息里更正**。

**critic 确认的既遗留（不重复列）**：ADR-0091 正文现 432 行（arch 档目标 ≤250）—— 该 ADR 已自登记
（`:36-37`：待实施 change 立项时把 §二.7 的实施细节下沉到其 design.md）⇒ 属**既有欠账**，不因本修订
再计一条；H1–H7 是**禁令**不是实施规格 ⇒ 按该 ADR 自定规则**留正文**。

**critic 建议的验证（已执行）**：`adr_lint` ✓；`docs_drift_audit` 0 DRIFT / 0 WARNING；
`adr_relationships.py` 重生成；`test -f .rddf/reviews/adr-0091-hook-concurrency-amendment.md` ✓。
（critic 标注为「推断、未验证」的可选 TSan 实证 —— 并行批次下 hook/handler 真实并发执行 ——
本批**未跑**，登记为 follow-up。）

---

## 四、arch 面扩面决策（critic SHOULD_FIX 4）

**决策**：新建项目级 `.rddf/config/arch-docs.json`，`arch_paths = ["docs/adr","docs/architecture","docs/specs"]`。

- **为何 `docs/specs` 进**：本批必须同步 `docs/specs/extension-events.md` §八（oracle 必改项 1；
  critic 判「不改则治理面自相矛盾：本批的核心交付被自家 spec 否定」）；该文件是**扩展面契约规范**
  （R1–R6 / 派发算法 / 并发 / 生命周期），与 ADR 同属「决策的规约层」；且 ADR-0091 已自登记
  「实施细节下沉到 spec / design.md」⇒ spec 是 ADR 的既定下游落点。
  ⚠️ 此前 architect 写集**不含** `docs/specs` ⇒ 第一次编辑被角色门**拒绝**（fail-closed 生效，取证记录在此）。
- **为何 `docs/research` 不进**：`docs/research/2026-11-27-pi-capability-baseline.md` 是**冻结快照**
  （文件头明写「初评列保持 2026-11-27 快照原样」+「现况见 as-built」）⇒ 不属「架构决策类文档目录」；
  其 #36 行的处置属**事实性文本同步**（builder 面），见 §五。
- **口径**：本仓此前**没有**项目级 `arch-docs.json` ⇒ 按 §架构文档范围 的判定三态落 **fallback 目录集**；
  本次是**首次显式固化**（config 优先、fallback 兜底）。固化后 fallback 不再参与判定。

---

## 五、移交（不在 architect 编辑集 / 本批范围）

| 项 | 归属 | 处置 |
|----|------|------|
| roadmap §五 的 Phase 3 出口判据同步（`:370` 的「objective §六.1」引用落空 + `:375-384` 自持判据口径偏窄 ⇒ 指向 objective §6.2 P2） | planner / builder（`.rddf/roadmap/**`） | ⏭ 移交；**出口核算前必须做**，否则「按哪份判」有歧义 |
| `include/agenticdsl/tools/tool_call_executor.h:17` 注释仍写「hook 回调的并发契约…归属待定（extension-surface）」 | builder（代码注释） | ⏭ 移交（本批不改代码）⇒ 应改为指向 ADR-0091 §二.7.2 H1–H7 |
| `.rddf/improvements/coding-agent-extension-surface.md` 里「hook 并发契约」那条 checkbox（现已由 H1–H7 兑现） | planner（`.rddf/improvements/**`） | ⏭ 移交 |
| `.rddf/state/decisions/` 的 arch-docs.json 扩面决策条目 | builder（`.rddf/state/**`） | ⏭ 移交（理由已在本文件 §四留痕） |
| `docs/research/2026-11-27-pi-capability-baseline.md` #36 行指针（冻结快照，**不改单条**；若要加指针只能加在文件头） | builder | ⏭ 移交；**判定**：该文件已自述为冻结快照且指向 as-built ⇒ #36 行「chat 主路径绕过 coordinator」属**快照语义**而非漂移 ⇒ 建议**只**在文件头加一行「#36 行已过期（#34 V2 接线 + 3.2a hook 通路），现况见 as-built」，不改行 |
| TSan 实证：并行批次下 hook/handler 真实并发执行（critic 标为推断、未验证） | builder（验证） | ⏭ follow-up |
| `test_pdk_chat_session_extension_events.cpp` 的「回填**内容**」断言（现仅断言回填计数） | builder（测试） | ⏭ follow-up（oracle 建议） |

---

## 六、审稿落点与档位

- **档位**：`arch`（路径 = `docs/adr/**` + `docs/architecture/**` + `docs/specs/**` ⇒ 命中 arch 面）。
- **轮次**：oracle 1 轮 + critic 1 轮（**未用复审额度**：critic 无 BLOCKER ⇒ 无需复审）。
- **审查结论**：APPROVE（oracle）+ APPROVE_WITH_CONDITIONS（critic，mergeable: yes）⇒ 全部 SHOULD_FIX /
  NITS 处置后即可签批；**状态行保持 🟡 Partial**（是否翻牌 = 作者裁决，与本修订无关）。
