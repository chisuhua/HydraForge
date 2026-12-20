# examples/turn_loop — turn loop + harness → `loop/meta_loop` 示例

> 架构依据：[`docs/architecture/turn-loop-example-2026-12.md`](../../docs/architecture/turn-loop-example-2026-12.md)
> （D1–D5 / S1–S10 / AC-1..AC-14）；父决策 ADR-0090 / ADR-0094 / ADR-0091。

本示例演示 **turn loop（harness：`ChatSession` + `AgentHarness`）本身**，以及 harness 在某个 turn
内经 `ToolRegistry` 调用 `loop/meta_loop` 工具（ADR-0094）组合 meta-loop。默认 mock 确定性跑
S1–S10；`--real-llm` 可切真实 provider 跑 S1/S2/S3/S4/S6/S8。

## 构建

```bash
cmake -S . -B build-test -DAGENTICDSL_BUILD_EXAMPLES=ON -DAGENTICDSL_BUILD_TESTS=ON
cmake --build build-test --target turn_loop -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
```

mock 冒烟（ctest，仅在 `AGENTICDSL_BUILD_EXAMPLES=ON` 构建树注册）：

```bash
ctest --test-dir build-test -LE must_realllm -R examples_turn_loop_smoke --output-on-failure \
    -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
```

> 默认 CI 不构建 examples（`AGENTICDSL_BUILD_EXAMPLES` 默认 `OFF`）⇒ 本 smoke **不在默认 CI 门禁**，
> 只在 `-DAGENTICDSL_BUILD_EXAMPLES=ON` 的本地/专用构建树守门。

## 运行

```bash
# 默认：mock（确定性，S1–S10）
./build-test/examples/turn_loop/turn_loop
# 只跑一个场景 / 列出场景
./build-test/examples/turn_loop/turn_loop --scenario S2
./build-test/examples/turn_loop/turn_loop --list
# 真实 LLM（需 API key；S1/S2/S3/S4/S6/S8）
DEEPSEEK_API_KEY=sk-... ./build-test/examples/turn_loop/turn_loop --real-llm
HYDRAFORGE_REAL_LLM_PROVIDER=qwen DASHSCOPE_API_KEY=... \
    ./build-test/examples/turn_loop/turn_loop --real-llm --scenario S2
```

- 在**项目根目录**运行（或设置 `HYDRAFORGE_LOOP_DIR=<repo>/lib/loop`）；示例会在 env 未设置时
  从编译期源码根自动设置 `HYDRAFORGE_LOOP_DIR`，`find_loop_dir` 仍以 cwd 上溯 `lib/loop` 为兜底。
- 插件定位：`LOOP_AGENT_SO_PATH`（构建期 `libLoopAgent.so` 路径）→ `PluginLoader::get_search_paths()`；
  `HYDRAFORGE_PLUGIN_PATH` 未设置时从 `.so` 上溯两级 `<build>/pdk` 自动写入；用户已设置但未覆盖
  `<build>/pdk` 时加载失败并提示加入该目录（不覆盖用户 env）。
- 输出汇总行：
  - mock：`[SUMMARY] turn_loop PASS mock_scenarios=10`（失败 `FAIL`）
  - real：`[SUMMARY] turn_loop real_llm <PASS|WARN|FAIL|BLOCKED> pass=N warn=N fail=N blocked=N`
- 退出码：mock 仅成功 `0`/失败 `1`；real `0` 仅全 PASS、有 `FAIL` ⇒ `1`、有 `WARN`/`BLOCKED`
  且无 `FAIL` ⇒ `2`；未知 `--scenario`/未知 flag/`--real-llm` 配 mock-only 场景（S5/S7/S9/S10）/
  `--mock --real-llm` 同时给 ⇒ `stderr` 可读错误 + exit `2`；缺 key / 未知 provider ⇒ exit `1`。

## 装配配方（顺序是硬约束）

1. 声明顺序：`BusCapture` → `PluginLoader loader` → `DSLEngine engine` → `ChatSession session`。
   `PluginLoader` 析构即 `dlclose`，必须先于 `engine` 声明（engine registry 持有插件函数快照）。
2. 创建 `InMemoryBus` 并 `subscribe("*")` 捕获事件；读前 `wait_for_drain()`。
3. 创建 `DSLEngine`（最小 `/main` 宿主）+ `RecordingProvider` 包装 provider →
   `engine->set_llm_provider(...)`（engine 内部再套 `CostTrackingDecorator`）。
4. `PluginLoader::load_so(libLoopAgent.so)`（**必须先于** `loop/set_parent_provider`：该工具在
   `load_so` 的 `pdk_register_tools` 内注册）。
5. `loop/set_parent_provider` 传**已装饰** provider 指针；父引擎重注册带 `input_schema` 的 `calculate`。
6. `ChatSession`：`enable_turn_loop=true`、`tools={"calculate","loop/meta_loop"}`（**不可留空**：留空 =
   暴露全部已注册工具，含 `web_search`/`session.*`/`loop/set_parent_provider`）、`max_turns=6`、
   `budget_limit_usd=0.5`、`persist_dir=""`、`enable_input_thread=false`、`enable_transcript=false`、
   `fold_turns=true` 默认；`set_llm_provider(*parent)`；
   `set_model_capabilities(native_tool_capability(parent->available_models()))`。
7. **不注入 `CoordinatorBackend`/审批链**：本地执行回路只对 `ToolExposure::kModelOnly` 调审批门，
   `loop/meta_loop` / `calculate` 均为 `kDirect` ⇒ 本地回路自动放行。本示例**无审批链保护**；
   生产宿主需要审批/审计时应注入 `CoordinatorBackend` + 审批门（见 `examples/pdk_chat_demo`）。

