# turn_loop 示例架构与验收（2026-12）

**生成日期**: 2026-12-19
**最后验证**: 2026-12-19（验证命令见文末）
**作者**: architect（AI agent 代拟）/ Architecture Working Group
**状态**: 🔍 Proposed（示例设计草稿；未立项）
**父决策**: [ADR-0090](../adr/adr-0090-turn-loop-ownership-cpp-harness.md)（turn loop 归 harness；§2.9 不变量）、[ADR-0094](../adr/adr-0094-meta-loop-harness-bridge.md)（harness → meta-loop 桥接 `loop/meta_loop`）、[ADR-0091](../adr/adr-0091-native-tool-calling-protocol.md)（协议/能力位）、[meta-loop 架构](./meta-loop-architecture-2026-12.md)、[generate-subgraph-runtime spec](../../openspec/specs/generate-subgraph-runtime/spec.md)
**关联 change**: `backlog: turn-loop-example`（待 planner 立项；architect 不创建 openspec change）
**AC 映射**: 本文 §五 AC-1..AC-14；立项后回填 change AC 编号

---

## 一、背景与问题

- `examples/meta_loop` 已覆盖 **DSLEngine 直连 `generate_subgraph`** 的运行时（mock 两跳自繁殖 + 预算优雅收尾；
  `--real-llm` 单跳）。它不经过 harness。
