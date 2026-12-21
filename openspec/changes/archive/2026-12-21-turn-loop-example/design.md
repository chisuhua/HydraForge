# turn-loop-example — Design

> 对应 proposal：`openspec/changes/turn-loop-example/proposal.md`
> 架构依据：`docs/architecture/turn-loop-example-2026-12.md`（D1–D5 / S1–S10 / AC-1..AC-14，oracle APPROVE）
> 实现边界：仅示例 + mock smoke + 文档指针；不改 `src/**`/`include/**`/`pdk/**`/`lib/**`。

## 1. 目标与范围

新增 `examples/turn_loop/`：可构建、可读、可跑真实 LLM 的 turn-loop 示例。

- 默认 mock：确定性跑 S1–S10，ctest 注册 `examples_turn_loop_smoke`。
- `--real-llm`：真实 provider 跑 S1/S2/S3/S4/S6/S8，结构级断言 + 四态分类
  `PASS / WARN(model-not-followed) / FAIL(product) / BLOCKED(env)`。
- `--scenario <id>` / `--list`；mock-only 场景（S5/S7/S9/S10）在 `--real-llm` 下 exit 2。
- `examples/turn_loop/README.md` 作为装配配方 + 边界说明交付物。

**不做**：不改运行时/模板/ADR；不给 `loop/run` 加 `loop_type`；不转发宿主工具；不改 CI workflow；
不注册 `must_realllm` ctest。

## 2. 架构合规性

- **ADR-0090 §2.9**：turn loop 仍由 harness（`ChatSession` 内部 `AgentHarness`）持有；meta-loop 仅作为
  turn 内工具调用（`loop/meta_loop`）；示例不新增循环持有者，不跨 turn 状态（S8 为显式 per-call reset）。
- **ADR-0094**：经 `ToolRegistry` 调用单一工具 `loop/meta_loop`；子引擎白名单（`calculate` + `llama-default`）；
  `loop/set_parent_provider` 传已装饰 provider 指针；不注入 `CoordinatorBackend`（本地执行回路）。
- **ADR-0091**：`set_model_capabilities(native_tool_capability(provider->available_models()))` 必须调用；
  `AgentConfig.tools` 显式 `{"calculate","loop/meta_loop"}`。

## 3. 装配契约（与架构文档 D1 一致）

声明顺序（硬约束）：`BusCapture` → `PluginLoader loader` → `DSLEngine engine` → `ChatSession session`。
`PluginLoader` 析构即 `dlclose`，必须晚于 engine（registry 持有插件函数快照）。

调用顺序：

1. `BusCapture` 建 `shared_ptr<InMemoryBus>` 并 `subscribe("*")` 收集 `topic`/`payload.data`；读前 `wait_for_drain()`。
2. `DSLEngine::from_markdown(kDummyMain)`；用 `RecordingProvider(unique_ptr<ILLMProvider>)` 包装 provider
   （记录全部 `GenerationRequest`，供真实 LLM 与 mock 的统一观测），`engine->set_llm_provider(...)`。
   mock 额外保留内层 `MockLLMProvider*`（`mock->call_history()`/`enqueue_response`）。
3. 定位 `libLoopAgent.so`：`LOOP_AGENT_SO_PATH` 宏 → `loader.get_search_paths()` 下 `loop_agent/libLoopAgent.so`
   → cwd 候选。`HYDRAFORGE_PLUGIN_PATH` 未设置时，从 so 路径上溯两级 `<build>/pdk` 写入（`setenv(...,0)`，
   不覆盖用户 env）。`loader.load_so(...)` 失败 ⇒ 可读错误。
4. `loop/set_parent_provider`（传 `engine->get_llm_provider()` 指针字符串）；父引擎按
   `examples/meta_loop.cpp:57-101` 重注册带 `input_schema` 的 `calculate`。
5. `ChatSession`：`AgentConfig{enable_turn_loop=true, tools={"calculate","loop/meta_loop"}, max_turns<=6,
   budget_limit_usd, fold_turns=true, load_context_files=false, compaction_enabled=false}`；
   `SessionConfig{persist_dir="", enable_input_thread=false, enable_transcript=false}`；
   `set_llm_provider(*parent)`；`set_model_capabilities(native_tool_capability(parent->available_models()))`。

## 4. 观测基准与 helper

- `RecordingProvider`：包住 provider（不改变能力/转发），记录 `GenerationRequest`（含 `messages`/`prompt`）。
  mock 场景用 `MockLLMProvider::call_history()`，real 场景用 `RecordingProvider::history()`。
- `tool_envelopes_from_history(history)`：扫描 `messages` 中 `role=="tool"`，解析 `content` JSON
  `{ok,data,meta}`（`data` = 工具 raw JSON，失败时 `meta.error_code=="Unknown"`）。
- `child_generation_prompts(history)`：`prompt` 非空（子引擎 `generate_subgraph` / `LLM 工具` 调用）；
  harness 请求 `prompt` 为空、`messages` 非空。
- `bus_topic_counts()`：bus 事件计数；`tool_events()` 取 `tool.execution.end` 的 `{tool, ok}`。
- `parse_env_provider()`：示例内自实现（字段/优先级对齐 `examples/meta_loop.cpp:265-339` /
  `tests/test_helpers/real_llm_env.h`，不 include tests helper）。
