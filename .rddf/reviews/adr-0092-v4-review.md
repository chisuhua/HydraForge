# ADR-0092 v4 审稿留痕（2026-12-08）

- **对象**：`docs/adr/adr-0092-external-tool-security-defaults.md` 的 v4 增补（新增 §D6 + 状态订正）
- **配套**：`docs/architecture/2026-12-08-adr-0092-group-b-implementation-disposition.md`
- **审查链**：oracle（第 1 位）→ critic（第 2 位）

## 第 1 轮 oracle（先行，`ses_dab9e36d8ffe5Gh5r1YZuB9i0O`）

**判定：REJECT**（缺陷全为文本级 + 一处判据方向错误；一轮修订可转 APPROVE）

### 缺陷（4 处实质，全部采纳并修正）

| # | 缺陷 | 处置 |
|---|---|---|
| 1 | **row「需审批即拒」与放行格互斥**：初稿有「`requires_approval_in_agent == true ⇒ 拒绝`」，而内置 `web_search`/`get_weather`/`calculate` 是 `ApprovalPolicy{true,true,false,false}` ⇒ 会被该行拒；它们正是「不能一律拒绝」的论证依据 ⇒ 初稿在使用效果上等同选项 G（一律拒绝），与「不一刀切」自相矛盾 | **删除该行**。改为对齐 `can_skip`：`approval_handler.cpp:46-53` 的判定顺序是**先 `can_skip`、后 `requires_approval`**，而 `agent_mode_policy.cpp:19-20` 的 `can_skip = (ReadOnly && !force)` ⇒ 有策略路径上 `ReadOnly + agent=true` 本来就被跳过。D6 row 4 与该结论同宽 |
| 2 | **漏 `exposure == kModelOnly`**：一个有策略路径必拦的组合（`coordinator_backend.cpp:49/56` 无视 category 强制审批）会在无策略路径被放行 | 新增拒绝格 row 3 |
| 3 | **判据表不闭合**：`registry.cpp:125` 的 `dangerous` 集合是 `Execute|Network|StateModify`，**不含 `WriteFile`** ⇒ `WriteFile` 工具可合法注册成全 false，落在三行拒绝之外 | 新增 row 5 **默认拒绝兜底**（含 `kHidden` 与未知 category） |
| 4 | **回归取证指错对象**：初稿用 `test_no_llm`/`test_basic`/`test_scheduler` 当证据，但它们经 `DSLEngine` ⇒ 恒有 `ApprovalHandler`（`engine.cpp:110/463`），**不受**无策略分支影响 | 证据改指**直接构造执行器**的 `test_executor.cpp:52` 等；裁定文档 §2.2 加「取证对象订正」段 + 可达性说明 |

### 其余建议（全部采纳）

| # | 建议 | 处置 |
|---|---|---|
| 5 | 明确指名两个标志（4 个布尔里「两审批标志」无定义） | 已重写为闭合表，不再用「两审批标志」措辞 |
| 6 | 放行格样本要先验证存在 | 裁定文档点名内置 `web_search`/`calculate` 可作样本；B7 加「无样本 ⇒ 回来重审 D6」 |
| 7 | D5 回滚行触发条件不可发生（「domain 名单」不存在） | 改为「出现不可信来源但不带 `mcp:` 前缀的工具」 |
| 8 | 成本 7 应升级为「已知自签注册面」 | 已升级，点名三条注册面（宿主 / PDK `pdk_register_tools` / `IExtensionRegistry::register_extension_tool`），并把「自述字段只由可信方写」写成 D6 的**显式前提** |
| 9 | 状态行拆两个签批时点 + dual-review 留痕 | 已拆（12-07 / 12-08），本文件即留痕 |
| 10 | D6 只回答「要不要问人」，不回答 layer/schema/审计 | 已加范围限定段，引 `adr-0073-tool-json-schema-contract.md:167` |
| 11 | `ToolMetadata::category` 无默认初始化（`execution_policy.h:87`） | 登记在裁定文档 §四，实施 B1/B7 时顺带加 fail-safe 默认 |
| 12 | stream 分支缺 `kHidden` 闸口（`node_executor.cpp:267-276`） | 登记在裁定文档 §四；D6 明确不把 `kHidden` 归入放行格 |

### oracle 的五个直接回答（要点）

1. **安全吗**：概念上安全（放行格 ⊆ `can_skip`），但初稿文本不安全（漏 `kModelOnly`、漏 `WriteFile` 兜底）——已修。
2. **与 D2 冲突吗**：不冲突。D6 只用 `domain`（D1 已裁的来源判据）+ `approval`；**不碰 `exposure`**（只作为「必须拒绝」的排除项，不承担「要不要问人」语义）。
3. **「按来源分级」该否决吗**：不该。选项 B 否决的是**不可信方自签**（server 注解）；`mcp:` 前缀由宿主代码写入 ⇒ 边界成立——**但仅在 MCP/宿主两条注册面**，`register_extension_tool` 上失效 ⇒ 已写成前提。
4. **成本 7 要更强烈吗**：要——已改为「已存在自签面」，并把「来源证明 / 非宿主来源一律拒绝」列为 4.x 前置条件。
5. **修订形态**：恰当（有 ADR-0089 v1.3/v1.4 先例）；但要补拆签批时点 + dual-review 留痕 + 依赖方向声明——均已补。

