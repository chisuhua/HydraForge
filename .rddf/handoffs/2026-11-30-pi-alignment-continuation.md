# 新会话交接提示词：Pi Agent 能力对齐（**Phase 1 已出口 → Phase 2 启动**）

> ⛔ **已被取代**（2026-12-01，Phase 2 的 2.0 / 2.1 核心 / 2.3 ship 之后）：
> 请改用 **`.rddf/handoffs/2026-12-01-pi-alignment-phase2-continuation.md`**。
> 本文件保留作历史（它描述的「Phase 2 全部待做」已不再成立）。

> **用法**：把本文件「## 一、把你的任务」到「## 十、建议的第一步」整段贴进新会话的第一条消息。
> **生成时间**：2026-12-01；代码基线 `e4bef8b`（Phase 1 全部收尾 commit 之后）。
> **开场报告**：若当前是 build agent，按角色矩阵先输出 `【角色: builder | source: ...】我可实施代码修改。`
>
> **与上一版交接的差别**：上一版（`eede763` 时点）把「#4/#5/#6/#37/#38 + T1/T2/T3」列为待办；
> 这些**已全部完成**，Phase 1 出口 5/5 达成。本次交接的任务不是收尾，而是**开 Phase 2**。

---

## 一、把你的任务

推进 HydraForge 的 **Pi coding-agent 能力对齐 —— Phase 2（上下文与记忆）**。工作目录
`/workspace/main/HydraForge`，分支 `main`。

**先读这四份文档**（按顺序，别凭记忆）：

| 文档 | 作用 |
|------|------|
| `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` | **现状态**：Phase 1 逐条兑现、覆盖率复算、出口判据结果、已知缺口与风险（唯一权威） |
| `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §一 + §四 | **计划态**：Phase 2 的 2.0–2.3、条目映射、出口门禁 |
| `.rddf/improvements/coding-agent-{model-metadata,context-assembly,compaction-v2,streaming-real}.md` | **提案态**：4 份 5-segment 草稿（What Changes / AC 在这里） |
| `docs/adr/adr-0090-*.md` + `docs/adr/adr-0091-*.md` | **判据权威**：`## 状态` + `§五 Verification` 的勾选状态（**改决策文本必须切 architect**） |

---

## 二、当前真实状态（每条都可用命令复核）

```bash
cd /workspace/main/HydraForge

# 构建 + 全量测试（约 40s + 70s）
cmake --build build-test -j4                                   # 期望：0 error
ctest --test-dir build-test -LE must_realllm -j2 \
      -E test_skill_interpreter --timeout 200                  # 期望：280/280 PASS

# 5 个守卫（全绿）
python3 scripts/check-known-defects.py                         # OK: 1 known-defect
python3 tools/gen-improvement-index.py --check                 # OK: 98 份提案一致
python3 tools/adr_lint.py                                      # ✓ 所有 ADR 通过
python3 tools/docs_drift_audit.py | grep SUMMARY               # 0 DRIFT
bash scripts/check-httplib-macro.sh                            # OK

# OpenSpec（当前 active = 0）
ls -d openspec/changes/*/ | grep -v archive | wc -l

# 真实 LLM（见 §七）
scripts/acceptance/phase1-coding-agent.sh --mock               # 零成本冒烟（管线 OK，判据 FAIL 属 mock 预期）
ctest --test-dir build-test -L must_realllm -R test_pdk_chat_session_harness_real_llm \
      --output-on-failure                                      # 需要 HYDRAFORGE_REAL_LLM_PROVIDER=qwen（见 §七）
```

**关键数字**（2026-12-01 实测）：

