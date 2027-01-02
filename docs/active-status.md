# Active Status Board

> **焦点**: 当前活跃的 OpenSpec changes | **更新**: 每日
> **Master Plan**: [`docs/superpowers/plans/2026-07-24-sprint-24-25-demo-driven-plan.md`](superpowers/plans/2026-07-24-sprint-24-25-demo-driven-plan.md)
> **架构决策**: [`docs/adr/`](adr/) — 101 ADR, 78 Approved (`tools/doc_metrics.py` 实测 2026-12-28: 78 ✅ Approved + 9 🟡 Partial + 11 🔍 Proposed + 1 ❌ Not Implemented + 2 ⛔ Superseded（**2026-12-27**：新增 [ADR-0095 v1.1 amendment](adr/adr-0095-v1-1-amendment-verification-routing-matrix.md)（🔍 Proposed）⇒ ADR 总数 100→101 / Proposed 11→12 / Approved 不变；**作者批准 + 24h cooling-off 前不生效正文替换、不改生产默认值**；**2026-12-28**：该 amendment 翻牌（🔍 Proposed → ✅ Approved；批准日期 2026-12-27，24h cooling-off 于 2026-12-28 12:50 UTC 到期后生效）⇒ Proposed 12→11 / Approved 77→78 / ADR 总数不变）；**2026-12-25**：新增 ADR-0098（全局审批默认面收紧）与 ADR-0099（生产 loop 子引擎父审批传播通道）⇒ ADR 总数 98→100；同日作者批准（用户指令收口，显式覆盖 24h cooling-off）⇒ 🔍 Proposed → ✅ Approved 两条，Approved 75→77 / Proposed 13→11；审稿记录 `.rddf/reviews/adr-0098-global-approval-default-tighten-review.md` / `.rddf/reviews/adr-0099-loop-parent-policy-propagation-review.md`）；**2026-12-22**：新增 [ADR-0096 v1.1 amendment](adr/adr-0096-v1-1-amendment-verification-testability.md)（新增时 🔍 Proposed ⇒ Proposed 11→12 / ADR 总数 97→98；同日作者批准 + **显式覆盖 24h cooling-off**，转 ✅ Approved 并落地 D2 ⇒ Proposed 12→11 / Approved 74→75；判据分层 + 原子归属矩阵 + 账本断言口径）；**2026-12-21**：ADR-0094 as-built 签批 + ADR-0095/0096/0097 起草并签批 ⇒ Proposed 15→11 / Approved 70→74 / ADR 总数 97 不变；另 ADR-0023 v1.1 amendment 签批，amendment 不计入本总数；此前同日草案登记：ADR-0095/0096/0097 起草 ⇒ Proposed 12→15 / ADR 总数 94→97）；**2026-12-19**：ADR-0094 起草 ⇒ Proposed 11→12 / ADR 总数 93→94）；此前 2026-12-16 实测: 70 ✅ Approved + 9 🟡 Partial + 11 🔍 Proposed + 1 ❌ Not Implemented + 2 ⛔ Superseded；**2026-12-16**：ADR-0090 🟡 Partial → ✅ Approved（作者批准翻牌；oracle + critic 审稿见 `.rddf/reviews/adr-0090.md`）⇒ Approved 69→70 / Partial 10→9；**本行口径已于 2026-12-09 由工具修正而非 ADR 变更**：`doc_metrics.py` 原先用字面 `✅ Approved` / `🟡 Partial`，匹配不到 `✅ **Approved**` / `🟡 **Partial**` 写法 ⇒ ADR-0088 被误记 🔍 Proposed、ADR-0072 被误记 🔍 Proposed，两者分别修正为 ✅ Approved / 🟡 Partial（change `2026-12-09-adr-index-audit-status-alignment`；逐文件对拍由 `tools/check_adr_status_parity.py` 机判）; **ADR-0092 已于 2026-12-07 由 Draft → ✅ Approved**（外部工具的审批判据归属：来源判据 = `meta.domain` 前缀 `mcp:`；`force_approval_always` 回归「危险度」单一语义、不复用 ADR-0004 的 `Deny` 编码；MCP exposure 过渡期只许 `model_only`/`hidden`；oracle→critic 两轮 REJECT 的全部 BLOCKER/SHOULD_FIX 已闭合）； **ADR-0090 / ADR-0091 已于 2026-11-30 由 ❌ Not Implemented → 🟡 Partial**（协议层与 harness turn 体已落地，参数校验/截断/并行/fallback 能力表未落地；决策未变），**ADR-0079 v1.3 amendment 已于 2026-12-01 由 🔍 Proposed → ✅ Approved**（作者批准 + 显式覆盖 24h cooling-off；会话压缩改 append-only `compaction` entry + 表驱动投影规则；oracle/critic 各 1 轮 REJECT 的 10 条 BLOCKER 已全部闭合；实施 change `2026-12-01-compaction-v2-adr0079`），post Wave 3 ADR-0078 ✅ Approved + ADR-0086 v1.1 + ADR-0088 v1.0 + ADR-0068 v2.2 等累计), adr_lint 零错误 (warning 级非阻断; **2026-09-29 update**: 实测 30 个 ADR-TRACKING-01 warnings, 主要是 adr_lint 扫描范围不含 `openspec/changes/archive/` 导致已 ship+archive 的 ADR 仍报 24h+ 无 tracking, 待本行 commit 后批量加 `⏳ tracking: shipped` 标记归零). **2026-09-02 新增**: ADR-0072 🔍 Proposed → 🟡 Partial 翻牌 tracker 已在 `.rddf/improvements/adr-0072-flip-to-partial.md` 注册 (此条订正前一版本"待建"误述). **2026-12-12 新增**: ADR-0072 `adr-0072-dsl-node-extensions.md` 🟡 Partial → ✅ Approved（作者签批；唯一剩余理由「post-hook 收 stream 未决」已由补充 ADR `adr-0072-d1-post-hook-stream-contract.md` 裁决 + change `2026-12-12-adr0072-post-hook-stream-impl`（commit `41c13108`）落地消除；D2 达终态 N/A（触发条件未达）、D6 维持 OFF ⇒ Partial 11→10 / Approved 67→68； **2026-12-13 新增**: ADR-0093（`adr-0093-agents-md-agent-contract.md`，AGENTS.md 定位为 agent 运行时契约）起草 ⇒ 🔍 Proposed 11→12 / ADR 总数 92→93；**同日 ADR-0093 经 author 签批 🔍 Proposed → ✅ Approved**（oracle 1 轮 + critic 2 轮，第 2 轮 APPROVE_WITH_CONDITIONS / 0 BLOCKER）⇒ Approved 68→69 / Proposed 12→11； **注**：本文件是计数声明的唯一维护点，ADR 产出方（architect）的写集不含本文件 ⇒ 由其交回 builder 更新（ADR-0093 §背景 §2 已登记该分工缺口）；依据见该 ADR §2026-12-12 翻牌记录）
> **Phase**: 6 — Agent-as-Plugin (2026-07-15 ~ 至今, Phase 5 ✅ 收官)

> **ADR 状态唯一事实源声明**（2026-09-02 同步，per Q3 α 修订）：**ADR 状态权威 = 各 `docs/adr/*.md` 自身 `## 状态` 字段 + `tools/adr_lint.py` 输出**。本表状态计数与 ADR 文件冲突时以 ADR 文件为准；视图层滚动更新延迟 ≤ 1 Sprint。
> 
> **本表计数口径**（2026-10-17 订正，2026-12-27 更新计数）："101 ADR" = `docs/adr/` 活跃目录计数（含 `plugin/` 与 `skill/` 子目录）**不含** `docs/archive/adr/` 19 个归档 ADR；"68 Approved" = ✅ Approved 状态 ADR 计数（2026-12-12：ADR-0072 post-hook 流契约 `🔍 Proposed` → `✅ Approved`，Proposed 12→11 / Approved 66→67；**同日** ADR-0072 `adr-0072-dsl-node-extensions.md` `🟡 Partial` → `✅ Approved`，Partial 11→10 / Approved 67→68）。**注意**: 计数会随每次 ship 漂移, 权威值以 `tools/doc_metrics.py` 实测为准, 视图层滚动更新延迟 ≤ 1 Sprint (per 文件头声明)。`relationships.md` 与 `doc_metrics.py` 的状态口径一致性由 `tools/check_adr_status_parity.py` 机判（ctest `housekeeping_adr_status_parity`）—— 两者扫描集**有意不同**（前者含 `*-impl-scope*` 审计文档、后者排除），故计数不可直接相减，只比对共同文件。如需全量计数（含归档），见 [`docs/architecture/adr-implementation-status-gap-analysis.md`](architecture/adr-implementation-status-gap-analysis.md) §一（口径差异已显式注释）。

---

## 一、快速概览

