# coding-agent-tool-discovery-tiering

**优先级**: 🟠 P1（Phase 1.4；依赖 1.2 工具协议） | **来源**: 覆盖审计（`.rddf/audits/2026-11-27-pi-alignment-coverage.md` §2.1 #33/#40，§二 #32 缺口）
**阶段**: pi-alignment P1（1.4） | **分类**: agent-runtime | **类型**: feature
**主题**: 工具太多时既要「模型看得见」又要「token 不爆」——暴露度分层 + 按需发现
**Baseline items**: #32（活动集可变部分）、#33（暴露度分层）、#40（工具搜索）

## Status: ✅ SHIPPED（2026-12-05 验真订正：原 `🔴 OPEN` 是状态漂移，非未实施）

## Why

**层 1：现状**

1. `ToolRegistry` 全量注册（`src/common/tools/registry.h`），`loop/run` 的 `tools` 参数被忽略（`pdk/loop_agent/src/pdk_entry.cpp` 零命中）——**声明集 = 注册集 = 全量**。
2. 项目内已有 **12 个 PDK 插件**、`lib/` 数十个 DSL 子图、以及 MCP（Phase 4）会再引入 N 个 server 工具。全量下发的后果是可量化的：
   - 每个工具的 `description` + `input_schema` 约 100–400 tokens；60 个工具 ≈ 6–24k tokens **每轮**；
   - 模型在 50+ 工具里选错的概率上升（Pi 的做法是分层 + 按需发现）。
3. 现状没有任何「工具可见性」概念：没有 `hidden`、没有 `deferred`、没有搜索入口。

**层 2：为什么单独成一个提案（不塞进 1.2 tool-protocol）**

1.1/1.2 解决的是「协议正确性」（declare → call → result），本提案解决的是「工具集治理」（哪些可见、何时可见、如何发现）。两者验收口径不同：
- 1.2 的验收是「两个 tool_calls 都执行、顺序稳定、错误回给模型」；
- 本提案的验收是「55+ 工具下首轮声明 ≤ 20、模型能按需激活 deferred 工具」。

审计 S1 也明确把它作为**独立提案**（1.2 之后），不并入 tool-protocol。

**层 3：Pi 的做法（作为设计参照，不照抄）**

Pi 分五档：`direct`（直接进模型）、`model-only`（只在模型可见、执行前需门控）、`codemode`（只在脚本层可用）、`deferred`（不进首轮声明，可按名激活）、`hidden`（完全不可见，仅内部）。本提案取 4 档（`codemode` 由 DSL 图等价覆盖，见路线图 §十一 #41 说明）。

## What Changes

1. **暴露度元数据**：`ToolMetadata` 增加 `exposure: direct | model_only | deferred | hidden`（默认 `direct`，保持向后兼容）。`DECLARE_TOOL` 宏增加可选参数。
2. **声明集构建**：`build_tool_declarations(active_set, exposure_policy)`：
   - `direct` → 进首轮 `tools`；
   - `deferred` → 只进「可用工具索引」（名字 + 一行描述），不进 `input_schema`；
   - `model_only` → 进 `tools` 但执行前强制走 `ToolCoordinator` 审批；
   - `hidden` → 不进声明，不可被模型调用（内部/系统工具）。
3. **活动集可变**：`tools` 参数（`loop/run` / harness）真正生效：按名字白名单裁剪；`active_set` 变化落 entry（配合 #17/#18）。
4. **按需发现（#40）**：新增 `tool_search` 能力——模型请求「找能 X 的工具」→ 返回名字 + 描述（不含 schema）→ 激活后下一轮进 `tools`。实现为 `deferred` 的激活路径，不引入第二套注册表。
5. **策略来源**：`~/.hydraforge/tools.json` + CLI `--tools` / `--no-tools`；MCP server 级 `exposure` 在 4.1 复用同一策略结构。
6. **可见性审计**：每次请求记录「声明了哪些工具 / 激活了哪些」到事件 `tools.declared`，便于回归与成本核算。

