# 新会话启动提示词 — HydraForge（2026-12-14，遗留收尾后）

> 用法：新开会话，把下面「提示词正文」整段粘给 build agent（或先让它读本文件）。
> 文末「附」是本会话沉淀的关键上下文，粘提示词时可一并给它。

---

## 提示词正文

```
【任务】完成 HydraForge 剩余的**工具侧遗留**（R1 ~ R2），并把**产品侧遗留**（R3 ~ R4）
的处置结论落进台账；每项完成后跑门禁并 commit（commit message 必含 [Reverse Indicator]
五字段）。**先做只读盘点复核起点状态**，再动手。

【项目】/workspace/main/HydraForge（C++20/23，CMake；角色 builder）。
⚠️ 本机是**共享机器**：load 在 2 ~ 38 之间波动（其他会话在编译别的项目；本机同时有
多条 opencode 进程，其中至少一个在同仓操作并**自行 push**过）。
⇒ timing 类测试单次结果不可信，判定要看多轮 + 记录当时的 load。

【起点状态（2026-12-14 收盘，已验证）】
- 工作树干净；**未推提交 0 个**（远端 refs/heads/main == 本地 HEAD）。
- ctest：`-LE must_realllm` **369/369 PASS**；`-N` 总 **382**（must_realllm **13 项**
  本机无 API key ⇒ **未跑**，CI 亦主动 skip —— 不是「通过」）。
- **housekeeping ctest 21 个**（含 3 个本会话新增的自检）。
- 治理脚本 8 个 + `openspec validate --specs`（132 passed）全绿。
- ADR：**93** 份（Approved 69 / Partial 10 / Proposed 11 / NotImpl 1 / Superseded 2）。
- 提案：**111** 份（SHIPPED 67 · PARTIAL 17 · GATED 6 · SUPERSEDED 12 · CANCELLED 8 ·
  FUTURE-TRACKER 1）⇒ OPEN / BLOCKED 已清零；**非终态 24 份全是历史路线图债**。
- `AGENTS.md`：**364 行**（硬顶 400，ratchet 上限 364）。
- `rddf doctor`：**0 CRITICAL · 171 WARNING · 6 INFO**（320 → 171，逐类已分诊落账）。
- **commit 门禁已声明**（`.rddf/commit-gate.json`，9 条确定性命令）⇒ commit 会自动跑
  这 9 条，**不过即拒**（本次实测确实拦住了东西）。

【本会话建立的契约（必读，否则会撞守卫）】
1. **ADR-0093**（✅ Approved）：`AGENTS.md` = agent 运行时契约 **+ 入口索引**，
   **不承担** ship 流水账 / 会话日志 / 判据正文 / 操作手册 / 模块陷阱 / 计数类状态快照。
   落点路由见其 §D3；行数硬顶 400（`CEILINGS`），ratchet 只减不增；回滚路径见 §D7
   （上调必须 `CEILINGS`→`TARGETS`→`.rddf/reviews/adr-0093.md` §5 登记**三步同 commit**）。
2. **形态守卫** `tools/check_agents_md_shape.py`（ctest `housekeeping_agents_md_shape`）：
   覆盖 **10 个落点 / 29 份文件**（新增 `.rddf/audits/` 7 份 + `.rddf/handoffs/` 14 份），
   **七条判据**（ratchet+硬顶 / 禁日期节 / 禁别名节（覆盖 `##`–`####`）/ 退役段纯指针 /
   索引表与正文编号多重集一致 / MAX_SLACK / **⑦ 目录型落点：每个 `*.md` 都必须登记**）。
   ⚠️ 判据 ⑦ 的含义：在 `.rddf/audits/` / `.rddf/handoffs/` 里**新建文件必须同时**
   在 `TARGETS` 登记（上限 = 实测行数）⇒ 否则当场红。
3. **迁移逐字性** `tools/verify_agents_migration.py`（`housekeeping_agents_migration_fidelity`）：
   `git show <迁移前>:AGENTS.md` 的段 == 当前迁入段（list 相等）。历史不可得则 SKIP 不假红。
4. **提案台账** `tools/check_improvement_ledger.py`（`housekeeping_improvement_ledger`）
   + **新增判据 4**：索引文件里每个 `.md` 链接必须能解析到**真实文件**（相对 `.rddf/`）。
   自检见 `housekeeping_improvement_ledger_selftest`。
   **新建提案一律用** `python3 tools/new-improvement.py <name> --priority "🟠 P2" --topic "…"`。
5. **历史文档不改原文**：`adr-0089-*` / `docs/audits/` / `docs/superpowers/` 里的旧表述
   按 ADR-0093 §D5.2 **加日期化注**，不原地改写（改即否认当时做过什么）。
6. **【新】commit 门禁**：`.rddf/commit-gate.json` 已声明 9 条**确定性**命令
   （8 个治理脚本 + `openspec validate --specs`）⇒ **不含 ctest**（理由见 R1）。
   ⚠️ `git commit` 必须**单独成段**：`git add` 与 `git commit` 分两次调用，命令串里
   不要带 `cd` / `&&`（门禁按 workdir 判暂存区与写集 ⇒ 复合命令会被拒）。