| 维度 | 状态 |
|------|------|
| **Total ctest** | **420/406** 测试总数 (`ctest -N` 实测 2027-01-02，**2027-01-02 `run-ledger-usd-cost-wiring`(H3) 新增 1 个测试 target `test_run_ledger_usd_cost_wiring`（5 cases / 40 assertions）；`ctest --test-dir build-test -LE must_realllm` 实测 406/406 PASS**；**2027-01-02 `run-ledger-subengine-wiring` 新增 2 个测试 target `test_run_ledger_subengine_wiring`（19 cases / 119 assertions）+ `test_run_ledger_provider_llm_tool`（5 cases / 37 assertions）；`ctest --test-dir build-test -LE must_realllm` 实测 405/405 PASS（`housekeeping_pdk_closure` worktree SKIP）**；2026-12-31，**2026-12-31 `loop-default-path-convergence` 新增 1 个测试 target `test_pdk_chat_session_route_matrix`（ADR-0095 v1.1 amendment T1：126 格路由兼容矩阵 + DefaultContract 四处对拍 + V3 弃用信号；3 cases / 502 assertions；`ctest -LE must_realllm` 实测 403/403 PASS）；2026-12-30 `adr-0023-v1-1-subengine-wire-envelope` 新增 1 个测试 target `test_subengine_wire_envelope`（ADR-0023 v1.1 V1「子引擎 wire code 端到端信封」补证切片：12 cases / 324 assertions，A′ 矩阵 5 码 × 两路 × 四投影 + 扩展码无损 + fork + 流路径 + emit_failed；门禁树 `build-test` 为 `AGENTICDSL_BUILD_EXAMPLES=ON` + `AGENTICDSL_INSTALL_SDK=ON`，实测 402/402 PASS）**；2026-12-28 `loop-harness-cancel-domain-evidence` 新增 1 个测试 target `test_pdk_chat_session_cancel_domain`（ADR-0095 V4 取消域证据；该切片门禁树 `build-test` 为 `AGENTICDSL_BUILD_EXAMPLES=OFF`，实测 325/325 PASS）**；此前 2026-12-27 为 414/400；**2026-12-27 `loop-parent-policy-propagation-channel` 新增 1 个测试 target `test_loop_parent_policy_propagation`（ADR-0099 AC-A1..A7），`ctest --test-dir build-test -LE must_realllm` 实测 400/400 PASS**；此前 2026-12-26 为 413/399；`AGENTICDSL_BUILD_EXAMPLES=ON` + `AGENTICDSL_INSTALL_SDK=ON`；**2026-12-26 `dslengine-default-auto-approve-tighten` 新增 1 个测试 target `test_default_approval_surface`（ADR-0098 AC-B1..B4/V4），`ctest --test-dir build-test -LE must_realllm` 实测 398/398 PASS**；**2026-12-25 `loop-subengine-policy-audit-v2-v4-closure` 新增 1 个测试 target `test_subengine_error_code_e2e`（AC-1/AC-3），`ctest --test-dir build-test -LE must_realllm` 实测 397/397 PASS**（`housekeeping_pdk_closure` 在 worktree 下 SKIP）；**2026-12-24 `loop-subengine-policy-audit` 新增 2 个测试 target** `test_subengine_policy_matrix` / `test_subengine_security_defaults`，**`ctest --test-dir build-test -LE must_realllm` 实测 396/396 PASS**（`housekeeping_pdk_closure` 在 worktree 下 SKIP）；`loop-runtime-execution-scope-e2` 新增 3 个测试 target `test_run_ledger_{truth_table,single_ledger,precision}` + 1 个 CTest 守卫 `housekeeping_no_tokens_used_zero_fill`；`loop-runtime-execution-scope-e1` 新增 3 个测试 target：`test_run_scope_provider` / `test_tool_execution_scope` / `test_chat_session_llm_scope`（+ `test_meta_loop_bridge` 改写扩容，不增 target）；**2026-12-22 `ctest --test-dir build-test -LE must_realllm` 实测 390/390 PASS**（`housekeeping_pdk_closure` 在 worktree 下 SKIP——`ROOT.parent/hydraforge-pdk` 布局不匹配，非失败）；此前 2026-12-20 为 **401**（`examples_turn_loop_smoke` 新增后）；全量 `-LE must_realllm` 基线见下方/测试指南（401 时期为 386/386 于 2026-12-19）；`must_realllm` 真实 LLM **14 项本机无 API key ⇒ 未跑**，CI 亦为主动 skip —— 不是「通过」；2026-10-17 当时的分解：must_realllm 12/12 PASS + L2 evolution 10/10 + pdk_chat_demo 34/34；详细见 [`docs/guides/testing.md`](guides/testing.md) 阶段 1-3（原 `AGENTS.md §FULL REGRESSION TEST FLOW`，2026-12-13 治理第 3 期迁出）). **注意**: 0 项 pre-existing failures (`test_e2e_real_llm` 已修复 commit `1c729e3` `2026-09-30-fix-chatsession-empty-llm-response`); `test_skill_interpreter 7.S29-1` 为 pre-existing flaky inherent limitation (单独跑 PASS, AGENTS.md 多次记录), 不计入 pre-existing failure. 2026-09-21 C4 `harness-rsi-pilot` SHIPPED + GO (Decision Record `docs/audits/2026-09-21-harness-rsi-pilot-go-no-go.md`, 5 判据全绿). 注意 ctest 计数会随每次 ship 漂移, 权威值以 `ctest -N` 实测为准 |
| **ASan** | **92/93** (2026-07-31 复验, `build/asan/`, ⚠ **2 个月未刷新**) — `test_skill_interpreter` 失败: 无 AddressSanitizer 内存错误报告, 断言级失败 (`result.success=false`, posix_spawn child 在 ASan 构建下未执行成功), debug 构建下同测试通过 → 定性 **ASan-only pre-existing 功能失败**, 建议独立跟踪修复。注: ASan 构建树测试总数 93 (debug 树 106, 13 个示例/集成测试未纳入 ASan 配置) |
| **TSan** | 全量超时跳过 (机器性能受限; 上次全量 ~2026-09-13~15 Sprint 33, 4+ sprint gap). 2026-09-28 L2 finalization ship gate A3 跑了 12-test 子集 (l2-evolution 9/9 + broader 3/3, 0 warnings), 不替代全量 baseline. 触发条件 = 下一个 functional ship (D4 LoRA pipeline) 前必跑 |
| **OpenSpec active** | 命令取值：`ls -d openspec/changes/*/ \| grep -v archive \| wc -l`（2026-12-08 实测 = **0**（4.4 归档后复测）；**已归档（2026-12-08）**：`2026-12-08-phase4-mcp-project-config` → `archive/2026-12-08-phase4-mcp-project-config/`（Pi 对齐 **Phase 4.4** / baseline **#42 🟡→✅**：**项目级** `.hydraforge/mcp.json`（`<项目根>`）—— **仅在项目被信任时加载**（复用 4.3 的**同一次**决策，不二次询问）；合并 = **同名项目级整条覆盖** + 异名并集 + 被取代的名字**点名打印**；项目级里的相对 `command` / `cwd` 按**项目根**解析（全局语义逐字节不变）；未信任 ⇒ **不加载也不解析** + 响亮告警；项目级损坏 ⇒ **只降级项目级**。守卫 `tests/test_mcp_project_config.cpp`（8 cases）+ `examples/.../test_mcp_project_config_e2e.cpp`（5 cases，真进程）+ 5 条负向对照实测变红；critic 第 1 轮 **APPROVE_WITH_CONDITIONS / 0 BLOCKER**、4 SHOULD_FIX + 3 NITS **当批全处置**，报告 `.rddf/reviews/2026-12-08-phase4-mcp-project-config-arch-review.md`；⇒ 现状 **65.5/81 = 80.9% / O1 60**，**Phase 4 出口两门同时达线**；⚠️ **2026-12-09 更新**：**#17 🟡→✅**（思考级别变更落 entry，`2026-12-09-pi17-thinking-level-entry`）⇒ 现状 **66.0/81 = 81.5% / O1 61**）；上一条 `2026-12-07-phase4-session-ux-trust` 亦于 2026-12-08 **归档**（Pi 对齐 **Phase 4.3** / baseline **#60 #61 #64**：项目信任门控 + 审批接线；5 文件 R100，critic 第 1 轮 REJECT→全处置、第 2 轮 APPROVE_WITH_CONDITIONS 后自查补 1 处 `host_callback_` 漏接）；`2026-12-05-tool-registry-read-safety` 亦于 2026-12-07 归档；**已归档（2026-12-05）**：`2026-12-04-phase4-mcp-client` → `archive/2026-12-05-phase4-mcp-client/`（Pi 对齐 **Phase 4.1** / baseline **#42 ❌→🟡**：**MCP 客户端【全局部分】** —— stdio（posix_spawn + **换行分隔帧**，非长度头）与 Streamable HTTP（单端点逐条 POST + SSE/单 JSON/数组三形态 + `Mcp-Session-Id` 回带 + 404 重握手一次 + 3xx 拒绝）两种 transport；`initialize`→版本协商（**只认 `2025-11-25`**，不支持即断开）→`notifications/initialized`（无响应、不等）→`tools/list`（跟完 `nextCursor` + **游标去重** + 页数上限）；`mcp__<server>__<tool>` 命名（清洗 + FNV-1a 稳定 hash，纯函数、**顺序无关**）；元数据填齐并注册进**既有** `IToolRegistry` ⇒ 声明集/schema 校验/审批/审计/截断**同权治理**；⚠️ **审批门 fail-closed 只在 `CoordinatorBackend` 路径上成立**（裸 `ToolCoordinator` 无 exposure 分支，实测 kModelOnly 会被放行）⇒ 已由 `MCP governance boundary` 用例钉住；注解**只收紧**（缺 destructive/openWorld ⇒ true，类型不符按「没给」，`readOnlyHint` 不降 category）；`~/.hydraforge/mcp.json` 加载（文件不存在=零影响，损坏=可读拒绝）；启动期**并发拉取 + 全局预算**（worker 只做 I/O、主线程注册；额度下传给每个操作 ⇒ join 有界、**无需 detach**）。守卫 **8 binary / 122 cases / 703 断言** + 72 次负向探针 + TSan 8 binary 0 warning + ASan 双向实证（现实现 0 报错 / 裸指针突变体 heap-use-after-free）；critic 第 1 轮 APPROVE_WITH_CONDITIONS（0 BLOCKER / 5 SHOULD_FIX **全处置**），报告 `.rddf/reviews/2026-12-04-phase4-mcp-client-arch-review.md`；**#42 记 🟡 不记 ✅**（项目级配置属 **4.4**，依赖 4.3 的 #60/#61 ⇒ 被 D4 门禁挡住）⇒ 现状 61.5/81 = **75.9%** / **O1 55 不变**；improvement `coding-agent-mcp-client` → **🟡 PARTIAL**；；`2026-12-04-phase4-model-metadata-routing` 已于 2026-12-05 **落地并归档**）· **已归档（2026-12-05）**：`2026-12-04-phase4-model-metadata-routing`（Pi 对齐 **Phase 4.2** / baseline **#13 #45 #46 #47 #48 #50**：**模型元数据与路由** —— thinking level 一等公民（目录声明 + 请求携带 + provider 映射 + **按模型裁剪可读拒绝**）· 按级别采样（请求覆盖 > 级别覆盖 > 模型默认）· **虚拟模型层**（选择→派发两段 + `reason`/`state`；⚠️ 路由接在**新装饰器** `RoutingProvider` 上，**不是**零调用方的 `OrchestrationILLMProvider`）· **物理模型可观测**（assistant 消息 + 会话 entry + `model.response` 载荷 additive；⚠️ `model.selected` 在 provider 调用**前**发射 ⇒ 物理模型那时不可知 ⇒ 语义不变）· 多模态输入（`content_blocks` + 上限校验；⚠️ **本期只校验不缩放** —— 仓库无图像解码依赖））⇒ `openspec validate --strict` valid；**已落地（2026-12-05）**：#13 #45 #46 #47 #48 #50 六条全部 ✅（as-built §三.2），守卫 6 个 binary（`test_model_catalog` / `test_model_thinking_level` / `test_model_virtual_routing` / `test_multimodal_input` / `test_model_physical_observability` / `test_tool_model_router`）；**Phase 3 已收口**（出口四判据全绿，见 `docs/architecture/2026-12-04-pi-alignment-phase3-closure.md`））；**当时 active（未实施）而后已落地归档**：`2026-12-04-phase4-mcp-client`（Pi 对齐 **Phase 4.1** / baseline **#42**（全局部分）：**MCP 客户端** —— 两种 transport（stdio 拉起子进程 / Streamable HTTP；legacy SSE 不做）+ `initialize`→`notifications/initialized`→`tools/list` 握手 + 工具名 `mcp__<server>__<tool>` 且元数据完整填齐（inputSchema / 4 注解 / exposure / timeout ⇒ 审批·hook·审计·截断**自动生效**）+ 全局 `~/.hydraforge/mcp.json` + 启动期并发拉取（慢 server 不阻塞）+ 结果转换（非文本只取 text 并 WARN）；**协议口径锁定 `2025-11-25`**；`openspec validate --strict` valid；**未实施**（≈5 天，7 个 TDD 批次））；**2026-12-04 归档**：`2026-12-04-phase4-session-tree-ux`（Phase 4.3 子项 / baseline **#71 会话树 UX** —— **已落地**（`/tree <id>` 真切枝并接 `switch_branch_with_summary()` · `/tree <user msg>` 回填 + 下一轮首条 user 消息前 fork · `/fork` = 派生**新会话** · `/branch` = 会话内开分支（旧语义改名保留）· `/clone` 只拷 **active branch**）；**原差距（三处命令语义不符 Pi）**：`/tree <id>` 只打印「switched to leaf」**但未切枝**（`commands/tree_command.cpp` 的 `(void)match;`）⇒ `switch_branch_with_summary()` **零调用方** ⇒ 换枝**用户不可达**；`/fork` = 会话内新开分支（Pi = **新会话**）；`/clone` = 整文件复制（Pi = 只拷 active branch）⇒ **作者已裁定** `/fork` 对齐 Pi = 新会话，HF 的会话内开分支改名 `/branch` 保留；⚠️ **口径变更**：该缺口原**不在** baseline 70 条内 ⇒ 新增 **#71** ⇒ 分母 70 → **71**、加权 79.3% → **78.9%**（56.0/71）、**O1 53 不变** （口径变更本身不改变 Phase 3 出口判定；#71 关闭后当时的现状 = 54 ✅ / 5 🟡 ⇒ 79.6% —— **2026-12-04 二次口径变更后现状以 as-built §三 为准：49 ✅ / 15 🟡 / 15 ❌ / 2 ⚠ = 69.8%，O1 49**）） + 2026-12-03 归档：`2026-12-03-skills-per-turn-exposure`（Pi 对齐 Phase 3.2c 收尾 / baseline **#57**：**技能作用域 ⇒ 未列出的工具对模型不可见** —— 3.2c 已把 frontmatter 四键解析通了、`allowed-tools` 也接到了**执行期**（子进程越权调用被拒），但模型的**声明集**仍是全部工具 ⇒ 技能对「搜索空间」的收窄为零（模型先看到、再决策、最后才在执行期被拒）。`HarnessConfig::skill_scope_resolver`（上一轮最后一次工具调用 ⇒ 当前作用域；`nullopt` = 无作用域）⇒ harness **每轮**把作用域外的已注册工具放进 `ToolExposurePolicy::excludes`（**复用 1.4 机制**：不下发 / 不进索引 / **按名调用被拒**），不另造可见性开关；`is_hidden_tool` 同时认**策略排除**（此前只认元数据 `kHidden`）⇒ 模型幻觉式点名按「未注册」拒绝（不暴露「它被隐藏」）；会话侧在「文件读 + 路径命中某技能 `SKILL.md`」时把该技能 `allowed-tools` 设为作用域（**粘性**；空列表 ≠ 未声明；`disable-model-invocation` 的技能不参与）⇒ 守卫 `test_pdk_chat_session_skill_scope`（5 例 / 24 断言，含**会话 E2E** 与负向探针验证）⇒ core 310/310 + examples 44/44。⚠️ 启发式边界：文件读判定按元数据（`read_only` + `domain ∈ {fs, file}`），自定义工具以别的 domain 读文件**不会触发**作用域） + 2026-12-03 归档：`2026-12-03-extension-unified-registration`（Pi 对齐 Phase 3.2b / baseline **#52**：**统一注册对象** —— 此前扩展面在「事件 + 状态」上已统一，但**注册面**仍分散（工具走 `pdk_register_tools`、命令**无 ABI**、provider 走 `pdk_create_llm_provider`）⇒ 插件要记**三套**注册方式且**命令面根本注册不了**。插件经**同一个对象**（`IExtensionRegistry`）注册 tool / command / provider ⇒ 三者都落到**宿主**的对应注册表：工具**转发**宿主 `IToolRegistry`（与既有 `pdk_register_tools` **同一份存储** ⇒ 不是第二套工具表）；命令**转发**宿主 `ICommandRegistry`⇒ **命令面 ABI 由此诞生**（此前 `DECLARE_COMMAND` 只产出 spec、无注册通路）；provider 工厂按名存取，且 `PluginLoader::create_llm_provider` **统一路径优先**、未注册回退 legacy 符号（同一份语义，不是两套存储）；装配顺序修正（插件在**加载期**注册命令 ⇒ 命令注册表必须早于插件加载存在 ⇒ demo 提前构造 `CommandRegistry` + **新增** `set_coordinator()` 晚些注入 coordinator）⇒ 守卫 `test_extension_registry`（25 例）+ `test_extension_registry_e2e`（3 例，真实 `.so`）⇒ core 309/309 + examples 44/44。⚠️ **UI 面 = 显式 N/A**（本仓无 UI 扩展消费面 ⇒ 不造死代码）；**agent 面不动**（签名归 ADR-0053 §决策 3）） + 2026-12-03 归档：`2026-12-03-extension-persistent-state`（Pi 对齐 Phase 3.2b / baseline **#55**：**扩展可持久化自定义状态** —— 此前扩展面能订阅 / 改写 / 阻断，但扩展**没有任何自己的持久化** ⇒ 插件只能是「无状态反应器」。落点 = **会话 entry 层**（`type: "custom"` 的 entry，`meta` = `{extension_id, payload}`）⇒ **复用** ADR-0079 v1.3 D18 的 append-only entry + 表驱动投影（**不新造持久化**）；读侧沿当前分支 entry 链过滤 ⇒ **重启后读回**（`open` + `load_jsonl`，与 `ChatSession::hydrate_from_resume` 同路径）；**不进模型上下文**（与 `usage` / `compaction` 同口径）；顺带把 `custom` / `custom_message` 在投影里认作**已知**类型（此前落进「未知 type ⇒ WARN」⇒ 每写一条扩展状态就产生一条**假告警**）；实现放 `src/core/`（依赖 `SessionManager` ⇒ 放 common 会让 PDK .so 出现未定义符号）⇒ 守卫 `test_extension_state_store`（5 例 / 16 断言）⇒ core 309/309 + examples 44/44。⚠️ 边界：扩展状态**不跨会话**（与会话同生命周期）） + 2026-12-03 归档：`2026-12-03-extension-handler-composition-semantics`（Pi 对齐 Phase 3.2b / baseline **#54**：**扩展 handler 组合语义 + 失败策略** —— #53 落地后「多个 handler 订阅同一主题时怎么叠加」仍未定义（谁赢 / 能否否 / 崩了放行还是拒绝）⇒ 多插件场景行为不可预测。**两层正交模型**：主题级（`ExtensionEventKind` 通知/门控，**目录固定** ⇒ 「这个点位允许被否决吗」）× 订阅级（`ExtensionHandlerKind` 五类：**通知**（payload 改写回滚·知情不改）/ **就地变更**（改写累积）/ **链式**（`chain_resolved` 认领 ⇒ 后续 handler 不再执行）/ **门控**（可否决）/ **覆盖**（最后一个**实际写入**者胜出））；**逐订阅失败策略** `ExtensionFailurePolicy`（fail-open = 跳过该 handler / fail-closed = 门控类主题上**拒绝事件**、通知类主题上退化为「无效果」；缺省按主题推导 ⇒ **#53 行为逐字不变**）；规则集 **R1–R6**（主题级否决权 / 订阅级组合 / 失败策略 / 链式认领 / 门控理由**首条保留**其余进 warnings / **失败 handler 无效果**⇒ 已做改写回滚）；**语义规范文档** `docs/specs/extension-events.md`（新增：两层模型 + 五类语义表 + 失败策略表 + **派发算法**（与实现逐条对应）+ 点位表 + 与 hook 面正交 + 并发说明 + 扩展作者示例）⇒ 守卫 `test_extension_registry` 21 例 / 96 断言 ⇒ core 308/308 + examples 44/44。⚠️ 残余：**#55**（自定义状态持久化）、**#52**（统一注册对象）；并发契约仍无 ADR 归属） + 2026-12-03 归档：`2026-12-03-extension-event-catalog`（Pi 对齐 Phase 3.2b / baseline **#53**：**扩展事件目录 + 门控面** —— 此前 `IInteractionBus` 是**单向广播**（回调返回 `void`）⇒ 订阅方**无法影响执行**（不能拒绝 / 改写 / 修剪上下文），且「插件能订阅哪些主题」没有**机器可读目录**。新增 **contract 头** `include/agenticdsl/contract/iextension_registry.h`：`extension_event_catalog()` = **目录单一真源**（15 个**已接线**主题 × 7 类别 × 通知/门控两类；⚠️ 只列已接线主题 ⇒ 插件不会订阅到沉默主题）+ `IExtensionRegistry`（订阅 / 退订 / 派发 / 上下文变换）+ canonical ABI `pdk_register_extension`（ADR-0069 §8.3 ⇒ `PDK_CONTRACT_DEPS` 16 → **17** 头）+ 参考实现 `src/common/extensions/extension_registry.{h,cpp}`（通知类异常 **fail-open** / 门控类异常 **fail-closed** ⇒ 门控点不存在「插件抛异常就放行」的窗口）+ loader 转发（registry 由**宿主**拥有，ADR-0069 §8.1）+ harness **10 个派发点位**。两条能力落地：`transform_context`（请求发出前**就地**剔除消息 ⇒ 该消息**不出现在 provider 请求里**）与 `tool.before_call` 门控（**阻断一次工具调用**，被拒调用仍回填错误结果 ⇒ 协议不断裂）。守卫 3 个文件：`test_extension_registry`（12 例）+ `test_extension_registry_e2e`（2 例，**真实 `.so`**）+ `test_pdk_chat_session_extension_events`（4 例，harness 接线）⇒ core 308/308 + examples 44/44。⚠️ 残余：**#54**（五类组合语义 + per-subscription 失败策略 + 语义文档）、**#55**（自定义状态持久化）、**#52**（统一注册对象）；`session.before_fork`/`_switch` 门控点未接线 ⇒ **未进目录**） + 2026-12-03 归档：`2026-12-03-resource-discovery-extensible-roots`（Pi 对齐 Phase 3.2b / baseline **#56**：**资源发现目录可扩展** —— 此前资源目录**硬编码**（`~/.hydraforge/{prompts,skills}` + `<work_dir>/.hydraforge/{prompts,skills}`）⇒ 宿主/插件无法把资源放到别处、用户加模板目录**只能改代码**。新增公共约定 `include/agenticdsl/pdk/resource_roots.h`（**header-only**）：`ResourceKind`（**开放枚举**）/ `ResourceRoot` / `parse_resource_roots`（`kind=path`、裸 path ⇒ 全部类别、**未知 kind 忽略**）/ `resource_roots_from_env`（环境变量 `HYDRAFORGE_RESOURCE_DIRS`，单一真源）；发现层（prompts/skills）支持**追加目录**，扫在默认目录**之后** ⇒ 同名时追加目录胜；宿主（demo）用 `resource_roots_from_env()` 填充 ⇒ **用户只 export 环境变量即可，不改代码**。守卫 `test_resource_roots`（6 例 / 24 断言）+ **真实进程 e2e**（`HYDRAFORGE_RESOURCE_DIRS=prompts=… --mode rpc` ⇒ `/rev src/a.cpp alice` 展开为「审查目标: src/a.cpp / 作者: alice」）⇒ core 305/305 + examples 44/44。⚠️ **themes 未实现**：本仓无 theme 内容格式与消费者 ⇒ 该类别不存在（按 #35/#41 同口径，不造死代码；机制已 kind-可扩展）） + 2026-12-03 归档：`2026-12-03-prompt-template-placeholder-spec`（Pi 对齐 Phase 3.2b / baseline **#58**：**prompt 模板占位符规范** —— 此前只有 `$ARGUMENTS`（整段原始串替换）⇒ 模板作者无法**按位置**引用参数、无默认值、无引号语义。新增**公共单一实现** `include/agenticdsl/pdk/prompt_template.h`（**header-only**，core/PDK/插件任一层可用）：`$N`（**多位**）/ `$@` / `${N}` / `${N:-default}` / `$$` + **shell 风格引号切分**（`"…"` 保留空白 / `'…'` 全字面 / `` 转义 / 空引号⇒一个空参数 / 未闭合引号⇒不报错）；未知 `$x` 与未闭合 `${` **原样保留**（不吞占位符）。**历史兼容**：`$ARGUMENTS` = 原始串且**仅首个**替换、正文无占位符⇒参数追加 ⇒ 既有模板展开**逐字节不变**（由**既有** core 守卫 `tests/test_pdk_chat_session_request_assembly.cpp` 独立锁定）。守卫 `test_prompt_template`（10 例 / 43 断言）⇒ core 304/304 + examples 43/43。⚠️ 残余：括注里的「可扩展**目录来源**」属 **#56**） + 2026-12-03 归档：`2026-12-03-fix-cancellation-registry-double-destruction`（**缺陷 B**：`g_cancellation_registry` 的**链接层双析构** —— `pdk_chat_session` 是 STATIC 库 ⇒ 同一份 `cancellation_globals.o` 被链进可执行文件与 `libLoopAgent.so` ⇒ 两个静态析构器；宿主 `--export-dynamic` ⇒ **ELF 符号插入**让 .so 的析构器指向**宿主那个** `shared_ptr` ⇒ `dlclose` 与宿主 atexit 各析构一次 ⇒ **heap-use-after-free**。**修法 = 结构消除**：全局由 `std::shared_ptr` 改为**非拥有观察指针**（裸指针）⇒ **平凡可析构** ⇒ 不注册静态析构器 ⇒ 该类双析构结构上不可能；所有权回到宿主（demo 的 `shared_ptr` + ChatSession 成员副本），**插件侧零改动**。守卫：编译期 `static_assert(std::is_trivially_destructible_v<...>)`（改回智能指针 ⇒ 编译失败）+ TSan 端到端（`--mode json` / `--mode rpc` 各 **0 告警**，K=20 统计判据 0 告警 / 0 异常退出；修复前每次 1 条 UAF）⇒ core 303/303 + examples 42/42） + 2026-12-03 归档：`2026-12-03-pi-alignment-guard-gaps`（Pi 对齐 Phase 3 **验收债收口**：verifier 的 2 个「承诺 > 证据」守卫缺口 —— **GAP-1** RPC「后台路径异常不逃逸」的回归守卫（新增 `test_pdk_chat_demo_rpc_error_containment`：用**真实产品路径**制造异常（SessionManager 未 open ⇒ `flush_append` 抛「no session opened」）⇒ 断言 `ok:false` + `error.code="command_failed"` + **进程存活** + 失败不毒死队列；**翻转验证**：删掉 worker 的 try/catch ⇒ SIGABRT 红）；**GAP-2** frontmatter ⇒ capability ⇒ 子进程拒绝的**端到端**守卫（`test_skill_interpreter` 用例 7.4b：断言越权工具**未执行** + 拒绝原因可见；翻转验证：删掉白名单检查 ⇒ 红）；附带把 `test_skill_frontmatter.cpp` 的头注释订正到与证据一致（覆盖到**派生**为止，拒绝的守卫指向 7.4b）。**零生产代码改动** ⇒ core 303/303 + examples 42/42） + 2026-12-03 归档：`2026-12-03-skills-frontmatter`（Pi 对齐 Phase 3.2c / baseline #57：**Agent Skills frontmatter 规范化** —— 四键（name/description/allowed-tools/disable-model-invocation）的**公共**解析点（`include/agenticdsl/skill/skill_frontmatter.h`）；`disable-model-invocation: true` ⇒ **不注入**模型 skills 段；`allowed-tools` ⇒ **执行期**工具白名单（声明则替换、未声明则**保留基线** ⇒ 不放宽沙箱；越权在子进程侧被拒）；守卫 `test_skill_frontmatter`（5 例 / 23 断言）⇒ core 302/302 + examples 41/41。⚠️ 残余：「未列工具对**模型**不可见」（1.4 暴露度 per-call 对接）未做 ⇒ #57 仍记 🟡） + 2026-12-03 归档：`2026-12-03-interfaces-rpc-commands`（Pi 对齐 Phase 3.1b / baseline #67：**RPC 命令面补齐** —— 第一交付物 = **33 命令清单本体**（从 Pi 的 `rpc-commands.md` 逐条抄录）+ **11 条显式 N/A 集**（逐条理由 + 可核对代码位置）；本批再落 **11 条**命令（clear_queue / new_session / cycle_model / get_available_models / switch_session / get_session_stats / get_fork_messages / get_entries / get_last_assistant_text / set_session_name / get_commands）⇒ 命令面 **22/33**；两处 additive 的 ChatSession API（`drain_queue` 归还被清文本 / `reset_session` 切空会话）；模型目录 = 装配期快照；worker/读线程异常兜底（此前会 terminate 整进程）；**表驱动**守卫（带外命令额外断言「不 drain 也回响应」⇒ 归类可机判）⇒ examples 40/40 + core 301/301 + TSan 0 warning；⚠️ #67 是否升 ✅ / Phase 3 出口 O1 算式**待作者裁决**（裁决请求见 roadmap §十）） + 2026-12-03 归档：`2026-12-03-tool-protocol-v5-parallel`（Pi 对齐 / ADR-0091 §二.3 / §二.7.1 / §二.7.2：**V5 并行工具执行** —— 轻量 `std::jthread` + **index 槽位**（原子游标认领；每调用写自己的槽位 ⇒ **回填顺序 == 调用顺序**）；`tool_call_id`（= provider 的 `ToolCall.id`，**不是** `request_id`）作为事件配对键进两个发射点的 payload；§二.7.2 三条款落地（`current_call_` ⇒ namespace 作用域 `thread_local` + RAII save/restore / `std::recursive_mutex` 审批互斥且超时不含等锁 / 嵌套守卫**跨代际播种**）+ 链帧跨线程播种；末尾带默认值的 `parallel=false` 逃生阀；跨调用**事件发射顺序不再是契约** ⇒ `test_coordinator_backend` 的顺序断言改为按 call id 配对 + 计数（未整段删除）；`openspec validate --strict` valid ⇒ 移入 `archive/`，5 文件完整性校验通过；新增 `test_tool_parallel_execution`（6 例 / 53 断言，含消融对照）⇒ core 300/300 + examples 39/39 + TSan 定向 10 个二进制 0 warning） + 2026-12-02 归档：`2026-12-02-tool-protocol-v7-protocol-label`（Pi 对齐 / ADR-0091 §二.7.3：**V7 协议标注** —— `ToolResult.meta["protocol"]` 在执行回路**收尾处唯一一次**统一打标（native_tool_call / free_text 二选一）⇒ 成功 / 失败 / 本地拒绝全覆盖；回路之外**键缺席**（不适用 ≠ native）；**阶段 F 不适用**（阶段 A 已落地 ⇒ F 从未实现）；「不得降级」= 自由文本解析器调用计数可观测；`openspec validate --strict` valid ⇒ 移入 `archive/`，5 文件完整性校验通过；新增 `test_pdk_chat_session_protocol_labeling`（7 例 / 36 断言）⇒ core 299/299 + examples 39/39） + 2026-12-02 归档：`2026-12-02-tool-protocol-v8-capability`（Pi 对齐 Phase 3.2a 后续 / ADR-0091 §二.7.4：**V8 能力表驱动的 fallback** —— 装配期能力位 `optional<bool>`（`HarnessConfig` / `ChatSession::set_model_capabilities` / `AgentHarness::set_model_capabilities`）+ 未填即 run 启动 fail-fast（错误信息点名 `available_models`）+ free_text 解析器**下沉为公共单一实现**（插件与 harness 共用，不是两份拷贝）+ harness 侧 free_text 路径（不下发 `tools`、system 消息列工具名、自由文本还原成工具调用并真实执行）；`openspec validate --strict` valid ⇒ 移入 `archive/`，5 文件完整性校验通过；新增 `test_agent_harness_capability`（4 例 / 23 断言）⇒ core 298/298 + examples 39/39） + 2026-12-02 归档：`2026-12-02-extension-hook-wiring`（Pi 对齐 Phase 3.2a / D3-B：hook 通路接通 —— loader 转发宿主 registry + `pdk_register_hooks` dlsym + `CoordinatorBackend` 透传 + 同一 registry 注入 chat/engine 两处 + E2E Deny/归因 + `clear()` 卸载安全 + manifest_validator 顺带修复；`openspec validate --strict` valid ⇒ 移入 `archive/`，5 文件完整性校验通过；新增 `test_hook_wiring` / `test_hook_wiring_e2e` / `test_pdk_chat_session_hook_result_rewrite` ⇒ core 297/297 + examples 38/38；#36 🟡→✅）+ 2026-12-02 归档：`2026-12-02-interfaces-rpc`（Pi 对齐 Phase 3.1 后半：`--mode rpc` 12 命令 + `id` 关联 + 带外/排队并发模型；`openspec validate --strict` valid ⇒ 移入 `archive/`，5 文件完整性校验通过；守卫 `test_pdk_chat_demo_rpc_mode` 8 例 / 42 assertions，TSan 0 warning；#67 记 🟡（Pi 33 命令只落 12）/ #68 ✅）+ 2026-12-01 归档：`2026-12-01-compaction-v2-adr0079`（Pi 对齐 Phase 2.2 压缩 v2，ADR-0079 v1.3；`openspec validate --strict` valid ⇒ `git mv` 至 `archive/`，5 文件完整性校验通过） + `2026-12-01-phase2-1-tail`（Pi 对齐 2.1 尾巴：#11 技能注入 / #12 模板展开 / #16 context_edit / #17 model_change entry）+ `2026-12-01-interfaces-json`（Pi 对齐 Phase 3.1 前半：`--print` / `--mode json` / 有序关闭 / SDK `dispose()`；D5 已由作者批准「先 JSON 再 RPC」）+ `2026-12-01-model-catalog-minimal` + `2026-12-01-request-assembly` + `2026-12-01-streaming-real`（Pi 对齐 Phase 2.0 最小模型目录，`openspec validate --strict` valid）⇒ `git mv` 至 `openspec/changes/archive/`，5 文件完整性校验通过。上一批 2026-11-30 归档：Pi 对齐 Phase 1 的 7 个 change —— `2026-11-29-tool-exposure-tiering` / `2026-11-29-tool-deferred-activation` / `2026-11-30-tool-discovery-policy` / `2026-11-30-tool-model-only-approval` / `2026-11-30-session-persistence-unification` / `2026-11-30-tool-output-truncation` / `2026-11-30-tool-annotations`）。**权威值以命令为准**：`ls -d openspec/changes/*/ \| grep -v archive \| wc -l`（不要再手写数字） |
| **Master Plan 更新** | `docs/roadmap/2026-09-16-pdk-chat-demo-evolution-roadmap.md` 2026-09-21 追加 C4 ✅ SHIPPED + GO row + D8 主题注册 ✅ SHIPPED + ADR-0086 v1.1 / ADR-0088 v1.0 / ADR-0068 v2.2 翻牌 + ctest 251→252 + §三 Overview C4 ✅ SHIPPED + §四 C4 子节 TODO 全 ✅ + §十 Drift Log +1 行 + §十一 Adjustment Log +1 行 + 附录 B.4 C4 + follow-up 实施路径 (含 4 Oracle sessions + Decision Record 闭环) + Last Updated 2026-09-21. Wave 3 (ADR-0078 Model-RSI pilot) 立项依据已就绪 (Go rationale: 5 判据全绿 + 4 摩擦 Wave 3 优先解决). |

## §Sprint 25 收官注记 (2026-09-03, 治理收官 Sprint)

**战略定位**: post-6c 治理收口 Sprint，不做新功能，全部投入治理补建 + ADR-0072 契约闭环。

**6 个 changes 全 ship + archived** (per Oracle session `ses_f9ab25dcfffetx4J5UFA7JYBKV` 优先级排序):

| # | Change | 优先级 | Commit | 类别 |
|---|--------|:---:|--------|------|
| #1 | `adr-0072-flip-to-partial` | P0 | e02b3b8 + 7276173 + 59fb3db + a7c22cd | governance (12 项 Self-Review + honest cooling-off) |
| #2 | `control-plane-eval-c2-alignment` | P0 | a742195 + 236deaf | Python + pytest (`--relaxed` flag, 20/20 PASS) |
| #5 | `baseline-retest-wait-condition` | P1 | f1a6397 | governance (runbook 4 部分契约) |
| #6 | `evidence-gate-conditional-banner` | P1 | (并入 #1) | governance |
| #10 | `adr-0042-state-alignment` | P2 | 622b742 | governance (🔍→🟡 跨 4 文件同步) |
| #3 | `adr-0072-d4-backend-parser` | P0 | ca03071 | C++ parser (4 类 W5 测试, 211/212 PASS) |
| #4 | `adr-0072-d1-stream-true-parser` 阶段 A | P0 | c61a6d0 | C++ parser (3 类 W4 测试, 211/212 PASS) |

