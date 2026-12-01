# ADR-0079 v1.3 amendment 审稿记录（oracle → critic）

**对象**: `docs/adr/adr-0079-v1-3-amendment-append-only-compaction.md`
**日期**: 2026-12-01
**状态**: 🔍 Proposed（审稿记录留档；状态翻牌由作者裁决）

> 本文件是 ADR 的**审稿留痕**（架构产出契约要求：过程日志不进 ADR 正文）。
> ADR 正文 §七「被本 ADR 触及的既有契约」是**决策内容**（签批时的同步义务），不是过程日志，故保留在正文。

---

## 一、oracle 评审（第 1 轮，2026-12-01）

**结论**: **REJECT**（方向成立、形状不对）——5 BLOCKER + 8 MAJOR + 若干 Minor。

判定原文关键句：「把压缩从『重写文件』改成『追加 entry + 投影』是对的，且确实一并解决了
`compact()` 的三个缺陷；但当前文本存在 5 处会导致『看起来 ship 了、实际压缩静默失效或污染模型
上下文』的硬缺陷，其中 2 处是既存代码前提不成立（id 唯一性、多叶分支），1 处是与 Pi 语义相反，
2 处是 ADR 自身规则互相打架。」

### BLOCKER 处置台账（全部闭合并已改写正文）

| # | BLOCKER | oracle 的取证 | 本轮处置（ADR 落点） |
|---|---------|--------------|---------------------|
| **C1** | INV-5「`content` 恒为合法消息」⇒ `usage` / `model_change` / `context_edit` 变成**伪造 system 消息**；`restore_from_jsonl`（`chat_session.cpp:1379`）用 `content.is_object()` 无脑 push ⇒ 模型看得到 `[usage]` 假消息 | `load_jsonl()` `session_manager.cpp:228` 的 `j.value("content", …)`：键**存在且为 null** 时返回 `null`（不是 `{}`）⇒ `is_object()` 判 false ⇒ 被跳过 | **改写 INV-5 / D11**：非 `message` entry 的 `content` = **`null`**（不是伪造消息）⇒ 老读取器 = 全量原始历史、无空对象、无假消息。D12 的类型表逐类写明 `content` |
| **C2** | `restore_from_jsonl` 仍走 `build_context_entries` ⇒ **磁盘压缩对运行时完全无效**；`last_node_id_` 未推进到 compaction entry ⇒ compaction 成旁挂叶子 ⇒ **压缩永久失效** | `chat_session.cpp:1374` 用 `build_context_entries`；`:1357` 的 `parent_id` 取自 `last_node_id_` | **新增 INV-7（投影接线）**：恢复路径必须改用 `project_context()`；追加 compaction 后必须把 `last_node_id_` 推进到该 entry；内存 `messages` 必须由投影重算。§七 同步点名 `restore_from_jsonl` / `persist_messages` |
| **C3** | `branch_summary` 位置写反（「追加在目标分支链尾」）⇒ 摘要落在被弃分支 ⇒ V16 恒 FAIL | Pi 的 API 是 `branchWithSummary(entryId, opts)`：摘要节点 `parentId` = fork 点、是新枝首个 entry、摘要的是**被弃分支** | **改写 D18**：摘要 entry 的 `parent_id` = **换枝点**、`branch_id` = **换到的那条分支**；被弃分支的节点不在新分支链上，其内容由摘要承载。已用 Pi 源码 `:1622-1647` 逐行核对 |
| **C4** | `node_counter_` / `branch_counter_` **不落盘**（`session_manager.h:281-282`；`open()` `session_manager.cpp:67-115`、`load_jsonl()` `:197-257` 均不 seed）⇒ 重启后 `node_1` 重用 ⇒ `seen.insert` 失败分支（`:229`）**静默丢弃**后来者 ⇒ compaction entry 静默消失；直接违反父 ADR D7「node_id 永不重用」 | 代码核对属实 | **新增 D17 P1**（前置修复，非实施 change 的「可选优化」）：`open()` / `load_jsonl()` 从文件 seed 计数器；新增 **V15** 判据 |
| **C5** | `get_branch_leaf` / `get_branch_leaf_node` / `append_to_branch` 假设「一分枝一叶」且 `unordered_map` 无 break 迭代 ⇒ 多叶分支时 parent 选择**不确定**；`branch_summary` 必然制造多叶 ⇒ 链形状不可判定 | `session_manager.cpp:380-388` / `:303-310` / `:514-524` | **新增 D17 P2**：分支叶 = 该分支**文件序最后**一条 entry（append-only ⇒ 文件序即时间序）；`append_to_branch` 接受**显式 parent**；新增 **V16** 判据 |

