# Proposal — Pi #17：思考级别变更落 entry（运行期可设 + 可审计）

## Why

as-built §三.2 行 917 的权威定义：**`#17 = 模型/思考级别变更落 entry`**（**两半**）：

| 半边 | 状态 |
|---|---|
| 模型变更落 entry | ✅ **2026-12-01 已落地**（`set_model()` → `model_change` entry） |
| **思考级别变更落 entry** | 🟡 **缺**（2026-12-04 订正：只有 `model_change`，全库 `thinking_level` 零命中） |

⇒ 本 change 做的是**第二半**。**不是**「重新实现 thinking level」（#45 已把能力做进 provider）。

### ⚠️ 交接文档的规模估计偏乐观（2026-12-09 实测订正）

交接说「只差『像 `model_change` 那样 append 一个 entry』，~0.5 天」。**实测不成立**：

| 交接的假设 | 实测事实 |
|---|---|
| 「append 一个 entry」就够 | **今天没有任何运行期路径能改思考级别** ⇒ 无源之水（记不了「变更」） |
| thinking level 已在 provider 层做完 | ⚠️ **只有一半对**：`LLMConfig::thinking_level` 字段存在、`resolve_request_options`（`cloud_adapter.cpp:363`）**能消费**它；但**没有任何一处设置过它** —— `llm_config.json` **没有** `thinking_level` 键、adapter 的 `effective` 只从 `config_` 覆盖 `provider`/`top_p`（**不含** `thinking_level`）、请求路径无来源 ⇒ **thinking level 此前根本无法被设置**（详见 design D4.3） |

实测链路缺口（逐环节）：

| 环节 | 现状 |
|---|---|
| `TurnRequest` | **无** `thinking_level` 字段 |
| `TurnProviderAdapter::generate` | `turn_provider_adapter.cpp:49` **只**拷 `model` 进 `params` |
| `HarnessConfig` / `AgentHarness` | **无** thinking level 字段 / setter（只有 `set_model`） |
| `AgentConfig` / `ChatSession` | **无** thinking level 字段 / setter（只有 `set_model`） |
| `SessionManager` | **无** `thinking_level` entry（只有 `append_model_change_entry`） |
| 投影（不进上下文的类型表） | `session_manager.cpp:166` 无 `thinking_level` |

⇒ 只加 entry ⇒ **「变更」无源**（只能记录「配置里本来就有的值」，不是变更）。
⇒ 真实范围 = **运行期 setter + 传播链 + entry**，约 **1.5–2 天**（非 0.5 天）。

### 影响面（已逐条核实）

- 触及 **2 个 contract 头**：`illm_turn.h`（`TurnRequest`）与 `chat_session.h`（`AgentConfig`）。
  ⚠️ **只有 `illm_turn.h` 在 `PDK_CONTRACT_DEPS`（17 头）里** ⇒ 它会被发布到独立仓
  ⇒ **本 change 结束时必须跑一次 PDK 双仓同步**（否则又是「发布面与源码不一致」，
  2026-12-08 刚清掉过同一个缺口）。
  ⚠️ **`chat_session.h` 本身不在 `PDK_CONTRACT_DEPS`**（它是那 10 个依赖头的**来源**，
  不是被发布物）⇒ `AgentConfig` 的改动**不会**到达独立仓。
  （**实施期订正**：本文初稿误称二者都在 `PDK_CONTRACT_DEPS` ⇒ 实际只有前者。）
- `model_catalog.h`（`ThinkingLevel` 的家）**只 include 标准库** ⇒ 被 contract 头引用是安全的；
  它本身也在 `PDK_CONTRACT_DEPS` ⇒ 独立仓拿得到。
- **provider 侧的裁剪语义**已由 #45 定死：级别不被当前模型支持 ⇒ **可读拒绝**（`request_options.h:106`）
  ⇒ 本 change **不新增**第二套校验。

## What Changes

1. **`TurnRequest::thinking_level`**（`std::optional<ThinkingLevel>`，contract 头 `illm_turn.h`）
   ⇒ 空 = 不请求思考级别（与 #45 的 `kNotRequested` 语义一致）。
2. **`TurnProviderAdapter::generate`**：把 `request.thinking_level` 拷进 `req.params.thinking_level`
   ⇒ 打通到 `cloud_adapter` 已有的 `resolve_request_options` 消费点。
3. **`HarnessConfig::thinking_level` + `AgentHarness::set_thinking_level()`** ⇒ harness 侧承载。
4. **`AgentConfig::thinking_level` + `ChatSession::set_thinking_level()`**
   ⇒ **运行期可设**（镜像 `set_model` 的语义：改内存 + 让下一轮请求生效 + 落一条 entry）。
