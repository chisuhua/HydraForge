# `generate_subgraph` 能否实现 LLM 自主驱动的循环？——能力边界与扩展点评估

> **问题**: `generate_subgraph` 是不是一个「非典型循环」？能否用它表达「LLM 自己决定继续/停止」的自主循环，作为未来能力扩展点？
> **结论**: **技术上可以，而且是真实的自主循环**——但不是 turn/run 的替代品。它实现的是 **「LLM 生成工作流 → 调度器执行 → 再生成」的元循环（meta-loop）**：LLM 每轮写的是**整张 DSL 图**（含 fork/join/工具调用），不是一次工具调用。当前有 4 个必须先修的缺陷，否则只能在特定拓扑下工作。
> **方法**: 9 个运行时实验（A-I），自编译 driver 直接驱动 `DSLEngine`，不改仓库代码。实验源在 `/tmp/opencode/gen_subgraph_probe*.cpp`。
> **关联**: `docs/research/2026-11-27-dsl-agent-loop-feasibility.md`（turn/run 不可行）、`.rddf/improvements/dsl-generator-loop-hardening.md`。

---

## 一、实验矩阵（全部实测）

| # | 场景 | 结果 | 说明 |
|---|------|------|------|
| A | 主图 `start → gen → end`，gen 生成单节点动态图 | ❌ `Unmet dependencies or cycles. Unexecuted nodes: ["/dynamic/mock_generated"]` | 主图 `end` 先执行并硬终止，动态图未跑 |
| B | 主图 `start → gen`（gen 无 next），生成单节点动态图 | ✅ success | 动态节点执行，`from_mock:"true"` 进入 context |
| C | 自繁殖：`d1(start→gen2→无end)`，gen2 生成 `d2`，d3… | ✅ success，3 次 LLM 调用 | traces: `/main/gen → /dynamic/d1/start → /dynamic/d1/gen2 → /dynamic/d2/start → /dynamic/d2/gen3` |
| D | 动态图内含硬 `end`（`gen2 → end`） | ❌ `Unexecuted nodes: ["/dynamic/d2"]` | 动态图的硬 `end` **终止整个调度器**，后续轮次不再执行 |
| E | `/__meta__` 设 `max_subgraph_depth: 1` | ❌ `Budget exceeded: Subgraph depth limit reached` | 预算是**硬失败**，不是优雅停止 |
| F | 重复生成同一路径 `/dynamic/d1` 两次 | ✅ success，2 次调用 | 静默注册重复节点（`node_map_` 后者覆盖、`all_nodes_` 保留两份） |
| G | 动态图内同时有 `gen2` 与未执行的兄弟节点 `b` | ✅ success | `b` 在下一轮 rebuild 前已执行；未观察到 in_degree 重复计数导致的卡死 |
| H | 动态图内含 `fork → x,y → join` | ✅ success | 动态图可以承载并行结构；`fork`/`join` 本身不进 trace（与主图一致） |
| I | 动态图内 `gen2` 与「未执行前驱 `p1 → q`」并存，5 次重复 | ✅ 5/5 success | 已验证**不是**重复注册挂死路径（`dynamic_graphs_` 元素被 move 走，不会二次 clone） |

关键 trace（C）：

```
/main/start /main/gen
/dynamic/d1/start /dynamic/d1/gen2
/dynamic/d2/start /dynamic/d2/gen3
```

这说明**链条式自繁殖成立**：每一轮生成的图里再放一个 `generate_subgraph`，调度器重建后继续执行。

---

## 二、机制拆解：它到底怎么"循环"

```
main: start → gen(prompt, output_keys)
        │
        ├─ LLM 返回 "### AgenticDSL '/dynamic/d1' ..." 
        ├─ parse_from_string → ParsedGraph
        ├─ append_graphs_callback → TopoScheduler::append_dynamic_graphs
        ├─ 节点完成 → rebuild_dynamic_graph()
        │     ├─ all_nodes_ = clone(旧节点) + clone(新图节点)
        │     ├─ build_dag() 重算 in_degree
        │     └─ seed_initial_ready_queue()（**不清空旧 ready_queue_**）
        └─ 主循环继续 → 新图的 start 节点执行
              └─ 若新图含 generate_subgraph → 回到第一步
```

- **状态是连续的**：动态节点在同一个 `Context` 上执行，`new_context` 逐节点回传；生成的节点可以读 `{{ task }}`、上一轮写入的字段。
- **控制流由模型写**：生成的图可含 `fork/join`（实验 H 已验）、`assign`、再次 `generate_subgraph`；`tool_call`/`llm_call` 未验；`assert` 的失败跳转当前因空格 bug 不可用（见 `.rddf/improvements/fix-dsl-assert-jump-target.md`）。
- **终止条件**：模型不再输出 `/dynamic/...` 图（解析不到动态路径）→ 本轮不追加 → 队列耗尽 → 结束。

### 与 turn/run 的本质区别

