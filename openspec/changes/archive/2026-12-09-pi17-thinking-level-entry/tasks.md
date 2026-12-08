# Tasks — Pi #17：思考级别变更落 entry

> TDD 5 步：**先写用例确认真失败（RED）→ 实现 → 负向对照实测变红后还原 → 门禁 → 收口**。

## Phase 0 — 前置（已完成，随本 change 落库）

- [x] **T0.1** 核实 as-built §三.2 行 917 的 #17 定义 =「模型/思考级别变更落 entry」（两半）
- [x] **T0.2** 核实 `model_change` 半边 2026-12-01 已落地 ⇒ 本 change 做第二半
- [x] **T0.3** 核实 6 个环节的缺口（`TurnRequest` / adapter / `HarnessConfig` /
      `AgentConfig` / `SessionManager` / 投影类型表）
- [x] **T0.4** 核实 `resolve_request_options`（provider 侧消费点）**已存在** ⇒ 本 change 不改它
      ⚠️ **实施期补充**（design D4.3）：该消费点**此前没有任何生产者** —— `llm_config.json` 无
      `thinking_level` 键、adapter 的 `effective` 不从 `config_` 覆盖它 ⇒ 全仓无一处设过
      `params.thinking_level` ⇒ **本 change 是它的第一个来源**。
- [x] **T0.5** 核实 `model_catalog.h` 只 include 标准库 + 在 `PDK_CONTRACT_DEPS` ⇒ 独立仓可编
- [x] **T0.6** 核实 `AgentConfig` / `HarnessConfig` 是**两份**配置（逐字段拷贝）⇒ 新字段两处都要加

## Phase 1 — RED（先写用例，确认真失败）

- [x] **T1.1** `tests/test_pdk_chat_session_compaction.cpp` 新增用例
      「set_thinking_level records a thinking_level entry and affects the next request」
      （镜像同文件既有的 `set_model` 用例，行 308）
      —— 断言：entry 落地 + `meta["thinking_level"]` 是可读名 + 下一轮请求带该级别
- [x] **T1.2** `tests/test_session_compaction_entries.cpp` 新增用例
      「thinking_level entry does not enter the context and is a known type」
      （镜像同文件既有的「usage / model_change / session_meta do not enter the context」用例，行 208）
- [x] **T1.3** **重新 configure**（`file(GLOB)` 不增量！）⇒ 跑新 binary ⇒ **确认红**
      （RED 症状：`set_thinking_level` **不存在** ⇒ 编译失败，或存在但 entry 不落地 / 请求不带级别）

## Phase 2 — GREEN（6 个环节）

- [x] **T2.1** `include/agenticdsl/contract/illm_turn.h`：`TurnRequest` 加
      `std::optional<ThinkingLevel> thinking_level;` + include `model_catalog.h`
- [x] **T2.2** `src/common/llm/turn_provider_adapter.cpp`：
      `if (request.thinking_level) { req.params.thinking_level = *request.thinking_level; }`
      （⚠️ **不可**无条件拷贝 —— 见 design D4）
- [x] **T2.3** `pdk/chat_session/src/agent_harness.{h,cpp}`：`HarnessConfig::thinking_level`
      + `AgentHarness::set_thinking_level()` + `req.thinking_level = config_.thinking_level;`
- [x] **T2.4** `include/agenticdsl/pdk/chat_session.h`：`AgentConfig::thinking_level`
      + `ChatSession::set_thinking_level(ThinkingLevel)`
- [x] **T2.5** `pdk/chat_session/src/chat_session.cpp`：
      ① `set_thinking_level` 实现（改内存 + 落 entry + 无 SM 返回 false）
      ② `hcfg.thinking_level = agent_cfg.thinking_level;`（harness 配置装配）
      ③ **2 处**直接构造 `TurnRequest` 的摘要路径带上级别（对称于 model，见 design D5）
- [x] **T2.6** `src/core/session_manager.{h,cpp}`：`append_thinking_level_entry()`
      （`type = "thinking_level"`，`meta = {"thinking_level": thinking_level_name(level)}`）
