# ADR-0069: ToolCoordinator Hook 注入点 (Tool Call Interception Hooks)

## 状态

🟡 Partial (2026-08-04 — middleware 改造 + budget_agent pre-hook + 5 类测试已 ship; §决策 7 Approved 条件 1-4 满足, 条件 5 ctest 零回归中 `test_cost_tracking_decorator` 为 pre-existing 失败 (commit `514c441` Phase 5 引入), 其余 95/96 PASS)

> **2026-12-02 改判（事实订正，非决策反转）**：上方「条件 1-4 满足」中的**条件 2 判定不成立** ——
> hook 机制在**生产链路上从未接通过**（loader 不加载该符号、宿主不注入 registry）。
> 逐条取证见「修订记录 2026-12-02」；扩展面接通与归属已由**决策 8** 裁定（D3）。
> 状态仍为 🟡 Partial，但**未达成的理由换成两条**：① 条件 2 的接通（新增条件 6）；② 原条件 5 的 `test_cost_tracking_decorator`。
>
> **2026-12-02 条件 6 达成（D3-B 接通）**：六件套已实施并通过三条腿判据
> （证据见下方「Ship Evidence (2026-12-02)」）⇒ **剩余未达成项只余条件 5**。

## 领域

L1 OS Services / 工具调用链扩展点机制

## 关联

- [ADR-0031 — 执行策略](./adr-0031-execution-policy.md) — 审批语义 (ApprovalHandler) 与 Layer 权限的唯一事实源, 本 ADR 不重复管辖; §8 defer 项协调见 §决策 6
- [ADR-0004 — ToolRegistry 安全模型](./adr-0004-toolregistry-security.md) — Layer×Category 矩阵 (本 ADR 称其为「硬门」；ADR-0004 原文用词是 LayerProfile 定义，见其 :830 §8 LayerProfile 与 :844 `check_layer_permission`，无「硬门」二字 —— 语义由本 ADR 引入)
- [ADR-0068 — 事件发射契约](./adr-0068-event-emission-contract.md) — `tool.execution.start/end` 发射点定义, 与本 ADR 注入点同源
- [ADR-0021 — PDK 设计](./adr-0021-pdk-design.md) — PDK 扩展性原则 (P1-P6), hook 注册是 PDK 表达力的核心载体
- [`docs/architecture/layer-based-missing-capabilities-analysis.md`](../architecture/layer-based-missing-capabilities-analysis.md) §三 X2 / §五 L1-2 — 决策源头
- [`docs/research/pi-agent-vs-pdk-chat-demo-analyze.md`](../research/pi-agent-vs-pdk-chat-demo-analyze.md) — pi-agent hook 模型对照

## 背景

### 问题

当前工具调用链**无任何拦截/修改注入点**。`ToolCoordinator::execute()` 是 6 步线性流（`src/common/tools/tool_coordinator.h` 头注释）：

```
NestingGuard (RAII) → layer check → ApprovalHandler → audit.invoked → call_tool → audit.completed → return
```

其中 ApprovalHandler 只能**批准/拒绝**二元判断，无法修改参数或结果。对照 pi-agent 的拦截能力（X2 复核表）：

| 能力 | pi-agent | HydraForge 现状 |
|------|---------|----------------|
| 工具调用拦截 + 参数修改 + block | ✅ `beforeToolCall` | ⚠️ ApprovalHandler 仅可拒绝, **不可修改** |
| 工具结果修改 | ✅ `afterToolCall` | ❌ 无 |

**X2 原始缺口表混装了三种不同归属的钩子**，本 ADR 立项时（D3 决议）已完成归属拆分：

| X2 钩子 | 真实归属 | 管辖 |
|---------|---------|------|
| 工具调用 pre/post 拦截 | **ToolCoordinator** | ✅ 本 ADR |
| `transformContext` (LLM 消息注入/裁剪) | LLM 调用链 | ❌ L1-4 后续决策 (decorator 链) |
| `session_before_*` 会话生命周期 | Session 层 | ❌ L1-3 / ADR-0068 session 主题 (通知面) |
| `input` 输入拦截 | L4 应用层 | ❌ ChatSession 自己的事 |

**窗口期判断**: ToolCoordinator 是 Sprint 14 (2026-07-31) 才 ship 的年轻组件, 调用方少 (NodeExecutor 优先级链注入)。此时设计扩展点成本最低; 调用方扩散后再加将是破坏性重构。