- 所有场景各自新建 `Runtime`（独立 mock/session/bus），S8 例外（同 session 两次 `chat()`）。

## 5. 场景与断言

- S1：harness 2 turn：tool_call `calculate` (a=2,b=3,op=+) → 最终文本；`total_steps==2`；tool 事件 ok=true；
  `harness.turn.start/decision/end` 各 2；无 `loop.` 前缀 topic。
- S2：harness tool_call `loop/meta_loop` → 生成 `/dynamic/meta_step`（`calculate` + assign）→ 收尾；
  `data.ok=true`、`dynamic_paths` 非空、`results.paths` 存在；子引擎 prompt 含 `available_tools`
  （`calculate`/`input_schema`）与 `remaining_budget`（`subgraph_depth_left`）。
- S3：tool_call 参数带 `context` JSON（含 `ctx-7`），harness 用户输入含哨兵 `SECRET_HISTORY_XYZ`；
  子引擎 prompt 含 `ctx-7`、不含哨兵。
- S4：生成图 `fork` → `x_ran`/`y_ran` 两 assign 分支 → `join` → `done` assign（`{{ x_ran }}+{{ y_ran }}`）；
  `data.ok=true`。
- S5：hop1 `/dynamic/meta_step` 内 `generate_subgraph` prompt_template 显式 `{{ last_generated }}`；
  hop2 `/dynamic/meta_step_2` 叶子；mock call_history 2 个子引擎生成 prompt；hop2 prompt 含
  `/dynamic/meta_step`；`data.ok=true`；harness turns=2。
- S6：生成图 `llm_call(output_keys:["answer"])` → `generate_subgraph(prompt_template:"answer={{ answer }}")`；
  第二个生成 prompt 含 `answer=hello-answer`（mock llm 响应文本）；`data.ok=true`。
- S7：模板 `max_subgraph_depth:3`，3 条生成响应（`meta_step→meta_step_2→meta_step_3`）+ 1 条 harness 收尾；
  tool 信封 `data.ok==false`、`terminated_by_budget==true`、`error_code=="BudgetExhausted"`；
  `ChatResult.success==true`。
- S8：同 session 两次 `chat()`，两次都调 `loop/meta_loop`，context 分别 `first-ctx`/`second-ctx`；
  两次 success；history 保留第一轮；第二次子引擎 prompt 不含 `first-ctx`、含 `second-ctx`。
- S9：一次生成响应含 `/dynamic/m1` + `/dynamic/m2` 两图；`data.results.paths`/`dynamic_paths` 均 array size 2。
- S10：生成图 `tool_call: fs/read`；`data.ok==false`、`data.error_code=="ToolNotRegistered"`；
  harness 收尾成功。

## 6. 真实 LLM 模式

- 解析失败/未知 provider/缺 key ⇒ stderr + exit 1（不静默回退 mock）。
- 每场景独立 Runtime；`AgentConfig.max_turns=6`、`budget_limit_usd=0.5`。
- 结果分类（按场景）：
  - `PASS`：`ChatResult.success` 且目标工具事件 ok=true（S8 两次）。无文本精确匹配。
  - `WARN`：模型未调用目标工具 / 纯文本收尾 / 能力位 false 走 free_text；同轮多工具
    `ProviderNotConfigured`（ADR-0094 D6 已知限制）；子引擎/工具结果 `ProviderNotConfigured`。
  - `BLOCKED`：provider/tool 错误消息命中鉴权/余额/限流/网络模式（复制 `real_llm_env.h:198-259` 的 blocked 词表）。
  - `FAIL`：其余工具 `data.ok=false`（含解析/schema/参数/`ToolNotRegistered` 等）。
- 汇总：`[SUMMARY] turn_loop real_llm <PASS|WARN|FAIL|BLOCKED> pass=N warn=N fail=N blocked=N`；
  退出码 0 仅 PASS、1 有 FAIL、2 有 WARN/BLOCKED（无 FAIL）。
- 场景 prompt 引导「单轮只调一个工具」避免同轮并行；S1 计算 2+3；S2/S3/S4/S6 均明确要求调用
  `loop/meta_loop` 并给出期望生成图的精确形态；S8 两轮同一会话。

## 7. 测试与验证

- mock 冒烟 ctest：`examples_turn_loop_smoke`（`if(TARGET turn_loop)` 守卫内），
  `LABELS smoke`、`TIMEOUT 60`、`WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}`、
  `ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk"`、
  `PASS_REGULAR_EXPRESSION "\\[SUMMARY\\] turn_loop PASS mock_scenarios=10"`。
- 默认树（`AGENTICDSL_BUILD_EXAMPLES=OFF`）configure + `ctest -N` 通过 ⇒ smoke 不在默认树注册。
- mock 两次运行汇总行一致；运行后工作树无新增文件（`persist_dir=""` / transcript 关）。
- 真实 LLM 验证（人工/记录）：`DEEPSEEK_API_KEY=... ./turn_loop --real-llm`；
  无 key ⇒ 记录 `BLOCKED`，不宣称 PASS。
- 文档同步：`docs/architecture/meta-loop-architecture-2026-12.md` §八/§十一指针；
  `docs/active-status.md` ctest 计数（`ctest -N` 实测）；`examples/turn_loop/README.md`。