- [x] **T2.7** `src/core/session_manager.cpp:166`：把 `"thinking_level"` 加进「不进上下文」的类型表
      （⚠️ 漏了 ⇒ 每写一条产生一条「未知 type」假告警，见 design D8）
- [x] **T2.8** 重新 configure + 构建 ⇒ 新 binary **全绿**

## Phase 3 — 负向对照（判别力证明）

- [x] **T3.1** 去掉 T2.2 的拷贝 ⇒ AC-1 断言红（下一轮请求不带级别）
- [x] **T3.2** 去掉 T2.6 的 entry 追加 ⇒ AC-2 断言红（不落 entry）
- [x] **T3.3** 从 T2.7 的类型表里删掉 `"thinking_level"` ⇒ AC-3/AC-4 断言红
- [x] **T3.4** 全部还原 ⇒ 全绿；`grep -rn NEGCTRL src/ pdk/ include/ tests/` = **0**

## Phase 4 — 门禁

- [x] **T4.1** `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter` ⇒ **0 failed**
- [x] **T4.2** `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm` ⇒ **0 failed**
- [x] **T4.3** `python3 tools/adr_lint.py` ⇒ ✓
- [x] **T4.4** `python3 tools/docs_drift_audit.py` ⇒ **0 DRIFT 0 WARNING**
- [x] **T4.5** `python3 tools/gen-improvement-index.py --check` ⇒ ✓
- [x] **T4.6** `openspec validate --strict` ⇒ valid

## Phase 5 — 文档同步（覆盖率复算）

- [x] **T5.1** as-built §三.2 汇总表 ⇒ 加一行 `61 ✅ / 10 🟡 / 8 ❌ / 2 ⚠ / 66.0/81 = 81.5%`
- [x] **T5.2** as-built §三.2 矩阵 **#17 行** ⇒ 🟡 → ✅ + 落地说明
- [x] **T5.3** as-built §二 的诚实边界注记 ⇒ 去掉「#17 无 thinking level entry」
- [x] **T5.4** as-built §四.1 缺口表 **#17 行** ⇒ 移出缺口
- [x] **T5.5** as-built §二.5 的「✅ 已关闭」注记 ⇒ 补「思考级别半边 2026-12-09 落地」
- [x] **T5.6** gap-review §2.3 的 #17 行 ⇒ 标 ✅
- [x] **T5.7** `docs/active-status.md` 覆盖率行 ⇒ `66.0/81 = 81.5% / O1 61`
- [x] **T5.8** 交接文档 D 段 ⇒ **订正规模估计**（AC-11：不是「~0.5 天 / 只差 append 一个 entry」）

## Phase 6 — PDK 双仓同步（收尾）

- [x] **T6.1** 确认独立仓工作区**干净**
- [x] **T6.2** `PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh`
- [x] **T6.3** 核对：`illm_turn.h` 发布副本与主仓**逐字节一致**
      （⚠️ `chat_session.h` **不在** `PDK_CONTRACT_DEPS` ⇒ **不**发布、不必核对）
- [x] **T6.4** 独立仓 standalone 构建 + `ctest` + examples 全过 + **已 push**

## Phase 7 — 收口

- [ ] **T7.1** critic 增量评审（`review_profile: plan, build`）⇒ BLOCKER 全闭
- [ ] **T7.2** 归档（`git mv` 单目录 + `git add -f`）
- [ ] **T7.3** commit（`[Reverse Indicator]` 五字段）；`git add` 与 `git commit` 分两次调用
- [ ] **T7.4** **push 前问用户**

## 执行记录

> 填实测数据，不填「应该通过」。

### Phase 1 — RED（实测）

