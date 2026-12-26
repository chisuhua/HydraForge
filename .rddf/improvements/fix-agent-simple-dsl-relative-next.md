# fix-agent-simple-dsl-relative-next

**优先级**: 🟢 P2
**阶段**: dsl-runtime | **分类**: dsl-runtime | **类型**: bugfix
**主题**: agent_simple 示例 DSL 用相对 next 路径 ⇒ Next node not found: prepare
**Baseline items**: （无）

<!-- ledger-required -->

## Status: ✅ SHIPPED (2026-12-26：DSL next 改为完整节点路径 / initial.md 删除 / agent_simple smoke 注册 / dsl.md §4.3 写明 / llm_call 补 llama-default 工具桥接)

## metis 结论（2026-12-26 · 立项 gap 分析，预算 1 轮）

材料全文：`.rddf/reviews/fix-agent-simple-dsl-relative-next-metis.md`

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 真目标 = 主示例可运行 + 示例腐坏不再静默（不只修 `next` 语法） | Why 写双目标；AC 含 smoke 回归守卫 |
| 既成不对称 | `entry` 按相对路径拼（`topo_scheduler.cpp:693-694`，仅 `/main`），而 `next`/`branches`/`wait_for`/`on_failure` 走绝对路径 | 写入 Why 作裁定依据；选 A，不动 `entry` |
| 歧义（A/B 未裁定） | 二选一缺判据；选 B 须同时给 `branches`/`wait_for`/`on_failure` 口径 | **裁定 A**（最小、不改语义）：DSL 改 `/main/...` + `docs/specs/dsl.md` 写明 `next` 须为完整节点路径；B 记「待评估」 |
| 歧义（两处拷贝） | `simple.cpp` 与 `initial.md` 已不一致（`initial.md:5` 有 `entry: start`，`kDemoDsl` 没有）；`initial.md` 无消费者 | 改单一来源（`simple.cpp` 读 `initial.md` 或删 `initial.md`）；不再写「两处同步」 |
| 歧义（范围蔓延） | 「与 `fix-lib-dsl-end-soft-path` 守卫扩面合并评估」是范围蔓延 | 删掉；进「不做」 |
| 缺失 AC（exit 0 假设） | verify 报告里该示例还暴露过另两处（builtin `calculate` 重复注册 / decorator 包装后 Mock dynamic_cast），修 `next` 后未必 exit 0 | What Changes 第 1 步「先改一行实测」 |
| 缺失 AC（负向契约） | 选 A 缺「相对 next 如何失败、错误信息要点名」 | AC 写明现状错误信息 + 文档判据 |
| 缺失 AC（守卫细节） | `if(TARGET agent_simple)` + `LABELS smoke` + `PASS_REGULAR_EXPRESSION`；新 `add_test` 需重新 configure | AC 写明 |
| 缺失 AC（文档落点） | `docs/specs/dsl.md` 无「节点路径绝对/相对」规范段 | AC 点名 `§4.3 节点通用字段` 的 `next` 行 |
| 边界情况 | 动态图 `/dynamic/<id>/<node>`、`next` 两处消费点（`topo_scheduler.cpp:103` / `:843`）、`wait_for` 动态模板、空/异常输入、重复/环 | 选 A 不触发；列「不做」 |
| 邻接缺陷 | `examples/agent_basic/workflow.agent.md:45`、`pdk_chat_demo/dsl/*.example.md` 多处 `next: "/end"` 悬空（另一缺陷） | 另登记，不并入本次范围 |
| 优先级 | P2 理由不足 | 保留 🟢 P2：不阻塞任何行为，示例未接 ctest（登记理由 = 主示例 + CI 无覆盖） |

## Why

- **实测（2026-12-26，ADR-0098 change 验收 AC-B6 顺带发现，非该 change 引入）**：`examples/agent_simple` 退出码 1，报 `Next node not found: prepare`。
- **直接原因**：示例的 DSL 用了**相对** `next` 路径 —— `examples/agent_simple/simple.cpp:33,39,48,53`（内联 `kDemoDsl`）与 `examples/agent_simple/initial.md:9,15,24,29` 写 `next: [prepare]` / `[compute]` / `[ask_llm]` / `[end]`；而解析器给节点的 path 是 `/main/<id>`（`src/modules/parser/markdown_parser.cpp:214` `node_path = path + "/" + id`），`node_factory.cpp:26-33` 原样收下 `next` 不做解析，调度器在 `src/modules/scheduler/topo_scheduler.cpp:103` 查 `node_map_` 查不到 ⇒ 抛 `Next node not found: prepare`。
- **既成不对称（裁定依据）**：`entry` 是**相对**的（`topo_scheduler.cpp:693-694` 用 `graph.path + "/" + entry`，且仅 `/main`），但 `next`/`branches`/`wait_for`/`on_failure` 都是绝对路径（如 `examples/agent_loop/initial.md:18` `next: ["/main/llm_step"]`）⇒ 相对 `next` 不是既有语法，只是 agent_simple 一个示例写错了。
- **仓内仅此一例**：`examples/` + `tests/` 里只有 agent_simple 写相对 `next`（`grep -rEn "next: *\[?[a-zA-Z_]"`）。
- **为什么现在登记**：agent_simple 未接 ctest（`ctest -N` 只有 `examples_agent_loop_smoke` / `examples_agent_loop_legacy_marker`），示例已构建却不运行 ⇒ 这类腐坏不会被 CI 发现；且它是主示例之一（README/AGENTS 指向 agent_basic / agent_simple / agent_loop）。