## Acceptance Criteria

> **2026-12-05 验真**（AGENTS.md 模式 #10 第 8 例）：本提案的 8 条 AC 已由
> 1.4a / 1.4b1 / 1.4b2 / 1.4b3 四批（2026-11-29 / 11-30）**全部落地**，但头部 Status 一直停在
> `🔴 OPEN` 且 AC 全未勾 ⇒ 属「已 ship 但状态未回写」漂移。
> 下列每条勾选**都对代码与测试取过证**（不是照抄本文件自己的实施记录）。

- [x] **AC-1** 注册 55 个工具（mock）时首轮声明集被裁剪；`deferred` 只进索引（名 + 描述，**无 schema**）。
      ⇒ 证据 `tests/test_tool_exposure_tiering.cpp:58`（55 工具 / 35 deferred ⇒ 声明集显著小于全量）
      + `:131`（白名单点名一个 deferred 工具**仍不下发 schema**）。
      ⚠️ 「≤ 20」这个具体阈值在立项双审时被**改为分层场景断言**（与原 AC-7 零回归基线冲突），
      见下方「实施记录」的修正表。
- [x] **AC-2** 模型按名激活 deferred → 下一轮声明含完整 schema → 调用成功。
      ⇒ 证据 `examples/pdk_chat_demo/tests/test_agent_harness.cpp`
      的 `harness activates a deferred tool on first use and exposes its schema next turn`
      + `keeps deferred activation for the whole session` + `does not activate an unknown tool`。
- [x] **AC-3** `hidden` 不进任何声明/索引；按名调用被拒且**生命周期事件仍闭合**。
      ⇒ 证据 `test_tool_exposure_tiering.cpp:86`（不进声明也不进索引）+ `:102`
      （按名调用 `ok=false` + `ErrorCode::ToolNotRegistered`，与「未注册」同码防枚举，
      且断言 `tool.execution.end` **仍发出**：`topics.size() == 1`）。
      ⚠️ 本条在双审时把 MCP 词汇（`isError` / `tool_execution_end`）改成了本仓词汇
      （`ok=false` / `ErrorCode::ToolNotRegistered` / `tool.execution.end`）。
- [x] **AC-4** `model_only` 工具模型可见且执行前必过审批门（门被问到恰好 1 次）。
      ⇒ 证据 `test_tool_exposure_tiering.cpp:199`（未注入门 ⇒ `PermissionDenied` 默认拒绝）
      + `:222`（门放行 ⇒ 执行且门计 1 次）+ `:242`（**direct 不问门**）+ `:259`
      （**hidden 仍按未注册且不问门**）；harness 侧另有 3 例。
      ⚠️ **范围订正（2026-12-05，Phase 4.1 critic S1 实测）**：这条保证**只在
      `CoordinatorBackend` / `execute_tool_calls` 这条执行路径上成立**。
      裸 `ToolCoordinator`（`tool_coordinator.h:75-77`）只收**一个** `ApprovalCallback`、
      **没有 exposure 分支** ⇒ 同一份 `kModelOnly` 工具接「裸 Coordinator + 放行回调」下
      **实测确实执行**。已由 `tests/test_mcp_tool_registry.cpp` 的
      `MCP governance boundary`（两 SECTION 对照）钉住 ⇒ **不要**把「设了 kModelOnly」
      当成跨实现的审批保证。
- [x] **AC-5** `tools` 白名单生效：未列出的 `direct` 工具不进声明。
      ⇒ 证据 `build_tool_declarations(registry, wanted, ...)` 的 `wanted` 语义
      （`include/agenticdsl/tools/tool_declarations.h:131-142`）
      + `test_tool_exposure_tiering.cpp:58-72`（显式 wanted 列表 ⇒ 未列出的不进 declared）
      + `:157`（默认空 wanted = 全部，逐项等于 1.4 之前基线）。