| 用例 | 修复前实测 |
|---|---|
| `TurnProviderAdapter forwards the thinking level…` | **编译失败**：`'struct agenticdsl::TurnRequest' has no member named 'thinking_level'`（`test_llm_tool_protocol.cpp:567` / `:597`） |
| `set_thinking_level records a thinking_level entry…` | 编译失败（API 不存在） |
| `thinking_level entry does not enter the context and is a known type` | 编译失败（`append_thinking_level_entry` 不存在） |

⇒ RED 是**编译级**的（C++ TDD 下「API 不存在」就是最彻底的失败）。

### Phase 2 — GREEN（实测）

改动 6 个环节（+ 1 个投影表项）：

| # | 文件 | 改动 |
|---|---|---|
| 1 | `include/agenticdsl/contract/illm_turn.h` | `TurnRequest::thinking_level`（`std::optional<ThinkingLevel>`）+ include `model_catalog.h` |
| 2 | `src/common/llm/turn_provider_adapter.cpp` | `if (request.thinking_level.has_value()) { req.params.thinking_level = *request.thinking_level; }` |
| 3 | `pdk/chat_session/src/agent_harness.{h,cpp}` | `HarnessConfig::thinking_level` + `AgentHarness::set_thinking_level()` + `req.thinking_level = config_.thinking_level;` |
| 4 | `include/agenticdsl/pdk/chat_session.h` | `AgentConfig::thinking_level` + `ChatSession::set_thinking_level(ThinkingLevel)` |
| 5 | `pdk/chat_session/src/chat_session.cpp` | 实现 + `hcfg.thinking_level = agent_cfg.thinking_level` + **2 处**摘要 `TurnRequest` 带级别 |
| 6 | `src/core/session_manager.{h,cpp}` | `append_thinking_level_entry()`（可读名载荷） |
| 7 | `src/core/session_manager.cpp:166` | 「不进上下文」类型表加 `"thinking_level"` |

实测：`test_llm_tool_protocol` **166 断言 / 17 例全绿**；`test_pdk_chat_session_compaction`
**93 断言 / 15 例全绿**；`test_session_compaction_entries` **61 断言 / 19 例全绿**
（其中 WARN 行来自既有的「unknown entry type」用例，非本次引入）。

### Phase 3 — 负向对照（3 条，全部实测变红后还原）

| # | 变异 | 实测 |
|---|---|---|
| 1 | 去掉 `turn_provider_adapter.cpp` 的拷贝 | `test_llm_tool_protocol` **红**（`params.thinking_level.has_value()` = false）；16/17 例通过 |
| 2 | 去掉 `ChatSession::set_thinking_level` 的 entry 追加 | `test_pdk_chat_session_compaction` **红**（`loaded.size() == before + 1` ⇒ `2 == 3`）；14/15 例通过 |
| 3 | 从投影类型表删掉 `"thinking_level"` | `test_session_compaction_entries` **红**（`bus->count("session.entry.unknown_type") == 0` ⇒ `1 == 0`）—— **正是 design D8 预言的「每写一条就产生一条假告警」**；18/19 例通过 |

⇒ 三条都有判别力。全部还原 ⇒ 三文件全绿；`grep -rn NEGCTRL src/ pdk/ include/ tests/` = **0**。

### Phase 4 — 门禁（实测）

| 项 | 实测 |
|---|---|
| 根 scope `-LE must_realllm -j2 -E test_skill_interpreter` | **340/340**（0 failed） |
| examples 子 scope `-LE must_realllm` | **51/51** |
| `tools/adr_lint.py` | ✓ |
| `tools/docs_drift_audit.py` | **0 DRIFT 0 WARNING** |
| `tools/gen-improvement-index.py --check` | ✓（101 份） |
| `openspec validate --strict` | valid |

⚠️ ctest 计数**未变**（340）：D 的 6 个用例全部加进**既有** binary
（`test_llm_tool_protocol` / `test_pdk_chat_session_compaction` / `test_session_compaction_entries`），
没有新增 binary ⇒ 「新增 `tests/test_*.cpp` 必须重新 configure」这条坑**本次不适用**
（但 GLOB 不增量的事实仍然成立）。

### Phase 5 — 覆盖率复算（实测）

