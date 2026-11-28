# DSL 能否实现 Agent Loop（turn/run）？——代码与运行时论证

> **问题**: 不引入新的 C++ harness，仅用现有 DSL（`.agent.md` + TopoScheduler）能否表达 Pi 的 turn/run 循环（一次 assistant 响应 + 工具执行 → 有工具结果就再开一轮）？
> **结论**: **不能（内建不可行）**。当前的 DSL 是「单趟有向无环图执行器」：一个 `run()` 内每个节点最多执行一次，回边直接导致整图失败。循环只能由 **外部驱动者**（C++ 调用方反复 `run()`）实现——这正是现有 `examples/agent_loop` 的做法，而该示例当前还跑不起来。
> **方法**: 源码取证 + 3 个运行时实验（`build/agent_basic` + 自编译 driver），实验文件在 `/tmp/opencode/`，不修改仓库代码。
> **关联**: `docs/architecture/2026-11-27-coding-agent-objective.md` §3.2 / `.rddf/improvements/coding-agent-turn-loop.md`。

---

## 一、判定摘要

| 能力 | 现状 | 判定 |
|------|------|------|
| DSL 图内表达回边（A → B → A） | `in_degree` 永不归零 | ❌ 运行时失败 |
| 同一 `run()` 内节点重复执行 | `executed_` 集合拦截 | ❌ 结构上不可能 |
| 跨 `run()` 重复执行 | 每次 `run()` 新建 scheduler | ✅ 可行，但循环在调用方 |
| DSL 内递归调用 `loop/run` | 子引擎工具表只有 4 个工具，不含 `loop/run` | ❌ Tool not registered |
| `assert on_failure` 前向跳转（早退） | 跳转目标带前导空格 | ❌ 实测 "Node not found" |
| 动态子图自繁殖 | 存在 `generate_subgraph`，且已实测可自繁殖 | ✅ 可循环（受约束），但属于「模型写程序」的 meta-loop，不是 turn 循环 |
| 静态展开 N 段 think/act | 可写，N 固定 | ⚠ 有界，不是 turn 循环 |

---

## 二、证据 A：调度器是单趟执行，回边必失败

### A1. 代码事实

1. **DAG 构建只做入度统计，没有环检测**：`TopoScheduler::build_dag()` → `parse_node_wait_for_deps()` 对每条 `next` 执行 `in_degree_[next_path]++`（`src/modules/scheduler/topo_scheduler.cpp:78-101`）。没有 DFS/拓扑排序的环检测——环不会在构建期报错，而是在运行期卡死。
2. **每个节点最多执行一次**：主循环第一道门是 `if (executed_.count(found.path) > 0) continue;`（`:205`），节点成功后才 `executed_.insert(found.path)`（`:266`）。即使某个节点被重新放进 ready queue，也会被跳过。
3. **未执行节点 = 整图失败**：`finalize_execution()` 用 `all_nodes_ - executed_` 计算未执行集合，非空即返回 `"Execution stopped: Unmet dependencies or cycles. Unexecuted nodes: ..."`（`:672-693`）。
4. **唯一的"重排"机制是 assert 跳转**（`:811-821`），但它只换 ready queue，不放宽 `executed_`；且见证据 E，它本身是坏的。

### A2. 运行时实验（回边）

DSL：

```yaml
nodes:
  - {id: start, type: start, next: ["/main/a"]}
  - {id: a, type: assign, assign: {ping: "pong"}, next: ["/main/b"]}
  - {id: b, type: assign, assign: {pong: "ping"}, next: ["/main/a"]}
```

运行：

```
$ ./build/agent_basic /tmp/opencode/cycle_test.md
[❌ ERROR] Execution stopped: Unmet dependencies or cycles. Unexecuted nodes: ["/main/a","/main/b"]
```

**解释**：`a` 与 `b` 互相抬高对方的 `in_degree`，二者永远不满足入队条件；`start` 执行后没有可执行节点，主循环退出，`finalize` 判定失败。这不是"环检测"，是"卡死后的统一报错"。

---

## 三、证据 B：跨 `run()` 可迭代，但循环属于调用方

### B1. 代码事实

