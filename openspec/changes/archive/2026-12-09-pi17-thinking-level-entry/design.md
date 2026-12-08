# Design — Pi #17：思考级别变更落 entry

## D1 — entry 用**新类型** `"thinking_level"`，不复用 `model_change`

**决策**：新 entry 类型 `"thinking_level"`，`meta = {"thinking_level": "<可读名>"}`。

| 方案 | 结论 |
|---|---|
| **新类型 `thinking_level`** | ✅ **采用** —— Pi 的 `set_thinking_level` / `cycle_thinking_level` 与 `cycle_model` 是**不同命令**；混进 `model_change` 会让审计流里「这条是换了模型还是换了级别」不可判 |
| 复用 `model_change` | ❌ —— 污染 2026-12-01 已 ship 的语义；且 `model_change` 的 meta 是 `{model, provider}`，塞级别进去形状不统一 |
| 不落 entry，只改内存 | ❌ —— #17 的定义就是「变更**落 entry**」；不落 entry ⇒ 这条 baseline 仍不成立 |

**可读名而非整数**：`meta["thinking_level"]` 存 `thinking_level_name(level)` 的结果
（`"off"` / `"low"` / `"medium"` / `"high"`）⇒ JSONL 人可读、可 grep。
⚠️ `thinking_level_name()` 是**单一真源**（`model_catalog.h:43` 的注释明写「不要在各处另写 switch」）⇒ 本 change 不另写映射。

## D2 — 类型载体统一 `std::optional<ThinkingLevel>`

**决策**：全链路用 `std::optional<ThinkingLevel>`（与 `LLMConfig::thinking_level` 同型）。

- **空 = 不请求** ⇒ 与 #45 的 `kNotRequested` 语义一致；也是 AC-5「不调就不改」的实现基础。
- 不用裸 `ThinkingLevel`：裸值没有「未设置」态 ⇒ 会被迫给一个默认级别（如 `off`）
  ⇒ **每次请求都带上 `thinking_level`** ⇒ 改变既有请求体（违反 AC-5），
  且可能与「模型不支持该级别」的可读拒绝冲突。

## D3 — 传播链（6 个环节，逐个核过）

```
ChatSession::set_thinking_level(level)
  ├─ impl_->agent_cfg.thinking_level = level          （会话配置）
  ├─ impl_->harness_->set_thinking_level(level)        （harness 配置）
  └─ session_manager_->append_thinking_level_entry(level)  （落 entry；无 SM ⇒ 返回 false）
                    ↓
AgentHarness::run(): req.thinking_level = config_.thinking_level   （TurnRequest）
                    ↓
TurnProviderAdapter::generate(): req.params.thinking_level = *request.thinking_level
                    ↓
GenerationRequest::params.thinking_level
                    ↓
cloud_adapter.cpp:363 resolve_request_options(in, …)  ← #45 已有的消费点，本 change 不改
```

⚠️ **`AgentConfig` 与 `HarnessConfig` 是两份配置**（`chat_session.cpp:401` 处 `hcfg.* = agent_cfg.*` 逐字段拷贝）
⇒ 新字段**两处都要加**，否则 harness 侧永远拿不到。

## D4 — `TurnProviderAdapter` 的拷贝条件

**决策**：
```cpp
if (request.thinking_level) {
  req.params.thinking_level = *request.thinking_level;
}
```

⚠️ **不可写成无条件 `req.params.thinking_level = request.thinking_level.value_or(...)`**
—— 那会给出一个默认级别 ⇒ 每次请求都带级别 ⇒ 违反 AC-5，且可能触发 provider 侧的可读拒绝。

### D4.1 — ⚠️ 本节初稿的**理由**已被实测推翻（2026-12-09，实施期订正）

初稿写的理由是：「无条件拷贝会把 provider 侧 `llm_config.json` 配好的级别**覆盖成 nullopt**
⇒ 等于「显式取消配置」」。**实测这个前提不成立**：

| 事实 | 取证 |
|---|---|
| `req` 是**局部默认构造**的 `GenerationRequest` | `turn_provider_adapter.cpp:48` `GenerationRequest req;` + `llm_types.h:93` `GenerationRequest() = default` |
| ⇒ `req.params` 是**默认 `LLMConfig`**，`thinking_level` 天然 nullopt | `llm_types.h:86` `LLMParams params;`（`LLMParams` = `LLMConfig` 别名） |
| provider 侧**不**把 `config_` 整体灌进 `effective`，只覆盖 2 个字段 | `cloud_adapter.cpp:357-361`：`LLMConfig effective = req.params;` + 仅 `effective.provider` / `effective.top_p` 被 `config_` 覆盖 |

⇒ 无条件赋值 `req.params.thinking_level = request.thinking_level;` 在「未设置」时
只是把 nullopt 赋给 nullopt ⇒ **与默认状态等价**，**不会**「清掉任何 provider 配置」。