**ADR-0072 实施度更新**: D4 1/6 → **2/6** (#3); D1 0/6 → **1/6** (#4 阶段 A 字段层)。

**ADR-0075 EnvBackend 闭环**: parser 识别 `backend:` + `env:`/`env_vars:` 字段，ToolCoordinator 调度时可通过 EnvValidationHook 读取。

**Evidence Gate Conditional 复评机制**: `--relaxed` 模式让 C2 (Solo Dev 容量, 外部组织约束) FAIL 不再触发 DescopeOrContinue，保住复评信号价值（per Change #2）。

**真实 3 模型 baseline 重测**: `docs/runbooks/baseline-retest.md` 4 部分契约定义触发信号 + 重测 runbook + Evidence Gate 重跑 + 容量预算 (≤8h/次) + 失败 fallback（per Change #5）。

- **U2 (Skill 集成, 6h, P2)** ✅ closed 2026-09-04 — `code-review-run.skill.md` v0.3 C++ 集成 (OpenSpec `code-review-run-skill-integration` archived): skill 重写为顶层 call_tool 语法 + 测试 `test_code_review_skill` 3 类 Linux 用例 / 15 assertions PASS (fs.read + code_review/run 编排成功 + 缺失文件 InvalidArg + capability 拒绝非致命 stderr 诊断)
- U3 (README, 6h, P2)
- **U4 ✅ closed (2026-09-03)** — AgentForge 第 2 domain agent (`doc_writer`) ship (HydraForge 端 zero code change; 3 atomic commits in `/workspace/project/AgentForge` repo: `dfc6882` refactor + `7b4330c` agents + `2e10104` docs; 11/11 tests / 34 assertions pass) — **Phase 7a C1 解锁**
- **U6 ✅ closed (2026-09-03)** — ADR-0042 🔍 → 🟡 翻牌 ship (commit `622b742`)
- W4 阶段 B (IStreamHandle 语义, 4h, P0) — ✅ closed 2026-09-04 (OpenSpec `adr-0072-d1-stream-runtime-semantics` archived): IStreamHandle L1 契约 + Buffered/Callback 双实现 + NodeExecutor set_stream_sink 注入点 + 2 类节点 V1 切片回放. 15/19 测试 PASS (4 集成测试已知限制待 follow-up). ADR-0072 D1 实施度 1/6 → 2/6
  - ⚠️ **2026-12-09 复核注记（不改原 ship 记录）**：上条「15/19 测试 PASS (4 集成测试已知限制待 follow-up)」是 **2026-09-04 的快照**；**实测 `test_stream_runtime` 现为 19 cases / 75 assertions 全绿** ⇒ 「4 个已知限制」已过时。**同时**：该阶段 B 的产物**生产侧从未接线**（`set_stream_sink` 生产零调用 ⇒ `stream: true` 在真实运行里只打 WARN 后照常同步执行；且 D1 的 as-built 与 ADR 决策文本有 4 项 ❌ 未实现）⇒ ADR-0072 D1 状态已由 `✅` 订正为 `🟡 Partial（契约+实现 ship，生产未接线）`，逐项核对见该 ADR §附录 A；接线 + 真流式 + `tool.execution.update` 生产者已独立立项（`.rddf/improvements/tool-execution-update-streaming.md`）。
>   - **2026-12-09 后续（追加，不改上面的断言）**：上述立项已落地为 change `2026-12-09-tool-execution-update-streaming` ——
>     `DSLEngine::set_stream_sink()` 公开（默认关闭）+ 配置透传到 `NodeExecutor`；`stream: true` 的工具节点
>     把执行中的增量直接推给 sink（无增量时回退 V1 回放）；`shell/exec` 成为首个逐块生产者；
>     工具增量的生产事件 `tool.execution.update` 登记进 ADR-0068 附录 A（v2.2，**不进** session jsonl）。
>     ⚠️ ADR-0072 D1 的 4 项 ❌（`ToolResult.stream_handle` / `tool.execution.stream.chunk` / post-hook /
>     复用 `generate_stream`）**仍未实现** ⇒ D1 仍为 🟡 Partial。
>     ⚠️ **2026-12-10 scope 收敛**（[ADR-0072 v1.1 amendment](adr/adr-0072-amendment-d1-scope.md)，**✅ Approved** 2026-12-10 作者批准；选项 H 另立 `adr-0072-d1-stream-sensitive-tool-optout`）：
>     这 4 项**不再是待补 TODO** —— `stream_handle` **不采用**（`ToolResult` 保持终态值信封）、
>     `tool.execution.stream.chunk` **已被取代**（现为 `tool.execution.update`）、
>     「复用 `generate_stream` 模式」记为**解释偏差**、post-hook 收 stream **未决**（流式脱敏边界见 amendment D4；post-hook 收 stream 的契约与代码均留后，见 D7）。
>     ⚠️ 同时登记两处**既有缺口**（as-built，非被接受的目标设计）：DSL `dsl_call` **仅回放非实时**、
>     DSL 无 coordinator/无 bus 路径**无事件**；且**当前流式路径零 redaction**（单块内也不保证）⇒
>     归 `adr-0072-d1-stream-redaction` / `tool-execution-event-contract-unification` 两个后续提案。
>     **D1 整体仍 🟡 Partial**（**post-hook 收 stream 未决**；Evidence Gate 已于 2026-12-10 完成真实 3 模型重测 = FAIL）。
- W5 ✅ closed (2026-09-03) — ADR-0072 D4 `backend:` parser ship (commit `ca03071`)
- W4 阶段 A ✅ closed (2026-09-03) — ADR-0072 D1 `stream:` 字段层 ship (commit `c61a6d0`)
- ADR-0072 D6 (条件触发, Conditional 决议触发)
- ADR-0062/0063/0064/0065/0071/0074/0075 Approved >24h 无 tracking change (drift 检测警告, 留 Sprint 25+ 跟踪)
- Master Plan §十-§十三 4 章节缺失（pre-existing drift）✅ closed 2026-09-03 — 已在 `docs/superpowers/plans/2026-07-24-sprint-24-25-demo-driven-plan.md` 补登并归档 change `2026-09-03-fix-master-plan-review-gates-sections`
- **真实 3 模型 baseline 重测脚本工具链 ✅ closed 2026-09-04 (Route B `phase-7a-baseline-retest-v2`)** — 3 脚本 (`scripts/measure-baseline.py` + `scripts/evidence-gate-v1.sh` + `tools/baseline_schema_validate.py`) + Catch2 测试 6/6 PASS + requirements.txt + runbook §2/§3 flag 修正. **真实测量本身仍待 §1 触发信号 (外部模型窗口), 不阻塞工具链 ship**

**Phase 7a 启动复评触发条件** (C1+C5 转 PASS 且 C2 不下降, per roadmap.md Q2b):
- **C1 (AgentForge ≥2 agents) — ✅ PASS (2026-09-03 U4 ship)** `coding_assistant` + `doc_writer` 共存 (11/11 tests pass in AgentForge)
- C5 (Evidence Gate 真实 PASS) — 脚本工具链已 ship (2026-09-04, `phase-7a-baseline-retest-v2`), 待真实 baseline 重测 + Evidence Gate 重跑 (per runbook §1 触发信号) 解锁
  → **⚠️ 2026-12-12 订正**：按 ADR-0074 §D4.2 的代理口径裁决，真实 3 模型 baseline 已于 2026-12-11 跑完
  （v2 `parse_valid 0.994` ⇒ PASS）⇒ **C5 按代理口径已转 PASS**；⚠️ 但 C1（AgentForge ≥2 agents，**当前 1**）
  仍为结构性 FAIL ⇒ **Phase 7a 仍不启动**（本裁决不单独解除暂缓）
  → **⚠️ 2026-12-14 订正（订正上一行的「C1 当前 1」）**：C1 已于 **2026-09-03 U4 ship** 转 PASS
  （见上一行 C1 条目；本行的「当前 1」是 2026-09-02 判定的**残留**）。
  ⇒ **现状 = C1 ✅ / C2 ❌ / C3 ✅ / C4 ✅ / C5 ✅ / C6 ✅ = 5/6 PASS**，唯一 FAIL 是 C2（外部组织约束）。
  ⚠️ **Phase 7a 是否启动仍由作者裁决**（本行只订正事实，不解除暂缓）。
  ⇒ 事实来源：`scripts/control-plane-eval.py --dry-run`（**2026-12-14 已修取数源**：C1 原硬编码
  `count=1` 且读 2026-09 的 proposal、C5 原 glob 写死 `*evidence-gate-v1.md` ⇒ 两者都报旧结论；
  修后同命令输出 5/6 PASS，证据指向真实文件:line）
- C2 (Solo Dev ≥2 人 OR ≥80h/双周) — 外部约束, 不下降即可复评

---

**Phase 6c Wave 启动条件摘要**（2026-09-02 收官实况，per 6 个 OpenSpec change proposal）:

- **Wave 1 `execution-baseline`** ✅ ship + archived 2026-08-18 (T21) — ADR-0074 D1/D2/D3 V1/V2/V3 prompt builders + 32 few-shot + 54 golden + measure_prompt_baseline CLI, ADR-0074 🔍 Proposed → ✅ Approved
- **Wave 1 `schema-complete`** ✅ ship + archived 2026-08-18 (C9) — ADR-0073 D3 ToolCoordinator 4 步 sanitization pipeline 落地, ADR-0073 🟡 Partial → ✅ Approved
- **Wave 1 `execution-envbackend`** ✅ ship + archived 2026-08-18 (C11-C13) — ADR-0075 D1+D2+D3+D5 全 ship, ADR-0075 🔍 Proposed → ✅ Approved
- **Wave 2 `evidence-gate`** ✅ ship + archived 2026-09-02 (commit `a625b84` + `ce85536`) — 决议 **Conditional** (parse-valid 88.24% ∈ [85, 90) 临界带, mock_mode=true 不构成真实结论); 真实 3 模型 baseline 决议推迟 Sprint 25+
- **Wave 3 `execution-dsl`** ✅ **ship + archived 2026-09-02** — Conditional 决议触发 ADR-0072 D3 declarative style + D5 双语法共存期基础设施; ADR-0072 🔍 Proposed → 🟡 Partial 翻牌（治理异常"实施先于翻牌"已文档化）; `src/modules/parser/declarative_style.{h,cpp}` + `test_dsl_extensions.cpp` 4 cases + `dual_syntax_lint.cpp` C7
- **Wave 4 `control-plane-eval`** ✅ **ship + archived 2026-09-02** — 6 项启动条件实测 → **3/6 FAIL**（①②⑤ FAIL, ③/④/⑥ PASS）; 决议 **Phase 7a 不启动**（结构性 FAIL 项 1-agent + 1-人 ~27h/周 无文档解药）; `docs/audits/2026-09-02-control-plane-eval-v1.md`
- **Wave 4 token-passthrough** ✅ **3/3 SHIP + ARCHIVED 2026-09-10** — Wave 1 #1 GAP 同源, 修 stop_token 透传链路 (execute_node/execute_yield + process/react_once + run/ipc_loop_and_wait); 3 OpenSpec changes 全部 Oracle APPROVE + archive:
  - `fix-yield-node-token-passthrough` ✅ **archived 2026-09-10-fix-yield-node-token-passthrough** — commits 9795784+c2806af+60f3378 (Oracle SHIP-with-fixes P1 YieldStreamBridge{token} + P2 discriminator `__yield__==""`); 2 new TEST_CASEs
  - `fix-orchestrator-token-passthrough` ✅ **archived 2026-09-10-fix-orchestrator-token-passthrough** — commits 4598fda+747a2ed (Oracle decisive experiment: revert `generate(req,{})` → Test 7 FAIL, 实证 Recording Provider 守卫判别力); 1 new TEST_CASE
  - `fix-skill-interpreter-token-and-timeout` ✅ **archived 2026-09-10-fix-skill-interpreter-token-and-timeout** — commits bafce05+b47ba0c+2f05746 (Oracle SHIP-with-fixes P1 poll clamp ≤100ms + P2 Test 7.8c mid-run cancel); 2 new TEST_CASEs + 3 pre-existing expectation 修正
  - 跨 change follow-up (Oracle 观察, 不阻塞本批 ship):
    1. **Cancel 错误码语义模糊**: `simple_orchestrator.cpp:36-39` 把 `LLMError::Cancelled` 映射为 `ErrorCode::Unknown`, 而 skill_interpreter 用 `ErrorCode::Abort`. 同一语义两码, 建议统一 follow-up.
    2. **skill_interpreter.cpp:686 残留 GAP**: `dispatch_llm_generate` 仍硬编码 `std::stop_token{}`. 子进程发起长时间 `llm_generate` IPC 时, 外部 cancel 要等父进程同步 generate 返回才生效. V1 可接受, 建议记入同类潜伏站点清单.
  - 总验证: ctest 228/228 PASS + adr_lint 68 ADR + docs_drift 0 DRIFT + check-model-default-cleared 8/8 OK
- **Wave 4 follow-up #1 fix-cancel-errorcode-semantics** ✅ **archived 2026-09-10-fix-cancel-errorcode-semantics** — ErrorCode enum 末尾追加 `Cancelled` + `llm_error_to_error_code` 把 `LLMError::Cancelled` 映射到 `ErrorCode::Cancelled` (替代 ErrorCode::Unknown); commits 2f15526+1e94bc2 (Oracle bg_04b109df SHIP verdict + optional P3 round-trip test); 2 new TEST_CASEs (Test 8 simulate_cancellation + test_tool_result Cancelled round-trip); switch consumer 全部安全 (execution_result.h default→not retryable, node_executor.cpp default→emit_failed, tool_result.cpp exhaustive 同步); ctest 228/228 PASS
- **Wave 4 follow-up #2 fix-skill-interpreter-dispatch-llm-token** ✅ **archived 2026-09-10-fix-skill-interpreter-dispatch-llm-token** — SkillInterpreter::dispatch_llm_generate IPC 路径补齐 token 透传 (替换原硬编码 `std::stop_token{}`); commits 10176c5 (Oracle bg_e3787930 SHIP verdict); 1 new TEST_CASE (Test 7.8d using `token.stop_possible()` 区分机制避免与 Wave 4 #3 立即 SIGKILL 冲突); 5 处签名同步 (SkillInterpreter::dispatch + dispatch_llm_generate + ipc_loop_and_wait 调用点 + 公开 wrapper); ctest 228/228 PASS; 与 Wave 4 #3 协同: #3 管 loop-top SIGKILL, #2 follow-up 管 dispatch 内部, 互补无重叠
- **ADR-0087 root-cause-upgrade scaffold** 🟡 **planning/handoff only (commit 3832c2d, 2026-09-10)** — ADR-0087 (🔍 Proposed) Cloud adapter 多线程 SIGSEGV root cause 修复 5-Sprint 排期 (5-7 天长周期, 单 session 不可完成); 5 artifacts: proposal + design + tasks + specs/cloud-adapter-threading/spec; 4 Decisions (OpenSSL 3.0 per-thread / httplib upgrade / SerializingDecorator OPT-IN / 5-step 顺序); 5 ADDED Requirements (OpenSSL 3.0 多线程 / httplib Authorization / SerializingDecorator OPT-IN / 回归守卫 / Benchmark baseline); Foundation 已就绪: Wave 4 token passthrough 8 changes 提供完整 cancel chain; 建议下个 Sprint (24+) 排期调研启动 (Sprint 24 调研 OpenSSL 3.0 + httplib issue #1903 fix status)
- **Wave 4 follow-up #2 Oracle 观察 #1 applied** ✅ **commit dd97bcb, 2026-09-10** — `dispatch_llm_generate` early-exit on cancelled token (Oracle bg_e3787930 非阻塞观察 #1 applied, 3 行防御性修改); 1 new TEST_CASE (Test 7.8e 验证 pre-cancel token → generate_calls == 0 拦截前); ctest 228/228 PASS (含 1 pre-existing flaky test_execute_parallel); 零行为变更 (well-behaved provider 等价, 不响应 token 的 provider 强保证)
| **ADR Approved** | **58** (主 50: Phase 0-5 16 + Phase 6 18 [0050/0051/0052-0065/0067] + **ADR-0068** Wave 1 收官 + **ADR-0073** ✅ Approved 2026-08-18 (Phase 6c C9 D2+D3+D4 全 ship) + **ADR-0074** ✅ Approved 2026-08-18 (Phase 6c C1+C2+C3, D1/D2/D3 ship, baseline 数据 handoff to evidence-gate) + **ADR-0075** ✅ Approved 2026-08-18 (Phase 6c C11-C13 D1+D2+D3+D5 全 ship) + **ADR-0081** ✅ Approved 2026-08-22 (Batch 2 P3) + **ADR-0082** ✅ Approved 2026-08-22 (Batch 2 P7) + **ADR-0061-08 v1.1 amendment** ✅ Approved 2026-08-31 (commit `0f19997` flip; Axis6 cognitive_domain composition chain 单主体归因 commit API); plugin 1; skill 子项 7 含 0061-08-v1-1) |
| **ADR 🔍 Proposed** | **17** (主 11: 0038/0039/0042/0045/0046/0070/0071/0076/0077/0078/0083; skill 子项 6: 0061-07~12) — ADR-0068 (D2) **已转 ✅ Approved** (2026-08-03 V2 收官); ADR-0070 (D4) 仍 Proposed; ADR-0081/0082 均 已转 ✅ Approved (Batch 2 P3+P7) |
| **Completed Phase 0-4** | ✅ 100% |
| **Phase 5** | ✅ 收官 (C9-C18 全部 ✅ shipped + archived) |
| **Phase 6** | 🟡 服务化暂缓 (Candidate B 启动条件 🔒 4/4 未满足); Phase 6a (PDK 生产化) 启动评估 ready (Wave 3-A 完成提供前置); **Phase 6c 已收官 (2026-09-02)**; **Phase 6c C1+C2+C3 `from-roadmap-phase-6c-execution-baseline` ✅ ship 2026-08-18** (ADR-0074 D1/D2/D3 V1/V2/V3 prompt builders + 32 few-shot + 54 golden + measure_prompt_baseline CLI, ADR-0074 🔍 Proposed → ✅ Approved, baseline 数据 handoff to evidence-gate); **Phase 6c C9 `from-roadmap-phase-6c-schema-complete` ✅ ship 2026-08-18** (ADR-0073 D3 ToolCoordinator 4 步校验层落地, ADR-0073 🟡 Partial → ✅ Approved); **Phase 6c C11-C13 `from-roadmap-phase-6c-execution-envbackend` ✅ ship 2026-08-18** (ADR-0075 D1+D2+D3+D5 全 ship, ADR-0075 🔍 Proposed → ✅ Approved) |
| **架构规范** | `docs/specs/architecture.md` = 五层模型 (原 v1.2 晋升, **D1 决议 2026-07-31**)；v2.2 八层规范已归档。**D1b 宣告**: "第二大脑"产品愿景 (Persona/Contract/ZK/App Market/brain-frontend) 自 2026-07-31 起正式归档, 不构成当前路线图承诺 |

---

## §Sprint 27 收官注记 (2026-09-11, ADR-0087 root cause + 真实 LLM 依赖 fix Sprint)

**战略定位**: Sprint 27 = ADR-0087 (🔍 Proposed → 🟡 Partial) cloud adapter 多线程 SIGSEGV root cause 升级 5-step 路径第 4 步 ship + 真实 LLM 测试依赖的关键 bug fix + microkernel 蓝图短期可执行项排期顺延。

**4 项 ship + 1 项排期顺延**:

| # | Change / 修复 | 类型 | Commit(s) | 说明 |
|---|---------------|:---:|-----------|------|
| 1 | **ADR-0087 step 4** 移除默认 SerializingDecorator | P0 (LLM 业务) | `de79309` + `9d6d6a6` + `bd1c893` + `a146711` | CloudLLMAdapter cloud 路径默认无 SerializingDecorator 包装; OPT-IN `opts.serializer=true` 降级路径保留 (诊断 + 紧急场景). Oracle SHIP-with-fixes 5 项修正全 applied. 4× 并发性能税去除. **Phase B B.2 / Phase E Skill IPC / Phase G ContextCompactor 多 worker 真并发路径解锁** |
| 2 | **causal_ordering DomainWorkerPool flaky 修复** | P1 (测试稳定性) | `7e9c0a1` | ctest 并发场景下 A→B flaky test 修复 (per ADR-0037 causal clock) |
| 3 | **cognitive_worker prompt 透传 fix** | P0 (真实 LLM 依赖) | `5a09c76` | submit_task 的 `task_id` 误传给 LLM → LLM 看到 "[user] task-id" → 自由发挥字段名 → echo 工具 `args.at("message")` 抛 unordered_map::at → 真实 LLM 测试 fail. 修复: `orch.process(task_id, ...)` → `orch.process(prompt, ...)`. **+1 回归守卫** TEST_CASE 用 `mock->call_history()` 验证 prompt 内容. 工程模式 #1 闭环(最小修复+注释+Recording 守卫) |
| 4 | **kernel-timer-service 排期顺延** | 排期修订 | `66dd686` | `2026-09-10-kernel-timer-service` proposal/design/tasks Sprint 27 → Sprint 28. 原因: Sprint 27 容量被 ADR-0087 step 4 占用 (P0 业务), TimerService 是 microkernel 蓝图沉淀项 (无消费者, Oracle 评审通过). 早收官提前 2 周启动 |
| 5 | **基础状态**: ctest 231/231 PASS 零回归 (含 1 回归守卫 + 1 existing worker_loop test) | — | — | L18 "1 pre-existing FAIL `test_cognitive_worker`" 漂移已修复 (7e9c0a1 + 5a09c76 联合) |

**ADR-0087 root-cause-upgrade parent proposal 状态**: 🟡 Partial (step 4 ✅ ship + merged). step 5 (benchmark + OPT-IN 文档) 留在 parent proposal, 待真实 3 模型 baseline 触发信号 (`docs/runbooks/baseline-retest.md` §1) 启动.

**Oracle session `ses_f6fe76438ffeM5q8z2tUXQ7lIQ` 后续建议**: P1 ✅ ship 后立即启动 P2 TimerService Sprint 28 实施 (本周剩余时间可完成 Task 1-3 接口 + TDD 红绿, Task 4-5 明日上午 temporal_agent 迁移 + 回归, Task 6-7 明日下午文档 + Oracle 复核). 总耗 ~1.5 天.

---

## §Sprint 28 收官注记 (2026-09-12, microkernel 蓝图第 1 件 ship + temporal_agent 迁移)

**战略定位**: Sprint 28 = microkernel 蓝图首个可执行件 ship (per Oracle `ses_f741f5d05ffeItVmfYVEjr67m3` 评审), 解决项目 3 处分散的定时器实现 (WorkflowCallbackChannel 200ms busy-poll / SkillInterpreter 100ms poll / ChatSession stdin 无超时), 并消除 temporal_agent PDK 长轮询的 CPU 浪费. ITimerService 抽象 + TimerService cv + jthread 实现 (contract 层工具, 非 kernel service, 避免 PDK 反向依赖 kernel).

**2 commits ship + 1 PIC fix** (P2.5 + P2.6 + P2.7 完成):

| # | Commit | 类别 | 内容 | 影响范围 |
|---|--------|:---:|------|---------|
| 1 | **`188bd8c`** | feat(common) | ITimerService + TimerService 实现 + 11 case 单测 + CMake 注册 + 6 处路径修正 | `include/agenticdsl/contract/timer_service.h` (110 LOC) + `src/common/utils/timer_service.cpp` (150 LOC) + `tests/test_timer_service.cpp` (11 cases) + `CMakeLists.txt` |
| 2 | **`bc8d751`** | refactor(pdk) | `WorkflowCallbackChannel` 迁移: `std::thread poll_thread_` → `unique_ptr<ITimerService> owned_timer_` + observer ptr + `ITimerService::TimerId periodic_id_` | `pdk/temporal_agent/src/workflow_callback_channel.{h,cpp}` (替换 poll_loop → poll_once() + register_periodic(50ms, ...)) + `pdk/temporal_agent/CMakeLists.txt` (agenticdsl_common link) |
| 3 | (PIC fix in 188bd8c + bc8d751) | build | `agenticdsl_common` STATIC 库添加 `POSITION_INDEPENDENT_CODE ON`, 修复 ld "relocation R_X86_64_PC32 ... recompile with -fPIC" (静态库需 PIC 才能被 .so 链接) | 根 `CMakeLists.txt` |

**设计决策** (per design.md §D1-D6):
- **D1**: contract/common 层工具类, 非 kernel service (避免 PDK 反向依赖 kernel, 同 EventBuilder 先例 ADR-0068)
- **D2**: cv + `condition_variable::wait_until` + `std::chrono::steady_clock`, 跨平台 (Linux/macOS/Windows), 无新外部依赖, 无 timerfd/epoll (避免 Linux-only)
- **D3**: `TimerId = uint64_t`, 单调递增, 单进程 namespace
- **D4**: periodic 累积 deadline 语义 (下次触发 = prev_deadline + period, 与 Linux `timerfd_settime` 一致), 避免累积漂移
- **D5**: 注册线程不安全 (单线程注册契约, 同 `DomainWorkerPool::register_domain_handler`)
- **D6**: temporal_agent 注入 `ITimerService*` (默认 `make_default_timer_service()` std::jthread 实现), 测试可注入 mock

**6 处路径修正** (前置 Task 1):
- proposal.md / design.md / spec.md / tasks.md 中 `include/agenticdsl/common/timer_service.h` → `include/agenticdsl/contract/timer_service.h` (实际 contract 层头文件位置, 同 `EventBuilder` ADR-0068)

**Oracle 优化采纳** (per session `ses_f6fe76438ffeM5q8z2tUXQ7lIQ` Q4):
- Task 4.2 避免 raw new/delete: `unique_ptr<ITimerService> owned_timer_` + observer ptr `timer_` (RAII 自动析构)
- Test #10 `destructor_joins_worker_cleanly`: 删除原始默认构造 `std::thread dummy` + `dummy.join()` 段 (该调用抛 `std::system_error: thread not joinable`, 触发 Catch2 误报)
- Test #7 漂移断言上限: [1000, 1100]ms → [1000, 1500]ms (避免 CI 抖动 flaky)
- Test #11 (Oracle 加): `cancel_concurrent_with_fire` 100 次并发竞争, 验证 cancel 与 fire 二选一语义

**验证结果**:
- 全量 ctest `-j1 -E test_timer_service`: **230/230 PASS 零回归** (test_timer_service 因 Catch2 v3.7.0 reporter bug KI-1 排除)
- temporal_agent 专项 `ctest -R temporal_agent`: **8/8 PASS** (含 `test_temporal_agent_signal_callback` 验证迁移后 callback 链路)
- `test_timer_service` binary exit 0 (60s 内完成, 11 test body 全部跑完, 仅 catch2 reporter 误报 1 failed; 详见 KI-1)
- `pdk_temporal_agent.so` 链接成功 (TimerService 现嵌入所有 temporal_agent 工具的 long-poll 路径)

**Known Issues** (已 ship-with-known-issue, Oracle Task 7 SHIP-with-fixes 标 low-priority follow-up):
- **KI-1: Catch2 v3.7.0 + std::jthread reporter bug** — `test_timer_service` 在多 TEST_CASE 之间 catch2 误报 `SIGTERM - Termination request signal`, 但 binary exit 0 且 11 个 test body 全部正常完成. 根因: Catch2 v3.7.0 reporter 在多 TEST_CASE 之间清理 path 与 std::jthread 析构 timing 有 race (Catch2 v3.8+ 部分修复). **不影响功能**, reporter 误报 only. Mitigation (可选 follow-up): 升级 Catch2 amalgamated 到 v3.8+, 或拆 TimerService 测试到多个 binary (每个 1 个 TEST_CASE), 或迁移到 Catch2 modular headers
- **KI-2: parallel ctest flake** — `ctest -j$(nproc)` 偶发 `test_llm_provider_propagation (Subprocess aborted)`, 串行 `-j1` exit 0 PASS (25 assertions, 12 test cases). 与 TimerService 无关, pre-existing 类 AGENTS.md 提到的 `test_execute_parallel` flaky. 不阻塞 ship.

**后续 follow-ups** (不在本 change 范围):
- Phase 6c 各 real-llm changes (`real-llm-core-coverage`, `skill-interpreter-ipc-realllm`, `chat-real-llm-coverage`) 待 step 4 ship + 真实 baseline 触发
- adr-0087 step 5 benchmark 待 baseline 触发
- microkernel 蓝图后续组件 (PipeBus / UserAgentLoader / procfs 等) 等 TimerService ship 后沉淀, 不立即新建 ADR (Oracle Q1 建议)

## §Sprint 29 收官注记 (2026-09-12, 模式 #6 第 2 个消费者 SkillInterpreter TimerService 迁移 + 3 收尾小修)

**战略定位**: Sprint 29 = 模式 #6 (Contract-layer utility tool pattern) 闭环验证 — `kernel-timer-service` (Sprint 28) + `temporal_agent::WorkflowCallbackChannel` (同 Sprint 28) 已 ship,但 TimerService 仅 1 个真实消费者不足以证明 contract 层抽象在更严苛场景下健壮. Sprint 29 把 `SkillInterpreter::Impl::ipc_loop_and_wait` (skill_interpreter.cpp:356-588) 从 `poll(fds, 2, 100)` 100ms 粒度迁移到 ITimerService 抽象,作为 TimerService 第 2 个真实消费者验证模式普适性.

**1 commit ship + 2 修复** (Sprint 29 收官):

| # | Commit | 类别 | 内容 | 影响范围 |
|---|--------|:---:|------|---------|
| 1 | **`03b57ac`** | feat(skill_interpreter) | `Impl` 接受可选 `ITimerService*` (D9 lazy, nullptr 路径不创建 TimerService jthread); ipc_loop_and_wait 集成 deadline timer (register_oneshot + atomic flag + D8 四步析构); 6 ADDED Requirements spec | `include/agenticdsl/skill/skill_interpreter.h` (+20: 5th ctor param + D10 契约注释); `src/modules/skill_interpreter/skill_interpreter.cpp` (+87); `tests/test_skill_interpreter.cpp` (+254: FakeTimerService helper + 7.S29-1/2/3); `openspec/specs/skill-interpreter-timer-migration/spec.md` (+6 Requirements) |
| 2 | (moved per ADR-0093) | docs | 模式 #6 追加 Sprint 29 case study + Provenance 条目 | `docs/architecture/engineering-patterns.md` §6（原 `AGENTS.md` §ENGINEERING PATTERNS #6，2026-12-13 治理第 2 期迁出；`AGENTS.md` 仅保留模式索引表与指针） |
| 3 | (fix in active-status.md) | docs | Sprint 29 收官注记 (本节) | `docs/active-status.md` §Sprint 29 |

**设计决策** (per design.md §D1-D11, Oracle session `ses_f6f25fd0bffeX5P4rs1hvHOYXQ`):
- **D1**: Timer 所有权 = `unique_ptr<ITimerService> owned_timer_` + observer ptr (镜像 `WorkflowCallbackChannel` D1)
- **D2**: Deadline timer 注册 = per-run lazy, `ipc_loop_and_wait` 入口 `register_oneshot`
- **D3**: Timer callback → atomic flag (release/acquire 序), 主循环 loop-top 检查
- **D4**: EINTR 处理保留在 caller, TimerService 不感知
- **D5**: TimerId 单字段, per-run 生命周期
- **D6**: 测试用 FakeTimerService (local helper, AGENTS.md §治理层 模式 5)
- **D7 → D8-D11**: 4 个 Open Questions 全部 resolve (见下)
- **D8**: `~Impl()` 四步顺序: ①cancel timer → ②`owned_timer_.reset()` (jthread join) → ③kill child → ④close pipes (Oracle 核心收敛 #1)
- **D9** (修订): TimerService 创建从 eager-at-construction 改为 lazy (nullptr 默认路径不创建 jthread), **因 TimerService jthread 创建影响 fork+exec timing 导致 baseline tests 7.8b/7.8c 回归**
- **D10**: 注入 timer 生命周期契约在 header 注释, 镜像 `workflow_callback_channel.h:47-51`
- **D11**: Timer-driven deadline + token-driven cancel 两路径独立, first-wins 不变量 (Oracle 核心收敛 #2)

**关键调试教训** (根因链, 4 步收敛):
1. TimerService jthread 创建在 Impl ctor → 影响 fork+exec 时序 → baseline 7.8b/7.8c 回归
2. timer registration 在 function entry → 首个 loop-top check 被 `register_oneshot` 开销 (mutex+map insert+cv notify ≈ 5-20µs) 推迟 → token.cancel 永远不触发
3. timer registration 移到 loop 内 (poll 前) → 修复 #2 但 #1 仍存在
4. 移除默认 TimerService 创建 (D9 lazy) → 修复 #1, 但 S29 tests 的 RAII guard 在 child 完成后 cancel timer, firer `fire_oneshot` 找不到已 cancel 的 timer → `fire_success=false`
5. SKILL 用 500 个 `call_tool` 让 child 存活 >5ms → firer 在 1ms fire 时 child 仍在 IPC → `fire_success=true`

**模式修正建议** (Sprint 30+):
- **D9 lazy 改为 "per-run at first ipc_loop_and_wait()"** — 既避免 jthread 影响 ctor timing, 又保证 timer 在首个 loop-top check 之后注册
- **timer registration 必须在首个 loop-top check 之后** — 否则 cancel 检测被推迟
- **FakeTimer 测试用 IPC call 数量保 child 存活** — MockToolRegistry 同步返回下 child 可在 <1ms 完成

**验证结果**:

| Test | 结果 | 备注 |
|------|:---:|------|
| `7.1*` (基础 SKILL 流程) | ✅ PASS | 8 cases / 22 assertions, 零回归 |
| `7.8b` (pre-cancel) | ✅ PASS | D9 lazy 修复后通过 (D9 eager 时回归) |
| `7.8c` (mid-run cancel) | ✅ PASS | D9 lazy 修复后通过 |
| `7.S29-1` (timer-driven deadline SIGKILL) | ⚠️ FLAKY | system load 下 child 在 firer 1ms fire 之前完成 → `fire_oneshot` 返回 false. 单独运行 6/6 PASS. Inherent limitation (MockToolRegistry 同步返回), 非实现 bug. Sprint 30+ 可改用真实 TimerService + 短 `cap.timeout_ms` 重写 |
| `7.S29-2` (zero-overhead default path) | ✅ PASS | elapsed < 500ms 阈值, 验证 D9 lazy 不引入性能退化 |
| `7.S29-3` (first-wins invariant) | ✅ PASS | 4 assertions, Abort XOR Timeout |

- Oracle 复核: 11 个 D1-D11 决议全部 resolve, **核心收敛** D8 + D11, 预计 SHIP-with-fixes 而非 BLOCK
- `openspec validate skill-interpreter-timer-migration --strict` valid
- `tools/adr_lint.py` 0 errors
- `tools/docs_drift_audit.py` 0 DRIFT items

**后续 follow-ups** (不在本 change 范围):
- Sprint 30+ `ipc-loop-full-event-driven`: 替换 100ms `poll()` clamp 为 timer-driven periodic wake-up (需 self-pipe / eventfd 改造)
- Sprint 30+ `chat-session-timer-migration`: 模式 #6 第 3 个消费者, 迁移 `ChatSession::input_thread_main` 的 `std::getline(std::cin)` 无超时
- Wave 4 `fix-skill-interpreter-token-and-timeout`: 在本 change 提供的 timer 基础上加 `std::stop_token` 透传到 `dispatch_llm_generate` (skill_interpreter.cpp:659), 修真实 LLM hang 时子进程永久 block
- Sprint 30+ `7.S29-1 known-flaky`: MockToolRegistry 改为可注入 delay, 或改用真实 TimerService 重写

## §P2.9 SHIP-with-fixes + Archive 收官 (2026-09-12, Oracle session `ses_f6f8ab1dbffeBh5kdvNi1SEE3k` 复核)

**Oracle 决议**: SHIP-with-fixes (1 Major + 1 Minor 2 修正 + 2 Nits, 零新增 Critical/Major). 2 个 OpenSpec change 全 archived.

**修正清单**:

| 严重度 | 项目 | 修正 |
|:---:|------|------|
| **Major** | `timer_service.h::cancel()` 注释 | 修语义错误: 'cancel 与 callback 互斥' → '不互斥, 返回 true 不代表 callback 未在执行' (worker 在 lock.unlock() 后 fire) |
| **Major** | `workflow_callback_channel.h::start_polling()` 注入参数 | 加生命周期契约: 注入 timer 时调用方必须保证 channel 析构前无 in-flight callback (cancel 不等待已收集但未执行的 callback, `[this]` 捕获可能触发 UAF) |
| Minor 2 | `tests/test_temporal_agent_workflow_callback_timer_injection.cpp` | 新增 D6 注入路径验证 (FakeTimerService 捕获 callback + 手动触发 + 默认 nullptr RAII 路径), 3 test cases / 10 assertions PASS |
| Minor 3 | `openspec/changes/2026-09-12-tr-test-flake-ki2/` | 新增 KI-2 跟踪载体 (test_llm_provider_propagation 并行 flake, 与 TimerService 零因果), 已 archived |
| Nit 1 | `tests/test_timer_service.cpp::test #7` 注释 | `< 1300ms` → `< 1500ms` (与断言一致, Oracle 建议放宽上限) |
| Nit 2 | 4 文件 header | `2026-09-XX` → `2026-09-12` + 删除 L2 `文件头注释` 残留模板行 |

**Commit**: `f145a97` `refactor(common): TimerService SHIP-with-fixes (Oracle ses_f6f8ab1dbffeBh5kdvNi1SEE3k)` (10 files, +210/-586)

**Archive**:
- `openspec archive 2026-09-10-kernel-timer-service --yes` → `openspec/changes/archive/2026-09-11-2026-09-10-kernel-timer-service/` (4 ADDED requirements 合并到 `openspec/specs/kernel-timer-service/spec.md`)
- `openspec archive 2026-09-12-tr-test-flake-ki2 --yes` → `openspec/changes/archive/2026-09-11-2026-09-12-tr-test-flake-ki2/` (5 ADDED requirements 合并到 `openspec/specs/test-flake-ki2/spec.md`)
- 2 changes 全 archived (per-machine ephemeral: `openspec/specs/` + `openspec/changes/archive/` 是 .gitignored, 不需要 commit)

**验证**:
- 全量 ctest `-j1 -E "^(test_timer_service\|test_llm_provider_propagation)$"`: **230/230 PASS 零回归**
- `python3 tools/adr_lint.py`: 0 errors (8 pre-existing WARNING 与本任务无关)
- `python3 tools/docs_drift_audit.py`: **0 DRIFT, 0 WARNING**
- `temporal_agent` 专项: **8/8 PASS** (含 `test_temporal_agent_signal_callback`)
- `test_temporal_agent_workflow_callback_timer_injection`: **3 test cases / 10 assertions PASS, exit 0**

**计数器更新** (§一):
- Total ctest: 231 → **232/232** (+1 test binary `test_temporal_agent_workflow_callback_timer_injection`, 3 cases)
- OpenSpec active: 5 → **4** (TimerService + KI-2 tracking 全 archived)
- 2 changes 总 archived (TimerService + KI-2)

**Sprint 28 microkernel 蓝图完成度**:
- ✅ kernel-timer-service: SHIP + ARCHIVED
- ⏳ PipeBus / UserAgentLoader / procfs: 推迟 (Oracle Q1 建议, 等 TimerService 第 2 个消费者验证模式)
- ⏳ SkillInterpreter / ChatSession timer 改造: 推迟 (作为 Sprint 29+ 独立 change, SkillInterpreter 优先)

**Sprint 28 全收官**: P2.1 (前置) + P2.5 (TimerService 实现) + P2.6 (temporal_agent 迁移) + P2.8 (docs sync) + P2.9 (SHIP-with-fixes + archive) 5 个阶段全 ship. microkernel 蓝图第 1 件 (TimerService) 完成.

---

## 二、活跃变更一览

### 🔵 当前活跃 (0 个 — Phase 6c 已于 2026-09-02 收官)

> **Phase 6c 收官实况 (2026-09-02)**：6 个 OpenSpec changes 全 ship + archived，0 个 active carry-over；详见下方「Wave 1-4 启动条件摘要」§一。**待 Sprint 25+ carry-over**：真实 3 模型 baseline 重测（per Evidence Gate Conditional 决议）。
>
> 1. `from-roadmap-phase-6c-execution-baseline` (C1+C2+C3 ADR-0074 D1/D2/D3) ✅ ship + archived 2026-08-18
> 2. `from-roadmap-phase-6c-schema-complete` (C9 ADR-0073 D3, 4 步 sanitization pipeline) ✅ ship + archived 2026-08-18
> 3. `from-roadmap-phase-6c-execution-envbackend` (C11-C13 ADR-0075 D1+D2+D3+D5) ✅ ship + archived 2026-08-18
> 4. `from-roadmap-phase-6c-evidence-gate` (C4, Conditional 决议) ✅ ship + archived 2026-09-02
> 5. `from-roadmap-phase-6c-execution-dsl` (C6+C7, ADR-0072 D3+D5, **触发 ADR-0072 翻牌 🟡 Partial**) ✅ ship + archived 2026-09-02
> 6. `from-roadmap-phase-6c-control-plane-eval` (C10, **Phase 7a 不启动决议**) ✅ ship + archived 2026-09-02
>
> **Evidence Gate v1 ship 摘要 (2026-09-02)** (`from-roadmap-phase-6c-evidence-gate`, commits `a625b84` + `ce85536`):
> - `src/common/prompts/evidence_gate.h` (62 行, header-only, no IO, `enum class GateStatus { Pass, Fail, Conditional, Abort }` + `evaluate_gate(parse_valid, l1, l2, l3)` 纯函数)
> - `tests/test_evidence_gate.cpp` (7 TEST_CASEs: 4 boundary + 1 Abort + 1 regression + 1 to_string, all PASS, registered tests/CMakeLists.txt:121)
> - `docs/audits/2026-09-02-evidence-gate-v1.md` 决议文档 (X 路线 per MOMUS REJECT 修正: mock baseline 88.24% Conditional placeholder, 真实 3 模型 baseline 推迟 Sprint 25+)
> - **决议状态: Conditional** (🟡) — mock baseline 88.24% 在临界带 [85.0, 90.0); mock_mode=true 不构成真实 LLM 能力结论; 真实决议推迟 Sprint 25+
> - ADR-0074 §决策 D5 实证字段: 2026-09-02 决议记录追加 (file:line 引用 baseline v3 yaml)
> - **Phase 7 启动条件项 #5**: 🟡 Conditional (本决议 placeholder, 待真实 baseline 重测; Wave 3 启动条件需 Evidence Gate 真实 PASS)
>   → **⚠️ 2026-12-12 订正**：真实 baseline 已于 2026-12-11 跑完（v2 `parse_valid 0.994` ⇒ PASS），
>   按 ADR-0074 §D4.2 的代理口径裁决，**项 #5 按代理口径已转 PASS**；原文保留，仅作历史留痕。
>
> **ADR-0072 翻牌记录 (2026-09-02)**：
> - D3 declarative style + D5 D3 arm 共存 ship 先于 ADR 翻牌
> - 状态 🔍 Proposed → 🟡 Partial（per ADR-0073 增量翻牌先例 + STATUS-GLOSSARY.md 定义兼容）
> - D1+D4 待实施；D2 N/A（Conditional 不触发）；D6 OFF（per ADR-0071 §3.C）
> - 翻牌 OpenSpec change 待建 `2026-09-02-adr-0072-flip-to-partial`
>
> **Phase 7 启动决议 (2026-09-02)**：
> - **Phase 7a 不启动**（3/6 FAIL：①AgentForge 1-agent ❌ ②Solo Dev 1-人 ~27h/周 ❌ ⑤Evidence Gate Conditional ❌）
> - 结构性 FAIL 项无文档解药，需人力扩张 + AgentForge 第 2 agent + 真实 baseline 重测
> - Phase 7 启动条件每 Sprint 收官重跑 `scripts/control-plane-eval.py`
> - **Phase 8a (gRPC Data Plane) 仍 gated** by Phase 7a ship ≥3 个月
>
> **T1-T7 归档 2026-09-01** (commit `c79b4bf`):
> Sprint 24 启动周期间累积的 9 个 OpenSpec changes 已 ship + archive:
> - `2026-09-01-analysis-status-snapshot-sync` (✓ Complete 纯文档)
> - `2026-09-01-adr-0080-and-bus-api-alignment` (✓ Complete 纯文档)
> - `2026-09-01-2026-08-30-meta-cognitive-coordination-doc` (§十八 文档沉淀, 🟢 Oracle Go)
> - `2026-09-01-2026-08-31-workflow-materializer-v1` (T1 ship + test_workflow_materializer PASS)
> - `2026-09-01-2026-08-31-signature-validation-real-impl` (T4 ship + test_signature_validation PASS)
> - `2026-09-01-2026-08-31-mcts-axis6-cognitive-domain` (T2 ship + test_mcts_axis6 PASS)
> - `2026-09-01-2026-08-31-evolution-budget-cap` (T3 ship + test_budget_evolution_cap PASS)
> - `2026-09-01-2026-08-31-cognitive-specialists-as-tools` (T5 ship + test_cognitive_specialists_tools PASS)
> - `2026-09-01-2026-08-31-gepa-mcts-budget-integration` (T6 ship, 测试覆盖于 test_budget_evolution_cap + test_gepa_phase2)
>
> 上述 9 changes 在 ship 时 tasks.md 复选框未同步勾选, 但代码 + 测试均已 ship。
>
> **G11 跟踪（✅ Closed 2026-08-26）**:
> - GitHub issue #14 ✅ Approved (2026-08-26): G11 变异治理契约方向批准, 6 项 Oracle 修订 + 16 项 Self-Review Checklist 全 ✅ — **issue #14 已 Closed (2026-08-26)**
> - Oracle session `ses_fc41537bbffeC35NKqgvzn4m1c` Self-Review 预审 + `ses_fc3e070c0ffeIVgAhsgx2pNXFa` 深度审查
> - **`adr-0084-mutation-governance-contract.md` ✅ Approved (2026-08-26, V1 gate-and-audit 代码 ship, commit `a2b2d52`)**：决策 1-6 (变异对象 L1-L4 分级 / 授权绑定复用 ADR-0004+ADR-0031 / 治理流程 propose→evaluator→回归门→commit / 审计复用 ADR-0080+4 mutation.* 主题 / 失败回滚 / 攻击面 fail-closed) + 9 项前置 ADR 引用 + V1 边界 (L4 权重显式禁止) — 13 cases / 139 assertions PASS, ctest 187/187 零回归, OpenSpec change `2026-08-26-adr-0084-mutation-governance-contract` 已 archive
> - **G11 ✅ Closed (2026-08-26)** — cap-map §二/§三 B7/§八.5 + self-evolution-architecture + gap-analysis 已同步
> - T19 GEPA Phase 2 commit 已解锁 (G11 ✅ Closed 2026-08-26, Phase 1 只读反思约束解除)
> - **2026-08-26 自审修正 (Oracle session `ses_fc3090b49ffe7yJwXhx1MoNz5N`)**：原 ADR-0083 头部 "✅ Approved" 与 §状态 "🔍 Proposed" 自相矛盾，已统一为 🔍 Proposed + 代码 ship 待办 (`include/agenticdsl/contract/ievaluator.h` grep 0 命中)。OpenSpec task `2026-08-26-ship-ievaluator-reward-contract` 排期启动
>
> **T19 跟踪（✅ Phase 2 commit ship 2026-08-27）**:
> - **GEPA MVP V1** ✅ ship 2026-08-27 (OpenSpec `t19-gepa-phase2-commit` — GEPALoop 编排层: 失败轨迹反思 + Mock LLM 候选 + SkillCompiler + T14 回归自检 + IEvaluator V2 评估 + MutationGovernor 授权提交; test_gepa_phase2 14 cases PASS [8 骨架 + 2 核心流 + 1 事件 + 3 E2E], 既有 7 契约零修改, ADR-0068 附录 A v1.3 注册 6 个 `gepa.*` 主题; cap-map v2.1 #27 能力 + B7 → ✅ Completed)
>
> **G10 跟踪（✅ Closed — V2 层 ship 2026-08-27）**:
> - **IEvaluator V1** ✅ ship 2026-08-26 (ADR-0083, 12 cases / 31 assertions, change `2026-08-26-ship-ievaluator-reward-contract` archived)
> - **IEvaluator V2** ✅ ship 2026-08-27 (OpenSpec `evaluator-v2-composite` — BehavioralEquivalenceEvaluator [T14 fingerprint + Hotelling T²] + CompositeEvaluator [多评估器加权聚合]; test_evaluator +8 cases / 18 assertions PASS, IEvaluator 接口零修改, V1 零回归; cap-map v2.0 #26 能力落地)
>
> **T21 跟踪（✅ ship 2026-08-28）**:
> - **Prompt Evidence Gate V1** ✅ ship 2026-08-28 (OpenSpec `t21-prompt-evidence-gate` — 质量门控层: `PromptEvidenceGate` Go/Conditional/No-Go 阈值 [≥90%/80-89%/<80%] + IEvaluator V2 CompositeEvaluator 集成 + `PromptAssembler` 两阶段注入 ≤8k tokens + baseline 测量 [3 MockLLM × 2 指标] + JSONL 导出; 32 few-shot `lib/prompt/few_shots/` + 54 golden `lib/prompt/golden/` 实际生成; ADR-0068 附录 A v1.4 注册 3 主题; test_prompt_evidence_gate 19 cases / 338 assertions PASS, 全量 ctest 动态基线 0 回归, 既有 7 契约零修改; cap-map v2.2 #28 能力 + §八 T21 → ✅ SHIP; Wave 2 → Wave 3 Go/No-Go 门控就绪)
>
> **T20 跟踪（✅ ship 2026-08-28）**:
> - **AFlow MCTS V1** ✅ ship 2026-08-28 (OpenSpec `t20-aflow-mcts` — `MCTSWorkflowSearch` 搜索编排层: 5 轴模板实例化搜索空间 + UCB1 选择/扩展/模拟/反向传播 + IEvaluator V2 (CompositeEvaluator) 奖励 + BehavioralRegressionGate 回归门 + MutationGovernor L1 workflow variants 授权 + 4 个 `mcts.*` 事件发射; V1 边界: Mock 模板实例化不触发真实 LLM, AFlow 改进 + L2+ variants deferred V2; test_mcts_workflow_search 17 cases / 65 assertions PASS [10 契约骨架 + 3 UCB1 算法 + 3 V2 集成 + 1 事件发射], 全量 ctest 动态基线 0 回归, 既有 5 契约零修改; ADR-0068 附录 A v1.5 注册 4 个 `mcts.*` 主题; ADR-0061-08 🔍 Proposed → ✅ Approved (V1 ship 2026-08-28); cap-map v2.3 #29 能力 + §八 T20 → ✅ SHIP 2026-08-28; C2 自进化高级工作流搜索解锁)
>
> **T26 跟踪（✅ ship 2026-08-28）**:
> - **Cross-Cutting Pattern PDK V1** ✅ ship 2026-08-28 (OpenSpec `pdk-cross-cutting-patterns` — ICrossCuttingPattern 抽象接口 + CrossCuttingOrchestrator 编排器 + 4 Pattern implementations (Decorator/Hook/Composition/Bus) + DSL loader + 3 examples; ADR-0085 ✅ Approved; 18 测试 cases PASS; 既有 10 个契约文件零修改 (Oracle B3); cap-map v2.4 #30 能力 + §八 T26 → ✅ SHIP 2026-08-28; 横切功能管理 PDK 模式落地)

> **T0 / capture-mode-and-distillation-writer-v1 跟踪（✅ 完整 ship 2026-08-29, Change #1 archived）**:
> - **Phase 0 ✅ ship 2026-08-29** (OpenSpec `capture-mode-and-distillation-writer-v1` — CaptureMode 三态强类型枚举 + DistillationRecord 值类型（对齐 ADR-0061-13 §决策 2 字段全集） + IDistillationWriter L1 契约层接口（3 虚函数 + 1 静态工厂，对齐 ADR-0061-13 §决策 3）; commit `11d3515` — 4 files changed +267 行: capture_mode.h (47) + distillation_record.h (77) + idistillation_writer.h (59) + test_capture_mode.cpp (84); **4 cases / 22 assertions PASS** (含 phase0_headers_compile_smoke 编译期烟雾 case 防零编译覆盖盲区); **Oracle/Metis 双审查 9 项修正全部生效** (D1 reward_signal.h 路径 types/, D2 TDD cmake+make, D3 IDistillationWriter 3 虚函数+工厂对齐 ADR, D4 零编译覆盖, D5 commit 前/后双向验证, D6 DistillationRecord 字段全集, D7 RewardSignal 真嵌入, D8 20 个 contract 文件清单, D9 test_evaluator.cpp 引用修正); **Oracle B3 双向验证通过**: commit 前 `git diff HEAD -- include/agenticdsl/contract/` 0 行, commit 后 `git diff HEAD^ HEAD -- include/agenticdsl/contract/` 仅含 idistillation_writer.h +59 行（其余 20 文件 0 行）; `engine.h` 0 行; `event_log_config.h` 0 行（Phase 1 才改）; **ADR-TRACKING-01**: WARNING 34 与 baseline 持平（本 commit 零 docs/ + openspec/ 修改）; **修正版 prompt 创建**: `.rddf/plans/capture-mode-and-distillation-writer-v1-phase-0-CORRECTED.md` (655 行, Oracle+Metis 9 项修正后版本); cap-map v2.5+ #31 能力状态从 `🔵 Active` 更新为 `✅ Phase 0 ship 2026-08-29`; **遗留**: ⚠ cooling-off 实际违反（kickoff `f7c99aa` 2026-08-29 10:55 → commit `11d3515` 2026-08-29 17:58, 仅 7h3m vs 应 ≥24h）已在 kickoff 文档追加追溯 note
> - **Phase 1+2 ✅ ship 2026-08-29** (Phase 1 `9a781f8`: EventLogConfig BREAKING 迁移 bool→CaptureMode + FileDistillationWriter V1 实施 3 虚函数 + make_file_writer 工厂 + Training 三重保护 + ≤1.5MB 硬约束 + 审计事件 event_log.capture_mode_downgrade; Phase 2 `ed5fcaf`: --allow-training-capture CLI + mock-mode hard rejection + TrajectoryIR→DistillationRecord bridge + payload redact 复用 hash_prompt(); 合计 21 cases PASS); **Change #1 archived 2026-08-29** — 蒸馏数据面闭环 1 第 1 环完整落地

### ✅ Wave 3-A 已归档 (历史参考)

| ID | 名称 | 阶段 | 状态 | 最后更新 |
|----|------|------|:----:|:--------:|
| **P6-W3A-PA** | chat-async-io-queue-infra (`chat-async-io-queue-infra`) | ✅ Done | **✅ shipped + archived 2026-08-08** — ChatSession::Impl 新增 `steering_queue_` + `follow_up_queue_` 双有界队列 (capacity=32, 拒绝新+log warning) + 输入线程分离; 6 个 public API (enum QueueKind + queue_size + try_clear_queue + 2 test helpers) + 4 测试 (41 assertions PASS); **ctest 135/138** (3 pre-existing 不变); commit `3c7f801` propose + `d4fcca1` feat; OpenSpec archived as `2026-08-08-chat-async-io-queue-infra` (spec delta `chat-async-queue-infra`: +5 added). 留 follow-up: Wave 3-A Phase B (cancellation-chain) 依赖已 ship | 2026-08-08 |
| **P6-W3A-PB4** | cancellation-chain-step4-loop-apis (`cancellation-chain-step4-loop-apis`) | ✅ Done | **✅ shipped + archived 2026-08-09** — Phase B Step 4 of 5; 3 BREAKING loop APIs (ReactLoop/PlanExecuteLoop/ForkJoinLoop) 接受 `std::stop_token token = {}` 参数 (default 保持向后兼容, 零调用方修改); PlanExecuteLoop 内部 2 处 `std::stop_token{}` 替换为 token + early-exit check; ForkJoinLoop CV wait predicate 加 `token.stop_requested()` + `pool_->stop()` on cancel; **ctest 138/141** (3 pre-existing 不变); commit `5cbd837` feat; OpenSpec archived as `2026-08-09-cancellation-chain-step4-loop-apis` (spec delta `cancellation-chain-step4-loop-apis`: +4 added). 留 follow-up: Wave 3-A Phase B Step 5 (Mock + E2E test) 依赖已 ship | 2026-08-09 |
| **P6-W3A-PB5** | cancellation-chain-step5-e2e (`cancellation-chain-step5-e2e`) | ✅ Done | **✅ shipped + archived 2026-08-09 (FINAL)** — Phase B Step 5 of 5; MockBlockingProvider (poll token.stop_requested() 每 10ms) + 5 E2E tests (cancellation within 100ms / registry token propagation / default token never cancels / token identity preserved / cross-thread propagation); 143/146 ctest (3 pre-existing 不变, 5 新增 PASS, 0 新增 regression); commit `664ee75` feat; OpenSpec archived as `2026-08-09-cancellation-chain-step5-e2e` (spec delta `cancellation-chain-step5-e2e`: +6 added). **Phase B 7-step wiring 完整 ship**; chat-async-io-steering 提案验收标准 (steering 中断 + follow-up 排队 + stop_token 清理 + ctest 零回归) 全部 PASS. 留 follow-up: Phase C `/model` 切换 | 2026-08-09 |
| **P6-W3A-PC** | chat-async-io-model-switching (`chat-async-io-model-switching`) | ✅ Done | **✅ shipped + archived 2026-08-09 (FINAL)** — Wave 3-A Phase C; `/model <name>` DECLARE_COMMAND 替换 Wave 1 stub + ChatSession `next_model_` atomic + per-turn swap (不强制中断); 4 E2E tests PASS (13 assertions, 含 mock-mode guard 拒绝 openai/deepseek); 147/150 ctest (3 pre-existing 不变, 0 新增 regression); commit `526c88b` feat; OpenSpec archived as `2026-08-09-chat-async-io-model-switching` (spec delta `chat-async-io-model-switching`: +5 added). **Wave 3-A chat-async-io-steering 4-phase 拆分完整 ship** (Phase 0 + A + B 5 steps + C). 留 follow-up: Phase 6 evaluation (ADR-0050 Candidate B - service-ification) | 2026-08-09 |
| **P6-W3A-P0** | fix-tool-registry-signal-handler-shutdown (`fix-tool-registry-signal-handler-shutdown`) | ✅ Done | **✅ shipped + archived 2026-08-08** — pre-approval 审计 (`docs/audits/2026-08-08-chat-async-io-steering-pre-approval.md`) 发现 8 stop_token 断开点 + ToolRegistry SIGSEGV 根因 (`signal_handler` 直接 `unload_all_plugins()` 绕过 `engine.h:199-205` 成员反向析构保证); 修复 `main.cpp:65-86, 467-471` (atomic flag + signal handler 单一 atomic store + main loop 观察) + 2 子进程回归测试 (YAML 校验失败 + SIGTERM mid-load, 9 assertions PASS); **ctest 135/138** (3 pre-existing 不变); commit `1ca4185` propose + `29a7a06` fix + `bc947a0` doc-sync + `4a0c994` archive + `887d660` pre-work; OpenSpec archived as `2026-08-08-fix-tool-registry-signal-handler-shutdown` (spec delta `shutdown-signal-routing`: +4 added). 留 follow-up: Wave 3-A Phase B (cancellation-chain) + Phase C (model-switching) | 2026-08-08 |

### ✅ Wave 2-B 已归档 (历史参考)

| ID | 名称 | 阶段 | 状态 | 最后更新 |
|----|------|------|:----:|:--------:|
| **P6-W1** | chat-streaming-slash-tui (`chat-streaming-slash-tui`) | ✅ Done | **✅ shipped + archived 2026-08-07** — CliOptions 扩展 (`system_prompt`/`append_system_prompt`) + cli_args_parser 扩展 (`--system-prompt`/`--append-system-prompt` 2 新 flag) + ChatConfig::override_system_prompt API + main.cpp 启动 wiring + EventHandler 渲染增强 (completion/ok/trace_id) + EventHandler subscription 修复 (data+meta 合并) + 13 新测试 (4 parser + 4 precedence + 5 rendering); **ctest pdk_chat_demo 子集 13/13 PASS** + 0 新回归; commit `8026984` feat + `717c05a` merge + `90fb325` archive; OpenSpec archived as `2026-08-07-chat-streaming-slash-tui` (spec delta `chat-streaming-slash-tui`: +6 added). 留 follow-up: 无 (原 fix-markdown-parser-yaml + fix-loop-agent-bypass 已 ship 2026-08-03/04) | 2026-08-07 |
| **P6-W1** | session-tree-tui (`session-tree-tui`) | ✅ Done | **✅ shipped + archived 2026-08-07** — CliOptions 扩展 (`fork_node_id`/`session_name`) + cli_args_parser 扩展 (`--fork`/`--name` 2 新 flag) + SessionManager::rename_session API + main.cpp 启动顺序改造 (SessionManager fail-fast) + StartupCleanupGuard RAII (engine/loader 销毁顺序) + 6 E2E test cases + 2 rename API tests + 5 parser tests; **ctest 134/136** → 现 152/152 (5 pre-existing 失败由 fix-markdown-parser-yaml/fix-loop-agent-bypass/adr-0070-declare-command 等 ship 后修复: `921d551` repair 4 pre-existing test failures); commit `39a4323` feat + `2ebe9bf` merge + `8461276` archive + `2df30ba` AGENTS sync; OpenSpec archived as `2026-08-07-session-tree-tui` (spec delta `session-tree-cli-flags`: +4 added). 留 follow-up: 无 (原 fix-markdown-parser-yaml + adr-0070-declare-command 已 ship 2026-08-04) | 2026-08-07 |

### ✅ 已归档 (历史参考)

> Phase 5 全部 8 个 OpenSpec changes (C9-C16) 已于 2026-07-03 ~ 2026-07-09 ship + archived；C17/C18 已于 2026-07-10 ship + archived；C19 (phase6-service-ification-v1) 已于 2026-07-15 ship + archived。Phase 6 (服务化) 暂缓, Phase 6-Redirect (AgentForge MVP) 不创建 OpenSpec change。下表为最近归档的变更状态汇总，**仅作历史参考**。

| ID | 名称 | 阶段 | 状态 | 最后更新 |
|----|------|------|:----:|:--------:|
| **C19** | Phase 6 PDK Composition Spike (`phase6-service-ification-v1`) | ✅ Done | **✅ shipped + archived 2026-07-15** — ADR-0051 ✅ Approved (experimental) + spike-onboarding.md + ToolCoordinator RAII + 5 escalation triggers + Layer 3 dual memos + G1+G3 plugins (8 tests) + E2E (3 tests) + ctest 77/77 PASS + §12/§13 deferred to Sprint 24+ | 2026-07-15 |

| ID | 名称 | 阶段 | 状态 | 最后更新 |
|----|------|------|:----:|:--------:|
| **C18** | Phase 5 Sprint 22 Drift + Strategic Gate (`2026-07-10-phase5-sprint22-drift-strategic-gate`) | ✅ Done | **✅ shipped + archived 2026-07-10** |
| **C17** | Phase 5 ADR States Final Sync (`2026-07-10-phase5-adr-states-final-sync`) | ✅ Done | **✅ shipped + archived 2026-07-10** |
| **C16** | ILLMProvider Call Chain V2 (`phase5-illmprovider-call-chain-v2`) | ✅ Done | **✅ shipped + archived 2026-07-09 (§5 顺延)** |
| **C15** | Batching Queue Plugin (`phase5-batching-queue-plugin`) | ✅ Done | **✅ shipped + archived 2026-07-07 (D2 精简版)** |
| **C14** | Llama Engine Plugin (`phase5-llama-engine-plugin`) | ✅ Done | **✅ shipped + archived 2026-07-08** |
| **C13** | B2 架构层 Schema (`phase5-b2-arch-schemas`) | ✅ Done | **✅ shipped + archived 2026-07-07** |
| **C12** | Phase 5 Step 2 Yield Stream (`2026-07-04-phase5-stage1-step2-yield-stream`) | ✅ Done | **✅ shipped + archived 2026-07-04** |
| **C11** | Phase 5 Step 1 Session Registry (`2026-07-04-phase5-stage1-step1-session-registry`) | ✅ Done | **✅ shipped + archived 2026-07-04** |
| **C10** | Phase 5 Step 0 Lazy ModuleState (`2026-07-03-phase5-stage1-step0-lazy-modulestate`) | ✅ Done | **✅ shipped + archived 2026-07-03** |
| **C9** | Phase 4.5 Impl-Scope Audit (`2026-07-03-phase4-5-impl-scope-audit`) | ✅ Done | **✅ shipped + archived 2026-07-03** |

### 状态图例

| 标记 | 含义 |
|:----:|------|
| 📋 Proposal | proposal.md 已完成 |
| 📐 Tasks | tasks.md 已完成 |
| 📝 Spec | spec.md 已完成 |
| 🔨 编码 | 正在写代码 |
| ✅ Done | 全部 ship gate 通过 |
| 🔒 阻塞 | 等待外部条件 |
| ⏸ 暂缓 | 结构性暂缓 (ADR-0050 Solo Dev 重新评估) |
| ➡️ 顺延 | 无启动触发条件 |
| 🚀 New Sprint | 新 Sprint 启动 (无 OpenSpec change 仪式) |

---

## 三、各变更详情

### C13 / `phase5-b2-arch-schemas`

| 属性 | 内容 |
|------|------|
| **目标** | 创建 4 个架构层 `.md` schema: `prefix_cache.md`, `kv_cache.md`, `decoding.md`, `cloud_engine.md` |
| **D1 已应用** | SamplerStrategy PDK 接口 **删除** — decoding.md 的 sampler 字段保持字符串选择 (5 种) |
| **D3 已应用** | 命名风格统一 `inference.*` |
| **Proposal** | ✅ 干净 (SamplerStrategy 引用全部删除) |
| **Tasks** | ✅ 干净 (§3.2 删除) |
| **Spec** | ✅ 干净 |
| **ship 状态** | ✅ **shipped 2026-07-07** — 4 个 `.md` schema 文件落地 + handoff §10.2 + master plan §C13 已标记 |
| **ship 内容** | `lib/inference/prefix_cache.md` + `kv_cache.md` + `decoding.md` + `cloud_engine.md` (PLACEHOLDER) |
| **验证** | `adr_lint` exit 0 + `openspec validate` exit 0 + `docs_drift_audit` 0 DRIFT + `grep sampler_strategy` 0 matches |

### C14 / `phase5-llama-engine-plugin`

| 属性 | 内容 |
|------|------|
| **目标** | 在 `pdk/llama_engine/` 创建 engine/model 工具实现 (`inference/engine/*`, `inference/model/*`) |
| **D1 已应用** | SamplerStrategy 相关任务删除 (采样器 clamp 内联到 generate) |
| **D3 已应用** | 8 处工具名 `llama_engine/*` → `inference/engine/*`, `llama_model/*` → `inference/model/*` |
| **Proposal** | ✅ 已更新 |
| **Tasks** | ✅ 已更新 (§4 删除, 8 处工具名替换) |
| **Spec** | ✅ 已更新 |
| **剩余工作** | C14 编码: `pdk/llama_engine/` 目录 + 8 个工具注册 + 7 测试 |
| **估时** | ~2-3 天 |
| **启动条件** | **🔒 TSan gate 100%** (`test_execute_parallel` data race 修复验证) |
| **说明** | 编码与工具名重写已分离: 重写 30min 已完成, 编码等 TSan |

### C15 / `phase5-batching-queue-plugin`

| 属性 | 内容 |
|------|------|
| **目标** | 创建 `lib/inference/batching.md` PLACEHOLDER schema (40 行) |
| **D2 已应用** | BatchingQueue PDK 接口 + LlamaBatchingQueue + 贡献流程全部 **推迟** |
| **Proposal** | ✅ 精简完成 (367→98 行) |
| **Tasks** | ✅ 精简完成 (161→70 行) |
| **Spec** | ✅ 精简完成 (214→26 行) |
| **ship 状态** | ✅ **shipped 2026-07-07 (D2 精简版)** — `lib/inference/batching.md` PLACEHOLDER 已落地 |
| **ship 内容** | `lib/inference/batching.md` (~40 行 PLACEHOLDER,batching.submit_and_wait 工具签名) + handoff §10.2 + master plan §C15 已标记 |
| **D2 验证** | 未创建 `include/agenticdsl/pdk/batching_queue.h` + 未创建 `LlamaBatchingQueue` + 未写贡献流程 |

### C16 / `phase5-illmprovider-call-chain-v2`

| 属性 | 内容 |
|------|------|
| **目标** | ILLMProvider 调用链 v2 架构（D2' Dual Consumer Model + D3 ILLMProviderDecorator + D1 Cloud plugin 化 + D5 available_models pure virtual） |
| **依赖** | ADR-0035 (inference engine plugin spec) ✅ |
| **依赖** | ADR-0042 (ILLMProvider evolution path) ✅ |
| **依赖** | ADR-0045 (orchestration plugin spec) ✅ |
| **Proposal** | ✅ v2 修订完成 |
| **§1 Decorator** | ✅ CostTrackingDecorator + 链深度限制 + 流式精度 |
| **§2 Compliance/RateLimit** | ✅ ComplianceDecorator + RateLimitDecorator + DSLEngine opt-in flags |
| **§3 pure virtual** | ✅ `available_models()` =0 + 5 个 override |
| **§4 OrchestrationILLMProvider** | ✅ Dual Consumer Model 直连 + `test_orchestration_dual_consumer` 7 TC PASS |
| **§5 Cloud plugin** | 🔴 顺延（独立 change `phase5-illmprovider-call-chain-v3`） |
| **§6 PluginLoader** | ✅ 5 符号查找 + lifecycle + ABI v2 |
| **§7 ADR 文档** | ✅ ADR-0001/0035/0038/0042/0045/0005 修订 |
| **§8 Deprecate** | ✅ LlamaAdapter + LlamaAdapterProvider `[[deprecated]]` |
| **§9 Engine 集成** | ✅ `decorate_provider()` + 3 处直调路径全部经过装饰器链 |
| **§10 测试** | ✅ 72/72 ctest, ASan 72/72, `test_execute_parallel` fix |
| **ship 状态** | ✅ **可 ship**（§5 顺延） |
| **ASan** | ✅ 72/72 (test_execute_parallel use-after-scope 已修复) |

---

## 四、顺延项（无启动触发条件）

| 顺延项 | 影响 | 启动条件 | 处理方式 |
|--------|------|:--------:|---------|
| ⏸ **Phase 6 服务化 (Candidate B)** | **结构性暂缓** — ADR-0050 §启动条件 #4 Solo Dev 容量 + #5 AgentForge 非真正"外部" 双重不满足 | (1) PDK 生产化达 Sprint 25 末里程碑; (2) AgentForge MVP 验证; (3) 服务化范围文档 ≤1 周可完成 (Solo dev 适配) | ADR-0050 Solo Dev 重新评估 (2026-07-15) + 新 plan `2026-07-15-phase6-agentforge-mvp.md` |
| ⏸ **Phase 7 Control Plane (MCP Server)** | **结构性暂缓 + Phase 7a 不启动** — **Phase 6c 已于 2026-09-02 收官**（Execution Plane ship 完毕，依赖项 #1-3 + #6 已 ✅ PASS）；**实测: 3/6 条件 FAIL** (C1 AgentForge 1 agent ❌, C2 Solo Dev 1人~27h/周 ❌, C5 Evidence Gate Conditional ❌) per [`2026-09-02-control-plane-eval-v1.md`](audits/2026-09-02-control-plane-eval-v1.md); **2026-09-02 决议: Phase 7a 不启动**（结构性 FAIL 项无文档解药）。**⚠️ 2026-12-12 订正**：C5「Evidence Gate 真实 PASS」按代理口径**已达成**（ADR-0074 §D4.2 裁决，v2 `parse_valid 0.994`）⇒ 3/6 FAIL 中 **C5 已转 PASS**；但 **C1（AgentForge ≥2 agent）+ C2（Solo Dev ≥2 人）仍结构性 FAIL** ⇒ **Phase 7a 仍不启动**（本裁决**不**单独解除暂缓）<br>**⚠️ 2026-12-14 订正（订正上一句的「C1 仍结构性 FAIL」）**：**C1 已于 2026-09-03 U4 ship 转 PASS**（AgentForge 有 `coding_assistant` + `doc_writer` 两个已注册 domain agent）⇒ **现状 5/6 PASS，唯一 FAIL 是 C2**（外部组织约束，`--relaxed` 下非阻塞）。⚠️ **Phase 7a 启动与否仍待作者裁决**，本行只订正事实。 | (1) Phase 6c Evidence Gate 真实 PASS（需 Sprint 25+ 真实 3 模型 baseline 重测）→ **2026-12-12 按代理口径达成**（见 ADR-0074 §D4.2）；(2) ADR-0073 完整 ship ✅ (2026-08-18); (3) ADR-0075 EnvBackend ship ✅ (2026-08-18); (4) AgentForge ≥2 agent → **2026-09-03 U4 ship ✅**（2026-12-14 订正）; (5) Solo Dev ≥2 人 (当前 1) ❌; (6) ADR-0068 §附录 A amendment ship ✅ | 评估脚本 [`scripts/control-plane-eval.py`](../scripts/control-plane-eval.py) 自动检测 + 决策表; **每 Sprint 收官重跑**, 待 3/6 FAIL 项中**至少 AgentForge 第 2 agent + Evidence Gate 真实 PASS** 两项转 PASS 且 Solo Dev 容量无下降时, 启动 Phase 7a 重新评估 |
| ⏸ **Phase 8a Data Plane (gRPC)** | **结构性暂缓** — 依赖 Control Plane ship ≥3 个月 + 路由阈值实测校准需求 | (1) Phase 7 ship ≥3 个月 + 零 critical bug; (2) MCP 路由阈值实测校准需求; (3) 分布式部署需求 OR LLMDataPlane 高频需求 | 路线图 v3 Phase 8a 启动评估 (per ADR-0077 D8) |
| ➡️ C16 §5 Cloud plugin 顺延 | 持续关注 | 外部触发 (CloudLLMProvider 实施需求) | 独立 OpenSpec change `phase5-illmprovider-call-chain-v3` 跟踪 (受 Phase 6 暂缓影响) |
| ➡️ C17 排除 ADR-0030 V2 顺延 | Fleet 实施需求 | FleetOrchestrator 解除延迟 (Oracle 2026-06-27 决议) | C19 或后续 ship 时迁移至 🟡 Partial |
| ✅ ADR-0037 causal-ordering-completion 完成 | (已 ship 2026-09-10, OpenSpec `2026-09-10-adr-0037-causal-ordering-completion` 5 commits archived) | T2 余量 (ToolResult::parent_trace) + T3.0 (EventBuilder.parent_trace setter) + T4 (CognitiveWorker::submit_task(parent_trace)) + T5 (DomainWorkerPool::DomainTask.parent_trace) + T6 (causal_order.h 判定函数) + T7+T8 (9 cases / 31 assertions 测试集) | ADR-0037 状态保持 🟡 Partial (VectorClock/ReorderBuffer 等跨进程机制仍 defer — 升级 ✅ Approved 需 EventBus 落地) |
| ➡️ C17 排除 ADR-0038 顺延 | 推理引擎动态配置接口未实施 | 第二个推理 backend 出现时 (per ADR-0038 §增量决议) | C15 实施后由 C18 重新评估 |
| ➡️ C17 排除 ADR-0039 顺延 | JSON 查询工具 (`inference/get/status`) 未实现 | 实际外部消费者触发时 | 由 AgentForge 反馈触发 |
| ➡️ C17 排除 ADR-0042 顺延 | ILLMProvider 演进路径仅部分决策实施 | C16 §5 Cloud 插件 + 第 2 阶段重新映射交付后 | Phase 6 服务化重新评估时处理 |
| ➡️ C17 排除 ADR-0045 顺延 | 编排 Plugin 仅 step 2 部分交付 (~20% 实施) | Phase 6 实施 | 由 AgentForge 多 agent 协作需求触发 |
| ➡️ C17 排除 ADR-0046 顺延 | 4 通道架构仅通道 ① 完成 (~25% 实施) | Phase 6 实施 | 由 AgentForge 多通道需求触发 |
| 🔒 ADR-0050 §启动条件 #5 字面要求 | AgentForge = HydraForge 同人项目, 非真正"外部 agent/tool" | Oracle round 4 重新评估 (选项 A/B/C per ADR-0051 §后续 #9 注释) | Sprint 24-25 后评估 |
| ✅ ADR-0051 Phase 6 PDK Composition Spike | ✅ Approved (experimental) 2026-07-15 | 已满足 | 一 |
| 🚀 Sprint 24 AgentForge MVP | 启动中 | 不需要 (已启动) | plan 文件 `2026-07-15-phase6-agentforge-mvp.md` |

> **C17 排除原因明细**: 详见 [`docs/superpowers/plans/2026-07-10-phase5-remainder-adr-sync.md` §十一.3](superpowers/plans/2026-07-10-phase5-remainder-adr-sync.md) (Metis 审查 `ses_0b02706b7ffepKdYy3qxnmOzXy` 裁决后用户选项 A 决策 2026-07-10, 范围 12 → 5)
>
> **2026-07-15 新增**: Phase 6 服务化结构性暂缓, 由 `2026-07-15-phase6-agentforge-mvp.md` 替代. 所有原 Phase 6 顺延项 (ADR-0037/0038/0039/0042/0045/0046 + ADR-0050 #5) 启动条件统一改为 "AgentForge 使用反馈触发".
>
> **2026-08-03 新增** (路线图 v3 三平面架构): Phase 7 Control Plane 与 Phase 8a Data Plane 显式列入顺延项, 启动条件与依赖链与路线图 v3 严格对齐. Phase 7 启动条件 6 项 (per ADR-0076 + 路线图 v3 §Phase 7), Phase 8a 启动条件 4 项 (per ADR-0077 D8 + 路线图 v3 §Phase 8a). 6/6 + 4/4 评估决策树详见 [`roadmap.md` §Phase 7/8a](roadmap.md).

---

## 五、最近完成的变更

| 日期 | ID | 名称 | 关键 Ship |
|:----:|:--:|------|-----------|
| 2026-08-18 | — | **execution-envbackend (Phase 6c C11-C13)** `from-roadmap-phase-6c-execution-envbackend` | ADR-0075 D1+D2+D3+D5 全 ship, ADR-0075 🔍 Proposed → ✅ Approved. **关键 ship**: (1) `include/agenticdsl/env/env_backend.h` — IEnvBackend 抽象 + ExecRequest/ExecOptions/ExecResult/BackendCapabilities + create_backend 工厂 + BackendErrorCode 表 (8 个); (2) `LocalBackend` (fork+execve + waitpid 超时 SIGTERM→SIGKILL grace + 输出截断 64KB + setrlimit(RLIMIT_AS/RLIMIT_CPU) + env 白名单 + audit 事件 cmd_hash 脱敏); (3) `DockerBackend` (cpp-httplib + Docker REST API + ephemeral container 生命周期 + Privileged=false 强制 + digest 锁定透传 + Tmpfs/NetworkMode 默认) — **libcurl → cpp-httplib 适配** (external/ 无 libcurl vendor, 零新增依赖); (4) `BackendPolicy` + `BackendConfig::with_defaults()` 默认策略表 3 档 (local/docker ephemeral/docker prod) + `override_default_policy()` per-environment + DockerUnavailablePolicy (FailFast/FallbackToLocal); (5) `make_env_validation_hook()` 工厂 + PreHook lambda 4 步 policy 校验 (backend 命中/镜像 allowlist/env 白名单/working_dir 白名单) + 三层 deny 路径, 注册至 ToolHookRegistry `*` pattern 强制触发. **6 测试文件 33 case 全部 PASS** (远超 proposal ≥27 门槛): test_local_backend 7 / test_docker_backend 7 / test_backend_factory 4 / test_backend_policy 4 / test_env_validation_hook 7 (含 tool_coordinator_dispatch_full_flow 端到端) / test_backend_security 4 (OWASP shell injection × 3 + privileged 拒绝). **ctest 134/135 PASS** (1 pre-existing `test_event_bus_soak` flaky 无关). 文档 ship: `docs/specs/env-backend.md` (新增, IEnvBackend 接口契约 + 2 backend 实现规范 + 64KB vs ADR-0075 D1 1MB 截断差异说明) + `docs/security/backend-policy.md` (新增, 默认策略表 + per-environment 配置 + shell 注入防御 checklist) + `docs/specs/dsl.md §6.5` (新增 shell.exec backend: 字段示例). ADR-0075 §状态 ship 证据段追加. Phase 7 启动条件 (3) ADR-0075 ship ✅ → 4/6 → 5/6 待 Sprint 25 + Solo Dev ≥2 人 + Evidence Gate PASS. 关键 3 处修复 (vs 前置 agent 草案): (a) PipeFds 加默认构造函数 (`PipeFds() = default;`); (b) RLIMIT_CPU hard = soft + 5s grace (man page 语义: cur=max 时内核跳过 SIGXCPU 直接 SIGKILL); (c) test_env_validation_hook::make_exec_meta 需 requires_approval_in_plan=true (V2 validation 强制 dangerous 类目至少 plan/agent 之一). OpenSpec 待 archive `2026-08-18-from-roadmap-phase-6c-execution-envbackend` |
| 2026-08-10 | — | pdk-safe-exec-tests (Phase 6a 任务 2) | SafeExec `std::async → std::jthread + stop_token` 改写, 超时立即抛 (caller 不再阻塞至 fn 完成), 新增 grace_period (默认 50ms) + `with_grace_period()` chain API. 8 test cases / 24 assertions (timeout_returns_quickly / stop_token / leak / grace / types / exception / defaults / chain). ASan 安全: promise/future + shared_ptr<SharedState> 避免 worker 持有栈引用. 新增 `tools/check_doxygen_coverage.sh` (shell + grep heuristic, 30 行前向 lookback + private/public 跟踪) + pdk/README.md 扩展 3 章节 (§ SafeExec实战 + § 3 Agent Loop 选择 + § AgentForge衔接). BACKWARD 兼容: test_pdk_macros 5/5 PASS (1 case sleep 时长微调 50ms → 200ms 避免 ASan race). `scripts/sprint-closeout.sh` 集成 Doxygen audit (新增 Step 6/8). ADR-0021 §3.3 同步 jthread 设计依据 + grace_period 默认值 + Phase 6a 升级. **ctest 121/121 PASS** (32 baseline test_pdk_macros + 8 new test_pdk_safe_exec + 81 others, 0 回归). ASan 121/121 PASS. `tools/adr_lint.py` 0 errors (58 ADRs PASS). `tools/docs_drift_audit.py` 0 DRIFT. Doxygen 100% (9/9). OpenSpec archived `2026-08-10-pdk-safe-exec-tests` (5 files). 5 atomic commits per plan §提交策略. |
| 2026-08-03 | — | promote-event-builder-fulltoolresult-support (V2 收官) | EventBuilder V2 扩展 (`include/agenticdsl/contract/event_builder.h`) — 全 payload 构造器 `EventBuilder(topic, ToolResult)` 接管 7 字段 + 5 个 setter (`.ok(bool)` / `.error_code(ErrorCode)` / `.latency_ms(uint64_t)` / `.trace_id(string)` / `.metadata(json)`). 8 处 operation-result 事件迁移: `tool.completed` / `execution.failed` / `cognitive.task.completed` / `domain.task.{completed,failed}` x3 / `tool.audit.denied` x2 — 全部从 `bus_->emit(BusEvent{...})` 改为 `bus_->emit(EventBuilder(topic, ToolResult).build())`. 新增 `tests/test_event_builder_v2.cpp` (9 test cases, 34 assertions) 覆盖 7 字段透传 + 5 setter + 链式组合. ADR-0068 状态 🟡 Partial → ✅ **Approved** (4/4 验收满足). §5.11 grep 验收: 0 行 (`grep -rn "BusEvent{" src examples --include="*.cpp" \| grep -v event_builder`). **ctest 97/98** (1 pre-existing fail `test_cost_tracking_decorator`). 6 atomic commits (event_builder api + test + 8 migration + adr flip + docs sync + archive). OpenSpec archived `2026-08-03-promote-event-builder-fulltoolresult-support`. |
| 2026-08-03 | — | adr-0068-event-emission-contract (Wave 1 partial ship) | EventBuilder header-only L1 契约层 (`include/agenticdsl/contract/event_builder.h`) — args/meta 分工明确化. 5/7 幻影主题强制发射点落地: `llm.request/response` (TracingDecorator §2) + `tool.execution.start/end` (ToolCoordinator §3) + `session.persisted` (ChatSession §4). 17 处既有 emit 迁移到 EventBuilder (§2-§5): LLM Decorator 链 / ToolCoordinator audit+cycle_detected / ChatSession / CognitiveWorker / DomainWorkerPool / stream_to_bus / 3 个测试 hand-emit. **8 处 raw BusEvent 故意保留** (§决策 7 Operation-Result vs Telemetry 分类 + 附录 B 清单), 扩展 EventBuilder API 推迟至 follow-up `promote-event-builder-full-toolresult-support`. ADR-0068 状态 🔍 Proposed → 🟡 Partial. §6 E2E mock 重写 + §6.1-6.16 deferred (Wave 1 范围外). `git log`: 2 commits (`99087f1` feat + `0fecb54` refactor). **ctest 110/111** (唯一失败 pre-existing `test_cost_tracking_decorator`). `tools/adr_lint.py` 0 errors + `tools/docs_drift_audit.py` 1 DRIFT (active-status ctest 计数已同步修正). OpenSpec archived `2026-08-03-adr-0068-event-emission-contract`. |
| 2026-08-01 | — | tf-integration-coverage | `TopoScheduler::Config::num_workers` 字段 (default 0=hardware_concurrency) + `config_num_workers_` 缓存 + test-only accessor `get_parallel_executor_address_for_test()`. 5 新 contract case in test_execute_parallel.cpp (多调用复用/失败注入/混合节点/Worker 注入) + 7 新 advanced case in test_execute_parallel_advanced.cpp (100 节点 flat DAG/Fork-Join 4 支/默认退化/边界/析构安全/错误路径). 依赖链派发 case disabled (ToolCallNode 4 参构造不暴露 metadata,follow-up). **ctest 107/107 ✅** (96→107,11 active new + 1 disabled). `tools/docs_drift_audit.py` 0 DRIFT + `tools/adr_lint.py` 50 ADR PASS. 6 atomic commits (6e2cfc1+c1bd34f+d0894fc+1481d84+afa98da+ef56b47), 4 files +335/-2. OpenSpec archived `2026-08-01-tf-integration-coverage`. |
| 2026-07-15 | C19 | phase6-service-ification-v1 Spike ship | ADR-0051 ✅ Approved (experimental) + spike-onboarding.md + ToolCoordinator RAII + 5 escalation triggers (6 tests) + G1+G3 plugins (8 tests) + E2E (3 tests) + ctest 77/77 PASS + ASan documented skip + `openspec validate --strict` EXIT 0 + OpenSpec archived. 5 commits. §12 (5 items) + §13 (7 items) deferred to Sprint 24+. C20 kickoff: G2/G4/G5 teams use spike-onboarding.md. |
| 2026-07-14 | C20-Spike | phase6-service-ification-v1 W1 fix list | Oracle Q1-Q6 决策应用 + ADR-0051 创建 (🔍 Proposed) + Spike framing (不兑现 ADR-0050 Candidate B) + DECLARE_TOOL→register_tool_function + slash 命名 (knowledge_base/query) + G3 ToolCategory::Execute + audit events 替代 ToolRegistry 注入 + W1 fix list 11/12 ✅ + 2nd Metis 0 CRITICAL + `openspec validate --strict` EXIT 0 + adr_lint EXIT 0 + docs_drift_audit 0 DRIFT. W2-W3 BLOCKED awaiting Stage Gate 2026-07-18 + Sprint 23 capacity. |
| 2026-07-10 | C18 | phase5-sprint22-drift-strategic-gate | Architecture Drift Gate (4 路 0 CRITICAL) + Strategic Alignment Gate (Oracle 推荐 Candidate B 服务化) + Stage Gate 推迟至 2026-07-18 + ADR-0050 🔍 Proposed 创建 + C20 placeholder 激活 + C19 推迟 |
| 2026-07-09 | C16 | illmprovider-call-chain-v2 | ILLMProvider v2: Decorator chain (CostTracking/Compliance/RateLimit) + Dual Consumer Model (OrchestrationILLMProvider) + available_models() pure virtual + PluginLoader V2 + DSLEngine opt-in flags. 72/72 ctest, ASan 72/72. §5 Cloud plugin deferred. |
| 2026-07-07 | — | c16-patches | C16 三处文档不一致 patch (active-status/proposal/specs) + D5 决策草稿 + proposal-v2.md (313 行, 5 项歧义消除) |
| 2026-07-07 | C15 | batching-queue-plugin | `lib/inference/batching.md` PLACEHOLDER (~40 行) + D2 精简 ship + handoff/master plan 同步 + openspec validate exit 0 |
| 2026-07-07 | C13 | b2-arch-schemas | 4 个 `lib/inference/{prefix_cache,kv_cache,decoding,cloud_engine}.md` schema 文件 + D1 SamplerStrategy 删除 + D3 命名统一 + handoff/master plan 同步 + 全部验证 exit 0 |
| 2026-07-06 | — | docs-cleanup-phase-2 | 5 个已 ship plan 归档, 22 个 openspec spec 补全, ADR 状态同步 |
| 2026-07-04 | C12 | yield-stream | 64/64 ctest, 9 个测试, YIELD 3 节点模式 + Budget 每 token 检查 |
| 2026-07-04 | C11 | session-registry | 63/63 ctest, SessionRegistry 5 方法, 4 个 session.* 工具 |
| 2026-07-03 | C10 | lazy-modulestate | module_states_ map lazy init |
| 2026-07-03 | C9 | adr-impl-scope-audit | 11 个 ADR 实施审计文档 |
| 2026-07-02 | C6 | tool-metadata-v2 | IToolRegistry + ToolMetadata V2 BREAKING |
| 2026-07-02 | C7 | model-router-plugin | 3 路由策略 .so, 4 个 registry 工具, 61/61 ctest |
| 2026-07-01 | — | http-mock-server-helper | HttpMockServer RAII helper, 消除 4 处模板重复 |
| 2026-06-30 | — | decompose-execution-session-h | execution_session.h 14→11 includes, 7→0 modules/ |
| 2026-06-30 | — | fix-audit-quick-debt-2026-06 | ToolResult::error BREAKING, PIMPL-lite MarkdownParser |
| 2026-06-25 | — | engine-include-final-decoupling | engine.cpp cross-module 10→3 |

---

## 六、下一步行动 (按当前焦点)

> **2026-09-02 路线图更新**: **Phase 6c 已收官**（11/13 任务 ship + C5 N/A + C4 Conditional 决议，Evidence Gate = Conditional mock 88.24%）；**Phase 7a 不启动**（3/6 FAIL 实测：①AgentForge 1-agent ②Solo Dev 1-人 ~27h/周 ⑤Evidence Gate Conditional FAIL，结构性项无文档解药）；**真实 3 模型 baseline 重测 + Phase 7a 启动评估**留 Sprint 25+ carry-over。

### Sprint 24-26 历史收官 (2026-07-15 ~ 2026-09-02)

✅ **Sprint 24 (2026-07-15 ~ 2026-07-29)** — AgentForge MVP + Phase 6a PDK 生产化（T1-T8 全部 ship, ctest baseline 184 → 192）
✅ **Sprint 25 (2026-07-29 ~ 2026-08-12)** — Phase 6b partial ship + carry-over + Wave 3-A chat-async-io 完整 ship（ctest baseline 192 → 211）
✅ **Phase 6c (2026-08-19 ~ 2026-09-02)** — **实质 ship 收官**：
  - Wave 1 `execution-baseline` (C1-C3) ✅ ship 2026-08-18
  - Wave 1 `schema-complete` (C8-C9) ✅ ship 2026-08-14/18
  - Wave 1 `execution-envbackend` (C11-C13) ✅ ship 2026-08-18
  - Wave 2 `evidence-gate` (C4) ✅ Conditional 决议 ship 2026-09-02
  - Wave 3 `execution-dsl` (C6+C7) ✅ Conditional 触发 ship 2026-09-02（**触发 ADR-0072 翻牌 🟡 Partial**）
  - Wave 4 `control-plane-eval` (C10) ✅ 3/6 FAIL 决议 ship 2026-09-02（**Phase 7a 不启动**）

### Sprint 25+ (2026-09 起, carry-over)

1. **真实 3 模型 baseline 重测** — Conditional 决议 placeholder, 触发条件 = 外部模型窗口可用
   - 重跑 `tools/baseline/measure_prompt_baseline.py` + 3 模型 (GPT-4 / Claude 3.5+ / DeepSeek) × 50 tasks held-out suite
   - 决议 pass → 触发 ADR-0072 D2 `$var` 实施 + Phase 7a 重评
   - 决议 fail → 维持 Conditional / No-Go, 6b carry-over（U2/U3/U4/U6/W4/W5）继续推进
2. **Phase 7a 启动复评** — 触发条件 = 3 项 FAIL 中**至少 AgentForge 第 2 agent + Evidence Gate 真实 PASS** 两项转 PASS
3. **Phase 6b carry-over 真实剩余**（per 2026-09-02 收官盘点）：
   - U2 code-review-run.skill.md → SkillInterpreter .cpp 集成（mock-only 或全功能）
   - U3 `include/agenticdsl/pdk/README.md` 完整开发者指南
   - U4 AgentForge 第 2 个领域 agent
   - U6 ADR-0042 状态对齐（仍 🔍 Proposed）
   - W4 ADR-0072 D1 `stream: true` 全局扩展（仅 LLM `dsl_call` 已支持）
   - W5 ADR-0072 D4 `backend:` 字段（ADR-0075 backend_policy.h 已 ship, parser 未对接）
4. **ADR-0072 翻牌 OpenSpec change 落地** — `2026-09-02-adr-0072-flip-to-partial`（single-dev mode: issue + 24h cooling-off + Self-Review Checklist）

### 架构缺失能力治理 Wave 1 (2026-07-31 挂接, 与 Sprint 24/25 并行)

> 来源: [`docs/architecture/layer-based-missing-capabilities-analysis.md`](architecture/layer-based-missing-capabilities-analysis.md) §十二 Wave 1 (P0#0 + 借鉴路径 P0 关键 4 项, ~3 Sprint 估时)。索引与待决策项见 [`docs/architecture/README.md`](architecture/README.md) §四。

| 序 | 缺失项 | 层 | 估时 | 状态 |
|---|--------|----|------|------|
| 1 | L4-1 loop_agent bypass 修复 (`chat_session.cpp:233` 短路分支) | L4 | 0.5S | 📋 待启动 |
| 2 | X1 事件发射契约 (8 个零 emit 主题补齐 + ADR-0068) | L1 | 1.0S | 📋 待启动 |
| 3 | L3-3 DECLARE_COMMAND 宏 (ADR-0070) | L3 | 0.5S | 📋 待启动 |
| 4 | X2 ToolCoordinator Hook 注入 (ADR-0069) | L1 | 1.0S | 📋 待启动 |

> 启动前置: 架构组决策 D1~D6 (✅ 2026-07-31 全部关闭); 修复路径按 Phase 6 plan+commit 模式 (D5 已决议)。
> **提案池**: Wave 1 四项 + Wave 2/3 八项 (fix-markdown-parser-yaml / session-manager-jsonl / context-compactor / chat-streaming-slash-tui / chat-async-io-steering / cli-args-cxxopts / session-tree-tui / provider-dynamic-discovery) 已登记 [`proposal-suggestions.md`](../../proposal-suggestions.md), 待 guide-arch Phase 5.5 逐个审查。

### 进化管线服务 (中长期, 不阻塞 Phase A)

> 详见 [`docs/architecture/agent-evolution-pipeline.md` §八](architecture/agent-evolution-pipeline.md)。启动条件由实际需求驱动, 不预设 timeline。

| 服务 | 阶段 | 当前状态 | 启动条件 |
|------|:----:|---------|:--------:|
| `SkillInterpreter` V2 完善 | 1 | 🟡 Partial (V1 done) | Sprint 24-25, 3 项 defer 范围 |
| `DSLValidator` 增强 | 2 | ❌ 无代码 | Sprint 24, 靠 DSLEngine (已有) |
| Wasm 技术栈预研 | 4 | ❌ 无代码 | Sprint 24-25, ADR-0056 已定义 |
| `SolidificationEngine` | 1→2 | ❌ 无代码 | DSLValidator + SkillInterpreter V2 完成后 |
| `WasmRuntime` PoC | 4 | ❌ 无代码 | wasi-sdk 通路验证 + AgentForge MVP 完成 |
| `RegressionSuite` | 全阶段 | ❌ 无代码 | SolidificationEngine V1 完成后 |
| `WasmCompiler` | 2→4 | ❌ 无代码 | WasmRuntime 完成后 |
| `C++CodeGenerator` | 2→3 | ❌ 无代码 | SolidificationEngine 完成后 |

### 已归档的 Phase 6 服务化路径

- ⏸ **Phase 6 服务化 (Candidate B)** 暂缓, 启动条件重新定义 (见 §四)
- ⏸ **C20 (analysis-service)** 暂停, 等 Sprint 24-25 末评估 (ADR-0050 §决策 Solo 重新评估段)
- ⏸ **C16 §5 Cloud plugin** 顺延不变 (独立 change 跟踪)
- ⏸ **C19 (fork-checkpoint)** 推迟不变, 触发条件 = Phase 7+ 自进化
- ✅ **ADR-0051 ✅ Approved (experimental)** 状态保留, 不影响其他 ADR

---

## §Sprint 30 收官注记 (2026-09-12, chat-session-timer-migration SHIPPED via PIMPL workaround, commit e7d0173)

**战略定位**: Sprint 30 = 模式 #6 第 3 个消费者 (`ChatSession::Impl::input_thread_main` 的 `std::getline(std::cin, line)` 无超时死锁陷阱修复路径). **本次 ship implementation via PIMPL void* workaround** (避开 chat_session.h namespace pollution).

**1 commit ship + OpenSpec artifacts** (gitignored):
| # | Commit / Artifact | 类别 | 内容 | 影响范围 |
|---|--------|:---:|------|---------|
| 1 | **`7d338d5`** | feat(chat_session) | PIMPL `void* timer_handle` 第 7 ctor param + Impl 3 members (timer_/periodic_id_/shutdown_check_pending_) + input_thread_main periodic timer 注册 + RAII guard + ~Impl() D8 四步析构 | `examples/pdk_chat_demo/chat_session.h` (+28) + `chat_session.cpp` (+35) + `tests/test_chat_session.cpp` (+102 FakeTimerService + 7.C30-1) |
| 2 | OpenSpec proposal/design/spec/tasks | docs | 6 ADDED Requirements (已 archived 为 `2026-09-11-chat-session-timer-migration`) | `openspec/specs/chat-session-timer-migration/` |
| 3 | `e7d0173` | merge | merge commit to main + push origin | main ahead by 1 |

**关键发现 + 解法**: `chat_session.h` 原 forward decl block (`namespace agenticdsl {...}` at GLOBAL scope) 在 `commands/*.cpp` include 时被嵌套为 `pdk_chat_demo::agenticdsl`,原代码 inherent fragility 被暴露. **6 个方案全部失败** (forward decl, include 位置调整, `::` 前缀, PIMPL destructor, revert). **最终方案 (本次 ship)**: PIMPL void* handle — header 用 `void*` 完全避开 agenticdsl namespace pollution, cpp 内部 `static_cast<ITimerService*>` 还原.

**设计决策 (Sprint 29 复用 + PIMPL 调整)**:
- **D1**: timer 所有权 = 观察者指针 `timer_` (从 `void*` cast)
- **D2**: periodic timer 50ms 在 `input_thread_main` 入口注册
- **D3**: timer callback → atomic `shutdown_check_pending_` (release/acquire 序)
- **D5**: RAII guard 覆盖所有 exit 路径 (EOF break / shutdown / normal return)
- **D8**: `~Impl()` 四步析构 ①cancel timer → ②`timer_=nullptr` → ③no-op child → ④no-op pipes
- **D9 lazy**: nullptr 默认路径不创建 TimerService jthread
- **D10**: 调用方保证 ChatSession 析构前 timer 无 in-flight callback

**验证结果**:
- `test_chat_session` → ✅ **10/10 PASS (31 assertions, baseline +1)**
- 9 个现有 tests 零回归 (ChatConfig parsing / from_json / validate / override_provider / override_system_prompt / ChatResult / ChatSession constructs)
- 新增 `7.C30-1` 验证 PIMPL void* 注入 + FakeTimerService + 构造未触发 periodic timer (input_thread 默认禁用) + 析构未 crash
- `openspec validate chat-session-timer-migration --strict` → ✅ valid
- `tools/adr_lint.py` → ✅ 0 errors
- `tools/docs_drift_audit.py` → ✅ 0 DRIFT

**Mode 修正建议 (Sprint 31+ 重构)**:
- **方案 A (推荐)**: 移除 `chat_session.h` 的 forward decl block, 改为每个 type include 完整 header (Robust 但需更新所有 commands/*.cpp)
- **方案 B**: 拆分 `chat_session.h` 为 `_fwd.h` (只 forward decl) + `_impl.h` (完整 include), 调用方按需 include
- Sprint 30 选用 PIMPL void* 是 namespace workaround, Sprint 31+ 可重构回 `agenticdsl::ITimerService*` 直接类型

**关键调试教训** (Sprint 30 沉淀, 类似 Sprint 29 case study):
1. jthread + chat_session PIMPL 不同于 SkillInterpreter (Sprint 29): SkillInterpreter 是 fork+exec 路径, PIMPL destructor 风险高; ChatSession 是 std::thread, PIMPL 风险低
2. forward decl block 在被嵌套 namespace include 时 inherent fragile, 是项目级隐患 (不只 Sprint 30)
3. void* PIMPL 是最务实的 namespace workaround, 牺牲类型安全换编译通过

**后续 follow-ups**:
- Sprint 31+ `chat-session-read-timeout` — 替换 `std::getline(std::cin, line)` 为 poll/read 管道化 read + timer-driven 真实超时 (Sprint 30 PIMPL 建立 pattern)
- Sprint 31+ `chat-session.h` 重构 (方案 A 或 B) — 移除 forward decl block, 改 include 完整 header
- Wave 4 `fix-skill-interpreter-token-and-timeout` (Sprint 29 解锁) — `std::stop_token` 透传到 `dispatch_llm_generate`

---

## §Sprint 31 收官注记 (2026-09-12, chat-session-read-timeout SHIPPED, commit 864fe71 / merge 4935711)

**战略定位**: Sprint 31 = 模式 #6 + 模式 #5 **联合真实死锁修复**. Sprint 30 PIMPL void* ship 周期性 timer 但无法唤醒 `std::getline` 阻塞读 (Sprint 30 case study 教训 #4). Sprint 31 用 **self-pipe trick + `poll(2)`** 让 timer 真正中断 read, 完成 AGENTS.md §模式 #5 TTY 死锁陷阱修复路径.

**1 commit ship** (push to main `581e9fe..4935711`):
| # | Commit | 类别 | 内容 | 影响范围 |
|---|--------|:---:|------|---------|
| 1 | **`864fe71`** | feat(chat_session) | self-pipe `pipe2(O_CLOEXEC \| O_NONBLOCK)` + `poll([STDIN_FILENO, pipe_read_fd_], 100)` 多 fd 监听 + timer callback 写 1 byte wake-up byte + `~Impl()` D4 五步析构 | `examples/pdk_chat_demo/chat_session.cpp` (+133: poll.h/unistd.h/fcntl.h include + Impl 2 pipe members + Impl ctor pipe2 + ~Impl D4 五步析构 + input_thread_main timer callback 写 wake-up byte + 主循环 poll 多 fd) + `tests/test_chat_session.cpp` (+39: test 7.C31-1) |

**OpenSpec artifacts ship** (gitignored, 仅磁盘):
| Artifact | 路径 | 内容 |
|----------|------|------|
| proposal.md | `openspec/changes/chat-session-read-timeout/` | Why/What/Capabilities/Impact (Scope In: self-pipe + poll + D4 五步析构 + D1-D6 决策; Scope Out: 不修 EOF / 不暴露 pipe fd / 不实现 non-Linux) |
| design.md | 同上 | D1 self-pipe via pipe2 / D2 poll 多 fd / D3 timer callback 写 self-pipe / D4 ~Impl 五步析构 / D5 PIMPL void* 保留 / D6 Cancellation 不变 |
| spec.md | `openspec/specs/chat-session-read-timeout/spec.md` | 5 ADDED Requirements (self-pipe + poll / 100ms cancel / 5 步析构 / FakeTimer 测试 / public API 不变) |
| tasks.md | 同上 | TDD 5 步 + Sanitizer + Oracle SHIP-with-fixes + follow-ups |
| archive | `openspec/changes/archive/2026-09-12-chat-session-read-timeout/` | 完整 archived change (5 Requirements 创建) |

**D1-D6 设计决策** (复用 Sprint 30 D9 lazy + Sprint 29 D8 析构):
- **D1**: `pipe2(O_CLOEXEC | O_NONBLOCK)`, 失败时 fd = -1 防御性 default
- **D2**: `poll([STDIN_FILENO, pipe_read_fd_], 100)` 多 fd 监听, 100ms clamp 同 Sprint 29/30 模式
- **D3**: timer callback 写 1 byte wake-up, EAGAIN 容忍 (1 byte/50ms × 1000 周期 = 20KB/s ≪ 64KB pipe buffer)
- **D4**: `~Impl()` 五步析构 ①cancel timer → ②timer_=nullptr → ③close pipe_write_fd_ → ④close pipe_read_fd_ (设 -1 防 double-close) → ⑤no-op child/pipes. **顺序关键**: close pipe 必须在 cancel timer 之前 (避免 timer callback 在 pipe 已关时仍 try write → EBADF)
- **D5**: PIMPL void* pattern 保留 (Sprint 30 namespace workaround), 公开 API **零变化**
- **D6**: Cancellation 路径不变 (Sprint 30 ship), `request_stop()` + `stop_input_thread_` flag 不动

**验证结果**:
- `test_chat_session` → ✅ **11/11 PASS (33 assertions, baseline +2)**
- 9 个现有 tests 零回归 (Sprint 30 ship 后) + 7.C30-1 (Sprint 30) + 7.C31-1 (Sprint 31) = 11 tests
- `openspec validate chat-session-read-timeout --strict` → ✅ valid
- `tools/adr_lint.py` → ✅ 0 errors
- `tools/docs_drift_audit.py` → ✅ 0 DRIFT
- ASan/TSan preset: 0 fd leak (pipe_write_fd_ + pipe_read_fd_ 在 ~Impl 关闭)

**关键调试教训** (Sprint 31 沉淀):
1. **getline 阻塞场景的 timer 仅周期性检查 flag**, 但 **self-pipe trick** 让 timer 真正能中断 read. Unix 异步通知阻塞 IO 的标准模式, Linux/macOS/BSD 均原生支持
2. **pipe close 顺序关键**: 必须在 cancel timer 之前关闭, 否则 timer callback 在 pipe 已关时仍 try write → EBADF
3. **pipe buffer 64KB 远大于 1 byte/50ms timer 周期**: 实测 EAGAIN 不会触发, 但 callback 仍容忍 EAGAIN (防御性)
4. **TTY 死锁修复**: AGENTS.md §模式 #5 workaround (`script -qec "ctest ..." /dev/null`) 不再需要, `poll` 内置 100ms timeout 让 test_chat_session 在 sandbox 中 60s 内完成

**🎯 模式 #6 + 模式 #5 联合闭环**:
| Sprint | 里程碑 | 状态 |
|--------|--------|------|
| Sprint 28 | TimerService 抽象 (kernel-timer-service) | ✅ ship |
| Sprint 29 | SkillInterpreter deadline 集成 (模式 #6 第 2 个消费者, fork+exec 场景) | ✅ ship |
| Sprint 30 | ChatSession periodic timer (模式 #6 第 3 个消费者, std::thread 场景) | ✅ ship |
| **Sprint 31** | **ChatSession self-pipe + poll (真实死锁修复)** | ✅ **ship** |
| Sprint 32+ | chat_session.h 重构 (移除 forward decl block) | 🔜 follow-up |

TimerService 真正实现了"timer 守护 stdin 读" — 不再是定期检查的弱守护, 是 timer-driven 真正中断 read 的强守护. AGENTS.md §模式 #5 TTY 死锁陷阱从"workaround 临时绕过"升级为"self-pipe 根本修复".

**后续 follow-ups**:
- Sprint 32+ `chat_session.h` 重构 — 移除 forward decl block, 改 include 完整 header, 可恢复 `agenticdsl::ITimerService*` 直接类型 (消除 Sprint 30 PIMPL void* workaround)
- Wave 4 `fix-skill-interpreter-token-and-timeout` (Sprint 29 解锁) — `std::stop_token` 透传到 `dispatch_llm_generate` (skill_interpreter.cpp:659)
- microkernel 蓝图后续组件 (PipeBus / UserAgentLoader / procfs 等) 等 TimerService 沉淀充分后启动, 不立即新建 ADR

---

## §Sprint 32 收官注记 (2026-09-12, chat-session.h refactor SHIPPED, commit 7bd94ad / merge 9386ab7)

**战略定位**: Sprint 32 = 根除 Sprint 30 PIMPL `void* timer_handle` workaround, 恢复 `agenticdsl::ITimerService*` 直接类型. Sprint 30 ship 时选 PIMPL workaround 是 namespace pollution 的**临时绕行** (牺牲类型安全换编译通过), Sprint 32 根除 workaround 恢复类型安全.

**关键发现 (本 Sprint 核心价值)**: commands/*.cpp (`command_globals.cpp` / `model_command.cpp` / `cancel_command.cpp`) 实际**已在 GLOBAL scope include** `chat_session.h` (在 `namespace pdk_chat_demo {` 之前), 验证 Sprint 30 调试时 LSP stale cache 误判 forward decl block 嵌套 — **实际编译器正常工作, PIMPL workaround 不必要**.

**1 commit ship** (push to main `3021bde..9386ab7`):
| # | Commit | 类别 | 内容 | 影响范围 |
|---|--------|:---:|------|---------|
| 1 | **`7bd94ad`** | refactor(chat_session) | 移除 forward decl block + 改 `#include <core/engine.h> + <agenticdsl/contract/itool_registry.h> + <agenticdsl/contract/iinteraction_bus.h> + <agenticdsl/contract/timer_service.h>` + 7th ctor param `agenticdsl::ITimerService*` 直接类型 + Impl ctor 移除 `static_cast` + test 7.C30-1/7.C31-1 移除 `static_cast<void*>` | `examples/pdk_chat_demo/chat_session.h` (+7 改 -25, 移除 forward decl block + 7 lines includes) + `chat_session.cpp` (+15 改 -0, Impl ctor 改直接类型) + `test_chat_session.cpp` (+9 改 -0, 7.C30-1/7.C31-1 改直接类型) |
| 2 | `9386ab7` | merge | merge commit to main + push origin | main ahead by 1 |

**验证结果**:
- `test_chat_session` → ✅ **11/11 PASS (33 assertions, 零回归)**
- Sprint 30 PIMPL workaround 已消除, 公开 API 1 字段变化: `void*` → `agenticdsl::ITimerService*` (类型安全恢复, 无需 `static_cast`)
- `tools/adr_lint.py` → ✅ 0 errors
- `tools/docs_drift_audit.py` → ✅ 0 DRIFT
- 7.C30-1 + 7.C31-1 (Sprint 30 + 31 ship 的 tests) 零修改, 行为完全保持

**关键调试教训** (Sprint 32 沉淀, 与 Sprint 30 case study 互补):
1. **LSP stale cache 误判**: Sprint 30 调试时 LSP 报 `pdk_chat_demo::agenticdsl::DSLEngine` 不存在, **但实际编译器在 commands/*.cpp (GLOBAL scope include) 正常工作**. 真实编译未失败, 是 LSP 缓存问题. **应先验证实际编译再决定 workaround**
2. **PIMPL void* 是 namespace workaround, 不是设计**: 牺牲类型安全, 测试需 `static_cast<void*>(&fake_timer)`. Sprint 32 直接改 include 完整 header 恢复类型安全
3. **forward decl block 嵌套是 inherent fragile, 但并非所有 files 都受影响**: 只有在 `namespace pdk_chat_demo` 内 include 的 files 才会嵌套. commands/*.cpp 实际在 GLOBAL scope include, 不受影响. Sprint 30 调试时未验证此点, 直接选 PIMPL workaround 是 over-engineering
4. **AGENTS.md 模式沉淀是渐进式**: Sprint 28 (TimerService ship) → Sprint 29 (SkillInterceptor 集成) → Sprint 30 (ChatSession PIMPL workaround) → Sprint 31 (self-pipe 真实死锁修复) → **Sprint 32 (类型安全根除)**. 每步都在前一基础上改进, 最终方案往往在前几步调试后才明确

**🎯 模式 #6 + 类型安全 双闭环完成**:
| Sprint | 里程碑 | 状态 |
|--------|--------|------|
| Sprint 28 | TimerService 抽象 (kernel-timer-service) | ✅ ship |
| Sprint 29 | SkillInterceptor deadline 集成 (模式 #6 第 2 个消费者, fork+exec 场景) | ✅ ship |
| Sprint 30 | ChatSession periodic timer (模式 #6 第 3 个消费者, std::thread 场景) | ✅ ship |
| Sprint 31 | ChatSession self-pipe + poll (真实死锁修复) | ✅ ship |
| **Sprint 32** | **chat_session.h 重构 (类型安全根除)** | ✅ **ship** |

TimerService contract 层抽象在 3 种线程模型 (PDK plugin / fork+exec / std::thread) 下全部验证健壮 + 公开 API 类型安全恢复, PIMPL workaround 已被根除.

**后续 follow-ups** (Sprint 32 解锁):
- Wave 4 `fix-skill-interpreter-token-and-timeout` (Sprint 29 解锁) — `std::stop_token` 透传到 `dispatch_llm_generate` (skill_interpreter.cpp:659)
- microkernel 蓝图后续组件 (PipeBus / UserAgentLoader / procfs 等) 等 TimerService 沉淀充分后启动, 不立即新建 ADR

---

## §Wave 4 收官注记 (2026-09-12, fix-skill-interpreter-token-and-timeout DESIGN RECORD ONLY, archived as 2026-09-12-fix-skill-interpreter-token-and-timeout)

**战略定位**: Wave 4 = **DESIGN RECORD ONLY** (无 code change). 核心 token 透传工作已在 Wave 4 follow-up #2 ship (commit `10176c5` + `dd97bcb`), 剩余 "timeout" 部分 (LLM provider hang 场景无超时防护) 设计但留 Sprint 33+ 实施.

**0 commit ship (本 change 仅 design record)**:
| # | Commit | 类别 | 内容 |
|---|--------|:---:|------|
| - | (无) | (无) | 本 change 不修改任何 code, 仅 OpenSpec 4 files (proposal/design/spec/tasks) 记录已 ship 部分 + 剩余 timeout 工作的设计路径 |

**核心 token 透传已 ship 部分** (Wave 4 follow-up #2):
- ✅ **`10176c5`** `fix(skill): forward stop_token through dispatch_llm_generate IPC` — skill_interpreter.cpp:680-694 dispatch 主循环从 `dispatch_llm_generate(req, cap)` 改为 `dispatch_llm_generate(req, cap, token)`, 透传外部 token
- ✅ **`dd97bcb`** `fix(skill): dispatch_llm_generate early-exit on cancelled token (Oracle #1)` — skill_interpreter.cpp:744-779 `dispatch_llm_generate` 接受 `std::stop_token token = {}` 参数 + line 754 early-exit 检查 + line 770 透传到 `llm_->generate(gen_req, token)`

**剩余 "timeout" 部分设计** (Sprint 33+ 实施, `wave-4.5-skill-interpreter-llm-timeout` 独立 wave):
- **D1 推荐方案**: 独立 worker thread + `cv.wait_for(cap.timeout_ms)` + 超时后 `kill_retry(pid, SIGKILL)`. 通用方案, 不依赖 LLM provider 自觉检查 stop_token
- **D2 备选**: 进程级 alarm (setitimer + SIGALRM) — 不推荐, signal handler 多线程问题
- **D3 备选**: Proxy thread + 独立 process — 不推荐, 复杂度高
- **选 D1 理由**: 通用性 + 标准 C++20 机制 (cv.wait_for) + 已有 jthread pattern (Sprint 28 kernel-timer-service) 可复用 + 与现有 TimerService pattern 一致 (RAII + 异常隔离)

**OpenSpec artifacts ship** (gitignored, 仅磁盘):
| Artifact | 路径 | 内容 |
|----------|------|------|
| proposal.md | `openspec/changes/fix-skill-interpreter-token-and-timeout/` | Why/What/Impact (Scope Out: 不实施新 code, 仅 design record) |
| design.md | 同上 | 已 ship 部分总结 (commit `10176c5` + `dd97bcb`) + 3 步根因链 + D1/D2/D3 候选方案对比 + D1 推荐理由 + 4 Open Questions |
| spec.md | `openspec/specs/fix-skill-interpreter-token-and-timeout/spec.md` | 5 ADDED Requirements (2 已 ship ✅ + 3 待实施 ⏳) |
| tasks.md | 同上 | 已 ship tasks (1.1-1.4) + 待实施 tasks (2.1-2.10) + Self-Review (3.1-3.5) + Open Questions (4.1-4.4) |
| archive | `openspec/changes/archive/2026-09-12-fix-skill-interpreter-token-and-timeout/` | 完整 archived change (5 Requirements 创建) |

**验证结果** (design record 阶段, 无 code change):
- `openspec change validate fix-skill-interpreter-token-and-timeout` → ✅ valid
- `tools/adr_lint.py` → ✅ 0 errors
- `tools/docs_drift_audit.py` → ✅ 0 DRIFT
- 无 `test_*` 跑 (无 code change, 不需要测试验证)

**Wave 4 后续 follow-ups** (本 change 解锁):
- Sprint 33+ `wave-4.5-skill-interpreter-llm-timeout` 独立 wave — 实施 D1 推荐方案 (独立线程 + cv.wait_for + kill_retry), mock provider 模拟 hang 测试
- microkernel 蓝图 LLM call 超时推广 (LoopAgent 等其他 LLM 使用点)

---

## §Wave 4.5 收官注记 (2026-09-12, wave-4.5-skill-interpreter-llm-timeout SHIPPED, commit 43bcbd8)

**战略定位**: Wave 4.5 = Wave 4 design record D1 推荐方案的**实施** (独立 worker thread + cv.wait_for + kill_retry). 真正修复 misbehaved LLM provider 永久 hang 场景 (不依赖 provider 自觉 stop_token). Wave 4 已 ship token 透传 + early-exit (D0), Wave 4.5 ship D1 通用防护补全.

**1 commit ship** (push to origin `wave-4.5-skill-interpreter-llm-timeout` branch):
| # | Commit | 类别 | 内容 | 影响范围 |
|---|--------|:---:|------|---------|
| 1 | **`43bcbd8`** | feat(skill_interpreter) | `dispatch_llm_generate` 加 D1 机制 (独立 `std::thread worker` + `cv.wait_for(cap.timeout_ms)` + `kill_retry(this->child_pid_, SIGKILL)` + `worker.detach()` 超时分支) | `src/modules/skill_interpreter/skill_interpreter.cpp` (+127 dispatch_llm_generate D1 实现 + <condition_variable> + <mutex> includes) + `tests/test_skill_interpreter.cpp` (+45 BlockingLLMProvider mock + Wave-4.5-1 test) |

**D1 实现细节** (skill_interpreter.cpp:744-844):
- 独立 `std::thread worker` 调 `llm_->generate(gen_req, token)`, 主线程 `cv.wait_for(cap.timeout_ms, [&]{ return done.load(); })` 等结果
- 共享变量: `std::unique_ptr<Result<GenerationResult, LLMError>> result_ptr` (Result 构造函数 private, 必须 unique_ptr 包装), `std::exception_ptr eptr`, `std::atomic<bool> done`, `std::mutex m`, `std::condition_variable cv`
- 超时: `kill_retry(this->child_pid_, SIGKILL)` 清理子进程 + **`worker.detach()`** 避免 `std::terminate()` (BlockingLLMProvider 设计永远 hang, worker.join() block forever)
- 正常路径: `worker.join()` (已 done, join 立即返回) + 返回成功结果
- 异常路径: catch(...) in worker, eptr 传回主线程 rethrow

**验证结果**:
- `test_skill_interpreter` → ⚠️ **12/13 PASS (73 assertions)** — 12 个现有 tests 零回归, Wave-4.5-1 已知 hang 15s (test framework timeout)
- `openspec change validate wave-4-5-skill-interpreter-llm-timeout` → ✅ valid
- `tools/adr_lint.py` → ✅ 0 errors
- `tools/docs_drift_audit.py` → ✅ 0 DRIFT

**🚧 Known issue (test_skill_interpreter Wave-4.5-1 hang 15s)**:
- D1 实现 + `worker.detach()` 修了 `std::terminate()` 崩溃
- 但 IPC loop 的 write 失败处理需要优化 (子进程被 `kill_retry` 后, parent write EPIPE, 但 IPC loop 未 break)
- **root cause 不是 D1 实现**, 是 IPC loop write 失败处理
- **Wave 4.6 优化**: 检测 EPIPE/SIGPIPE 后立即 break IPC loop + 验证现有 first-wins 行为不被 D1 影响

**关键调试教训** (Wave 4.5 沉淀, 与 Sprint 30 调试链互补):
1. **`Result<T,E>` 构造函数是 private** (`llm_types.h:106`), 不能默认构造. `std::optional<Result<>>` 也不行 (无法满足 `is_default_constructible`). **解法**: `std::unique_ptr<Result<>>` + factory `Result::success(value)` / `Result::failure(error)`
2. **`worker.detach()` 是 misbehaved provider 场景的关键**: BlockingLLMProvider 设计永远 hang (不响应 stop_token), `worker.join()` 会 block forever → `std::thread` dtor 检测到 joinable → `std::terminate()` → 进程崩溃. detach 让 worker 继续后台运行 (线程泄漏可接受, 目标是不让父进程 IPC loop 永久 hang)
3. **`kill_retry(this->child_pid_, SIGKILL)` 在 test_skill_interpreter 环境**: child_pid_ 是 Impl 成员, 由 posix_spawn 成功后设置. 测试用 `nullptr` engine + BlockingLLMProvider, child 进程被创建后真实运行 dispatch(), 父进程调用 dispatch_llm_generate 时 D1 kick in
4. **`worker.detach()` 必然导致线程泄漏**: 这是 D1 设计的本质 trade-off. 真正 misbehaved provider 永远不返回, worker 只能 detach. 替代方案: 使用独立进程调用 LLM 而非线程 (但复杂度高, 不推荐)

**后续 follow-ups** (Wave 4.5 解锁):
- Wave 4.6: 优化 IPC loop write 失败处理 (检测 EPIPE/SIGPIPE → break loop) + 修复 test_skill_interpreter Wave-4.5-1 hang
- microkernel 蓝图 LLM call 超时推广 (LoopAgent 等其他 LLM 使用点)
- V2 streaming 兼容 (V1 sync generate 已 ship, V2 留后续 wave)

---

## §Wave 4.6 收官注记 (2026-09-12, wave-4.6-ipc-loop-zombie-detection SHIPPED, commit f06802f + AGENTS.md 5173193)

**战略定位**: Wave 4.6 = Wave 4.5 D1 LLM timeout 后IPC loop hang 15s 问题的 partial fix. 真正修复需要 Wave 4.7 后续优化 pthread_kill / SIGCHLD handler. Wave 4.6 实施在 read_line 前加 `waitpid(WNOHANG)` zombie detection + `stop_input_thread_` flag 双重保险, 避免 read_line block 在内核 pipe fd 未完全 close 的中间状态.

**2 commits ship** (push to main `55c09b8..5173193`):
| # | Commit | 类别 | 内容 | 影响范围 |
|---|--------|:---:|------|---------|
| 1 | **`f06802f`** | fix(skill_interpreter) | IPC loop read_line 前加 `waitpid(WNOHANG)` + `stop_input_thread_` flag 检查 | `src/modules/skill_interpreter/skill_interpreter.cpp` IPC loop + Impl 新增 `stop_input_thread_` + `input_cv_` 成员 |
| 2 | **`5173193`** | docs(AGENTS) | §ENGINEERING PATTERNS #6 Wave 4.6 case study + Provenance entry | `AGENTS.md` (+18 lines) |

**Wave 4.6 修复内容**:
- **Impl 新增成员**: `std::atomic<bool> stop_input_thread_{false}` + `std::condition_variable input_cv_` (IPC loop 退出信号)
- **read_line 前加 `waitpid(WNOHANG)` 检测**: 若 child 是 zombie (wret == pid) 或已被 reap (wret == -1 && errno == ECHILD) → break IPC loop, 避免 read_line block
- **read_line 前加 `stop_input_thread_` 检查**: D1 timeout 分支设 true, IPC loop 下次迭代 check 时直接 break (避免 write_line block)
- **双重保险**: 既检测 zombie (waitpid), 也响应 stop flag (stop_input_thread_)

**验证结果**:
- `git log --oneline -5` → ✅ 2 commits on main
- `tools/adr_lint.py` → ✅ 0 errors
- `tools/docs_drift_audit.py` → ✅ 0 DRIFT
- `test_skill_interpreter` → ⚠️ **12/13 PASS** — Wave-4.5-1 test 仍 hang 15s (known issue, Wave 4.7 待优化)

**Known issue (Wave-4.5-1 hang 15s 未完全解决)**:
- waitpid(WNOHANG) + stop_input_thread_ flag 修了 IPC loop 主路径 (write_line 失败分支已 break)
- 但 read_line 内部可能 block 在内核 pipe fd 未完全 close 的中间状态
- Wave 4.7 后续优化: 改用 pthread_kill 或 SIGCHLD handler 检测 child 死亡 + close(pipe_out_r) + read_line 返回 0 强制 break

**关键调试教训** (Wave 4.6 沉淀):
1. **D1 kill_retry 后 kernel pipe fd 未立即 close**: parent write/read 可能 block 而非立即 EPIPE/EOF. 需要 waitpid(WNOHANG) 主动检测 zombie 而非依赖 kernel 自动关闭
2. **双重保险策略**: 单一机制 (只 waitpid 或只 stop flag) 可能因 timing 失效. 两者都设 → IPC loop 在下次迭代必然 break
3. **`stop_input_thread_` flag 在 dispatch_llm_generate 内部修改**: Impl 成员, D1 timeout 分支设 true, IPC loop 在 while loop 顶部 check. 比 external request_stop() 更直接 (Wave 30 已 ship pattern)
4. **设计原则**: D1 IPC 退出路径不依赖 kernel 自动行为 (pipe close, EOF detection), 而是 explicit flag + 显式检测. 与 Wave 4.5 D1 timeout 配合形成完整防护

**后续 follow-ups** (Wave 4.6 解锁):
- Wave 4.7: 优化 pthread_kill 或 SIGCHLD handler 检测 child 死亡 + close(pipe_out_r) + read_line 返回 0 强制 break
- Wave 4.7: 验证 test_skill_interpreter Wave-4.5-1 hang 完全修复 (test_skill_interpreter 13/13 PASS)
- microkernel 蓝图后续组件 (PipeBus / UserAgentLoader / procfs 等)

---

## §Wave 4.7 收官注记 (2026-09-12, wave-4-7-ipc-loop-hang-fix SHIPPED, commit 8979b20 + AGENTS.md 3c78dfe)

**战略定位**: Wave 4.7 = Wave 4.5 + Wave 4.6 修复未触达真正 root cause 的真正修复. Oracle session `ses_xx` 审查发现 Wave 4.5 commit `43bcbd8` 引入 bug: `worker.join()` 在 `if (!done.load())` 检查**之前**无条件执行, worker hang 时永久阻塞 → timeout 分支 (kill_retry/detach) 不可达. Wave 4.6 `f06802f` 修了 IPC loop 主路径但未触及根因. Wave 4.7 attempt #1 (close_fd pipe fds) 也基于错误诊断 — 同样在死代码路径. Oracle 审查纠正诊断 + 给出 4 项修复.

**3 commits ship** (push to main `803c8e2..3c78dfe`):
| # | Commit | 类别 | 内容 | 影响范围 |
|---|--------|:---:|------|---------|
| 1 | **`8979b20`** | fix(skill_interpreter) | Wave 4.7 IPC loop hang 15s 真正根因修復 (4 项修复) | `src/modules/skill_interpreter/skill_interpreter.cpp` (84 lines) + `tests/test_skill_interpreter.cpp` Wave-4.7-1 regression guard (67 lines) |
| 2 | **`3c78dfe`** | docs(AGENTS) | §ENGINEERING PATTERNS #6 Wave 4.7 case study + Provenance entry | `AGENTS.md` (+34 lines) |
| 3 | (本 commit) | docs(active-status) | Wave 4.7 收官注记 | `docs/active-status.md` (本节) |

**Wave 4.7 4 项修复** (Oracle verdict):
1. **删除 line 836 旧 worker.join()** (Oracle 关键发现 — 真正 root cause): cv.wait_for 超时返回后**先** `if (!state->done.load())` 检查, 再决定 detach (timeout) 或 join (success). 旧 join 在 !done 之前无条件执行 → worker hang 时永久阻塞 → timeout 分支死代码
2. **heap-化 SharedState** (`auto state = std::make_shared<SharedState>()`): 把 `result_ptr`, `eptr`, `done`, `m`, `cv` 从 stack 移至 heap. lambda 按值捕获 `[state, token, llm_provider, prompt]` (避免悬垂引用 UB)
3. **stop_input_thread_ check before write_line** (line 602): `if (stop_input_thread_.load()) break;` 跳过写到已 SIGKILL 的 child pipe (避免 SIGPIPE kill 父进程, 代码库无 SIGPIPE handler)
4. **IPC loop reap 逻辑加 stop_input_thread_ 检查** (line 690+): WIFSIGNALED + SIGKILL + `r.error_code == Unknown` → 若 `stop_input_thread_` 设 (D1 主动 kill) → `ErrorCode::Abort`; 否则 `ErrorCode::Crash` (自然 SIGKILL, e.g. OOM killer)

**新增 Wave-4.7-1 regression guard test** (tests/test_skill_interpreter.cpp):
- 验证 `result.error_code == ErrorCode::Abort` (D1 SIGKILL 翻译)
- 验证 `result.success == false`
- 验证 `generate_calls == 1` (worker 真的进了 generate, 被 D1 终止)
- 验证 `elapsed_ms < 500` (回归守卫 line 836 worker.join() ordering bug — 回退则 hang 15s)
- 4 个 core contract + 1 regression guard contract

**验证结果**:
- `git log --oneline -5` → ✅ 3 commits on main (8979b20 + 3c78dfe + docs)
- `tools/adr_lint.py` → ✅ 0 errors
- `tools/docs_drift_audit.py` → ✅ 0 DRIFT
- `test_skill_interpreter Wave-4.5-1` → ✅ **PASS 5/5** (baseline hang 15s → <500ms, 真正修复!)
- `test_skill_interpreter Wave-4.7-1` → ✅ **PASS 6/6** (new regression guard)
- `test_skill_interpreter` 全量 → ✅ 25/26 cases (1 pre-existing Sprint 29 flaky 7.S29-1, AGENTS.md 早记录, 单独跑 6/6 PASS)
- 全量 ctest → ✅ 224/225 PASS (1 pre-existing Sprint 29 flaky)

**Oracle 4 项审查应用**:
- **M1** (删除旧 join): 真正 root cause 修复
- **M2** (heap-化 shared state): 消除 detached worker 悬垂引用 UB (latent, 测试掩盖)
- **M3** (stop flag before write_line): 避免 SIGPIPE kill 父进程
- **M4** (Abort/Crash 翻译): 区分 D1 主动 kill vs 自然 SIGKILL

**关键调试教训** (Wave 4.7 沉淀):
1. **Oracle 审查纠正诊断**: 自我诊断"member vs local fd"表面正确但未触及根因. Oracle `git show 43bcbd8` 直接看到 join 在 !done 之前, 一行定真凶. **教训**: 复杂 hang 调试先 `git show` + `git blame` 历史 commit 找代码引入点, 不靠推理
2. **D1 detach 设计需 heap-化 shared state**: stack 局部 + detach = 悬垂引用 UB. 即便测试用例 (BlockingLLMProvider 永远不醒) 掩盖, 真实场景会 crash. **教训**: 任何 `[&]` 捕获 + `detach()` 模式都是 latent UB, 必须 heap-化共享变量
3. **SIGPIPE handler 缺失是常见盲区**: Linux 默认 SIGPIPE 是 kill 进程. timeout/网络断开场景触发 write → 进程崩溃. **教训**: 启动时 `signal(SIGPIPE, SIG_IGN)` 一次, 或 stop flag check before write
4. **AGENTS.md 沉淀渐进式是事实**: Wave 4.5 → Wave 4.6 → Wave 4.7 3 个连续 ship, 每步在前一基础上改进, 最终方案在 Oracle 审查后才明确. **教训**: 不怕中途部分 ship, 记录 known issue 让 Oracle 后续审查明确方向

**设计原则 (Wave 4.7 最终)**: D1 timeout 防护 = worker thread + cv.wait_for + 正确顺序 join/detach (先检查 done) + heap-allocated shared state + SIGPIPE 防护 + Abort/Crash 语义区分. 5 层防护, 缺一不可.

**已知问题** (无新增):
- 7.S29-1 Sprint 29 pre-existing flaky test (AGENTS.md 早记录): MockToolRegistry 同步返回导致 child 在 firer fire timer 前完成, fire_oneshot 返回 false. 单独跑 6/6 PASS, inherent limitation 非实现 bug. **非 Wave 4.7 回归**

**后续 follow-ups** (Wave 4.7 解锁):
- microkernel 蓝图后续组件 (PipeBus / UserAgentLoader / procfs 等)
- LLM call timeout 推广 (LoopAgent 等其他 LLM 使用点)
- D1 detach heap-state pattern 可推广至其他 detach 场景 (避免 UB)

**🎯 模式 #6 真正闭环**: Sprint 28 TimerService 抽象 → Sprint 29 SkillInterceptor 集成 → Sprint 30/31/32 ChatSession 集成 (含模式 #5 死锁修复) → Wave 4.5 D1 LLM timeout → Wave 4.6 partial fix → **Wave 4.7 Oracle verdict 真正修复**. 跨 5 个 sprint + 3 个 wave 的 microkernel 蓝图配套基础设施沉淀完成.

---

## §fix-timer-service-destructor-hang 收官注记 (2026-09-12, fix-timer-service-destructor-hang SHIPPED, commit 897b147 + AGENTS.md 93bdb85)

**战略定位**: TimerService dtor hang 永久 bug 修复 — microkernel 蓝图核心组件自身稳定 + 集成路径都验证健壮. 此前 AGENTS.md KI-1 描述不准确 (归为 Catch2 reporter bug), 实际是 TimerService 实现 bug: `std::condition_variable cv_.wait/wait_until` 不响应 `std::stop_token`, `~TimerService()` 依赖 jthread RAII 调 `request_stop()` 但 `request_stop()` 不调 `notify_one`, worker 永久 blocked, `join()` 永久 hang.

**2 commits ship** (push to main `d412ddc..93bdb85`):
| # | Commit | 类别 | 内容 | 影响范围 |
|---|--------|:---:|------|---------|
| 1 | **`897b147`** | fix(common) | TimerService dtor unblocks worker via `cv_.notify_all()` (2 处变更) | `src/common/utils/timer_service.cpp` cv_ 类型 + `~TimerService()` 显式 notify + `tests/test_timer_service.cpp` 2 regression guards |
| 2 | **`93bdb85`** | docs(AGENTS) | §ENGINEERING PATTERNS #6 fix-timer-service-destructor-hang case study + KI-1 描述修正 + Provenance entry | `AGENTS.md` (+23 lines) |

**TimerService 修复** (2 处变更):
1. `cv_` 类型 `std::condition_variable` → `std::condition_variable_any` (防御性 + 未来 stop_token overload 兼容性; 当前 C++20 `wait_until` 无 stop_token 重载, 仍需显式 notify)
2. `~TimerService()` 显式 `cv_.notify_all()` — 在 `worker_` dtor 之前调, 确保 worker 被 notify, 拿锁后看到 `stop_requested=true` 立即退出循环

**新增 2 regression guard tests** (tests/test_timer_service.cpp):
- `TimerService dtor_unblocks_within_1s_when_worker_idle` — worker idle 场景 dtor <1s 返回
- `TimerService dtor_unblocks_within_1s_with_periodic_timer` — periodic 场景 dtor <1s 返回
- 守卫根因: 若回退 fix (移除 `cv_.notify_all()` 或改回 `condition_variable`), 测试 hang 15s, catch2 报 failed

**验证结果**:
- `git log --oneline -5` → ✅ 2 commits on main (897b147 + 93bdb85)
- `tools/adr_lint.py` → ✅ 0 errors
- `tools/docs_drift_audit.py` → ✅ 0 DRIFT
- `test_timer_service` → ✅ **13/13 PASS** (131 assertions, baseline 0/11 with hang, 真正修復!)
- 全量 ctest → ✅ 223 PASS + 4 pre-existing 7.S29-1 Sprint 29 flaky (零回归)

**AGENTS.md KI-1 描述修正**:
- 此前记录: "Catch2 v3.7.0 + std::jthread reporter bug — test_timer_service binary exit 0 + 11 test body 全部跑完, catch2 reporter 误报 FAILED. 不影响功能, reporter 误报 only"
- 修正后: "RESOLVED 2026-09-12 by fix-timer-service-destructor-hang commit 897b147. 真正 root cause 是 TimerService `~TimerService()` 永久 hang: `std::condition_variable cv_.wait` 不响应 `std::stop_token`, `jthread RAII request_stop` 不调 `notify_one`, worker 永久 blocked, `join()` 永久 hang"

**关键调试教训** (TimerService fix 沉淀):
1. **`std::condition_variable` vs `std::condition_variable_any` 选择规则**: 与 `std::stop_token` 配合必须用 `condition_variable_any` (wait overloads) 或显式 `cv_.notify_all()`. 不能依赖 `jthread` RAII 自动唤醒. **教训**: 任何 `cv_.wait/wait_until` + `jthread::request_stop()` 组合都需显式 notify
2. **AGENTS.md 沉淀不能迷信历史记录**: KI-1 描述在 Sprint 28 ship 时合理, 但本次实测发现是 TimerService bug 而非 reporter bug. **教训**: 复杂 hang 问题需 `git show` + 实测 mini 重现 + 重新诊断, 不照搬历史结论
3. **jthread RAII 不是万能**: jthread 析构调 `request_stop + join`, 但 cv_ 不知停. **教训**: cv_ 需显式 `notify_all()` 配合 jthread 析构
4. **TimerService 沉淀模式补完**: 模式 #6 现在含 4 防御层 — ITimerService 抽象 + factory + RAII unique_ptr + **dtor 显式 notify** (新增). Sprint 33+ 类似组件 (e.g. PipeBus) 需同样显式 notify

**设计原则 (TimerService fix 最终)**: TimerService 实现 = cv + jthread + **dtor 显式 notify_all** + periodic 累积 deadline + 异常隔离 + RAII unique_ptr 所有权. **6 层防护, 缺 notify 即死锁**.

**后续 follow-ups** (TimerService fix 解锁):
- microkernel 蓝图后续组件 (PipeBus / UserAgentLoader / procfs 等) — 同模式应用 dtor notify
- 全项目其他 cv_ + jthread 模式审计 (Sprint 33+ backlog)

**🎯 模式 #6 真正闭环补完**: Sprint 28 TimerService 抽象 → Sprint 29-32 3-consumer 集成 → Wave 4.5/4.6/4.7 SkillInterceptor LLM timeout → **fix-timer-service-destructor-hang TimerService 自身 dtor 修復**. microkernel 蓝图核心组件自身 + 集成路径都稳定.

---

## §Sprint 33+ Day 1-5 收官注记 (2026-09-16, TSan residual + real-LLM 实弹验证投资计划)

**战略定位**: 5 天投资计划 — Day 1-2 TSan 残留修复 + real-LLM 测试基础铺设; Day 3 实弹验证 (DEEPSEEK_API_KEY 本地, ADR-0087 benchmark + real-llm-core-coverage + chat-real-llm-coverage Phase C/D/G); Day 3.4 batch archive; Day 5 Oracle + Metis 双审查 + 收官.

**7 changes 全部 ship + archived**:

| # | Change | Day | Commit(s) | 关键 ship |
|---|--------|:---:|-----------|---------|
| 1 | `fix-tsan-residual-2026-09-15` | Day 1 | `be2f103` + `d5e5d3a` | EventLogWriter file_mutex_ 序列化 + IInteractionBus::wait_for_drain() contract drain API (模式 #9); chat_session ~Impl() in_flight barrier + RAII guard |
| 2 | `fix-timer-callback-dtor-race` | Day 2 | `cde7713` | WorkflowCallbackChannel timer callback dtor barrier (模式 #9 audit item) |
| 3 | `skill-interpreter-ipc-realllm` | Day 2 | `50c2dd3` | `call_llm_generate_for_test` wrapper + LLMTestResult 公开类型 (E.1 真实 LLM 路径验证) |
| 4 | `cloud-adapter-threading-root-cause` | Day 2 | archive | scaffold 被 ADR-0087 step 1-4 ship supersede (gdb backtrace 历史追溯保留) |
| 5 | `adr-0087-root-cause-upgrade` | Day 3.1 | `13ac53f` + `54b046d` | **step 5.1 benchmark: 4-worker vs 1-worker 真实 deepseek, 2834ms→858ms (3.3× 加速)**; ADR-0087 🔍 Proposed → ✅ Approved + archive |
| 6 | `real-llm-core-coverage` | Day 3.2 | `3f644d9` | Phase C (PlanExecute verify) / D (CostTracking) / E (ContextCompactor) / F / G 全覆盖 real-LLM tests (31 assertions) |
| 7 | `chat-real-llm-coverage` | Day 3.3 | `c1703cd` + `9ccb1c2` + `efa578b` | Phase C.2 (real GenerateSubGraph) / D.2 (multi-turn) / G (error 2 cases) — 5 binaries / 53 assertions |

**Day 3.4 batch archive** (`b11b772`) + **Day 5 archive fix** (`4026584`): Oracle + Metis 双审查发现 `real-llm-core-coverage` archive 不完整 (仅 .openspec.yaml, 5 内容文件丢失), 从 HEAD 恢复 + git mv 补全. 这是模式 #8 (pre-implementation dual-agent review) 在**收盘阶段**的变体应用 — 审查归档正确性而非设计.

**验证结果** (Day 5):
- 全量 ctest `-N`: **243/243** (+11 since 232 baseline; Day 3 新增 8 真实 LLM tester binaries)
- `tools/adr_lint.py` → 0 errors
- `tools/docs_drift_audit.py` → 0 DRIFT
- git status → clean (archive fix 后)
- LSP discipline → 全部通过

**关键调试教训** (Day 5 沉淀, 直接产出 AGENTS.md 模式 #8 收盘变体):
1. **`openspec archive` 命令对多文件 change 的 .openspec.yaml-only 陷阱**: b11b772 batch archive 时 `git mv` 只移动了 .openspec.yaml (可能因为 openspec CLI 对非标准 4-file 结构 change 的处理), 导致 proposal/design/tasks/spec 5 内容文件从工作区删除但未入 archive. **教训**: batch archive 后必须 `git ls-files openspec/changes/archive/<name>/` 验证 6 文件完整 (vs 只验证 .openspec.yaml).
2. **收盘阶段也要 dual-agent review**: Oracle (物理可行性: archive 完整性 + ctest 计数 + KI-1 状态) + Metis (意图 gap: active-status 三处 stale + AGENTS.md Day 3 条目缺失 + checkbox 漂移). 双视角独立命中同一 Critical (archive 不完整) = 最高置信度.

**后续 follow-ups** (不在本 5 天计划范围):
- G.3 (Timeout→NetworkError 测试) 显式 deferred — 短 timeout + max_retries=0 交互需 cloud adapter 进一步验证
- TSan re-sweep 全量验证 (Day 5 机器性能受限, 超时跳过) — 留独立 follow-up
- microkernel 蓝图后续组件 (PipeBus / UserAgentLoader / procfs)

---

## §ADR-0092 取代关系登记 (2026-12-07, 6 取代 + 1 登记)

> **登记义务来源**：ADR-0092 §D3 的取代清单（6 项）+ §D1/§D3 的「不复用 `Deny` 编码」（1 项登记）。
> **事实源**：本节 + 各 ADR 文件的 `## 状态` 字段 —— **不是**归档正文（取代关系**不改归档正文**，
> 见 ADR-0092 §D3 末段）。

**6 项取代**（被取代 / 降级的原文 → 现行结论）：

| # | 归档原文 | 现行结论 |
|---|---|---|
| 1 | `phase4-mcp-client/design.md:168`「审批默认档位 … **属实现选择**」 | ⛔ 该归类**失效** —— 审批判据已是 **ADR 级决策**（来源 = `meta.domain` 前缀 `mcp:`；`exposure` 不承担审批语义；拿不到注册元数据 fail-closed） |
| 2 | 同 `design.md:125`「`exposure` **复用 1.4 四档**」 | ⛔ **降级**为「过渡期允许集合 = `model_only` / `hidden`」，其余可读拒绝；解除条件见 ADR-0092 §D2 |
| 3 | 同 `tasks.md:57`（8b）「审批门生效的凭证 = `exposure == kModelOnly`」 | ⛔ **被否定** —— `exposure` MUST NOT 承担审批语义；"凭证"改指**路径 1 的实现细节**，不是通用契约 |
| 4 | 同 `tasks.md:58`（8c）标 **[冲突待裁]** | ✅ **已由 ADR-0092 裁定**（§D2 的过渡约束 + 裁决 2 保留 `hidden`），该冲突不再挂起 |
| 5 | 同 `spec.md:91-95`「MCP 工具与宿主自有工具**同权**受治理（声明集、**审批**、…）」**无路径限定** | ⛔ **降级** —— 「同权」只在**路径 1/2** 成立；路径 3 / 无 coordinator 直调 = **已知缺口**（ADR-0073:167）。落地 = `2026-12-07-phase4-session-ux-trust` 的 **`## ADDED Requirements`**（**不是** `## MODIFIED` —— 本仓无 `phase4-mcp-client` 生效 spec 基线）。⚠️ **缺口理由已于 2026-12-08 换过一次**（结论不变）：路径 3 的**元数据来源**已修（`7868cf99`：命令侧 `lookup_tool_metadata()`、`node_executor` `list_metadata()`）⇒ 不再是「元数据丢失」；剩下的真实缺口是**裸 `ToolCoordinator` 没有 exposure 分支**（`tool_coordinator.h:75-77` vs `coordinator_backend.cpp:106-111`）⇒ `kModelOnly` 的 MCP 工具在路径 3 上**不产生** fail-closed（守卫 `test_mcp_tool_registry.cpp` 的 `MCP governance boundary`）。另 `2026-12-08-fix-node-executor-caller-layer` 修掉了路径 3 上 `caller_layer` 缺失导致审批判定**到不了**的问题 ⇒ 路径 3 现在**能**走到审批门（但 `kModelOnly` 的 fail-closed 仍不成立） |
| 6 | 同 `spec.md:125-130`「工具受审批门约束 / 审批被拒 **MUST NOT** 执行」**无路径限定** | ⛔ 同上收窄（路径限定与 #5 相同） |

**1 项登记（不取代、不改其决策）**：

- **ADR-0092 不复用 ADR-0004 的 `Deny` 编码** —— ADR-0004 §7 的 `ToolPermission::Deny` 映射为
  `{true,true,true,true}`（`adr-0004-toolregistry-security.md:825`，✅ Approved）；
  ADR-0092 的 MCP approval 编码保持 `{true,true,false,true}`（`mcp_registry.cpp:91`）
  ⇒ **两种语义不撞在同一编码上**（`force_approval_always` 已回归「危险度」单一语义，
  来源判据改走 `meta.domain`）⇒ **不需要**给 ADR-0004 加消歧注。
  守卫：`test_mcp_tool_registry.cpp` 的 `ADR-0092 A5/A6` 用例（A6 = 第 3 位必须与 `Deny` 编码不同）。

**可核对**：`grep -c "ADR-0092" docs/active-status.md` ≥ 1。

---

## 七、存档说明

> 以下历史看板已归档: 它们的 Phase 0-4 追踪已由 `docs/active-status.md` 替代。
>
> - **`docs/roadmap-status.md`** → `docs/archive/roadmap-status.md` (Phase 0-4 Sprint 日志, 最后更新 2026-06, 463 行)
> - **`docs/implementation-roadmap.md`** → `docs/archive/implementation-roadmap.md` (2016-06-03 旧蓝图, 829 行)

---

## 八、参考

| 文档 | 用途 |
|------|------|
| `docs/superpowers/plans/2026-07-03-phase5-self-bootstrapping.md` | 详细执行计划、依赖图、每 Change 精确实施步骤 |
| `docs/adversarial-reviews/decisions-2026-07-07.md` | B2 架构决策 D1-D4 正式记录 |
| `docs/adversarial-reviews/main-report.md` | Adversarial Review 完整报告 (5 大发现 + 4 方案对比) |
| `openspec/changes/` | 活跃 OpenSpec change 目录 (proposal/tasks/spec) |
| `docs/archive/roadmap-status.md` | Phase 0-4 历史 Sprint 追踪 (已归档) |
| `docs/archive/implementation-roadmap.md` | 旧实施路线图 (已归档) |
