# ADR-0092 组 B 的实施裁定与取证（2026-12-08）

> **本文性质**：**实施裁定 + 取证记录**，不是新 ADR。
> 决策本体在 [`adr-0092-external-tool-security-defaults.md`](../adr/adr-0092-external-tool-security-defaults.md)
> 的 §D1 / §D6；本文只回答「组 B 今天到哪了」「D6 为什么这么裁」「实施时的边界在哪」。
> **不写实施步骤**（那是 OpenSpec change 的 tasks）。

---

## 一、组 B 现状（逐条，可核对）

| # | 验收项 | 状态 | 取证 |
|---|---|---|---|
| B1 | 路径 3（`fork/clone/branch` 命令）传**注册元数据** | ✅ **2026-12-08 成立** | 命令侧经 `lookup_tool_metadata()` 真查 `list_metadata()`；查不到 ⇒ 返回可读 error 并拒绝。守卫 `test_session_tree_commands`（含 `B1: command-side refuses when the tool is not in the registry`）。⚠️ 首版用「注册时那份副本」，被 critic BLOCKER-1 判为「仍是调用点构造 + 查不到无从拒绝」⇒ 改为真查 |
| B2 | 路径 3（`node_executor`）同上 + 无策略分支按 D6 | ✅ **2026-12-08 成立** | `dispatch_to_tool` 从 `list_metadata()` 取 meta，查不到即抛错拒绝；无策略分支用 `FailClosedReadonlyPolicy` + `ApprovalHandler`。守卫 `test_dispatch_metadata_from_registry`（4 cases / 8 断言）。⚠️ 该守卫走 `approval_handler_` 分支 —— coordinator 分支因既有的 `caller_layer` 缺失恒失败（见 §四） |
| B3 | 审批回调不恒 `true`；`--yolo` 逃生口 | ✅ **已成立** | 4.3 落地：`cli_options.yolo`；`console_approval.h` 的 `make_demo_approval_gate` / `make_demo_host_callback`；`main.cpp:972/984/1029` |
| B4 | 审批走独立 transport，不裸读 stdin | ✅ **已成立** | `console_approval.h` 用 `/dev/tty` + `poll(2)`；守卫 `tests/test_approval_transport.cpp` |
| B5 | 无交互通道立即失败，不挂起 | ✅ **已成立** | `make_approval_callback` 对 `nullopt` 立即拒绝、不 sleep；守卫 `examples/pdk_chat_demo/tests/test_yolo_turn_loop_e2e.cpp`（6 cases / 35 断言，2026-12-08 ship） |
| B6 | §D3 的 6 项取代 + 1 项登记 | ⚠️ **部分**（属 4.3 change 文档面，本轮未核） | 逐项核对入口见 ADR §D3 表 |
| B7 | 无策略路径按 D6 分级 | ✅ **2026-12-08 成立** | `FailClosedReadonlyPolicy`（`src/common/policy/`）；守卫 `test_fail_closed_readonly_policy`（7 cases / 19 断言）+ `test_dispatch_metadata_from_registry`（4 cases / 8 断言）。三条负向对照实测变红 |

> **ADR 状态口径**：截至 2026-12-08，组 A 全成立、组 B 只剩 **B6（部分/未核）**。
> B6 属 4.3 change 的文档面（design / spec 的降级文字），不是代码缺口。

---

## 二、D6 的裁定依据（「有元数据、无策略」这一格）

### 2.1 缺口是怎么发现的

D1.2 写的是「拿不到注册元数据 ⇒ 拒绝执行」。但实测这条**在该路径上不触发**：

```
node_executor.h:94          IToolRegistry& tool_registry_;         // 执行器持有注册表
node_executor.cpp:301       for (auto& [n, meta] : tool_registry_.list_metadata())  // 已在用
node_executor.cpp:524-530   dispatch_to_tool(...) { ToolMetadata meta; meta.name = ...; meta.category = Execute; }
node_executor.cpp:564-568   } else { registry.call_tool(...) }      // ← 无策略直调
```

⇒ 真正缺的是「有元数据、没有 `IExecutionPolicy` 实例」时的判定口径。

### 2.2 破坏面实测（决定了为什么不能字面「一律拒绝」）

> ⚠️ **取证对象订正（oracle 2026-12-08 指出）**：影响面的判据是「该测试**是否直接构造
> `NodeExecutor`**」，不是「是否用 `tool_call` 节点」——经 `DSLEngine` 的路径**恒有**
> `ApprovalHandler`（`engine.cpp:110/463`），走的是 `approval_handler_` 分支，**不受**
> `:564-568` 影响。