| 维度 | turn/run（Pi / 待建 harness） | generate_subgraph meta-loop |
|------|-------------------------------|-----------------------------|
| 每轮模型输出 | 文本 + tool_calls | **一整张 DSL 图** |
| 执行者 | harness 直接调工具 | 调度器解析并执行图 |
| 控制流 | 固定（工具循环） | **模型可写**（分支/并行/断言/再次生成） |
| 观察回填 | tool_result 消息 | 图内节点写入 Context |
| 失败处理 | 工具错误回给模型 | 生成非法 DSL → 整轮失败（无修复） |
| 成本核算 | 每轮 usage | 引擎 budget 通过 decorator 记账，但 `loop/run` 返回的 `tokens_used`/`cost_usd` 仍硬编码 0（`pdk_entry.cpp:851-852`） |
| 适用 | 日常编码任务 | 工作流综合 / 搜索 / 递归分解 |

**一句话**：turn loop 是「模型选动作」，meta-loop 是「模型写程序」。两者正交，可以叠加（harness 的某一轮调用 meta-loop 做复杂子任务）。

---

## 三、当前能做什么 / 不能做什么

### 能做（受条件约束）

1. **LLM 自主决定是否继续**：输出 `/dynamic/...` 图 = 继续；输出非动态内容 = 停止。
2. **每轮可执行结构化的图**：`assign` / 再次生成 / fork/join 已验；`tool_call` / `llm_call` 代码上可用但未实测；`assert` 跳转有缺陷（另案）。
3. **跨轮状态累积**：Context 在节点间流动，下一轮生成时可引用。
4. **有硬上限**：`max_subgraph_depth`（生成次数）、`max_nodes`（总节点数）可封顶。
5. **前提**：生成的块必须声明 `graph_type: subgraph` + `nodes:`（否则 parser 走「单节点」分支，多节点图会被丢弃——实验 C 首次失败即此原因，`markdown_parser.cpp:133-176`）。

### 不能做 / 当前缺陷

| # | 缺陷 | 证据 | 影响 |
|---|------|------|------|
| D1 | **重建 DAG 不清空旧 ready queue** | 实验 A：`/main/end` 先执行，动态图未跑 | 生成节点有 `next` 时，主图下游会抢跑并硬终止 |
| D2 | **动态图里的硬 `end` 终止整个调度器** | 实验 D：`/dynamic/d2` 未执行；`check_end_termination`（`topo_scheduler.cpp:793-802`）对任意非 fork/系统节点的 END 默认返回 `true` | 自繁殖图不能含硬 `end`；可临时写 `termination_mode: soft`（未实测） |
| D3 | **预算超限是硬失败** | 实验 E | 不能作为"达到上限就优雅收尾"的循环边界 |
| D4 | **`max_llm_calls` 不统计生成调用** | `execute_generate_subgraph` 直接调 `llm_provider_->generate`，不走 `try_consume_llm_call`；`record_llm_call` 只记成本不记次数（`budget_controller.cpp:92-110`） | 生成循环不受 `max_llm_calls` 约束，只受 `max_subgraph_depth`/`max_nodes` |
| D5 | **重复路径静默注册** | 实验 F | `node_map_` 后者覆盖、`all_nodes_` 保留两份；靠 `executed_` 才不会二次执行，无诊断信息 |
| D6 | **每次重建 clone 全部节点** | `rebuild_dynamic_graph` 克隆整个 `all_nodes_`（`:746-775`） | N 轮 × k 节点 → O(N²) 克隆；注意 `dynamic_graphs_` 元素被 move 走，**不会**二次注册（实验 G/I 已排除重复注册挂死） |
| D7 | **无 E2E 测试** | `tests/test_generate_subgraph_callback.cpp` 只验 callback；`test_executor_with_mock_provider.cpp` 只验 `call_count` | 本文件 A-I 是首批端到端证据 |
| D8 | **生成失败无修复** | 非法 DSL → `execute_generate_subgraph` throw → 整轮失败 | 模型一次写错就中断 |
| D9 | **prompt 不含工具 schema** | `inject_subgraphs_into_prompt` 只列可用子图 | 模型不知道工具名/参数，生成 `tool_call` 易错 |

---

## 四、作为「未来扩展点」的评估

### 4.1 值得做，但要先定位正确

- **不要**把它当作 turn/run 的替代（日常编码需要稳定的工具协议与上下文管理）。
- **应当**把它定位为 **「LLM 自写工作流的元循环」**：适合
  - 任务分解策略搜索（让模型设计多路方案再比较）；
  - 递归分解（每个子问题生成一个子图）；
  - 工作流综合 / 自我改写（DSL 作为可执行的中间表示）；
  - 与 fork/join 结合做"模型设计的并行计划"。
- 这与 Pi 的 `codemode` 是同一族但更强：codemode 让模型写 **JS 脚本调工具**；这里让模型写 **可调度、可预算、可审计的 DAG**。

### 4.2 成为可用扩展点的前提（按优先级）

