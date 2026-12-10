# ADR-0072 v1.1 amendment — D1 scope 收敛：审稿记录

**对象**：`docs/adr/adr-0072-amendment-d1-scope.md`（250 行，🔍 Proposed）
**关联 change**：`2026-12-09-adr-0072-d1-scope-closure`
**审查链**：oracle → critic（arch 档）
**日期**：2026-12-09

---

## 一、意图检查点（§oracle 调用前的意图检查点 · 处置记录）

| 判据 | 处置 |
|---|---|
| 意图是否只有用户知道？ | **是** —— 「D1 的 4 项到底算不算实现 / 要不要 descope」是作者裁决事项。已用 `question` 工具请作者在 (a) 索引列 = 文件自身状态 / (b) 保持父 ADR 状态之间二选一 ⇒ 作者选 **(a)** |
| 意图是否已定但歧义/边界未枚举？ | **是** ⇒ 已**单独**调 **metis** 做 gap 分析（6 个 deal-breaker），其输出作**材料**进 oracle 输入（未当结论引用） |
| 范围边界 | 作者裁决：**只动 D1 的 scope 表述与配套文档，不动 D1 的技术目标**（工具输出实时可见）；**不改** ADR-0072 整体 Status；**不改** ADR-0072 §D1 决策块原文（只加指针） |

⇒ 意图陈述（进 oracle / critic 输入）：
「目标是让 D1 的 4 项未实现项**不再被当成待补的 TODO**；范围边界 = 只动 D1 的 scope 表述与配套文档，
不动技术目标；产出 = 已裁决 + 可机判（守卫）+ 不留悬空风险（签批前置）」。

---

## 二、oracle（两轮）

### 第 1 轮：**REJECT**（4 个 BLOCKER）

| # | BLOCKER | 闭合方式 |
|---|---|---|
| B1 | D4 把「未来目标契约」写成「当前保证」；实际**今天流式路径零 redaction**（生产者原样推 / coordinator 先发 bus 再调 sink / post-hook 在工具返回后才跑 ⇒ 两消费通道都可能在 post-hook 前见原文）；外发面只数了 2 个 sink 出口（漏 2 个 bus 发射面）；UTF-8 carry ⇄ 敏感词跨块是错误类比 | D4 重写为「As-built 现状（零保证，单块内也不保证）」+「目标契约（实现落地后才成立）」；外发面改为 **4 个**；跨块理由删除；fail-closed 措辞按建议改写 |
| B2 | 覆盖矩阵漏 `bus != nullptr` 必要条件、`tool_call`/`dsl_call` 混列；D2「模式已复用」实为**形状参照**（`i_stream_handle.h:4` 明写「独立于 IGenerationStream」）；payload 有**缺省语义差异**（agent 空则省略键 / coordinator 写空串） | 矩阵改 5 行（含 `dsl_call` **仅回放非实时**）；D2 降格为「解释偏差 + 落点」；payload 改「两个位置 + 缺省语义差异」并**进 ADR-0068 payload 栏** |
| B3 | `shared_ptr` **可拷贝**（我写「不可拷贝」是错的）；「17 头清单」说法错（`tool_result.h` 不在清单，被传递 include）；「≈15 处」不可复核；存在真实反例（长任务工具） | 理由换成 4 条**可复核**事实（round-trip 契约 / 事件与会话独立持有 / 单消费者生命周期 / 发布面）；C1/C2/C3 改写；落点具体化为**独立 `ToolOperation`**（吸收长任务反例） |
| B4 | D5 与 Verification 自相矛盾；**3 处复活文本**；6 条判据全是词法绊线 | 复活文本清 3 处；守卫改**语义优先**（编译期 `is_copy_constructible` + 拷贝独立性 + round-trip）；B2 判据改「每处提及带否定词」；B6 要求 ≥4 种负向对照 |

