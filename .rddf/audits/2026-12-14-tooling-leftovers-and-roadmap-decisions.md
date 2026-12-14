# 工具侧遗留收尾 + 产品侧遗留裁决（2026-12-14 第二轮）

> **来源**：`.rddf/handoffs/2026-12-14-remaining-tooling-and-roadmap.md` 的 R1~R7。
> **本文件是处置记录**：R1/R2 已落地（给证据），R3/R4/R7 是**可裁决的表**（不替作者选）。
> ⚠️ 不是待办清单 —— 每一条都有归属：已修 / 已处置 / 待作者裁决 / 上游待办。

## 范围与结论

| 项 | 性质 | 结论 |
|---|---|---|
| R1 负载敏感断言 | 本仓工具债 | ✅ 修完（4 处点名 + 2 处同族未登记项），含突变体证据 |
| R2 自有代码 TODO ×4 | 本仓工具债 | ✅ 逐条给出去向（划掉 + 说明，无遗留半截实现） |
| R3 24 份非终态提案 | 产品路线图债 | ✅ 已裁决：GATED 6 份维持挂起；PARTIAL 逐份核对 ⇒ **0 份可上调**（3 份疑归零的都有明确残余） |
| R4 手写路线图 15 行 | 产品路线图债 | ✅ 已裁决 + 已修：Status 列同步为提案真实状态（15 行） |
| R5 上游 6 类待办 | 上游 rdd-workflow | 记录即可（精确位置在 `2026-12-14-rddf-doctor-triage.md`） |
| R6 doctor 剩余 171 条 | 混合 | 无未分类项；「本仓不做」5 类理由在同文件 |
| R7 ctest 进 commit 门禁 | 治理策略 | ✅ 已裁决 + 已落地：选「构建 + ctest」（11 条命令，消除陈旧 build 的假绿通道） |

## R1 负载敏感断言（已修）

判据形态统一成「**等事件**（liveness 预算）+ **语义断言**（与时间无关）」或「**确定性重叠信号**」。
共同点：不再把「某个绝对值够不够大」当成被测性质。

| 位置（修前断言） | 实测失败形态（合成负载） | 改法 |
|---|---|---|
| `test_timer_service.cpp:54` oneshot 只触发一次 | `wait_until(..., 200ms)` 超时 ⇒ count 仍 0（callback 被 deschedule） | liveness 预算 5s + **两道**语义断言（触发瞬间恰好 1 / 静置 10 个周期仍是 1） |
| `test_timer_service.cpp:106` cancel 已触发 oneshot | 同上（200ms 窗） | 同 liveness 预算 |
| `test_timer_service.cpp:173` 析构 join worker | `sleep_for(100ms)` 后 `captured == false` | `wait_until(captured)`（周期 20ms，预算 5s） |
| `test_timer_service.cpp:237` periodic dtor 前置条件 | `sleep_for(50ms)` 后 `count == 0` | `wait_until(count >= 3)`（前置条件语义：已过一轮 wait_until 相位） |
| `test_tool_parallel_execution.cpp:132` V5-1 比值 | `parallel_ms < single_ms*1.5` 实测 1.58~1.67（load 24~36）；改中位数后仍 1.58~1.67；改 parallel/serial 只省 16%；连「parallel 不慢于 serial」都取反（443 vs 406） | **删掉全部墙钟断言**（数字仍打印）：4 核 load≈30 时「并行更快」不是可测性质。承重信号 = `max_in_flight == 2`（平行时真重叠）/ `== 1`（消融），与负载无关 |
| `test_skill_interpreter.cpp:1233` D1 超时后 `generate_calls == 1` | 实测两代失败：① `generate_calls == 0`（deadline 早于 child 进入 generate，4/12 轮）② `elapsed < 500` 误红（573ms，load 19） | **deadline 自校准**：`max(2000ms, 4×地板)`，地板 =「同 skill + 立即返回 provider」跑一趟的端到端耗时（3 次取 max）。判据不变并加严：`generate_calls == 1` + 新增下界 `elapsed >= budget`（证明 D1 等满 deadline 才动手），上界放宽为 `2×budget` |
| `test_skill_interpreter.cpp:1162` Wave-4.5-1（**任务清单未列，同族**） | 同上 | 同上（共用自校准助手） |
| `test_temporal_agent_signal_callback.cpp:111` `ok_count == 1` | `sleep_for(150ms)` 后 `ok_count == 0`（50ms 轮询 tick 被 deschedule） | `wait_until(ok_count >= 1)` + `stop()` 后断言恰好 1 |
| `test_temporal_agent_signal_callback.cpp:71`（**未列，同族**） | `proceed_count == 0`（应为 2） | 同上（原子计数 + `stop()` 后精确断言） |
| `test_temporal_agent_signal_callback.cpp:45 / 129`（**未列，同族**） | 同类（信号还在队列里就 stop） | 同上 |
| `test_skill_interpreter.cpp:633` 7.8c mid-run cancel（**未列，同族**） | `success == true`（cancel 迟到，child 跑完 200 调用正常退出） | canceller 改为**等「已派发第 1 次工具调用」**（`call_count` 原子计数）再 request_stop；skill 200 → 500 调用 |
| `test_skill_interpreter.cpp:1076` 7.S29-1 deadline（**未列，同族**） | `fire_success == false`（timer 已被 RAII cancel）+ 4 条级联 | firer 在「已注册」之外再等「child 已开始执行」（同一 `call_count`） |

