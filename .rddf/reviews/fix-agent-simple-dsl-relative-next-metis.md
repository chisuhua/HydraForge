# metis gap 分析 — fix-agent-simple-dsl-relative-next

- **日期**: 2026-12-26
- **轮次**: 1（预算 1 轮）
- **对象**: `.rddf/improvements/fix-agent-simple-dsl-relative-next.md`
- **结论载体**: 材料（无判定行）；改进项已按建议修订，逐条处置见该提案 `## metis 结论` 表

---

## 原始输出（metis subagent，ses_d505e46b4ffeg2T9GY27JJJ9bu）

### 隐藏意图

- 真正要达成的是两件事：**主示例 `agent_simple` 可运行**，以及**示例运行不再静默失效（构建成功但一运行就失败却没人发现）**。修复 `next` 语法路径只是达成后者的手段之一；草稿把「语义二选一」摆成菜单却不做裁定，实际是把决策成本推回给 planner。
- 已有先例可以据此裁定：DSL 里 **`entry` 本来就按相对路径处理**（`topo_scheduler.cpp:693-694` `graph.path + "/" + entry`，但只对 `/main` 生效；全仓 `examples/` 与 `tests/` 有 30+ 处 `entry: start`），而 `next` / `branches` / `wait_for` / `on_failure` 全部传绝对路径。草稿完全没有提到这个不对称，而它是这次「二选一」真正的判据来源。
- 还有一项隐含诉求：**不希望把这次改动扩大成 parser change**（P2 定位）。

### 歧义

- **「A 与 B 二选一」没有列出裁定标准**：缺「成本、语义一致性、未来写法风险」对照表，也不说明选 B 时 `fork.branches`、`wait_for`、`on_failure`、`stop_path` 是否同样按相对路径处理。
- **B 的实现位置没说清**：可在 parser（`markdown_parser.cpp:214` 知道 graph path）或 node_factory 或 scheduler（`topo_scheduler.cpp:103`）。且 `next` 有**两处**消费点：`topo_scheduler.cpp:103`（静态建图）与 `:843`（`add_dynamic_edges_for_new_nodes`）。
- **「两处同步」的精确含义不清**：`simple.cpp` 与 `initial.md` 目前**已经不一致**（`initial.md:5` 有 `entry: start`，`kDemoDsl` 没有），且 `initial.md` 无消费者（`simple.cpp` 只用内联 `kDemoDsl`）。
- **「可加一条文档/守卫」「守卫扩面可合并评估」** 范围未定 ⇒ 明确写「本次不做」。
- **「纳入示例运行清单」** 没定义：示例冒烟测试在 `tests/CMakeLists.txt:587-625`（`if(TARGET agent_loop)` / `if(TARGET meta_loop)` + `LABELS smoke`），没有独立清单文件。
- **「基线 398/398 PASS，总数 412」** 没说明 build tree / 过滤条件 / `AGENTICDSL_BUILD_EXAMPLES` 是否开启。
- **优先级 P2** 与「主示例之一、已腐坏、CI 不覆盖」论证不匹配：补 P2 理由或改 P1。

### AI slop 风险

- **B 的「全套路径解析器」是过度设计**（`../`、拒绝不存在的 id、`/__system__/*` 特判、绝对路径透传）；相对 entry 的先例只有 `graph.path + "/" + entry` 这一种极简拼接。
- **「两处同步」是幻觉式一致性**：无机制保证一致 —— 这正是本次缺陷的结构性原因（drift 已发生）；正确做法是单一来源（删 `initial.md` 或让 simple.cpp 读它）。
- **守卫判据选错会变 slop**：写「next 必须是绝对路径」的字符串正则会漏掉 `next: "/end"`（`examples/agent_basic/workflow.agent.md:45`、`examples/pdk_chat_demo/dsl/*.example.md` 多处 —— 绝对是绝对，但目标 `/end` 在 `/main` 图里不存在）。要守就守「目标节点存在」。
- **「与 fix-lib-dsl-end-soft-path 守卫扩面合并评估」** 是范围蔓延暗示 ⇒ 删掉或挪「不做」。

### 缺失的验收标准

