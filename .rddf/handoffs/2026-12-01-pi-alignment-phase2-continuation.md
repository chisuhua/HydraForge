# 新会话交接提示词：Pi 对齐 **Phase 2 收尾**（2.2 压缩 v2 + 2.1 尾巴）

> **用法**：把本文件「## 一、任务」到「## 十、建议的第一步」整段贴进新会话的第一条消息。
> **生成时间**：2026-12-01；代码基线 `0ad4f40`（2.3 归档之后）。
> **开场报告**：若当前是 build agent，按角色矩阵先输出 `【角色: builder | source: ...】我可实施代码修改。`
>
> **与上一版交接（`2026-11-30-pi-alignment-continuation.md`）的差别**：
> 上一版的任务是「开 Phase 2」；现在 **2.0 / 2.1（核心）/ 2.3 已全部 ship**
> （6 个 commit、3 个 OpenSpec change 归档，覆盖率 40.7% → 47.9%，O1 18 → 24）。
> 本次交接的任务是**收尾 Phase 2**：只剩 2.2（压过 ADR 门）与 2.1 的 4 条尾巴。

---

## 一、任务

在 `/workspace/main/HydraForge`（分支 `main`）继续 **Pi coding-agent 能力对齐 —— Phase 2 收尾**。
剩余两块：

1. **2.2 压缩 v2**（11 条，最大的一块）—— **必须先过 ADR 门**（见 §四）。
2. **2.1 剩余 4 条**（#11 / #12 / #16 / #17）。

Phase 2 出口门 = **加权 ≥61% + O1 ≥39**。当前 **47.9% / 24**，两条路都走完才够（见 §四 末尾的算式）。

**先读这四份**（按顺序，别凭记忆）：

| 文档 | 作用 |
|------|------|
| `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` | **现状态权威**：§二/§二.1/§二.2/§二.3 逐批落地 + §三 覆盖率 + §四 缺口归属 |
| `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §四 + §十 | 计划态：2.2 的范围与出口门、进度表 |
| `.rddf/improvements/coding-agent-{compaction-v2,context-assembly}.md` | 提案态：What Changes / AC / `## Status` |
| `docs/adr/adr-0079-unified-session-4scope.md`（D5 `:126-129`、`:227`） | **判据权威**：compaction 的 on-disk 语义 |

---

## 二、当前真实状态（每条都可复核）

```bash
cd /workspace/main/HydraForge

cmake --build build-test -j4                                   # 期望 0 error
ctest --test-dir build-test -LE must_realllm -j2 \
      -E test_skill_interpreter --timeout 200                  # 期望 284/284 PASS

# 5 个守卫（全绿）
python3 scripts/check-known-defects.py                         # OK: 1 known-defect
python3 tools/gen-improvement-index.py --check                 # OK: 98 份提案一致
python3 tools/adr_lint.py                                      # ✓ 所有 ADR 通过
python3 tools/docs_drift_audit.py | grep SUMMARY               # 0 DRIFT
bash scripts/check-httplib-macro.sh                            # OK

ls -d openspec/changes/*/ | grep -v archive | wc -l            # 0（3 个 change 今日归档）
ctest --test-dir build-test -N | tail -1                       # Total Tests: 298
ctest --test-dir build-test -N -L must_realllm | tail -1       # Total Tests: 13
```

**关键数字**（2026-12-01 实测）：

| 项 | 值 |
|---|---|
| 全量门禁 | **284/284 PASS**（`-N` = 298；`-LE must_realllm` 排除 13 个真实 LLM binary；显式 `-E test_skill_interpreter` 排除已知 flaky） |
| Pi 覆盖率 | **47.9%**（33.5/70；✅ 24 / 🟡 19 / ❌ 24 / ⚠ 3） |
| O1（✅ 累计） | **24**（Phase 2 出口门 ≥39） |
| OpenSpec active | **0**（今日归档 3 个：model-catalog-minimal / request-assembly / streaming-real，各 5 文件完整性） |
| `.rddf/improvements/` | 98 份，索引一致 |
| TSan | `build-tsan/` 可用（Debug+TSan，本 checkout 首个能跑的树）；`test_streaming_real_delta` / `test_utf8_chunk` / `test_stream_runtime` **3/3 exit=0、0 warning** |