### MAJOR / Minor 处置台账

| # | oracle 的要求 | 本轮处置 |
|---|--------------|---------|
| **M1** | stop 判定 vs 类型过滤的次序未定义；`first_kept_entry_id` 可能指向 `usage`；`K == leaf` 未定义 | **D13 R5**：`K` **应当**指向 `type == "message"` 的 entry（**写侧**约束）；**读侧**兜底按 Pi 语义（`:503` 只判 id、不看 type）从该 entry 起保留 ⇒ **V11** 独立成条（不丢后续消息、不抛异常）；`K == leaf` 明确允许（保留区 = 单条） |
| **M2** | D14 的「≥ 上一轮」是 token 序不是链序 ⇒ 违反时上下文会突然变大 | **D13 R3**：第 N 次的 `first_kept_entry_id` MUST 是第 N-1 次的**后代或相等（链序）**；违反 ⇒ 仅最新一条生效 + 告警 |
| **M3/Q1** | 投影的 3 个洞（K 的次序/类型、K 的单调、`K == leaf`）+ 「context_edit 目标落在截断区无效果」需限定范围 | 同上 M1/M2；并补「无效果仅指当前 leaf 的投影，同一 edit 对**不含该 compaction 的其它分支叶子**仍生效（链节点方案的结构性优势）」 |
| **M4** | 降级模式的「合法消息」判据要收窄（system 消息夹在对话中段 ⇒ provider 未必接受） | **V13** 改为「得到**全量原始历史**，且其中**无空对象、无伪造消息**」；`role` 选择（system vs user）明确为实施 change 的兜底项 |
| **M5** | V4 / V7 不可判定（`/tree` 只打印 8 字符 id；导出功能不存在） | **V4** 改为可机判：`load_jsonl()` 返回的 entry 数 == 压缩前 + 1，且被压缩区每个 id 仍出现在 `/tree` 输出；**V7** 保留但把「导出不变」标注为**前瞻**（导出接口尚不存在），避免空承诺 |
| **M6** | on-disk 风险漏两条：(a) 短写留下半行 ⇒ 下一次 append 合成坏行 ⇒ compaction entry 被吞；(b) `tools/migrate_session_json.py:108` 是第二个重写路径 | **新增 D16**（S1 摘要 ≤ 2 KiB、S2 短写回滚到 append 前偏移、S3 第二重写路径退役或改追加、S4 锁序不得 `index→write` 倒置）；§七 点名该脚本 |
| **M7** | `session.persisted` 事件 args 只有 `session_id/node_id/branch_id/timestamp` ⇒ 订阅方无法区分 entry 类型 | §七 新增一行：args 增 `type`（additive，ADR-0068 附录 A 登记义务） |
| **M8** | 锁序：不要重演 `index→write` 倒置 | **D16 S4**：投影计算在锁外；需要索引时用「持锁取快照 → 释放 → 再写」模式（`session_manager.cpp:593-603` 先例） |
| **Minor 1** | `SessionNode::to_json()` 硬编码 4 键、`load_jsonl` 不回读 `type`/`meta` ⇒ §七 只写「扩展 SessionNode」不够 | §七 拆成两行：`to_json()`（`:53-59`）与 `load_jsonl()` 解析（`:224-228`）**同批改** |
| **Minor 2** | `meta.usage` 与 `usage` 类型同名字段易混 | D11 明确按 type 分键（`meta.summary` / `meta.first_kept_entry_id` / `meta.tokens_before` / `meta.usage` / `meta.target_id` / `meta.replacement` / `meta.from_id`） |
| **Minor 3** | `model_change.meta.thinking_level` 应标 reserved（baseline #45 ❌ 无 thinking level 概念） | D18 的 `model_change` 只含 `{provider?, model}`；**不含** thinking level（thinking level 归 Phase 4 的 #45/#46） |
| **Minor 4** | D16「deprecated + 行为改为追加 **或** 直接下线，由实施 change 决定」= 决策缺位 | **D15 定死**：`[[deprecated]]` + 运行时抛 `std::runtime_error`（不留两套语义 —— 旧代码只写 4 个键，保留重写行为会抹掉新 entry 的 `type`/`meta`） |
| **Minor 5** | `.tmp` 遗留清理未提；「数据层无回滚动作」需补 | D14 新增「`.tmp` 残留」行（不读、不当权威；清理另立 change）；§四 回滚路径第 3 条补「唯一不可逆点是旧 `compact()` 已删的分支，只能从 `.backup` 找回」 |