`DSLEngine::run()` 每次调用都**新建 scheduler、重新注册所有节点、重新 build_dag**（`src/core/engine.cpp:342-390`，`auto scheduler_unique = scheduler::create(...)` 在 `:357`）。`executed_` 是 `TopoScheduler` 的成员，所以每次 `run()` 都是全新状态。

### B2. 运行时实验（三次 `run()`）

自编译 driver（链接 `build/libagenticdsl_core.a`），对同一个 `DSLEngine` 连续 `run()` 三次：

```
run 0 success=1 traces=/__system__/budget_exceeded,/__system__/end_soft,/__system__/noop,/main/start,/main/inc,/main/end,
run 1 success=1 traces=.../main/start,/main/inc,/main/end,
run 2 success=1 traces=.../main/start,/main/inc,/main/end,
```

**解释**：每次 `run()` 都从 `start` 完整重跑。**跨调用可以迭代，但"是否再跑一轮、带什么上下文"完全由调用方决定**——这就是外部驱动。

### B3. 项目自己的例子已经这么做

`examples/agent_loop/agent_loop.cpp:85-118`：

```cpp
for (step = 0; step < max_steps; ++step) {
    auto result = engine->run(ctx);          // 1) 跑一遍 DAG（单趟）
    ctx = result.final_context;              // 2) 取回上下文
    ... provider->generate(...)              // 3) 调 LLM
    ctx["history"].push_back(...);           // 4) 累积历史
    engine->continue_with_generated_dsl(...);// 5) 把生成结果并入图
}
```

对应的 DSL（`examples/agent_loop/initial.md`）只有 `start → llm_step → end`——**没有任何回边**。循环 100% 在 C++ 里。

> **附带发现（示例失效）**：该示例今天跑不起来：
> ```
> $ ./build/examples/agent_loop/agent_loop initial.md
> [ERROR] engine is not using MockLLMProvider
> ```
> 原因：`set_llm_provider` 必然用 `CostTrackingDecorator` 包装（`engine.h:136-140`），而示例用 `dynamic_cast<MockLLMProvider*>(engine->get_llm_provider())`（`agent_loop.cpp:56`）直接转，必然失败。测试里有正确的解包 helper（`examples/pdk_chat_demo/tests/test_plan_execute_loop_integration.cpp:46-53`，先转 decorator 再 `inner()`），示例没跟上。**项目目前没有一个可运行的 agent-loop 示例。**

---

## 四、证据 C：DSL 里的 `agent_loop:` 是惰性元数据

三个循环文件都声明了：

```yaml
name: react-loop
agent_loop: react        # ← lib/loop/react.agent.md:6
```

但 `grep -rn "agent_loop" src/modules/parser src/modules/scheduler src/modules/executor src/core` **零命中**（只有 C++ 类目录名与宏包含路径）。也就是说：

- parser 不读 `agent_loop` 字段；
- scheduler 不据它选择循环策略；
- `loop/run` 只是在加载文件时按 `loop_type` 参数选**文件**（`pdk_entry.cpp:483-520`），文件内容仍是普通 DAG。

**`agent_loop:` 只是一个注释性标签**。它让读者以为"DSL 声明了循环"，实际上没有。

三个循环文件的实际拓扑（全部单趟）：

| 文件 | 拓扑 | 回边 |
|------|------|------|
| `lib/loop/react.agent.md` | start → think → decide → act → observe → end | 无（`observe.next = [/main/end]`，`:41`） |
| `lib/loop/plan_execute.agent.md` | start → plan → execute → verify → end | 无 |
| `lib/loop/fork_join.agent.md` | start → fork(3) → join → synthesize → end | 无 |

---

## 五、证据 D：子引擎拿不到 `loop/run`，无法递归成环

`loop/run` 的真实执行路径（`pdk_entry.cpp:780-815`）：

1. `DSLEngine::from_markdown(agent_content, *tls_parent_provider)` —— 新建子引擎；
2. 子引擎构造函数里 `tool_registry_(tools::create_tool_registry())`（`engine.cpp:96-99`）——**全新空注册表**；
3. `register_react_support_tools_for_child(*child)` 只注册 4 个工具（`pdk_entry.cpp:130-196`）：
   - `loop/decide_react`
   - `finish`
   - `loop/process_task`
   - `loop/execute_plan`
