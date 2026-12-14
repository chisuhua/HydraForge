# rddf doctor 遗留分诊（2026-12-14）

> **来源**：`rddf doctor`（上游 rdd-workflow 的只读诊断，run against 本仓）的 320 条 WARNING。
> 本文件记录**逐类处置**：已修的给证据，不做的给理由，上游待办的给精确位置。
> ⚠️ 本文件是**审计记录**，不是待办清单 —— 每一类都有明确归属（已修 / 本仓不做 / 上游待办）。

## 总体

| 时点 | WARNING | INFO | CRITICAL |
|---|---|---|---|
| 处置前（2026-12-14 实测） | 320 | 6 | 0 |
| 处置后（2026-12-14 实测） | **171** | 6 | 0 |

⚠️ 剩余 171 条**不是本仓的欠账**：157 条要求把 111 份提案改成 YAML frontmatter（与上游
自己的 rdd-builder skill「improvement 5 段 Markdown 是 canonical」冲突 ⇒ 上游内部不一致），
其余 14 条是上游诊断器的口径问题或本仓的**有意分歧**（逐条见下表）。

## 已修（本仓内，7 类）

| 类别 | 处置前 | 处置后 | 证据 |
|---|---|---|---|
| `proposal-table` | 126 | **0** | 提案索引的 126 条链接全断（`[name](name.md)` 从 `.rddf/` 解析到不存在的 `.rddf/<name>.md`）⇒ 改生成器 + 堵守卫路径判据洞 |
| `deferral-registration` | 19 | **0** | 活文档补目标标识（7 处）+ 存量噪音登记进 `.rddf/deferral-exemptions.txt`（10 条） |
| `commit-gate` | 1 | **0** | 声明 `.rddf/commit-gate.json`（9 条**确定性**验证命令，理由见下节） |
| `layout.missing-required`（`project.yaml`） | 1 | **0** | 新建 `.rddf/project.yaml`（`git.openspec_tracked: true`，与默认值一致 ⇒ 行为不变） |
| `adr_lint` ADR-TRACKING-01 | 1 | **0** | `adr-0058` 的 tracking 标记补 `pending` 词（对齐标记词表） |
| `review-debt`（sync-pdk.sh 两处） | 2 | **0** | `TODO` ⇒ `TODO(ADR-0021)`（ticket 词表） |
| `docs/active-status.md` ctest 计数 | 279/279（2026-10-17） | **382/382**（2026-12-14 实测） | 该行自述「权威值以 `ctest -N` 实测为准」，本次同步；顺带修掉 `doc_metrics` 只读陈旧 `build/` 目录的测量口径 |

## 本仓不做（5 类，附理由）

| 类别 | 条数 | 不做的理由 |
|---|---|---|
| `ai-context-bootstrap` | 1 | 修复动作 = 往 `AGENTS.md` 塞「Layer 0 协议块」⇒ **违反 ADR-0093**（行数 ratchet 364 + 硬顶 400 + 形态守卫）。AGENTS.md 的内容边界由 ADR-0093 D1–D7 裁决，不是 doctor 可覆盖的 |
| `layout.missing-required`（`roadmap.md`） | 1 | 上游 roadmap 主文档的**唯一写入方**是 `rddf roadmap` 系列脚本，而 `roadmap_refresh_fragments.sh` 会**同时改写 AGENTS.md 的 AUTO 块** ⇒ 造出这个文件等于给一个能破 ADR-0093 ratchet 的工具上膛。本仓的路线图权威是 `.rddf/roadmap/<date>-*.md` + `docs/architecture/2026-11-27-coding-agent-objective.md` |
| `layout.class-mismatch`（`state`） | 1 | 本仓 `.rddf/state/builder/` **有意 git 跟踪**（rdd-builder 状态机依赖它，`.gitignore:67` 有明文注释）⇒ 与上游 ADR-0026 的 `runtime-only` 分类**有意分歧**，不迁就 |
| `review-debt`（`tools/docs_drift_audit.py` 两处） | 2 | 误报：该文件**按设计**含这个词汇 —— `:332` 是检测 `[TODO]` 占位符的**正则**、`:659` 是排除名集合 `{"ADR","FTXUI","TODO",…}`。上游的豁免机制 `_VOCABULARY_FILES` 是**上游仓相对路径** ⇒ spoke 仓无法登记 ⇒ 上游口径缺 spoke 入口 |
| `plan-tdd` | 1 | 指向 `.rddf/plans/wave-3-finetune-base-model.md`（**历史计划**，其步骤已按 ADR-0093 D5.1 第 4 条划掉 + 加注「本 Step 不再执行」）⇒ `execute` 不会再读它 |

## 上游待办（6 类，含精确位置）