| 优先级 | 修复 | 理由 |
|--------|------|------|
| P0 | **D1 就绪序修正**：把新注册图的 `in_degree==0` 节点插到 ready queue **前端**（或延迟 `END` 终止直到动态图跑完）。⚠ **不要清空队列**——实验 G 中合法的兄弟节点 `b` 会丢 | 否则生成节点有后继就必失败（实验 A） |
| P0 | **D2 动态 `end` 语义**：动态图的 `end` 只结束本图，不终止调度器 | 否则自繁殖链在第一轮就断（实验 D） |
| P1 | **D3 预算优雅收尾**：达到 `max_subgraph_depth` 时正常结束并返回 `terminated_by_budget=true` | 循环边界应是正常出口 |
| P1 | **D4 生成调用计入 `max_llm_calls`** | 否则预算模型对生成循环失效 |
| P1 | **D5 重复路径检测**（拒绝或改名） | 避免静默污染图 |
| P2 | **D8 生成失败修复回路**（把解析错误回给模型重试 1 次） | 降低一次写错即中断 |
| P2 | **D9 prompt 注入工具 schema + 上轮结果 + 剩余预算** | 提升生成质量 |
| P2 | **D7 E2E 测试**（A-I 场景固化） | 现在没有回归保护 |
| P3 | **D6 增量注册**（只 clone 新节点） | 长循环性能 |

### 4.3 建议的显式协议（若要产品化）

```yaml
- id: gen
  type: generate_subgraph
  prompt_template: |
    You are designing the next workflow step.
    Task: {{ task }}
    Previous result: {{ last_result }}
    Remaining budget: {{ budget_left }}
    Available tools: {{ available_tools }}
    Reply with exactly one block:

    ### AgenticDSL `/dynamic/<unique-id>`
    ```yaml
    graph_type: subgraph        # ← 必须，否则整图被丢弃
    nodes:
      - {id: start, type: start, next: ["/dynamic/<unique-id>/..."]}
      # ... 你的节点
    ```
    ...or plain text (no `/dynamic/` block) to stop.
  output_keys: ["generated_path"]
  # 新增（建议）:
  max_iterations: 8            # 或复用 max_subgraph_depth
  on_invalid: retry            # retry|fail
```

配套：`iteration` 计数器进 Context、`dsl.generated` / `dsl.executed` 事件、每次生成的 usage 计入账本。

---

## 五、对路线图的影响

1. **不改变 P0 结论**：turn/run 仍由 harness 持有；`generate_subgraph` 不是替代。
2. **新增一个「未来扩展点」条目**（不进 13 周主计划）：
   - 先修 D1/D2（P0 级，约 1-2 天）——它们是**现有 DSL 的缺陷**，不修的话任何动态图用户都会踩；
   - 再评估是否产品化为「meta-loop」能力（P2，估 5-8 天，含协议/事件/测试）。
3. **与 Pi 对齐的关系**：Pi 无等价能力（它的 codemode 仍是 harness 内的脚本层）。若做成，这是 HydraForge 的**差异能力**，应写进 objective 的 §三（作为「DSL 的价值」而非「对齐项」）。

---

## 六、诚实边界

- 实验 C 只跑到 2 轮（3 次 LLM 调用）；**未验证长链（>50 轮）的内存/克隆成本**。
- 未验证生成图跨图引用（`next` 指向主图节点）的行为；可能有环/卡死风险。
- `fork/join` 在动态图中**已验简单形态**（实验 H：`fork → x,y → join` success），但未验证「动态 fork 与主图 fork 嵌套」「branch 再生成子图」。
- 未验证 `termination_mode: soft` 的动态 `end` 是否真能不终止（代码上 `check_end_termination` 对 soft 返回 false，但未实测）。
- 未验证生成图里调用 `tool_call` / `llm_call` 的行为（只验了 `assign` / `generate_subgraph` / `fork/join`）。

---

## 附录：复现

```bash
# 编译（与 tests 相同的链接集）
c++ -O0 -std=c++23 -I. -Iinclude -Isrc -Isrc/modules \
  -Iexternal/nlohmann_json/single_include -Iexternal/inja/include \
  -Iexternal/yaml-cpp/include -Iexternal/taskflow -Iexternal/cpp-httplib \
  /tmp/opencode/gen_subgraph_probe.cpp -o /tmp/opencode/gen_subgraph_probe \
  build/libagenticdsl_core.a ...   # 见 tests/*/link.txt
/tmp/opencode/gen_subgraph_probe    # A/B/C
/tmp/opencode/gen_subgraph_probe2   # D/E/F
/tmp/opencode/gen_subgraph_probe3   # G/H
/tmp/opencode/gen_subgraph_probe4   # I（5 次重复）
```

**观察要点**：`agent_basic`/driver 默认走 mock provider，`MockLLMProvider::set_fixed_response` 会对**每一次** `generate` 返回同一段文本；自繁殖实验必须用 `enqueue_response` 逐轮喂不同图，最后用 `set_fixed_response("")` 表示停止。
