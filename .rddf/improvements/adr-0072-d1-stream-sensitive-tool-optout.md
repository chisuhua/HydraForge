# adr-0072-d1-stream-sensitive-tool-optout

**优先级**: 🟠 P1 | **来源**: [ADR-0072 v1.1 amendment — D1 scope 收敛](../../docs/adr/adr-0072-amendment-d1-scope.md) 选项对比表 **H**（2026-12-10 作者裁决：H 另立提案）（已登记：adr-0072-d1-stream-sensitive-tool-optout）
**阶段**: ADR-0072 D1 收尾 | **分类**: agent-runtime / security | **类型**: feature
**主题**: 流式路径**零 redaction** 的前提下，**敏感工具是否应默认关闭流式** —— 定义敏感性来源 + 运行时默认的方向与 opt-out 语义
**Baseline items**: （无 Pi baseline 条目；属 ADR-0072 D1 的实现债）

## Status: ✅ SHIPPED（2026-12-10；A 部分「敏感性来源」+ B 部分「默认方向」+ C 部分「配置面」全部落地）

> **本提案的由来**：amendment 选项 H 原文是「因『当前零 redaction』⇒ 敏感工具**默认关闭流式**」，
> 在签批时标为 **⏸ 待决（owner 待定）**；作者 2026-12-10 裁决 **H 另立提案** ⇒ 本文件即它的 owner。（已登记：adr-0072-d1-stream-sensitive-tool-optout）
> ⚠️ amendment **不处置**该风险（D4 只登记现状 + 目标契约）⇒ 「amendment 已签批」**不等于**「这个风险有缓解」。
>
> **A 部分已 ship（2026-12-10，change `2026-12-10-stream-sensitive-tool-classification`）**：
> `ToolMetadata` 三态 `sensitive_output` + `classify_tool_sensitivity()`（**未表态 ⇒ 按敏感处理**）+
> contextual 生产者的表态守卫。⚠️ 它**只提供判定**，**没有**消费方 —— 默认行为一字未改。
> **B / C 部分已落地（2026-12-10，change `2026-12-10-stream-redaction-gate` 已归档）**：
> 默认方向 = 作者指定的 **B2（允许但强制过闸）+ fail-closed 降级**；配置面 =
> ① **默认 = 不流式**（只有 `stream: true` 才产增量；现状默认本就不流式）；
> ② **`stream: true` 是显式用户意图** ⇒ 敏感**不**改写它，但内容**必须**过闸；
> ③ **无闸口 ⇒ fail-closed + 可读告警**（每工具一次，**不得静默**）——
> 守卫 `tests/test_stream_redaction_gate.cpp` 12 cases / 46 assertions（含告警断言）。
> ⚠️ **已知缺口**：运行时用户侧**没有**「强制某工具流式 / 禁流」的配置项（工具作者侧的显式表态
> `sensitive_output` 已有）⇒ 属未来项。

## Why

**前提事实（amendment D4，已签批）**：流式路径**当前不执行任何 redaction**，**单块内也不保证**；
两个消费通道（bus 订阅方、`stream_sink` 消费方）都可能在 post-hook 之前看到原文，
**已渲染 / 已记录的 chunk 不可撤回**。

**由此产生的处置缺口（本提案要解决的问题）**：既然流出即不可撤回，那么对**敏感输出**类工具，
「默认开启流式」这个运行时默认本身就是风险敞口 —— 脱敏闸口（`adr-0072-d1-stream-redaction`）
只能降低「流出前没被替换」的概率，**不能**解决「闸口漏一处就漏一处」以及「跨块不可判」；
而**默认关闭**是与之正交的一道防线：不产生 chunk ⇒ 不存在不可撤回的泄漏。

**为什么不能直接定「默认关闭」**（这是本提案必须先回答的，不能跳过）：

1. **「敏感工具」还没有定义** —— 仓内既无工具级 sensitivity 标记，也无「哪些 category 算敏感」的口径。
   直接按 category（如 `Shell` / `Network`）拍板会误伤（只读文件列举也走 Shell）。
2. **默认值翻转是破坏性行为变更** —— 依赖 `stream: true` 的用户会突然拿不到增量
   （且 `stream:true` 在工具不产增量时本来就会**回退 V1 切片回放**，语义已经很长，再叠一层默认更难解释）。
3. **方向可能是反的** —— 更保守的形态是「敏感工具**允许**流式但**强制**过闸口」，
   而不是「关闭流式」（后者会让敏感场景**完全失去实时性**，逼用户绕开机制）。

## What Changes

> ⚠️ 以下为**待裁决选项**，不是既定方案。实施前必须先把 §Acceptance 第 1 条（敏感性来源）定下来。