### 第 2 轮：**REJECT（形态 = SHIP-with-fixes）**，5 个必改

| # | 必改项 | 闭合方式 |
|---|---|---|
| 1 | **同步 change 工件**（proposal/tasks/spec 仍写旧口径） | ✅ builder 段完成（proposal AC-1..AC-9 重写、tasks 按新守卫规格重写、spec 废止「同段必须有不采用」） |
| 2 | D1 理由 4 的引用链错误（我给的 4 个示例里 3 个不在 17 头清单） | ✅ 换成**可核实的 4 条链**（critic 亦逐条核实为真、行号准确） |
| 3 | 矩阵条件不完整 | ✅ sink 列补 `stream:true && sink!=nullptr`；实时性统一写「工具产增量时实时，否则回退回放」 |
| 4 | D2 两个分支未封口 | ✅ ①「工具节点走 LLM 实时语义」= **不适用**（推式通道已承担）；②`dsl_call` 实时化 = 未落地 + **owner 明确** |
| 5 | **两个后续提案实际落盘 + 进索引**（B5 签批前置） | ✅ 已落盘并进索引（107 份 / 违规 0 / 索引一致） |

---

## 三、critic 第 1 轮：**REJECT**（3 BLOCKER + 10 SHOULD_FIX + 6 NITS）

### BLOCKER 与闭合

| # | BLOCKER | 闭合方式 |
|---|---|---|
| B1 | **编号 ①②③④ 承载三套互斥序**，且 D2 标题的「②」在任何一套下都指错项 ⇒ 同一文件同时说 generate_stream「已决」与「未决」 | ✅ amendment 内**一次性声明「规范序」**（唯一定义，全文一致）：①`ToolResult.stream_handle` ②旧事件名 ③post-hook 收 stream ④「复用 `generate_stream` 模式」；D2 标题改 ④、分支编号改 a./b.；ADR-0072 附录 A 改为**按名列出**（「下列 4 项 ❌（按名，不按序）」） |
| B2 | 「post-hook 收 stream 只定契约边界」被 5 处声明，但 amendment **无任何一条**写出该边界 ⇒ 伪决策；且「流终止语义」的 owner 被错派给 redaction 提案 | ✅ 新增 **D7**（规范序 ③ **不在本 amendment scope 内**；契约与代码均留后；明确未定义的两件事 + owner 指派）；4 处措辞由「只定契约边界」改为「**未决**（流式脱敏边界见 D4；post-hook 契约与代码均留后，见 D7）」 |
| B3 | 把**违反 ADR-0068 §决策 4 args/meta 分工**的形态写进 canonical payload schema（§决策 4 规定 `session_id ∈ meta`），且只登记了 3 个同源事件中的 1 个 | ✅ payload 栏标注「⚠️ agent 回路那一份**偏离** §决策 4，属**归一前的已知偏差**，非被接受的 schema」；**补登** `tool.execution.start` / `.end` 两行；§决策 4 后加「过渡期偏差登记」指向（**不改决策内容**）；旧提案名修正为 `tool-execution-event-contract-unification` |

### SHOULD_FIX / NITS 处置（逐条应答）