5. **`SessionManager::append_thinking_level_entry()`** ⇒ 落一条 `type = "thinking_level"` 的 entry，
   `meta = {"thinking_level": "<可读名>"}`。
6. **投影**：把 `"thinking_level"` 加进「不进上下文」的已知类型表（与 `model_change` / `usage` 同口径）。
7. **覆盖率复算**：#17 🟡→✅ ⇒ **O1 60 → 61**、加权 **65.5 → 66.0 / 81 = 81.5%**；
   同步 as-built §三.2 / §四.1、gap-review §2.3、`docs/active-status.md` 的覆盖率行。
8. **PDK 双仓同步**（收尾）：`illm_turn.h` / `chat_session.h` 变更 ⇒ 跑 `sync-pdk.sh` 并发布。

### 明确**不做**的事

- **MUST NOT** 在宿主侧再写一份「级别是否被模型支持」的校验 ⇒ provider 侧已有可读拒绝（#45 已定死口径）。
- **MUST NOT** 改 `model_change` entry 的既有形态 ⇒ 那是 2026-12-01 已 ship 的行为。
- **MUST NOT** 新增 `thinking_level` 的 RPC / 斜杠命令面 ⇒ 那是 **#67 / #72** 的范围（K 组）。
- **MUST NOT** 改 `resolve_request_options` 的裁剪语义 ⇒ #45 的决策。

## Acceptance Criteria

> 逐条**带证据**才勾。无证据的 AC 一律不勾。

- [ ] **AC-1 运行期可设**：`ChatSession::set_thinking_level(ThinkingLevel)` 返回 true，
      且**下一轮请求**的 provider 侧 `params.thinking_level` 等于该级别
      （经 `TurnRequest` → `TurnProviderAdapter` 全链）。
- [ ] **AC-2 落 entry**：调用后 session jsonl **多一条** `type == "thinking_level"` 的 entry，
      `meta["thinking_level"]` 是**可读名**（`"high"` / `"low"` / `"medium"` / `"off"`，
      不是整数字面量）。
- [ ] **AC-3 不进上下文**：`thinking_level` entry **不进**模型上下文（与 `model_change` 同口径）⇒
      投影里看不到它。
- [ ] **AC-4 已知类型**：`thinking_level` 落在投影的**已知**类型表里 ⇒ 不产生「未知 type」告警。
- [ ] **AC-5 不改既有行为**：**不调** `set_thinking_level` 时，`params.thinking_level` 保持 unset
      ⇒ 请求体**逐字节不变**（与 #45「不请求」的语义一致）。
- [ ] **AC-6 无 SessionManager 时**：只改内存、不落 entry、返回 false（与 `set_model` 同口径）。
- [ ] **AC-7 负向对照实测变红**：去掉 `TurnProviderAdapter` 里的拷贝 ⇒ AC-1 的断言红；
      去掉 entry 追加 ⇒ AC-2 红；把 `thinking_level` 从「不进上下文」表里删掉 ⇒ AC-3/AC-4 红。
- [ ] **AC-8 门禁**：根 scope `-LE must_realllm -j2 -E test_skill_interpreter` **0 failed**；
      examples 子 scope **0 failed**；`adr_lint` ✓；`docs_drift_audit` **0 DRIFT 0 WARNING**；
      `gen-improvement-index --check` ✓；`openspec validate --strict` valid。
- [ ] **AC-9 覆盖率复算**：as-built §三.2 的 **#17 行 🟡 → ✅**、汇总表加一行
      `61 ✅ / 10 🟡 / 8 ❌ / 2 ⚠ / 66.0/81 = 81.5%`；gap-review §2.3 的 #17 行同步；
      `docs/active-status.md` 的覆盖率行同步；**O1 60 → 61**。
- [ ] **AC-10 PDK 双仓同步**：跑 `sync-pdk.sh` ⇒ 独立仓的 **`illm_turn.h`** 与主仓
      **逐字节一致**（`chat_session.h` 不在 `PDK_CONTRACT_DEPS` ⇒ **不**发布）
      + 独立仓 standalone 构建 + `ctest` + examples 全过 + **已 push**。
- [ ] **AC-11 交接文档订正**：`.rddf/handoffs/2026-12-08-pi-alignment-remaining-tasks.md` 的 D 段
      ⇒ 把「~0.5 天 / 只差 append 一个 entry」改成**实测的真实范围**（否则下一轮又照抄旧估计）。

## Out of Scope

- **#67 / #72 的命令面**（`set_thinking_level` / `cycle_thinking_level` 的 RPC 与斜杠命令）
  —— K 组；本 change 只提供**库级 API**。
- **#35 `tool.execution.update`** —— 独立议题（且实测**无生产者** ⇒ 需要单独裁决路线）。
- **provider 侧级别裁剪语义** —— #45 已定死。