| | ✅ | 🟡 | ❌ | ⚠ | 加权 |
|---|---|---|---|---|---|
| 落地前 | 60 | 11 | 8 | 2 | 65.5/81 = 80.9% |
| **落地后** | **61** | **10** | 8 | 2 | **66.0/81 = 81.5%** |

算式自检：`61 + 10×0.5 = 66.0`；`66.0/81 = 81.48%` ⇒ **81.5%**。**O1 60 → 61**。

已同步的位置（实测逐条找齐，8 处）：
1. as-built §三.2 汇总表 ⇒ 加「2026-12-09，+ #17 🟡→✅」行
2. as-built §三.2 矩阵 **#17 行** ⇒ 🟡 → ✅ + 落地说明
3. as-built §二 的诚实边界注记 ⇒ 加 2026-12-09 更新（点名 #17 已闭合 + 新数字）
4. as-built §四.1 缺口表 **#17 行** ⇒ **移出**缺口表
5. as-built §二.5 的「✅ 已关闭」注记 ⇒ 补「#17 的第二半」行
6. gap-review §二.3 的 **#17 行** ⇒ 标 ✅ **并订正原描述的规模错误**
7. `docs/active-status.md` 的覆盖率行 ⇒ 加 2026-12-09 更新（66.0/81 = 81.5% / O1 61）
8. 交接文档 ⇒ D 段整段重写（订正规模估计）+ §一 门禁数字 + §五 启动提示词 + A/B/C 状态标记

⚠️ **不动** as-built 的**历史口径行**（`726` / `986` / `994` / `1007` / `1021` / `1036` / `1055`）
⇒ 那些是当时的快照，改它们就是**改写历史**。

### Phase 7 — critic 增量评审（2026-12-09，第 1 轮）
**结论**：`REJECT` / `mergeable: no` / `scope_exceeded: false` / **2 BLOCKER** + 3 SHOULD_FIX + 3 NITS。

critic 独立复核过的面：`llm_types.h` 的 `GenerationRequest` 默认构造、`cloud_adapter.cpp` 的
`effective` 覆盖字段、`grep 'config_\.thinking_level'` 全仓读点、`model_catalog.h` 的
include 集合、`TurnRequest` 的全部 3 处构造点、`sizeof`/`static_assert`/`memcpy`/序列化假设（**干净**）。

**2 条 BLOCKER —— 当批全闭**：

| # | finding | 处置 |
|---|---|---|
| **B1** | **被本 change 自己的 design D4.1 推翻的前提，仍写进了 3 处产物**，其中 `illm_turn.h`（**PDK contract 头，已发布到独立仓**）写着「空 = 沿用 provider 侧配置（`llm_config.json`）」⇒ 外部插件作者会据此以为「不设也会继承配置」⇒ **把错误契约冻进公开 API**。另两处：`turn_provider_adapter.cpp` 的 `MUST` 注释、`agent_harness.h` 的「取消 ⇒ 回到 provider 侧配置」 | **三处全部改写**（critic 的最小修法）：① `illm_turn.h` ⇒ 「空 = **不请求**；⚠️ 空 ≠「沿用 provider 侧配置」—— 本仓 provider 侧**没有** thinking_level 的配置路径（`config_.thinking_level` 零读点、`llm_config.json` 无该键）」；② `turn_provider_adapter.cpp` ⇒ 换成 design D4.2 的两条真理由（**本条在 critic 评审期间我已先改**，critic 读到的是改前的版本）；③ `agent_harness.h` ⇒ 删掉「回到 provider 侧配置」的理由，改成「`nullopt` = 不请求任何思考字段」+ 说明宿主侧无「查询当前生效级别」的来源 |
| **B2** | `spec.md` 的 Scenario「设置值 MUST 覆盖既有配置值」**GIVEN 不可构造** ⇒ 判据可被平凡满足 ⇒ 归档后主 spec 会留下一条描述**不存在机制**的 Requirement | **删除该 Scenario**（其语义已被「运行期设置对下一轮请求生效」覆盖）+ **删除**对应的重言式 SECTION（`test_llm_tool_protocol.cpp`，SHOULD_FIX #1 同源） |