### D4.2 — 订正后的理由（仍然用 `if (has_value)`，但理由换了）

1. **表达意图**：「仅在**显式请求**时覆盖」—— 无条件赋值读起来像「总是同步」，
   而实际语义是「有值才覆盖」⇒ `if` 让代码与语义**逐字对齐**（与 `model` 的写法一致：
   `if (!request.model.empty()) { req.params.model = request.model; }`）。
2. **对未来稳健**：若 `GenerationRequest` 将来改为「继承 provider 配置」
   （这正是 `model` 的 fallback 形态：`req.params.model.empty() ? config_.model : ...`），
   无条件赋值会**静默清掉**那个级别 ⇒ `if (has_value)` 天然免疫。

**⚠️ 实测（2026-12-09，critic 建议的验证 #4）**：把适配器改成**无条件赋值**后，
`test_llm_tool_protocol` **仍然全绿**（163 断言 / 17 例）⇒
**两种写法在当前代码下行为等价，本 change 的守卫无法区分它们**。

⇒ 这条实测有两个后果：
- 之前那条「覆盖 provider 侧既有配置」的断言是**重言式** ⇒ 已**删除**
  （critic B2）；
- `if (has_value)` 的保留理由**只能是**「意图对齐 + 对未来稳健」，
  **不能**声称「无条件赋值会改变行为」（那已被实测推翻）。

### D4.3 — 顺带查出的**既有缺口**（不在本 change 范围，但必须登记）

顺着这条链查下去，发现：**在本 change 之前，全仓没有任何一处设置过 `params.thinking_level`**。

| 环节 | 实测 |
|---|---|
| `cloud_adapter.cpp` 提到 `thinking_level` | **0 次**（`grep -c` 实测）⇒ `config_.thinking_level` 从不被咨询 |
| `effective` 的覆盖字段 | 只有 `provider` + `top_p` ⇒ **不含** `thinking_level` |
| `llm_config.json` | **没有** `thinking_level` 键 |
| 全仓 `.cpp` 里写 `params.thinking_level` 的地方 | 只有本 change 新增的 `turn_provider_adapter.cpp` |

⇒ 即：**#45 落地的是「机制」（目录声明 + 请求携带 + 按模型裁剪的可读拒绝），
不是「有人真的设它」** ⇒ thinking level 在本 change 之前**根本无法被设置**
（配置文件无键、adapter 不覆盖、请求路径无来源）。

⚠️ **本 change 不修这个**（它属于 #45 的 provider 侧语义）：本 change 只提供**请求路径**上的来源。
但必须登记 —— 否则下一个人会以为「配置文件里写 `thinking_level` 就能生效」。

## D5 — compaction 摘要路径**也**带级别（与 model 对称）

`chat_session.cpp` 有 **2 处直接构造 `TurnRequest`** 的地方（`compact()` 的摘要、
`switch_branch_with_summary()` 的摘要），它们读 `agent_cfg.model` ⇒ `set_model` 会影响它们。

**决策**：级别**同样**带上（`treq.thinking_level = agent_cfg.thinking_level;`）。

**理由**：对称性 —— 「会话的思考级别作用于会话的请求」；否则「主请求带级别、摘要请求不带」
是**不一致**的语义，且摘要的内容质量会与主对话不同档。

⚠️ **副作用（必须在 spec 里写明）**：若当前模型**不支持**该级别 ⇒ 摘要请求会被 provider 侧
**可读拒绝**（`request_options.h:106`）⇒ **压缩会失败**。
这与「`set_model` 切到一个不存在的模型 ⇒ 压缩同样失败」**完全对称** ⇒ 不是新问题，
但**必须显式登记**，不能让未来读者以为是 bug。

## D6 — 不做宿主侧目录校验

**决策**：`set_thinking_level` **不**检查「当前模型是否支持该级别」。

**理由**：级别目录（`ModelDescriptor::thinking_levels`）在**模型目录**里，
而 ChatSession 层**拿不到**模型目录（装配期快照在 provider 侧）；
provider 侧已有 fail-fast 的可读拒绝（#45 的决策）⇒
在宿主再写一份校验 = **第二套判据**（与 ADR-0092 D6 反对的「第三套判据」同类问题）。

⇒ 后果：**允许设置一个不被支持的级别**，下一次请求会被可读拒绝。这是**已定口径**的延续。

## D7 — 无 SessionManager 时

**决策**：与 `set_model` **完全同口径** —— 只改内存（`agent_cfg` + harness），不落 entry，**返回 false**。

⇒ `ChatSession::set_thinking_level` 的返回值语义 = 「是否落了一条 entry」。
⚠️ 因此它**不能**用来判断「级别是否设置成功」⇒ 文档必须写明
（「返回 false = 未落 entry（无 SessionManager），级别**已在内存生效**」）。

## D8 — 投影：已知类型 + 不进上下文