**突变体（判别力证明，每个都实测过、之后已 revert）**

| 突变 | 期望 | 实测 |
|---|---|---|
| `timer_service.cpp`：oneshot 改成 5ms 重装（不再移除） | 恰好一次用例红 | ✅ `count == 61` vs 1（立刻命中新增的「触发瞬间」断言） |
| `tool_call_executor.h`：`parallel_tool_workers()` 恒返回 1 | V5-1 红 | ✅ `max_in_flight == 1` vs 2 |
| `workflow_callback_channel.cpp`：一个 tick 只处理第一个信号 | 3 个用例红 | ✅ 多信号 / 异常隔离 / 有序多信号 全红（liveness 超时） |
| `skill_interpreter.cpp`：D1 等待 `1ms`（不等 deadline） | 红 | ✅ 新增下界 `elapsed >= budget` 命中（3ms vs 2000ms） |
| `skill_interpreter.cpp`：ipc-loop deadline 改 1ms（早于 child 进入 generate） | 红 | ✅ `generate_calls == 0`（即本次要修的失败形态本身） |
| 恢复旧的绝对窗（`sleep_for(50~100ms)` / `wait_until(..., 200ms)`） | 合成负载下红 | ✅ 修前实测：timer 8 轮挂 4 轮、temporal 8 轮挂 3 轮、parallel 8 轮挂 3 轮 |

**验证矩阵（本机 4 核，与其它会话共享）**

| 环境 | 轮次 | 结果 |
|---|---|---|
| 合成负载 load 20~36（24 个 spinner） | 4 个测试各 10 轮 = 40 轮 | **40/40 PASS** |
| 自然负载（load 2.3~4.2）全量 `ctest -LE must_realllm -j4` | 3 轮 | **369/369 × 3 全绿** |

## R2 自有代码 TODO（已处置）

| 位置 | 原文 | 去向 |
|---|---|---|
| `pdk/llama_engine/src/inference_arch.cpp:63` | `TODO: C14 编码 — 委托 llama.cpp 内置 prefix cache` | **划掉 + 说明**：C13 schema / ADR-0038 L3a 参数层只做校验 + 回显；真实下发取决于 ADR-0038（现 🔍 Proposed）的生效时机分类 ⇒ 不是半截实现 |
| 同文件 `:104` | `… KV cache 策略` | 同上（`llama_set_kv_cache_params`） |
| 同文件 `:163` | `… sampling API` | 同上（`llama_set_sampling_params`） |
| `include/agenticdsl/cognitive/simple_orchestrator.h:12` | `最后修改日期：… [Phase 4.5: @internal 标记, TODO(mvp) 清理]` | **划掉 + 说明**：该类是 ADR-0020 记录的已 ship `@internal` 组件（CognitiveWorker / PDK ReactLoop 内部委托），不是待清理的 MVP 残留 |

**上游扫描面实测**（R2 要求「实测 `.cpp` 能否扩」）

- 上游 `skills/rdd-doctor/scripts/checks/review_debt_check.py`：`_SCAN_EXTENSIONS = (".py", ".sh", ".bats")`
  —— `.cpp` / `.h` **不在扫描面**。
- 实测（临时树 3 个文件：`a.cpp` / `c.h` / `b.py` 各一行裸 `TODO`）：
  `_scan_repo()` 只返回 `[('b.py', 1, 'TODO')]` ⇒ C++ 侧 4 处 TODO **对任何守卫都不可见**。
- 结论：要覆盖 C++ 得改上游口径（扩 `_SCAN_EXTENSIONS` + 处理 C++ 注释语法），属上游问题
  ⇒ 本仓只记录，不代改（同 R5）。

