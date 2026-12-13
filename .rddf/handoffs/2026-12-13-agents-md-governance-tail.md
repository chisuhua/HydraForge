# 新会话启动提示词 — HydraForge（2026-12-13，AGENTS.md 治理收尾后）

> 用法：新开会话，把下面「提示词正文」整段粘给 build agent（或先让它读本文件）。
> 文末「附」是本会话沉淀的关键上下文，粘提示词时可一并给它。

---

## 提示词正文

```
【任务】推进 HydraForge 的剩余任务。先做只读盘点（含门禁基线），再按 P0→P3 逐项处理；
每项完成后跑门禁并 commit（commit message 必含 [Reverse Indicator] 五字段）。

【项目】/workspace/main/HydraForge（C++20/23，CMake；角色 builder）。
⚠️ 本机是**共享机器**：load 在 6~29 之间波动（其他会话在编译别的项目）。
⇒ timing 类测试单次结果不可信，判定要看多轮 + 记录当时的 load。

【起点状态（2026-12-13，已验证）】
- 工作树干净；**未推提交 1 个**（`f1851b80` 修第 7 个 flaky）—— 先确认是否已推。
- ctest：`-LE must_realllm` **366/366 PASS**；`-N` 总 379（含 must_realllm）。
- 治理脚本 8 个全绿（命令见下）。
- ADR：**93** 份（Approved 69 / Partial 10 / Proposed 11 / NotImpl 1 / Superseded 2）。
- 提案：**111** 份（SHIPPED 67 · PARTIAL 17 · GATED 6 · SUPERSEDED 12 · CANCELLED 8 ·
  FUTURE-TRACKER 1）⇒ **OPEN / BLOCKED 已清零**；非终态 24 份全是历史路线图债。
- `AGENTS.md`：**364 行**（硬顶 400，ratchet 上限 364）。

【本会话建立的契约（必读，否则会撞守卫）】
1. **ADR-0093**（✅ Approved）：`AGENTS.md` = agent 运行时契约 **+ 入口索引**，
   **不承担** ship 流水账 / 会话日志 / 判据正文 / 操作手册 / 模块陷阱 / 计数类状态快照。
   落点路由见其 §D3；行数硬顶 400（`CEILINGS`），ratchet 只减不增；回滚路径见 §D7
   （上调必须 `CEILINGS`→`TARGETS`→`.rddf/reviews/adr-0093.md` §5 登记**三步同 commit**）。
2. **形态守卫** `tools/check_agents_md_shape.py`（ctest `housekeeping_agents_md_shape`）：
   覆盖 8 个落点，五条判据（ratchet+硬顶 / 禁日期节与别名 / 退役段纯指针 /
   索引表与正文编号多重集一致 / MAX_SLACK）。
3. **迁移逐字性** `tools/verify_agents_migration.py`（`housekeeping_agents_migration_fidelity`）：
   `git show <迁移前>:AGENTS.md` 的段 == 当前迁入段（list 相等）。历史不可得则 SKIP 不假红。
4. **提案台账** `tools/check_improvement_ledger.py`（`housekeeping_improvement_ledger`）+
   **新建提案一律用** `python3 tools/new-improvement.py <name> --priority "🟠 P2" --topic "…"`
   （一条命令做齐 `## Status:` / 生成段 / 手写表，并自检两个守卫）。
5. **历史文档不改原文**：`adr-0089-*` / `docs/audits/` / `docs/superpowers/` 里的旧表述
   按 ADR-0093 §D5.2 **加日期化注**，不原地改写（改即否认当时做过什么）。

【任务清单（按优先级，每项都给了路径与判据）】

P0 — 先确认 `f1851b80` 是否已推送
  `git rev-list --count @{u}..HEAD`；未推则 `git push origin main`（**推前问用户**）。