| 项 | 值 |
|---|---|
| ctest | **280/280 PASS**（`ctest -N` = 294；`-LE must_realllm` = 281，其中排除已知 flaky `test_skill_interpreter`；`-L must_realllm` = **13** 个 binary，需真实 key） |
| Pi 覆盖率 | **40.7%**（28.5/70；✅ 18 / 🟡 21 / ❌ 27 / ⚠ 4） |
| O1（✅ 累计） | **18**（Phase 1 出口门 ≥18） |
| Phase 1 出口 | **5/5 ✅**：覆盖率 40.7 ≥ 39 · O1 18 ≥ 18 · objective §六.1 真跑 ✅ · 回归不降 · 新增 case（真实 LLM = 2） |
| ADR-0090 | 🟡 Partial（未勾：**V7** 迁移期 fallback 标记 `EXTERNAL_DRIVEN_LOOP`、**V8** 契约同步 —— `entry_tool` 项未启动） |
| ADR-0091 | 🟡 Partial（未勾：**V5** 并行执行、**V7** fallback 的 `protocol=free_text` 标注键、**V8** 能力表驱动的 fallback） |
| OpenSpec active | **0**（6 个收尾 change 已归档：`turn-end-payload` / `harness-queue-semantics` / `tool-result-chain` / `transcript-enablement` / `session-dir-home-expand` / `phase1-real-llm-ctest`） |
| `.rddf/improvements/` | **98** 份，索引一致（`gen-improvement-index.py --check`） |

> **Phase 2 入口口径**：roadmap §一 表里的「Phase 2 入口 41.4%」是 **#18 移出 Phase 1 之前**的估算；
> 实测入口是 **40.7%**（#18 现归 2.2，仍为 🟡）。**出口门 ≥61% 不变**；出口上限请用
> baseline §三.1 逐条重算，不要直接沿用 63.6%。

---

## 三、已完成（不要重做）

### Phase 1 全量（1.1–1.7 + 收尾）

1.1 turn/run · 1.2 原生工具协议 · 1.3 用量账本 · 1.4a/b1/b2/b3 暴露度四档 + `tool_search` + 策略 + 审批缝 ·
1.5 会话持久化统一（JSONL 单写者）· 1.6 输出截断（50KB/2000 行 + 落盘）· 1.6b 工具注解 ·
1.7 ToolCoordinator 接进 chat 主路径 · **#4 turn.end 载荷** · **#5/#6 队列语义** · **#37/#38 结果结构 + 调用链** ·
**transcript 启用（D）** · **`~` 展开单源化** · **真实 LLM 的 ctest case ×2**。

### 关键 commit（`git log --oneline -20` 可看全）

| commit | 内容 |
|---|---|
| `e4bef8b` | 归档 `phase1-real-llm-ctest` |
| `8e2b4b5` | **真实 LLM ctest ×2**（`must_realllm`）+ helper 新增 `HYDRAFORGE_REAL_LLM_PROVIDER` |
| `14e61c3` | 修 SessionManager 在 cwd 写出字面 `~/` 目录（`~` 展开单源化） |
| `916414c` | **D**：chat 路径启用 SessionWriter（`conversation.*` 发射 + sink 析构/隔离修复） |
| `f662225` | **C 裁决**：ADR-0090 §二.6 `harness.*` **不落 transcript**（本 ADR 唯一一次实质决策变更） |
| `cd9013f` | **T1/T2/T3**：ADR-0090/0091 决策章三处表述订正（无决策变更） |
| `f395538` | **#37/#38**：`ToolResult` 加 `usage`/`details`/`chain_id` + `tool_chain.h`（嵌套继承、用量向父级累加） |
| `0d6fcf8` | **#5/#6**：steering 在 turn 边界注入 + 中止回吐未发送消息（ADR-0090 V5 勾选） |
| `60e2e45` | **#4**：`harness.turn.end` 载荷补 `text` + `tool_results` |

---

## 四、Phase 2 工作（4 条；2.0 → 2.1 → 2.2 有依赖，2.3 可并行）

> 每条都要走同一闭环：**OpenSpec change（5 文件，`validate --strict`）→ TDD 实施 → 全量测试 →
> as-built/baseline §三.1 同步（+ ADR 判据若适用）→ 5 守卫 → commit（带 `[Reverse Indicator]`）→ 归档**。
> 完成后必须更新 `.rddf/improvements/coding-agent-*.md` 的 `## Status`。

### 2.0 最小模型目录（估 2 天，**先做**）

