# Tasks — generate-subgraph-min-support

> 粒度按设计约束拆到 ≤2h；Phase 2–5 在其 gate 满足前不开工。

## Phase 1 文档/实现对账（本批）

- [x] 1.1 `dsl.md §5.7`：示例删除 `next: "/dynamic/repair_123"`；字段表与执行器行为写明
      `output_keys` 只消费第一个 key（单图 = 字符串 / 多图 = 数组）与 `on_signature_violation` 的跳转语义。
- [x] 1.2 `dsl.md §5.7`：删除 `permissions: generate_subgraph: { max_depth: N }`，指向
      `execution_budget.max_subgraph_depth`。
- [x] 1.3 `dsl.md §6.5`：资源声明示例与资源类型表删除 `generate_subgraph: max_depth`。
- [x] 1.4 `dsl.md §7.2`：权限示例删除 `generate_subgraph: { max_depth: 2 }`。
- [x] 1.5 `node_executor.cpp`：`on_signature_violation` 生效（抛含 `Jumping to:` 的消息），
      删除不可达的 `is_valid` / warn 分支。
- [x] 1.6 `tests/`：签名违规跳转用例（strict + 有目标 ⇒ success + 目标执行；无目标 ⇒ 可读失败；
      目标不存在 ⇒ 可读失败）+ `output_keys` 单/多图两态。
- [x] 1.7 验证：`cmake --build build-test -j4` + 相关 ctest + `openspec validate generate-subgraph-min-support`。
      （实测：384/384 ctest PASS；openspec validate --strict 通过；docs_drift_audit 0 drift）
- [x] 1.8 同批修正其它可复制错误示例：`dsl.md §8.2`、`developer-guide.md`、`app-dev-guide.md`、
      `example.md`（`next: /dynamic/...`）；`developer-guide.md` 的 `max_depth` 权限示例。
- [ ] 1.9（noted，不在本批）`docs/specs/stdlib-v3.10.md` 的 `/lib/dslgraph/generate` 示例用
      `arguments:`（非 `GenerateSubgraphNode` 字段）且该库 API 未实现 —— 属设计文档；
      若该 API 立项再对齐。

## Phase 2 prompt 注入（gate: Phase 1 完成）

- [x] 2.1 design 补字段来源（只取既有注册表/预算，不新造状态）。见 design D5：
      `available_tools` ← `IToolRegistry::list_metadata()`；`last_generated` ← trace 最近成功
      `generate_subgraph` 的 `context_delta`（过滤 `__` 内部键）；`remaining_budget` ←
      `ExecutionBudget` 的 `max - used`。spec delta 已补。
- [x] 2.2 `inject_subgraphs_into_prompt` 注入 `available_tools` / `last_generated` / `remaining_budget`
      （`execution_session.cpp`；`ExecutionSession` 新增 `IToolRegistry&` 成员引用）。
- [x] 2.3 守卫测试：`tests/test_generate_subgraph_e2e.cpp` 用例 R1（含 schema 的工具 + 剩余预算值）、
      R2（`last_generated` 带入第二轮 prompt）、R3（缺省 `[]` / `null` 且不抛）。
- [x] 2.4 `[must_realllm]` 生成质量对照（可选，有 key 时跑）：`test_generate_subgraph_real_llm.cpp`
      新增「injected available_tools drive a tool_call generation」（prompt 不手写工具清单，
      靠注入 schema 生成 `tool_call(add_numbers)`）；2026-12-19
      `HYDRAFORGE_REAL_LLM_PROVIDER=minimax-cn` 实跑 PASS。

## Phase 3 失败重试（gate: Phase 2 完成）

- [x] 3.1 `on_invalid: retry|fail`（默认 `fail` = 现状），文档写清（`dsl.md §5.7` 字段表 +
      执行器行为；`node.h` / `node_factory.cpp` / `node.cpp::clone` 同步）。