## R3 非终态提案（24 份，需作者裁决）

工具治理已覆盖（`tools/check_rddf_status.py` 绿），剩下的是**产品执行**。三组各自只需一个决定。

**A. ⏸ GATED ×6（`from-roadmap-phase-7-control-{client,prompts,resources,stdio,token,tools}`）**
共同前提：Phase 7 不启动（2026-09-02 决议：6 项启动条件 3 项 FAIL：Solo Dev 容量 <80h/双周、
仅 1 个 AgentForge agent ship、治理节奏未达标）。
裁决项：**继续挂起 / 转 CANCELLED（记为不再做）/ 启动 Phase 7（需重估启动条件）**。

**B. 🔍 FUTURE-TRACKER ×1**

| 提案 | 剩余工作（文件自述） |
|---|---|
| `fork_join_dsl_migration` | ForkJoinLoop → DSL `loop/run_fork_join` 工具迁移（约 1 Sprint） |

裁决项：**保持 FUTURE-TRACKER / 排入某期 / 转 CANCELLED**。

**C. 🟡 PARTIAL ×17（每份文件自带「还剩什么」）**

| 提案 | 还剩什么（引自文件） | 备注 |
|---|---|---|
| `adr-0042-state-alignment` | 5 项决策部分 ship，残余 sub-tasks（未逐条列） | 2026-10-14 审计口径 |
| `adr-0070-declare-command` | `DECLARE_SHORTCUT` 实触发 / `/tree` TUI / `command.invoked` 事件 / CLI flag 重写 | 同上 |
| `adr-0072-flip-to-partial` | D3 声明式风格 + D5 双语法共存的部分残余 | 同上 |
| `adr-0073-partial-flip` | `ToolSchema` 完整实施的部分残余 | 同上 |
| `coding-agent-extension-surface` | per-subscription 失败策略 + 组合语义文档 | （⚠️ 文件另记：该项 2026-12-03 已随 change 落地 ⇒ **状态可能可上调**） |
| `coding-agent-interfaces` | 主 AC「三种模式结果等价」**无判定方法**（待补脚本或降级措辞）；#67 记 🟡 | 与「O1 出口门差 1」直接相关 |
| `coding-agent-tool-protocol` | 文件自述「未落地：**无**」（只剩 #35 判定不适用 / #36 需新提案） | **可评估转 SHIPPED** |
| `coding-agent-turn-loop` | 文件自述 `#18` 已由 Phase 2.2 落地 ⇒ 剩余需逐条复核 | **可评估转 SHIPPED** |
| `dsl-generator-loop-hardening` | 长链性能定量记录 + 第二阶段 | post-4 |
| `fix-lib-dsl-end-soft-path` | 守卫扩面 / 引用完整性校验 / 文档 / 加载用例 | 2026-12-09 只落了方案 A |
| `from-roadmap-phase-6c-control-plane-eval` | 仅 C2 fail-soft 路径 ship，其余与 OpenSpec claim 不匹配 | 需重新界定范围 |
| `from-roadmap-phase-6c-execution-dsl` | D2 `$var` 引用 + declarative 语法糖未 ship | — |
| `from-roadmap-phase-6c-execution-envbackend` | archive 缺、5 维判定未闭合 | 需补判定 |
| `from-roadmap-phase-6c-schema-complete` | 同上（archive 缺） | 需补判定 |
| `l2-release-metrics-real-llm-drop-ratio` | R8.1 红线仍 deferred（3 个显式触发条件） | 与反向指标门相关 |
| `pdk-chat-demo-followups` | D6 已 ship，D1–D5 + D7–D8 待 ship | — |
| `self-evolution-9-stage-real-llm-end-to-end` | 段 3+8 已 ship，段 1–2 + 4–7 仅 mock | — |

**裁决（2026-12-14，作者）**

- **A（6 份 GATED）＝ 继续挂起**：维持 ⏸ GATED 零改动，等 Phase 7 启动条件重估时再动。
- **B/C ＝ 先逐份核对剩余项**。核对结果 **18/18 逐份过，0 份可上调** —— 三份此前疑为
  「剩余项已归零」的，核对后都有**明确残余**（证据在本仓代码/文档里，不是文件自述）：