### 目标

1. PDK plugin 可注册 pre-hook (拦截/修改参数/拒绝) 与 post-hook (修改结果) —— X2 核心价值。
2. 安全模型零弱化: layer check 与 ApprovalHandler 保持一等公民硬门地位, hook 围绕而非取代。
3. 失败语义显式化: 每个 hook 注册时声明 fail-open / fail-closed。
4. 与 ADR-0068 事件契约同源: hook 注入点即 `tool.execution.*` 发射点。

## 决策

### 1. 管辖边界

| 关注点 | 管辖 ADR |
|--------|---------|
| **工具调用 pre/post 钩子机制** | ✅ 本 ADR |
| 审批语义 (何时需要人审、三种 transport) | ADR-0031 |
| Layer×Category 权限矩阵 | ADR-0004 |
| 钩子触发的事件通知 (topic/payload) | ADR-0068 |
| LLM 上下文变换钩子 | L1-4 后续决策 (decorator 链, 候选 TracingDecorator 同位) |
| 会话生命周期钩子 | L1-3 (通知面归 ADR-0068 session 主题) |

### 2. 钩子模型: pre/post 双列表, 不选洋葱链

否决 koa 式洋葱链 (next 嵌套): 与 NestingGuard 的 RAII 语义叠加后心智成本高, 且 pre/post 列表已覆盖 pi-agent 全部 block/modify 用例。执行流程:

```
pre_hooks[] (按 priority 升序; 可改 args / 可 deny)
  → layer check        (ADR-0004 硬门, 不可绕过, 不可被 hook 禁用)
  → ApprovalHandler    (ADR-0031 内置, 不改为 hook)
  → audit.invoked      (ADR-0068)
  → registry.call_tool()
  → post_hooks[] (按 priority 升序; 可改 result)
  → audit.completed    (记录 post-hook 修改后的最终结果 — 审计必须反映真实生效结果)
  → return
```

### 3. Hook 接口与注册 API (L3 契约)

```cpp
// include/agenticdsl/contract/itool_hook_registry.h (新建)
enum class HookErrorPolicy { FailClosed, FailOpen };  // 注册时声明

struct PreHookResult {
    enum Action { Continue, Deny, ModifyArgs } action = Continue;
    std::unordered_map<std::string, std::string> modified_args;  // ModifyArgs 时生效
    std::string deny_reason;                                     // Deny 时生效
};
struct PostHookResult {
    bool modify_result = false;
    ToolResult modified_result;
};

using PreHook  = std::function<PreHookResult(const ToolMetadata&, const ToolCallContext&,
                                             const std::unordered_map<std::string, std::string>& args)>;
using PostHook = std::function<PostHookResult(const ToolMetadata&, const ToolCallContext&,
                                              const ToolResult&)>;

class IToolHookRegistry {
public:
    virtual ~IToolHookRegistry() = default;
    virtual void register_pre_hook(const std::string& tool_glob, PreHook hook,
                                   int priority, HookErrorPolicy policy) = 0;
    virtual void register_post_hook(const std::string& tool_glob, PostHook hook,
                                    int priority, HookErrorPolicy policy) = 0;
};
```

- `tool_glob` 支持通配 (`shell/*`, `*`)，与 ADR-0043 命名约定一致。
- `priority` 数值小者先执行；同 priority 按注册顺序。
- ToolCoordinator 持有 `IToolHookRegistry*` (可空, 空=无 hook, 零行为变化, 向后兼容)。

### 4. 失败语义

- **同步钩子 only**；异步 hook defer (与 ADR-0030 V2 异步运行时协同, 不在本期)。
  > **2026-12-03 指针补充（不反转本条决策）**：「同步」= **不引入异步回调**，**不等于单线程** ——
  > ADR-0091 V5 落地后 pre/post hook 在**并行批次的 worker 线程**里执行 ⇒ hook 的**并发契约**
  > （可重入 / 查找只读 / 卸载前置条件 / 共享状态自负责 / 顺序非契约）由
  > **ADR-0091 §二.7.2 H1–H7** 承载，**本 ADR 不另定一套**。
- hook 抛异常时按注册声明处理: `FailClosed` (安全类: 预算/合规) → 视为 Deny 并记 `tool.audit.denied`; `FailOpen` (观测类) → 跳过该 hook 继续, 记 warning 到 audit meta。
- post-hook 抛异常同理 (FailClosed → 返回错误 ToolResult; FailOpen → 返回原始结果)。

