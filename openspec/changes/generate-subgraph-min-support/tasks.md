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

- [ ] 2.1 design 补字段来源（只取既有注册表/预算，不新造状态）。
- [ ] 2.2 `inject_subgraphs_into_prompt` 注入 `available_tools` / `last_generated` / `remaining_budget`。
- [ ] 2.3 守卫测试：prompt 含三字段且缺省时为空而不抛。
- [ ] 2.4 `[must_realllm]` 生成质量对照（可选，有 key 时跑）。

## Phase 3 失败重试（gate: Phase 2 完成）

- [ ] 3.1 `on_invalid: retry|fail`（默认 `fail` = 现状），文档写清。
- [ ] 3.2 retry 把解析错误回喂模型 1 次；仍失败按 fail。
- [ ] 3.3 测试：retry 成功 / retry 仍失败 / `max_llm_calls` 仍按每次调用计数。

## Phase 4 真实消费者 + 真实 LLM E2E（gate: Phase 3 完成）

- [ ] 4.1 选一个可构建可跑的 `examples/` agent（非 `superpowers` 参考文档）作为消费者。
- [ ] 4.2 `[must_realllm]` E2E：生成 → 注册 → 执行 → 上下文落地。
- [ ] 4.3 条件项：若消费者需要稳定的 `output_keys` 类型，做单/多图归一（否则不做）。

## Phase 5 增量注册（条件性，仅在长链成为实际用法时进入）

- [ ] 5.1 性能基线（跳数 / 内存）。
- [ ] 5.2 只 clone 新节点的增量注册。
- [ ] 5.3 回归：既有 meta-loop E2E 全绿 + 基线改善可量化。