**3 条 SHOULD_FIX —— 当批全处置**：

| # | finding | 处置 |
|---|---|---|
| S1 | 同 B2：那个 SECTION 是重言式 | **删除**（并留注释说明「为什么没有这条用例」+ 指向 critic 的实测） |
| S2 | `agent_harness.h` 的 `optional`（提供「取消」）与公开入口的裸值（不提供）之不对称，其理由建立在被推翻的前提上 | 理由**重写**（不再引用「provider 侧配置」）；`optional` 签名**保留**（前向兼容） |
| S3 | `spec.md` 的「请求内容 MUST 逐字节不变」无 body 级守卫 | 措辞**收窄**为**结构保证**：`level_requested == false` ⇒ 跳过全部 thinking 分支 ⇒ `apply_request_options` 不写任何思考键 |

**3 条 NITS —— 当批全处置**：

| # | finding | 处置 |
|---|---|---|
| N1 | `illm_turn.h:32-34` 的「用 optional 而非裸值」理由**成立** | 只改 `:35` 那分句，**不**动 `:32-34` ✓ |
| N2 | `off` 与「未设置」在 provider 侧等价，但 entry 可区分 | spec 补一条 Scenario：「`off` 与未设置在 provider 侧等价，但在会话记录里可区分」 |
| N3 | 删除 SECTION 3 后 `provider.canned.text = "x"` 与 `probe` 成为死代码 | 随 SECTION 一并删除 ✓ |

**critic 的验证建议 —— 全部实跑**：

| # | 建议 | 实测 |
|---|---|---|
| 1 | B1 修完后重跑 PDK 同步 + 独立仓复验 | ✅ 已跑（见 Phase 6 实测）；独立仓 `grep -n 'llm_config.json' include/agenticdsl/contract/illm_turn.h` = **0 命中** ✓ |
| 2 | 独立复核「`llm_config.json` 确无该键」 | ✅ `grep -rn 'thinking_level' --include=*.json .` = **0 命中** ✓ |
| 3 | 删 Requirement 后重跑 `openspec validate --strict` | ✅ valid |
| 4 | **把适配器改成无条件赋值 ⇒ 测试应当仍全绿**（B2 的实跑确认） | ✅ **实测全绿**（163 断言 / 17 例）⇒ 确认该写法无判别力 ⇒ 佐证 B2 的「重言式」判定；已还原（残留 grep = 0） |
| 5 | 门禁复跑 | ✅ 见下方 Phase 4（改后复测） |

### Phase 4b — critic 处置后的门禁复测（实测）

| 项 | 实测 |
|---|---|
| 根 scope `-LE must_realllm -j2 -E test_skill_interpreter` | **340/340**（0 failed） |
| examples 子 scope `-LE must_realllm` | **51/51** |
| `tools/adr_lint.py` | ✓ |
| `tools/docs_drift_audit.py` | **0 DRIFT 0 WARNING** |
| `tools/gen-improvement-index.py --check` | ✓（101 份） |
| `openspec validate --strict` | valid |

⚠️ 断言数变化：`test_llm_tool_protocol` 由 **166 → 163 断言**（删除了重言式 SECTION 的 3 个断言）⇒
**用例数不变**（17 例）⇒ ctest 计数仍 **340**。

### 「`off` vs 未设置」的语义核实（spec 新增 Scenario 的依据）

- `include/agenticdsl/contract/model_catalog.h:39` **逐字**：「⚠️ 只收窄**档位**，不收窄语义：
  `off` = 明确不下发；未设置（nullopt）同样不下发。」
- `src/common/llm/request_options.h:97-98`：`level_requested = level.has_value() && *level != ThinkingLevel::off;`
  ⇒ `off` 与 `nullopt` 在 provider 侧**同义**（都不请求）