### 5. 与 ADR-0068 的协同

- `tool.execution.start` 发射点 = pre_hooks 之后、layer check 之前(含最终生效 args); `tool.execution.end` = post_hooks 之后 (含最终生效 result)。
  > **订正（2026-12-12，change `2026-12-12-adr0072-post-hook-stream-impl`）**：**入口取消路径例外** ——
  > 取消发生在 pre-hooks **之前**，此时 `start` 仍须发射（ADR-0091 §二.2.4「每个调用都有终态事件」），
  > 其 `args` 为**原始值**（未生效）；`end` 携带 `error_code = "Cancelled"`。
  > 理由：取消意味着**不进入处理**，为满足次序而在取消时跑一遍 pre-hook 既无意义也可能有副作用。
- hook 的 Deny 必须 emit `tool.audit.denied` (reason = hook 名 + deny_reason), 审计链完整。

### 6. 与 ADR-0031 §8 defer 项的协调

本 ADR **不解决** ADR-0031 §8 defer 的语义问题 (`meta.min_layer` 强制语义、成本预算闭环、超时、审批历史持久化——留 C6)。但声明: C6 未来实施如需注入点 (如 `get_layer(meta)` router 钩子), **必须使用本 ADR 的 hook 机制, 不得新增旁路拦截层**——防止长出第二套拦截机制。

### 7. 转 Approved 条件

1. `IToolHookRegistry` 契约 + ToolCoordinator middleware 改造落地;
2. 至少 1 个真实 PDK plugin 使用 pre-hook (建议 budget_agent 超限降级);
3. `tool.execution.*` 发射与 ADR-0068 Registry 对齐;
4. 审计测试: Deny 路径 / ModifyArgs 路径 / FailClosed / FailOpen / post-hook 修改后 audit.completed 内容, 5 类测试通过;
5. ctest 零回归 + `adr_lint` 0 错误。
6. **（2026-12-02 新增，替代原条件 2 的达成判定）hook 通路在生产链路真的执行一次**。三条腿**全部**可机判、且已按「防假绿」收紧：
   - **loader 腿**：`grep -c 'dlsym(handle, "pdk_register_hooks")' src/modules/plugin/plugin_loader.cpp` ≥ **1**（当前 **0**）。⚠️ 钉**调用点形态**——只 grep 符号名会被 `// TODO: pdk_register_hooks` 注释骗绿。
   - **宿主腿**：`grep -c 'set_hook_registry' examples/pdk_chat_demo/main.cpp` ≥ **1**（当前 **0**）。⚠️ 判据落在**宿主装配点**，不是「`src/ pdk/ examples/` 有非声明命中」—— 后者会被 `CoordinatorBackend` 的透传转发体满足，宿主从未注入也绿。
   - **E2E 腿**：**新增**断言（当前**不存在，别去找**）：经 **PluginLoader 真实加载** `budget_agent` + 宿主注入 registry → 超限调用被 pre-hook **Deny** → 发 `tool.audit.denied`。⚠️ `tests/test_budget_agent_hooks.cpp:50-56` 是自备 registry/coordinator + 直接 dlopen 的私有接线，**未经 PluginLoader、未经宿主注入 ⇒ 不计入本条件**。

**估时**: 1 Sprint (middleware 改造 + 注册 API + 测试), 与 Wave 1 分析文档一致。

---

### 8. 扩展面的加载与归属（2026-12-02 新增，决策 D3）

**背景**：本 ADR 的 hook 机制在 2026-08-04 交付了契约与实现，但**生产链路上从未接通过**
（详见下方「修订记录 2026-12-02」的取证）。复盘发现根因不是实现质量，而是**本 ADR 只定义了
「hook 怎么注册」，没有定义「谁加载 hook 注册符号、谁拥有 registry」**——一个没有归属方的扩展点
必然退化为死代码。故本节把该归属固化下来。

#### 8.1 决策：registry 由**宿主注入**，不由 PluginLoader 自动构造