### oracle 排除的替代方案

- **G′（字面一律拒绝 + 给直接构造执行器的测试注入 auto-approve handler）**：oracle 指出这是 D6 必须击败的对手（零新增判据、实现 1 行，代价 ~5 个测试文件构造改动）。**本 ADR 选择 D6 的理由**：用户裁定「内置 ReadOnly 放行」；且 G′ 会把「测试里自动放行」固化进测试夹具，掩盖「宿主忘了接策略」这一真实缺陷类别。此取舍已写进选项表（G 行）。
- 保留「需审批即拒」+ 改所有内部工具 approval：否（改注册表语义迁就新规则，削弱 fail-safe 默认）。
- 用 `exposure` 承担审批判据：否（D2 明令禁止）。
- 要求 `read_only == true` 才放行：否（annotation 默认 false ⇒ `web_search`/`calculate` 全拒，回归面更大）。
- 新建 ADR：否（与「一文档一决策」冲突，且 D6 依赖 D1 的 `mcp:` 判据）。
- engine 级开关：否。

## 第 2 轮 critic（第 2 位审查者，`ses_dab8ca114ffe7woItXRqutnCs3`）

**判定：REJECT** ｜ `mergeable: no` ｜ `scope_exceeded: false`

### BLOCKER（1，**本次增量引入**，已修）

**组 B 状态口径三处自相矛盾**：文档抬头 `:12` 仍写「组 B 是 4.3/4.4 的验收面（**今天全部不成立**）」，
但同一文档已把 **B4/B5 标 `[x] ✅`**、B3 写「已过期」却未勾、`:25` 写 4.3「已归档」。
⇒ 实施方无法判断；B4/B5 是 **D4 的两条安全前提**，被读成"待做"会导致重做或误判保护不存在。

**处置**：抬头改为「**B3/B4/B5 已于 2026-12-08 成立**；**B1/B2/B6/B7 仍未成立**」；B3 勾选为 `[x]`。

### SHOULD_FIX（5，全部处置）

| # | 问题 | 处置 |
|---|---|---|
| S1 | 选项表 G 行的破坏面例子仍是 `test_no_llm`/`test_basic`/`test_scheduler`（经 `DSLEngine` ⇒ 恒有 `ApprovalHandler`，不受影响）—— oracle 缺陷 #4 的同一错误漏扫了第二遍 | G 行改指 `test_executor.cpp:52` / `test_stream_runtime.cpp` / `test_engine_bus_integration.cpp`，并加「经 `DSLEngine` 的用例不受影响」的澄清 |
| S2 | D6 与 D1.1 / D3 的边界缺显式交叉引用 ⇒ 实施方可能落成「`node_executor` 里第三套审批判据」或误读为「解冻 #5/#6 spec 降级」 | §D6 加两段：① 本表 MUST 落地为**默认 `IExecutionPolicy`（fail-closed）或逐格等价形式**，不得成第三处判据；② D6 **不解冻** D3 的路径限定（D6 管「没人可问」，D3 管「审批门生效」，不是同一命题） |
| S3 | row 4 的「同宽」没限定档位；`PlanModePolicy::should_execute` 恒 `false` ⇒ plan 档下 ReadOnly 是**拒绝**，结论在该档不成立 | 加档位限定：agent 档同宽 ✓ / yolo 档更严 / **plan 档更宽松（已知代价，因为无策略路径没有 mode 概念）** |
| S4 | D6 前提只写了「字段由谁写」，没写「字段是否写全」：`ToolMetadata::category` 无默认初始化（`execution_policy.h:87`）⇒ 可能读未定义内存做安全判定 | 升为 **MUST**：① `ToolCategory` 加 fail-safe 默认（取非 `ReadOnly`，落 row 5）；② 注册面 MUST 拒绝/补齐未初始化的 `category` |
| S5 | 选项表没评估更窄的 allowlist 变体（可信 `domain` 白名单） | 新增 J 行并说明为何选 denylist（打不断自造 domain 的测试/嵌入方；用「自述字段只由可信方写」前提兜底）+ 前提失守的收紧动作 |

### NITS（3，全部处置）