### oracle 指出的「我错了」处（已核实并采纳）

| oracle 的更正 | 核实结果 | 本轮处置 |
|--------------|---------|---------|
| **Q7(a)**：选项 1（保持重写、只修「不丢非活跃分支」）的否决理由**是错的** —— 保留所有分支叶的祖先链并按文件序写回，A/B/C 都会消失 | 属实。真实否决理由是：① `O_APPEND` 并发写者与 `rename` 竞态（写到旧 inode 的字节丢失）；② 与不变量 2 的例外、Pi #23 冲突；③ 破坏「原始 entry 永不改写」的审计价值 | **§三 选项 1 的理由已改写为这三条** |
| **Q7(b)**：旁路文件的否决理由应是「适用性判定」而非「原子性」 | 属实 | **§三 选项 2 的理由已改写** |
| **Q5**：Pi 的 entry 类型清单里**没有 usage** | **部分不属实** —— 旧研究文档 `pi-agent-vs-pdk-chat-demo-analyze.md:101` 的清单确实不完整，但 **Pi 源码有独立的 `UsageEntry`**（`session-manager.ts:80-89`，`{type:"usage", kind, provider, model, usage, note?}`）⇒ 「entry 形态」是 Pi 的事实 | **保留 `usage` entry**，并在 §三 选项 5 显式记录「Pi 同时也在 assistant 消息上带 usage ⇒ 两者可并存」；§1.4 增一条警告，指明旧研究文档不完整 |
| **Q8**：应分 Layer A / Layer B；真正防「投影改两遍」的是「表驱动 dispatch + 未知 type 的缺省策略」 | 属实 | **已分层**（Layer A = D11-D17；Layer B = D18），并把「表驱动 dispatch + 未知 `type` 不进上下文 + 告警」写成 D12 的显式决策 |

### 本轮新增的取证（Pi 源码逐行核对）

oracle 的审稿基于旧研究文档，本轮**改用 Pi 源码**（`/workspace/main/pi`，commit `e4f642449`）
逐条取证，并把结论写进 ADR §1.4 对照表：