- **提案**：`coding-agent-model-metadata`（本步只做 `#51` 的切片：`contextWindow` / `maxOutput` / 输入模态 / 价格）。
- **为什么先做**：2.2 的压缩阈值依赖 `contextWindow`（审计 S2 的依赖倒置）。不做它，压缩只能写死阈值。
- **验收**：`ContextCompactor` 阈值随模型变化；未知模型走保守默认且日志可查。
- **实现入口**：`src/core/context_compactor.h`（`contextWindow` 的消费者）；模型信息静态表 + provider 返回值覆盖。

### 2.1 请求组装（估 4 天）

- **提案**：`coding-agent-context-assembly`。条目 `#7–#12` `#16` `#17` `#62`。
- **范围**：system prompt 分段（preamble/tools/rules/docs/project_context/skills/cwd）+ 按名 patch；
  `AGENTS.md` 发现（工作目录 + 祖先链、`AGENTS.override.md`、`--no-context-files`）；
  `SYSTEM.md` / `APPEND_SYSTEM.md`；技能只注入 `name/description/path` + `/skill:<name>` 加载全文；
  会话内 model/thinking 变更落 entry；`context_edit` 改未来上下文、不改历史/计费。
- **验收**：验收任务中模型**改文件前先读项目规则**（可观测：先调用 `read AGENTS.md`，或内容出现在首个请求的 system 段）。
- **注意**：上下文文件**不受项目信任门控**（`#62`，与 Pi 一致）⇒ 必须在 `docs/security.md` 写明。

### 2.2 压缩 v2（估 6 天；**先过 ADR 门**）

- **提案**：`coding-agent-compaction-v2`。条目 `#19–#25` `#27` `#28` `#30` **+ `#18`**（usage entry）。
- **范围**：触发阈值按模型；三处检查点 + 跳过条件；切点白名单（**禁止切在 tool result**）；
  压缩边界记录声明 checkpoint；产物 = 追加 `compaction` entry（`summary`/`firstKeptEntryId`/`tokensBefore`）；
  迭代压缩；overflow 恢复一次；分支摘要。
- **⚠️ ADR 门（必须先裁决，不能 builder 自行改语义）**：现有实现是「生成临时文件再 rename」
  （`src/core/session_manager.cpp` 的 `compact`），ADR-0079 明确写了「JSONL 只追加，**compact 除外**」
  （`adr-0079-unified-session-4scope.md:126-129`、`:227`）。改成「追加 compaction entry、不重写文件」
  **改变了 on-disk 语义** ⇒ 走 architect（ADR-0079 amendment 或新 ADR）+ 作者批准 + 24h cooling-off。
- **验收**：>1.2× 上下文的长任务压缩后继续完成；`/tree` 能看到原始消息；换枝产生 branch_summary；
  压缩后首轮 `tools` 声明与压缩前一致。
- **证据锚点**：`src/core/session_manager.cpp` 的 compact 路径、`src/core/context_compactor.h`。

### 2.3 真实流式（估 4 天，与 2.0/2.1 无依赖，可并行/后置）

- **提案**：`coding-agent-streaming-real`（接管 `adr-0072-d1-stream-v2-true-streaming` /
  `fix-stream-handle-utf8-chunk-boundary` / `fix-stream-handle-sink-lifecycle`）。
- **范围**：provider 层 HTTP 增量读取（SSE chunk → delta），不再「阻塞拿全文再切片」；
  UTF-8 按码点切分；sink 生命周期 RAII；`message_update` delta-only；中止停止上游读取。
- **验收**：首 token 延迟 < 完整响应时间的 30%（同 prompt 对比）；CJK 无乱码；**TSan 0 warning**。

### Phase 2 出口（roadmap §四）

| 判据 | 阈值 |
|---|---|
| 加权覆盖率 | **≥ 61%** |
| O1 计数 | ✅ 累计 **≥ 39** |
| 验收任务 | objective §六.1 **压缩后仍完成**；**规则文件生效**（2.1 的可观测判据） |
| 回归 | **drop_ratio ≤ 5%** |