P1 — 修 `docs_drift_audit` 场景 4 的「提到 ≠ 声明」判据缺陷（~30min）
  病：`tools/docs_drift_audit.py` 在 ADR 正文里找状态词时**不区分「本文档状态」与
  「引用他文档状态」**。本会话踩过两次：ADR-0093 提「adr-0089-v1-4:5 = ✅ Approved」
  被当成本文档声称 Approved，进而去 src/include 查它「声称实现的类」；另一类
  `D<n>` 决策编号误判已用 `re.fullmatch(r"D\d+")` 修。
  路径：`extract_classes_from_adr()` 附近 + `scan_scenario4` 的状态词提取。
  判据：① 造一份**引用他 ADR 状态**的 ADR 草案 ⇒ 不得报 drift；
        ② 本文档真写 `✅ Approved` 但类不存在 ⇒ **仍须报 drift**（不能把检测关掉）；
        ③ 全量 `python3 tools/docs_drift_audit.py` 仍 0 DRIFT 0 WARNING。
  风险：改判据会影响所有 ADR 的检测 ⇒ 必须跑全量看是否漏检。

P2 — `.rddf/audits/` 与 `.rddf/handoffs/` 是 D3 的路由落点但**无守卫**（~40min）
  病：ADR-0093 §D3 把「会话工作日志」路由到这两个目录，但它们连「禁日期形态节」都
  没校验 ⇒ 会成为下一个无守卫堆放场（`engineering-patterns.md` 当初就是这样）。
  路径：把两者纳入 `check_agents_md_shape.py` 的 `TARGETS`（per-file 上限 = 当前实测）
  或新建轻量守卫；共享「禁 `##`–`####` 级 `<日期>` 节 + 禁别名节」判据。
  判据：① 基线全绿；② 在任一文件追加 `## Changelog` ⇒ 红；③ 追加 `### 2026-12-13 …` ⇒ 红。
  注意：这两个目录的文件很多且形态各异 ⇒ 先实测再定 per-file 上限，别一刀切。

P2 — 扩展别名表（~15min）
  `LOGBOOK_SECTION_RE` 目前不命中 `## Change History` / `## Journal` / `###` 级标题。
  ADR-0093 §D6 已声明「防复发非穷尽式」，所以这是**可选加固**，不是缺陷。

P3 — 5 处历史 dangling 引用（**需用户决定改不改**）
  `docs/audits/2026-09-29-…:773`、`docs/superpowers/plans/2026-07-10-…:226`、
  `docs/superpowers/plans/2026-09-11-…:783`、`docs/superpowers/specs/2026-06-25-…:87/:255`
  现状：按 §D5.2「历史不改原文」保留。改 = 提升可读性；不改 = 保真。**问用户**。

P3 — `.rddf/state/builder/*.json` 的历史「AGENTS.md sync」文本（**本仓无写权**）
  本仓可写的 7 处已改（`52790dad`）；**上游模板** `skills/rdd-builder/**` 生成
  `next_phase_entry_action` 时仍会写「AGENTS.md sync」⇒ 新建 change 时仍可能出现。
  需上游侧改，或接受。

P3 — 24 份非终态提案（历史路线图债，非工具债）
  PARTIAL 17 / GATED 6（Phase 7，不启动）/ FUTURE-TRACKER 1（`fork_join_dsl_migration`）。
  不在工具治理范围；要看路线图进度再定。

【门禁命令（每项完成后全跑）】
  ctest --test-dir build-test -LE must_realllm -j4
  python3 tools/adr_lint.py
  python3 tools/docs_drift_audit.py
  python3 tools/check_adr_status_parity.py
  python3 tools/gen-improvement-index.py --check
  python3 tools/check_rddf_status.py
  python3 tools/check_agents_md_shape.py
  python3 tools/verify_agents_migration.py
  python3 tools/check_improvement_ledger.py
  openspec validate --specs

【不要做的事】
- ❌ 往 `AGENTS.md` 加正文（守卫会红）；新内容按 ADR-0093 §D3 选落点，D3 未覆盖先补表。
- ❌ 原地改写历史文档（ADR-0089 / audits / superpowers）—— 用加注。
- ❌ 手工新建提案（漏任一处会让 `housekeeping_improvement_index` 或
  `housekeeping_improvement_ledger` 红）；用 `tools/new-improvement.py`。