| 提案 | 先前判断 | 核对结论（含证据） |
|---|---|---|
| `coding-agent-tool-protocol` | 「未落地：无」⇒ 疑可转 SHIPPED | ❌ 仍有 **#36（调用前 block/改参）**；文件自述需新提案或 ADR-0091 §七.2 接线 |
| `coding-agent-turn-loop` | `#18` 已由 Phase 2.2 落地 ⇒ 疑可转 SHIPPED | ❌ 仍有 **ADR-0090 V8**：`docs/adr/adr-0090-*.md:275` 的 `- [ ] V8` 未勾（「逐条核对 §七 两栏」的整体复核未执行） |
| `coding-agent-extension-surface` | 失败策略 / 组合语义文档「未落地」⇒ 疑可上调 | ❌ 那两项**已落地**（`include/agenticdsl/contract/iextension_registry.h:84` 的 `ExtensionFailurePolicy` + `docs/specs/extension-events.md`），但**另一条残余仍在**：`session.before_fork` / `session.before_switch` 门控点未接线（代码里 grep 不到，未进事件目录） |

⇒ 17 份 PARTIAL 全部有据可保留；**不代作者上调任何状态**（会影响「O1 出口门」与分布统计）。

## R4 手写路线图（需裁决）

`.rddf/improvement-suggestions.md` §「当前路线图工作流」15 行 **实测已与提案状态大面积漂移**：

| 表内 Status | 行数 | 实际状态 |
|---|---|---|
| 🔴 open | 10 | **全部已 SHIPPED**（`dsl-test-first-harness` / `tool-discovery-tiering` / `context-assembly` / `compaction-v2` / `streaming-real` / `mcp-client` / `model-metadata` / `session-ux-trust` / `fix-dsl-assert-jump-target` 等） |
| 🟡 draft | 2 | 实际 `rddf-status-governance` = ✅ SHIPPED；`coding-agent-turn-loop` = 🟡 PARTIAL |
| 🟡 draft（待 ADR D2） | 1 | `coding-agent-tool-protocol` = 🟡 PARTIAL |
| 🔴 open（实为 PARTIAL） | 2 | `coding-agent-interfaces` / `coding-agent-extension-surface` / `dsl-generator-loop-hardening` = 🟡 PARTIAL |

⚠️ 该表 `Status` 列与生成段的词表（SHIPPED/PARTIAL/…）**不是同一套**，且无守卫校验
⇒ 两份视图会持续分叉。

**裁决（2026-12-14，作者）＝ 同步 Status 列**（保留 Phase/Priority 这两项生成段没有的信息）。
已执行：15 行 Status 列改写为提案真实状态（10 → `✅ SHIPPED`，5 → `🟡 PARTIAL`），
`gen-improvement-index.py --check` / `check_improvement_ledger.py` / `check_rddf_status.py` 三项仍绿。
⚠️ **残余风险已闭**（同日）：同步本身是一次性动作，若没有守卫盯着，下次状态变更仍会分叉。
`check_improvement_ledger.py` 已加**判据 ⑤**「手写表 Status 单元必须与提案 `## Status:` 同词」
（词表与 `check_rddf_status.py` 共用 `tools/rddf_status.py`，不造第二套判据）；判别力由
8 个自检用例（`--self-test`）+ 实仓两组突变体证明（`PARTIAL→open` 与 `PARTIAL→SHIPPED` 均报红）。


## B 档遗留收尾（同日第二轮，作者已批准）

| # | 事项 | 处置 | 证据 |
|---|---|---|---|
| B1 | `adr_lint` 漏检 `docs/adr/skill/` 的 15 份 ADR | `ADR_SUBDIRS` 补 `skill`；状态识别补**内联字段** `**状态**: ✅ Approved` 回退（口径与 `adr_relationships.py::_STATUS_FIELD` 同一写法，不造第二套）⇒ 覆盖 78 → **93** 份 | 突变体：把一份 skill ADR 改成废弃词「已批准」⇒ 2 条错误（无标准标签 + 废弃词）；回滚后全绿 |
| B3 | `.rddf/state/.arch-handoff.json` 陈旧（缺 7 个必填字段 ⇒ doctor WARNING） | 用**上游写入口**重写：`skills/rdd-arch/scripts/write_arch_handoff.sh::write_arch_handoff`（`SKIP_WORKFLOW_REFLECTION=1 SKIP_AUTO_PLANNER_FEEDBACK=1`，显式 `SPEC_WORKFLOW_ADR_PATTERN=adr-*.md`）⇒ v3、10 个必填字段齐、`adr_count=113` | doctor 从 `unknown schema version: None` 变为 `arch-handoff v3 valid` |
| B4 | `.rddf/plans/wave-3-finetune-base-model.md` 缺 TDD 5 步标记 | 补齐 canonical 5 标记（该计划原本就按 RED→GREEN→defer commit 组织，Step 3/4 = 五步的前四步）+ 标注**历史**（change 已归档 2026-09-23、提案 SHIPPED） | doctor `plan-tdd` 归零 |
| B5 | 上轮留下的孤儿 `backlog:`（无载体） | **不立项，直接实现**：`check_improvement_ledger.py` 新增**判据 ⑤**「手写表 Status 单元必须与提案 `## Status:` 同词」，词表共用 `tools/rddf_status.py`（新增 `parse_status_token`） | 自检 8 用例（`--self-test`）+ 实仓双突变体：`PARTIAL→open`（不可解析）与 `PARTIAL→SHIPPED`（同词但错）均报红 |
| B6 | `.rddf/analysis/`（269K）+ `.rddf/wt-backup/`（63K）gitignored 残留 | 删除（作者批准） | `du` 前后：.rddf 总 3.6M → 3.3M；doctor `layout.unregistered` 4 → 2 |