- [x] **AC-6（偏离达成，残留已补）** 可见性审计计数。
      ⚠️ **原 AC 写的 `tools.declared` 事件不存在，且是**有意不做****：两段式主题违反
      ADR-0068 §决策 5，双审时改为**复用 `harness.turn.start` payload**。
      ⇒ 证据 `pdk/chat_session/src/agent_harness.cpp:429-433`：
      `tools_declared` / `tools_deferred` / `tools_hidden` / `tools_model_only` 四个计数。
      ⇒ 原 AC 要的 `direct/deferred/activated` 三口径**现已齐备**
      （`declared`/`deferred`/`hidden`/`model_only`/`activated` 五个），见下方残留 1 的收口说明。
- [x] **AC-7** 默认策略零回归（既有插件行为等同 1.4 之前）。
      ⇒ 证据 `test_tool_exposure_tiering.cpp:157`（`REQUIRE(names_of(decl.declared) == baseline)`
      逐项相等 + deferred/hidden/missing 皆空）+ `:178`（legacy `strict=false` 仍走 WARN 语义）；
      枚举与字段均**末尾追加** ⇒ 全仓 114 处聚合初始化零改动。
- [x] **AC-8（偏离达成）** 同一 case 内「先裁剪再调用」。
      ⇒ 证据 `test_tool_exposure_tiering.cpp:199-217`（同一 case 里 `build_tool_declarations`
      裁剪后紧接 `execute_tool_calls` 真实调用并断言结果码）。
      ⚠️ 原 AC 的「**与 1.2 共用同一 mock provider**」**未照做**：1.2 的
      `TurnRecordingProvider` 实现的是 `ILLMProvider`，而本提案的 harness 侧用
      `ScriptedTurnProvider`（`ITurnProvider`）、纯函数侧**不经 provider**。
      ⇒ 判据实质（裁剪与调用在同一条用例里闭合）已达成；provider 类未共用**不是缺陷**，
      是两条测试面本来就不同层。此处如实记偏离，不冒充逐字达成。

### 未达成残留（本提案关闭时一并登记，别当成已完成）

1. ~~**`activated` 计数缺失**~~ ⇒ **已于 2026-12-05 补齐**（验真当批顺手做掉，不留尾巴）：
   `agent_harness.cpp` 的 `harness.turn.start` payload 增 `tools_activated = activated_.size()`，
   并在 `test_agent_harness` 的激活用例里锁定语义
   （第 1 轮 0 / 第 2 轮 1 —— 与 `declared` 1→2 是同一次激活的两个侧面；断言值是**实测**得到的，
   我先按直觉写成 0/0 被测试打回，已改成与实现一致并加注释说明「将来变红 = 语义变更」）。
   ⇒ AC-6 的三个口径（声明 / 索引 / 激活）现已在同一事件里闭合，**无残留**。
2. **`model_only` 的审批保证不是跨实现的**（见 AC-4 的范围订正）。
   完整接线（校验 + 审计 + 层检查）仍按 **ADR-0091 §七.2** 的独立 change 处理。
3. **本批未修改任何既有工具的 `exposure`**（实施记录已写）⇒ `kDeferred` 目前只在
   显式策略/白名单场景下被用到，真实插件仍是 `kDirect` ⇒ 「token 不爆」的收益
   **要等有人真的标 deferred 才兑现**，别把它当已获得的成本节省。

## Capabilities

- 工具数量增长不线性推高每轮 token（60 工具场景从 ~10k 降到 ~3k 量级）。
- 模型可以在不知道全部工具的情况下**发现**能力（贴近 Pi 的 deferred + search）。
- 为 MCP（4.1）多 server 工具提供统一的暴露度策略。

## Impact

