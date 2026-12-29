# Improvement Suggestions

> Project improvement tracking index. New improvements are registered in the table below; each entry links to its detailed proposal file under `.rddf/improvements/<name>.md`.
>
> See AGENTS.md §SINGLE-DEVELOPER MODE for governance flow.
>
> **状态来源（2026-11-27 起）**: 全量索引由 `python3 tools/gen-improvement-index.py` 从每个提案的 `## Status:` 行生成（唯一写入口）。
> 手工维护的只有上面的「当前路线图工作流」表（Phase/优先级以路线图为准）；状态一律看下方生成段或提案文件本身。
> 校验：`python3 tools/gen-improvement-index.py --check`（漂移 exit 1）；任何提案缺/多 `## Status` 行 → exit 2。

> ⚠️ **提案的 AC 不得再写「AGENTS.md §Recent Changes 登记」**（ADR-0093 D5.2）：
> ship 记录只落 commit `[Reverse Indicator]` / `openspec/changes/archive/` / 提案 `## Status:` 三处。
> 历史上多个已 SHIPPED 提案的 AC/正文里有该表述 —— 它们是**记录不是指令**，勿照抄。

## 当前路线图工作流（手写；Phase/优先级以路线图为准）

> 目标与路线图: `docs/architecture/2026-11-27-coding-agent-objective.md` · `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md`
> 能力词典: `docs/research/2026-11-27-pi-capability-baseline.md`（70 条，当前 26.4%）

