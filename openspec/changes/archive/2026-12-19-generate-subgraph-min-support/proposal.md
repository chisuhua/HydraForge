# generate-subgraph-min-support

**source_improvement**: dsl-generator-loop-hardening
**关联研究**: `docs/research/2026-11-27-generate-subgraph-loop-capability.md`

## Why

**定位（已定）**：`generate_subgraph` 是「模型写程序」的 meta-loop（模型每轮写一整张
`/dynamic/**` DAG），与 turn loop（「模型选动作」）正交，二者可叠加；turn 归属仍由 C++ harness
持有（ADR-0090 §二.9）。用户已决定**保留**该能力，本 change 是保留决定的支持面。

**现状事实（可复核，2026-12-18）**：

- 缺陷 D1/D2/D3/D5 与「`max_llm_calls` 计生成调用」已修（`dsl-generator-loop-hardening`
  第一阶段 6/6，2026-11-28），`tests/test_generate_subgraph_e2e.cpp` 12 cases 全绿。
- **零生产消费者**：`lib/` 0 处、`pdk/` 0 处、编译进构建的 `examples/` 0 处；
  `examples/superpowers/*.agent.md` 是参考文档（无 CMakeLists、不被测试加载）；
  ChatSession / `chat()` 路径不使用它（动态子图走 `loop/execute_plan` 工具）。
  唯一真实执行者是测试。`docs/architecture/agent-orchestration-architecture-2026-08.md:480`
  已记录「零生产用例」，本次复核仍成立。
- **文档与实现 4 处矛盾**（design D1–D4）：`max_depth` 权限、`on_signature_violation`、
  `output_keys` 多键、静态 `next: /dynamic/...`。
- **模型看不到决策所需信息**：`inject_subgraphs_into_prompt` 只注入 `available_subgraphs`
  （`execution_session.cpp:158-164`），无工具 schema、无上轮结果、无剩余预算。
- **生成失败无修复回路**：非法 DSL 直接整轮失败（`node_executor.cpp:722-724`）。

**为什么现在做**：保留 = 接受维护成本。若不设支持线，该能力会停在「文档说能用、实现半能用、
没人用」的状态，后续读者会把已解决的缺口当待办重议。

## What Changes

### Phase 1（本批，立即执行）

对齐 `docs/specs/dsl.md` 与实现（裁决见 design D1–D4）：

- `max_depth`：删除 3 处文档声明（`§5.7`、`§6.5` 资源表、`§7.2` 权限示例），指向全局
  `execution_budget.max_subgraph_depth`；
- `on_signature_violation`：**实现**跳转（复用 assert 跳转的 `"Jumping to:"` 契约），
  并删除不可达的 warn 分支；
- `output_keys`：文档写明只消费第一个 key 与值类型规则（单图 = 字符串，多图 = 数组）；
- 静态 `next: /dynamic/...`：文档写明不支持未注册动态路径，删除错误示例。

### Phase 2（prompt 注入）

`inject_subgraphs_into_prompt` 增加可用工具 schema（名 + 参数）、上一轮生成结果、剩余预算。

### Phase 3（失败重试）

`on_invalid: retry|fail`（默认 `fail` 保持兼容）；`retry` 把解析错误回喂模型 1 次。

### Phase 4（真实消费者 + 真实 LLM E2E）

至少一个可运行消费者（example agent 或 `lib/` 子图）+ 1 条 `[must_realllm]` E2E
（CI 无 key 时按既有 `must_realllm` 口径跳过）。

### Phase 5（条件性）

增量注册（D6，O(N²) clone）仅当长链成为实际用法时进入；本 change 不承诺。

## Capabilities

- 文档与实际执行语义一致（不再有可复制的错误示例）。
- 签名违规可按节点声明跳转恢复，而不是中断整个 run。
- 生成 prompt 携带模型决策所需的上下文。
- 生成失败可按策略重试。
- 该能力至少有一个真实消费者与一条真实 LLM E2E。

## Impact

- **改动面**：`docs/specs/dsl.md`（Phase 1）；`src/modules/executor/node_executor.cpp`（Phase 1/3）；
  `src/modules/scheduler/execution_session.cpp`（Phase 2）；`tests/`（Phase 1/4）；`examples/`（Phase 4）。
- **风险**：`on_signature_violation` 跳转复用 `process_jump`，会清空待跑队列并短路被放弃分支
  （与 assert 跳转同语义）⇒ 文档必须写明；不改变默认行为（strict 默认、无跳转目标时仍失败）。
- **依赖**：ADR-0090（turn 归属）、ADR-0071 §D3（DSL 节点扩展）、ADR-0072（派生实施）。
- **Non-goals**：不替代 turn loop；不改 `/dynamic/**` END 语义与就绪序（已 ship）；
  不改预算模型；不为假想消费者扩 L3 契约。

## Acceptance

- [x] AC-1 文档契约一致：`dsl.md` 不再声明任何未实现的 `generate_subgraph` 字段/权限；
      被删除的每条声明在 design 里有裁决理由。
- [x] AC-2 签名违规跳转：单测证明 strict 下签名违规跳到 `on_signature_violation` 目标且 run success；
      目标不存在时是可读失败。
- [x] AC-3 `output_keys` 语义文档与实现一致（单图/多图两态各一条断言）。
- [x] AC-4 静态 `next` 到未注册动态路径：文档明确「不支持」，且无可复制的错误示例。
- [x] AC-5 零回归：相关 ctest 全绿 + `openspec validate generate-subgraph-min-support` 通过。
- [x] AC-6 真实消费者示例：`examples/meta_loop` 在 `AGENTICDSL_BUILD_EXAMPLES=ON` 下可构建，
      且有 ctest smoke `examples_meta_loop_smoke`（两 hop 自繁殖后停止 + `output_keys` 单图字符串 +
      `max_subgraph_depth` 优雅收尾断言）。
- [x] AC-7 真实 LLM E2E：`tests/test_generate_subgraph_real_llm`（`must_realllm` label）真跑引擎并断言
      「生成 → 注册 → 执行 → 上下文落地」；含动态图内 `tool_call`（Phase 2 起 prompt 由引擎注入
      `available_tools` schema 驱动，2026-12-19 对齐）；
      无 key 的 CI 被 `-LE must_realllm` 排除，`HYDRAFORGE_SKIP_REAL_LLM=1` 时短路 skip；
      另有 mock 回归 `test_generate_subgraph_e2e.cpp` 用例 Q 在 CI 守护同一路径。
- [x] AC-8 prompt 注入（Phase 2）：`available_tools` / `last_generated` / `remaining_budget`
      三个变量在 `prompt_template` 可渲染；来源为既有注册表/预算/轨迹对象（design D5）；
      缺省时为空（`[]` / `null`）且不抛异常（守卫测试）。
- [x] AC-9 失败重试（Phase 3）：`on_invalid: retry|fail`（默认 `fail`）；retry 把解析/格式错误
      回喂模型 1 次（成功 / 仍失败两态）；默认 fail 不重试；每次 LLM 调用（含重试）计入
      `max_llm_calls`（design D6）。