顺带（B3 的副作用）：`.gitignore` 增 `.rddf/state/*.lock`（写入口的 0 字节互斥锁）与
`.rddf/state/.doctor-report.json`（doctor 每次运行的诊断快照）—— 两者都是运行时产物，
此前会让 `git status` 变脏。

**C4 的处置（同日）**：`tests/KNOWN_FAILURES.txt` 由「缺失」改为**指针文件** —— 文件头写明
本仓的活登记是 `tests/DSL_KNOWN_DEFECTS.md` + `[!shouldfail]` 标记机制，**不要**在此追加测试名
（两套登记会漂移）；并补上游要求的 `# === YYYY-MM-DD refresh summary` 行（否则会从
`missing-file` 变成 `no-refresh-summary`，等于没修）。doctor：`baseline-freshness.healthy` INFO，
169 → **168 WARNING**。

doctor 基线：**171 WARNING → 169**（B3/B4 各消 1 条）、INFO 6 → 5。

## R5 / R6（指针，不重复）

- **R5**（上游 6 类待办，精确位置）：`2026-12-14-rddf-doctor-triage.md` §「上游待办」。上游是独立项目 ⇒ 本仓不改。
- **R6**（doctor 剩余 171 条 = 157 上游口径 + 14 本仓不做/上游待办）：同文件逐类表。**无未分类项**。
  其中「本仓不做」的两类可重开（`roadmap.md` 缺失 —— 其唯一写入方会改写 `AGENTS.md` ⇒ 破 ADR-0093
  ratchet；`review-debt` 2 处误报 —— 解法在上游口径），都需作者裁决。

## R7 commit 门禁是否纳入 ctest（需裁决）

**前置条件已满足**：R1 的 4 个测试在合成负载 load 20~36 下 40/40 绿、全量 369/369 × 3 轮绿
（矩阵见 §R1）。**但仍有两点必须先裁决**：

1. **陈旧 build 目录**：`ctest --test-dir build-test` 跑的是**已编译的二进制**，门禁不先构建就
   可能「验证旧代码后放行」⇒ 要纳入，门禁得先加一步构建（`cmake --build build-test -j4`），
   否则这条门禁有假绿通道。
2. **提交延迟**：本机实测全量 `-LE must_realllm -j4` ≈ 31s（空载）；负载高时更久 ⇒ 每次 commit
   都付这个代价。

⇒ 两条路径：**(a)** 只加 ctest（接受陈旧风险，31s+）；**(b)** 加「构建 + ctest」（更慢但无假绿）。

**裁决（2026-12-14，作者）＝ (b) 构建 + ctest**，已落地：`.rddf/commit-gate.json` 从 9 条
确定性命令扩到 **11 条**（新增 `cmake --build build-test -j4` 与
`ctest --test-dir build-test -LE must_realllm -j4`，`timeout_ms` 300000 → 900000）。
实测增量 ≈ **37s**（构建 10s + ctest 26.5s，空载；负载高时更长）。
⚠️ **为什么当时不含 ctest（决策凭据，勿删）**：2026-12-14 收盘时分诊记录的实测是
「共享机上全量 ctest 间歇红 2~4 项」⇒ 那时把 ctest 放进门禁会把**负载噪声**变成**提交阻塞**。
R1 修完后该前提消失（40/40 合成负载绿 + 3 轮全量绿），见 §R1 验证矩阵。
⚠️ 新增的副作用（已知并接受）：门禁现在要求 `build-test` **存在且可增量构建** ⇒
workspace 没有该目录时 commit 会被拒（fail-closed，符合门禁本意）。