---

## 三、已完成（**不要重做**）

### 本会话 6 个 commit

| commit | 内容 |
|---|---|
| `c76308d` + `02733c2` | **2.0 最小模型目录**（#51）：`include/agenticdsl/contract/model_catalog.h`（`ModelDescriptor` / 静态表 / `lookup_model` / `compaction_threshold_tokens`）+ `src/common/llm/model_catalog_adapter.{h,cpp}` + `ContextCompactorImpl(model_id, ...)`；顺带修 `cloud_adapter` 的 4096 占位值 |
| `c785385` + `d47d36a` | **2.1 请求组装**（#7/#8/#9/#10/#62）：`pdk/chat_session/src/request_assembly.{h,cpp}`（分段 + patch + AGENTS.md 发现 + SYSTEM.md/APPEND）+ `AgentConfig::{load_context_files,context_work_dir}` + CLI `--no-context-files` + `docs/security.md` |
| `8e7588b` + `0ad4f40` | **2.3 真实流式**：`CloudStreamingGenerationStream`（httplib `ContentReceiver` + worker 线程）+ `include/agenticdsl/stream/utf8_chunk.h` + sink 所有权契约 |

### Phase 1 全量（更早，已收口）

1.1 turn/run · 1.2 原生工具协议 · 1.3 用量账本 · 1.4a/b1/b2/b3 暴露度四档 + `tool_search` + 策略 + 审批缝 ·
1.5 会话持久化统一（JSONL 单写者）· 1.6 输出截断 · 1.6b 工具注解 · 1.7 ToolCoordinator 接进 chat 主路径 ·
#4 turn.end 载荷 · #5/#6 队列语义 · #37/#38 结果结构 + 调用链 · transcript 启用 · `~` 展开单源化 ·
真实 LLM 的 ctest case ×2。

### 2.2 的**前置已经就位**（别重造）

- `agenticdsl::compaction_threshold_tokens(model, reserve)`（contract 层纯函数，含下限保护：窗口 ≤ 预留时退化为半窗）。
- `ContextCompactorImpl(std::string model_id, llm, bus, reserve_tokens)` —— 阈值随模型变化；`threshold_tokens()` / `model()` 访问器。
- `agenticdsl::lookup_model(id)` / `lookup_model(id, provider_models, warn)`。
- ⚠️ 但 **chat 主路径还没有消费它** —— 这是 2.2 的检查点批次要接的线。

---

## 四、待做工作

### 2.2 压缩 v2（11 条：#18 #19–#25 #27 #28 #30）—— **先过 ADR 门，不能 builder 自行改**

#### 现状（已取证）

`src/core/session_manager.cpp:406 compact()` 的实际行为：

1. `copy` 出一份 `.backup`；
2. **只把 `current_branch_` 的节点与分支**写进 `.tmp`（`for (const auto& node : active_nodes)`）；
3. `fsync` → `rename` **覆盖**原文件。

⇒ **非活跃分支的 entry 从主文件消失**（只留在 `.backup` 里）。这与 2.2 要求的
「追加 `compaction` entry、**不重写文件**、原始 entry 保留」正面冲突。

#### 语义冲突点（决策级，必须 architect）

- `docs/adr/adr-0079-unified-session-4scope.md:227`：**「追加only」：JSONL 文件只追加，不修改已写入的行（compact 除外）**
- 同文件 D5 `:126-129`：「压缩：compact_session() 合并冗余记录（保留语义）」

改成「追加 entry」等于把 `compact 除外` 这个**唯一例外**收掉 ⇒ on-disk 语义变更
⇒ **ADR-0079 amendment（或新 ADR）+ 作者批准 + 24h cooling-off**。

amendment 至少要回答：