> ⚠️ 现有验收脚本 `scripts/acceptance/phase1-coding-agent.sh` 只覆盖 Phase 1 的三步工具链。
> Phase 2 出口要求「压缩后完成任务」与「规则文件生效」⇒ 需要扩脚本或新增 `phase2-*` 脚本
> （属 2.2 / 2.1 的交付物，不要到出口前才补）。

---

## 五、已知问题（**按类别，别混着改**）

### A. 文档 / 判据（需要 architect 或 planner，builder 不擅自改）

1. **ADR-0091 的两处行号锚点已失效**（T3 遗留）：§二.5 的订正注与 §五 V10 里写
   `chat_session.cpp:315`（声明）/`:318`（拷贝），**现实际是 `:341`（`HarnessConfig hcfg;`）/
   `:344`（`hcfg.tools = agent_cfg.tools;`）** —— 偏差正好等于 #5/#6 在该区域新增的 26 行。
   属**纯锚点订正、无决策变更**，但仍按流程走 architect（或与下一次 ADR 修订同批）。
2. **`manifest.entry_tool` 契约修订未启动**（ADR-0090 §二.11 / §七.2）：决策源是
   **ADR-0052 §决策 1 示例 `:61` / §决策 2 必填字段 `:87`** 与 **ADR-0053 `:82`/`:101`/`:131`**
   （**不是** ADR-0082 —— 它 0 次提及 `entry_tool`）。需独立 change。
3. **ADR-0090 V7/V8、ADR-0091 V5/V7/V8 未勾**：都是判据而非 Phase 2 条目。
   V7（`EXTERNAL_DRIVEN_LOOP` 标记）、0091 V5（并行）、0091 V7/V8（fallback）—— 谁先落地谁勾。

### B. 环境 / 外部依赖

4. **DeepSeek 余额为负**（HTTP 402）⇒ 真实验收与 `must_realllm` 用 **DashScope qwen-plus**
   （`HYDRAFORGE_REAL_LLM_PROVIDER=qwen`）。
5. **examples 树的 frozen helper 不认 `HYDRAFORGE_REAL_LLM_PROVIDER`** ⇒ 只有 DashScope 的机器上
   `examples/pdk_chat_demo/tests` 的 4 个 `test_e2e_real_llm*` 仍会因 DeepSeek 402 失败（既有，非回归）。
6. **standalone PDK 仓库未做实际构建验证**（只做了 `sync-pdk.sh` 的 DRY_RUN 漂移校验）。

### C. 代码边界（新增功能时别踩）

7. **transcript 的目录边界**：`enable_transcript=true` 且 `persist_dir` 与 `transcript_dir` **都为空**时，
   writer 目录会退化成相对路径 `transcripts/`（落在 cwd）。当前无测试、无文档。
   ⇒ 下一批动 transcript 时补守卫（回退到 `persist_dir` 或显式报错）。
8. **`ToolCoordinator` 仍是两条路径**：chat 主路径走执行回路（`tool_call_executor.h`），
   DSL/`loop_agent` 路径走 Coordinator ⇒ 校验与审计尚未统一（ADR-0091 §七.2）。
9. **`ToolMetadata` 只能末尾追加**（全仓 115 处位置聚合初始化）。
10. **`test_skill_interpreter` 是高负载 flaky**（单跑 PASS）⇒ 全量门禁显式 `-E`，**不要删**。

---

## 六、硬约束（违反会卡在门禁上）

### 构建与测试

- `cmake -S . -B build-test` 之后 `cmake --build build-test -j4`。
- 全量门禁：`ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`。
- **新增测试文件后必须重跑 `cmake -S . -B build-test`**：`tests/CMakeLists.txt` 用 `file(GLOB)`，
  不重新 configure 新 binary 不会进 ctest（会表现成「新测试没跑」）。
- **改了配置 / 默认值 / 头文件之后必须跑全量**（曾因只跑相关目标，把 `test_chat_session` 的失败漏到下一次）。

### commit 规范

- 每个 commit 带 `[Reverse Indicator]` 5 字段：`+ new_up` / `- old_down`（drop_ratio）/ `failure_traces` /
  `ablation` / `context_ids`。