- ⇒ 会话 entry 仍**可区分**二者（`"off"` vs 无该 entry）⇒ spec 的新 Scenario 成立。

### Phase 6 — PDK 双仓同步（实测）

- [x] **T6.1** 同步前独立仓**干净**：`git -C /workspace/main/hydraforge-pdk status --short` = **空**
- [x] **T6.2** `PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh`
      ⇒ 17/17 contract 头同步；独立仓自有内容（`extra_tests/` / `examples/`）保留
- [x] **T6.3** **`illm_turn.h` 发布副本与主仓逐字节一致**：`diff` = **无输出** ✓
- [x] **T6.4** 独立仓 standalone 构建 + `ctest` **3/3（31 断言）** + 2 个 examples 全过
      ⇒ 证明新加的 `#include "agenticdsl/contract/model_catalog.h"` 在独立仓可解析
      （`model_catalog.h` 本来就在 17 头里）；commit `42e28eb` **已 push**
      （`e88e402..42e28eb  main -> main`）；发布 commit **只含 1 个文件**
      （`include/agenticdsl/contract/illm_turn.h`，+9）⇒ 没有夹带
- [x] **T6.5（critic B1 修复后重跑）**：B1 改了 `illm_turn.h` 的契约陈述 ⇒ **必须再同步一次**
      ⇒ 独立仓 commit `8eb9775` **已 push**（`42e28eb..8eb9775  main -> main`）；
      独立仓 standalone 构建 + `ctest` **3/3** + 2 个 examples 全过；
      发布副本与主仓 **逐字节一致**；
      **critic 的字面检查复跑**：`grep -c 'llm_config.json'` ⇒ 独立仓 **0** / 主仓 **0**
      ⇒ 被推翻的「沿用 provider 侧配置」措辞**已彻底清除**（含 contract 头）

⚠️ **实施期订正（本文初稿的错误）**：初稿称「`illm_turn.h` 与 `chat_session.h`
**都在** `PDK_CONTRACT_DEPS`」⇒ **实测错误**：`PDK_CONTRACT_DEPS` 的 17 头里
**没有** `chat_session.h`（它是那 10 个依赖头的**来源**，不是被发布物）
⇒ `AgentConfig` 的改动**不会**到达独立仓。
⇒ **同步的必要性不变**（`illm_turn.h` 确实在 17 头里且确实被本 change 改了），
只是「受影响的头」的清单变窄。**教训**：说「X 在某个列表里」之前必须**打开那个列表数一遍**
（AGENTS.md 模式：不要凭记忆）。

### Phase 7b — critic 第 2 轮（复审）**不可用** ⇒ 降级自检

**调用结果**：`Model unavailable: commandcode/minimax/minimax-m4` ——
这是**调用失败**，**不是**评审结论。按纪律（审查调用失败不重试、不换模型）：
**不重试、不换模型**，走内置自检降级，并在响应首行注明。

⇒ **本 change 只有 critic 第 1 轮（REJECT）的正式结论**；
「B1/B2 已闭合」是**我（实施者）的自检结论**，**不是** critic 的判定。
**不得**声称「已获 critic 通过」。

#### B1 闭合自检（逐条取证）

| 判据 | 命令 | 结果 |
|---|---|---|
| 被推翻的机制陈述是否**断言式**残留 | `grep -n "沿用 provider 侧配置\|回到 provider 侧配置\|默认继承"` 于 4 个产物 | `illm_turn.h:36` / `agent_harness.h:144` **各 1 命中**，但两者都是**否认句**（`空 ≠ 「沿用…」` / `这**不是**「回到…」`）；`turn_provider_adapter.cpp` = 0；`chat_session.h` = 0 ⇒ **无断言式残留** |
| 公开契约头是否还提配置文件 | `grep -c 'llm_config.json' include/agenticdsl/contract/illm_turn.h` | **0**（主仓 + 独立仓均 0） |
| 契约陈述与实际机制是否一致 | 人工复核注释正文 | `req.params` 局部默认构造（`GenerationRequest() = default`）+ provider 侧零读点 ⇒ 注释现在说的正是这个 ✓ |