| 取证点 | Pi 源码 | 对 ADR 的影响 |
|--------|---------|---------------|
| 摘要**置顶** | `session-manager.ts:499` `const contextEntries = [compaction];` | 确认 D12 步 4 的顺序（oracle 未能判定「置顶 vs 置于链上位置」，源码给出唯一答案） |
| 保留区只从 `firstKeptEntryId` 起 | `:501-509`（`foundFirstKept` 门控） | 确认 D12 步 3 |
| 最新 compaction 胜出 | `:484-488`（path 遍历覆盖赋值） | 确认 D12 步 1 + D13 R2 |
| 旧 compaction 不产出消息 | `:561-567`（`index > 0` ⇒ `[]`） | 确认 D13 R2 |
| `K` 不可达 ⇒ 保留区为空（**不是**忽略 compaction） | `:499-509`（`foundFirstKept` 恒假 ⇒ 什么都不收） | **修正** ADR 原 V10（曾写「视为无效、不摘要不截断」）⇒ 改为「保留区为空 + 摘要仍贡献 + 告警」 |
| 压缩摘要 → system 消息 | `:461-464` | 确认 D12 的 `compaction` 行 |
| `context_edit`：`replacement === null` ⇒ 该 entry 完全不进上下文 | `:521-543` | 确认 D12 / D18 的 `context_edit` 行 |
| `context_edit` 只在保留集内生效 | `:554-557`（遍历 `contextEntries` 而非 `path`） | 确认 D12 步 5 |
| `usage` 是独立 entry | `:80-89` | 保留 `usage` entry（推翻旧研究文档） |
| `model_change` 决定会话当前 model | `:418-433` | 确认 D12 / D18 |
| `branch_summary` 的 `parentId` = 换枝点、`fromId` = 被弃路径的叶 | `:1617-1647` | **修正** ADR 原「追加在目标分支链尾」 |
| Pi 保留区排除 `role=="system"` 的消息 | `:506` | 确认 D13 R6（本仓当前不适用，保留钩子） |
| Pi 的压缩 entry 可带 `systemMessage`（边界快照 = 条目 #25） | `:103` | 确认 D13 的 `meta.system_message`（可选） |

---

## 二、critic 评审（第 1 轮，2026-12-01）

**结论**: **REJECT**（`mergeable: no`，`scope_exceeded: false`）—— 5 BLOCKER + 9 SHOULD_FIX + 3 NITS。
critic 明确认可了方向与 D12 的算法（**逐条实核了与 Pi 源码的等价性**），
问题集中在「取证错误」与「既有契约未登记」两类。

### BLOCKER 处置台账（全部闭合并已改写正文）