- **`git commit` 必须单独成一条命令**（`plugins/commit-gate.ts` 拒绝与 `;` `&&` `|` 拼接）：
  `git add <paths>` 一次调用 → `git commit -F <msg 文件>` 另一次调用。
- **`git push` 必须等用户确认**（一次确认只覆盖当时那些 commit）。
- **每个 commit 都要能独立构建**：暂存前先 `git status`，别把「依赖后一个 commit」的测试一起暂存。

### ADR 流程

- ADR `## 状态` / 决策条款 / on-disk 语义的修改 ⇒ 切 `architect` + 作者批准 + 24h cooling-off。
- **判据勾选（`- [ ]` → `- [x]`）+ 写证据**属**事实登记**，可在 builder 角色做，但要在「实现现状」表补证据。
- 改 ADR 之后必须跑 `python3 tools/adr_relationships.py` 重生成 `docs/adr-management/relationships.md`。
- **不要重开 C 裁决**：`harness.*` **不落 transcript** 是作者裁决（ADR-0090 §二.6，2026-11-30），
  且有测试钉死白名单（`tests/test_pdk_chat_session_transcript.cpp`）。要改必须走新裁决。

### OpenSpec

每个实施批次建 `openspec/changes/<date>-<name>/`（5 文件：`.openspec.yaml` / `proposal.md` / `design.md` /
`tasks.md` / `specs/<name>/spec.md`），`openspec validate <name> --strict` 必须 valid；
完成后 `git mv` 到 `openspec/changes/archive/`（archive 目录在 `.gitignore` 内 ⇒ 归档不进 git，
但要在 `docs/active-status.md` 与交接里登记）。

---

## 七、真实 LLM 验收（「mock 之外」的唯一出口）

```bash
# 现状：DeepSeek 余额为负（402）⇒ 用 DashScope qwen-plus
export HYDRAFORGE_REAL_LLM_PROVIDER=qwen
export DASHSCOPE_API_KEY=sk-...

# 1) 端到端验收（7 条机判；换 Phase 2 的验收任务时同步改脚本）
scripts/acceptance/phase1-coding-agent.sh --provider qwen --model qwen-plus --keep

# 2) harness 契约的 must_realllm 两例（真实 provider 下断言我方的 turn 计数 / 声明集 / 回填）
ctest --test-dir build-test -L must_realllm -R test_pdk_chat_session_harness_real_llm --output-on-failure
```

**helper 语义**（`tests/test_helpers/real_llm_env.h`）：

- `HYDRAFORGE_SKIP_REAL_LLM=1` ⇒ `must_realllm` **FAIL**（不允许 mock 冒充）；
- `HYDRAFORGE_REAL_LLM_PROVIDER=deepseek|minimax|qwen` ⇒ **显式选定**，缺对应 key 即解析失败、**不回退**；
- 无 override 时走隐式链 `DEEPSEEK_API_KEY` → `MINIMAX_API_KEY`（**qwen 不在隐式链**，故意如此）。

**为什么必须保留这条**：Phase 1 曾两次由真跑抓到 mock 测不到的阻断缺陷 ——
① 工具参数从未展平（`args["input"]` vs `args["path"]`）；② `assistant.tool_calls` 从未回填。
**每次改动工具执行链 / 请求组装 / harness 循环后，先跑 `--mock` 冒烟；涉及协议/参数时再真跑。**

---

## 八、已踩过的坑（照抄结论，别重新踩）

1. **`IToolRegistry::list_metadata()` 按值返回整表** —— 对它取元素地址（`&meta`）会悬垂；
   要拿元数据就**每批次拷一份**快照（`tool_call_executor.h` 的 `meta_by_name`）。
2. **`HarnessConfig::tools` 为空 = 全部已注册工具**，而 `ToolRegistry` 默认注册了内置工具
   （`web_search` / `get_weather` / `calculate`）⇒ 想断言「未声明工具时 `tools` 为空」必须先
   `unregister` 这些内置工具（`8e2b4b5` 的真实教训）。