- **turn → meta 的桥接**（`loop/meta_loop`，ADR-0094；实现已落地，2026-12-21 as-built 签批）目前只有单测
  `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 与 TUI 应用 `examples/pdk_chat_demo`
  （多插件 + 配置文件 + `enable_turn_loop` 默认 `false`）⇒ 缺一个**独立、可构建、可读、可跑真实 LLM**
  的 turn-loop 示例。
- `lib/loop/{react,plan_execute,fork_join}.agent.md` 是 `loop/run` 单趟 DSL 模板（ADR-0090 §2.2）：
  不含 `generate_subgraph`，其子引擎不注册 `loop/meta_loop`（`register_react_support_tools_for_child`）。
  **不**在本次范围内为它们增加 meta-loop 入口。

## 二、决策

### D1 形态与装配

- 新增 `examples/turn_loop/`（`turn_loop.cpp` + `CMakeLists.txt`），根 `CMakeLists.txt` 的
  `AGENTICDSL_BUILD_EXAMPLES` 段注册；**不改** `src/**` / `include/**` / `pdk/**` / `lib/**` 运行时。
  使用**公开** `ChatSession`（`include/agenticdsl/pdk/chat_session.h`），不直接 include 内部 `agent_harness.h`。
- **生命周期顺序（硬约束）**：局部变量声明顺序 **`PluginLoader loader` 必须先于 `DSLEngine engine`**
  （`ChatSession` 可后于二者；退出前可选 `session.dispose()`）。理由：`PluginLoader` 析构即 `dlclose`，
  而 engine registry 持有插件注册的 `std::function` 快照（析构时销毁）⇒ 若 `loader` 后声明则先析构，退出段错误
  （`src/modules/plugin/plugin_loader.cpp:553`、`src/common/tools/registry.cpp:74-90`；
  夹具同款顺序见 `test_meta_loop_bridge.cpp:190-205`）。声明顺序 ≠ 调用顺序。
- **插件定位与白名单**：`PluginLoader::load_so(path)` 直接 `dlopen(path)`，**不搜索**路径，且 `apply_path_whitelist`
  会拒绝构建树 `.so`（除非 `HYDRAFORGE_PLUGIN_PATH` 前缀命中，`plugin_loader.cpp:385-503`）。
  ⇒ 示例自行解析 `.so`：CMake 编译期宏 `LOOP_AGENT_SO_PATH` 优先（`add_dependencies(turn_loop LoopAgent)`），
  未命中时遍历 `loader.get_search_paths()` 找 `loop_agent/libLoopAgent.so`；找不到 ⇒ 可读错误 exit 1。
  `HYDRAFORGE_PLUGIN_PATH` 未设置时（仅当路径来自构建树）`setenv("HYDRAFORGE_PLUGIN_PATH", <build>/pdk, 0)`；
  若用户已设置但未覆盖构建树目录 ⇒ 报错提示需加入 `<build>/pdk`，不覆盖用户 env。
- **装配顺序**：
  1. `std::make_shared<InMemoryBus>()` + 订阅事件（`ChatSession::chat()` 对 `impl_->bus` 无空判直接解引用，
     `chat_session.cpp:778`；构造函数的 `if (impl_->bus)` 判空在 `:594`，不可依赖）⇒ bus 必传；
  2. 创建 `DSLEngine`（最小 dummy `/main`，仅作 registry/provider 宿主）并设置 provider（mock / real）；
  3. `loader.load_so(...)`（**必须先于** `loop/set_parent_provider`：该工具由 `libLoopAgent.so` 的
     `pdk_register_tools` 在 `load_so` 内注册（`plugin_loader.cpp:543-553`、`pdk_entry.cpp:683-724`），
     未加载时 `call_tool` 返回 `Tool not found`）；
  4. 调 `loop/set_parent_provider` 传**已装饰** provider 指针（`engine->get_llm_provider()`，与
     `examples/pdk_chat_demo/main.cpp:747-752` 同口径）；父引擎按 `examples/meta_loop.cpp:57-101`
     重注册带 `input_schema` 的 `calculate`（内置 `calculate` 无 schema ⇒ 名称/描述注入为空参 schema，
     真实 LLM S1 遵循度差）；
  5. 构造 `ChatSession`：`AgentConfig{enable_turn_loop=true}`，
     **显式 `tools = {"calculate", "loop/meta_loop"}`**（留空 = 暴露全部已注册工具，含 `web_search` /
     `session.*` / `loop/set_parent_provider`；也避免模型覆盖 `tls_parent_provider`，`tool_declarations.h:131-132`）；
     `set_llm_provider(*provider)`；`set_model_capabilities(native_tool_capability(provider->available_models()))`
     （不填 ⇒ harness 启动 fail-fast `CapabilityUnknown`）；
     `SessionConfig{persist_dir="", enable_input_thread=false, enable_transcript=false}`；保持
     `fold_turns=true` 默认值（`fold_turns=false` 时跨 `chat()` 重建历史只拷 `role`/`content`，丢
     `tool_call_id`/`tool_name` ⇒ 第二轮 tool 协议被破坏，`chat_session.cpp:1802-1813`）。
  6. 不注入 `CoordinatorBackend`/审批链：本地回路**仅**对 `ToolExposure::kModelOnly` 调 approval_gate
     （`tool_call_executor.h:329-335`），`loop/meta_loop` / `calculate` 均为 `kDirect` ⇒ 本地回路自动放行。
     示例注释**不得**暗示有审批保护（审批/审计链演示归 `pdk_chat_demo`）。
- **观测接缝**：保留 `InMemoryBus`；读事件前 `wait_for_drain()`；事件用于 `harness.turn.*` / `harness.run.*` /
  `tool.execution.start|end` 断言（见 §五观测基准）。
- `lib/loop/meta_loop.agent.md` 定位沿用 `find_loop_dir`（`HYDRAFORGE_LOOP_DIR` 或 cwd 上溯 `lib/loop`）；
  ctest `WORKING_DIRECTORY` 设项目根。

### D2 运行模式与 CLI

- **默认 mock**（无 key、确定性）：`MockLLMProvider` 脚本化响应，跑全部场景 S1–S10；ctest 注册
  `examples_turn_loop_smoke`（`LABELS smoke`，`PASS_REGULAR_EXPRESSION` 匹配汇总行，`WORKING_DIRECTORY` 项目根）。
- **`--real-llm`**：provider 解析与 `examples/meta_loop.cpp:265-339` / `tests/test_helpers/real_llm_env.h`
  对齐（`HYDRAFORGE_REAL_LLM_PROVIDER=deepseek|minimax|minimax-cn|opencode-go|qwen`；缺省
  `DEEPSEEK_API_KEY > MINIMAX_API_KEY`；缺 key / 未知 provider ⇒ stderr 可读错误 + exit 1，不静默回退 mock）。
  打印 provider/model/能力位；输出 `[SUMMARY] turn_loop real_llm PASS/FAIL`。不注册为 `must_realllm` ctest
  （示例由人工按文档命令跑；真 LLM 的 CI 守卫仍是 `tests/test_generate_subgraph_real_llm.cpp`）。
- `--scenario <id>` 只跑指定场景；`--list` 列出场景 id。
- **CI 边界（如实）**：GitHub Actions CI 的 preset 未开启 `AGENTICDSL_BUILD_EXAMPLES`（默认 `OFF`，
  `CMakeLists.txt:7`、`.github/workflows/ci.yml:84-90`、`CMakePresets.json:66-73`）⇒ 本示例的 smoke 仅在
  `-DAGENTICDSL_BUILD_EXAMPLES=ON` 的构建树注册，**默认 CI 不守门**；不为此修改 workflow（要进 CI 另立项）。

### D3 场景矩阵（覆盖合理 meta-loop 用法；mock-only 项标注理由）

| ID | 场景 | mock | real-llm | 覆盖的用法 / 断言意图 |
|---|---|---|---|---|
| S1 | turn loop 基线（`tool_call: calculate` → 最终文本） | ✅ | ✅ | harness 自身：2 次 provider 响应 = 2 turn；工具回填；`harness.turn.*` 事件 |
| S2 | harness → `loop/meta_loop` 单图（生成图含 `tool_call: calculate`） | ✅ | ✅ | 桥接（ADR-0094 实现已落地并 as-built 签批）；子引擎迭代不计 turn；prompt 注入 `available_tools`（含 `input_schema`）/ `remaining_budget`；返回 `ok` + `dynamic_paths` |
| S3 | `context` 显式通道 + 上下文隔离（验桥接显式通道白名单：不复制 harness 历史） | ✅ | ✅ | 仅 `prompt` + `context` 进入子引擎；harness 历史哨兵不出现在子引擎 prompt |
| S4 | 生成图内 `fork/join`（**逻辑** fan-out/join） | ✅ | ✅ | 生成图可承载 `fork`/`join`（实验 H）；当前 `execute_fork_branches` 串行（`topo_scheduler.cpp:465-466`），不断言并发；**不在** fork 分支内放 `generate_subgraph`（M8/I7；L-C7 起解析层确定性拒绝） |
| S5 | 生成图自繁殖（递归分解，2 hop） | ✅ | ❌ | 生成图内再 `generate_subgraph`；hop2 换唯一图路径；harness turns 不变；hop2 prompt 含 `last_generated` |
| S6 | 生成图内 `llm_call`（`llama-default`）+ 写回 | ✅ | ✅ | `llm_call` 写 `answer` → 后续生成节点 prompt 引用 `{{ answer }}`；证子步结果写回 |
| S7 | 深度预算耗尽优雅收尾 | ✅ | ❌ | 工具结果 `data.ok=false` + `terminated_by_budget=true` + `error_code=BudgetExhausted`；harness 仍收尾 |
| S8 | 同一会话连续两次 `chat()`（per-call reset） | ✅ | ✅ | 跨 turn 会话历史保留；两次调用新建子引擎、无第一轮 context/动态路径残留（验子引擎 per-call 新建 + 工具上下文不串轮） |
| S9 | 单次生成多张图 | ✅ | ❌ | 一次响应 ≥2 个 `/dynamic/**` 块 ⇒ `results.paths` / `dynamic_paths` 为数组（`test_meta_loop_bridge.cpp:365-386` 已守卫） |
| S10 | 负向：生成图调宿主工具 `fs/read` | ✅ | ❌ | 桥接白名单（ADR-0094 D5/V6）：`data.ok=false` + `error_code=ToolNotRegistered` |

**real-llm 只跑 S1/S2/S3/S4/S6/S8 的依据**：S5/S7/S9/S10 依赖模型按精确结构输出或故意耗尽预算，
真实 LLM 不可稳定保证且成本放大；其契约由 mock 场景与既有测试守卫。另：`max_llm_calls` / `max_nodes`
硬失败未在示例单独演示（由既有 `test_generate_subgraph_e2e` / ADR-0094 V4 守卫）。
**多跳路径**：`lib/loop/meta_loop.agent.md:31` 硬编码回复标题为 `/dynamic/meta_step`；多跳生成须换唯一图路径
（如 `/dynamic/meta_step_2`），否则撞重复路径拒绝（`topo_scheduler.cpp:418-422`）。

### D4 边界与不做（可测锁死）

- 生成图工具面 = 桥接白名单 `calculate` + `llama-default`；**不**转发宿主 `fs/*` / `shell/*`（S10 锁死）。
- 不把 meta-loop 加入 `loop/run` 的 `loop_type`（ADR-0094 选项 B 已否决）；不改
  `lib/loop/{react,plan_execute,fork_join}.agent.md`。
- 不启用/不演示 `on_invalid: retry`（模板未设该字段）、`on_signature_violation` 跳转（破坏性）、
  fork 分支内生成（不重建）、取消/超时/并行 worker（ADR-0094 D6）、跨层预算打通（Q6）。
- 不改 `lib/loop/meta_loop.agent.md`（`/__meta__` 预算与 `max_subgraph_depth: 3` 沿用）；需要新字段/新工具 ⇒
  停下交回，不越范围。
- 示例不演示审批链（见 D1）；不展示持久化/压缩/多 session 管理。

### D5 选项对比

| 选项 | 结论 | 理由 |
|---|---|---|
| **A. 新建 `examples/turn_loop`（公开 `ChatSession` + plugin loader；mock 默认 + `--real-llm`）** | ✅ 采纳 | 独立可读；依赖可控（pdk_chat_session + hydraforge_pdk + libLoopAgent.so）；mock 进 ctest 确定性守门（`AGENTICDSL_BUILD_EXAMPLES=ON` 构建树） |
| B. 在 `examples/meta_loop` 增加 harness 场景 | ❌ 否决 | 会把 pdk/plugin/dlopen 依赖带进只链 `agenticdsl_core` 的轻示例；关注点不同 |
| C. 只靠 `pdk_chat_demo` + `test_meta_loop_bridge` | ❌ 否决 | demo 需 TUI/配置/多插件且 turn loop 默认关；单测是断言载体不是示例 |
| D. 裸 `AgentHarness`（内部头）组装示例 | ❌ 否决 | `agent_harness.h` 在 `pdk/chat_session/src/`，非公开 API |
| E. 示例只演示直接调 `loop/meta_loop` 工具、不经 harness | ❌ 否决 | 漏掉 turn loop 本体 |
| F. 静态链接 `pdk_entry.cpp` 直接注册工具（不走 `dlopen`） | ❌ 否决 | 偏离生产插件形态、掩盖真实装配问题（白名单/路径/生命周期） |

## 三、后果 / 代价

- **正面**：turn loop 与 turn→meta 首次有可构建、可读、可跑真实 LLM 的独立示例；mock 场景是可运行用法清单；零运行时改动。
- **负面 / 代价**：依赖 `pdk_chat_session` / `hydraforge_pdk` / `libLoopAgent.so` 与 plugin 路径、`-Wl,--export-dynamic`
  与环境变量，比现有 examples 重；真实 LLM 场景存在模型遵循度波动（断言仅结构级）。
- **风险 / 已知限制**：
  - **同轮并行工具调用**：harness 默认并行执行同 turn 的多个 tool call（`agent_harness.cpp:757-763`、
    `tool_call_executor.h:563-580`）；`tls_parent_provider` 是 `thread_local`，worker 线程上为空 ⇒ 模型同轮混发
    `loop/meta_loop` + `calculate` 时 `loop/meta_loop` 得 `ProviderNotConfigured`（ADR-0094 D6）。
    real-LLM system prompt 引导「需要 meta-loop 时单轮只调 `loop/meta_loop`」；观察到该失败须打印为已知限制，不得静默当成功。
  - **失败分类**：对齐 `tests/test_helpers/real_llm_env.h:198-259` —— 仅余额/鉴权/限流/网络记 `blocked`；
    解析失败、schema/参数错误、`ToolNotRegistered` 记产品缺陷 `FAIL`，不混入 `blocked`。
  - 真实 LLM 若 provider 能力缺失会走自由文本 fallback；示例打印 provider/model/能力位以便定位。
- **回滚路径**：删除 `examples/turn_loop/`、根 `CMakeLists.txt` 的 add_subdirectory、`tests/CMakeLists.txt`
  smoke 注册与文档指针即可；无运行时可回滚项。

## 四、实现触点（供 planner/builder 立项，不构成新决策）

- 新增：`examples/turn_loop/CMakeLists.txt`（`add_dependencies(turn_loop LoopAgent)` + `LOOP_AGENT_SO_PATH` 宏）、
  `examples/turn_loop/turn_loop.cpp`（单文件优先，可按需拆场景辅助）。
- 修改：根 `CMakeLists.txt`（`AGENTICDSL_BUILD_EXAMPLES` 段）、`tests/CMakeLists.txt`（`examples_turn_loop_smoke`，
  `$<TARGET_FILE:turn_loop>`，`WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/..` = 项目根；注：
  `examples_meta_loop_smoke` 的 `WORKING_DIRECTORY` 是 `${CMAKE_CURRENT_BINARY_DIR}`（`tests/CMakeLists.txt:616`），
  本 smoke 有意不同）、`docs/architecture/meta-loop-architecture-2026-12.md`（§八/§十一指针）、
  `docs/architecture/README.md`（本文索引登记，已加）、`docs/active-status.md`（由 builder 同步；architect 写集不含该文件）。
- 参考夹具：`test_meta_loop_bridge.cpp`（脚本化响应/mock 解装饰层/`set_parent_provider`/`set_model_capabilities`/事件捕获）；
  `test_agent_harness.cpp:478-560`（`ChatSession` + `enable_turn_loop`）；CMake 链接参考
  `examples/pdk_chat_demo/tests/CMakeLists.txt:1734-1770`。

## 五、Verification（可勾选验收判据）

**观测基准（统一口径，断言不得读错信封层）**：

- **工具原始返回 JSON**：从 harness **下一次请求**的 `role:"tool"` 消息 `content` JSON 取，形状
  `{ok, data, meta}`（`tool_call_executor.h:278-287`）：`data` = 工具 raw JSON（桥接 `run_meta_loop` 输出：
  `ok` / `error_code` / `terminated_by_budget` / `dynamic_paths` / `results`）；**失败时 `meta.error_code`
  被本地回路统一写成 `"Unknown"`**（`tool_call_executor.h:426-438`）⇒ 断言一律用 `data.error_code`。
  （注：ADR-0023 v1.1 amendment 草案签批后 canonical wire code 变为 `meta.error_code` + 兼容期；届时按该 amendment D4 迁移断言，本轮基线不改。）
  mock 下该消息经 `MockLLMProvider::call_history()` 的 `GenerationRequest.messages` 读取（`TurnProviderAdapter`
  以 `messages` 传请求；`fold_turns=true` 时 `session.history()` 只有 user/assistant，不含 tool 消息）；
  子引擎生成请求在 `call_history()` 里 `prompt` 非空（`generate_subgraph` 用 `req.prompt`），harness 请求
  `prompt` 为空、`messages` 非空。
- **事件**：`InMemoryBus` 读前 `wait_for_drain()`；`tool.execution.end` payload 带 `tool` / `ok` / 整型
  `error_code`（`tool_call_executor.h:100-125`）；`harness.turn.end` 的 `tool_results` 仅
  `{tool, ok, tool_call_id}`（`agent_harness.cpp:837-849`）。
- **`ChatResult`**：`success` / `total_steps`（= harness turns）/ `response`；`session.history()`（fold 模式）
  仅用于跨 turn 会话内容核对。

- [ ] **AC-1 构建与范围**：`cmake -S . -B build-test -DAGENTICDSL_BUILD_EXAMPLES=ON` 可配置；`turn_loop` 目标可构建；
  进程正常退出 0（loader/engine 析构顺序验证，建议 ASan 构建树跑一次）；本次改动不触及
  `src/**` / `include/**` / `pdk/**` / `lib/**`（`git diff --name-only` 可判）。
- [ ] **AC-2 mock 冒烟**：默认（mock）运行 `turn_loop` 退出 0，输出汇总行（含 `PASS` 与场景计数）；
  `ctest --test-dir build-test -LE must_realllm -R examples_turn_loop_smoke --output-on-failure` 通过
  （构建树须带 `-DAGENTICDSL_BUILD_EXAMPLES=ON`；默认 CI 不构建 examples ⇒ 不在默认 CI 门禁）。
- [ ] **AC-3 S1 基线**：mock S1 断言 `ChatResult.success`、`total_steps == 2`；`calculate` 工具调用经 harness 发生
  （bus `tool.execution.end` `ok=true` 或 tool 消息 `data.result==5`）；`harness.turn.start/decision/end` 各 2 次；
  无 `loop.*` 事件族。
- [ ] **AC-4 S2 桥接与注入**：mock S2 断言 harness turns=2（子引擎生成调用不计 turn）；tool 消息
  `data.ok==true` 且 `data.dynamic_paths` 非空、`data.results.paths` 存在；子引擎首次生成 prompt 含
  `available_tools`（`calculate` 的 `input_schema`）与 `remaining_budget`（`subgraph_depth_left`）。
- [ ] **AC-5 S3 上下文隔离**：mock S3 断言子引擎生成 prompt 含传入 `context` 的值，且不含 harness 历史中的
  哨兵字符串（如 `SECRET_HISTORY_...`）；仅两个显式通道进入子引擎。
- [ ] **AC-6 S4 fork/join**：mock S4 生成图含 `fork` → 两分支（各写不同 key，如 `x_ran`/`y_ran` 或分支内
  `calculate`）→ 汇聚节点消费两分支结果 → `join`；运行 `data.ok==true` 且 `data.dynamic_paths` 非空；
  不断言并发耗时（当前串行）；生成图内不得出现「fork 分支内的 `generate_subgraph`」。
- [ ] **AC-7 S5 递归分解**：mock S5 两跳自繁殖，hop1 `/dynamic/meta_step`、hop2 `/dynamic/meta_step_2`
  （唯一路径）；mock call_history 显示 2 次子引擎生成请求（`prompt` 非空）；`data.ok==true`；harness turns 仍为 2；
  hop2 prompt 含 `last_generated`（含首轮路径）。
- [ ] **AC-8 S6 llm_call**：mock S6 生成图含 `llm_call(output_keys:["answer"])` → 后续 `generate_subgraph`
  的 `prompt_template` 引用 `{{ answer }}`；断言 hop2 生成 prompt 含写回值；LLM 调用总数在模板 `max_llm_calls: 6` 内；
  `data.ok==true`。
- [ ] **AC-9 S7 预算优雅收尾**：沿用模板 `max_subgraph_depth: 3`，排 3 条生成响应（`/dynamic/d1→d2→d3`，
  第 4 次在 `execution_session.cpp:273-281` 被深度拦截）+ 1 条 harness 收尾文本响应；断言 tool 消息
  `data.ok==false`、`data.terminated_by_budget==true`、`data.error_code=="BudgetExhausted"`（不断言
  `meta.error_code`）；harness 仍完成收尾（`ChatResult.success==true`）。
- [ ] **AC-10 S8 多轮与复位**：mock S8 同一 `ChatSession` 连续两次 `chat()` 均 success；会话历史保留第一轮
  内容；**仅对子引擎生成请求**（`prompt` 非空 / 含 `Additional context (JSON):`）断言不含第一轮 `context`
  哨兵；harness 第二轮请求合法携带第一轮历史，不纳入该负向匹配。
- [ ] **AC-11 S9 单次多图**：mock S9 生成响应含 ≥2 个 `/dynamic/**` 块（如 `m1`/`m2`）⇒ `data.results.paths`
  与 `data.dynamic_paths` 均为数组（size 2）、`data.ok==true`。
- [ ] **AC-12 S10 负向白名单**：mock S10 生成图调 `tool_call: fs/read` ⇒ tool 消息 `data.ok==false`、
  `data.error_code=="ToolNotRegistered"`；harness 仍把工具错误回填并收尾。
- [ ] **AC-13 真实 LLM 模式**：`--real-llm` 按 D2 解析 provider 并打印 provider/model/能力位；
  S1/S2/S3/S4/S6/S8 用结构级断言（`ChatResult.success`、bus `tool.execution.end` 对
  `loop/meta_loop` `ok=true`、turns 数、错误码等；不做文本精确匹配）；缺 key / 未知 provider ⇒ 可读错误 + exit 1；
  `--scenario` / `--list` 可用；builder 至少用一家真实 provider（如 `DEEPSEEK_API_KEY`）跑通并记录命令 +
  输出摘要（无 key ⇒ 记录 blocked，不宣称 pass）；失败分类按 §三（仅鉴权/额度/限流/网络记 blocked，
  解析/schema/参数/`ToolNotRegistered` 记 FAIL；同轮多工具触发 `ProviderNotConfigured` 记为 ADR-0094 D6 已知限制）。
- [ ] **AC-14 文档与边界**：`docs/architecture/meta-loop-architecture-2026-12.md` 的示例消费者/验证命令指针更新；
  `docs/architecture/README.md` 索引登记（含 Update-Trigger）；`docs/active-status.md` 同步（builder）；
  示例注释/README 写明白名单（仅 `calculate` + `llama-default`）、per-invocation 预算、mock-only 场景、
  宿主工具不转发、meta ⇸ turn。

## 六、验证命令（可复现）

| 检查项 | 命令 |
|---|---|
| 文档头四字段 | `head -12 docs/architecture/turn-loop-example-2026-12.md` |
| 索引登记 | `grep -n "turn-loop-example-2026-12" docs/architecture/README.md` |
| 实施后 mock 冒烟（预期） | `cmake -S . -B build-test -DAGENTICDSL_BUILD_EXAMPLES=ON && cmake --build build-test --target turn_loop -j4 && ctest --test-dir build-test -LE must_realllm -R examples_turn_loop_smoke --output-on-failure` |
| 实施后真 LLM 运行（预期） | `DEEPSEEK_API_KEY=sk-... ./build-test/examples/turn_loop/turn_loop --real-llm` |
| CI 未开 examples 核验 | `grep -n "AGENTICDSL_BUILD_EXAMPLES" CMakeLists.txt CMakePresets.json .github/workflows/ci.yml`（后两者无命中） |
| 桥接观测面参考 | `sed -n '270,290p' include/agenticdsl/tools/tool_call_executor.h; sed -n '420,445p' include/agenticdsl/tools/tool_call_executor.h` |