4. **`loop/run` 不在其中**。

因此在 `lib/loop/react.agent.md` 的 `act` 节点里写 `tool: loop/run` 会直接 `Tool not registered`。想在 DSL 内"递归调用自己"没有入口。

`loop/execute_plan` 是唯一带递归潜力的工具（它自己又建子引擎并注册同样的 4 个工具），但它的语义是「LLM 先生成一份新 DSL，再执行」——每层递归都要求模型重新生成代码，**不是"工具结果回填后继续同一轮对话"**。而且它同样无法回到父图的下一个节点（父图节点只执行一次）。

---

## 六、证据 E：唯一的控制流逃逸（assert 跳转）也是坏的

`assert` 失败时的设计意图是跳到 `on_failure`（`node_executor.cpp:365-370`）：

```cpp
throw std::runtime_error("Assert failed. Jumping to: " + node->on_failure.value());
```

调度器用 `process_jump()` 解析（`topo_scheduler.cpp:811-821`）：

```cpp
static constexpr std::string_view kJumpMarker = "Jumping to:";   // 注意：没有尾随空格
NodePath target = message.substr(pos + kJumpMarker.size());      // → " /main/end"
```

消息里冒号后有一个空格（`": " + target`），marker 不含空格，于是 `target` 带上前导空格，`node_map_` 查不到。

**运行时实验**（`assert` 条件恒假，`on_failure: /main/end`）：

```
[❌ ERROR] Node not found in map:  /main/end      ← 两个空格
```

**结论**：`on_failure` 跳转当前不可用。因此"静态展开 + 提前退出"这条退路也断了。即便修好，它也只是**前向跳转**：向后跳会被 `executed_` 拦（`:205`），仍然成不了循环。

`YIELD` 是唯一被设计成"可重新执行"的节点：yield 时节点尚未写入 `executed_`（`insert` 在 yield 返回之后，`:266`），`resume_yield()` 恢复状态后可再执行（`:879-902`）。但 resume 必须由外部调用者驱动——**仍然不是内建循环**。

---

## 七、受限变体：DSL 能"勉强"表达的有界循环

| 变体 | 机制 | 能力上限 | 主要问题 |
|------|------|----------|----------|
| **V1 静态展开** | 手写 N 段 `think_i → act_i → observe_i`，`act` 用动态工具名 | 最多 N 步，N 编译期固定 | 图膨胀（3N 节点）；无法动态终止（jump 坏）；每步都要带全量历史；预算按节点数计 |
| **V2 动态子图自繁殖** | `generate_subgraph` 生成 `/dynamic/...`，其中再含 `generate_subgraph` | **已实测可循环**（3 次 LLM 调用，traces 跨 2 层动态图） | 每轮要 LLM **生成整张 DSL**（不是工具调用）；生成节点有 `next` 时会被主图下游抢跑（实验 A）；动态图内硬 `end` 会终止全局（实验 D）；预算超限是硬失败（实验 E）；无 E2E 测试。**详见 `docs/research/2026-11-27-generate-subgraph-loop-capability.md`** |
| **V3 父引擎调 `loop/run`** | 父图 `tool_call: loop/run`，子引擎跑单趟 | 每次调用一圈 | 父节点只执行一次；要 N 次就得写 N 个节点 = V1 |
| **V4 YIELD 驱动** | 节点 yield，外部反复 `resume_yield` | 由外部决定 | 循环控制器在调用方，不在 DSL；语义是流式恢复，不是 turn |

**共同点**：没有一种能在"一次执行内，由模型决定是否继续"。而 Agent Loop 的定义恰恰是后者。

---

## 八、三条可行路径对比