3. **demo 的 stdin 按行读**（`getline`）—— 多行 prompt 会被拆成多条用户消息；验收脚本必须单行。
4. **`deepseek-v4-flash` 触发 reasoning mode**（`content` 永远为空）⇒ 用 `deepseek-chat` 别名。
5. **事件单点发射**：`ToolCoordinator` 进主路径后由它发 `tool.execution.*`，执行回路**只在本地拒绝
   （hidden / 审批 / 未注册）时**才发 —— 否则同一次调用两份事件。
6. **C++ 成员初始化顺序**：`bus_(std::move(bus))` 之后再 `std::move(bus)` 传给成员会拿到空指针
   ⇒ 用已经初始化好的成员（`bus_`）。
7. **`bc` 未安装** —— 脚本里别用 `| bc` 求和，用 `python3 -c 'sum(...)'`。
8. **测试 tag 不能用 `[#34]`**（Catch2 保留以非数字/字母开头的 tag）⇒ 用 `[pi-34]`。
9. **事件是异步分发的**：写盘/断言前必须 `bus->wait_for_drain()`（`flush_transcript()` 就是这么做的），
   否则「刚 emit 的行还没进 writer 缓冲」。
10. **`SessionWriter::stop()` 的顺序不能改**：`wait_for_drain → unsubscribe → notify → join → flush_sync`
    （原实现丢 token 不退订 + 不刷尾批 ⇒ UAF + 丢记录）。
11. **`ToolResult::usage` 与 `tool_chain::Scope` 是「自身 + 子调用」口径**：工具若在返回 JSON 里既写
    `usage` 又调 `add_usage` 会**双计**；只选一种。
12. **`~` 展开只走 `src/common/utils/path_expansion.h::expand_home_path`**（单一实现）；
   不要再写本地 `expand_home`。
13. **`SessionManager` 的 `dir()` 已是展开后的真实路径**；若新增消费方，直接用 `dir()`，别再展开一次。

---

## 九、权威分层（别在三处重复登记同一个缺口）

| 层 | 权威文件 | 回答什么问题 |
|----|----------|--------------|
| 判据层 | ADR `## 状态` + `§五 Verification` 勾选 | 这份决策的验收判据兑现了没有 |
| 条目映射层 | `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二 / §四 | Pi 的哪条机制没到位、归谁 |
| 排期层 | `.rddf/improvements/coding-agent-*.md` 的 `## Status` | 什么时候做、还剩什么 |
| 数据源 | `docs/research/2026-11-27-pi-capability-baseline.md` §三.1 | 覆盖率与阶段列的**唯一**数据源（每个 Phase 出口必须更新） |

---

## 十、建议的第一步

1. **复核基线**：跑 §二 的五条命令（构建 / 全量 ctest / 5 守卫 / OpenSpec / `--mock` 冒烟），
   确认仍是 **280/280 全绿 + 0 DRIFT + active 0**。数字对不上先查环境，不要先改代码。
2. **读 Phase 2 提案**：`coding-agent-model-metadata` / `context-assembly` / `compaction-v2` / `streaming-real`
   的 What Changes 与 AC，标出与 roadmap §四 不一致的地方（先登记，不擅自扩范围）。
3. **做 2.0（最小模型目录）**：它是 2.2 的前置。建 OpenSpec change → 实施 → 更新 baseline §三.1
   （`#51` 的 ✅/🟡）→ 全量测试 → 守卫 → commit。
4. **2.1 与 2.3 可并行排期；2.2 先过 ADR 门**（compaction 的「追加 entry vs 重写文件」是决策级变更，
   先请作者/architect 裁决，再开工）。
5. 每个批次结束都做同一套同步：as-built §二/§三 → 覆盖率 → ADR 判据（若适用）→ improvement Status →
   5 守卫 → commit（带 `[Reverse Indicator]`）→ 用户确认后 push。

**遇到以下情况先停下来问**：改 ADR 决策条款 / on-disk 语义（含 compaction）、改出口门禁、
改 roadmap 的 Phase 范围、要动 `~/.config/opencode/**`（治理面）、真实 LLM 验收连续失败 3 轮、
或者发现「文档说 ✅ 但代码/测试里没有」的漂移（先取证，别按文档直接改代码）。