| 事实 | 取证命令 | 结果 |
|---|---|---|
| **两个 in-house host 都到不了该分支** | `grep -n "approval_handler_\|tool_coordinator_" src/core/engine.cpp examples/pdk_chat_demo/main.cpp` | `engine.cpp:110/463` 恒构造 `ApprovalHandler`；`main.cpp:1037` 注入 `ToolCoordinator` |
| **直接构造执行器的用例可达、且大量存在** | `grep -rn "NodeExecutor executor(" tests/` | `test_executor.cpp:52` 等（含 6+ 个 `ToolCallNode` 用例） |
| 这些工具多为内部 ReadOnly | `grep "ToolMetadata{\"" src/common/tools/registry.cpp` | `web_search` / `get_weather` / `calculate` 均 `ToolCategory::ReadOnly` + `ApprovalPolicy{true,true,false,false}` + domain `builtin` |
| 测试自定义工具也可能是 ReadOnly | `tests/test_scheduler.cpp:504,513` / `tests/test_executor.cpp:150` | `always_fail` / `downstream_marker` / `echo` 均 `ReadOnly`；⚠️ `echo` 用 5 位聚合初始化，**省略 approval** ⇒ 落默认 `agent = true` |

⇒ 字面「一律拒绝」会让上述用例失败：这是**功能回归**，不是安全改进。
⚠️ 但注意：`ReadOnly + agent=true` **不等于**「需审批即拒」——`ApprovalHandler` 先判
`can_skip`（`approval_handler.cpp:46-53`）、而 `can_skip = ReadOnly && !force`
（`agent_mode_policy.cpp:19-20`）⇒ 有策略路径上它们**本来就被跳过**。D6 的 row 4 与该结论同宽。

### 2.3 三个方案与裁定

| 方案 | 结论 | 理由 |
|---|---|---|
| 字面「一律拒绝」 | ❌ 否决 | 见 §2.2；且 D1.2 的触发条件（拿不到元数据）在此不成立 |
| **按注册元数据做闭合判定（D6，5 行 + 默认拒绝）** | ✅ **采纳** | row 4 与 `can_skip` 同宽；其余四格覆盖外部来源 / 底线 / `kModelOnly` / 非 ReadOnly |
| 加 engine 级开关默认放行 | ❌ 否决 | 多一个安全面，且要回答「默认值 fail-safe」；D6 无需开关即满足 |

**放行格为什么安全**（与有策略路径逐字对齐）：

```
approval_handler.cpp:46-53   先 can_skip，后 requires_approval   // 顺序关键
agent_mode_policy.cpp:19-20  can_skip = (category == ReadOnly && !force_approval_always)
```

D6 的 row 4 = `ReadOnly && !force && domain 非 mcp: && exposure != kModelOnly`
⇒ **与 `can_skip` 同宽**，另多两道收紧。⚠️ 因此**不能**按「`requires_approval_in_agent`
是否为 true」判 —— 内置 `web_search`/`calculate` 是 `{true,true,false,false}`，
按后者会被误拒，但它们在有策略路径上因 `can_skip` 先命中而**放行**。

> **oracle 2026-12-08 指出的初稿缺陷（已修）**：初稿有 row「需审批即拒」，与放行格互斥
> ⇒ 实际等同「一律拒绝」，与「不能一律拒绝」的论证自相矛盾。删除该行后闭合。

#### oracle 初稿缺陷对照表（`ses_dab9e36d8ffe5Gh5r1YZuB9i0O`，REJECT → 全部采纳）

| # | 缺陷 | 修正 |
|---|---|---|
| 1 | **row「需审批即拒」与放行格互斥**：内置 `web_search`/`calculate` 是 `{true,true,false,false}`，会被它拒，而它们正是「不能一律拒绝」的理由 ⇒ 初稿实际等同「一律拒绝」 | **删除该行**，改为对齐 `can_skip`（`approval_handler.cpp:46-53` 先 `can_skip`；`agent_mode_policy.cpp:19-20` 的 `ReadOnly && !force`） |
| 2 | 漏 `exposure == kModelOnly` ⇒ 有策略路径必拦的组合会被放行 | 新增 row 3（`kModelOnly ⇒ 拒绝`） |
| 3 | 判据表不闭合：`WriteFile` 可合法注册成全 false，落在表外 | 新增 row 5 **默认拒绝兜底**（含 `kHidden` 与未知 category） |
| 4 | 回归取证指错对象：经 `DSLEngine` 的用例恒有 `ApprovalHandler`，**不受**该分支影响 | 证据改指**直接构造执行器**的 `test_executor.cpp:52` 等（见 §2.2 订正），并写明可达性 |