- **A. 先做敏感性来源（前置，必做）**：定义工具级 sensitivity 的来源与优先级
  （工具注册时的显式标记 > 目录/类别默认 > 未知 ⇒ 取保守侧），并给出可机判形态
  （`ToolMetadata` 加字段，或 metadata 内的约定键）。**这一条不动运行时默认。**
- **B. 再裁决运行时默认方向（三选一）**：
  - B1 敏感工具**默认关闭**流式（作者原意），需显式 opt-in；
  - B2 敏感工具**允许**流式但**强制**经闸口（依赖 `adr-0072-d1-stream-redaction` 先落地）；
  - B3 维持现状（默认开）+ 只在**审计/日志**里标注「本工具流式输出未脱敏」。
- **C. opt-out / opt-in 的配置面**：DSL `stream: true` 与运行时默认的优先级、以及显式覆盖的语义
  （谁赢、写在哪里、误配置时报什么错）。

## Out of Scope

- **redaction 闸口本体**（4 个外发面的替换逻辑、单块内可判定的契约、fail-closed 语义）→
  `adr-0072-d1-stream-redaction`。本提案**只决定「要不要产生 chunk」**，不改「chunk 怎么脱敏」。
- **跨块敏感词检测** → 同 redaction 提案（amendment D4 已写实「不保证跨块」）。
- **`stream:true` 的回退语义**（工具不产增量 ⇒ 回退 V1 切片回放）→ 已 ship 的
  `2026-12-09-tool-execution-update-streaming`，本提案不改它。
- **post-hook 收 stream** → amendment **D7**（明确不在 scope，owner 归 redaction 提案工作项 7）。

## Acceptance

- [x] **A1** 敏感性来源已定义且可机判：`classify_tool_sensitivity()`（唯一入口，返回到 basis）；
      **未知/未表态工具取敏感侧**（fail-safe）。守卫 `scripts/check-tool-sensitivity.sh`
      （2/2 突变体变红）+ `tests/test_tool_sensitivity.cpp`（3 cases / 29 assertions，真实插件元数据）。
      证据：change `2026-12-10-stream-sensitive-tool-classification`（已归档）。
- [ ] **A2** 运行时默认方向已裁决（B1/B2/B3 之一），且**代价写进 ADR / 本提案**：
      选 B1 须承认「敏感场景失去实时性、可能被用户绕开」；选 B2 须承认「依赖闸口先落地，
      且在闸口漏一处时仍然漏」；选 B3 须承认「风险完全靠人读」。
- [ ] **A3** 配置面优先级可判定：`stream: true` 与敏感性默认冲突时谁赢，有守卫钉住。
- [ ] **A4** 与 `adr-0072-d1-stream-redaction` 的边界互斥、无重叠责任（不得两边都宣称覆盖）。
- [ ] **A5** 反向指标：默认值变更**不得**让既有 `stream: true` 用例静默失去增量而不报错
      （须有可读的降级/报错路径）。

## Capabilities

不新增 Pi baseline 条目。间接影响：Pi #35（`tool.execution.update`）在**敏感输出**场景下的
可治理性 —— 当前该场景的实时通道**无脱敏且默认开启**。

## Impact

- **改动面**：取决于 B 的选择 —— B1/B2 需改运行时默认与配置解析（core 层）；B3 只需审计/日志标注。
  另加「敏感性来源」（`ToolMetadata` 字段或 metadata 约定键）+ 守卫。
- **风险**：① 默认值翻转是破坏性行为变更（须走 ADR + 24h cooling-off）；② 「敏感」定义过头会误伤、
  定义过窄等于没做；③ 与 redaction 提案责任重叠 —— 必须靠 A4 显式划界。
- **成本**：估 **1–2 天**（A 部分）+ 0.5–1 天（B/C，按选项浮动）。
- **owner**：本提案即 owner（amendment 选项 H 的「owner 待定」由此关闭）。

## 关联

- `docs/adr/adr-0072-amendment-d1-scope.md` —— 选项对比表 **H**（⏸ 待决 → 本提案承担）；
  §D4（当前零 redaction + 4 外发面）；§D7（post-hook 收 stream 未决）
- `.rddf/improvements/adr-0072-d1-stream-redaction.md` —— **姊妹提案**（chunk 怎么脱敏；本提案管「要不要产生 chunk」）
- `.rddf/improvements/tool-execution-update-streaming.md` —— 推式通道的来源 change（已 SHIPPED）
- `docs/adr/adr-0068-event-emission-contract.md` 附录 A —— `tool.execution.update` 登记