| # | BLOCKER | critic 的取证 | 本轮处置（ADR 落点） |
|---|---------|--------------|---------------------|
| **B1** | 「摘要 = system 消息」是**对 Pi 的误读**：Pi 的 `createCompactionSummaryMessage` 产出 `role:"compactionSummary"`，`convertToLlm` 转成 **`role:"user"` + 前缀常量**（`pi/.../core/messages.ts:109-127`、`:179-192`）；`sessionEntryToContextMessages`（`session-manager.ts:461-464`）里那条 system 消息是 `entry.systemMessage`（压缩边界快照），**与 summary 是两个对象** ⇒ 取舍理由建立在错误取证上 | 代码核对**属实**（oracle 轮与我本人均未查到这一层） | **全面改写**：D12 的 `compaction` / `branch_summary` 两行改为「`role:"user"` + 固定前缀/后缀模板」，并**照抄 Pi 的模板常量**（D12「摘要消息模板」段）；`meta.system_message` 单列为**排在摘要之前**的 system 消息；§1.4 表新增「摘要的**消息形态**」与「压缩边界的 system 快照」两行；§四 的「Pi 亦如此（system）」改为「Pi 同款：user + 固定模板」；新增 **V5a**（role 与前后缀可机判）与 **V5b**（快照在摘要之前）。<br>另：critic 指出「未知 `type` 告警」Pi 是**静默**（`:465`）⇒ D12 表末行已改为**本仓刻意偏离**并写明理由与代价（不再声称对齐 Pi） |
| **B2** | 除 `compact()` 外还有**活的 JSONL 写者**与**第二套 `type` 值域**：`src/core/session_writer.cpp:85` 写 `<session_id>.v1.jsonl`（**正是** D4 的版本化文件名），记录 `v/type/ts/role/payload`（`:213-225`），`type` 值域 = D6 的五类；生产路径可达（`src/core/engine.cpp:224-243` opt-in、`chat_session.cpp:303`）⇒ §三#3 / §六 的「实现侧根本没在用版本化文件名」**不成立**；这是**两条实现并存**，不是文档-代码漂移。D6 / 附录 A / SessionWriter 未登记进 §七。D15 修订后的 D5 指向 `SessionWriter`，而实际退役的是 `SessionManager::compact()` ⇒ 实施者会找错地方 | 代码核对**属实**（我起草时只扫了 `session_manager`，漏了 `session_writer`） | **§六 新增对照表**（D4 / D6+附录 A / D7 / D8 四行，逐条写现状与处置）；**D11 新增「`type` 值域的边界」段**（D11 的 6 类只适用于 `<id>.jsonl`；`<id>.v1.jsonl` 的五类是另一文件格式 ⇒ 不共址、无冲突；`content.type="session_meta"` 是第二层语义 ⇒ 交 D17 P3 迁到顶层）；**D15 改写 D5 修订语**：压缩职责**显式指派给 `SessionManager`**（并说明 D5 的「SessionWriter」在实现上是两个角色）；**§七 新增 4 行**（D4/D6/附录 A 的版本化文件名与 5 类 type 值域、D7/D8 的未实现项） |
| **B3** | **第二条活着的恢复路径** `hydrate_from_resume`（`chat_session.cpp:1311-1344`，构造带 `ResumeToken` 即触发，调用点 `:396`）用 `build_context_entries()` + `content.is_object()` 直接 push，**不经投影** ⇒ 压缩对 ResumeToken 路径**完全无效**；`:1324` 直接把 `token.leaf_node_id` 当 `last_node_id_` ⇒ 后续 append 旁挂。INV-7 只约束 `restore_from_jsonl`，§七 也只登记后者 ⇒ 同一决策两份表述 | 代码核对**属实** | **INV-7 改写**为「覆盖『所有』把 entry 变成 messages 的路径」，拆成 ①`restore_from_jsonl` ②`hydrate_from_resume` ③`last_node_id_` 推进 ④内存重投影 四条；**§七 新增 `hydrate_from_resume` 行** |
| **B4** | `rename_session()`（`session_manager.cpp:617-643`，**公开 API**）追加 `parent_id=""`（**独立根**）、`content={"type":"session_meta",…}` 的节点 ⇒ 它是分支文件序最后一条且无子节点 ⇒ 按 D17 P2 它就是分支叶 ⇒ `build_context_entries(叶)` 只有它自己 ⇒ 恢复出**一条 `session_meta` 假消息**、`messages.empty()` 为假 ⇒ **「恢复成功」而整段历史消失**；V16 会把这个行为盖章 | 代码核对**属实**（我起草时只看了 `rename_session` 的写入，没追它的 `parent_id=""` 与恢复路径的交互） | **D17 新增 P3**：`rename_session` 的节点改为**链节点**（`parent_id` = 当前分支叶）、**顶层 `type:"session_meta"`**、经 `flush_append` 写（⇒ 恢复时投影跳过它、历史完整）；**D12 类型表新增 `session_meta` 行**（不进上下文）；**§七 新增 `rename_session` 行**；**新增 V18**（rename 后恢复的消息条数 == rename 前） |
| **B5** | D16 S2 的 `ftruncate` 回滚与 `session_manager.h:179-180`「即使多个进程同时 O_APPEND 追加也不会交叉」的声明冲突 ⇒ 若他方已完整追加一行，回滚会**删掉对方的行**；ENOSPC 场景截断也换不回空间 ⇒ **写者模型未裁决**（单写者 vs 多写者） | 属实 | **D16 新增 S0（写者模型）**：**单写者**（INV-8）；S2 明确「回滚只在单写者下安全」+ ENOSPC 的处置（抛错 + 保留半行 + **拒绝后续 append**）；**新增 INV-8**（单写者），并把 `session_manager.h:179-180` 的声明**收口**为「行不交错，但不支持并发写者」（§七 登记该行） |