> ⚠️ **critic 复审补漏（2026-12-08）**：上表第 4 条的修正**当时漏扫了 ADR 选项表 G 行**——
> G 行仍用 `test_no_llm`/`test_basic`/`test_scheduler` 当反例（经 `DSLEngine` ⇒ 恒有
> `ApprovalHandler` ⇒ 不受影响）。已改指 `test_executor.cpp:52` / `test_stream_runtime.cpp` /
> `test_engine_bus_integration.cpp`（三者实测工具元数据为 `ToolCategory::ReadOnly` + `domain="test"`）。
> ⚠️ critic 提到「`test_basic` 被注释、不参与构建」——**该细节不成立**（`tests/CMakeLists.txt:296`
> 是 `file(GLOB test_*.cpp)`，被注释的是下面那段显式列表；实测 `build-test/tests/CTestTestfile.cmake`
> 含 `test_basic`）⇒ `test_basic` 确实在跑，但它经 `DSLEngine`，**结论（不受影响）仍成立**。

---

## 三、实施边界（给后续 change 的硬约束）

1. **判据只来自注册表**：`node_executor` / 命令侧 MUST 用 `tool_registry_.list_metadata()`
   取元数据，MUST NOT 在调用点现造 `ToolMetadata`（现造就是 B1/B2 的缺陷本体）。
2. **元数据查不到 ⇒ 拒绝**（D1.2 原文明文）。注意「查不到」= 工具未注册；这与
   「有元数据无策略」（D6）是**两格**，不要合并成一个分支。
3. **不得**把 D6 当放宽外部工具的依据：`mcp:` 前缀判据与 `force_approval_always` 底线
   在无策略路径上仍是拒绝。
4. **不得**顺手改 `AgentModePolicy` / `CoordinatorBackend` / `--yolo` 定义 —— 本裁定不改
   任何既有审批语义。
5. **守卫要双向**：放行格（内部 ReadOnly）+ 三个拒绝格（`mcp:` / 底线 / 需审批）
   各至少 1 条；负向对照须实测变红（否则守卫可能恒绿）。

---

## 四、未覆盖（诚实边界）

| 项 | 说明 |
|---|---|
| B6 的 6 项取代义务 | 属 4.3 change 的 design / spec 文档面，本轮未逐项核对（4.3 已归档，需另查 archive 内文本） |
| `requires_approval_in_plan` / `_in_yolo` 无消费者 | ADR §附.2 已登记，本裁定不处理 |
| `execution_policy.h:107` 的 `read_only` 注释与 D1 冲突 | ADR §附.2 已登记「须显式取代」，未落 |
| `tool_coordinator` 的 head-of-line blocking | ADR §D4 已登记，本裁定不处理 |
| **stream 分支缺 `kHidden` 闸口** | `node_executor.cpp:267-276` 只查 `has_tool`，常规分支 `:300-309` 才查 `kHidden` ⇒ hidden 工具在 `metadata.stream=true` 路径上可被执行。**既有缺陷**，与 D6 无关；登记待独立修复（B7 实施时**不得**用 D6 放行格顶替） |
| **`ToolMetadata::category` 无默认初始化** | `execution_policy.h:87` 的 `ToolCategory category;` 无 `= ...`（其余字段都有）⇒ `ToolMetadata meta;` 留未定义值（`fork_command.cpp:31` 即此写法）。**MUST**（不是建议）：① 给 `ToolCategory` 加 fail-safe 默认（取非 `ReadOnly`，落 D6 row 5）；② 注册面 MUST 拒绝或补齐未初始化的 `category`。否则 D6 row 4 是「读未定义内存做安全判定」 |
| **自签注册面** | `IExtensionRegistry::register_extension_tool`（`extension_registry.cpp:220-233`）把调用方 `ToolMetadata` 原样转给注册表 ⇒ D6 在该面等价于「自签 ReadOnly 即免批」。前提不成立 ⇒ 退回 D1.2 字面拒绝 |
| **`approval_handler.h` 注释顺序与实现相反** | `src/common/policy/approval_handler.h:48-49` 注释写 `can_skip(2)` → `should_execute(3)`，但实现是 `should_execute` 先（`approval_handler.cpp:41`）。D6 的「同宽」论证正建立在顺序上 ⇒ 实施 B7 时顺手订正，避免后人照注释改代码 |
