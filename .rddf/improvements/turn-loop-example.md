# turn-loop-example

**优先级**: 🟠 P2
**阶段**: post-4 | **分类**: post-4 | **类型**: feature
**主题**: examples/turn_loop：可跑真实 LLM 的 turn-loop + harness→meta-loop 示例（S1–S10 / AC-1..AC-14）
**Baseline items**: （无）
**架构依据**: [turn-loop-example-2026-12](../../docs/architecture/turn-loop-example-2026-12.md)（🔍 Proposed；oracle 审稿 APPROVE）；父决策 ADR-0090 / ADR-0094 / ADR-0091

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-21：AC-1..AC-14 验收完成——13 pass / 1 partial（AC-1 allowlist 文本 caveat）/ 0 fail，verdict cache codebase_commit 261ed637；实现 commit 8cdf530b；归档 openspec/changes/archive/2026-12-21-turn-loop-example/；守卫 examples_turn_loop_smoke + qwen real-llm S1/S2/S3/S4/S6/S8 6/6 PASS）

## metis 结论（2026-12-19 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 用户要的是**可复制的「宿主如何装配 turn loop + `loop/meta_loop`」规范配方**（可读性本身是交付物）；草稿缺 README/注释载体 | 新增 `examples/turn_loop/README.md` 作为交付物并给 AC-14 grep 判据；示例定位为「用法教学矩阵」，不计新增运行时契约 |
| 歧义（P0） | AC-7 要求 hop2 prompt 含 `last_generated`，但 `lib/loop/meta_loop.agent.md` 的 prompt 未引用 `{{ last_generated }}`（Inja 只渲染被引用变量）⇒ 照字面实现永远不命中 | AC-7 写明：由 mock 生成的 hop1 `/dynamic/meta_step` 内 `generate_subgraph.prompt_template` **显式引用 `{{ last_generated }}`**；hop2 只匹配 mock 脚本定义的模板段 |
| 歧义（P0） | AC-13 缺「模型未调用工具 / 纯文本收尾 / 能力位 false 走 free_text」分支判定 | `--real-llm` 结果分四态：`PASS / WARN(model-not-followed) / FAIL(product) / BLOCKED(env)`；模型未调用/纯文本/free_text 记 `WARN`（不算产品缺陷），解析/schema/参数/错误码不符记 `FAIL`，仅鉴权/余额/限流/网络记 `BLOCKED`；退出码 0/1/2 见 AC-13 |
| 歧义（P0） | CLI 负向行为未定义（未知 `--scenario` / 未知 flag / `--real-llm` 配 mock-only 场景） | 写死：stderr 可读 + exit 2；`--list` 输出 S1..S10 的 id |
| 歧义（P0） | 默认可构建树（`AGENTICDSL_BUILD_EXAMPLES=OFF`）可能被新增 smoke 注册弄挂 | AC-1 加：OFF + tests 树 configure 成功、`ctest -N` 成功；smoke 注册必须在 `if(TARGET turn_loop)` 守卫内；给出允许改动文件清单 |
| 歧义（P1） | README 载体不明；`<build>/pdk` 推导不明；provider 解析双实现；场景隔离未定 | 写死：新增 `examples/turn_loop/README.md`（不动 stale 的 `examples/README.md`）；`HYDRAFORGE_PLUGIN_PATH` 未设时由 `LOOP_AGENT_SO_PATH` 上溯两级推导 `<build>/pdk`（同 `test_meta_loop_bridge.cpp:72-76`）；示例内**自实现** env provider 解析（对齐 `examples/meta_loop.cpp:265-339` / `real_llm_env.h` 字段与优先级；不得 include tests helper），Risk 登记 5-provider 表复制漂移；每场景独立 mock/session（S8 例外，显式复用会话） |
| 缺失 AC | smoke 缺精确定义；CLI 负向缺；工作树无污染缺；确定性缺；真 LLM 证据落点/成本护栏缺；`active-status` 改哪缺；架构文档状态翻牌未定 | 全补：AC-2 精确汇总行/守卫/TIMEOUT/ENVIRONMENT；AC-1 工作树无新增文件；AC-13 `max_turns<=6` + `budget_limit_usd` 说明 + 证据落点（change tasks 备注 / commit message `[Reverse Indicator]`）；AC-14 `active-status` 计数以 `ctest -N` 实测更新；架构文档**保持 `🔍 Proposed` 不翻牌** |
| AI slop 风险 | What Changes 复制架构文档（双事实源）；Capabilities 把守卫冒充能力；断言口径空话；单文件易膨胀千行 | What Changes 压成指针 + 范围边界；Capabilities 改「教学矩阵 + 负向守卫，不计新增契约覆盖」；断言 helper 具名（示例内 `tool_envelopes_from_history` / `bus_topic_counts`）；建议场景数据驱动表（场景 + mock 脚本 + 预期三元组） |
| 边界情况 | S7 第 4 次深度拦截先扣 `llm_call` 且不调 provider；S5 唯一路径；空错输入（缺 prompt/非 object context → `InvalidParams`）；`HYDRAFORGE_LOOP_DIR`/cwd 缺失；取消/超时不打断；`tls_parent_provider` 并发限制 | AC-9 写明第 4 次不消费 mock 响应（共 3 条生成响应）+ `ChatResult.success==true` 依据；AC-7/S5 唯一路径；AC-13 同轮多工具 `ProviderNotConfigured` 记 D6 已知限制；README 写明 cwd/`HYDRAFORGE_LOOP_DIR` 与 D6 |
| 低 / 可选（P2） | AC-3 `loop.*` pattern 不精确；AC-1 ASan「建议」不可判；估时偏高 | AC-3 钉死：所有 bus topic `rfind("loop.",0)!=0` 且计数 0；删 AC-1 的 ASan 建议（正常退出 0 已覆盖析构崩溃）；估时改 1–1.5 天并注明含真 LLM prompt 调试 |