- **改动面**：`include/agenticdsl/pdk/tool_macros.h`（exposure 字段 + 宏参数）、`src/common/tools/registry.*`（声明集构建）、`pdk/loop_agent/src/pdk_entry.cpp`（读 `tools`、注入索引）、`pdk/chat_session`（调用点）、`tests/`（新 `test_tool_exposure_tiering.cpp`）。
- **风险**：默认 `direct` 保证向后兼容；`deferred` 若索引描述质量差，模型激活率会低 → 索引必须含「何时用」一句话。
- **估时**：3 天（含 mock provider 脚本与 8 个 case）。
- **依赖**：1.2 原生工具协议（需要 `tools` 声明通道）；1.3 事件面（`tools.declared`）。
- **不依赖**：MCP（4.1 反向复用本提案的策略结构）。

## 实施记录（2026-11-29，1.4a）

> 实施前双审（AGENTS.md 模式 #8）：Metis `ses_dd92ec1bdffeKavEVIcOs66HTI` + Oracle `ses_dd92de0aaffeZrXjL06W5X4bKI`。
> Oracle 判定 **APPROVE（SHIP-with-fixes）**：4 项文档级修正在立项前已采纳；`model_only` 需拍板 → 移出本批。

**已采纳的修正（原提案 vs 实施）**

| 原提案 | 修正后 | 理由 |
|---|---|---|
| `DECLARE_TOOL` 加可选参数 | **不改宏**；`ToolMetadata` **末尾**追加 `exposure` | 宏的 `...` 已是 handler body；且 12 个插件走 `register_tool_function`，改宏收益为零 |
| 新增 `tools.declared` 事件 | **不新增主题**；复用 `harness.turn.start` payload 的 `tools_declared/deferred/hidden` | `tools.declared` 两段式违反 ADR-0068 §决策 5；复用免去附录 A 修订 |
| 只在 harness 裁剪 | **两条路径同源**（harness + legacy `loop/run` 都走 `build_tool_declarations`） | `enable_turn_loop` 默认关，只在 harness 裁剪等于默认路径死代码 |
| AC-3 用 `isError` / `tool_execution_end` | 改本仓词汇：`ok=false` + `ErrorCode::ToolNotRegistered` + 主题 `tool.execution.end` | `isError` 是 MCP 词汇，本仓不存在 |
| `model_only` 走 `ToolCoordinator` 审批 | **移出本批（Out of Scope）** | Coordinator 自己发 `tool.execution.*`，接进 harness 会双发（违 ADR-0091 §二.2.4）；该接线已被 ADR-0091 §七.2 登记为独立 change |
| AC-1「55 工具 ≤20」与 AC-7「零回归」冲突 | AC-1 改成**显式白名单下的分层场景**；零回归判据改为「工具名序列逐项相等」 | 两者基线不同，不能用一句「默认 direct 不变」混过 |

**1.4a 交付（实装）**

- `src/common/policy/execution_policy.h`：`enum class ToolExposure { kDirect, kDeferred, kHidden }` +
  `ToolMetadata::exposure`（**末尾追加**，默认 `kDirect`）⇒ 全仓 114 处聚合初始化**零改动**。
- 新增 `include/agenticdsl/tools/tool_declarations.h`：`build_tool_declarations()` = 声明集唯一入口，
  输出 `declared`（只 kDirect）/ `deferred`（name+description，**无 schema**）/ `hidden` / `missing` / `degraded`。
- 两条路径接线：`pdk/chat_session/src/agent_harness.cpp`（strict=true）+ `pdk/loop_agent/src/pdk_entry.cpp`
  （strict=false，WARN 语义不变）。
- hidden 双闸口：`execute_tool_calls`（harness，新增可空 `is_model_hidden` 参数，默认不启用 ⇒ 零回归）
  + `node_executor.cpp` 的 tool 名解析处（DSL act 路径）；错误码统一 `ToolNotRegistered`（不可枚举）。
- 可见性计数：`harness.turn.start` payload 追加三计数（**不新增事件主题**）。
- 测试：`tests/test_tool_exposure_tiering.cpp`（7 cases / 118 assertions）+ `test_agent_harness`
  新增 1 例（13 cases / 83 assertions）。

**未完成 / 后续**