| Name | Phase | Priority | Status | 主题 |
|------|-------|----------|--------|------|
| [rddf-status-governance](improvements/rddf-status-governance.md) | 0 | 🔴 P0 | ✅ SHIPPED | 状态词表/索引/active change 出口 |
| [dsl-test-first-harness](improvements/dsl-test-first-harness.md) | 0.7 | 🔴 P0 | ✅ SHIPPED | DSL 语义 + 元循环测试先行（known-defect 可翻转） |
| [coding-agent-turn-loop](improvements/coding-agent-turn-loop.md) | 1 | 🔴 P0 | ✅ SHIPPED | harness turn/run 循环 + 用量账本 |
| [coding-agent-tool-protocol](improvements/coding-agent-tool-protocol.md) | 1 | 🔴 P0 | ✅ SHIPPED | 原生 tool calling + 并行 + 校验 + 截断 |
| [coding-agent-tool-discovery-tiering](improvements/coding-agent-tool-discovery-tiering.md) | 1.4 | 🟠 P1 | ✅ SHIPPED | 暴露度分层 + 活动集 + 工具搜索（#32/33/40） |
| [coding-agent-context-assembly](improvements/coding-agent-context-assembly.md) | 2 | 🟠 P1 | ✅ SHIPPED | system prompt 分段 + AGENTS.md + 技能按需 |
| [coding-agent-compaction-v2](improvements/coding-agent-compaction-v2.md) | 2 | 🟠 P1 | ✅ SHIPPED | 压缩 entry 化 + 切点白名单 + overflow |
| [coding-agent-streaming-real](improvements/coding-agent-streaming-real.md) | 2 | 🟠 P1 | ✅ SHIPPED | 真流式 + UTF-8 + sink 生命周期 |
| [coding-agent-interfaces](improvements/coding-agent-interfaces.md) | 3 | 🟠 P1 | 🟡 PARTIAL | print / JSON / RPC / SDK |
| [coding-agent-extension-surface](improvements/coding-agent-extension-surface.md) | 3 | 🟠 P1 | ✅ SHIPPED | 事件面 + 门控 + 模板 + Skills |
| [coding-agent-mcp-client](improvements/coding-agent-mcp-client.md) | 4 | 🟢 P2 | ✅ SHIPPED | MCP client（stdio + HTTP） |
| [coding-agent-model-metadata](improvements/coding-agent-model-metadata.md) | 2/4 | 🟢 P2 | ✅ SHIPPED | 模型目录 + thinking level + 路由 |
| [coding-agent-session-ux-trust](improvements/coding-agent-session-ux-trust.md) | 4 | 🟢 P2 | ✅ SHIPPED | 会话树 UX + 审批 + 项目信任 |
| [fix-dsl-assert-jump-target](improvements/fix-dsl-assert-jump-target.md) | 0/1 | 🟠 P1 | ✅ SHIPPED | assert 跳转前导空格 + 跳过节点语义 |
| [dsl-generator-loop-hardening](improvements/dsl-generator-loop-hardening.md) | post-4 | 🟢 P2（D1/D2 为 P1） | 🟡 PARTIAL | generate_subgraph 元循环：ready queue/end/预算/测试 |
| [pdk-standalone-header-closure](improvements/pdk-standalone-header-closure.md) | post-4 | 🟠 P2 | ✅ SHIPPED | PDK 独立仓头闭包不完整：17 个 contract 头里 7 个无法独立编译（2026-12-15 收口） |
| [coding-agent-harness-token-streaming](improvements/coding-agent-harness-token-streaming.md) | post-4 | 🟠 P1 | ✅ SHIPPED | harness/ChatSession 无 token 级流式出口：TUI 增量渲染被挡 |
| [sdk-plugin-discovery](improvements/sdk-plugin-discovery.md) | post-4 | 🟠 P1 | ✅ SHIPPED | SDK prefix 插件发现断链：插件装在 lib/pdk/<name>/，loader 不认 prefix 且不递归 |
| [pdk-model-router-release-face](improvements/pdk-model-router-release-face.md) | post-4 | 🟢 P2 | ✅ SHIPPED | ModelRouter 插件不在发布面：pdk/model_router 无 install 规则 + standalone 无 model_router.h |
| [sdk-consume-guard-coverage](improvements/sdk-consume-guard-coverage.md) | post-4 | 🟠 P1 | ✅ SHIPPED | SDK 消费面守卫偏薄：--consume 未覆盖插件加载 / dispose / 审批门 / SessionManager |
| [pdk-release-face-content-drift-guard](improvements/pdk-release-face-content-drift-guard.md) | post-4 | 🟠 P1 | ✅ SHIPPED | check_pdk_closure 只查闭包形状不比对内容：monorepo↔独立仓同名头漂移实测抓不到 |
| [coding-agent-toolcall-streaming](improvements/coding-agent-toolcall-streaming.md) | post-4 | 🟠 P1 | ✅ SHIPPED | 工具轮无法流式：provider 层 tool_calls delta 缺失 + 流式桥接零生产接线（解除回落前须先立能力位与降级语义） |
| [coding-agent-toolcall-delta-progress](improvements/coding-agent-toolcall-delta-progress.md) | post-4 | 🟠 P2 | ✅ SHIPPED | 工具轮参数生成期无可见进度：`harness.tool_call.delta` 总线主题（字段级需求已到位，2026-12-17） |
| [meta-loop-harness-bridge](improvements/meta-loop-harness-bridge.md) | post-4 | 🟢 P2 | ✅ SHIPPED | harness → meta-loop 桥接：loop/meta_loop 工具 + lib/loop/meta_loop.agent.md |
| [turn-loop-example](improvements/turn-loop-example.md) | post-4 | 🟠 P2 | ✅ SHIPPED | examples/turn_loop：可跑真实 LLM 的 turn-loop + harness→meta-loop 示例（S1–S10 / AC-1..AC-14） |
| [loop-runtime-execution-scope](improvements/loop-runtime-execution-scope.md) | post-4 | 🟠 P1 | ✅ SHIPPED | loop run 级执行作用域（E1）：provider resolver/bundle + 取消域贯通（不含 E2 预算账本） |
| [tool-error-envelope-wire-code](improvements/tool-error-envelope-wire-code.md) | post-4 | 🟠 P2 | ✅ SHIPPED | ADR-0023 v1.1 错误信封 lossless wire code 的 as-built 追溯记录（实现 commit 19313ef9；轻量路径，无 openspec change） |
| [loop-runtime-execution-scope-e1-5](improvements/loop-runtime-execution-scope-e1-5.md) | post-4 | 🟠 P1 | ✅ SHIPPED | loop run scope 残留子项闭合：provider/取消/生命周期补测 + fork 与嵌套路径的 provider 权威修复（ADR-0096 V1/V2） |
| [loop-runtime-execution-scope-e2](improvements/loop-runtime-execution-scope-e2.md) | post-4 | 🟠 P1 | ✅ SHIPPED | loop run 级预算与单账本：父子预算真值表 + 单 run ledger 多投影 + 不双写负向断言（ADR-0096 V3/V4） |
| [loop-subengine-policy-audit](improvements/loop-subengine-policy-audit.md) | post-4 | 🟠 P1 | ✅ SHIPPED | 子引擎工具面与审批面两轴隔离 + 审批传播与审计契约（ADR-0097 V1–V6） |
| [loop-subengine-policy-audit-v2-v4-closure](improvements/loop-subengine-policy-audit-v2-v4-closure.md) | post-4 | 🟠 P2 | ✅ SHIPPED | E3 子引擎安全闭环残留：ADR-0097 V2/V3/V4 证据缺口 + D8 判别力实验 |
| [loop-parent-policy-propagation-channel](improvements/loop-parent-policy-propagation-channel.md) | post-4 | 🟠 P2 | ✅ SHIPPED | ADR-0097 V3 残余：生产 loop/* 子引擎路径缺父策略/transport 透传通道（须先立 ADR） |
| [dslengine-default-auto-approve-tighten](improvements/dslengine-default-auto-approve-tighten.md) | post-4 | 🟠 P1 | ✅ SHIPPED | ADR-0097 V4 范围外残余：全局 DSLEngine 默认 auto-approve 收紧（须先立 ADR + 迁移清单） |
| [fix-agent-simple-dsl-relative-next](improvements/fix-agent-simple-dsl-relative-next.md) | dsl-runtime | 🟢 P2 | ✅ SHIPPED (2026-12-26：DSL next 改为完整节点路径 / initial.md 删除 / agent_simple smoke 注册 / dsl.md §4.3 写明 / llm_call 补 llama-default 工具桥接) | agent_simple 示例 DSL 用相对 next 路径 ⇒ Next node not found: prepare |
| [loop-default-path-convergence](improvements/loop-default-path-convergence.md) | post-4 | 🟠 P1 | 🔴 OPEN | ADR-0095 阶段 B：兼容矩阵（V1 四态真值表）+ V3 弃用信号 + V6 迁移清单 + 默认值翻转（Gate 3 前 T1 / Gate 3 后 T2） |
| [loop-harness-cancel-domain-evidence](improvements/loop-harness-cancel-domain-evidence.md) | post-4 | 🟠 P1 | ✅ SHIPPED | ADR-0095 V4 取消域证据：L-C9 取消回归落根 tests/ 树 + dispose()/注册项零残留断言（Gate 3 条件② 可机判前置） |
| [loop-harness-tool-cancel-evidence](improvements/loop-harness-tool-cancel-evidence.md) | post-4 | 🟠 P1 | 🔴 OPEN | ADR-0095 V4 工具执行中协作式取消的根树证据（补证切片 · 零生产改动） |
| [adr-0023-v1-1-subengine-wire-envelope](improvements/adr-0023-v1-1-subengine-wire-envelope.md) | post-4 | 🟠 P1 | 🔴 OPEN | ADR-0023 v1.1 V1 子引擎内部工具失败 wire code 丢码修复 + 6 码全链断言（含实现修复） |

## 全量索引（脚本生成，唯一 Status 来源）

> 生成命令：`python3 tools/gen-improvement-index.py`；校验：`--check`；分布：`--stats`。
> 词表（闭合）：SHIPPED / PARTIAL(-SHIPPED) / DRAFT / OPEN / BLOCKED / GATED / SUPERSEDED / DESCOPED / CLOSED / CANCELLED / FUTURE-CHANGE-TRACKER。

<!-- BEGIN GENERATED INDEX -->
| 提案 | 状态 | 优先级 | 阶段 | 主题 |
|------|------|--------|------|------|
| [adr-0002-busevent-contract](improvements/adr-0002-busevent-contract.md) | ✅ SHIPPED (2026-07-29) | P1 | phase-6a | canonical topic registry |
| [adr-0019-subscribe-glob](improvements/adr-0019-subscribe-glob.md) | ✅ SHIPPED (2026-10-14 audit verification) | P1 | phase-6a | canonical topic registry |
| [adr-0037-causal-clock](improvements/adr-0037-causal-clock.md) | ✅ SHIPPED (2026-10-14 audit verification) | P2 | phase-6a | ADR-0042状态对齐；服务化评估 |
| [adr-0042-state-alignment](improvements/adr-0042-state-alignment.md) | ✅ SHIPPED（2026-12-16 作者批准翻牌；目标已达成 —— ADR-0042 现为 🟡 Partial（2026-09-03）；C17+ 演进路径属 Out of Scope） | P2 | post-6c | ADR-0042 状态翻转 🔍 Proposed → 🟡 Partial；C16 部分实施已 ship |
| [adr-0068-event-emission-contract](improvements/adr-0068-event-emission-contract.md) | ✅ SHIPPED (2026-10-14 audit verification) | P0 | wave-1 | canonical topic registry；Evidence Gate准备 |
| [adr-0069-tool-coordinator-hooks](improvements/adr-0069-tool-coordinator-hooks.md) | ✅ SHIPPED as 🟡 Partial (2026-08-04) | P0 | wave-1 | canonical topic registry |
| [adr-0070-declare-command](improvements/adr-0070-declare-command.md) | ✅ SHIPPED（2026-12-16 作者批准翻牌；DECLARE_COMMAND 宏族 + ICommandRegistry + CommandRegistry + demo `/` 前缀分发 + `/compact` 已随 ADR-0070 🟡 Partial（2026-08-04）ship；Out of Scope 项（SHORTCUT 触发 / `/tree` TUI / command.invoked / CLI 重写）非残余） | P0 | wave-1 | PlanExecute循环；ForkJoin循环 |
| [adr-0072-d1-post-hook-stream-contract](improvements/adr-0072-d1-post-hook-stream-contract.md) | ✅ SHIPPED（2026-12-12，change `2026-12-12-adr0072-post-hook-stream-impl` 已归档） | 🟠 P1（ADR-0072 维持 🟡 Partial 的**唯一**剩余理由；无 owner 则永久停在 Partial） | pi-alignment 收尾 | post-hook 与 `stream` 的交互契约（hook 是否/如何消费流）+ 流终止语义 |
| [adr-0072-d1-stream-redaction](improvements/adr-0072-d1-stream-redaction.md) | ✅ SHIPPED（2026-12-10，change `2026-12-10-stream-redaction-gate` 已归档） | 🟠 P1 | ADR-0072 D1 收尾 | 流式路径的**敏感输出脱敏闸口** —— 当前流式通道**零 redaction**（单块内也不保证），本提案定义闸口落点、redaction 契约与可验收出口 |
| [adr-0072-d1-stream-runtime-semantics](improvements/adr-0072-d1-stream-runtime-semantics.md) | ✅ SHIPPED (2026-09-04, Sprint 26 W4 阶段 B) | P0 | post-6c | IStreamHandle L1 契约层 + tool_call/dsl_call 流式行为 + set_stream_sink 注入点 + stop_token 传播交互 |
| [adr-0072-d1-stream-sensitive-tool-optout](improvements/adr-0072-d1-stream-sensitive-tool-optout.md) | ✅ SHIPPED（2026-12-10；A 部分「敏感性来源」+ B 部分「默认方向」+ C 部分「配置面」全部落地） | 🟠 P1 | ADR-0072 D1 收尾 | 流式路径**零 redaction** 的前提下，**敏感工具是否应默认关闭流式** —— 定义敏感性来源 + 运行时默认的方向与 opt-out 语义 |
| [adr-0072-d1-stream-true-parser](improvements/adr-0072-d1-stream-true-parser.md) | ✅ SHIPPED (2026-09-03, commit c61a6d0) | P0 | post-6c | stream: true 字段解析；节点 metadata 透传；阶段 B (IStreamHandle 语义) 留 Sprint 26 |
| [adr-0072-d4-backend-parser](improvements/adr-0072-d4-backend-parser.md) | ✅ SHIPPED (2026-09-03) | P0 | post-6c | backend: 字段解析；env:→env_vars: 别名；ADR-0075 EnvBackend 闭环 |
| [adr-0072-flip-to-partial](improvements/adr-0072-flip-to-partial.md) | ✅ SHIPPED（2026-12-16 作者批准翻牌；2026-09-02 的翻牌动作已完成；ADR-0072 现为 ✅ Approved（2026-12-12）） | P0 | post-6c | ADR-0072 翻牌治理证据链补建;实施先于翻牌异常关闭 |
| [adr-0073-partial-flip](improvements/adr-0073-partial-flip.md) | ✅ SHIPPED（2026-12-16 作者批准翻牌；2026-08-13 的翻牌动作已完成；ADR-0073 现为 ✅ Approved（2026-08-18）） | P0 | phase-6b | ADR-0073 状态同步 + 实施范围审计 |
| [adr-0086-v1-1-harness-change-confounder](improvements/adr-0086-v1-1-harness-change-confounder.md) | ✅ SHIPPED (2026-10-14 audit verification) | P0 | phase-6c | HarnessChange confounder 检测 + baseline sampling + data-freshness 判定算法 |
| [adr-index-audit-status-alignment](improvements/adr-index-audit-status-alignment.md) | ✅ SHIPPED（2026-12-09，change `2026-12-09-adr-index-audit-status-alignment` 归档） | 🟢 P2 | 治理 / 文档工具 | ADR 状态索引的三处口径互相矛盾 —— `📋 Audit` 分支缺失、日期列取错行、`doc_metrics.py` 不容忍 `**` |
| [baseline-retest-wait-condition](improvements/baseline-retest-wait-condition.md) | ✅ SHIPPED (2026-09-04, Sprint 25 Change #5) | P1 | post-6c | 真实 3 模型 baseline 重测 interrupt-driven 契约文档;Evidence Gate 重跑 runbook |
| [chat-async-io-cancellation-chain](improvements/chat-async-io-cancellation-chain.md) | ✅ SHIPPED (2026-08-09, Wave 3-A Phase B) | P0 | chat-async-io Phase B | PlanExecute循环；ForkJoin循环；SkillInterpreter隔离 |
| [chat-async-io-model-switching](improvements/chat-async-io-model-switching.md) | ✅ SHIPPED (2026-08-09, Wave 3-A Phase C FINAL) | P2 | chat-async-io Phase C | PlanExecute循环 |
| [chat-async-io-queue-infra](improvements/chat-async-io-queue-infra.md) | ✅ SHIPPED (2026-08-09, Wave 3-A Phase A) | P1 | chat-async-io Phase A | PlanExecute循环 |
| [chat-session-impl-dtor-race](improvements/chat-session-impl-dtor-race.md) | ✅ SHIPPED（2026-12-03） | 🟠 P1 | 不在 pi-alignment 条目内（属 `pdk/chat_session` 生命周期质量） | `ChatSession::Impl` 析构与 input thread / timer callback 的两处并发缺陷（data race + heap-use-after-free） |
| [chat-slash-commands-migration](improvements/chat-slash-commands-migration.md) | ✅ SHIPPED (2026-08-09, Wave 1 + 间接 ship) | P1 | wave-1 | PlanExecute循环 |
| [chat-streaming-slash-tui](improvements/chat-streaming-slash-tui.md) | ✅ SHIPPED (2026-08-07, Wave 2-B) | P1 | wave-2 | PlanExecute循环 |
| [cli-args-cxxopts](improvements/cli-args-cxxopts.md) | ✅ SHIPPED (2026-10-14 audit verification) | P2 | wave-3 | PlanExecute循环 |
| [coding-agent-adr-0090-0091-text-sync](improvements/coding-agent-adr-0090-0091-text-sync.md) | ✅ SHIPPED（2026-11-30：T1/T2/T3 全部闭合；T1 的裁决结论 = 裁决为否，见 ADR-0090「修订记录 2026-11-30」） | 🟠 P1 | pi-alignment Phase 1 收尾（治理面） | ADR-0090 / ADR-0091 **决策章**里 3 处与实现现状不一致的表述 —— 修订决策文本须切 architect + 作者批准 + 24h cooling-off，故本提案只登记、不擅自改。 |
| [coding-agent-compaction-v2](improvements/coding-agent-compaction-v2.md) | ✅ SHIPPED (2026-12-01) | 🟠 P1 | pi-alignment P2（2.2） | 压缩语义对齐 Pi：追加 entry、切点白名单、迭代压缩、overflow 恢复、分支摘要 |
| [coding-agent-context-assembly](improvements/coding-agent-context-assembly.md) | ✅ SHIPPED (2026-12-01) | 🟠 P1 | pi-alignment P2（2.1） | 请求组装：system prompt 分段 + AGENTS.md 发现 + 技能按需加载 + 上下文编辑 |
| [coding-agent-extension-surface](improvements/coding-agent-extension-surface.md) | ✅ SHIPPED（2026-12-16 作者批准翻牌；3.2a/3.2b/3.2c 全 shipped：事件目录 #53（3.2b 目录面；K 组「完整生命周期事件面」#53 仍 🟡 / 写死不立项）· 组合语义 #54 · 自定义状态 #55 · 统一注册 #52 · 资源发现 #56 · 模板规范 #58 · Skills frontmatter #57 —— 唯一残余 `session.before_fork`/`_switch` 门控点已于 2026-12-15 写死「当前不立项」+ 触发条件） | 🟠 P1 | pi-alignment P3（3.2） | 扩展事件面（session/turn/tool/model/compact）+ 门控语义 + 命令模板 + Agent Skills 兼容 |
| [coding-agent-harness-token-streaming](improvements/coding-agent-harness-token-streaming.md) | ✅ SHIPPED（2026-12-16；AC-1…AC-5 全兑现 —— 见各条证据） | 🟠 P1 | post-4 | harness/ChatSession 无 token 级流式出口：TUI 增量渲染被挡 |
| [coding-agent-mcp-client](improvements/coding-agent-mcp-client.md) | ✅ SHIPPED（2026-12-08 全部收口） | 🟢 P2 | pi-alignment P4（4.1 + 4.4） | MCP client（stdio + Streamable HTTP），工具进入统一工具管道 |
| [coding-agent-model-metadata](improvements/coding-agent-model-metadata.md) | ✅ SHIPPED (2026-12-05) | 🟢 P2 | pi-alignment P2（2.0 切片）+ P4（4.2） | 模型目录（contextWindow/价格/模态）+ thinking level + 虚拟模型路由 |
| [coding-agent-session-ux-trust](improvements/coding-agent-session-ux-trust.md) | ✅ SHIPPED（2026-12-08 归档）—— OpenSpec change `2026-12-07-phase4-session-ux-trust/` | 🟢 P2 | pi-alignment P4（4.3） | 会话树命令收尾 + 审批接主路径 + 项目信任 + 安全边界声明 |
| [coding-agent-streaming-real](improvements/coding-agent-streaming-real.md) | ✅ SHIPPED（2026-12-01，接管 3 个既有提案） | 🟠 P1 | pi-alignment P2（2.3） | 真增量流式（网络层 delta）、UTF-8 安全切分、sink 生命周期 |
| [coding-agent-tool-discovery-tiering](improvements/coding-agent-tool-discovery-tiering.md) | ✅ SHIPPED（2026-12-05 验真订正：原 `🔴 OPEN` 是状态漂移，非未实施） | 🟠 P1（Phase 1.4；依赖 1.2 工具协议） | pi-alignment P1（1.4） | 工具太多时既要「模型看得见」又要「token 不爆」——暴露度分层 + 按需发现 |
| [coding-agent-tool-protocol](improvements/coding-agent-tool-protocol.md) | ✅ SHIPPED（2026-12-15 收口：§五 全部判据已逐条核对兑现、#35/#36 残余已闭合 —— 详见下方；此前状态为 🟡 PARTIAL，其最后一条增量记录：**V8 已落地** —— 装配期能力位（`optional<bool>` + 未填即 run 启动 fail-fast，错误信息点名 `available_models`）+ free_text 解析器**下沉为公共单一实现**（插件与 harness 共用，不是两份拷贝）+ harness 侧 free_text 路径（不下发 `tools`、system 消息列工具名、自由文本还原成调用并真实执行）；change `2026-12-02-tool-protocol-v8-capability` 已归档（`--strict` valid），守卫 `test_agent_harness_capability` 4 例 / 23 断言 ⇒ core 298/298 + examples 39/39。**V7 亦已落地**（执行回路收尾处统一打标 `meta["protocol"]` = native_tool_call / free_text；回路之外键缺席；阶段 F 不适用；「不得降级」= 解析器调用计数可观测；change `2026-12-02-tool-protocol-v7-protocol-label` 已归档，守卫 7 例 / 36 断言 ⇒ core 299/299 + examples 39/39）。**V5 亦已落地**（并行工具执行：轻量 `std::jthread` + index 槽位，回填顺序 == 调用顺序；`tool_call_id` 配对键进两个发射点；§二.7.2 三条款 + 链帧跨线程播种；`parallel=false` 逃生阀；change `2026-12-03-tool-protocol-v5-parallel` 已归档，守卫 6 例 / 53 断言 ⇒ core 300/300 + examples 39/39 + TSan 0 warning）。**本提案 §五 判据（V1/V2/V3/V4a/V4b/V5/V6/V7/V8/V9/V10）已全部兑现** —— **2026-12-15 逐条核对**：5 个未勾的框（V1/V2/V3/V4a/V4b/V6）均已补上**守卫证据**并勾选（V6 按 ADR-0091 §五 已降级为非阻断观察 ⇒ N/A）；**残余的 #35 / #36 亦已闭合**（#35 `tool.execution.update` 2026-12-09 落地；#36 调用前 block/改参 2026-12-03 的 3.2a hook 通路落地）⇒ **本提案无残余，转 ✅ SHIPPED**（判定依据逐条见 §Acceptance Criteria 各条的守卫引用） | 🔴 P0 | pi-alignment P1（1.2） | 原生 tool calling（schema 下发 + tool 角色回填 + 并行 + 校验 + 截断 + 生命周期事件） |
| [coding-agent-toolcall-delta-progress](improvements/coding-agent-toolcall-delta-progress.md) | ✅ SHIPPED（2026-12-18；AC-S1…S8 + AC-F1…F4 全兑现 —— 实现 commit 57cd99d1 + 7cf7886c，critic 复审 APPROVE，验收见 .rddf/reviews/coding-agent-toolcall-delta-progress-verify.md，归档 openspec/changes/archive/2026-12-18-coding-agent-toolcall-delta-progress/） | 🟠 P2 | post-4 | 工具轮参数生成期无可见进度：`harness.tool_call.delta` 总线主题（字段级需求已到位，2026-12-17） |
| [coding-agent-toolcall-streaming](improvements/coding-agent-toolcall-streaming.md) | ✅ SHIPPED（2026-12-17；AC-1…AC-15 全兑现 —— 实现 commit 9acb2a7d，验收见 .rddf/reviews/coding-agent-toolcall-streaming-verify.md，归档 openspec/changes/archive/2026-12-17-coding-agent-toolcall-streaming/） | 🟠 P1 | post-4 | 工具轮无法流式：provider 层 tool_calls delta 缺失 + 流式桥接零生产接线（解除回落前须先立能力位与降级语义） |
| [coding-agent-transcript-enablement](improvements/coding-agent-transcript-enablement.md) | ✅ SHIPPED（2026-11-30） | 🟠 P1 | pi-alignment Phase 1 收尾（行为变更） | 在 chat 路径启用 `SessionWriter`（transcript 落盘），补齐 `conversation.*` 的发射方，并修掉该 sink 的析构/隔离缺陷 |
| [coding-agent-turn-loop](improvements/coding-agent-turn-loop.md) | ✅ SHIPPED（2026-12-16 作者批准翻牌；AC-1…AC-7 全勾（按 ADR-0090 §五 逐条回填措辞）+ ADR-0090 V1…V9 全勾 ⇒ 实质残余为零；ADR-0090 同日翻为 ✅ Approved） | 🔴 P0 | pi-alignment P1（1.1 + 1.3） | 由 harness 持有 turn/run 生命周期，替换「单趟 DSL 图 = 一次对话」的现状 |
| [consolidate-loop-phases-to-shared-helpers](improvements/consolidate-loop-phases-to-shared-helpers.md) | ✅ SHIPPED (2026-10-14 audit verification) |  |  |  |
| [context-compactor](improvements/context-compactor.md) | ✅ SHIPPED (2026-10-14 audit verification) | P1 | wave-4 (re-activated 2026-08-12，原 wave-2 延迟至前置条件 ship) | canonical topic registry |
| [control-plane-eval-c2-alignment](improvements/control-plane-eval-c2-alignment.md) | ✅ SHIPPED (2026-09-03, Sprint 25 Change #2) | P0 | post-6c | scripts/control-plane-eval.py C2 脚本与决策树对齐;--relaxed 模式;保住复评机制信号价值 |
| [dsl-runtime-semantics-defects](improvements/dsl-runtime-semantics-defects.md) | ✅ SHIPPED (2026-11-28，两处缺陷均已修 + known-defect 已翻转) | 🟠 P1（DSL 语义缺陷，非阻塞 Phase 1 开工） | pi-alignment Phase 0.7 产出（不占路线图工时；与 `dsl-test-first-harness` 同批发现） | 两处「规格/契约说支持、实现静默失效」的 DSL 运行时缺陷 |
| [dsl-test-first-harness](improvements/dsl-test-first-harness.md) | ✅ SHIPPED (2026-11-27，Phase 0.7 测试门已建；见文末「实施记录」的验证与偏差) | 🔴 P0（Phase 1 之前的测试门） | pi-alignment Phase 0.7（Phase 0 决策之后、Phase 1 实施之前） | 先把 DSL 运行时语义与被证伪的缺陷固化为「可自动翻转」的测试矩阵，再改实现 |
| [dslengine-default-auto-approve-tighten](improvements/dslengine-default-auto-approve-tighten.md) | ✅ SHIPPED（2026-12-26：ADR-0098 D1–D6 实施完成 —— 默认 callback 置空 fail-closed + 唯一 opt-in `set_approval_callback` + 结构化 `ApprovalOutcome` / typed `PermissionDenied` 信封；AC-B1..B9 验收 PASS；实现 `1bf6fcd5` + `b5640ded`，治理回填 `b667342e`；归档 `openspec/changes/archive/2026-12-26-dslengine-default-auto-approve-tighten/`；verdict cache `.rddf/state/verifier/.ac-verdict-dslengine-default-auto-approve-tighten.json`；全量 ctest -LE must_realllm 398/398 PASS；sync-pdk contract 4/4） | 🟠 P1 | post-4 | ADR-0097 V4 范围外残余：全局 DSLEngine 默认 auto-approve 收紧（须先立 ADR + 迁移清单） |
| [evidence-gate-golden-task-redesign](improvements/evidence-gate-golden-task-redesign.md) | ✅ SHIPPED (2026-12-11) | 🟠 P1（ADR-0074 D4 的 Go 条件缺有效数据；Wave 3 推进的前置证据） | pi-alignment 收尾 | Evidence Gate 的 golden 任务集（旧方言）与当前 parser / prompt 的**三方不兼容** |
| [fix-agent-simple-dsl-relative-next](improvements/fix-agent-simple-dsl-relative-next.md) | ✅ SHIPPED (2026-12-26：DSL next 改为完整节点路径 / initial.md 删除 / agent_simple smoke 注册 / dsl.md §4.3 写明 / llm_call 补 llama-default 工具桥接) | 🟢 P2 | dsl-runtime | agent_simple 示例 DSL 用相对 next 路径 ⇒ Next node not found: prepare |
| [fix-dsl-assert-jump-target](improvements/fix-dsl-assert-jump-target.md) | ✅ SHIPPED（2026-12-09，change `2026-12-09-fix-dsl-assert-jump-target` 归档） | 🟠 P1（DSL 控制流正确性） | pi-alignment Phase 0/1（可与 turn loop 并行） | `assert.on_failure` 跳转永久失效（目标路径带前导空格）+ 跳转后的"被跳过节点"未定义 |
| [fix-httplib-ssl-macro-odr](improvements/fix-httplib-ssl-macro-odr.md) | ✅ SHIPPED (2026-11-28：宏改为全局编译定义 + 守卫脚本 + 云 adapter 回归用例) | 🟠 P1 | 非路线图（构建正确性修复） | `CPPHTTPLIB_OPENSSL_SUPPORT` 只在单个 TU 内定义 ⇒ httplib inline 符号 ODR 违例（含 SIGSEGV 复现） |
| [fix-loop-agent-bypass](improvements/fix-loop-agent-bypass.md) | ✅ SHIPPED (2026-08-03) | P0 | wave-1 | canonical topic registry；Evidence Gate准备 |
| [fix-markdown-parser-yaml](improvements/fix-markdown-parser-yaml.md) | ✅ SHIPPED (2026-08-05, Wave 2 P1) | P1 | wave-2 | Schema校验基础；YAML frontmatter解析 |
| [fix-tool-registry-signal-handler-shutdown](improvements/fix-tool-registry-signal-handler-shutdown.md) | ✅ SHIPPED (2026-08-08) | P0 | chat-async-io Phase 0 (precondition) | Schema校验基础 |
| [from-roadmap-phase-6c-control-plane-eval](improvements/from-roadmap-phase-6c-control-plane-eval.md) | ✅ SHIPPED（2026-12-16 作者批准翻牌；Wave 4 `control-plane-eval` 已 ship + archived 2026-09-02） | P1 | phase-6c | 启动条件评估；Control Plane决策树 |
| [from-roadmap-phase-6c-evidence-gate](improvements/from-roadmap-phase-6c-evidence-gate.md) | ✅ SHIPPED (2026-10-14 audit verification) | P0 | phase-6c | Evidence Gate决议；parse-valid阈值；task-success阈值 |
| [from-roadmap-phase-6c-execution-baseline](improvements/from-roadmap-phase-6c-execution-baseline.md) | ✅ SHIPPED (2026-10-14 audit verification) | P0 | phase-6c | few-shot examples；golden suite；V1/V2/V3 prompt |
| [from-roadmap-phase-6c-execution-dsl](improvements/from-roadmap-phase-6c-execution-dsl.md) | ✅ SHIPPED（2026-12-16 作者批准翻牌；Wave 3 `execution-dsl` 已 ship + archived 2026-09-02（D3/D5 落；D2 因 Evidence Gate Conditional 未触发 = N/A；ADR-0072 ✅ Approved 2026-12-12）） | P0* | phase-6c | $var变量；declarative语法糖；双语法共存 |
| [from-roadmap-phase-6c-execution-envbackend](improvements/from-roadmap-phase-6c-execution-envbackend.md) | ✅ SHIPPED（2026-12-16 作者批准翻牌；Wave 1 `execution-envbackend` 已 ship + archived 2026-08-18（ADR-0075 D1+D2+D3+D5 全 ship）） | P0 | phase-6c | LocalBackend；DockerBackend；EnvValidationHook |
| [from-roadmap-phase-6c-schema-complete](improvements/from-roadmap-phase-6c-schema-complete.md) | ✅ SHIPPED（2026-12-16 作者批准翻牌；Wave 1 `schema-complete` 已 ship + archived 2026-08-18（ADR-0073 D3 校验层落地；ADR-0073 ✅ Approved）） | P0 | phase-6c | DECLARE_TOOL V3自动生成；ToolCoordinator校验层 |
| [from-roadmap-phase-6c-validation-refinements](improvements/from-roadmap-phase-6c-validation-refinements.md) | ✅ SHIPPED (2026-10-14 audit verification) | P1 | wave-1-followup | ADR-0073 D3 ToolCoordinator validation semantics |
| [h-d-m-transition-guard](improvements/h-d-m-transition-guard.md) | ✅ SHIPPED（2026-09-20 归档；2026-12-09 验真订正 —— 原 `🔴 OPEN「真待 ship」` 是**审计快照过期**） | P0 | phase-6c | H→D→M Transition Guard — MetaRSI-v1 关键规则强制状态机 |
| [harness-mutation-commit-real-llm](improvements/harness-mutation-commit-real-llm.md) | ✅ SHIPPED (2026-10-15, archive 已存在) | 🔴 P0 |  | Harness mutation commit + IGenomeRegistry persist 真实 LLM 端到端 (Genome wiring 闭环第 7 环实证) |
| [harness-rsi-remove-governance](improvements/harness-rsi-remove-governance.md) | ✅ SHIPPED (2026-10-14 audit verification) |  |  |  |
| [improvement-creation-ledger-wiring](improvements/improvement-creation-ledger-wiring.md) | ✅ SHIPPED（2026-12-13：守卫 `tools/check_improvement_ledger.py`（ctest | 🟠 P2（工具链：新建提案后的台账接线无定义 ⇒ 漏一步就让两个 housekeeping 门禁变红） | governance | 新建提案后「补 `## Status:` + 跑索引生成 + 更新手写表」缺单一入口 |
| [l2-evolution-real-llm-provider](improvements/l2-evolution-real-llm-provider.md) | ✅ SHIPPED (2026-10-14 audit verification) | ✅ shipped (commit 7fc6d46, 2026-10-07) |  |  |
| [loop-harness-cancel-domain-evidence](improvements/loop-harness-cancel-domain-evidence.md) | ✅ SHIPPED（2026-12-28：V4 取消域证据切片 P3 归档 —— 实现 commit `a3a53ebe`（根树 `tests/test_pdk_chat_session_cancel_domain.cpp` 4 条 `[lc9][v4]` 用例 + 跨树共享断言 helper `tests/test_helpers/lc9_cancel_domain.h` + examples 树薄壳改造 + 验收报告 `.rddf/reviews/loop-harness-cancel-domain-evidence-verify.md`）；提案机判口径订正 commit `bd077242`（AC-V4-8 机判恢复权威 draft 的「只判定义形态」口径 —— 原抄漏形态会被 helper 文件头注释命中而假红）；合并 commit `31fef757`；13 条 AC 全部 pass（verdict cache `codebase_commit=bd077242`、`ac_fingerprint=b535fbc1`）；归档 `openspec/changes/archive/2026-12-28-loop-harness-cancel-domain-evidence/` + 新 capability spec `openspec/specs/loop-harness-cancel-domain-evidence/spec.md`（5 条 Requirement）；主仓全量 `ctest --test-dir build-test -LE must_realllm` **401/401 PASS**（ctest 总数 415）；`openspec validate --specs` 141/141；**ADR-0095 V4 未回填** —— 「工具执行中取消」在当前实现下不可达（`IToolExecutionBackend::execute(call, meta)` 不收 stop_token + harness 取消检查点只在工具执行前），属 architect 裁决项，见报告 §一 第 5 行与 governance 移交项） | 🟠 P1 | post-4 | ADR-0095 V4 取消域证据：L-C9 取消回归落根 tests/ 树 + dispose()/注册项零残留断言（Gate 3 条件② 可机判前置） |
| [loop-parent-policy-propagation-channel](improvements/loop-parent-policy-propagation-channel.md) | ✅ SHIPPED（2026-12-27：ADR-0099 D1–D8 实施完成 —— `ToolCallContext` additive 传播载荷 + 两轴显式 provenance（`policy_explicit_` / `transport_explicit_`）+ `apply_loop_subengine_contract` 唯一映射点 + 嵌套深度上限 `kMaxLoopSubengineDepth=4` + 归因/错误码四处一致 + `request_id` 唯一化 + 协作式超时；AC-A1..A10 验收 PASS（新测 13 cases / 224 assertions）；实现 `6d5690df` + `b1ede97e` + `9a4b7ba8`，治理回填 `9c9ca642`；归档 `openspec/changes/archive/2026-12-27-loop-parent-policy-propagation-channel/`；生效契约 `openspec/specs/loop-subengine-policy-audit/spec.md`；verdict cache `.rddf/state/verifier/.ac-verdict-loop-parent-policy-propagation-channel.json`；全量 ctest -LE must_realllm 400/400 PASS（414 total）；sync-pdk contract 4/4 + closure rc=0 + contract face 0 错误） | 🟠 P2 | post-4 | ADR-0097 V3 残余：生产 loop/* 子引擎路径缺父策略/transport 透传通道（须先立 ADR） |
| [loop-runtime-execution-scope](improvements/loop-runtime-execution-scope.md) | ✅ SHIPPED（2026-12-22：AC-E1-1..AC-E1-7 全部通过（verdict 26/26 pass，cache codebase_commit e34a5c9a）；实现 commit e34a5c9a；归档 openspec/changes/archive/2026-12-22-loop-runtime-execution-scope-e1/；守卫 ctest -LE must_realllm 390/390 PASS） | 🟠 P1 | post-4 | loop run 级执行作用域（E1）：provider resolver/bundle + 取消域贯通（不含 E2 预算账本） |
| [loop-runtime-execution-scope-e1-5](improvements/loop-runtime-execution-scope-e1-5.md) | ✅ SHIPPED（2026-12-23：AC-E15-1..AC-E15-8 全部通过（verdict 8/8 pass，cache codebase_commit 3a72e3ad）；实现 commit 3a72e3ad（main 归档后 00f55fcd）；归档 openspec/changes/archive/2026-12-23-loop-runtime-execution-scope-e1-5/；守卫 ctest -LE must_realllm 390/390 PASS） | 🟠 P1 | post-4 | loop run scope 残留子项闭合：provider/取消/生命周期补测 + fork 与嵌套路径的 provider 权威修复（ADR-0096 V1/V2） |
| [loop-runtime-execution-scope-e2](improvements/loop-runtime-execution-scope-e2.md) | ✅ SHIPPED（2026-12-23：E2 P2 完成（Task 1-9 全绿）→ rdd-verifier 11/11 AC pass（cache codebase_commit=ce43ba2b）→ P3 archived；main 合入 3efb8703+862c9860；归档 openspec/changes/archive/2026-12-23-loop-runtime-execution-scope-e2/；ctest -LE must_realllm EXIT 0（408/394，housekeeping_pdk_closure 环境 SKIP）；sync-pdk contract 4/4 + PDK_SYNC_NO_GIT=1 通过；ABI 判定 .rddf/reviews/loop-runtime-execution-scope-e2-abi.md=breaking/source-compatible） | 🟠 P1 | post-4 | loop run 级预算与单账本：父子预算真值表 + 单 run ledger 多投影 + 不双写负向断言（ADR-0096 V3/V4） |
| [loop-subengine-policy-audit](improvements/loop-subengine-policy-audit.md) | ✅ SHIPPED（2026-12-24：E3 P2 完成（Task 1–11 全绿）→ rdd-verifier 10/10 AC pass（verdict cache 收敛至实现提交 c0f525e6，`verification_state=passed`）→ P3 archived；实现 commit c0f525e6，closeout/archive/收尾/补全 commit 92f0e506 / 434c9469 / 3d2f0572；归档 openspec/changes/archive/2026-12-24-loop-subengine-policy-audit/；全量 ctest -LE must_realllm 396/396 PASS（housekeeping_pdk_closure 环境 SKIP）；sync-pdk contract 4/4 + PDK_SYNC_NO_GIT=1 通过；ABI 判定 .rddf/reviews/loop-subengine-policy-audit-abi.md=compatible；ADR-0097 回填 V1/V5/V6 勾选，V2/V3/V4 未闭合如实保留；残留债务由 improvement loop-subengine-policy-audit-v2-v4-closure 承接） | 🟠 P1 | post-4 | 子引擎工具面与审批面两轴隔离 + 审批传播与审计契约（ADR-0097 V1–V6） |
| [loop-subengine-policy-audit-v2-v4-closure](improvements/loop-subengine-policy-audit-v2-v4-closure.md) | ✅ SHIPPED（2026-12-25：E3.5 P2 完成（Task 1–9 全绿）→ rdd-verifier 判定 AC-1..AC-4 pass；AC-5（ADR 回填）由 architect 于 2026-12-25 补齐并闭合（ADR-0097 V1–V6 全闭合，V3/V4 带范围限定；回填 commit `18b72aeb`、复审记录 `.rddf/reviews/adr-0097-e3-5-backfill-review.md`、V2 补证验收 `.rddf/reviews/adr-0097-v2-evidence-verify.md`）→ P3 archived；实现 commit 86896fd2，verifier 报告 commit e018d474，合并/归档 commit 1f96892a；归档 `openspec/changes/archive/2026-12-25-loop-subengine-policy-audit-v2-v4-closure/`；全量 ctest -LE must_realllm 397/397 PASS（housekeeping_pdk_closure 环境 SKIP），ctest 总数 411；sync-pdk contract 4/4；openspec validate --specs 139/139；ABI 判定 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`=breaking（发布面 ToolCallContext 追加成员）；ADR-0097 V2/V3/V4 勾选与 AC 映射回填已由 architect 完成（2026-12-25）） | 🟠 P2 | post-4 | E3 子引擎安全闭环残留：ADR-0097 V2/V3/V4 证据缺口 + D8 判别力实验 |
| [mcp-transport-hardening-gaps](improvements/mcp-transport-hardening-gaps.md) | ✅ SHIPPED（2026-12-06：三条缺口全部落地；AC-1..AC-8 全绿） | 🟠 P1（含一条违反已签批硬约束的安全面） | pi-alignment P4 后续（Phase 4.1 收口后发现） | MCP 两个 transport 的上限/帧终止符/扫描复杂度三处缺口 |
| [meta-loop-harness-bridge](improvements/meta-loop-harness-bridge.md) | ✅ SHIPPED（2026-12-19：AC-1..AC-8 全兑现 —— 实现 commit 38d0ae04（ADR-0094 实施）；守卫 examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp + tests/test_execution_result_error_taxonomy.cpp；轻量路径，无 openspec change/archive） | 🟢 P2 | post-4 | harness → meta-loop 桥接：loop/meta_loop 工具 + lib/loop/meta_loop.agent.md |
| [parser-string-template-args](improvements/parser-string-template-args.md) | ✅ SHIPPED (2026-10-15 audit verification, per 早 session 2026-10-14 审计) |  |  |  |
| [pdk-chat-demo-evolution-reference-example](improvements/pdk-chat-demo-evolution-reference-example.md) | ✅ SHIPPED (2026-10-15 audit verification, per L2 reference example 完整 ship) | P1 | phase-6c | 端到端 6 段 pipeline reference example: ContextRequest → ChatSession → apply_harness_mutation → load(genome@N) → 重建 ChatSession → IEvaluator V2 → trace JSONL;消费 C2/C3/C4/G1/G2/G3/G4/Wave 3 Phase 1 全部 ship 接口,零新增公共 API。 |
| [pdk-chat-demo-v1-recap](improvements/pdk-chat-demo-v1-recap.md) | ✅ SHIPPED (2026-07-27, Phase 6a T1+T2) | P0 | phase-6a | Session持久化；Budget告警；Schema校验基础；CI集成；根CMake更新；proposals清理；active-status同步 |
| [pdk-model-router-release-face](improvements/pdk-model-router-release-face.md) | ✅ SHIPPED（2026-12-16；AC-1…AC-4 全兑现 —— 见各条证据） | 🟢 P2 | post-4 | ModelRouter 插件不在发布面：pdk/model_router 无 install 规则 + standalone 无 model_router.h |
| [pdk-release-face-content-drift-guard](improvements/pdk-release-face-content-drift-guard.md) | ✅ SHIPPED（2026-12-16；AC-1…AC-5 全兑现 —— 见各条证据） | 🟠 P1 | post-4 | check_pdk_closure 只查闭包形状不比对内容：monorepo↔独立仓同名头漂移实测抓不到 |
| [pdk-standalone-header-closure](improvements/pdk-standalone-header-closure.md) | ✅ SHIPPED（2026-12-15；AC-1…AC-5 全兑现 —— 见各条证据。⚠️ AC-2 的**口径**经修正后才可满足，见 AC-2 段与下方「口径修正」） | 🟠 P2 | post-4 | PDK 独立仓头闭包不完整：17 个 contract 头里 7 个无法独立编译 |
| [pkm-temporal-demo-scaffold](improvements/pkm-temporal-demo-scaffold.md) | ✅ SHIPPED (2026-07-28, Phase 6a T3+T4+T5) | P0 | phase-6a | ITemporalClient接口；MockBackend；CLI入口；4场景演示；测试覆盖 |
| [provider-dynamic-discovery](improvements/provider-dynamic-discovery.md) | ✅ SHIPPED (2026-10-14 audit verification) | P2 | wave-3 | PDK开发者指南；AgentForge第二领域agent |
| [rddf-status-governance](improvements/rddf-status-governance.md) | ✅ SHIPPED（2026-12-09，change `2026-12-09-rddf-status-vocabulary` 归档） | 🔴 P0（便宜且解锁后续所有跟踪） | pi-alignment Phase 0 | 状态词表闭合、单一 Status 行、索引自动生成、ship 同 commit 更新 |
| [react-loop-final-decision-tooling](improvements/react-loop-final-decision-tooling.md) | ✅ SHIPPED via `2026-09-30-react-loop-final-decision-tooling` (2026-09-30) |  |  |  |
| [real-llm-loop-level-e2e-followup](improvements/real-llm-loop-level-e2e-followup.md) | ✅ SHIPPED（2026-10-09 由 change consolidate-loop-phases-to-shared-helpers 交付；原标 CLOSED） | ✅ CLOSED |  |  |
| [sdk-consume-guard-coverage](improvements/sdk-consume-guard-coverage.md) | ✅ SHIPPED（2026-12-16；AC-1…AC-5 全兑现 —— 见各条证据） | 🟠 P1 | post-4 | SDK 消费面守卫偏薄：--consume 未覆盖插件加载 / dispose / 审批门 / SessionManager |
| [sdk-plugin-discovery](improvements/sdk-plugin-discovery.md) | ✅ SHIPPED（2026-12-16；AC-1…AC-4 全兑现 —— 见各条证据） | 🟠 P1 | post-4 | SDK prefix 插件发现断链：插件装在 lib/pdk/<name>/，loader 不认 prefix 且不递归 |
| [session-manager-jsonl](improvements/session-manager-jsonl.md) | ✅ SHIPPED (2026-10-14 audit verification) | P1 | wave-2 | PDK开发者指南 |
| [session-tree-commands](improvements/session-tree-commands.md) | ✅ SHIPPED（2026-12-04，change `2026-12-04-phase4-session-tree-ux` 归档） | P2 | wave-1 | PlanExecute循环 |
| [session-tree-tui](improvements/session-tree-tui.md) | ✅ SHIPPED（2026-08-07 归档；2026-12-09 验真订正 —— 原 `⛔ BLOCKED` 是**过期阻塞**，非未实施） | P2 | wave-2 | PlanExecute循环 |
| [tf-integration-coverage](improvements/tf-integration-coverage.md) | ✅ SHIPPED (2026-10-14 audit verification) | P1 | default | canonical topic registry |
| [tool-error-envelope-wire-code](improvements/tool-error-envelope-wire-code.md) | ✅ SHIPPED（2026-12-22：追溯记录落盘；实现 commit `19313ef957b87c2be97dee4dd5fe440616ae5a9d`；轻量路径，无 openspec change；残余 3 项（PDK 工具产出端切 canonical / 真 LLM E2E / 独立 `hydraforge-pdk` 构建验证）不属本提案，见 `loop-cleanup-plan-2026-12.md:186`） | 🟠 P2 | post-4 | ADR-0023 v1.1 错误信封 lossless wire code 的 as-built 追溯记录（实现 commit 19313ef9；轻量路径，无 openspec change） |
| [tool-execution-event-contract-unification](improvements/tool-execution-event-contract-unification.md) | ✅ SHIPPED（2026-12-11；工作项 ①②③ 全部完成） | 🟠 P1 | ADR-0072 D1 收尾 | 工具事件的**契约统一** —— `session_id` 键位两位置 + 缺省语义差异、DSL 无事件路径、`dsl_call` 仅回放，三件事收进同一份「事件契约」 |
| [tool-execution-update-streaming](improvements/tool-execution-update-streaming.md) | ✅ SHIPPED（2026-12-09，change `2026-12-09-tool-execution-update-streaming` 归档） | 🟠 P1 | pi-alignment Phase 4 后（E 组） | 让工具执行产出**实时增量**——把 ADR-0072 D1 已 ship 但**生产从未接线**的流式通道真正接上，并让 Pi #35 的 `tool.execution.update` 有真实生产者 |
| [tool-registry-read-safety](improvements/tool-registry-read-safety.md) | ✅ SHIPPED（2026-12-07 归档；2026-12-09 验真订正 —— 原 `🔴 OPEN` 是状态漂移，非未实施） | 🟠 P1（核心类潜在 UB + 解锁两项已登记缺口；**不是**在跑的 bug，故非 P0） | 工程债 / 并发契约 | `ToolRegistry` 读路径无锁 ⇒ 每轮声明集构建与运行期增删工具冲突 |
| [turn-loop-example](improvements/turn-loop-example.md) | ✅ SHIPPED（2026-12-21：AC-1..AC-14 验收完成——13 pass / 1 partial（AC-1 allowlist 文本 caveat）/ 0 fail，verdict cache codebase_commit 261ed637；实现 commit 8cdf530b；归档 openspec/changes/archive/2026-12-21-turn-loop-example/；守卫 examples_turn_loop_smoke + qwen real-llm S1/S2/S3/S4/S6/S8 6/6 PASS） | 🟠 P2 | post-4 | examples/turn_loop：可跑真实 LLM 的 turn-loop + harness→meta-loop 示例（S1–S10 / AC-1..AC-14） |
| [wave-3-finetune-base-model](improvements/wave-3-finetune-base-model.md) | ✅ SHIPPED（Phase 1 于 2026-09-23 归档；2026-12-09 验真订正 —— 原 `🔴 OPEN「cooling-off 中」` 是**审计快照过期**） |  |  |  |
| [wave-3-phase-2-d4-lora-pipeline](improvements/wave-3-phase-2-d4-lora-pipeline.md) | ✅ SHIPPED (2026-10-14 audit verification) | P0 |  |  |
| [coding-agent-interfaces](improvements/coding-agent-interfaces.md) | 🟡 PARTIAL（3.1 两段均 ship；**#68 ✅ / #67 🟡** —— Pi 的 RPC 是 33 命令；**2026-12-03 3.1b 已补**：清单本体产出（33 条逐条 + **11 条显式 N/A 集**逐条理由），本批实现 **11 条**（clear_queue / new_session / cycle_model / get_available_models / switch_session / get_session_stats / get_fork_messages / get_entries / get_last_assistant_text / set_session_name / get_commands）⇒ 命令面 **22/33**；守卫 `test_pdk_chat_demo_rpc_commands`（表驱动 + 8 定向，10 例 / 91 断言）⇒ core 301/301 + examples 40/40 + TSan 0 warning；change `2026-12-03-interfaces-rpc-commands` 已归档。**2026-12-03 作者裁决：#67 记 🟡**（只认命令面 22/33 实做；**11 条显式 N/A 不计覆盖**）⇒ **O1 = 52**、加权 **54.0/70 = 77.1%** ⇒ **Phase 3 出口 O1 门（≥53）未达成，差 1 条**（加权门已达成）。后续路径：① 从 Phase 4 取 1 条转 ✅（`#47`/`#48`，属范围扩展）；② 调出口阈值（需 architect）） | 🟠 P1 | pi-alignment P3（3.1） | print / JSON / RPC / SDK 四种接口共用同一 agent + session |
| [dsl-generator-loop-hardening](improvements/dsl-generator-loop-hardening.md) | 🟡 PARTIAL（partially shipped: 2026-11-28：第一阶段 6/6 项完成 + E2E 12 cases 全绿；仅剩长链性能的定量记录与第二阶段） | 🟠 P1（D1/D2 缺陷修复）/ 🟢 P2（协议与产品化） | post-pi-alignment（不进 13 周主计划；D1/D2 可提前） | 让 `generate_subgraph` 成为可靠的「LLM 自写工作流」元循环扩展点 |
| [fix-lib-dsl-end-soft-path](improvements/fix-lib-dsl-end-soft-path.md) | 🟡 PARTIAL（2026-12-09：方案 A 已落地 —— 9 文件 / 17 处 `next` 与 1 处散文已改为 `/__system__/end_soft`；守卫扩面 / 引用完整性校验 / 文档 / 加载用例仍未做） | 🟢 P2（潜伏缺陷：当前无运行时影响，但标准库文件全部不可执行） | pi-alignment 之后 / dsl-runtime | `lib/**/*.md` 的 `next: ["/end_soft"]` 指向不存在的路径（真实路径是 `/__system__/end_soft`） |
| [l2-release-metrics-real-llm-drop-ratio](improvements/l2-release-metrics-real-llm-drop-ratio.md) | 🟡 PARTIAL（partially shipped: 2026-10-07, Case 2 ship + R8.1 红线触发 deferred) | 🟠 P1 |  |  |
| [pdk-chat-demo-followups](improvements/pdk-chat-demo-followups.md) | 🟡 PARTIAL (2026-10-15 audit verification, D6 已 ship + D1-D5 + D7-D8 待 ship) | P2 | 自由 (phase-n/a) | pdk-chat-demo 与 PDK / core 设施边界收敛后的剩余 follow-up 事项 |
| [self-evolution-9-stage-real-llm-end-to-end](improvements/self-evolution-9-stage-real-llm-end-to-end.md) | 🟡 PARTIAL (2026-10-15 audit verification, 段 3+8 ship + 段 1-2+4-7 待 ship) | 🟢 P2 |  |  |
| [adr-0023-v1-1-subengine-wire-envelope](improvements/adr-0023-v1-1-subengine-wire-envelope.md) | 🔴 OPEN（2026-12-29 立项；metis 1 轮 gap 分析已落「metis 结论」段） | 🟠 P1 | post-4 | ADR-0023 v1.1 V1 子引擎内部工具失败 wire code 丢码修复 + 6 码全链断言（含实现修复） |
| [loop-default-path-convergence](improvements/loop-default-path-convergence.md) | 🔴 OPEN（2026-12-27 立项；oracle 方案 D 裁决已出；**作者已于 2026-12-27 14:52 UTC 签批 5 项打包内容**（issue #30，cooling-off **不覆盖**）⇒ 生效动作待 **2026-12-28 12:50 UTC** 到期后执行同一原子动作；**D-A7 补充口径（objective 口径消歧 + V6 时点拆分）已获作者补充签批（2026-12-27 15:47 UTC，oracle REJECT 后按意见修订，见审稿记录 §六）；cooling-off 沿用原起点 ⇒ 到期 2026-12-28 12:50 UTC；生效前 T1 不得实施**）；**2026-12-29 状态更新**：ADR-0095 v1.1 amendment 已于 **2026-12-28 生效**（生效原子动作 commit `7ff31330`，amendment 状态 `✅ Approved`，批准日期 2026-12-27）⇒ 生效前置条件已满足，**T1 可开工**（经 rdd-builder P0 进 change；T1 范围 = 本文 T0/T1/T2 拆分中的 T1 行） | 🟠 P1 | post-4 | ADR-0095 阶段 B：兼容矩阵（V1 四态真值表）+ V3 弃用信号 + V6 迁移清单 + 默认值翻转（Gate 3 前 T1 / Gate 3 后 T2） |
| [loop-harness-tool-cancel-evidence](improvements/loop-harness-tool-cancel-evidence.md) | 🔴 OPEN（2026-12-29 立项；metis 1 轮 gap 分析已落「metis 结论」段） | 🟠 P1 | post-4 | ADR-0095 V4 工具执行中协作式取消的根树证据（补证切片 · 零生产改动） |
| [from-roadmap-phase-7-control-prompts](improvements/from-roadmap-phase-7-control-prompts.md) | ⏸ GATED by ADR-0076 翻牌（+ 服务化路线未决，2026-12-15） | P0 | phase-7 | MCP prompts；select_subgraphs；Evidence Gate审计 |
| [from-roadmap-phase-7-control-resources](improvements/from-roadmap-phase-7-control-resources.md) | ⏸ GATED by ADR-0076 翻牌（+ 服务化路线未决，2026-12-15） | P1 | phase-7 | MCP resources；stdlib subgraph URI |
| [from-roadmap-phase-7-control-stdio](improvements/from-roadmap-phase-7-control-stdio.md) | ⏸ GATED by ADR-0076 翻牌（+ 服务化路线未决，2026-12-15） | P0 | phase-7 | JSON-RPC 2.0；stdio transport |
| [from-roadmap-phase-7-control-token](improvements/from-roadmap-phase-7-control-token.md) | ⏸ GATED by ADR-0076 翻牌（+ 服务化路线未决，2026-12-15） | P0 | phase-7 | 静态token；Bearer鉴权；0600权限 |
| [from-roadmap-phase-7-control-tools](improvements/from-roadmap-phase-7-control-tools.md) | ⏸ GATED by ADR-0076 翻牌（+ 服务化路线未决，2026-12-15） | P0 | phase-7 | tools/list；tools/call；inputSchema零转换 |
| [adr-0072-d1-stream-v2-true-streaming](improvements/adr-0072-d1-stream-v2-true-streaming.md) | ⛔ SUPERSEDED by coding-agent-streaming-real (2026-11-27, roadmap §九) | 🟠 P1 | post-6c | 真正增量流式输出 (非切片回放); 满足用户原始诉求 "长输出实时显示" |
| [fix-stream-handle-sink-lifecycle](improvements/fix-stream-handle-sink-lifecycle.md) | ⛔ SUPERSEDED by coding-agent-streaming-real (2026-11-27, roadmap §九) | P2 | post-6c | NodeExecutor 持有 stream_sink_ raw pointer, sink owner 未明确定义, 可能 UAF |
| [fix-stream-handle-utf8-chunk-boundary](improvements/fix-stream-handle-utf8-chunk-boundary.md) | ⛔ SUPERSEDED by coding-agent-streaming-real (2026-11-27, roadmap §九) | P2 | post-6c | kStreamChunkSize=64 字节切片在 UTF-8 多字节字符中间截断, 产生无效 UTF-8 chunk |
| [from-roadmap-phase-6b-evidence-gate](improvements/from-roadmap-phase-6b-evidence-gate.md) | ⛔ SUPERSEDED by from-roadmap-phase-6c-evidence-gate (2026-09-02) | P0 | phase-6b | Evidence Gate决议；parse-valid阈值；task-success阈值 |
| [from-roadmap-phase-6b-execution-baseline](improvements/from-roadmap-phase-6b-execution-baseline.md) | ⛔ SUPERSEDED by from-roadmap-phase-6c-execution-baseline (2026-09-02) | P0 | phase-6b | few-shot examples；golden suite；V1/V2/V3 prompt |
| [from-roadmap-phase-6b-execution-dsl](improvements/from-roadmap-phase-6b-execution-dsl.md) | ⛔ SUPERSEDED by from-roadmap-phase-6c-execution-dsl (2026-09-02) | P0 | phase-6b | $var变量；declarative语法糖；双语法共存 |
| [from-roadmap-phase-6b-execution-envbackend](improvements/from-roadmap-phase-6b-execution-envbackend.md) | ⛔ SUPERSEDED by from-roadmap-phase-6c-execution-envbackend (2026-09-02) | P0 | phase-6b | LocalBackend；DockerBackend；EnvValidationHook |
| [from-roadmap-phase-6b-governance-rituals](improvements/from-roadmap-phase-6b-governance-rituals.md) | ⛔ SUPERSEDED by 2026-07-10-phase5-sprint22-drift-strategic-gate ship (2026-09-02) | P1 | phase-6b | Sprint Review；Drift Gate；ADR与spec对齐 |
| [from-roadmap-phase-6b-platform](improvements/from-roadmap-phase-6b-platform.md) | ⛔ SUPERSEDED (2026-09-02 cleanup, dual ship 替代) | P1 | phase-6b | .agent.md schema 校验 |
| [from-roadmap-phase-6b-schema-complete](improvements/from-roadmap-phase-6b-schema-complete.md) | ⛔ SUPERSEDED by from-roadmap-phase-6c-schema-complete (2026-09-02) | P0 | phase-6b | DECLARE_TOOL V3自动生成；ToolCoordinator校验层 |
| [from-roadmap-phase-7-control-client](improvements/from-roadmap-phase-7-control-client.md) | ⛔ SUPERSEDED by coding-agent-mcp-client (2026-12-15) | P1 | phase-7 | 外部MCP client；backend policy |
| [r13-4-confidential-redaction-real-llm](improvements/r13-4-confidential-redaction-real-llm.md) | ⛔ SUPERSEDED (2026-10-15, Oracle 路径 1 + dual-agent 调研阻断) | 🟠 P1 |  |  |
| [rsi-anti-cheat-real-llm](improvements/rsi-anti-cheat-real-llm.md) | ⛔ SUPERSEDED (2026-10-15, dual-agent 调研阻断) | 🟠 P1 |  |  |
| [add-improve-format-conflict](improvements/add-improve-format-conflict.md) | ⛔ CANCELLED（2026-12-13 复核后关闭：修的是**从未触发**的路径，且 AC-1 判据错位；详见文末「结案记录」） | 🟠 P2（工具链/governance：`add-improve` 的 HARD-GATE 在本仓**结构性不可满足**） | pi-alignment 之后 / governance | `add-improve` skill 的 Phase-2 门禁（frontmatter + 7 段 + roadmap 主题）与本仓 104 份提案约定互斥 |
| [adr-0072-d4-env-vars-redaction](improvements/adr-0072-d4-env-vars-redaction.md) | ⛔ CANCELLED（closed: 2026-10-16 dual-agent review, per Pattern #10 hygiene) | 🟠 P1 | post-6c | env_vars 字段 secrets redaction 协议 (与 ADR-0068 §3.1 api_key 同类) |
| [chat-async-io-steering](improvements/chat-async-io-steering.md) | ⛔ CANCELLED (DECOMPOSED 2026-08-08) (2026-10-14 audit verification) | P2 | wave-3 | PlanExecute循环；ForkJoin循环 |
| [coding-agent-harness-transcript-topics](improvements/coding-agent-harness-transcript-topics.md) | ⛔ CANCELLED（closed: 2026-11-30，裁决 **C：不落盘**；D 条拆出为 `coding-agent-transcript-enablement`） | 🟠 P1 | pi-alignment Phase 1 收尾（治理面 → 行为变更） | `harness.turn.*` / `harness.run.*` 是否进入 **transcript**（`<id>.v1.jsonl`，`SessionWriter`）；若进，哪些主题、用什么判别字段、与折叠模式如何共存 |
| [fix-flatten-layers-comment-drift](improvements/fix-flatten-layers-comment-drift.md) | ⛔ CANCELLED (placeholder-archived 2026-09-25) (2026-10-14 audit verification) | P3 (cosmetic docs drift) |  |  |
| [fix-generate-subgraph-static-next](improvements/fix-generate-subgraph-static-next.md) | ⛔ CANCELLED (PLACEHOLDER 2026-09-25) (2026-10-14 audit verification) | P3 (deferred from F1) |  |  |
| [from-roadmap-phase-7-control-http-sse](improvements/from-roadmap-phase-7-control-http-sse.md) | ⛔ CANCELLED（descoped: 2026-09-02, Phase 7c） | P2 | phase-7 | HTTP+SSE；SSE transport |
| [intent-classification-router](improvements/intent-classification-router.md) | ⛔ CANCELLED (PLACEHOLDER 2026-09-25) (2026-10-14 audit verification) | P3 (deferred) |  |  |
| [fork_join_dsl_migration](improvements/fork_join_dsl_migration.md) | 🔍 FUTURE-TRACKER (2026-10-15 audit verification) | P2 | phase-6b | ForkJoinLoop → DSL `loop/run_fork_join` 工具迁移 |

**共 134 份** — SHIPPED 98 · PARTIAL 6 · OPEN 3 · GATED 5 · SUPERSEDED 13 · CANCELLED 8 · FUTURE-TRACKER 1
<!-- END GENERATED INDEX -->

## Status Legend

| Symbol | Meaning |
|--------|---------|
| ⚪ pending | 已创建 improvement 文件, 待立项 OpenSpec change |
| 🟡 active | 立项 OpenSpec change 进行中 |
| ✅ shipped | OpenSpec change ship + improvement 闭环 |
| 🚫 blocked | 依赖上游 ship 后才能立项 |

## Maintenance Rules

1. **新 improvement 创建**: 添加行 (Name | 🟠/🔴 priority | ⚪ pending | 🤝 source | created)
2. **OpenSpec change 立项**: 更新 Status `⚪ pending` → `🟡 active`, 在对应 OpenSpec change 关联
3. **OpenSpec change ship**: 更新 Status `🟡 active` → `✅ shipped`, 注明 commit hash + date
4. **Deferral**: 更新 Status 注明 deferral reason + link 到后续 OpenSpec change

## 关联 Roadmap

- **Pi Alignment** (2026-11-27 → 2027-02): `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md`（**当前唯一 objective 路线图**）
- **Pre-Wave3** (2026-09-21 → Wave 3 shipped): `.rddf/roadmap/2026-09-21-pre-wave3-to-wave3-execution-plan.md`（已完成，历史）
- **Post-L2-RealLLM** (2026-10-07 → ?): `.rddf/roadmap/2026-10-07-post-l2-real-llm-roadmap.md`（G1 已 ship；G4 archive 已存在；G5/G6 superseded）