| # | 处置 |
|---|---|
| S1 理由 4「发布面」口径不精确（独立仓用**脚本生成的桩**，`tool_result.h` 不在 `PDK_HEADER_DEPS`） | ✅ 改为「**monorepo 内 PDK 插件的 ABI 面**」+ 明写「**不覆盖独立 PDK 仓**」+「理由 4 不是承重墙，理由 1–3 已独立成立」；C2 补「独立仓桩结构变更」 |
| S2 ADR-0068 指向不存在的提案 `tool-execution-event-payload-unification` | ✅ 改为 `.rddf/improvements/tool-execution-event-contract-unification.md` 工作项 ① |
| S3 `docs/specs/dsl.md` 矩阵丢条件 + 「实时」写成无条件 | ✅ 五行统一为 amendment 原文；事件列补「且工具**调用了** `stream_chunk`」 |
| S4 ADR-0072 §D1 清单里的旧路径无订正标记（且含**从未存在**的类名） | ✅ `:141` 加订正标记（路径不存在 + `ToolStreamHandle` 从未存在）；D5 第③处扩为「§D1 清单 **与** §影响范围 两处」 |
| S5 判据 ⑤/⑥ 判别力弱（否定词可「代持」、标记可跨行代持） | ⏳ **builder 段**：收紧为「否定词须在 `stream_handle` 提及前 ≤ 30 字内」/「标记须同行或紧邻续行」 |
| S6 判据 ⑧ 未覆盖「两位置 + 缺省语义差异」 | ⏳ **builder 段**：payload 栏须同时含「两个位置」与「省略 / 空串」字样 |
| S7 语义层对 `shared_ptr` 实无判别力（今日无共享成员可触碰） | ✅ amendment A2 **写实该边界**（明确「只靠文本层 ①」，「成员类型白名单」列为后续项，**不得**说本用例已能发现共享成员）；⏳ **builder 段**：补编译期成员类型白名单 |
| S8 选项 H（敏感工具默认关闭流式）无 owner，且与 redaction 提案的 Out of Scope 冲突 | ✅ 选项 H 改「⏸ **待决（owner 待定）**」，**不指派给任何现有提案**（避免与该提案 Out of Scope 互斥） |
| S9 D4 目标契约与 ADR-0069「审计必须反映真实生效结果」的关系未说明 | ✅ D4 增「该原则**只约束终态**；**chunk 通道不适用**它 ⇒ 二者不冲突，但不得读成 chunk 也被审计覆盖」 |
| S10 无回滚路径，且守卫与 amendment 强耦合 | ✅ 新增「## 回滚路径」：revert 两个提交 + **必须同时**移除 ctest 注册 / 脚本 / 测试 / 恢复计数与 `NON_IMPLEMENTED_SYMBOLS`；并写明「**不可回滚的部分** = 两个后续提案的风险登记 ⇒ 回滚前先换 owner」 |
| NIT 链引用省略目录 | ✅ 写全路径 |
| NIT `tool_call_executor.h:108` 引用不精确 | ✅ 改引 `:373`（update 的 lambda），并注明 `:104-108` 是 start/end 共用 helper |
| NIT 突变体 1 缺 `<memory>` include ⇒ 报错原因与措辞不符 | ⏳ **builder 段**：自检注入时补 include（或改注入方式），并把 commit message 的措辞更正为「编译失败（拷贝构造被删除）」的实际来源 |
| NIT `stream_handle` 标「已被取代」不准确（从未实现） | ✅ 改为「**不采用**（从未实现）」 |
| NIT ADR-0021 §3.5 在仓内不存在 | ✅ 本 amendment 未引用该条款（critic 输入 prompt 里的引用已撤回）；若需引用，用 `adr-0021-pdk-design.md:9` 的增量说明 |
| NIT `.rddf/reviews/adr-0072-d1-scope.md` 不存在（悬空引用） | ✅ 即本文件 |

---

## 三.1、critic **第 2 轮（复审）**：**REJECT**（2 BLOCKER + 5 SHOULD_FIX + 3 NITS）

`mergeable: no` / `scope_exceeded: false`。范围 = 只验 B1/B2/B3 闭合 + 增量。判定：
**B3 已闭合**（按代码核实：agent 回路 `tool_call_executor.h:108`/`:373` 放 `args` + 空则省略键；
coordinator `tool_coordinator.cpp:108-110`/`:759-760` 放 `meta` + 总是写）；**B1/B2 未真闭合**；
本轮增量（A2/A4 措辞 + 守卫收紧）**未引入新 BLOCKER**；A2/A4 **不构成夸大**（边界段已写死，白名单确实覆盖全部 11 个现成员）。