- **「修了 next 之后 `agent_simple` 真能 exit 0」目前只是假设**：verify 报告里同一示例还暴露过另外两处（builtin `calculate` 重复注册、decorator 包装后 Mock 指针转换）⇒ 必须「先改一行绝对路径跑一次确认 exit 0」。
- 选 A 缺「相对 next 如何失败、错误信息要点名」的负向契约；选 B 缺 absolute + `@v1`（`docs/specs/dsl.md:326`）兼容 AC。
- 守卫可执行化细节：`if(TARGET agent_simple)` + `LABELS smoke` + `PASS_REGULAR_EXPRESSION "\[OK\] Engine ready\. Execution succeeded\."` + **需重新 `cmake` configure** 才注册新 `add_test`；固定 412 基线会因新增用例而矛盾。
- `docs/specs/dsl.md` 写入哪一节未点名（现无「节点路径绝对/相对」规范段）。
- 选 B 的 AC 缺：相对 resolved、绝对透传、`/__system__/*` 不受影响、目标不存在报错点名 resolved path；动态图 `/dynamic/<id>` 的 base path。

### 边界情况

- **`entry` 只对 `graph.path == "/main"` 做相对拼接**（`topo_scheduler.cpp:693`）；若选 B 照抄且顺手改 `entry` 属范围蔓延。
- **`next` 的两处消费点**：静态 `build_dag`（:103）与动态 `add_dynamic_edges_for_new_nodes`（:843）；`try_expand_exec_node`（`markdown_parser.cpp:216, :250`）展开的节点、`generate_subgraph` 生成的 `/dynamic/<id>/<node>` 图都走相对路径解析面。
- **`wait_for` 是动态模板**（`:789-807` Inja 渲染），与静态 `next` 不同类；B 不能碰 `wait_for` 字符串形式。
- 空/异常输入：`next: []`、`next: ""`、`next: ["./prepare"]`、`next: ["/main/../x"]`、id 含 `/`、单节点块。
- 重复与环：已有「next 重复只执行一次」与「回边拒绝」语义，相对解析后不能重复入边。
- 悬空绝对路径相邻缺陷：`agent_basic/workflow.agent.md:45`、`pdk_chat_demo/dsl/*.example.md` 多处在 `/main` 图里写 `/end`。
- 示例构建开关：`AGENTICDSL_BUILD_EXAMPLES` 默认 OFF（`CMakeLists.txt:7`）；若 build-test 关了它，`./build-test/examples/agent_simple` 不存在。
- 证据强度：L16「全仓仅此一例」用的正则漏掉带引号 / 块列表 / `branches` / `on_failure` 的相对写法，需要解析器走一遍全仓确认，不能凭 grep。

### 建议修改

1. **先做裁定再立项（删掉「二选一」菜单）**：先临时改 `/main/...` 跑一次记录输出；裁定门槛 = 能否同时给 `branches`/`wait_for`/`on_failure` 统一口径，不能则选 A + 文档写 `next` 必须完整节点路径（§4.3 字段表），B 记「待评估」；把 `entry` 相对、`next` 绝对的不对称写进 Why 作判据依据。
2. **删掉「两处同步」AC，改单一来源**：`simple.cpp` 读 `initial.md` 或删 `initial.md`。
3. **补全「不做」清单**：`entry` 解析（:693）、`fork.branches`、`wait_for`、`on_failure`、`stop_path` 不动；`agent_basic` / `pdk_chat_demo` 的 `/end` 悬空是另一缺陷（登记不在本次）；删「与 fix-lib-dsl-end-soft-path 守卫扩面合并评估」。
4. **补写 B 的实现落点与消费点**（若保留 B）：解析放 parser（知道 graph path），覆盖 `:103` 与 `:843`。
5. **修 AC 可验证性**：改为「既有测试零失败、零 skip 变化（记录前后总数与新增用例名）」，不写死 412；写清需重新 `cmake` configure；写清 BUILD_EXAMPLES=OFF 不注册；守卫写具体（`tests/CMakeLists.txt` + `examples_agent_simple_smoke` + `LABELS smoke` + `TIMEOUT 60` + `PASS_REGULAR_EXPRESSION`，建议解析级「next 目标存在」守卫）。
6. **换证据**：用 `MarkdownParser` 遍历 `examples/` 与 `tests/` 列出所有相对/悬空 next 的实测输出替换 grep。
7. **P2 理由补一句**，或改 P1。

---

## 处置（planner 侧，2026-12-26）

- 裁定 **A**（最小、不改 parser 语义）；B 记「待评估」。
- 两项均采纳：先实测、单一来源、补「不做」清单、AC 去掉固定数字、点名 `dsl.md §4.3` 与 smoke 注册细节。
- 优先级保留 🟢 P2（不阻塞任何行为），理由写入 Why。
- 逐条映射见提案 `## metis 结论` 表。