## Why

**现状事实（可复核，2026-12-19）**：

- `examples/meta_loop` 覆盖 DSLEngine 直连 `generate_subgraph` 的运行时（mock 两跳自繁殖 + 预算优雅收尾；
  `--real-llm` 单跳），**不经过 harness**。
- **turn → meta 的生产桥** `loop/meta_loop`（ADR-0094 已 ship）目前只有单测
  `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 与 TUI 应用 `examples/pdk_chat_demo`
  （多插件 + 配置文件、`enable_turn_loop` 默认 `false`）。
- ⇒ 缺一个**独立、可构建、可读、可跑真实 LLM** 的 turn-loop 示例；
  `lib/loop/{react,plan_execute,fork_join}.agent.md` 是 `loop/run` 单趟 DSL 模板，不含
  `generate_subgraph`，子引擎不注册 `loop/meta_loop`。

**为什么现在做**：架构文档 `docs/architecture/turn-loop-example-2026-12.md` 已起草并经 oracle 3 轮审稿
`APPROVE`（M1–M4 与 N1 均闭合）；ADR-0094 已 ship、`generate-subgraph-runtime` spec 已生效；实施范围仅
示例 + smoke + 文档指针，**零运行时改动**。

## What Changes

**契约与细节以** [docs/architecture/turn-loop-example-2026-12.md](../docs/architecture/turn-loop-example-2026-12.md)
**D1–D5 与 §五为准**（本文不复制装配行号/场景断言；metis 补充的 AC 口径已在下方 AC 与上表写死）。本提案只定范围与交付物：

1. 新增 `examples/turn_loop/`：`turn_loop.cpp`、`CMakeLists.txt`、**`README.md`**（装配配方/运行命令/
   S1–S10 表/白名单/per-invocation 预算/mock-only 场景/宿主工具不转发/meta ⇸ turn/无审批链/同轮并行
   `ProviderNotConfigured`/真 LLM 失败分类）；根 `CMakeLists.txt` 的 `AGENTICDSL_BUILD_EXAMPLES` 段注册；
   `add_dependencies(turn_loop LoopAgent)` + `LOOP_AGENT_SO_PATH` 宏。
2. 场景与断言：按架构文档 D1–D5 实现 S1–S10（数据驱动表优先，避免单文件千行）；每场景独立
   mock/session（S8 例外）；**不改** `src/**`/`include/**`/`pdk/**`/`lib/**` 运行时、不改
   `lib/loop/meta_loop.agent.md`。
3. `tests/CMakeLists.txt`：`if(TARGET turn_loop)` 守卫内注册 `examples_turn_loop_smoke`：
   `LABELS "smoke"`、`TIMEOUT 60`、`WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}`、
   `ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk"`、
   `PASS_REGULAR_EXPRESSION "\\[SUMMARY\\] turn_loop PASS mock_scenarios=10"`。
4. 运行模式与精确输出：默认 mock 汇总行 `[SUMMARY] turn_loop PASS mock_scenarios=10`（失败 `FAIL`）；
   `--real-llm` 汇总行 `[SUMMARY] turn_loop real_llm <PASS|WARN|FAIL|BLOCKED> pass=N warn=N fail=N blocked=N`，
   退出码 `0` 仅当 `PASS`、`1` 有 `FAIL`、`2` 有 `WARN`/`BLOCKED`（无 `FAIL`）；
   未知 `--scenario`/未知 flag/`--real-llm` 配 mock-only 场景（S5/S7/S9/S10）⇒ stderr 可读 + exit 2；
   `--list` 输出 S1..S10。真 LLM `AgentConfig.max_turns<=6` 并设 `budget_limit_usd` 护栏。
5. 文档同步（builder 实施时）：`docs/architecture/meta-loop-architecture-2026-12.md` §八/§十一指针；
   `docs/active-status.md` 计数/说明以 `ctest -N` 实测更新；`docs/architecture/README.md` 已登记（AC-14 验证）；
   架构文档自身**保持 `🔍 Proposed` 不翻牌**；不更新 stale 的 `examples/README.md`（另案）。

**明确不做**：不改运行时（`src/**`/`include/**`/`pdk/**`/`lib/**`）、不改 `lib/loop/meta_loop.agent.md` 模板
（预算/白名单沿用）、不给 `loop/run` 加 `loop_type=meta_loop`、不改 react/plan_execute/fork_join 模板、不转发
宿主工具（仅 `calculate`+`llama-default`）、不演示 `on_invalid: retry` / 签名跳转 / fork 分支内生成 / 取消超时 /
Q6 跨层预算、不注册 `must_realllm` ctest、不改 CI workflow（默认 CI 不构建 examples，smoke 仅在
`-DAGENTICDSL_BUILD_EXAMPLES=ON` 构建树）、不 include tests helper（provider 解析示例内自实现）。

## Acceptance Criteria

（AC-1..AC-14 与架构文档 §五逐条对应；下列为 metis 修订后的实施口径；观测基准见架构文档 §五）

- [ ] AC-1 构建与范围：`cmake -S . -B build-test -DAGENTICDSL_BUILD_EXAMPLES=ON` 可配置、`turn_loop` 可构建、
  运行正常退出 0；默认树 `cmake -S . -B <dir> -DAGENTICDSL_BUILD_TESTS=ON`（`AGENTICDSL_BUILD_EXAMPLES=OFF`）
  configure 成功且 `ctest -N` 成功（证明 smoke 在 `if(TARGET turn_loop)` 守卫内）；运行后工作树无新增文件
  （`git status --porcelain` 无新增）；`git diff --name-only` 只落在允许清单：根 `CMakeLists.txt`、
  `tests/CMakeLists.txt`、`examples/turn_loop/**`、`docs/architecture/meta-loop-architecture-2026-12.md`、
  `docs/active-status.md`（不触及 `src/**`/`include/**`/`pdk/**`/`lib/**`）。
- [ ] AC-2 mock 冒烟：默认 mock 运行 `turn_loop` 退出 0，stdout 含精确汇总行
  `[SUMMARY] turn_loop PASS mock_scenarios=10`；`ctest --test-dir build-test -LE must_realllm -R
  examples_turn_loop_smoke --output-on-failure` 通过（smoke 定义见 What Changes #3；两次运行 stdout 汇总行一致；
  默认 CI 不构建 examples ⇒ 不在默认 CI 门禁）。
- [ ] AC-3 S1 基线：`ChatResult.success`、`total_steps==2`；`calculate` 工具执行（bus `tool.execution.end`
  `ok=true` 或 tool 消息 `data.result==5`）；`harness.turn.start/decision/end` 各 2 次；所有 bus topic
  `rfind("loop.",0)!=0` 且计数 0。
- [ ] AC-4 S2 桥接与注入：harness turns=2；tool 消息 `data.ok==true`、`data.dynamic_paths` 非空、
  `data.results.paths` 存在；子引擎首次生成 prompt 含 `available_tools`（`calculate` 的 `input_schema`）与
  `remaining_budget`（`subgraph_depth_left`）。
- [ ] AC-5 S3 上下文隔离：子引擎生成 prompt 含 `context` 值，不含 harness 历史哨兵；仅 `prompt`+`context`
  两个显式通道。
- [ ] AC-6 S4 fork/join：生成图 `fork` → 两分支各写不同 key（或各 `calculate`）→ 汇聚节点消费 → `join`；
  `data.ok==true`、`data.dynamic_paths` 非空；不断言并发耗时（当前串行）；无 fork 分支内 `generate_subgraph`。
- [ ] AC-7 S5 递归分解：hop1 `/dynamic/meta_step`、hop2 `/dynamic/meta_step_2`（唯一路径）；
  mock 生成的 hop1 图内 `generate_subgraph.prompt_template` **显式引用 `{{ last_generated }}`**
  （`lib/loop/meta_loop.agent.md` 自身未引用该变量，Inja 只渲染被引用变量）；mock call_history 2 次子引擎
  生成请求（`prompt` 非空）；`data.ok==true`；harness turns 仍 2；hop2 prompt 只对 mock 脚本定义的模板段断言
  含 `last_generated` 渲染值（含首轮路径）。
- [ ] AC-8 S6 llm_call：生成图 `llm_call(output_keys:["answer"])` → 后续 `generate_subgraph` prompt_template
  引用 `{{ answer }}`；hop2 生成 prompt 含写回值；LLM 调用总数在模板 `max_llm_calls:6` 内；`data.ok==true`。
- [ ] AC-9 S7 预算优雅收尾：模板 `max_subgraph_depth:3`，3 条生成响应（d1→d2→d3）+ 1 条 harness 收尾；
  第 4 次尝试在 provider 调用前被深度拦截、不消费 mock 响应（但先扣 1 次 llm_call ⇒ 4/6，见
  `execution_session.cpp:267-281`）；tool 消息 `data.ok==false`、`data.terminated_by_budget==true`、
  `data.error_code=="BudgetExhausted"`（不断言 `meta.error_code`）；tool `ok=false` 不置 `ChatResult.success=false`
  ⇒ `ChatResult.success==true`（`agent_harness.cpp` tool-call 分支）。
- [ ] AC-10 S8 多轮与复位：同一 `ChatSession` 两次 `chat()` 均 success；历史保留第一轮内容；仅子引擎生成请求
  （`prompt` 非空 / 含 `Additional context (JSON):`）不得含第一轮 `context` 哨兵；harness 第二轮请求合法带历史；
  场景隔离：其余场景各自独立 mock/session，`call_history` 仅含本场景请求。
- [ ] AC-11 S9 单次多图：mock 生成响应含 ≥2 个 `/dynamic/**` 块（`m1`/`m2`）⇒ `data.results.paths` 与
  `data.dynamic_paths` 均为数组（size 2）、`data.ok==true`。
- [ ] AC-12 S10 负向白名单：mock 生成图调 `tool_call: fs/read` ⇒ tool 消息 `data.ok==false`、
  `data.error_code=="ToolNotRegistered"`；harness 仍把工具错误回填并收尾。
- [ ] AC-13 真实 LLM 模式：示例内自实现 provider 解析（字段/优先级对齐 `examples/meta_loop.cpp:265-339` /
  `real_llm_env.h`，不 include tests helper），打印 provider/model/能力位；
  S1/S2/S3/S4/S6/S8 结构级断言（`ChatResult.success`、bus `loop/meta_loop` `ok=true`、turns、错误码；无文本
  精确匹配）；结果分类 `PASS / WARN(model-not-followed) / FAIL(product) / BLOCKED(env)` 与退出码按 What Changes #4；
  模型未调用工具/纯文本收尾/能力位 false 走 free_text 记 `WARN`；解析/schema/参数/`ToolNotRegistered` 记 `FAIL`；
  仅鉴权/余额/限流/网络记 `BLOCKED`；同轮多工具 `ProviderNotConfigured` 记 ADR-0094 D6 已知限制（`WARN`）；
  缺 key/未知 provider 可读错误 exit 1（不静默回退 mock）；未知 `--scenario`/未知 flag/`--real-llm` 配
  mock-only 场景（S5/S7/S9/S10）⇒ stderr 可读 + exit 2；`--list` 输出 S1..S10；
  `AgentConfig.max_turns<=6` + `budget_limit_usd` 显式设置；builder 至少一家真实 provider 跑通并记录命令 +
  输出摘要 + 结果分类，证据落点 = change `tasks.md` 备注（或 P2.5 报告）+ commit message `[Reverse Indicator]`
  （无 key ⇒ `BLOCKED`，不宣称 pass）。
- [ ] AC-14 文档与边界：`docs/architecture/meta-loop-architecture-2026-12.md` §八/§十一指针更新；
  `docs/architecture/README.md` 索引登记（含 Update-Trigger）；`docs/active-status.md` 的 Total ctest 计数与说明
  以 `ctest -N` 实测更新；`examples/turn_loop/README.md` 存在且含 grep 可判关键字（白名单
  `calculate`/`llama-default`、per-invocation 预算、mock-only 场景 S5/S7/S9/S10、宿主工具不转发、
  meta ⇸ turn、无审批链、同轮并行 `ProviderNotConfigured`、真 LLM 失败分类、cwd/`HYDRAFORGE_LOOP_DIR` 说明）；
  架构文档自身保持 `🔍 Proposed` 不翻牌；不改 stale 的 `examples/README.md`。

## Capabilities

- turn loop（harness）与 turn→meta（`loop/meta_loop`）首次有独立、可构建、可读、可跑真实 LLM 的示例 +
  `examples/turn_loop/README.md` 装配配方（可复制教学产物）。
- mock S1–S10 是「合理 meta-loop 用法 + 负向边界」的**可运行教学矩阵**（S5/S7/S9/S10 的运行时契约已由
  `test_meta_loop_bridge.cpp` / `test_generate_subgraph_e2e.cpp` 守卫；本示例不计新增运行时契约覆盖）。
- 示例内断言 helper（`tool_envelopes_from_history` / `bus_topic_counts` / `child_generation_prompts`）作为
  可复用的观测口径；零运行时代码改动。

## Impact

- **改动面**：新增 `examples/turn_loop/{CMakeLists.txt,turn_loop.cpp,README.md}`；修改 根 `CMakeLists.txt`、
  `tests/CMakeLists.txt`、`docs/architecture/meta-loop-architecture-2026-12.md`（§八/§十一指针）、
  `docs/active-status.md`（builder 实测更新）；不改 `src/**`/`include/**`/`pdk/**`/`lib/**`；
  不动 `examples/README.md`（已 stale，另案）。
- **风险**：示例依赖 `pdk_chat_session`/`hydraforge_pdk`/`libLoopAgent.so`、plugin 路径、`-Wl,--export-dynamic`
  与环境变量；真实 LLM 仅结构级断言（遵循度波动，`WARN` 不冒充 `PASS`）；同轮多工具并行会触发
  `ProviderNotConfigured`（ADR-0094 D6 已知限制）；无 `CoordinatorBackend` 时本地回路自动放行 `kDirect` 工具
  （注释/README 不得暗示审批保护）；默认 CI 不构建 examples ⇒ smoke 仅 ON 构建树守门；示例内 provider 解析
  自实现 5-provider 表，与 `examples/meta_loop.cpp` / `tests/test_helpers/real_llm_env.h` 存在漂移风险。
- **估时**：1–1.5 天（含 mock S1–S10 + smoke + 真 LLM prompt 调试 + README/文档同步；不含后续架构级改进）。
- **依赖**：`docs/architecture/turn-loop-example-2026-12.md`（🔍 Proposed；oracle APPROVE）；
  ADR-0090 / ADR-0094 / ADR-0091；`openspec/specs/generate-subgraph-runtime/spec.md`；无前置 OpenSpec change。
