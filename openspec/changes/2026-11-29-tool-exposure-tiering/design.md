# Design — 工具暴露度分层（1.4a）

> 决策依据：`.rddf/improvements/coding-agent-tool-discovery-tiering.md`（原提案，Why 层事实已在本 change 修正）
> + Metis `ses_dd92ec1bdffeKavEVIcOs66HTI` / Oracle `ses_dd92de0aaffeZrXjL06W5X4bKI` 实施前双审。

## D1 — `exposure` 放 `ToolMetadata` 末尾（不是宏参数、不是侧表）

**决策**：`src/common/policy/execution_policy.h` 的 `ToolMetadata` **末尾**追加

```cpp
enum class ToolExposure { kDirect, kDeferred, kHidden };
// ... struct 末尾：
ToolExposure exposure = ToolExposure::kDirect;
```

**理由**：

- 全仓 114 处 `ToolMetadata{...}` 聚合初始化（含 6 处位置化：`src/core/engine.cpp:131`、
  `examples/agent_basic/main.cpp:19`、`examples/agent_simple/simple.cpp:79`、
  `examples/slice_01_tool_call/main.cpp:58`、`tool_macros.h:95-102` / `:139-152`）
  在「末尾 + 默认成员初始化器」下**零改动**；插在中间会同时破坏位置化初始化与 C++20
  指定初始化器的声明序约束。
- **否决**「给 `DECLARE_TOOL` 加可选参数」：其 `...` 已是 handler body（`tool_macros.h:89`），
  尾位被占；且 12 个插件实际走 `register_tool_function(name, ToolMetadata{...}, fn)`（`pdk/` 59 处），
  改宏 = 改动面写一处、真实收益为零。
- **否决**「独立侧表 / `IToolRegistry` 第 13 个纯虚」：要同步 25 个实现（2 生产 + 23 测试 stub），
  制造两个元数据源并与 `list_metadata()` 漂移，成本高一个量级。
- **否决**「只靠配置文件表达 exposure」：丢掉「工具作者声明意图」这一半（系统工具应当结构性 hidden），
  且 55 工具场景下配置缺失即静默全量。

**代价**：`ToolMetadata` 尺寸变化 ⇒ 12 个插件 `.so` 随构建重编（仓内构建链已覆盖）；ADR-0021 §7
的双仓同步仍待 `git push`（既有待办，不在本批）。

## D2 — 声明集唯一入口：`build_tool_declarations`

`include/agenticdsl/tools/tool_declarations.h`（header-only，与 `tool_specs.h` / `tool_activity_set.h` 同层）：

```cpp
struct ToolIndexEntry { std::string name; std::string description; };  // 无 schema（ADR-0091 §2.5）

struct ToolDeclarationResult {
  std::vector<ToolSpec> declared;          // 只含 kDirect
  std::vector<ToolIndexEntry> deferred;    // 只含 kDeferred（不含 schema）
  std::vector<std::string> hidden;         // 只含 kHidden（仅审计/计数，不外泄）
  std::vector<std::string> missing;        // 白名单点名但未注册
  std::vector<std::string> degraded;       // 下发但无 input_schema（沿用 tool_specs 语义）
};

ToolDeclarationResult build_tool_declarations(const IToolRegistry& registry,
                                              const std::vector<std::string>& wanted,
                                              bool strict = true);
```

**语义澄清（必须写死，否则 1.4b 会踩）**：

- `wanted` 空 = 「全部注册工具」；**空 ≠ 「全部 direct」** —— 全部按各自 exposure 归档。
- `wanted` 点名一个 `kDeferred` 工具 ⇒ 它**仍只进索引**（不得因被点名而下发 schema）。
- `wanted` 点名一个 `kHidden` 工具 ⇒ 进 `hidden`，**不进** `declared`（且不报 missing）。
- `strict` 与 `resolve_tool_activity_set` 同义：缺失名 `strict=false` 时只回报、不算失败。

**否决**「过滤塞进 `ToolRegistry::list_metadata()`」：破坏「registry 是事实源、声明集是策略层」
（`tool_specs.h:5`），并让审计/Coordinator 看不到 hidden 工具。

## D3 — 两条路径各改一行（默认路径必须生效）