- **1.4b**：deferred 的按需激活 + `tool_search`（需「每轮重算声明集 + 会话级激活集」）、
  策略来源（`~/.hydraforge/tools.json` + CLI）、`model_only` 档（依赖 ADR-0091 §七.2 的 Coordinator 接线）。
- 本批**未修改任何既有工具的 exposure**（kDeferred 在 1.4b 前「藏起来且无法激活」）。
- **既有登记过期（已于 2026-11-29 由 architect 订正，见 `.rddf/reviews/adr-0091.md` §六）**：ADR-0091 §二.2 原写
  「`ToolCoordinator` 生产零实例化」，但 `examples/pdk_chat_demo/main.cpp:523` 确实实例化并注入；
  `src/core/engine.cpp` 只是默认不创建。已同批订正 ADR-0091 / ADR-0073 / ADR-0058 三处副本。

**1.4b1（2026-11-29，已完成）deferred 按需激活**

- 激活集 = **harness 会话级成员**（`AgentHarness::activated_`），**不进 registry**（registry 是引擎级、
  读路径未加锁 ⇒ 跨会话泄漏 + 竞争）。
- `build_tool_declarations(..., activated)`：激活名按 `kDirect` 下发完整 schema（默认参数为空 ⇒ 调用点零改动）。
- 声明集**每轮重算**（1.4a 是循环外算一次）；循环外保留 strict 预检（缺失名立即失败）。
- deferred 索引进 **system message**（`[available tools]` 段，name + 一行描述，**无 schema**）——
  ADR-0091 §2.5 明令未暴露的工具不得出现在 provider 的 `tools` 字段里。
- 激活触发：模型按名调用「只在索引里」的工具 ⇒ 激活 + **本轮照常执行** ⇒ 下一轮声明含完整 schema；
  既不在声明集也不在索引的名字 ⇒ 照旧拒绝且**不**进激活集。
- 守卫：`test_agent_harness` 新增 3 例（16 cases / 107 assertions）；`ctest` 274/274 PASS。

**1.4b2（未开始）**：`tool_search`（按能力语义检索）+ 策略来源（`~/.hydraforge/tools.json` / CLI
`--tools`/`--no-tools`）+ `model_only` 档（依赖 ADR-0091 §七.2 的 Coordinator 接线）。

**1.4b2（2026-11-30，已完成）工具发现闭环：`tool_search` + 宿主级策略来源**

- **`tool_search`（harness 内建，不进 engine registry）**：有未激活的 deferred 工具时随声明集一起下发给模型；
  模型调用 ⇒ harness 自己处理（关键词打分：名字精确 1000 / 前缀 500 / 名字含 token +200 / 描述含 token +50，
  同分按名字升序，上限 8）⇒ 回填 **名字 + 一行描述（无 schema）**；命中后按名调用即激活（闭合 1.4b1 通道）。
- **暴露度策略（contract 层）**：`ToolExposurePolicy` = 曝光度规则（名字或 `*` 前缀，**后出现者覆盖**先出现者）
  + 排除名单（视同 hidden）。优先级：`ToolMetadata::exposure` < 策略规则 < 排除名单。
- **策略文件**：`$HOME/.hydraforge/tools.json`
  （`{"version":1,"tools":{"<名字|前缀>":{"exposure":"direct|deferred|hidden"}},"exclude":[...]}`）；
  **非法 JSON / 非法 exposure / 不支持 version ⇒ fail-fast**（不静默忽略）；文件不存在 ⇒ 空策略（非错误）。
- **CLI**：`--tools a,b`（白名单覆盖 `config.json` 的 `agent.tools`）、`--no-tools x,y`（追加到策略 excludes）。
  两者都是**会话级收窄**，不覆盖 exposure 规则（策略与一次性运行意图分开）。
- 接线：`AgentConfig::exposure_policy` → `HarnessConfig` → `build_tool_declarations(..., policy)`；
  `PDK_CONTRACT_DEPS` 13 → 14（新增 `contract/tool_exposure_policy.h`，drift-guard 绿）。