1. `compaction` entry 的形状（`summary` / `firstKeptEntryId` / `tokensBefore` / `usage`）；
2. `build_context_entries()` 如何投影（跳到 `firstKeptEntryId` 之后 + 注入 summary）；
3. **旧文件兼容**：被旧 `compact()` 重写过的文件只剩活跃分支 —— 读取器怎么识别与处理；
4. `.backup` 的去留（现在是唯一保留非活跃分支的地方）；
5. 回滚路径。

#### 实现范围（ADR 定案后）

- 触发：`contextTokens > contextWindow - reserveTokens`（默认 16384）；`keepRecentTokens` 默认 20000；按模型可配（`lookup_model` 已经能给窗口）。
- 三处检查点 + 跳过条件；切点白名单，**禁止切在 tool result**。
- 压缩边界记录 system prompt / 工具声明 checkpoint（#25）—— 压缩后首轮 `tools` 声明不漂移。
- 迭代压缩（从上一轮 `firstKeptEntryId` 起算）；overflow/length 恢复一次；分支摘要（`/tree` 换枝）。
- 摘要模板固定（Goal / Constraints / Progress / Decisions / Next Steps / read-files / modified-files）。
- **#18**：usage entry（「不进上下文但计统计」）—— 它的消费者就是压缩阈值与成本报表。
- 验收：>1.2× 上下文的长任务压缩后继续完成；`/tree` 仍能看到原始消息；换枝产生 `branch_summary`；
  压缩后首轮 `tools` 声明与压缩前一致。
- **Phase 2 出口要新增脚本**：现有 `scripts/acceptance/phase1-coding-agent.sh` 只覆盖 Phase 1 三步工具链，
  2.2 需要「压缩后仍完成」的验收脚本（属交付物，别拖到出口前才补）。

### 2.1 剩余 4 条

| 条目 | 内容 | 注意 |
|---|---|---|
| **#11** 技能注入 | 只注入 `name/description/path`；`/skill:<name>` 强制加载全文 | 需要**资源发现目录约定** + frontmatter 解析（与 Phase 3.2 的 #56/#57 同源）。`SystemPromptSections::skills` 段已留占位，填内容即可 |
| **#12** prompt 模板展开 | 「变成 user message 前」展开 `$1`/`$@`/默认值 | 属 Phase 3.2 的 #58，可与 #11 同批或推迟 |
| **#16** `context_edit` | append-only 改写某条历史对**未来上下文**的贡献；不改原始历史/导出/计费 | 需要 `SessionManager` 新 entry 类型 ⇒ **与 2.2 同一层**，建议 ADR 定案后一起做（否则投影语义要改两遍） |
| **#17** model/thinking 变更落 entry | 会话内 `/model` 变更记为 entry | 同上（entry 类型）；thinking level 本身归 Phase 4（#45/#46） |

### 到出口的算式（别自己估）

| 批次 | 当前贡献 | 全 ✅ 后 | 增量 |
|---|---|---|---|
| 当前合计 | 33.5（47.9%） | — | — |
| 2.2（11 条） | 3.0（6 个 🟡） | 11.0 | **+8.0** ⇒ 59.3% |
| 2.1 剩余 4 条 | 1.0（#12/#17 各 🟡） | 4.0 | **+3.0** ⇒ **63.6%**、O1 **39** |

⇒ **只做 2.2 不够（59.3% < 61%），必须把 2.1 尾巴也做完。**

---

## 五、已知问题（**按类别，别混着改**）

### A. 文档 / 判据（需 architect 或 planner）

1. **ADR-0091 两处行号锚点已失效**：§二.5 订正注与 §五 V10 写 `chat_session.cpp:315`（声明）/`:318`（拷贝），
   **现实际是 `:341`（`HarnessConfig hcfg;`）/`:344`（`hcfg.tools = agent_cfg.tools;`）**。
   纯锚点订正、无决策变更，但仍按流程走 architect。