- harness：`pdk/chat_session/src/agent_harness.cpp`（原 `resolve_tool_activity_set`）
- legacy：`pdk/loop_agent/src/pdk_entry.cpp`（原 `resolve_tool_activity_set(..., strict=false)`）

**判据**：`grep -rn "req.tools ="` 的命中集固定为声明集写点（harness）+ 适配器透传点，防止出现第三方绕过着色点。

## D4 — hidden 双闸口 + 不可枚举的错误码

| 路径 | 闸口 | 行为 |
|---|---|---|
| harness | `execute_tool_calls`（`tool_call_executor.h`） | 执行前查 exposure，`kHidden` ⇒ `ok=false` + `ToolNotRegistered`，**仍发** `tool.execution.end` |
| DSL act（legacy） | `node_executor.cpp` 的 tool 名解析处（`has_tool` 检查之后） | 同错误码；不抛未捕获异常，走既有 `handle_tool_errors` |

**错误码选择**：复用 `ErrorCode::ToolNotRegistered`，**不新增** `ToolNotVisible` —— 新枚举会让模型
把「未注册」与「被隐藏」区分开，等于给出枚举 hidden 工具的探测面。审计区分靠事件 payload 的内部字段。

## D5 — 可见性计数复用 `harness.turn.start`（不新增主题）

ADR-0068 §决策 2 允许「已有主题 payload 只增字段不改语义」。故在 `harness.turn.start` 的 args 里追加
`tools_declared` / `tools_deferred` / `tools_hidden` 三个计数 ⇒ **不需要修订 ADR-0068 附录 A**，
也不引入 architect 依赖。若将来确需独立主题，只能是 `<domain>.<entity>.<verb>` 三段式且域为 `tool`。

## D6 — `model_only` 移出本批（Out of Scope）

审批门控没有不含冲突的落点：`ToolCoordinator` 自己发 `tool.execution.*`
（`tool_coordinator.cpp:574,709`），接进 harness 会与 `execute_tool_calls`（`tool_call_executor.h:81,127`）
**双发**，违反 ADR-0091 §二.2.4；该接线已被 ADR-0091 §七.2 登记为独立 change。

> 顺带记录一处**既有登记过期**（**已于 2026-11-29 由 architect 订正**，留痕 `.rddf/reviews/adr-0091.md` §六）：
> ADR-0091 §二.2 原写「`ToolCoordinator` 生产零实例化」，但 `examples/pdk_chat_demo/main.cpp:523`
> 确实实例化并注入了它；`src/core/engine.cpp` 只是**默认不创建**。
> ⚠️ 订正带来的**新事实**：demo 注入 coordinator ⇒ §二.2.4 单点发射纪律的「二选一」在 demo 宿主上
> 可同时触发（coordinator 与 harness 执行回路都发 `tool.execution.*`）⇒ `model_only` 的审批门控
> 落点必须避开「把 Coordinator 接进 harness」（D6）。

## D7 — 本批不修改任何既有工具的 exposure

`kDeferred` 在 1.4b（按需激活）落地前是「藏起来且无法激活」。因此本批**只新增能力**，
不把任何现有工具/插件标成 `kDeferred`/`kHidden`；`kHidden` 的使用留给后续批次与系统工具体检。

## 测试策略（TDD）

新增 `tests/test_tool_exposure_tiering.cpp`（8 例）：

1. 55 工具（35 deferred / 2 hidden / 18 direct）⇒ `declared.size() == 18` 且 ≤ 20；索引无 schema。
2. hidden 不在 declared / deferred。
3. hidden 按名调用 ⇒ `ok=false` + `ToolNotRegistered` + `tool.execution.end` 发出。
4. 白名单点名 deferred ⇒ 仍只进索引。
5. 白名单点名 hidden ⇒ 进 hidden，不报 missing。
6. 默认零回归：全 direct ⇒ declared 名字序列 == 改动前基线（用同一 registry 的 `list_metadata()` 名字序）。
7. legacy `strict=false`：白名单含未注册名 ⇒ `missing` 非空但 `ok()` 为真（语义不变）。
8. harness 集成：`harness.turn.start` payload 三计数与声明集一致。

## 回滚

- 纯增量：`exposure` 默认 `kDirect` ⇒ `build_tool_declarations` 等价于旧行为。
- 回滚 = 两处调用点换回 `resolve_tool_activity_set` + 保留（无害的）枚举/字段。