7. **【新】提案索引的链接形态**：`.rddf/improvements/<name>.md`（相对 `.rddf/` 解析）。
   生成器 `tools/gen-improvement-index.py` 与 `tools/new-improvement.py` 是**唯一写入口**
   ⇒ 改链接形态改这两个，不要手改生成段。
8. **【新】deferral 登记约定**：写「另案 / 另立 / 另行立项」必须**同一行**带
   「已登记：<slug>」或「backlog：<topic>」；存量噪音一次性登记进
   `.rddf/deferral-exemptions.txt`（⚠️ **整行路径 + 上一行独立注释写理由** ——
   行尾注释会被解析器当成路径的一部分）。
9. **【新】计数测量口径**：`tools/doc_metrics.py` 测的是**最近一次配置**的 build 目录
   （`CMakeCache.txt` mtime 最新者）⇒ 计数声明与实测同源（`build/` 与 `build-test/`
   的测试数不同，别写死某个目录）。

【任务清单 —— 按可执行性分三档；先做 R1/R2（工具侧），R3/R4 需要用户裁决】

── R1（P0，本仓可做，~2~4h）剩余 4 处负载敏感断言 ⇒ 修完后 ctest 才有资格进门禁
  实测（共享机）：load 2.0~2.6 时全量 3 轮 × 369 全绿；load 7~26 **间歇 1 个失败**；
  load 31~38 **2~4 个失败**。失败项（合成负载下复现）：
  ① `tests/test_timer_service.cpp:54 / :106 / :237` —— `wait_until([&]{…}, 200ms)`
     绝对窗；改法参考本会话已修的 3 例（**换判据形态，不放宽阈值**）。
  ② `tests/test_tool_parallel_execution.cpp:132` —— `parallel_ms < single_ms * 1.5`
     比值（并行 vs 串行在负载下失去优势 ⇒ 比值本身无意义 ⇒ 考虑「报数不断言」，
     同 `test_tool_registry_concurrency` 的既有先例）。
  ③ `tests/test_skill_interpreter.cpp:1233` —— `raw->generate_calls == 1`（计数断言；
     失败路径疑似上游超时 ⇒ 先查根因再定判据）。
  ④ `tests/test_temporal_agent_signal_callback.cpp:111` —— `ok_count == 1`（同上）。
  判据：每个改完的测试在**合成负载**下多轮全绿 + 记录当时 load；每个改过的断言配
  1 组「改阈值必红」的突变体；全量 ctest 在自然负载下 3 轮全绿。
  ⚠️ 改法必须是「增强区分度」而非「放宽判据」（本会话 3 例的先例：把估计量从
  「批均值 × best-of-N」换成「逐次采样的中位数」；把「比值」换成「与调度延迟无关的
  绝对裕量」）。

── R2（P1，本仓可做，~30min）4 处自有代码 TODO **不在任何守卫的扫描面内**
  `rddf doctor` 的 review-debt 只扫 `.py/.sh/.bats` ⇒ C++ 里的 TODO **无守卫**。
  ① `pdk/llama_engine/src/inference_arch.cpp:63 / :104 / :163`
     —— 「TODO: C14 编码 — 委托 llama.cpp prefix cache / KV cache / sampling」
  ② `include/agenticdsl/cognitive/simple_orchestrator.h:12`
     —— 「TODO(mvp) 清理」（文件头元数据行）
  判据：逐条给出**去向**（加 ticket id / 划掉 + 说明 / 登记为提案），
  并**实测**上游 review-debt 的扫描面（`.cpp` 是否能扩 ⇒ 那是上游口径问题，
  本仓只记录，见 R6）。

── R3（P2，产品路线图债，需用户/作者裁决）24 份非终态提案
  工具治理**已覆盖**（`tools/check_rddf_status.py` 绿 ⇒ 状态分布合规）；剩下的是
  **产品执行**，不是工具债。分布（实测）：
  · ⏸ GATED **6**：`from-roadmap-phase-7-control-{client,prompts,resources,stdio,token,tools}`
    ⇒ 明确「Phase 7，不启动」⇒ 需用户确认：继续挂起 / 转 CANCELLED / 启动 Phase 7。
  · 🔍 FUTURE-TRACKER **1**：`fork_join_dsl_migration`（phase-6b）。
  · 🟡 PARTIAL **17**：phase-6c 5 份 / pi-alignment P1·P3 4 份 / wave-1 / post-6c /
    自由 phase 2 份 / 自进化 · L2 指标 2 份 ⇒ 每份文件里自带「还剩什么」清单。
  ⇒ **不要**替用户决定做哪个；先把清单整理成可裁决的表，再问。

── R4（P2，活路线图）手写路线图 15 行（`.rddf/improvement-suggestions.md`
  的「当前路线图工作流」表）：Phase 0 → post-4，优先级 P0~P2，含
  `rddf-status-governance` / `dsl-test-first-harness` / `coding-agent-turn-loop` /
  `coding-agent-tool-protocol` / `fix-dsl-assert-jump-target`（Phase 0/1，🔴 P0）……
  ⇒ 与 R3 交叉（同一批提案的两个视图）⇒ 一起整理、一起问。