## 场景表（S1–S10）

| ID | 场景 | mock | real-llm | 断言要点 |
|---|---|---|---|---|
| S1 | turn-loop 基线（`calculate` → 文本） | ✅ | ✅ | `total_steps==2`；tool 信封 `data.result==5.0`；`harness.turn.*` 各 2；无 `loop.*` topic |
| S2 | harness → `loop/meta_loop` 单图 + `calculate` | ✅ | ✅ | `data.ok==true`、`dynamic_paths` 非空、`results.paths`；子引擎 prompt 含 `available_tools`/`input_schema`/`subgraph_depth_left` |
| S3 | `context` 显式通道 + 隔离 | ✅ | ✅ | 子引擎 prompt 含 `ctx-7`、不含 harness 哨兵 `SECRET_HISTORY_XYZ` |
| S4 | 生成图内 `fork/join`（逻辑 fan-out/join） | ✅ | ✅ | 两分支写 `x_ran`/`y_ran` → `join` → `done` 合并；`data.ok==true`；当前 fork 分支串行，不断言并发 |
| S5 | 自繁殖 2 hop（唯一路径 + `last_generated`）**mock-only** | ✅ | ❌ | hop1 `/dynamic/meta_step` 内显式 `{{ last_generated }}`；hop2 `/dynamic/meta_step_2`；2 个生成 prompt |
| S6 | 生成图内 `llm_call`（`llama-default`）+ 写回 | ✅ | ✅ | `llm_call` 写 `answer` → `gen2` prompt `answer=hello-answer` |
| S7 | 深度预算优雅收尾 **mock-only** | ✅ | ❌ | 3 生成响应 + 1 收尾；`data.ok==false`、`terminated_by_budget==true`、`error_code=="BudgetExhausted"`；`ChatResult.success==true` |
| S8 | 同会话两次 `chat()`（per-call reset） | ✅ | ✅ | 两次 success；历史保留第一轮；第二次子引擎 prompt 不含 `first-ctx`、含 `second-ctx` |
| S9 | 单次多图 **mock-only** | ✅ | ❌ | `results.paths` 与 `dynamic_paths` 均 array size 2 |
| S10 | 宿主工具 `fs/read` → `ToolNotRegistered` **mock-only** | ✅ | ❌ | `data.ok==false`、`error_code=="ToolNotRegistered"` |

- real-llm 只跑 S1/S2/S3/S4/S6/S8（结构级断言，无文本精确匹配）；S5/S7/S9/S10 为 **mock-only**。
- 观测基准：工具 raw JSON 从 harness 下一次请求的 `role:"tool"` 信封 `{ok,data,meta}` 的 `data` 读
  （失败时 `meta.error_code` 恒为 `"Unknown"`，断言一律用 `data.error_code`）；mock 用
  `MockLLMProvider::call_history()`，real 用 `RecordingProvider::history()`；`prompt` 非空 = 子引擎生成请求，
  `messages` 非空 = harness 请求。

## 边界与已知限制

- **白名单**：生成图工具面只含 `calculate` + `llama-default`（ADR-0094 D5）。**宿主工具不转发**：
  生成图调 `fs/read` / `shell/*` 得 `ToolNotRegistered`（S10 锁死）。
- **meta ⇸ turn**：生成图内不得开新 turn（ADR-0090 §2.9-3）；示例只有 turn → meta 单向。
- **per-invocation 预算**：`loop/meta_loop` 子引擎按 `lib/loop/meta_loop.agent.md` 的 `/__meta__`
  `execution_budget` 执行（`max_llm_calls: 6`、`max_subgraph_depth: 3`、`max_nodes: 40`）；
  每次工具调用新建子引擎 ⇒ 预算每次重置；harness 父引擎的 `max_turns=6` / `budget_limit_usd=0.5`
  是本示例的额外护栏；跨层（harness ↔ ExecutionSession）预算未打通（架构 Q6，不在本示例范围）。
- **同轮并行工具调用**：harness 默认并行执行同一 turn 的多个 tool call；`tls_parent_provider` 是
  `thread_local`，worker 线程上为空 ⇒ 若模型同轮混发 `loop/meta_loop` + `calculate`，`loop/meta_loop`
  会返回 `ProviderNotConfigured`（ADR-0094 D6 已知限制）。示例 prompt 引导单轮只调一个工具；
  real-llm 观察到 `ProviderNotConfigured` 记 `WARN`（不作为产品缺陷 FAIL）。
- **不演示**：`on_invalid: retry`、`on_signature_violation` 跳转、fork 分支内生成（不重建）、取消/超时打断、
  `loop/run` 的 `loop_type=meta_loop`（ADR-0094 选项 B 已否决）、react/plan_execute/fork_join 模板接入
  meta-loop；不注册 `must_realllm` ctest；不改 CI workflow。
- **真 LLM 失败分类**（`--real-llm`）：`PASS`（`ChatResult.success` + 目标工具事件 `ok=true`）/
  `WARN`（模型未调用目标工具、纯文本收尾、能力位 false 走 free_text、`ProviderNotConfigured`）/
  `FAIL`（解析/schema/参数错误、`ToolNotRegistered`、其它工具 `data.ok=false`）/
  `BLOCKED`（仅鉴权/余额/限流/网络）。无 key ⇒ 解析阶段 exit 1，不静默回退 mock。