#### B2 闭合自检（逐条取证）

| 判据 | 结果 |
|---|---|
| 不可构造的 Scenario 是否已删 | `grep -c "覆盖既有配置值\|provider 侧已有配置指定的思考级别"` = **0** ✓ |
| 剩余 Scenario 是否每条都可构造 | 9 条，逐条落点见下方「Scenario → 用例」表 ✓ |
| 重言式 SECTION 及死代码是否已删 | `grep -c "覆盖 provider 侧配置里的既有值\|GenerationRequest probe"` = **0** ✓ |

#### Scenario → 用例落点（可构造性）

| Scenario（spec.md 行） | 落点 | 实跑结果 |
|---|---|---|
| 运行期设置对下一轮请求生效（:10） | `test_llm_tool_protocol.cpp:557` + `test_pdk_chat_session_compaction.cpp:335` | 全绿 |
| 未设置时不携带级别（:17） | `test_llm_tool_protocol.cpp`（未设置分支） | 全绿 |
| 变更落 entry 且载荷可读（:32） | `test_pdk_chat_session_compaction.cpp:346-347`（`meta["thinking_level"] == "medium"`） | 全绿 |
| 无会话存储时只改内存（:39） | `chat_session.cpp:2014` `return false` 分支（级别已生效） | 结构保证 |
| 不进上下文（:52） | `test_session_compaction_entries.cpp:369` | 全绿 |
| 已知类型不产生告警（:58） | 同上（`thinking_level` 已登记进投影已知类型表） | 全绿 |
| 不被支持的级别由 provider 侧拒绝（:69） | **结构保证**：`ChatSession::set_thinking_level`（`chat_session.cpp:2009-2019`）**零校验**；`grep -rn "thinking_levels\|supports_thinking\|is_supported"` 于 `pdk/chat_session/src/` + `chat_session.h` = **0 命中** ⇒ 宿主确实不做校验；provider 侧拒绝属 #45 既有语义 | ✓ |
| `off` 与「未设置」在 provider 侧等价、entry 可区分（:76） | `model_catalog.h:39` 逐字「`off` = 明确不下发；未设置同样不下发」+ `request_options.h:97-98` `level_requested = has_value && != off` | 结构保证 |
| 摘要请求也带该级别（:89） | `chat_session.cpp` 2 处摘要 `TurnRequest`（design D5） | 结构保证 |

⚠️ **4 条落在「结构保证」而非用例断言上** —— 这是**如实**记录，不是「都覆盖了」：
它们有代码/契约层的可判定依据，但**没有**能区分「实现正确」与「实现错误」的运行时断言。

#### 验收 1–5 步（builder 内建自检）

| 步 | 取证 | 结果 |
|---|---|---|
| ① 编译/静态检查 | `cmake --build build-test -j4` | **0 error** |
| ②③ 单元 + 集成 | `test_llm_tool_protocol` **163 断言/17 例** / `test_pdk_chat_session_compaction` **93/15** / `test_session_compaction_entries` **61/19** | 三者全绿 |
| ④ 边界与错误路径 | 上表 9 条 Scenario 逐条落点 | 5 条有运行时断言，4 条为结构保证（已注明） |
| ⑤ 遗留清扫 | TODO/FIXME/XXX/HACK/`std::cerr`/`printf` 扫描 11 个触及文件 + `SKIP(` 扫描 3 个测试文件 | 4 处命中**全部为存量**（`git diff` 的 `+` 行里 = 0）；`SKIP(` = **0** |
| 全量门禁 | `ctest -LE must_realllm -j2 -E test_skill_interpreter` / examples 子 scope | **340/340** + **51/51** |
| 4 项 lint | `adr_lint` / `docs_drift_audit` / `gen-improvement-index --check` / `openspec validate --strict` | 全绿（0 DRIFT 0 WARNING / 101 份 / valid） |