### SHOULD_FIX 处置台账

| # | critic 的要求 | 本轮处置 |
|---|--------------|---------|
| **S1** | P1 的事实判定成立，但 D7 还有 `node_id` **格式**、`extract()`、`checkout()`、D8 的 `current_branch_node_id_` 未实现 ⇒ P1 的修法事实上把 `node_<hex>` 定型为规范 ⇒ 后续采纳 D7 会与既有锚点不兼容 | **§六 新增 D7 / D8 两行**（登记为漂移，不在本 amendment 裁决）；D17 P1 注明「该修法事实上把 `node_<hex>` 定型为规范」 |
| **S2** | `meta.system_message` 的投影位置没写 ⇒ V18 无对象；且 V18 会因「system 段每请求现拼」被平凡满足 | **D12** 写明「`system 快照（可选）` 作为 system 消息，排在摘要**之前**」；**V18 改为可机判**（V5b）；D13 R6 保留「本仓 system 段不进会话历史」的说明 |
| **S3** | V7 拆两条 | **V7a**（投影替换 / `replacement==null` 丢弃，今天就能机判）+ **V7b**（导出不变，标**前瞻**且注明导出接口尚不存在 ⇒ 当前不可判定、不作验收门槛） |
| **S4** | 同一 `target_id` 多条 `context_edit` 谁生效未定；「保留集内」是否含「applicable 之后」含糊 | **D12 步 5** 写明「**后者胜**」（Pi 的 Map 覆盖语义）+ **V12** 独立成条；D12 步 3 已明确保留区 = 「`applicable` 之前且 `K` 起」+「`applicable` 之后全部」 |
| **S5** | 签批→实施之间 `/compact` 仍活，而丢失的分支不可恢复 | **D15 新增条款**：批准即停用旧 `/compact`（拒绝执行并提示待落地），直至 change 落地；风险表新增一行 |
| **S6** | 重写/覆盖路径清单不完整：漏 `SessionWriter::rotate_if_needed()`、`rename_session` 的裸 `::write` | **D16 S3 改为表格**（4 行：`compact()` / `migrate_session_json.py` / `rotate_if_needed()` / `rename_session`），逐条给处置 |
| **S7** | `branch_summary` 挂在换枝点后，旧枝**失去叶** ⇒ `get_branch_leaf` 返回 `""` | **D17 P2 明确**：「按分支限定」的口径下，`branch_summary` 属于新分支 ⇒ 旧分支仍保有换枝点作为叶 ⇒ **旧枝不丢叶** |
| **S8** | D12 与 D18 重复登记投影列 ⇒ 必漂移；D17 是两个与压缩无逻辑依赖的既有缺陷决策 ⇒ 应标「可独立 ship」并给自己的回滚 | **D18 开头加一句**「投影行为一律以 D12 的表为准，本节只写形状」；**D17 标题与开头改写**为「可独立 ship 的『前置修复包』」，并写明「可独立立项、可独立否决」+「不实施时 V15-V17 判 `NOT-APPLICABLE`」+ 独立回滚路径 |
| **S9** | `meta.summary` 属「response 文本」边缘，应引 A.1 的「决策摘要」授权条款，否则实施者会认为摘要必须走 EventLog 指针 | **§六 新增「与父 ADR 附录 A.1 的关系」**：引 A.1 表格 `:340`「4-Scope 结构、ConvergenceEntry、**决策摘要**」⇒ 摘要走 Session JSONL **被 A.1 授权** |

### NITS 处置