| # | 内容 | 处置 |
|---|---|---|
| N1 | 可达性漏第三类宿主（直接用调度器） | 补 `topo_scheduler.h:42` 默认 `nullptr` + `:38` 非空才注入 |
| N2 | A5/A6 错排在组 B 段内；「v3 的 B7」与 v4 新增 B7 同名易混 | 加「组 A｜当前成立」标题把 A5/A6 归回；旧项改名 **v3-B7（已解除）** 并注明与 v4-B7 无关 |
| N3 | `approval_handler.h:48-49` 注释顺序与实现相反 | 登记到裁定文档 §四，B7 实施时顺手订正 |

### critic 的验证建议（供后续 change 使用）

- **D6 闭合性实跑**：`{ReadOnly, WriteFile, Execute, Network, StateModify, 未初始化}` ×
  `{kDirect,kDeferred,kHidden,kModelOnly}` × `{force=T/F}` × `{domain=builtin, mcp:x, 空}` 笛卡尔断言，
  逐格比对「有策略（Agent）」vs「无策略（D6）」，**断言不存在「无策略放行 / 有策略拒绝」的格**。
- **零回归基线**：`ctest -R 'test_executor|test_stream_runtime|test_engine_bus_integration|test_dsl_engine_ctx_bridge|test_node_executor_empty_response|test_yield_node|test_t1_t7_integration_chain|test_generate_subgraph_callback'`。
- **负向对照**：把某直接构造用例的工具改 `WriteFile` ⇒ 应红；改 `domain=mcp:x` ⇒ 应红。
- **未初始化盘点**：`grep -rn "ToolMetadata meta;" src examples tests`，已知 `fork_command.cpp:31` 未填。

> ⚠️ critic 的一处**事实细节有误**（已在裁定文档注明）：它称 `test_basic.cpp` 被注释、不参与构建；
> 实际 `tests/CMakeLists.txt:296` 是 `file(GLOB test_*.cpp)`（被注释的是下面那段显式列表），
> `build-test/tests/CTestTestfile.cmake` 含 `test_basic` ⇒ 它在跑。但其**结论仍成立**
> （经 `DSLEngine` ⇒ 恒有 `ApprovalHandler` ⇒ 不受该分支影响）。

## 落盘时点

ADR `Status` 仍为 **✅ Approved**（D1/D2/D3 于 2026-12-07 由作者签批；D6 于 2026-12-08
由作者签批）。两轮审查均已完成、BLOCKER 全闭 ⇒ 满足「ADR 完成的标志」。

## 第 3 轮 critic（复审，只验闭合，`ses_dab7ab4f7ffeUKUtinz5E2Ob5F`）

**判定：APPROVE_WITH_CONDITIONS** ｜ `mergeable: yes` ｜ `scope_exceeded: false` ｜ **0 BLOCKER**

- **上轮 BLOCKER 闭合**：抬头 / B3–B5 checkbox / 元数据「已归档」/ §附.3 四处口径已一致；
  未把「已成立」外推到 B1/B2。
- **本轮新 diff 未引入新 BLOCKER**。
- **4 条 SHOULD_FIX（当批全处置）**：

| # | 问题 | 处置 |
|---|---|---|
| S1 | §附.3 仍写「B4/B5 标 ✅」，漏本轮新勾的 B3 | 改为「**B3/B4/B5 标 ✅**」 |
| S2 | 出现两个同名 `### 组 A`（A5/A6 夹在组 B 之后） | 把 A5/A6 并入 A1–A4 之后，删掉第二个标题；`grep -c '^### 组 A'` = **1** |
| S3 | B6 记账不一致（抬头说「未成立」，裁定文档说「部分/未核」，元数据漏列 B6） | 抬头改「**B6 部分/未核**」；B6 条目加「本轮未核」注；元数据改「B1/B2/B6/B7 待新 change」 |
| S4 | D6 的两条 MUST（`ToolCategory` fail-safe + 注册面补齐）未映射到 Verification | B7 增一条「覆盖 D6 的两条 MUST」；裁定文档该行措辞由「建议」升为 **MUST** |

- **NITS 2 条（已处置）**：§附.1 的「v3 的 B7」统一为「**v3-B7（已解除）**」；
  组 B 抬头改「原 4.3/4.4 的验收面；剩余项待**新 change**」。
- **critic 的事实订正**：确认 `tests/CMakeLists.txt:296` 是 `file(GLOB ...)`、`test_basic` 确实在跑
  （我上轮对 critic 的订正成立）。

### 复审后补做的实跑（critic 验证建议第 1 条）

| 命令 | 结果 |
|---|---|
| `ctest --test-dir build-test -R test_approval_transport` | **1/1 PASS** |
| `ctest --test-dir build-test/examples/pdk_chat_demo/tests -R test_yolo_turn_loop_e2e` | **1/1 PASS** |
| `python3 tools/adr_lint.py`（复审后终态） | ✓ |
| `python3 tools/docs_drift_audit.py` | 0 DRIFT / 0 WARNING |