| 路径 | 做法 | 改动面 | 风险 | 能否达到 Pi 的 turn/run |
|------|------|--------|------|--------------------------|
| **A 外驱 Harness（推荐）** | C++ `AgentSession` 持有 `while`：组装请求 → 调 provider → 执行 tool calls → 回填 → 判断继续；每轮可调用 DSL 做单 turn 推理 | 新增 harness 层；DSL 不动 | 中（新代码，但不动核心调度器） | ✅ 完整（多 turn、队列、压缩、中止） |
| **B 调度器支持循环** | 允许回边 + 迭代计数 + 节点重新入队；`executed_` 改为按迭代计数 | `TopoScheduler` 核心语义、预算、终止性、`finalize` 全改 | 高（DAG 保证被打破，所有"无环"假设失效） | ⚠ 可表达控制流，但 turn 的请求组装/工具协议/压缩仍缺 |
| **C 静态展开 N 段** | 生成固定 6-8 段 ReAct 图 | 只改 DSL 文件 | 低 | ❌ 有界、不能动态终止、成本高 |

**推荐 A**：它不要求反转 ADR-0089（被软停用的是 C++ *reasoning loop 类*，不是 harness 的 *turn 循环*），也不破坏 DAG 的不变量。B 的代价被低估了：`finalize_execution` 的"全部节点必须执行"、`in_degree` 预算模型、fork/join 的分支调度都建立在无环假设上。

---

## 九、对现有路线图的修正

1. **P0 结论不变**：`coding-agent-turn-loop` 仍是第一优先级；本论证把它从"设计判断"升级为"运行时事实"。
2. **新增 P0 小项（0.6）**：
   - 修 `examples/agent_loop` 的 mock 解包（或改写为"外驱循环"正例），让项目有一个可运行的 loop 示例；
   - 处理 `agent_loop:` 惰性元数据：要么在 parser 里实现（不推荐，见路径 B），要么删除并在文档说明"DSL 是单趟"。
3. **新增独立 bug 提案**：`fix-dsl-assert-jump-target`（前导空格导致 `on_failure` 永久失效）。这不是 loop 问题，但影响所有用 assert 做守卫的 DSL。
4. **文档修正**：
   - `docs/specs/architecture.md:461` 把 `react.agent.md` 描述为 "think → decide → tool_call → observe 循环"，应改为"单趟 ReAct 步骤"；
   - `docs/specs/architecture.md:512` 已诚实写"循环 (goto/while) 支持需要继续增强"，保留并加指针到本文；
   - `docs/specs/dsl.md:1160` "拒绝循环" 与 `pdk/loop_agent/README.md:182` "DSL DAG 无环物理约束" 是正确表述，作为权威引用。

---

## 十、未验证项（诚实边界）

| 项 | 为什么没验 | 影响 |
|----|-----------|------|
| V2 长链（>50 轮） | 只跑到 2 轮；每轮 `rebuild_dynamic_graph` clone 全部节点 | 性能/内存增长未实测上限 |
| 动态图内 fork/join | 未构造；调度器重建与 fork 状态机的交互未验证 | 影响"模型设计的并行计划"这一用法 |
| 动态图跨图引用 `next` | 未构造；可能产生环/卡死 | 需要路径策略约束 |
| 动态 `end` + `termination_mode: soft` | 代码上 `check_end_termination` 对 soft 返回 false，未实测 | 可能是实验 D 的临时规避 |
| YIELD 驱动的极限行为 | 只读了代码（`:253-267`、`:879-902`），未跑 | 不影响主结论 |

---

## 附录：复现命令

~~~bash
# 1) 回边失败
cat > /tmp/opencode/cycle_test.md <<'EOF'
### AgenticDSL `/main`
```yaml
nodes:
  - {id: start, type: start, next: ["/main/a"]}
  - {id: a, type: assign, assign: {ping: "pong"}, next: ["/main/b"]}
  - {id: b, type: assign, assign: {pong: "ping"}, next: ["/main/a"]}
```
EOF
./build/agent_basic /tmp/opencode/cycle_test.md
# → Execution stopped: Unmet dependencies or cycles. Unexecuted nodes: ["/main/a","/main/b"]

# 2) assert 跳转失败
#    (condition 用 "{{ 0 }}" 规避 YAML 把 false 解析成布尔)
./build/agent_basic /tmp/opencode/jump_test.md
# → Node not found in map:  /main/end

# 3) 跨 run 重执行
#    自编译 driver: /tmp/opencode/run_twice.cpp（链接 build/libagenticdsl_core.a）
/tmp/opencode/run_twice
# → 三次 run 都出现 /main/start,/main/inc,/main/end
~~~