- 守卫：`tests/test_tool_exposure_policy.cpp`（5 cases / 28 assertions）+ `test_agent_harness` 检索 2 例
  （18 cases / 120 assertions）+ `test_cli_args_parser` 2 例；回归 **275/275 PASS**。

**1.4b3（2026-11-30，已完成）`model_only` 档：模型可见 + 执行前审批（默认拒绝）**

- **`ToolExposure::kModelOnly`**（枚举末尾追加 ⇒ `kDirect`/`kDeferred`/`kHidden` 数值不变）：
  工具**进声明集且带完整 `input_schema`**（模型可见），但执行前必须过审批门。
- **审批缝（不接 `ToolCoordinator`）**：`tool_call_executor.h` 新增
  `ToolApprovalGate = std::function<bool(const ToolCall&, const ToolMetadata&)>`，作为
  `execute_tool_calls` 的**可选末位参数**。理由：`ToolCoordinator::execute` 自己发
  `tool.execution.start/end`，接进 harness 会与执行回路双发（违 ADR-0091 §二.2.4）；
  完整接线（校验 + 审计 + 层检查）按 ADR-0091 §七.2 留作独立 change。
- **默认拒绝（安全默认）**：未注入审批门 ⇒ `kModelOnly` 工具**不可执行** ⇒
  `ok=false` + `ErrorCode::PermissionDenied` + 可读 message，且 `tool.execution.end` **照常发出**
  （审计链不断）。审批是授权动作，缺审批人时放行 = 绕过治理。
- **错误码与 `hidden` 相反**：`hidden`/未注册 ⇒ `ToolNotRegistered`（同码，防枚举探测）；
  `model_only` ⇒ `PermissionDenied`（**故意可见**，模型需知道「被审批拦下」才能换路径）。
  判定顺序 `hidden` → 未注册 → 审批 ⇒ hidden 工具不泄漏「它需审批」这一信息。
- **接线**：`HarnessConfig::approval_gate` → `AgentHarness` → `execute_tool_calls`；
  `AgentHarness::set_approval_gate()` / `ChatSession::set_approval_gate()` 供宿主注入。
  门控签名落在新 contract 头 `contract/tool_approval.h`（`ToolApprovalGate`）—— `ChatSession`
  是 PDK 公开 API，其参数类型必须走 `contract/*`（ADR-0021 §3.5）；若让公开头 include
  `agenticdsl/tools/tool_call_executor.h`，standalone PDK 仓库将缺少该头（sync 只搬
  `pdk/` + `contract/`）。`PDK_CONTRACT_DEPS` 14 → 15。
- **记账**：`ToolDeclarationResult::model_only` 名单 + `harness.turn.start` payload 增
  `tools_model_only` 计数（复用既有事件主题，不新增主题 ⇒ 免 ADR-0068 附录 A 修订）。
- 守卫（两层）：`test_agent_harness` 3 例（21 cases / 131 assertions：声明可见含 schema /
  未注入 ⇒ 默认拒绝 / 门放行（门计 1 次且工具真执行）/ 门拒绝）+
  `tests/test_tool_exposure_tiering.cpp` 4 例（11 cases / 133 assertions：默认拒绝码 =
  `PermissionDenied` 且 end 事件照发 / 放行时门计 1 次 / **direct 工具不问门** /
  **hidden 仍按「未注册」且不问门**）。回归 **275/275 PASS**（连续 2 次）。
- 性能：`list_metadata()` 返回整表副本 ⇒ 元数据扫描提到「每批次一次」，避免逐次调用 O(N·K) 深拷贝。

**1.4 总体状态**：1.4a（分层 + hidden 双闸口 + 计数）、1.4b1（deferred 按需激活）、
1.4b2（`tool_search` + 策略来源）、1.4b3（`model_only` + 审批缝）全部完成。
**仍未做**：把 `ToolCoordinator` 接进 chat 主路径（校验 + 审计 + 层检查）—— ADR-0091 §七.2 的独立 change；
以及 MCP server 级 exposure（Phase 4.1）。