── R5（P3，上游仓 `/workspace/main/rdd-workflow`，本仓只记录不代改）
  6 类待办的**精确位置**已落在 `.rddf/audits/2026-12-14-rddf-doctor-triage.md`
  （157 条 = 上游要求 111 份提案改 frontmatter，而上游自己的 rdd-builder SKILL.md
  写的是「5 段 Markdown 是 canonical」⇒ **上游内部不一致**；另 5 类是 layout /
  schema 路径 / ADR 命名假设 / baseline 脚本）。
  ⚠️ 上游是**独立项目**（有自己的 ADR / 评审 / 单测流程）⇒ 不要在本仓会话里改它。

── R6（P3）`rddf doctor` 剩余 171 条 = 157（上游口径）+ 14（本仓不做 5 类 / 上游待办）
  ⇒ **无未分类项**；「本仓不做」的 5 类及理由都在分诊记录里。
  ⚠️ 其中「本仓不做」的两类**可以重新考虑**（需用户裁决）：
  · `roadmap.md` 缺失 —— 现在不做是因为它的唯一写入方会**改写 AGENTS.md**
    ⇒ 会破 ADR-0093 的 ratchet；若上游改成不写 AGENTS.md，这条即可解。
  · `review-debt` 的 2 处误报 —— 现在不做是因为**改源码来躲 grep** 更糟；
    真正的解法是上游口径（spoke 仓无法登记 `_VOCABULARY_FILES`）。

── R7（P3）commit 门禁是否纳入 ctest
  ⇒ **前置条件 = R1 全部修完**。届时更新 `.rddf/commit-gate.json`（加一条
  `["ctest","--test-dir","build-test","-LE","must_realllm","-j4"]`），
  并把「为什么当时不含」的实测依据留在分诊记录里（不要删，它是决策凭据）。

【门禁命令（每项完成后全跑；前 9 条 = commit 门禁自动跑的那 9 条）】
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
  # 额外（非常驻门禁，但本会话用过）：
  rddf doctor                      # 诊断（0 CRITICAL · 171 WARNING 是当前基线）
  python3 scripts/check-known-defects.py

【不要做的事】
- ❌ 往 `AGENTS.md` 加正文（形态守卫会红；它的内容边界由 ADR-0093 D1–D7 裁决）。
- ❌ 原地改写历史文档（ADR-0089 / docs/audits / docs/superpowers）—— 用加注。
- ❌ 手工新建提案（漏任一处会让 `housekeeping_improvement_index` 或
  `housekeeping_improvement_ledger` 红）；用 `tools/new-improvement.py`。
- ❌ 凭「单次跑绿」判定 timing 类测试稳定（本机 load 2~38 波动）。
- ❌ 在没验证判别力的情况下声称守卫有效 —— 每个新判据至少配 1 组「改 1 字符必红」的
  突变体（本会话的 4 次自检都是这么做的：commit 门禁 / 形状守卫 / 台账守卫 / 场景 4）。
- ❌ 在 R1 完成前把 ctest 加进 `.rddf/commit-gate.json`。
- ❌ 改上游仓 `/workspace/main/rdd-workflow`（独立项目）。
- ❌ 改 `.rddf/deferral-exemptions.txt` 的格式（整行路径；理由写独立注释行）。
- ❌ 改 `.rddf/audits/` / `.rddf/handoffs/` 下的文件而**不**在形态守卫 `TARGETS`
  里登记（判据 ⑦ 会当场红）。
```

---

## 附：4 条值得跨会话记住的沉淀

1. **「提到 ≠ 声明」是本仓反复出现的判据缺陷类**（本会话修了两处同族）：
   `docs_drift_audit` 场景 4（在 ADR 正文里找状态词，不分「本文档状态」与
   「引用他文档状态」）+ 提案台账守卫（只比对链接的文件名 stem，不解析路径 ⇒
   126 处断链放行）。⇒ 写守卫时，「声明」必须**同名同层**地定位。
2. **诊断器会先于你想起来咬人**：`rddf doctor` 的 320 条 WARNING 里，真正要动手的
   只有 7 类；剩下的是「上游口径」与「本仓有意分歧」。⇒ 先分诊再动手，
   别把 320 条当 320 个任务。
3. **commit 门禁的价值在「确定性」**：把 ctest 写进门禁看起来更严，但共享机上
   负载敏感断言会变成「提交被拦」⇒ 门禁被习惯性绕过（比没有门禁更糟）。
   ⇒ 门禁只放确定性命令；产品测试留在会话工作流。
4. **负载敏感断言的修法是「换判据形态」，不是「放宽阈值」**（本会话 3 例）：
   · 批均值 × best-of-N → **逐次采样的中位数**（一次 deschedule 只污染 1/3000 样本）
   · 比值（first/total）→ **与调度延迟无关的绝对裕量**（首批延迟 D 会被分子全额计）
   · 语义判据 + 时序判据**并列**（语义那条不依赖墙钟）
   ⇒ 每次都要配「改阈值必红」的突变体，证明没把判据改成恒绿。
