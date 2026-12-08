# Design — ADR-0092 组 B 的实施

## D1 — 元数据的唯一来源 = 注册表

三条缺陷的共性不是「忘了填字段」，而是**调用点自己造了一份元数据**。
⇒ 修法是**结构性**的：任何把工具调用送到执行层的路径，都必须从
`IToolRegistry::list_metadata()` 查，而不是现造。

**为什么不加一个「按名取元数据」的新接口**：`list_metadata()` 已存在且是 `IToolRegistry`
的纯虚函数；加接口要动 `contract` 层 ⇒ 触发 PDK 双仓同步。本 change 不为一次查表付这个代价。
（代价：线性查找 O(n)。注册表量级是数十个工具、调用频率是每次 tool_call ⇒ 可接受；
若将来成了热点，再考虑加接口。）

**查不到怎么办**：拒绝执行并给可读原因。这是 D1.2 的字面要求，不设旁路。
注意区分两格：
- 「**查不到**元数据」（工具未注册）⇒ 拒绝（D1.2）；
- 「**查到**元数据但无策略」（D6）⇒ 按 D6 表判定。

## D2 — B7 落地形态：默认 policy + ApprovalHandler，不写第三套判据

ADR-0092 D6 明文：
> 本表 MUST 以实现为**默认 `IExecutionPolicy`（fail-closed）或与之逐格等价**的形式落地，
> MUST NOT 在 `node_executor` 里另写一套审批分支。

⇒ 实现选**默认 policy**：新增 `FailClosedReadOnlyPolicy`（实现 `IExecutionPolicy`），
由 `NodeExecutor` 在**两个注入口都为空**时用它构造一个 `ApprovalHandler`：

```
dispatch_to_tool:
  if (tool_coordinator_)          → coordinator->execute(...)        // 路径 3 有 coordinator
  else if (approval_handler_)     → approval_handler_->process_request(...)  // 路径 3 有 handler
  else                            → 默认 FailClosedReadOnlyPolicy + ApprovalHandler     // D6
```

**该 policy 的五方法**（逐格等价于 D6 表）：

| 方法 | 返回值 | 对应 D6 |
|---|---|---|
| `should_execute` | `true` | 无 mode 输入 ⇒ 不承载 plan 档否决（D6 已写明代价） |
| `can_skip` | `is_internal_readonly(meta)` | row 4 的放行格 |
| `requires_approval` | `!is_internal_readonly(meta)` | row 1/2/3/5 ⇒ 需审批 |
| `request_approval` | callback 非空时**仍拒绝**（fail-closed） | 无审批人 ⇒ row 1/2/3/5 全拒 |
| `get_layer` | 常量 `Workflow` | 与 agent/plan/yolo 同形；**不**读 `meta.min_layer`（该字段无默认初始化） |

`is_internal_readonly(meta)` 的定义**逐字对应 D6 row 4**：
`category == ReadOnly && !force_approval_always && domain 非 mcp: 前缀 && exposure != kModelOnly`。
（`kHidden` 不在其中 ⇒ 落「需审批」⇒ row 5 拒绝，与 D6 一致。）

**为什么用 ApprovalHandler 而不是在 `dispatch_to_tool` 里写 if/else**：
`ApprovalHandler::process_request` 的判定顺序（`should_execute` → `can_skip` →
`requires_approval` → callback）就是 ADR-0031 的单一入口；复用它 ⇒ 不产生第三处判据
（D6 的硬约束）。

## D3 — `ToolCategory` 的 fail-safe 默认

D6 的 MUST：`ToolMetadata::category` 无默认初始化（`execution_policy.h:87`）⇒
`ToolMetadata meta;` 留未定义值，而 D6 row 4 直接比较 `category == ReadOnly`
⇒ 那是读未定义内存做安全判定。

**默认值选取**：`ToolCategory::Execute`（而非 `ReadOnly`）——
理由：默认必须 fail-safe，即「默认不放行」。取 `ReadOnly` 会让所有未填 `category`
的工具默认落进放行格。

⚠️ **兼容性核对**：加默认值会改变所有 `ToolMetadata{...}` 聚合初始化的语义吗？
不会 —— 聚合初始化里显式给了 `category` 的，默认值被覆盖；只有**未给**的才生效，
而那些本来就是未定义行为。

## D4 — 命令侧的元数据从哪取

`fork/branch/clone` 的 handler 拿到的是 `ToolCallContext`，**没有 registry**。
但宿主有：`main.cpp` 在注册工具后能拿到 `engine->get_tool_registry()`。

**做法**：`command_globals` 加一个 `g_command_tool_registry` 句柄（`main.cpp` 在
`register_session_*_tool` **之后**注入），命令 handler 通过
`lookup_tool_metadata(name)` 真读 `list_metadata()`：

- 找到 ⇒ 用注册表里那份（满足 D1.2「来自注册表」）；
- **找不到 ⇒ 拒绝执行**并返回点名该工具的 error（满足 D1.2「查不到即拒」）。

**为什么不像最初那样「把注册时那份存起来」**（review 后改）：
那样虽然字段相同，但**结构上仍是「调用点持有一份副本」** —— 既不是「来自注册表」，
也无从实现「查不到即拒」（副本永远存在）。critic BLOCKER-1 指出的正是这一点。
用 `lookup_tool_metadata()` 后，spec Requirement 1 的三个子句都成立。

⚠️ **为什么不加 `IToolRegistry::get_metadata(name)` 新接口**：动 `contract` 层会触发
PDK 双仓同步。命令侧改用 `list_metadata()` 线性查找（工具数十个，命令是人工触发，
频率极低）⇒ 不值得为它改契约。

## D5 — 实施顺序（每步都能独立验证）

1. `ToolCategory` 默认值（1 行）+ 全量构建（确认零编译错误）。
2. `FailClosedReadOnlyPolicy`（新文件）+ 单元测试（5 行判定逐格）。
3. `NodeExecutor::dispatch_to_tool` 改：查注册表 + 接默认 policy。
4. 命令侧三个改：`lookup_tool_metadata()` 真查注册表；查不到即拒（见 D4）。
5. 负向对照 2 条 + 全量门禁。

## 非目标

见 proposal「非目标」。特别：**不修** stream 分支的 `kHidden` 闸口 —— 它是
`node_executor.cpp:267-276` 的既有缺陷，与 D6 无关，混进来会让本 change 的回归面失控。