- Pi 引用范围统一（`:1617-1647` vs `:1622-1647`）⇒ 全文统一为 `:1617-1647`（§1.4）/ `:1622-1647`（D18）。
- ADR-0068 附录 A 的 `session.persisted` **字段清单**是 Registry 内容 ⇒ §七 已写明「**同批更新 ADR-0068 的 Registry 行**」（不只是主题登记）。
- `tools/migrate_session_json.py` 定性偏重 ⇒ 改为「**一次性迁移器**（从零生成），不得用于既有 session 文件的就地重写」（D16 S3 + §七）。

### critic 明确认可、已原样保留的部分

- §三#6 的方向；否决 #1/#2/#4 的理由（#1 的 rename×`O_APPEND` 竞态）。
- **D12 的算法与 Pi 逐条等价**（critic 实核了 `session-manager.ts:482-514` / `:561-567` / `:554-557` / `:506`）。
- **D13 R1 / R2 与 Pi 一致**（`foundFirstKept` 恒假 ⇒ 保留区为空、摘要仍贡献）。
- **D11 的降级链成立**（`load_jsonl:228` 的 `j.value("content", …)` 对「键存在且为 null」返回 null ⇒ `restore:1379` 的 `is_object()` 跳过 ⇒ 老读取器 = 全量原始历史、无伪造消息）。
- `build_context_entries()` 保留原义 + 并列 `project_context()` 的取舍。
- D18 的 `branch_summary` 位置正确（除 S7，已在 D17 P2 解决）。
- ADR-0033 与本 amendment 无冲突；ADR-0068 的 `session.persisted` 发射点与 §七 的 additive 描述一致。

### critic 的顺带发现（超范围，记 backlog）

- `SessionWriter::rotate_if_needed()`（`session_writer.cpp:227-249`）把 `<id>.v1.jsonl` 轮转成 `.1/.2/.3`，
  而 `SessionWriter::read()`（`:251-259`）只读基名 ⇒ **轮转后的记录对读取方不可见**（静默丢历史）。
  与本 ADR 无关（事件流文件），但与 B2 的「谁是会话真相」同一根因 ⇒ 记 backlog。

---

## 三、审稿预算

- 本 ADR 的 critic 预算：**2 轮**（ADR 级，与 change 数量无关 —— 一个 ADR 常覆盖多个 change）。
  **第 1 轮已用**；若第 2 轮仍有 BLOCKER，须作者批准才能再开第 3 轮。
- oracle 预算：1 轮 + 至多 1 次「因意图未定而重跑」（本次未触发）。
- metis：本次**未调用** —— 意图已由任务书 + 提案 + Pi 源码取证确定，不存在 ≥2 种合理解读；
  歧义（K 的次序/类型、K 的单调、branch_summary 位置、摘要角色）属**可枚举的实现级歧义**，
  已由 Pi 源码逐条消解，不需要 metis 的隐藏意图分析。

---

## 四、作者裁决项（待用户）

1. **是否批准本 amendment**（含 §二 D11-D18 的全部决策）。
2. **是否显式覆盖 24h cooling-off** —— 若不覆盖，2.2 的实施最早在批准后 24h；
   若覆盖，需在 `builder-handoff` 的 `cooling_off_override_audit` 字段留痕（风险由作者承担）。
3. **D17「前置修复包」是否并入 2.2 的实施范围**（三项既有缺陷：entry id 跨进程唯一 +
   分支叶确定性 + `rename_session` 破坏链与恢复）—— 它们**可独立立项、可独立否决**；
   不实施则 §五 的 V16-V18 判 `NOT-APPLICABLE`。
   ⚠️ 其中 **P3（`rename_session`）是既有 Critical**：现状下 `rename_session()` 之后
   **恢复会话会只得到一条 `session_meta` 假消息、整段历史消失** —— 这条缺陷**独立于**
   压缩 v2，建议**单独立项立即修**（不必等 2.2）。
4. **是否接受「批准即停用旧 `/compact`」**（D15）：批准后、实施前的窗口内，
   旧 `/compact` 每执行一次都不可逆地删掉非活跃分支。