| 项 | 规定 |
|----|------|
| `IToolHookRegistry` 实例的**所有者** | **宿主**（demo 的 `main.cpp` / 嵌入方），不是 `PluginLoader`、不是 `ToolCoordinator` |
| **一般注入形态**（对全部扩展面生效） | **宿主拥有 registry，loader 加载时把引用转发给插件的注册函数** —— 即 `pdk_register_tools` 今天的形态（`plugin_loader.cpp:396-406` + `main.cpp:387`）。各面的 setter 只是该形态的一个实例，实施者**不应为每个面去找不存在的 setter** |
| hook 面的实例化配方 | 宿主构造 registry → 注入**每一个** `ToolCoordinator` 实例（见下行）→ 该 coordinator 在 `execute` 内应用 pre/post hooks |
| ⚠️ **多实例规则** | 宿主内**所有** `ToolCoordinator` 实例必须注入**同一个**宿主 registry。<br>demo 现状是两个实例，且**一个从外部不可达**：① `CoordinatorBackend` 内部自构的 `coordinator_`（`coordinator_backend.h:47`，chat 主路径，**无 hook 注入口**）；② `main.cpp:705` 构造、`:714` 交 engine 的那个（command 路径 + DSL `node_executor.cpp:544-548`）。<br>⇒ **实施前置**：`CoordinatorBackend` 须新增 hook registry 透传（或改为接受宿主构造的 coordinator）。<br>**禁令**：只注入 ② 会让 hook 全落在 command/DSL 路径、**chat 主路径零 hook**，与治理意图倒置；不注入任一实例须在装配处注释写明理由。（论证见 `.rddf/reviews/adr-0069-d3.md` R1） |
| PluginLoader 的职责 | 只负责 **dlsym 并调用** 插件导出的注册符号；**不**拥有 registry、**不**决定治理路径的开关 |
| 未注入时的行为 | 保持现状（`hook_registry_ == nullptr` ⇒ 零 hook、零行为变化，见 §Ship Evidence 的 null-registry 兼容用例） |
| **可观测性** | 宿主装配后**自检**：已加载插件中有导出 `pdk_register_hooks` 而 registry 未注入 ⇒ 启动期 **WARN**（不 fail）。理由：不注入时插件声明的治理意图**静默作废**（与 ADR-0091 §二.6 反对的静默退化同构） |

**理由**：hook 是**治理**扩展点（可 Deny、可 ModifyArgs、可改结果）。若由 loader 自动注入，
则「某个插件悄悄装了一个 fail-open hook」这件事没有所有者、不可审计——同一插件今天能改参数、
明天就能放行本应拒绝的调用。**谁拥有治理路径，谁负责它的开关**：这与 ADR-0091 §二.2.4
「单点发射纪律（事件生产者二选一）」是同一条纪律的两个面。

**被否的替代方案**：
- ❌ **loader 自动构造并注入 registry**：看似省事，实则把治理开关的所有权从宿主转移到插件，
  且与 ADR-0004「Layer×Category 是硬门，不可被 hook 绕过」的意图相悖（绕不过门，但能悄悄改参）。
- ❌ **每个插件各持一个私有 registry**：hook 之间无法排序（§3 的 priority 是**全局**语义），
  FailClosed/FailOpen 的聚合语义也无从定义。

#### 8.2 决策：扩展面分阶段接通（D3-A 终态 / D3-B 首片）

D3（扩展模型）原表述为「保持 .so + 事件扩展，不引入 TS」。经 2026-12-02 取证，该取舍
**在代码里早已成立**，真正未定的是「五类扩展面各自怎么接通」。裁定为**两阶段**：

| 阶段 | 范围 | ABI 符号 | 归属 |
|------|------|----------|------|
| **D3-B（首片）** | **只接 hook**：loader 增查 `pdk_register_hooks` + 宿主注入 registry | `pdk_register_hooks(IToolHookRegistry&)` | 本 ADR 管辖（§8.1） |
| **D3-A（终态）** | 五类扩展面各有 ABI + 注入契约：tool / provider / hook / **agent** / **command** | 现有 `pdk_register_tools` + `pdk_create_llm_provider` + `pdk_register_hooks` + `pdk_register_agent`（**签名已由 ADR-0053 §决策 3 规定**，缺的是 loader 加载与实现符合性，见 §8.3）+ `pdk_register_commands`（无规范，D3-A 定） | agent/command 面归 §3/§决策 与后续 change；**本 ADR 只锁定「同一条归属规则」** |

**归属规则（对 D3-A 全部扩展面生效）**：任何扩展面的 registry，**一律由宿主注入、由 loader 只负责加载**。
后续新增扩展面无需重开 D3，只需按本规则补 ABI 符号与注入点。