## What Changes

1. **先实测（不动语义）**：把 `simple.cpp` 的 4 处 `next` 临时改成 `/main/...` 跑一次，确认「修完 `next` 即 exit 0」还是后面还有别的失败（verify 报告记过该示例还遭遇过 builtin `calculate` 重复注册 / wrapped Mock dynamic_cast 两处，已在 ADR-0098 change 中修了一部分）—— 以实测结果定本次范围。
2. **裁定 A（已选，最小且不改解析器语义）**：
   - `examples/agent_simple` 的 DSL 改为完整节点路径 `/main/prepare` / `/main/compute` / `/main/ask_llm` / `/main/end`；
   - 消除两份拷贝的 drift：**单一来源**（删掉无消费者的 `initial.md`）—— 不再让两份 DSL 各自漂移；
   - `docs/specs/dsl.md` 的 §4.3 节点通用字段 的 `next` 行写明：`next` 必须是**完整节点路径**（相对路径不解析）。
   - 相对 next 的替代方案 B（parser 解析 `<subgraph>/<id>`）**待评估、本次不做**。
3. **回归守卫**：给 agent_simple 加 ctest smoke（对齐 `tests/CMakeLists.txt:587-625` 的 `if(TARGET agent_loop)` 模式）：`examples_agent_simple_smoke` + `LABELS smoke` + `TIMEOUT 60` + `PASS_REGULAR_EXPRESSION "\\[OK\\] Engine ready\\. Execution succeeded\\."`；新增 `add_test` 后需重新 `cmake` configure；`AGENTICDSL_BUILD_EXAMPLES=OFF` 的树里不注册。

**不做**：不改 `entry` 的解析（`:693`）、`fork.branches`、`wait_for`、`on_failure`、`stop_path`；不改 parser / scheduler 语义（B 不做）；不把 `agent_basic` / `pdk_chat_demo/dsl/*.example.md` 的 `next: "/end"` 悬空路径并入（另一个缺陷）；不与 `fix-lib-dsl-end-soft-path` 的守卫扩面合并；不静默改断言。

## Acceptance Criteria

- [x] `examples/agent_simple` 运行 exit 0（实测命令先写清：在 build 树 `./examples/agent_simple`，输出 `[OK] Engine ready. Execution succeeded.`），不再抛 `Next node not found: prepare`（红：修复前 exit 1 `[FATAL] Next node not found: prepare`；绿：修复后 exit 0）
- [x] `examples/agent_simple` 的 DSL 只有**单一来源**（`initial.md` 删除；`simple.cpp` 内联 DSL 为唯一来源）—— 不再是两份拷贝
- [x] `examples_agent_simple_smoke` 注册进 ctest（`if(TARGET agent_simple)` + `LABELS smoke` + `PASS_REGULAR_EXPRESSION`），并实测「先红后绿」（红：修复前该测试不存在/二进制 rc=1；绿：ctest 通过）
- [x] `docs/specs/dsl.md` §4.3 节点通用字段 的 `next` 行写明「完整节点路径；相对路径不解析」
- [x] 相对 next（如 `next: [prepare]`）报 `Next node not found: prepare`（现状错误信息点名；parser/scheduler 语义未改）
- [x] 既有测试零失败、零 skip 变化（记录 `ctest -N` 前后总数与新增用例名）；新增 `add_test` 须重新 configure 后验证

## Capabilities

- 主示例 `agent_simple` 从「构建得出、一跑就抛」变成「可运行 + 有回归守卫」。
- `next` 路径语义从「只能靠各示例自己写对」变成「dsl.md 有明文 + smoke 守卫」。

## Impact

- **改动面**：`examples/agent_simple/simple.cpp`、`examples/agent_simple/initial.md`（合并或删除）、`tests/CMakeLists.txt`（smoke 注册）、`docs/specs/dsl.md`（`next` 行一行）。
- **风险**：单测基线（`ctest -N` 总数）会 +1；示例构建开关 `AGENTICDSL_BUILD_EXAMPLES=OFF` 时 smoke 不注册（对齐既有模式）。
- **估时**：≈ 0.5–1h（DSL 4 行 + 单一来源 + smoke + 文档一行）。
- **依赖**：无（与 ADR-0098 无关；由 change 验收 AC-B6 顺带登记）。