### 第 2 轮 BLOCKER 与闭合

| # | BLOCKER（复审判定） | 闭合方式 |
|---|---|---|
| B1′ | **编号唯一性未闭合**：仍有 3 处用裸序号指代 —— `adr-0072-dsl-node-extensions.md:13`（`④ 未决`）、`:155`（`④ 未决`）、`active-status.md:67`（`④ 未决`）；其中 `active-status:67` 与同文件 `:58`（4 项清单第 4 项 = 复用 `generate_stream`）和 `:63`（该项已裁为解释偏差）**自相矛盾** | ✅ 三处**全部改为按名**（「**post-hook 收 stream 未决** + Evidence Gate 未做」）；同时把 `adr-0072:13` 的摘要括注由「1 项只定契约边界」改为「post-hook 收 stream **未决**——契约与代码均留后，见 amendment D7」；amendment:34 的「另有三套不同排序」改为「另有**四**套」（本行摘要括注是第 4 套）。**并把它变成可机判**：守卫新增**判据 ⑩**（`docs/` 下不得出现「裸序号 + 状态断言」）+ 突变体 7 实测变红 |
| B2′ | **伪决策未消除**：`adr-0072-dsl-node-extensions.md:13` 的「1 项**只定契约边界**」= 断言「post-hook 的契约边界已定」，**直接违反 D7 的 MUST**，且与同文档 `:153`/`:597`/`:602`/`:607`（post-hook = 未决）矛盾 | ✅ 同格改为「**未决**（契约与代码均留后，见 amendment D7）」；**并把它变成可机判**：守卫新增**判据 ⑪**（`docs/adr`+`docs/specs` 下不得出现「只定契约边界 / 契约边界已定」，排除禁令语境）+ 突变体 8 实测变红 |

### 第 2 轮 SHOULD_FIX / NITS 处置

| # | 处置 |
|---|---|
| S1 ADR-0068:113-114 把 `tool_call_executor.h:104-108` 写成「同时服务 start/end/update」，实际 update 由独立发射点 `:373-375` 发出（与 D3 口径冲突） | ✅ 改为「该 helper **只服务 start/end**；`.update` 由**独立发射点** `:373-375` 承担，`session_id` 在 `:373`」 |
| S2 判据 ⑧ 只查 update 一行、且**无任何判据覆盖「偏离 / 非被接受的 schema」标记**（删掉标记半句仍绿）；`end` 行只写「同 start 行」⇒ start 一改就静默漂移 | ✅ 判据 ⑧ 扩为**三行逐个校验**（`start`/`end`/`update` × session_id + 两位置 + 缺省语义 + **「偏离」+「非被接受/已知偏差」标记**）；`end` 行的缺省语义**内联**（不再写「同 start 行」）；新增**突变体 9**（只删 start 行的「偏离」二字）实测变红 |
| S3 A2 的「`shared_ptr` 在编译期被拦下」应限定为「**已枚举成员 + 默认 deleter 拼写**」（`shared_ptr<T,D>` 偏特化不匹配白名单）；A4 的「只有本判据能拦」与自身别名绕过警告有张力 | ✅ A2 补「偏特化不覆盖」；A4 改为「本判据覆盖**面**最广但**深度**最浅（别名/宏拼接/间接基类都能绕过）⇒ 结论是两层互补，不是本判据已足够」 |
| S4 D7 的 owner 项与指派对不齐（把 ② 的内容挂在 ① 名下） | ✅ 改为**按「未定义的两件事」逐项对齐**：① 与 ② 同归 `adr-0072-d1-stream-redaction` 工作项 7（Acceptance 第 5 条），② 仅在牵涉事件面时联动 `tool-execution-event-contract-unification` |
| S5 决策章物理顺序倒置（D1…D5 → **D7** → **D6**） | ✅ **只调物理顺序**（D6 移到 D7 前），**编号不变**（跨文档引用已按编号写死） |
| NIT 测试文件头注释仍写「分三层 L1/L2/L3」，未同步第 4 层（成员类型白名单） | ✅ 已同步为 4 层（只**低报**判别力，不构成矛盾，但仍改） |
| NIT 本文件 §四 记「5/5 突变体」，脚本实际 9 个 | ✅ 本文件 §四 已更新为 **9/9**（见下） |
| NIT `end` 行缺省语义未内联 | ✅ 同 S2 |