**边界**：本节**不**规定 command / agent 面的具体接口形状（那是 3.2 后半的实施设计），
只规定它们**必须遵守 §8.1 的归属规则**——防止接通 agent 面时长出第二套"loader 自建"的路径。

#### 8.3 ABI 契约面（2026-12-02 新增，随 §8.2 生效）

| 规则 | 内容 | 为什么 |
|------|------|--------|
| **canonical 声明必须在 contract 头** | `pdk_register_hooks` 的规范声明落在 contract 头（建议随 `include/agenticdsl/contract/itool_hook_registry.h`），插件 **include** 它而**不自行声明** | 当前 `include/` 全树对该符号**零命中**，每个插件自己 `extern "C"` 声明（`pdk/budget_agent/src/hooks.cpp:29`）⇒ 无单一真源 |
| **ABI 参数一律用 contract 层抽象接口**（**只约束 D3-A 新增面**） | 本规则的适用范围：**新增**的扩展面符号（如 `pdk_register_commands(ICommandRegistry&)`，`ICommandRegistry` 已在 contract 层 `contract/icommand_registry.h:17`）。<br>⚠️ **agent 面不在本 ADR 管辖**：`pdk_register_agent` 的签名由 **ADR-0053 §决策 3** 规定（`extern "C" void pdk_register_agent(hydraforge::AgentDescriptor& desc)`，亦见 `docs/specs/architecture.md:307`/`:426`）⇒ **本 ADR 不另写一份签名、不取代它**（`IAgentRegistry::register_agent(string_id, AgentFactory)` 是**工厂注册**语义，与「传 descriptor」不是同一件事）。D3-A 落地 agent 面时若需改参数形态，**必须走 ADR-0053 修订流程**，不得在此另定。<br>**既有豁免**：provider 面 `pdk_create_llm_provider` 返回 `std::shared_ptr<ILLMProvider>`（`plugin_loader.cpp:409-411`）已跨 `.so` 且已 ship ⇒ 登记为**豁免存量**，不在本规则的回改范围。 | 跨 `.so` 传**具象 std 布局的 struct** = ABI 脆弱；抽象接口不撞 ADR-0021 §3.5。把规则限定在「新增面」是为了不让它反过来指控既有 provider 面（否则实施者要么范围蔓延去改 provider ABI，要么搁置） |
| **已存在的签名漂移必须收敛**（D3-A 项） | `pdk/temporal_agent/src/pdk_entry.h:27` 实际导出 `AgentDescriptor* pdk_register_agent()`，而 **ADR-0053:114 规定** `void pdk_register_agent(hydraforge::AgentDescriptor&)` —— **返回值/参数/类型命名空间三重不一致**；loader 侧 `reinterpret_cast` 照样转 ⇒ UB 静默。且 `AgentDescriptor` 今天**只存在于该插件本地**（`include/` `src/` 零命中） | 说明「ADR 记 `tracking: shipped` 而 ABI 实际未按规范落地」是**已经发生过的**漂移，不是假想风险。D3-B 不能重演。**收敛方向（D3-A 时二选一，本 ADR 不代拍）**：① 把 `hydraforge::AgentDescriptor` 落进 contract 头并让插件按 ADR-0053 的签名实现；或 ② 修订 ADR-0053 §决策 3 改用 `IAgentRegistry` 形态。 |

---

## 修订记录 2026-12-02（事实订正 + D3 归属决策）

**触发**：Pi 对齐 Phase 3.2（扩展事件面）开工前的取证。决策由作者于 2026-12-02 批准
（D3-A 为终态、先做 D3-B；registry 归属 = 宿主注入）。分阶段目标由 planner 落入
roadmap 五 3.2 与 `.rddf/improvements/coding-agent-extension-surface.md`。

### 一、事实订正（判据层）