| 类别 | 条数 | 上游位置 | 事实 |
|---|---|---|---|
| `improvement-frontmatter-consistency` + `improvement-status` | 111 + 46 | `skills/rdd-doctor/scripts/checks/` | 要求 111 份提案改 YAML frontmatter；**上游自己的 `skills/rdd-builder/SKILL.md` 写的是「improvement 5 段 Markdown 是 canonical（per ADR-0025 D1/D2）」** ⇒ 上游内部不一致。本仓的 5 段形态是 `tools/gen-improvement-index.py` / `tools/check_rddf_status.py` 的解析基准 ⇒ **不改本仓 111 份提案** |
| `layout.class-mismatch`（`detectors`/`actions`/`issues`） | 3 | `_lib/core/rddf_layout.py::RDFF_LAYOUT` | 这三个目录**本仓不存在**却要求 `.gitignore` 覆盖 ⇒ 判定过严 |
| `state`（schema 找不到） | 3 | `skills/rdd-doctor/scripts/checks/` | `_lib/schemas/{sessions,iteration,cross_repo_deps_cache}_schema.json` **三个文件都在** ⇒ 是诊断器按**项目根**而非 `_lib/schemas/` 解析路径 |
| `arch-audit` | 1 | 同上 | 诊断器找 `ADR-*.md`（大写），本仓 ADR 命名是 `adr-NNNN-*.md`（小写）⇒ 报「0 ADRs found」 |
| `baseline-freshness` | 1 | 上游 `tests/scripts/refresh_known_failures.sh` | 修复动作指向的脚本**本仓不存在**（上游脚本）；本仓当前 0 项 known failure ⇒ 基线文件无内容可写 |
| `layout.unregistered`（**INFO 非 WARNING**） | 4 | `_lib/core/rddf_layout.py::RDFF_LAYOUT` | 本仓 `.rddf/{analysis,audits,handoffs,wt-backup}` 未登记；诊断器自称 advisory（user-owned directory is allowed） |

## commit 门禁的取舍（为什么 `verify_commands` 不含 ctest）

`.rddf/commit-gate.json` 只声明 **9 条确定性命令**（8 个治理脚本 + `openspec validate --specs`），
**不含 ctest 的执行**。理由（2026-12-14 实测，共享机 load 波动 2 ~ 38）：

| 场景 | 实测结果 |
|---|---|
| load 2.0 ~ 2.6（自然负载） | 全量 ctest **3 轮 × 369 全绿** |
| load 7 ~ 26（本机其他会话编译） | **间歇 1 个失败**（轮次间不同测试） |
| load 31 ~ 38（叠加 24 个压测进程） | **2 ~ 4 个失败**（`test_timer_service` ×3、`test_tool_parallel_execution`、`test_skill_interpreter`、`test_temporal_agent_signal_callback`） |

⇒ 本仓 ctest 套件里仍有 ≥4 个**负载敏感的时序断言** ⇒ 把它写进 commit 门禁 =
「机器一忙就拦提交」⇒ 门禁会被习惯性绕过（比没有门禁更糟）。
⇒ **产品测试的执行留在会话工作流**（10 条门禁清单，见 ADR-0093 的 handoff 契约），
commit 门禁只保证**确定性**的那部分全绿。

⚠️ 本次已修掉 3 个同类的负载敏感测试（详见各自的 commit）：
`test_chat_session_consumer`（**根因在产品**：EOF 判定只看 poll、不看 `std::cin` 的流状态）、
`test_streaming_real_delta`（比值判据 → 与首批延迟无关的绝对裕量判据）、
`test_tool_registry_concurrency`（批均值 → 逐次采样的中位数）。
**剩余 4 个待修**（下一轮）：`test_timer_service`（3 处 `wait_until(…, 200ms)`）、
`test_tool_parallel_execution`（`parallel_ms < single_ms * 1.5` 比值）、
`test_skill_interpreter`、`test_temporal_agent_signal_callback`。
⇒ 修完这 4 个之后，`ctest` 才有资格进 commit 门禁。

## 与本仓既有契约的关系

- 本次**未改** `AGENTS.md`（364 行，ratchet 上限 364）⇒ 形态守卫仍绿。
- 本次**未改** 111 份提案的 5 段形态与状态分布（SHIPPED 67 · PARTIAL 17 · GATED 6 ·
  SUPERSEDED 12 · CANCELLED 8 · FUTURE-TRACKER 1）⇒ `tools/check_rddf_status.py` 仍绿。
- 本次**未改**任何历史 ADR / audit / superpowers 文档的原文（历史文档只加注，见
  `.rddf/reviews/adr-0093.md` §4 第 3 项）。
- 本次**未改**上游仓 `/workspace/main/rdd-workflow`（那是独立项目，有自己的 ADR / 评审 /
  单测流程；本仓只记录待办位置，不代改）。