2. **`manifest.entry_tool` 契约修订未启动**（ADR-0090 §二.11 / §七.2）：决策源是
   **ADR-0052 §决策 1 `:61` / §决策 2 `:87`** 与 **ADR-0053 `:82`/`:101`/`:131`**（不是 ADR-0082）。
3. **ADR-0090 V7/V8、ADR-0091 V5/V7/V8 未勾**：都是判据而非 Phase 2 条目，谁先落地谁勾。

### B. 代码边界

4. **transcript 目录边界**：`enable_transcript=true` 且 `persist_dir` / `transcript_dir` **都为空**时，
   writer 目录退化成相对路径 `transcripts/`（落 cwd）。无测试无文档 ⇒ 下一批动 transcript 时补守卫。
5. **`ToolCoordinator` 仍是两条路径**：chat 主路径走执行回路（`tool_call_executor.h`），
   DSL/`loop_agent` 走 Coordinator ⇒ 校验与审计尚未统一（ADR-0091 §七.2）。
6. **`ToolMetadata` 只能末尾追加**（全仓 115 处位置聚合初始化）。
7. **`test_skill_interpreter` 是高负载 flaky**（单跑 PASS）⇒ 门禁显式 `-E`，**不要删**。
8. **`message_update` 主题不存在** —— 它是 `--mode json`（Phase 3.1 / #66）的事件面，
   2.3 有意没造（会是死代码）。
9. **`set_stream_sink` 零生产调用方**（只有 `tests/test_stream_runtime.cpp` 注入栈对象）；
   契约已写死（不拥有/不延长/用后置空），改成 `shared_ptr` 等真有跨执行消费者再说。
10. **`CloudGenerationStream` 仍在使用** —— `generate_stream` 在 `is_available()==false` 时
    返回它的空流分支，**不要当死代码删掉**。

---

## 六、硬约束（违反会卡在门禁上）

### 构建与测试

- `cmake -S . -B build-test` 之后 `cmake --build build-test -j4`。
- 全量门禁：`ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`。
- **新增测试文件后必须重跑 `cmake -S . -B build-test`**（`tests/CMakeLists.txt` 用 `file(GLOB)`，
  不重新 configure 新 binary 不会进 ctest，会表现成「新测试没跑」）。
- **改配置 / 默认值 / 头文件之后必须跑全量**（曾漏跑把 `test_chat_session` 的失败带到下一次）。

### commit 规范

- 每个 commit 带 `[Reverse Indicator]` 5 字段：`+ new_up` / `- old_down`（drop_ratio）/
  `failure_traces` / `ablation` / `context_ids`。
- **`git commit` 必须单独成一条命令**：`git add <paths>` 一次调用 → `git commit -F <msg 文件>` 另一次调用。
  **不能带管道 / `;` / `&&`**（commit-gate 拒绝整条调用；本会话踩过 `git commit ... | tail`）。
- `git push` 必须等用户确认。
- 每个 commit 都要能独立构建：暂存前先 `git status`。

### ADR 流程

- ADR `## 状态` / 决策条款 / **on-disk 语义**的修改 ⇒ 切 `architect` + 作者批准 + 24h cooling-off。
- 判据勾选（`- [ ]` → `- [x]`）+ 写证据属**事实登记**，builder 可做。
- 改 ADR 后必须跑 `python3 tools/adr_relationships.py` 重生成 `docs/adr-management/relationships.md`。

### OpenSpec

每个实施批次建 `openspec/changes/<date>-<name>/`（5 文件），`openspec validate <name> --strict` 必须 valid；
完成后 `git mv` 到 `openspec/changes/archive/` —— **archive 在 `.gitignore` 内 ⇒ 要用 `git add -f`**，
并在 `docs/active-status.md` 登记。

### 本会话建立的、必须同步的硬编码清单