**决策**：`session_manager.cpp:166` 的「不进上下文」类型表加 `"thinking_level"`。

⚠️ **两个位置必须同时改**：
1. **不进上下文的类型表**（`:166`）⇒ 否则它会落进「未知 type ⇒ 跳过 + 告警」分支
   ⇒ **每写一条就产生一条假告警**（这正是 `custom` / `custom_message` 当年踩过的坑，
   见 `session_manager.cpp:170-172` 的注释）。
2. **不产生告警** ⇒ 由 (1) 保证（进了已知类型表就不会走未知分支）。

⇒ AC-3（不进上下文）与 AC-4（已知类型、不告警）是**同一条改动**的两个可观测面。

## D9 — 覆盖率复算（#17 🟡 → ✅）

| | ✅ | 🟡 | ❌ | ⚠ | 加权 |
|---|---|---|---|---|---|
| 现状（2026-12-08） | 60 | 11 | 8 | 2 | 65.5/81 = 80.9% |
| **本 change 后（2026-12-09）** | **61** | **10** | 8 | 2 | **66.0/81 = 81.5%** |

算式：`61 + 10×0.5 = 66.0` ⇒ `66.0/81 = 81.48%` ⇒ **81.5%**。

⇒ **必须同步的位置**（实测逐条找齐，不漏）：
- `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md`
  - §三.2 汇总表（`:745` 之后）⇒ **加一行**新现状
  - §三.2 矩阵 **#17 行**（`:917`）⇒ 🟡 → ✅ + 落地说明
  - §二 的诚实边界注记（`:841`）⇒ 去掉「#17 无 thinking level entry」
  - §四.1 缺口表 **#17 行**（`:1081`）⇒ 移出缺口
  - §二.5 的「✅ 已关闭」注记（`:1113`）⇒ 补「思考级别半边 2026-12-09 落地」
- `docs/architecture/2026-12-08-pi-alignment-gap-review.md` §2.3 的 #17 行 ⇒ 标 ✅
- `docs/active-status.md` 的覆盖率行（`:21`）⇒ `65.5/81 = 80.9% / O1 60` → `66.0/81 = 81.5% / O1 61`
- `.rddf/handoffs/2026-12-08-pi-alignment-remaining-tasks.md` D 段 ⇒ 订正规模估计（AC-11）

⚠️ **不动的**：as-built 的**历史口径行**（`:726` / `:986` / `:994` / `:1007` / `:1021` / `:1036` / `:1055`）
⇒ 那些是当时的快照，改它们就是**改写历史**。

## D10 — PDK 双仓同步（收尾，必做）

`illm_turn.h`（`TurnRequest`）**在 `PDK_CONTRACT_DEPS`（17 头）里** ⇒ 本 change 改了它
⇒ **必须**跑 `PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh`
⇒ 否则独立仓的插件作者拿到的是**旧契约** ⇒ 又一次「发布面与源码不一致」
（2026-12-08 刚清掉过同一个缺口，见 `2026-12-08-pdk-standalone-repo-sync`）。

⚠️ **`chat_session.h`（`AgentConfig`）本身不在 `PDK_CONTRACT_DEPS`**
（它是那 10 个依赖头的**来源**，不是被发布物）⇒ `AgentConfig` 的改动**不会**到达独立仓
⇒ **不影响**同步的必要性（`illm_turn.h` 才是被发布的那一个）。

⚠️ `model_catalog.h` 也被 `illm_turn.h` 引用 ⇒ 它**本来就在** `PDK_CONTRACT_DEPS`（17 头之一）
⇒ 独立仓拿得到 ⇒ `illm_turn.h` 的新 include 在独立仓可解析
（**实测**：同步后独立仓 standalone 构建 + `ctest` 3/3 + 2 个 examples 全过）。

## D11 — 回滚路径

**回滚 = 删掉 6 个环节的新增**（1 个 contract 字段 + 4 个 setter/字段 + 1 个 entry 函数 +
1 个投影表项）⇒ 回到「运行期不可改思考级别」的现状。
⚠️ **回滚会同时回退 #17 的 coverage 记账** ⇒ MUST 同步把 as-built 的 #17 行改回 🟡
并复算覆盖率（否则文档声称一条**不存在**的能力）。

## D12 — 与 #45 的边界（重申）

| | 归属 | 本 change |
|---|---|---|
| 级别**声明**（目录 `thinking_levels` / `sampling_by_level`） | #45 ✅ | **不动** |
| 级别**请求携带**（`thinking_request_fields` + provider 映射） | #45 ✅ | **不动** |
| 级别**按模型裁剪的可读拒绝** | #45 ✅ | **不动** |
| 级别**运行期可设** + **落 entry** | **#17 🟡** | ✅ **本 change** |

⇒ 本 change **只加「入口 + 记账」**，**不碰 #45 的任何语义**。