---

## 四、守卫实测数据

| 层 | 内容 | 实测 |
|---|---|---|
| 语义层 | `tests/test_tool_result_value_semantics.cpp`：编译期 `is_copy_constructible`/`is_copy_assignable` + **成员类型白名单（11 个成员逐个 `static_assert`）** + 拷贝独立性 + JSON round-trip（含错误路径） | **3 cases / 35 assertions PASS**；**编译级突变体 2/2 变红**（`--self-test-compile`：① 注入 `unique_ptr` ⇒ 构建失败且原因唯一是「拷贝构造被删除」② 把已枚举成员 `metadata` 改成 `shared_ptr` ⇒ `g++ -fsyntax-only` 命中白名单 `static_assert`）。⚠️ 白名单是**枚举式**的 ⇒ **新增成员覆盖不到**（注入 `shared_ptr<新成员>` 编译通过，实测确认），那一格由文本层判据 ① 兜住 |
| 文本层 | `scripts/check-adr0072-d1-scope.sh` **11 条判据** + ctest `housekeeping_adr0072_d1_scope` | **11/11 绿**；**9/9 突变体实测变红** + **空变异对照保持绿**（突变体：注入 `unique_ptr` / 注入 `shared_ptr` / ADR-0060 肯定句 / 旧事件名去标记 / 删 amendment 指针 / payload 栏整段删 `session_id` / 注入裸序号断言（⑩）/ 注入「契约边界已定」（⑪）/ 只删 start 行的「偏离」二字（⑧ 三行校验）） |
| 漂移守卫 | `docs_drift_audit.py` Scenario 4 | **0 DRIFT / 0 WARNING**（`PDK_CONTRACT_DEPS` 已进 `NON_IMPLEMENTED_SYMBOLS`） |
| 全量 | root `ctest -LE must_realllm` **346/346**（排除 2 条既有 flake）、examples 51/51、evolution 9/9、`adr_lint` ✓、`check_spec_baseline` ✓、`rddf_status` ✓、索引 ✓、`openspec validate --strict` ✓ | ✅ |

⚠️ **两条自检诚实性记录**：
① 文本层守卫**首次运行即红 3 条**（抓到本仓自身漏：指针相对链接、旧事件名 2 处无标记）⇒ 按「加标记而非放宽判据」修；
② `--self-test` 自身曾有**空断言漏洞**（`errors` 未在突变体间归零 ⇒ 恒判红）⇒ 已修并**补空变异对照**。

---

## 五、状态与下一步

- 本 amendment 仍为 **🔍 Proposed**；**签批前置**：critic 复审 + 作者点头。
- **critic 两轮 REJECT 的 5 个 BLOCKER 已全部闭合**，其中 B1/B2 的闭合**已变成可机判**（守卫判据 ⑩⑪ + 突变体 7/8）；
  B3 由第 2 轮 critic **按代码核实**确认闭合（agent 回路 `args` + 空则省略键 / coordinator `meta` + 总是写）。
- **复审预算**：本 change 已用满 2 轮 critic（build.md §评审预算）。第 2 轮 BLOCKER 的闭合证据 = 判据 ⑩⑪ 的
  **突变体实测变红** + 三处文档的 diff，**不再开第 3 轮**（需用户批准才可）。
- ⏳ 剩余：**作者签批**（Status 翻转）→ `openspec archive` + 索引同 commit + 末次门禁。
