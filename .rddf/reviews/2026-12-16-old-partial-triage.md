# 旧 PARTIAL 批量 triage（2026-12-16）

> 范围：`check_rddf_status` 报告的 14 份 🟡 PARTIAL 中，除本轮刚补完 AC 的
> `coding-agent-interfaces` 之外的 **13 份旧存量**（多为 2026-10-14/15
> `audit verification` 落下的状态）。**本文只做分类与证据核对，不改任何提案状态**
> —— 状态翻转待作者拍板（R3 裁决先例）。

## 汇总

| 建议 | 份数 | 提案 |
|---|---:|---|
| **可关闭**（工作已完成 / ADR 已翻牌；建议 ✅ SHIPPED） | 8 | `adr-0042-state-alignment` · `adr-0070-declare-command` · `adr-0072-flip-to-partial` · `adr-0073-partial-flip` · `from-roadmap-phase-6c-control-plane-eval` · `…-execution-dsl` · `…-execution-envbackend` · `…-schema-complete` |
| **保留 PARTIAL**（有真实残余） | 5 | `dsl-generator-loop-hardening` · `fix-lib-dsl-end-soft-path` · `l2-release-metrics-real-llm-drop-ratio` · `self-evolution-9-stage-real-llm-end-to-end` · `pdk-chat-demo-followups` |

另：`coding-agent-interfaces` 维持 🟡 PARTIAL —— 作者 2026-12-03 已裁定 `#67` 只认 RPC 22/33
（11 条显式 N/A 不计覆盖）。本轮已补齐其剩余 4 个 AC 的守卫（2026-12-16），仍不改为 SHIPPED。

## A. 可关闭（8）

| 提案 | 现状 | 证据 |
|---|---|---|
| `adr-0042-state-alignment` | 目标 = ADR-0042 状态翻 🔍 Proposed → 🟡 Partial | ADR-0042 现为 `🟡 Partial`（2026-09-03；`docs/adr/adr-0042-illmprovider-evolution-path.md`）⇒ 达成；C17+ 演进路径属 Out of Scope（独立跟踪） |
| `adr-0070-declare-command` | 目标 = DECLARE_COMMAND 宏族 + `ICommandRegistry` + `CommandRegistry` + demo `/` 前缀分发 + `/compact` 真实命令 | ADR-0070 现为 `🟡 Partial`（2026-08-04，含上述全部）；`DECLARE_SHORTCUT` 实触发 / `/tree` TUI / `command.invoked` 事件 / CLI flag 重写是提案的 **Out Scope**（非残余） |
| `adr-0072-flip-to-partial` | 2026-09-02 把 ADR-0072 翻 🟡 Partial 的历史治理动作 | ADR-0072 已于 2026-12-12 翻 ✅ Approved ⇒ 该中间态动作已完成（`docs/adr/adr-0072-dsl-node-extensions.md`） |
| `adr-0073-partial-flip` | 2026-08-13 把 ADR-0073 翻 🟡 Partial 的治理动作 | ADR-0073 已于 2026-08-18 翻 ✅ Approved（`docs/adr/adr-0073-tool-json-schema-contract.md`） |
| `from-roadmap-phase-6c-control-plane-eval` | C10 评估脚本 + 决议文档 | `docs/active-status.md:99`：**Wave 4 `control-plane-eval` ✅ ship + archived 2026-09-02**（6 项条件实测、决议 Phase 7a 不启动） |
| `from-roadmap-phase-6c-execution-dsl` | C5/C6/C7（D2 `$var` / D3 `exec:` / D5 共存期） | 已 ship + archived 2026-09-02（D3/D5 落，D2 因 Evidence Gate Conditional 未触发 ⇒ N/A；ADR-0072 已 ✅ Approved） |
| `from-roadmap-phase-6c-execution-envbackend` | C11-C13（LocalBackend / DockerBackend / EnvValidationHook） | `docs/active-status.md:96`：**Wave 1 `execution-envbackend` ✅ ship + archived 2026-08-18**（ADR-0075 D1+D2+D3+D5 全 ship） |
| `from-roadmap-phase-6c-schema-complete` | C9（ADR-0073 D3 校验层） | `docs/active-status.md:95`：**Wave 1 `schema-complete` ✅ ship + archived 2026-08-18**（ADR-0073 ✅ Approved） |

⚠️ **翻牌前的注意**：这 8 份的旧 AC 用 `- [ ]` 书写且多未逐条勾（历史格式），建议翻牌时
**按「完成证据段落」记 SHIPPED**（补一条「AC 已按 ship+archive 证据收口」注），不要空勾。
其中 4 份 `adr-*` 是治理记账动作，可直接以「状态已达到」结案。

## B. 保留 PARTIAL（5，尚有真实残余）

| 提案 | 残余 | 证据 |
|---|---|---|
| `dsl-generator-loop-hardening` | 长链性能的定量记录 + 第二阶段 | 其 Status 行自述（partially shipped 2026-11-28：第一阶段 6/6） |
| `fix-lib-dsl-end-soft-path` | 守卫扩面 / 引用完整性校验 / 文档 / 加载用例 | 其 Status 行自述（2026-12-09 方案 A 已落） |
| `l2-release-metrics-real-llm-drop-ratio` | R8.1 红线真实 LLM 触发（deferred） | 其 Status 行自述 |
| `self-evolution-9-stage-real-llm-end-to-end` | 段 1-2 + 4-7 真实 LLM 未做（段 3+8 已 ship） | 其 Status 行自述 |
| `pdk-chat-demo-followups` | D1-D5 + D7-D8 待 ship（D6 已 ship） | 其 Status 行自述 |

## C. 待作者拍板的操作

1. 是否把 A 组 8 份翻为 ✅ SHIPPED（纯治理记账，不需新代码）。
2. `coding-agent-interfaces` 维持 PARTIAL（#67 作者 2026-12-03 裁定）—— 若想闭合，需补 11 条 RPC 命令（纯增量）。