- [x] 3.2 retry 把解析错误回喂模型 1 次；仍失败按 fail（范围限解析/格式错误；签名违规 /
      重复路径注册失败 / provider 错误不重试）。每次重试的 LLM 调用经 `set_llm_call_consumer`
      计入 `max_llm_calls`。
- [x] 3.3 测试：`tests/test_generate_subgraph_e2e.cpp` S1（解析错误回喂后成功）/ S2（缺
      `graph_type` 格式错误回喂后成功）/ S3（两次都失败）/ S4（默认 fail 不重试）/
      S5a-S5b（`max_llm_calls` 按每次调用计数、耗尽时拒绝重试）/ S6（签名违规不重试）。

## Phase 4 真实消费者 + 真实 LLM E2E（gate: Phase 3 完成）

> ⚠️ 执行顺序：按用户指示在本批（2026-12-18）先于 Phase 2/3 落地；Phase 2/3 仍待办。

- [x] 4.1 可构建可跑的消费者示例：`examples/meta_loop/`（`meta_loop.agent.md` + `meta_loop.cpp`
      + `CMakeLists.txt`；根 `CMakeLists.txt` 的 examples 块注册）。演示两 hop 自繁殖后自然停止、
      `output_keys` 单图字符串、`max_subgraph_depth: 1` 优雅收尾（`terminated_by_budget`）。
      ctest smoke：`examples_meta_loop_smoke`（`tests/CMakeLists.txt`，`if(TARGET meta_loop)` 守卫）。
- [x] 4.2 `[must_realllm]` E2E：`tests/test_generate_subgraph_real_llm.cpp`（真跑引擎：
      `DSLEngine::from_markdown` + `set_llm_provider` 真 provider → generate_subgraph →
      注册 → 执行 `/dynamic/llm_plan/done` → 上下文落地）；ctest label 已加入 `must_realllm`
      白名单（`tests/CMakeLists.txt`），`HYDRAFORGE_SKIP_REAL_LLM=1` 时短路 skip。
      **2026-12-18 实跑**：`HYDRAFORGE_REAL_LLM_PROVIDER=minimax-cn` 与 `=opencode-go` 均 PASS
      （provider 配置见 `tests/test_helpers/real_llm_env.h`，对齐 `~/.config/opencode/opencode.jsonc`）。
- [x] 4.3 条件项：消费者只读单图 `output_keys`（字符串）⇒ 条件不成立，不做单/多图归一。
- [x] 4.4 真实 LLM E2E 加 `tool_call`（2026-12-18）：prompt 里**手写工具清单**
      （`calculate` 及参数）—— Phase 2（D9）未做、prompt 不自带 schema 的临时手段；
      断言 `sum.result == 5` + trace `/dynamic/llm_plan/calc`。
      同步补 CI 可跑的 mock 回归：`test_generate_subgraph_e2e.cpp` 用例 Q
      （动态图内 `tool_call` 执行并写上下文；per tests/AGENTS.md「只用真 LLM 守卫 = 反模式」）。
- [x] 4.5（2026-12-18）`examples/meta_loop` 示例补**工具调用**与 `--real-llm` 模式：
      - mock 场景 1 的两张动态图各含一个 `tool_call`（`calculate` 2+3 / 2*3），
        断言 `sum.result==5`、`product.result==6`；
      - `--real-llm` 用真实 provider（`HYDRAFORGE_REAL_LLM_PROVIDER` 选 minimax-cn /
        opencode-go / deepseek / qwen）跑同一份 `meta_loop.agent.md`，prompt 手写工具清单，
        断言模型生成的图含 `tool_call` 且 `sum.result==5`；
      - 实跑：`=minimax-cn` 与 `=opencode-go` 均 PASS。

## Phase 5 增量注册（条件性，仅在长链成为实际用法时进入）

- [ ] 5.1 性能基线（跳数 / 内存）。
- [ ] 5.2 只 clone 新节点的增量注册。
- [ ] 5.3 回归：既有 meta-loop E2E 全绿 + 基线改善可量化。