| 声称 | 事实（2026-12-02 实测） |
|------|--------------------------|
| 决策 7 条件 2「至少 1 个真实 PDK plugin 使用 pre-hook」已满足 | **不成立**。`pdk/budget_agent/src/hooks.cpp:29` 导出 `pdk_register_hooks`，但 `src/modules/plugin/plugin_loader.cpp:359-417` 的 dlsym 清单**不含该符号**（只 5 个：`pdk_plugin_info` / `pdk_register_tools` / `pdk_create_llm_provider` / `pdk_plugin_init` / `pdk_plugin_fini`） |
| hook 可被插件注册 | 注册 API 可用，但 `ToolCoordinator::set_hook_registry`（`src/common/tools/tool_coordinator.h:99`）在 `src/` `pdk/` `examples/` **零调用方** ⇒ `hook_registry_` 恒为 `nullptr` ⇒ `apply_pre_hooks` / `apply_post_hooks` 永不被调 |
| （顺带发现）agent 面已接通 | **同样未接通**。`pdk/temporal_agent/src/pdk_entry.cpp` 导出 `pdk_register_agent`，loader 不查该符号；`grep pdk_register_agent src/ include/ examples/` = **0 命中**；`src/core/agent_registry.cpp` 有实现但无插件侧填充者 |

⇒ 五类扩展面的**实际**接通状态：tool ✅ / provider ✅ / **hook ❌ 死通路** / **agent ❌ 死通路** / **command ❌ 无 ABI 符号**。

### 二、决策变更

| # | 变更 | 性质 |
|---|------|------|
| 1 | 新增**决策 8.1**：registry 由**宿主注入**，loader 只负责加载；未注入 ⇒ 零行为变化 | **新增决策**（补 §3 未覆盖的归属面，非反转） |
| 2 | 新增**决策 8.2**：D3 分阶段——**D3-B 首片只接 hook**，**D3-A 终态覆盖五面**；归属规则对全部扩展面生效 | **新增决策**（D3 原表述「.so + 事件」被细化，方向不变） |
| 3 | 决策 7 新增**条件 6**（可机判的接通证据），并把条件 2 的达成判定**改记为未达成** | 判据修订（收紧，不放宽） |
| 4 | **§8.3 agent 面不另写签名**，改为指向 ADR-0053 §决策 3（critic 2026-12-02 B1） | **冲突消解**（初稿曾写 `pdk_register_agent(IAgentRegistry&)`，与 ADR-0053 §决策 3 及 `docs/specs/architecture.md:307`/`:426` 的 `AgentDescriptor&` 版本构成第三套签名 ⇒ 已删除） |

**回滚路径**：决策 8 全部落在「未注入 = 现状不变」的边界上 ⇒ 若 D3-B 实施后发现归属方案不当，
撤销只需回到 §8.1 最后一行描述的状态（registry 恒 nullptr，零行为变化），**不涉及数据格式或 ABI 破坏**。

### 三、影响

- **不推翻**本 ADR 自身既有决策：§1-§6 的钩子模型、接口形状、失败语义、与 ADR-0068/0031 的协同全部不变。
- **外部契约**：§8.3 初稿与 **ADR-0053 §决策 3** 构成签名冲突（critic B1），已改为**指向**该决策而非另写 ⇒ 本修订对 ADR-0053 **无任何决策变更**；agent 面参数形态若要改，须在 D3-A 走 ADR-0053 修订流程。
- **收紧**了转 Approved 的条件（原条件 2 的达成声称被撤回 + 新增条件 6）。
- 分阶段目标的排期落点由 planner 写入 roadmap §五 3.2 与 `.rddf/improvements/coding-agent-extension-surface.md`。

---

## Ship Evidence (2026-12-02 — 决策 7 条件 6 达成 / D3-B 接通)

**三条腿（ADR-0069 §决策 7 条件 6，全部可机判）**：

| 腿 | 判据 | 证据（2026-12-02 实测） |
|----|------|--------------------------|
| loader 腿 | `grep -c 'dlsym(handle, "pdk_register_hooks")' src/modules/plugin/plugin_loader.cpp` ≥ 1 **且实参来自宿主** | 命中 **1**；实参是 `*impl_->hook_registry_` —— 由 `PluginLoader::set_hook_registry()` 注入的宿主 registry（`src/modules/plugin/plugin_loader.cpp:420-440`），loader **不自建** registry |
| 宿主腿 | `grep -c 'set_hook_registry(' examples/pdk_chat_demo/main.cpp` ≥ 1（带左括号） | 命中 **3**：`loader.set_hook_registry(...)`（:385）、`tool_backend->set_hook_registry(...)`（:694，chat 主路径）、`coordinator->set_hook_registry(...)`（:725，command/DSL 路径） |
| E2E 腿 | **新增**行为断言：经 PluginLoader 真实加载 `budget_agent` → 超限 Deny → `tool.audit.denied` 且可归因 | `tests/test_hook_wiring_e2e.cpp`（5 例 / 30 assertions PASS） |