- ❌ 凭「单次跑绿」判定 timing 类测试稳定（本机 load 6~29 波动）。
- ❌ 在没验证判别力的情况下声称守卫有效 —— 每个新判据至少配 1 组「改 1 字符必红」的突变体。
```

---

## 附：本会话的关键上下文（排查时用，不必粘进提示词）

### 1. 本会话修掉的 7 个 flaky —— 只有 1 个是产品 bug

| # | 测试 | 根因 | 类型 |
|---|---|---|---|
| 1 | `test_temporal_agent_signal_callback` | **`CallbackGuard` 的 decrement 不持锁 ⇒ barrier 丢失唤醒**（`InMemoryBus` 是对的，这个模式复制到 `WorkflowCallbackChannel` / `ChatSession` 两次都漏了锁） | 🔴 **产品 bug** |
| 2 | `test_skill_interpreter` 7.S29-1 | 固定 1ms 猜 timer 注册时机 | 测试假设 |
| 3 | `test_skill_interpreter` 7.8c | child 太短命，cancel 迟到 | 测试假设 |
| 4 | `test_chat_session_cancellation` | 绝对时间 100ms（实测抖到 111ms） | 判据阈值 |
| 5 | `test_tool_registry_concurrency` | 冗余的绝对 batch 时间（注释自己说比值才是承重的） | 判据阈值 |
| 6 | `housekeeping_stream_redaction_perf` | **单次**计时（轮间抖动 1.7×）⇒ 改 best-of-5 | 判据阈值 |
| 7 | `test_pdk_safe_exec` | `:42` 150ms / `:129` 70ms / T7 `with_timeout(100ms)` 跑 trivial fn | 判据阈值 |

**分布 1:6** ⇒ 下次遇到 flaky，先问「是产品 bug 还是判据阈值」，别默认后者。
修法一律「增强而非放宽」：拉开被测操作的时长差（区分度 3.3×→4×、14×→6×）或取 best-of-N。

### 2. ADR-0093 的评审链（供后续引用）

oracle 1 轮（根因 R1–R7）→ critic 3 轮（第 1 轮 **REJECT** 5 BLOCKER → 第 2 轮
**APPROVE_WITH_CONDITIONS** 0 BLOCKER → 第 3 轮 **APPROVE_WITH_CONDITIONS** 0 BLOCKER）
→ 作者签批 ✅ Approved。全部过程落 `.rddf/reviews/adr-0093.md`（含 §5 基线上调记录）。

### 3. 本会话建立/修改的守卫清单

| 脚本 | ctest | 作用 |
|---|---|---|
| `check_agents_md_shape.py` | `housekeeping_agents_md_shape` | 8 个落点的形态（ratchet + 硬顶 + 日期节/别名 + 纯指针 + 索引多重集 + MAX_SLACK） |
| `verify_agents_migration.py` | `housekeeping_agents_migration_fidelity` | 迁移逐字性（609 / 363 行 list 相等） |
| `check_improvement_ledger.py` | `housekeeping_improvement_ledger` | 手写路线图表（悬空 / 重复 / 标记提案必须登记） |
| `new-improvement.py` | —（入口） | 提案创建三步合一 + 自检 |
| `docs_drift_audit.py` | — | 已加 `D<n>` 过滤（另一类缺陷待修，见 P1） |
| `sprint-closeout.sh` | — | 收官提示语改为指向三处权威落点（掐断流水账复发源） |

### 4. 本会话文档产出的落点

| 内容 | 落点 |
|---|---|
| 判据正文（16 条工程模式） | `docs/architecture/engineering-patterns.md`（758 行，四字段头齐全） |
| 操作手册（真 LLM / 回归流程） | `docs/guides/testing.md`（379 行） |
| ship 流水账（2154 行里的 892 行） | `docs/archive/AGENTS-md-worklog-2026.md` |
| AGENTS.md 的分层归属 | `docs/GOVERNANCE.md` §1.6（新增，含修订记录） |
| 审稿过程 | `.rddf/reviews/adr-0093.md` |

### 5. 本会话对判据的两次纠错（同类缺陷，值得记住）

两次都是**「提到 ≠ 声明」**：
- `docs_drift_audit`：ADR 正文提到他 ADR 的 `✅ Approved` ⇒ 被当本文档状态；
- `check_improvement_ledger`：提案正文**提到** `<!-- ledger-required -->`（解释机制）
  ⇒ 被当**声明了**它（改为「必须独占一行」）。

⇒ 写守卫时：**声明与提及必须是两种可区分的形态**（独占行 / 章节锚），否则正文解释
机制的文字会激活守卫自身。