| 事实 | 位置 | 改什么时要同步 |
|---|---|---|
| contract 头清单 = **16 头** | `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS` | 新增 contract 头 ⇒ 数组 + `tests/test_sync_pdk_contract.sh` 的 **15/16 与正则枚举** |
| CLI flag 表 = **14 项** | `examples/pdk_chat_demo/cli_args_parser.cpp` | 加 flag ⇒ `tests/test_cli_args_parser.cpp` 的 `table.size() == 14` + 解析用例 |
| 提案状态索引 | `.rddf/improvement-suggestions.md` | 改任何 `## Status` 行后 `python3 tools/gen-improvement-index.py` |

---

## 七、真实 LLM 验收

```bash
export HYDRAFORGE_REAL_LLM_PROVIDER=qwen
export DASHSCOPE_API_KEY=sk-...

# 端到端（7 条机判）
scripts/acceptance/phase1-coding-agent.sh --provider qwen --model qwen-flash --keep

# harness 契约的 must_realllm 两例
ctest --test-dir build-test -L must_realllm -R test_pdk_chat_session_harness_real_llm --output-on-failure
```

- DeepSeek 余额为负（402）⇒ 一律用 **DashScope qwen-flash**；`HYDRAFORGE_SKIP_REAL_LLM=1` 时
  `must_realllm` **FAIL**（不允许 mock 冒充）。
- 本会话实测：2.0 后 7/7、2.1 后 7/7（turns=8 / 10 次工具调用 / tokens=15587）。
- **为什么必须保留这条**：Phase 1 曾两次由真跑抓到 mock 测不到的阻断缺陷（工具参数从未展平；
  `assistant.tool_calls` 从未回填）。
- **每次改动工具执行链 / 请求组装 / harness 循环后，先跑 `--mock` 冒烟；涉及协议/参数时再真跑。**

---

## 八、已踩过的坑（照抄结论，别重新踩）

### 沿用（仍然有效）

1. `IToolRegistry::list_metadata()` 按值返回整表 —— 对它取元素地址（`&meta`）会悬垂；要每批次拷快照。
2. `HarnessConfig::tools` 为空 = 全部已注册工具，而 `ToolRegistry` 默认注册了内置工具 ⇒
   想断言「未声明工具时 `tools` 为空」必须先 `unregister`。
3. demo 的 stdin 按行读（`getline`）⇒ 多行 prompt 会被拆成多条用户消息；验收脚本必须单行。
4. `deepseek-v4-flash` 触发 reasoning mode（`content` 永远为空）⇒ 用 `deepseek-chat` 别名。
5. **事件单点发射**：`ToolCoordinator` 进主路径后由它发 `tool.execution.*`，执行回路只在本地拒绝时发。
6. C++ 成员初始化顺序：`bus_(std::move(bus))` 之后再 `std::move(bus)` 会拿到空指针。
7. `bc` 未安装 ⇒ 脚本里用 `python3 -c 'sum(...)'`。
8. 测试 tag 不能用 `[#34]`（Catch2 保留）⇒ 用 `[pi-34]`。
9. 事件异步分发：写盘/断言前必须 `bus->wait_for_drain()`。
10. `SessionWriter::stop()` 的顺序不能改（`wait_for_drain → unsubscribe → notify → join → flush_sync`）。
11. `ToolResult::usage` 与 `tool_chain::Scope` 是「自身 + 子调用」口径 —— 只选一种记账，否则双计。
12. `~` 展开只走 `src/common/utils/path_expansion.h::expand_home_path`。
13. `SessionManager::dir()` 已是展开后的真实路径，别再展开一次。

### 本会话新增

14. **UTF-8 块尾判据**：不能用「最后一个字节不是续字节」判断块是否截断码点 ——
    多字节码点的**最后一个字节本身就是续字节**（`10xxxxxx`）。必须从头按码点长度铺一遍。
15. **TSan 树**：`build/tsan` 的 CMakeCache 指向旧 checkout（`/workspace/project/HydraForge`）⇒
    在新路径下会 configure 失败。用独立目录 `build-tsan`（`cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DAGENTICDSL_ENABLE_TSAN=ON -DAGENTICDSL_BUILD_TESTS=ON`）。