**E2E 防假绿细节**：

- `error_code` 区分：Deny = `PermissionDenied`；未注册工具 = `Unknown`（`test_hook_wiring_e2e.cpp` 的
  `unregistered tool is not a hook deny` 用例）。只数「调用计数/事件条数」会把两者混淆。
- **同一 registry 的行为证明**：一个 pre-hook 令 chat 路径（`CoordinatorBackend`）与
  command/DSL 路径（`ToolCoordinator`）在**同一次运行内各 Deny 一次**（2 条 deny 事件）——
  各 new 一个 registry 无法通过该用例。
- payload 归因：`tool.audit.denied` 的 `reason` 含 `pre_hook_<seq>` + `budget exceeded`。
- 未注入 ⇒ 零行为变化：同一 .so 在不注入 registry 的 loader 下加载成功，预算为 0 也不拦截。

**其它同批产出**：

- `include/agenticdsl/contract/itool_hook_registry.h`：新增 `IToolHookRegistry::clear()`（非纯虚默认 no-op）
  + canonical `pdk_register_hooks` 声明（§8.3）。
- `src/common/tools/hook_wiring.{h,cpp}`：装配自检纯函数，覆盖两种治理倒置
  （registry 未注入 / 已注入但某路径无 coordinator）；`main.cpp` 装配后打 WARN。
- `src/modules/pdk/manifest_validator.cpp`：`entry_tool` 非法后继续校验后续字段（顺带缺陷修复）。
- 门禁：core `ctest -LE must_realllm` **297/297 PASS**（含 3 个新 binary）；examples **38/38 PASS**。

**仍未达成**：决策 7 **条件 5**（`test_cost_tracking_decorator` 的 pre-existing 失败，与本次无关）。

## Ship Evidence (2026-08-04)

- `include/agenticdsl/contract/itool_hook_registry.h` — L3 contract shipped (HookErrorPolicy / PreHookResult / PostHookResult / PreHook / PostHook / IToolHookRegistry).
- `src/common/tools/tool_hook_registry.{h,cpp}` — storage, ADR-0043 glob matching, priority ordering, FailClosed/FailOpen handling shipped.
- `src/common/tools/tool_coordinator.{h,cpp}` — pre/post hook injection; `tool.execution.start/end` 复用 ADR-0068 既有 EventBuilder V2 发射点（不重复发射）; Deny/FailClosed 路径 emit `tool.audit.denied`; null registry 保持原行为。
- `pdk/budget_agent/src/hooks.cpp` — real PDK FailClosed budget pre-hook (`pdk_register_hooks`, tool_glob=`*`) shipped.
  > **2026-12-02 事实订正**：本行原被当作「条件 2（至少 1 个真实 PDK plugin 使用 pre-hook）」的证据 —— **该判定不成立**。符号**已导出**，但从未被**加载**：`plugin_loader.cpp:359-417` 只 dlsym `pdk_plugin_info` / `pdk_register_tools` / `pdk_create_llm_provider` / `pdk_plugin_init` / `pdk_plugin_fini` **5 个符号，不含 `pdk_register_hooks`**；且 `ToolCoordinator::set_hook_registry`（`tool_coordinator.h:99`）在 `src/` `pdk/` `examples/` **零调用方**。
  > ⇒ 生产里 hook **从不执行**。`tests/test_budget_agent_hooks.cpp:55` 的 PASS 是测试自己 dlopen 该符号 + 自备 registry，**不构成生产通路证据**。原 §5 类测试全部有效，但它们验的是**中间件的行为**，不是**链路已接通**。
- Tests:
  - `tests/test_tool_coordinator_hooks.cpp` — 8 cases (contract compile / matching / Deny / post-hook redaction / null-registry compat / priority / glob / FailOpen / FailClosed) 34 assertions PASS.
  - `tests/test_budget_agent_hooks.cpp` — plugin integration over-budget deny case (dlopen + pdk_register_hooks) PASS.
- ctest: 95/96 PASS 零回归（+2 新测试; 1 pre-existing fail `test_cost_tracking_decorator` 与 ADR-0069 无关, commit `514c441` Phase 5 引入）。
- Status: 🟡 Partial; §决策 7 Approved 条件 1-4 满足, 条件 5 待 `test_cost_tracking_decorator` 修复后复核。