16. **改 `## Status` 行后必须重生成索引**（`tools/gen-improvement-index.py`），否则 `--check` 红。
17. **归档要用 `git add -f`**（archive 目录在 `.gitignore` 内）。
18. **`git commit` 不能带管道**（`| tail` 会让 gate 拒绝整条调用）。
19. **provider 自述值必须真实**：`cloud_adapter::available_models()` 原硬编码 `ctx_window = 4096`
    与其注释「cloud 通常提供大上下文」自相矛盾；它会让「provider 自述覆盖」把 `qwen-flash` 的窗口从
    131072 压成 4096 ⇒ 压缩阈值变负 ⇒ `should_compact()` 恒真。新增 provider 时注意自述值。
20. **`AgentConfig` 加字段安全**（全仓无位置聚合初始化调用方），但改**字段顺序**不安全。
21. **前端/后端同一份清单的两处**：`PDK_CONTRACT_DEPS`（脚本）+ `test_sync_pdk_contract.sh`（测试），
    以及 CLI flag 表 + `test_cli_args_parser` 的计数 —— 只改一处必红。

---

## 九、权威分层（别在三处重复登记同一个缺口）

| 层 | 权威文件 | 回答什么问题 |
|----|----------|--------------|
| 判据层 | ADR `## 状态` + `§五 Verification` 勾选 | 这份决策的验收判据兑现了没有 |
| 条目映射层 | `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二/§二.1/§二.2/§二.3/§四 | Pi 的哪条机制没到位、归谁 |
| 排期层 | `.rddf/improvements/coding-agent-*.md` 的 `## Status` | 什么时候做、还剩什么 |
| 数据源 | `docs/research/2026-11-27-pi-capability-baseline.md` §三.1 | 覆盖率与阶段列的唯一数据源（**§A–§I 的逐条状态是 2026-11-27 冻结快照，不要改单条** —— 改会让 §三 总计与 §F 自相矛盾；当前态归 as-built） |

---

## 十、建议的第一步

1. **复核基线**：跑 §二 的命令，确认仍是 **284/284 全绿 + 5 守卫绿 + active 0 + 98 提案**。
   数字对不上先查环境，不要先改代码。
2. **先做决策，不要先写代码**：2.2 卡在 ADR。切 `architect`，起草 **ADR-0079 amendment**（或新 ADR）：
   - 决策：compaction 追加 entry、不重写文件；`firstKeptEntryId` / `tokensBefore` / `usage`；原始 entry 保留；
   - **必须显式处理**：现状 `compact()` 会丢非活跃分支（只把 `current_branch_` 写进 `.tmp`）、
     `.backup` 的去留、被旧 `compact()` 重写过的文件的兼容读取；
   - ≥3 备选方案 + 独立「后果/代价」章 + 可勾选 Verification；
   - oracle → critic 双审。
3. **批准 + 24h cooling-off 期间**：回 builder 做 **2.1 的 #11（技能注入）** —— 它不依赖 entry 类型，
   且 `SystemPromptSections::skills` 段已留占位。
4. 冷却期满后实施 2.2（**先复用** `compaction_threshold_tokens()` 与 `ContextCompactorImpl(model_id, ...)`，
   不要另起一套阈值）；顺手把 #16/#17 的 entry 类型一并设计（同层，避免投影语义改两遍）。
5. **每批结束做同一套同步**：as-built §二.x → 覆盖率 → ADR 判据（若适用）→ improvement Status →
   `gen-improvement-index.py` → 5 守卫 → commit（带 `[Reverse Indicator]`）→ 归档（`git add -f`）→
   用户确认后 push。

**遇到以下情况先停下来问**：改 ADR 决策条款 / on-disk 语义（含 compaction）、改出口门禁、
改 roadmap 的 Phase 范围、要动 `~/.config/opencode/**`（治理面）、真实 LLM 验收连续失败 3 轮、
或者发现「文档说 ✅ 但代码/测试里没有」的漂移（先取证，别按文档直接改代码）。
