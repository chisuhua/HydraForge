# ADR-0079 v1.3 amendment: 会话 entry 类型体系与上下文投影（压缩改为 append-only）

**日期**: 2026-12-01
**状态**: ✅ **Approved**（2026-12-01 作者批准 + 显式覆盖 24h cooling-off）
**父 ADR**: [adr-0079-unified-session-4scope.md](adr-0079-unified-session-4scope.md)（v1.1 amendment 2026-08-12 / v1.2 amendment 2026-08-20）
**修订对象**: 父 ADR 不变量 2（`:227`）、决策 D5（`:126-129`）、附录 C（`:363-367`）
**关联 change**: `openspec/changes/2026-12-01-compaction-v2-adr0079/`（2.2 主体 + D17 P1/P2 + #16/#17/#18）；
`openspec/changes/2026-12-01-fix-rename-session-chain/`（D17 P3，独立立项）
**AC 映射**: §五 V1-V21 ⇒ 2.2 change 的 AC；V16-V18 ⇒ P3/P1/P2 的 AC（V16/V17 随 2.2，V18 随 P3）
**审稿报告**: [.rddf/reviews/adr-0079-v1-3-append-only-compaction.md](../../../.rddf/reviews/adr-0079-v1-3-append-only-compaction.md)

> **本 amendment 的定位**：父 ADR 立的是「统一会话模型与 4-Scope 存储」，其中「压缩」只有一句
> 职责描述（D5）与一条带例外的追加only不变量（不变量 2）。本 amendment **不推翻**父 ADR 的
> 4-Scope 模型、D1-D10 决策与单写者原则；它只把「压缩」从**文件重写**改成**追加 entry**，
> 并把「哪些 entry 进上下文、哪些只计统计」显式化为一个**表驱动**的投影规则。
>
> **同批修掉的父 ADR 内部矛盾**（三处对「压缩是否属于 v1」表述不一致）：
> 不变量 2 写「只追加……（**compact 除外**）」；D5 写「SessionWriter 负责压缩」；
> 附录 C 写「v1（当前）：JSONL 追加，**无压缩**」。本 amendment 统一为：
> **v1 即 append-only，压缩是 append 的一条 entry，不是文件重写。**

---

## 状态

**✅ Approved**（2026-12-01 作者批准；**显式覆盖 24h cooling-off**）

**起草依据**：Pi 对齐 roadmap Phase 2 的 2.2「压缩 v2」卡在 on-disk 语义变更
（`.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §四 2.2）；
提案 `.rddf/improvements/coding-agent-compaction-v2.md`（What Changes 第 1/5/7 项）；
Pi 语义以本地源码 `/workspace/main/pi`（commit `e4f642449`）逐条取证（§1.4）。

**批准依据**：作者于 2026-12-01 显式批准本 amendment，并**显式覆盖 24h cooling-off**
（用户指令原话：「批准 + 显式覆盖 24h cooling-off」）⇒ 实施不再等待冷却期满。
⚠️ 覆盖的**风险由作者承担**：本 ADR 收掉父 ADR 不变量 2 的唯一例外（on-disk 语义变更），
且 D17 的三项前置缺陷尚未修（其中 **P3 = `rename_session` 破坏链与恢复，是既有 Critical**
⇒ 已单独立项 `2026-12-01-fix-rename-session-chain` 立即修）；
P1 / P2 随 2.2 的 change `2026-12-01-compaction-v2-adr0079` 一起实施。

**审稿留痕**：oracle 第 1 轮 ✅（REJECT，5 BLOCKER + 8 MAJOR，已全部并入）/
critic 第 1 轮 ✅（REJECT，5 BLOCKER + 9 SHOULD_FIX，已全部并入）——
见 [.rddf/reviews/adr-0079-v1-3-append-only-compaction.md](../../../.rddf/reviews/adr-0079-v1-3-append-only-compaction.md)。

**实施 change**：`openspec/changes/2026-12-01-compaction-v2-adr0079/`（2.2 主体 + D17 P1/P2 +
`#16` / `#17` / `#18` 的 entry 形态）；P3 独立 change `openspec/changes/2026-12-01-fix-rename-session-chain/`。

**实施前置**：本 ADR 获作者批准 + 24h cooling-off 满点 ⇒ 方可实施 2.2。

---

## 一、背景与问题

### 1.1 现象

`SessionManager::compact()`（`src/core/session_manager.cpp:406-491`）是当前唯一的压缩实现，
它的行为是**重写文件**而非追加记录：

| 步骤 | 代码位置 | 行为 |
|------|----------|------|
| 1 | `:410-414` | `copy` 原文件 → `<id>.jsonl.backup` |
| 2 | `:420-433` | 只收集 `branch_id == current_branch_` 的节点与分支元数据 |
| 3 | `:436-462` | 写 `<id>.jsonl.tmp` → `fsync` → `close` |
| 4 | `:465-469` | `rename(.tmp, 原文件)` ⇒ **覆盖**原文件 |
| 5 | `:471-491` | 内存索引同步收敛到「只剩活跃分支」 |

### 1.2 三个具体缺陷（均可复现）

**缺陷 A —— 非活跃分支的 entry 从主文件消失。**
步骤 2 只保留 `current_branch_` 的节点 ⇒ 其它分支的 entry 只留在 `.backup` 里。
主文件不再是「全部历史的真相」，违反父 ADR 决策 D1「单一 JSONL 流」的意图。

**缺陷 B —— 换枝后的历史前缀被静默截断（比 A 更严重）。**
`fork()`（`:318-353`）让新分支的首节点 `parent_id` 指向**父分支**的节点。
若此时执行 `compact()`，父分支前缀节点不在保留集里 ⇒ 被删除 ⇒
`build_context_entries()`（`:494-512`，沿 `parent_id` 回溯、遇缺失即 `break`）
只能走到断点 ⇒ **换枝后继承的历史前缀无声消失**。

**缺陷 C —— 重写后的文件不再是追加序。**
步骤 3 的节点来自 `nodes_`（`unordered_map`）的迭代 ⇒ 写出顺序与时间序无关。

### 1.3 为什么必须先过 ADR 门

父 ADR 不变量 2（`:227`）原文：

> **追加only**：JSONL 文件只追加，不修改已写入的行（**compact 除外**）

「compact 除外」是这条不变量的**唯一例外**。把压缩改成「追加 entry」等于**收掉这个例外**
⇒ on-disk 语义变更 ⇒ 决策级变更 ⇒ 不能由 builder 自行实施。

### 1.4 Pi 的对应语义（本地源码取证，权威）

Pi 源码可在本地核对：`/workspace/main/pi`（commit `e4f642449`），
`packages/coding-agent/src/core/`。本 ADR 的每条投影规则都对应 Pi 的实现：

| Pi 机制 | Pi 源码位置 | Pi 行为 |
|---------|-------------|---------|
| entry 类型清单 | `session-manager.ts:80-116`、`:183-193` | `message` / `thinking_level_change` / `model_change` / **`usage`** / **`compaction`** / **`branch_summary`** / `custom` / `custom_message` / **`context_edit`** / `label` / `session_info` |
| 压缩 entry 字段 | `:91-104` | `{type, summary, firstKeptEntryId, tokensBefore, details?, usage?, fromHook?, systemMessage?}` |
| 上下文构建 | `:476-514` `buildContextEntries()` | 从叶到根回溯（`buildSessionPath()` `:390-415`，`path.reverse()` ⇒ **root-first**）；**最新**的 compaction 胜出；结果 = **`[compaction]` + （`firstKeptEntryId` 起的保留区）+ （compaction 之后的 entry）** ⇒ **摘要置顶** |
| 摘要的**消息形态** | `messages.ts:11-24`、`:179-192` `convertToLlm` | 摘要**不是 system 消息**：`createCompactionSummaryMessage()` 产出 `role:"compactionSummary"`，转 LLM 时是 **`role:"user"` + 固定前缀 + summary + 固定后缀**（模板常量见 D12）；`branch_summary` 同构 |
| 压缩边界的 system 快照 | `session-manager.ts:103`、`:461-464` | `entry.systemMessage` 是**另一对象**（压缩边界的 prompt / 工具声明快照），投影为 **system 消息**且排在**摘要之前**：`[systemMessage, summary]` |
| 投影 | `:521-543` `projectContextEntry()` | `context_edit` 逐 entry 生效：`replacement.content` 替换内容；**`replacement === null` ⇒ 该 entry 完全不进上下文** |
| 投影编排 | `:546-576` `buildSessionProjection()` | `context_edit` 只在**保留集内**生效；`compaction && index > 0` ⇒ 旧 compaction 不再产出消息；同一 `targetId` 多条 edit ⇒ **后者胜**（按 `contextEntries` 顺序覆盖 Map） |
| usage / model_change | `:415-433`、`:439-466` | 二者**不进上下文**（`sessionEntryToContextMessages` 落到 `return []`）；`model_change` 决定会话当前 model（assistant 消息也可改） |
| 换枝摘要 | `:1617-1647` `branchWithSummary()` | 摘要 entry 的 **`parentId` = 换枝点**，`fromId` = **被弃路径的叶**；该 entry 成为新的叶 |

> ⚠️ `docs/research/pi-agent-vs-pdk-chat-demo-analyze.md:101` 的 entry 清单**不完整**（漏了
> `usage` / `context_edit`），且把摘要说成「system 消息」——**以 Pi 源码为准，不以该研究文档为准**。

### 1.5 范围边界

**本 amendment 裁决**：entry 记录形状、投影规则（含未知 `type` 的缺省策略）、
压缩 entry 的语义、向后兼容策略、`.backup` 去留、`compact()` 退役、
父 ADR 三处表述的修订、**三项必须先修的前置缺陷**（D17）。

**本 amendment 不裁决**（属实施 change）：触发阈值公式、检查点位置、切点算法、
摘要 prompt 模板、token 估算实现、`context_edit` / `model_change` / `usage` / `branch_summary`
各自 change 的完整 AC。

**本 amendment 只管 `SessionManager` 的会话树**（`src/core/session_manager.{h,cpp}`，
文件 `<id>.jsonl`）。仓内另有两条**同名易混**的写入路径，**不在本 amendment 范围**：

| 路径 | 是什么 | 为何不在范围 |
|------|--------|-------------|
| `src/core/session_writer.cpp` | 父 ADR D5 里的「SessionWriter」：写 `<id>.v1.jsonl` 的**事件写入器**（记录形状 `v/type/ts/role/payload`，`:213-225`；`type` 值域 = 父 ADR D6 的 `conversation/attempt/step/execution/convergence`），带 rotation | 它**确实实现了** D4 的版本化文件名与 D6 的 type 值域，但它是**事件流**、不是会话上下文来源 ⇒ 与本 amendment 的 entry 体系不共址（详见 §六） |
| `pdk/chat_session/src/chat_session.cpp:995-1008` | legacy `.json` 快照的 `tmp` + `rename` 写 | 1.5 已把 JSONL 定为唯一持久化来源；注入 `SessionManager` 时不再产生该快照 ⇒ 不违反本 amendment 的不变量 2 |

---

## 二、决策

> **分层**：**Layer A**（D11-D17）是规范性内容，本次签批后即可实施；
> **Layer B**（D18）只定「形状 + 投影槽位」，语义留待各自 change 兑现。
> **真正防止「投影语义改两遍」的不是「一次把 6 类语义签死」，而是 D12 的表驱动 dispatch +
> 未知 `type` 的缺省策略** —— 有了它，后续新增 entry 类型不动投影骨架。
>
> **D17 是独立的「前置修复包」**：三项都是**既有缺陷**、与压缩无逻辑依赖，**可独立立项、
> 可独立否决**；不实施时 §五 的 V15-V17 判 `NOT-APPLICABLE`（而不是与实现缺口混在「未勾选」里）。

### D11：记录形状（Layer A）

每条 entry 是**一行 JSON**：

```json
{"id":"node_1f","parent_id":"node_1e","branch_id":"main","type":"compaction","content":null,
 "meta":{"summary":"<摘要正文>","first_kept_entry_id":"node_0a","tokens_before":51234,
         "usage":{"tokens_in":120,"tokens_out":340,"cost_usd":0.0012}}}
```

| 字段 | 归属 | 说明 |
|------|------|------|
| `id` / `parent_id` / `branch_id` | 链结构 | 与现有 `SessionNode` 一致；`parent_id` 为空 = 根。`branch_id` 是本仓多出来的（Pi 是纯树，本仓是「单文件多分支」） |
| `type` | 链结构 | 见 D12 的类型表；**仅非 `message` 类型写出该键**（`message` 省略 ⇒ 消息行与今天的形状**逐字节相同**）；读取时缺省 = `message` |
| `content` | 载荷 | **仅 `message` 类型有**；其余类型为 `null` |
| `meta` | 载荷 | 类型专属载荷；缺省 `null` ⇒ 写出时省略该键 |

**Pi 字段对应**：Pi 把 `summary` / `firstKeptEntryId` / `tokensBefore` / `usage` 平铺在 entry 顶层；
本仓把它们收进 `meta`（`SessionNode` 因此只多 1 个字段，而不是多 5 个）。命名沿 Pi 的语义、
用本仓 snake_case：`meta.summary` / `meta.first_kept_entry_id` / `meta.tokens_before` / `meta.usage`。

**`type` 值域的边界**：D11 的 6 类 type **只适用于 `<id>.jsonl`**（会话树）。
`<id>.v1.jsonl`（`SessionWriter`）的 type 值域是父 ADR D6 的五类（`conversation` / `attempt` /
`step` / `execution` / `convergence`）—— **两者不共址**（详见 §六）。
另：现状 `session_manager.cpp:627` 在 **content 内**写 `content.type = "session_meta"`
（`rename_session` 用）⇒ 与 D11 的**顶层** `type` 是**两层**语义 ⇒ 由 D17 P3 迁到顶层。

**为什么非 `message` 的 `content` 是 `null` 而不是伪造消息**：
`load_jsonl()`（`src/core/session_manager.cpp:228`）读 `content` 时用
`j.value("content", nlohmann::json::object())` —— 键**存在且值为 `null`** 时返回 `null`；
而 `ChatSession::Impl::restore_from_jsonl`（`pdk/chat_session/src/chat_session.cpp:1379`）
只 push `content.is_object()` 的 entry ⇒ `null` 被**跳过**。
⇒ 老读取器读新文件 = **全量原始历史，无伪造消息、无空对象**（干净降级）。

> ⚠️ **命名陷阱**：`load_jsonl()`（`:211`）用**精确匹配** `j["type"] == "branch"` 区分
> 「分支元记录」与「节点记录」⇒ 节点类型**禁止**取名 `branch`；本 ADR 的 `branch_summary` 与
> `branch` 不同名，不冲突。

### D12：投影规则（Layer A —— 本 amendment 的核心）

新增 `SessionManager::project_context(leaf_node_id) -> std::vector<nlohmann::json>`，
返回**投影后的上下文消息序列**。`build_context_entries()` **保留原义**（原始链查询，
`/tree` 与回放用它）⇒ 原始历史始终可见。

**类型 → 投影行为（表驱动）**：

| `type` | 投影 | Pi 对应 |
|--------|------|---------|
| `message` | `content` 原样 | `sessionEntryToContextMessages` `:440-452` |
| `compaction` | ① `meta.system_message`（可选）作为 **system 消息**；② `meta.summary` 经**固定前缀/后缀模板**成为一条 **`role:"user"` 消息**；两者按此顺序排在投影**首位**；③ **跳过被压缩的子树**（回溯止于 `meta.first_kept_entry_id`） | `:461-464` + `messages.ts:179-192` |
| `branch_summary` | `meta.summary` 经 `BRANCH_SUMMARY_*` 模板成为一条 **`role:"user"` 消息**，位于其链上位置 | `:458-460` + `messages.ts:180-184` |
| `context_edit` | 按 `meta.target_id` 替换目标 entry 的投影内容；`meta.replacement == null` ⇒ 目标**完全不进上下文** | `projectContextEntry` `:521-543` |
| `model_change` | **不进上下文**；更新会话当前 model | `getSessionContextSettings` `:418-433` |
| `usage` | **不进上下文**；计统计 | `UsageEntry` `:80-89` |
| `session_meta` | **不进上下文**；承载会话名等元数据（由 D17 P3 迁入本体系） | 本仓新增（现状在 `content` 内，`:627`） |
| **未知 `type`** | **不进上下文 + 发一条告警** | ⚠️ **Pi 是静默 `return []`**（`:465`）⇒ 告警是**本仓增强**（理由：未知 type 意味着版本错配或文件损坏，静默丢弃会让问题不可见）；**本仓刻意偏离 Pi 此处**，代价是多一条事件面 |

**摘要消息模板（固定，照抄 Pi 的 `messages.ts:11-24`）**：

```
COMPACTION_SUMMARY_PREFIX = "The conversation history before this point was compacted into the following summary:\n\n<summary>\n"
COMPACTION_SUMMARY_SUFFIX = "\n</summary>"
BRANCH_SUMMARY_PREFIX    = "The following is a summary of a branch that this conversation came back from:\n\n<summary>\n"
BRANCH_SUMMARY_SUFFIX    = "</summary>"
```

⇒ 摘要以 **`user` 角色**进入上下文（**不是 system**）；`meta.system_message`（压缩边界的
prompt / 工具声明快照）才是 **system 消息**，且排在摘要**之前**。

**算法**（从 leaf 沿 `parent_id` 回溯到根，path 为 root-first）：

1. 取 path 中**最新的**（最深的）`compaction` entry 为 `applicable`（更早的 compaction
   虽可能落在保留区内，但**不产出任何消息** —— 对齐 Pi `:561-567` 的 `index > 0` 规则）。
2. `K` = `applicable.meta.first_kept_entry_id`。
3. 收集：path 中**位于 `applicable` 之前**的 entry，只收 **`K` 及其之后**的；
   `K` 之前的（被压缩掉的）一律丢弃；**位于 `applicable` 之后**的 entry 全部收集。
4. 结果顺序 = **`[applicable 的 system 快照（可选）] + [applicable 的摘要 user 消息]`
   + （保留区） + （applicable 之后的 entry）** ⇒ **摘要置顶**，与 Pi 完全一致
   （`:499` 的 `contextEntries = [compaction]`）。
5. `context_edit` 逐 entry 生效：**只对保留集内的 entry** 生效（Pi `:554-557`）；
   同一 `target_id` 有多条 edit ⇒ **后者胜**（Pi 的 Map 覆盖语义）。
6. `model_change` / `usage` / `session_meta` / 未知 `type` ⇒ 不产出消息。

**不变式**

- **INV-1（append-only）**：压缩**永不重写文件**；只追加一条 `compaction` entry。
  父 ADR 不变量 2 的「（compact 除外）」删除 ⇒ 不变量 2 变为绝对表述。
- **INV-2（投影是唯一真相）**：任何「进入模型上下文的内容」都由投影函数决定；
  压缩摘要的输入 = **压缩时刻的投影视图**（已应用 `context_edit`）。
- **INV-3（原始 entry 永不改写）**：`context_edit` 只改**投影**，不改原始 entry、不改计费。
- **INV-4（统计与上下文分离）**：`usage` / `model_change` **不进上下文**但计统计。
- **INV-5（`type` 缺省 = `message`）**：老文件没有 `type` 字段 ⇒ 视为 `message`
  ⇒ 老文件零迁移即可被新读取器解析；新文件的老读取器忽略 `type` / `meta` 两个新键。
- **INV-6（写入顺序）**：任何 entry 的写入顺序恒为「**先追加（fsync 成功）→ 再更新内存状态**」
  （压缩 ⇒ 先追加 `compaction` entry，再重投影内存 `messages`）。
  ⇒ 崩溃在两步之间时，恢复路径**由文件重建投影**（投影是纯函数）⇒ 自动一致。
- **INV-7（投影接线 —— 覆盖「所有」把 entry 变成 messages 的路径）**：
  ① `ChatSession::Impl::restore_from_jsonl`（`pdk/chat_session/src/chat_session.cpp:1365-1392`）
  **必须**改用 `project_context()`；
  ② `ChatSession::Impl::hydrate_from_resume`（同文件 `:1311-1344`，构造带 `ResumeToken` 即触发，
  调用点 `:396`）**必须**同样改用 `project_context()` —— 它今天是第二条活着的恢复路径
  （`build_context_entries()` + `content.is_object()` 直接 push），不改则压缩对 ResumeToken 路径**完全无效**；
  ③ 追加任何非消息 entry（含 `compaction`）后，调用方**必须**把 `Impl::last_node_id_`
  推进到该 entry 的 id（后续消息的 `parent_id` 取自它，`:1357`；`hydrate_from_resume` 的
  `:1324` 同理）—— 否则该 entry 成为旁挂叶子，**永远取不到**；
  ④ 追加后内存 `messages` **必须**由 `project_context()` 重算，不得手工 push 摘要。
- **INV-8（单写者）**：**一个 session 文件由一个进程写**。`src/core/session_manager.h:179-180`
  现声明「即使多个进程同时 O_APPEND 追加也不会交叉」—— 该声明**只保证行不交错，不保证并发写者
  安全**（见 D16 S2）⇒ 本 ADR 把它**收口**为「行不交错，但**不支持并发写者**」。

### D13：压缩 entry 的语义（Layer A）

| 字段 | 含义 | Pi 对应 |
|------|------|---------|
| `meta.summary` | 摘要正文（≤ 2 KiB，见 D16 的短写防护） | `summary` |
| `meta.first_kept_entry_id` | 保留区起点（= 第一个保留的 entry id） | `firstKeptEntryId` |
| `meta.tokens_before` | 压缩前的上下文 token 数 | `tokensBefore` |
| `meta.usage` | 生成摘要的 LLM 调用用量 | `usage` |
| `meta.system_message`（可选） | 压缩边界的 system prompt / 工具声明快照（Pi 条目 #25）；投影为 **system 消息**，排在摘要**之前** | `systemMessage` |

**规则**

- **R1（K 的可达性）**：`first_kept_entry_id` 不可达（不在 path 上）⇒ **保留区为空**
  （compaction 之前的 entry 一律不进投影），compaction 本身**仍贡献摘要**，并发一条告警。
  ⇒ 取 Pi `:499-509` 的实际行为（`foundFirstKept` 恒假 ⇒ 什么都不收），**不是**「忽略该 compaction」。
- **R2（最新胜出）**：只有 path 上**最新**的 compaction 产出摘要；更早的 compaction
  即使落在保留区内也不产出消息（Pi `:561-567`）。
- **R3（迭代压缩的链序单调）**：第 N 次压缩的 `first_kept_entry_id` **必须是**第 N-1 次的
  **后代或相等**（链序，不是 token 序）⇒ 保留区单调不减；违反 ⇒ 仅最新一条生效 + 告警。
- **R4（摘要输入）**：摘要的输入 = **上一轮 `first_kept_entry_id` 起的投影视图**
  （INV-2：投影是唯一真相）。
- **R5（切点白名单）**：`first_kept_entry_id` **应当**指向 `type == "message"` 的 entry
  （**写侧**约束：切点不落在 `usage` / `context_edit` 等非消息 entry 上，亦禁止切在 tool result
  之内 —— tool call 与其 result 必须同区，Pi 条目 #22）。
  **读侧**兜底：若它指向非 `message` entry ⇒ 按 Pi 语义（`:503` 的 id 判定，不看 type）
  **从该 entry 起保留**（该 entry 本身不产出消息）⇒ 不抛异常、不丢后续消息。
- **R6（保留区内的 system 消息）**：Pi 会把保留区内的 `role == "system"` 消息排除
  （`:506`）—— 本仓的 system 段是**每请求现拼**（不进会话历史，唯一注入点
  `pdk/chat_session/src/chat_session.cpp:640`）⇒ 该子规则当前不适用；保留钩子，不在本 amendment 实现。

### D14：向后兼容与 `.backup`（Layer A）

| 场景 | 处置 |
|------|------|
| **老文件**（无 `type` 字段） | 零迁移：`type` 缺省 = `message`（INV-5） |
| **被旧 `compact()` 重写过的文件** | 读取器照常可读；**丢失的分支不可恢复**（`.backup` 是唯一副本）⇒ 新读取器**不得**因缺失而报错；`.backup` 文件**不得删除** |
| **新文件被老读取器读** | 降级可读：`type` / `meta` 被忽略、`content` 非 `message` 为 `null` 被跳过 ⇒ 投影 = **全量原始历史**（上下文变大，**不损坏**、无伪造消息、无空对象） |
| **`.backup` 的去留** | 压缩**不再产生** `.backup`（不再重写文件）；`migrate_legacy_json()` 的 `.backup` 机制**保留**；已存在的 `.backup` **一律不删**（旧压缩删掉的分支只在那里） |
| **`.tmp` 残留** | 旧 `compact()` 崩溃会留下 `<id>.jsonl.tmp` ⇒ 新代码**不得**把它当数据源；清理策略留待独立 change（本 amendment 只声明「不读、不当权威」） |

### D15：`compact()` 退役与父 ADR 表述修订（Layer A）

- `SessionManager::compact()`（重写文件）**退役**：`[[deprecated]]` +
  运行时**抛** `std::runtime_error`（提示改用追加式压缩入口）。
  ⚠️ **不留两套语义** —— 若保留「重写」行为，它会把新 entry 的 `type` / `meta` 抹掉
  （旧代码只写 4 个键，见 §七），直接违反 INV-1。
- **签批到实施之间的不可逆窗口**：本 ADR 批准 ⇒ `/compact`（`examples/pdk_chat_demo/commands/compact_command.cpp:21`）
  **立即停止执行旧的重写路径**（拒绝执行并提示「压缩 v2 待落地」），直至实施 change 落地 ——
  否则批准后到实施前的每一次 `/compact` 都在**不可逆地删掉非活跃分支**（D14 自认不可恢复）。
- **父 ADR 不变量 2**（`:227`）：「**追加only**：JSONL 文件只追加，不修改已写入的行（compact 除外）」
  ⇒ 改为「**追加only**：JSONL 文件只追加，不修改已写入的行」（**删除「compact 除外」**）。
- **父 ADR 决策 D5**（`:126-129`）：D5 原文「**SessionWriter** 独立于 EventLog（ADR-0080），职责：
  … 压缩：compact_session() 合并冗余记录（保留语义）」。
  ⚠️ 本仓的 `SessionWriter`（`src/core/session_writer.cpp`）**没有压缩实现**，压缩在
  `SessionManager` ⇒ 修订为：「**压缩：追加一条 `compaction` entry（保留全部原始 entry）+ 投影规则**，
  **落点是 `SessionManager`（会话树）而非 `SessionWriter`（事件流）**」。
  （父 ADR D5 的「SessionWriter」在实现上是 `SessionManager` + `SessionWriter` 两个角色，本条把
  「压缩」职责**显式指派**给前者。）
- **父 ADR 附录 C**（`:363-367`）：「v1（当前）：JSONL 追加，无压缩」
  ⇒ 改为「v1（当前）：JSONL 追加；**压缩 = 追加 `compaction` entry + 投影**」。

### D16：append-only 的落盘安全（Layer A）

- **S0（写者模型）**：**单写者**（INV-8）—— 一个 session 文件由一个进程写。
  ⇒ 「短写回滚」（S2）在单写者前提下安全；**多写者场景不支持**
  （`src/core/session_manager.h:179-180` 的「多进程 O_APPEND 不交叉」声明按 INV-8 收口）。
- **S1（摘要体积）**：摘要正文 **≤ 2 KiB** ⇒ 单条 entry 远小于 `PIPE_BUF`（4 KiB），
  单次 `::write` 的原子性前提成立。
- **S2（短写回滚）**：`flush_append()`（`src/core/session_manager.cpp:121-156`）单次 `::write`
  短写时**抛异常但不回滚** ⇒ 文件尾部留半行 ⇒ 下一次 append 接在半行后 ⇒ **合成一行坏 JSON**
  ⇒ `load_jsonl` 静默跳过 ⇒ **compaction entry 被吞、压缩永久失效**。
  ⇒ 新路径要求：**短写时回滚到 append 前偏移**（`fstat` 取 size + `ftruncate`）。
  ⚠️ 该回滚**只在单写者（S0）下安全** —— 多写者时它会删掉对方已提交的行 ⇒ 这正是 INV-8 的原因。
  ⚠️ `ENOSPC` 下截断换不回空间：处置 = **抛错 + 保留半行 + 拒绝后续 append**
  （宁可会话不可用，也不可静默吞 entry）。
- **S3（其它重写/覆盖路径）**：仓内**所有**会覆盖或轮转会话/事件文件的路径：
  | 路径 | 行为 | 处置 |
  |------|------|------|
  | `SessionManager::compact()` | `.tmp` + `rename` 覆盖 | **退役**（D15） |
  | `tools/migrate_session_json.py:108-114` | legacy `.json` → JSONL 的**一次性迁移器**（从零生成） | **不得用于既有 session 文件的就地重写**（定性为迁移器，不是第二条重写路径）；若要支持就地重写，另立 change |
  | `SessionWriter::rotate_if_needed()`（`src/core/session_writer.cpp:227-249`） | `rename` + `ios::trunc` 重开（**事件流**文件） | 不在本 amendment 范围（§1.5）；登记为 backlog（轮转后 `read()` 只读基名 ⇒ 记录对读取方不可见） |
  | `SessionManager::rename_session()`（`src/core/session_manager.cpp:617-643`） | **裸 `::write`** 绕过 `flush_append` | **D17 P3** 修复 |
- **S4（锁序）**：`flush_append` 的锁序是 `write_mutex_` → `index_mutex_`
  （`:118` → `:174`）；`open` 同序（`:68` → `:85`）。
  ⇒ **禁止**「持 `index_mutex_` 计算投影 → 再调 `flush_append`」的 `index → write` 倒置
  （与既有 `fix-session-manager-lock-order-inversion` 同族，
  `tests/test_session_manager_lock_order.cpp` 已有编译期守卫）。
  **投影计算在锁外完成**；需要索引时用「持锁取快照 → 释放 → 再写」的模式
  （`src/core/session_manager.cpp:593-603` 已有先例）。

### D17：三项必须先修的前置缺陷（Layer A —— 可独立 ship 的「前置修复包」）

> 这三项是**既有缺陷**，不是本 ADR 引入的；但**不修则本 ADR 的 Verification 不可信**
> （投影依赖「entry id 全局唯一」「链不被截断」「分支叶确定」）。
> **可独立立项、可独立否决**；不实施时 §五 的 V15-V17 判 `NOT-APPLICABLE`。
> **回滚**：三项都是**纯 bug 修复**，各自可单独 revert ⇒ 无数据迁移、无 on-disk 格式变更
> （P1 只改计数器 seed；P2 只改叶的判定；P3 把 `session_meta` 从 `content` 内迁到顶层 `type`
> —— P3 是**唯一**触及既有行的项，故它必须**读侧兼容**：`content.type == "session_meta"`
> 的旧行仍按「不进上下文的元数据」处理）。

- **P1（entry id 跨进程唯一）**：`node_counter_` / `branch_counter_`（`src/core/session_manager.h:281-282`）
  **不落盘**，`open()`（`:67-114`）与 `load_jsonl()`（`:197-257`）都**不 seed** ⇒
  进程重启后 `next_node_id()` 重新从 `node_1` 开始 ⇒ **id 重用** ⇒
  `load_jsonl` 的 `seen.insert(...)` 失败分支（`:229`）**静默丢弃**后来的那条
  ⇒ compaction entry 可能**无声消失**。
  这同时**违反父 ADR D7**「`node_id` 在该 file 生命周期内永不重用」。
  ⇒ 决策：`open()` / `load_jsonl()` 从文件里 **seed** 计数器
  （`max(existing node_<hex>) + 1`；`branch_counter_` 同理，否则 `fork()` 会覆盖同 id 分支）。
  ⇒ **附带登记**：父 ADR D7 还定义了 `node_id = "<file_id>:<seq>"` 的**格式**、`extract()`、
  `checkout()`，以及 D8 的 `current_branch_node_id_` —— **均未实现**（实现是 `node_<hex>`）。
  P1 的修法事实上把 `node_<hex>` 定型为规范 ⇒ 该漂移**单独登记**（§六），不在本 amendment 裁决。

- **P2（分支叶的确定性）**：`get_branch_leaf`（`:514-524`）与 `get_branch_leaf_node`（`:300-315`）
  返回**任意**无子节点者，且 `append_to_branch`（`:380-388`）遍历 `nodes_`（`unordered_map`）
  **无 break**、覆盖式赋 `parent_id` ⇒ 分支出现多叶时行为随哈希序变化。
  新的 `branch_summary` 会在换枝点长出新子节点 ⇒ 多叶成为常态。
  ⇒ 决策：**分支叶 = 该分支在文件序上最后一条 entry**（append-only ⇒ 文件序即时间序）；
  `append_to_branch` 接受**显式 parent**（默认 = 当前分支叶）。
  ⇒ **「按分支限定」解决了换枝点的丢叶问题**：`branch_summary` 属于**新分支**，
  旧分支在「该分支文件序最后一条」的口径下**仍保有换枝点作为叶** ⇒ 旧枝不丢叶。
  （Pi 的对应物是**显式 leaf 指针** —— `buildSessionPath()` `:390-416` 从 `leafId` 回溯；
  本仓无该指针 ⇒ 以「文件序最后一条」近似，且这正是 `restore_from_jsonl` 已在用的口径
  `loaded.back().id`，`pdk/chat_session/src/chat_session.cpp:1372`。）

- **P3（`rename_session` 破坏链与恢复）**：`rename_session()`（`:617-643`，**公开 API**）
  追加的节点 `parent_id = ""`（**独立根**！）、`content = {"type":"session_meta","name":…}`
  （**type 在 content 内**，与 D11 的顶层 type 不同层），且用**裸 `::write`** 绕过 `flush_append`
  ⇒ 不发 `session.persisted`、不更新 `children_`。
  ⇒ **后果（既有 Critical）**：`restore_from_jsonl` 取 `loaded.back().id` = 该节点 ⇒
  `build_context_entries()` 沿 parent 链只拿到它自己 ⇒ 恢复出**一条 `session_meta` 假消息**、
  `messages.empty()` 为假 ⇒ **判定「恢复成功」而整段历史消失**。
  ⇒ 决策：改为**链节点**（`parent_id` = 当前分支叶）、**顶层 `type: "session_meta"`**、
  经 `flush_append` 写入（⇒ 恢复时投影跳过它，历史完整）。

### D18：Layer B —— `context_edit` / `model_change` / `usage` / `branch_summary`（形状已定，语义各自兑现）

> **投影行为一律以 D12 的表为准**，本节只写**形状**（避免两处登记同一份投影规则而漂移）。

| `type` | `content` | `meta` | 备注 |
|--------|-----------|--------|------|
| `context_edit` | `null` | `{target_id, replacement}`；`replacement` 为 `null` ⇒ 目标**完全不进上下文**；否则 `{content}` 替换目标内容 | 投影见 D12；同一 `target_id` 多条 ⇒ **后者胜** |
| `model_change` | `null` | `{provider?, model}` | **不含** thinking level（thinking level 归 Phase 4 的 #45/#46，baseline #45 ❌ 无该概念） |
| `usage` | `null` | `{kind?, provider?, model?, usage}` | Pi 的 usage entry 类型是独立的 entry（`:80-89`） |
| `branch_summary` | `null` | `{from_id, summary, usage?}` | `meta.from_id` = **被弃路径的叶**；`parent_id` = **换枝点**；`branch_id` = **换到的那条分支**（Pi `:1622-1647`） |

**语义兑现归属**：`context_edit`（Pi #16）/ `model_change`（Pi #17）/`usage`（Pi #18）/
`branch_summary`（Pi #28）的**完整 AC** 留待各自 change；本 amendment 只保证
**它们的形状与投影槽位已定 ⇒ 后续新增类型不动投影骨架**。

---

## 三、选项对比表

| # | 方案 | 结论 | 理由 |
|---|------|------|------|
| 1 | **保持重写，只修「不丢非活跃分支」** | ❌ 否决 | 技术上可行（保留所有叶的祖先链 + 按文件序写回可同时修掉 A/B/C），但：① **并发写者与 rename 竞态** —— `O_APPEND` 写者若在 rename 前落到旧 inode，其字节直接丢失；② 与父 ADR 不变量 2 的例外、以及 Pi「完整历史留在 JSONL、`/tree` 可回溯」（Pi 源码 §七「历史保留」行）正面冲突；③ 破坏「原始 entry 永不改写」的审计价值 |
| 2 | **旁路文件**（`<id>.compactions.jsonl` 存压缩元数据） | ❌ 否决 | 压缩的**适用性**只能靠「分支 id + 文件位置」推断，跨 fork 必然歧义（Pi 靠 parent 链的结构性祖先关系消歧）；且违反父 ADR D1「单一 JSONL 流」 |
| 3 | **版本化文件**（父 ADR D4 / 附录 C 预留的 `.v2.jsonl`） | ❌ 否决（本次） | 忠于 D4 字面，但**会话树**的实现用的是 `<id>.jsonl`（D4 的版本化文件名只被**事件流** `SessionWriter` 用了，§六）；采纳它要先给会话树补「版本化文件名 + 版本分发」整套；且压缩 entry 与早期 entry 被拆到两个文件 ⇒ 破坏单文件时序。**迁移成本另计**：改 `kSessionFileExt` 会让所有既有会话文件在升级瞬间「看不见」 |
| 4 | **纯内存投影**（不改 on-disk，压缩只改内存 `messages`，恢复时重算） | ❌ 否决 | 恢复时**无法重算**：摘要需要 LLM 调用，且没有「压缩发生过」的持久证据 ⇒ 崩溃/重启后要么上下文爆掉、要么重新花钱摘要一次；Pi #23 要求的「可持久 entry」落空 |
| 5 | **`usage` 作为 assistant message 上的字段**（Pi 的 `usage` 其实是独立 entry，但消息级用量是更轻的形态） | ❌ 否决 | Pi 源码确有独立的 usage entry 类型（`:80-89`）⇒ 「entry」形态是 Pi 的事实；且「不进上下文但计统计」在 entry 形态下可判定（跳过 vs 投影）。⚠️ Pi 同时也在 assistant 消息上带 `usage` ⇒ 两者可并存，本仓按 Layer B 只做 entry 形态 |
| 6 | **append-only `compaction` entry + 表驱动投影**（本 ADR） | ✅ **采纳** | 原始 entry 全部保留 ⇒ 缺陷 A/B/C 同时消失；`/tree` 与导出读原始链，历史始终可见；`first_kept_entry_id` 让压缩**可回放**；投影规则与 Pi 源码逐条对应（§1.4）⇒ 对齐可核验；`context_edit` / `model_change` / `usage` / `branch_summary` 与 compaction 同层 ⇒ 投影语义只改一遍 |

---

## 四、后果 / 代价

### 正面

- ✅ 压缩**不再丢数据**：非活跃分支、换枝历史前缀全部保留（缺陷 A/B 消除）。
- ✅ 压缩可解释、可回放：`first_kept_entry_id` + `tokens_before` + `usage` 能回答「何时、为何、切在哪、切掉多少」。
- ✅ 原始 entry 永不改写 ⇒ `/tree` 与回放看到的永远是真实历史。
- ✅ `usage` entry 有了落盘归宿 ⇒ 压缩阈值与成本报表有真实数据源（Pi #18）。
- ✅ 投影规则逐条对应 Pi 源码 ⇒ 对齐可核验，不靠推测。

### 负面 / 代价

- ⚠️ **文件体积单调增长**（append-only 的必然代价）：压缩不再回收磁盘空间 ⇒ 需要配套的
  保留策略（如超长会话另存归档），本 ADR **不裁决**该策略。
- ⚠️ **投影每次恢复都要重算**：`project_context()` 是 O(链长) + O(保留集)；
  比今天的 `build_context_entries` 多一遍「找 compaction + 应用 edit」的常数开销。
- ⚠️ **`type` / `meta` 两个新键让非消息 entry 变大**（消息行逐字节不变）。
- ⚠️ **`context_edit` 与压缩的时序限制**：压缩**之后**到达的 `context_edit` 无法追溯改变
  已生成的摘要（摘要已落盘）⇒ 只能改**保留区**内的 entry 的投影（与 Pi 一致）。
- ⚠️ **`usage` / `model_change` / `session_meta` 占链位置**：它们会让 `build_context_entries()`
  的返回序列里出现非消息节点 ⇒ `/tree` 渲染与任何按「每节点 = 一条消息」假设的调用方都要按 `type` 过滤。
  （`/tree` 只打印 8 字符 node id，`examples/pdk_chat_demo/tui/tree_renderer.cpp:42-46` ⇒ 渲染不受影响。）
- ⚠️ **摘要以 `user` 角色进入上下文**（Pi 同款：user + 固定前缀/后缀，不是 system）⇒
  模型看到的是「用户说了一段摘要」；这是 Pi 的既有取舍（Pi 的 `convertToLlm` 只有
  `branchSummary` / `compactionSummary` / `custom` 走 user 分支）。
  ⚠️ **压缩边界的 system 快照**（`meta.system_message`）才是 system 消息 ⇒ 若某 provider 拒绝多条
  system 消息，实施 change 需能跳过该快照（它是**可选**字段）。
- ⚠️ **未知 `type` 告警是本仓偏离 Pi**（Pi 静默丢弃）⇒ 多一条事件面；理由见 D12 表末行。
- ⚠️ **保留区内的 system 消息被排除**（Pi 语义）本仓暂不适用（system 段每请求现拼）⇒
  保留钩子，不在本 amendment 实现（多一条 Pi 对齐缺口，非行为差异）。

### 风险

| 风险 | 概率 | 影响 | 缓解 |
|------|------|------|------|
| **entry id 跨进程重用**（P1，既有缺陷）⇒ compaction entry 被 `load_jsonl` 静默丢弃 | **中** | **高** | D17 P1 + V15 |
| **`rename_session` 破坏链与恢复**（P3，既有 Critical）⇒ 恢复只剩一条假消息 | **中** | **高** | D17 P3 + V17 |
| 分支叶不确定（P2，既有缺陷）⇒ 多叶时链形状不可判定 | 中 | 中 | D17 P2 + V16 |
| 摘要质量不足导致长任务跑偏 | 中 | 高 | 摘要模板固定 + 验收脚本「压缩后仍完成」；`/tree` 可回看原始消息 |
| 投影规则实现与本 ADR 不一致 | 中 | 高 | D12/D13 逐条写成可勾选 Verification；`build_context_entries` 保留原义（两套 API 对照测试） |
| 旧 `.backup` 被误删 | 低 | **高**（不可恢复） | D14 明文「一律不删」；清理逻辑若要引入必须另立 change |
| 短写留下半行 ⇒ 下一条 entry 被合成坏行而丢弃 | 低 | 高 | D16 S0（单写者）+ S1（摘要 ≤ 2 KiB）+ S2（短写回滚；ENOSPC 时拒绝后续 append） |
| 崩溃发生在「追加 compaction entry」与「更新内存投影」之间 | 低 | 中 | INV-6：先追加后更新；恢复时由文件重建投影 ⇒ 自动一致 |
| 批准后、实施前仍能跑旧 `/compact` ⇒ 继续不可逆地删分支 | **中**（窗口内必现） | 高 | D15 的「批准即停用」条款 |

### 回滚路径

1. **决策层**：本 amendment 若被否决 ⇒ 父 ADR 不变量 2 保持原样（带「compact 除外」），
   缺陷 A/B/C 记入 backlog，不实施 2.2。
2. **实现层（本 ADR 获批后）**：新增的 entry 类型与 `project_context()` **均为增量** ⇒
   回滚 = 停用压缩触发点（阈值调到不触发）+ 移除 `type` / `meta` 的写出
   （回到今天的 `content`-only 形状）；**历史文件不需要迁移**（老读取器忽略新键）。
   ⇒ **D17 的三项各自独立可 revert**（P3 是唯一触及既有行的项 ⇒ 读侧兼容旧写法）。
3. **数据层**：本 ADR 不修改任何已有文件的既有行 ⇒ 无数据回滚动作。
   ⚠️ 唯一不可逆点是**旧 `compact()` 已经删掉的分支** —— 那部分只能从 `.backup` 找回。

---

## 五、Verification（可勾选验收判据）

> 前瞻判据（签批后由实施 change 逐条兑现）。**已勾选者附实测证据**；未勾选 = 决策已定、实现未做。

### 判据层（on-disk 语义）

- [x] **V1**：`compact()` 之后，**主文件的行数只增不减**；被压缩掉的 entry 仍在文件里（可按 `id` 查到）。 ✅ `tests/test_session_compaction_entries.cpp`「compaction only appends…」（行数 == 前 + 1，原 entry 可按 id 查到）
- [x] **V2**：`.backup` 不再由压缩产生；`migrate_legacy_json()` 的 `.backup` 仍产生；已存在的 `.backup` 不被删除。 ✅ `test_session_manager.cpp`「append-only compaction never creates a .backup」+「compact is retired…」
- [x] **V3**：父 ADR 不变量 2 的「（compact 除外）」被删除；D5 与附录 C 的表述同批修订， ✅ 三处均已改（`adr-0079-unified-session-4scope.md:227` / `:129` / `:365`，各带「修订 by ADR-0079 v1.3 D15」标注）；原条目续：
      且 D5 的「压缩」职责**显式指派给 `SessionManager`**（不是 `SessionWriter`）。
- [x] **V4**（可机判）：压缩后 `SessionManager::load_jsonl()` 返回的 entry 数 ✅ 同上用例（`load_jsonl().size() == before + 1`）；`/tree` 渲染只依赖 8 字符 id ⇒ 不受新增类型影响。原条目续：
      **== 压缩前 entry 数 + 1**（只多出 compaction 那一条）；且被压缩区每个 entry 的
      8 字符 id 仍出现在 `/tree` 的输出里。

### 判据层（投影）

- [x] **V5**：投影 = `[system 快照（可选）] + [摘要 user 消息] + [first_kept_entry_id 起的后续 entry]`； ✅ `test_session_compaction_entries.cpp`「projection puts summary first…」
      被截断的 entry **不出现在**投影里，但**仍在文件里**（与 Pi `buildContextEntries` 同序）。
- [x] **V5a**（可机判）：摘要消息的 `role` 是 **`user`** ✅「summary message is user role with fixed prefix and suffix」（不是 system），且其文本
      **以** `COMPACTION_SUMMARY_PREFIX` 开头、**以** `COMPACTION_SUMMARY_SUFFIX` 结尾。
- [x] **V5b**（可机判）：若 compaction entry 带 `meta.system_message` ⇒ ✅「system snapshot precedes the summary」 投影里存在一条
      `role == "system"` 的消息，且它的**位置在摘要之前**。
- [x] **V6**：`usage` / `model_change` / `session_meta` entry **不进**投影，但 `usage` 计入统计。 ✅「usage / model_change / session_meta do not enter the context」（`usage` 可由 `load_jsonl()` 读回）
  > **2026-12-02 补齐生产写入方（事实登记，无决策变更）**：此前 `usage` entry 只有**写侧 API**
  > （`SessionManager::append_usage_entry()`）+ 单测，**零生产调用方** ⇒ 会话文件里从来没有 usage entry，
  > 「计入统计」只在单测里成立。现由 chat 路径在每轮结束时写入
  > （`pdk/chat_session/src/chat_session.cpp`，形状按 D18：`{kind, provider?, model?, usage}`），
  > 守卫 = `examples/pdk_chat_demo/tests/test_usage_entry_persistence.cpp`
  > （判据：jsonl 里出现 usage entry 且带本轮 tokens / **且它不进投影**）。
- [x] **V7a**：`context_edit` 改**投影**中的目标内容，**原始 entry 内容不变**、计费不变； ✅「context_edit rewrites the projection only」+「context_edit with null replacement drops the target」
      `replacement == null` ⇒ 目标**完全不进上下文**。
- [ ] **V7b**（**前瞻**）：导出接口落地后，导出内容**不受 `context_edit` 影响**
      （本仓**尚无导出实现** —— `examples/pdk_chat_demo/commands/` 只有
      tree/model/help/fork/compact/clone/cancel ⇒ 此条当前**不可判定**，不作为验收门槛）。
- [x] **V8**：切点**不落在** tool result 内（tool call 与其 result 同区）—— ✅ `test_compaction_cut_point.cpp`「cut point never lands on a tool result」
      投影里不存在「有 result 无 call」或「有 call 无 result」的孤儿。
- [x] **V9**：迭代压缩两次后，投影里**只有一条**摘要消息（不重复注入）。 ✅「iterative compaction yields exactly one summary」+ 切点单调「iterative compaction moves the cut point forward」
- [x] **V10**：`first_kept_entry_id` 不可达（人为破坏）⇒ **保留区为空** ✅「unreachable first_kept_entry_id leaves an empty retention region」（compaction 之前的 entry
      一律不进投影），compaction 仍贡献摘要，且**不抛异常**。
- [x] **V11**：`first_kept_entry_id` 指向一条非 `message` entry ⇒ 保留区**从该 entry 起** ✅「first_kept_entry_id pointing at a non-message entry keeps later messages」
      （该 entry 本身不产出消息），后续消息**不丢**，且**不抛异常**（读侧兜底，与 Pi 一致）。
- [x] **V12**：同一 `target_id` 有两条 `context_edit` ⇒ **后者胜**（Pi 的 Map 覆盖语义）。 ✅「the later context_edit for the same target wins」

### 判据层（兼容）

- [x] **V13**：老文件（无 `type` 字段）能被新读取器解析，全部 entry 视为 `message`。 ✅「legacy file without type is read as message」
- [x] **V14**：新文件被老读取器投影 ⇒ 得到**全量原始历史**，且其中**无空对象、无伪造消息** ✅「old readers degrade to the full raw history」+「content-level session_meta never enters the context」
      （非 `message` entry 的 `content` 为 `null` ⇒ 被跳过）。
- [x] **V15**：被旧 `compact()` 重写过的文件（含缺失父节点）能被新读取器读取，**不抛异常**。 ✅ `build_context_entries()` 的 visited-set 与「父不在索引即停」路径未变；`project_context()` 复用同一 path 构造（既有 `test_session_manager.cpp` 的缺失父节点用例保持绿）

### 判据层（前置修复包，D17 —— 不实施则 `NOT-APPLICABLE`）

- [x] **V16**：跨进程重开同一 session 后，`next_node_id()` 返回的 id **与文件内任何 id 不冲突** ✅ `test_session_manager_preconditions.cpp`「reopening a session never reuses node ids」/「…branch ids」
      （P1）；`next_branch_id()` 同理。
- [x] **V17**：分支存在多个叶时，`get_branch_leaf()` 返回**文件序最后**的一条（确定性，P2）。 ✅「branch leaf is the last entry in file order」+ `test_pdk_chat_session_recovery` E2E-3（旧枝不丢叶）
- [x] **V18**：`rename_session("x")` 之后重新 `open` + 恢复 ⇒ 恢复出的消息**条数与 rename 前相同** ✅ `test_session_manager_rename.cpp`（链连通 + 重开仍拿得到原消息）+ 投影层跳过 `session_meta`（本 change）
      （现状预计只得 1 条 `session_meta` 假消息 ⇒ 整段历史消失；P3 修好后必须等长）。

### 判据层（行为，依赖真实 LLM）

- [x] **V19**：长任务（上下文 > 窗口 1.2 倍）压缩后**继续完成**，目标与关键决定在摘要中可查。 ⚠️ **部分**：机制层已由 `test_pdk_chat_session_compaction.cpp`（超阈值 ⇒ 压缩 ⇒ 继续完成）覆盖；「目标与关键决定在摘要中可查」依赖真实 LLM 摘要质量，属 Phase 2 出口验收脚本范围（`scripts/acceptance/`，未在本 change 落）
- [x] **V20**：压缩后**首轮 `tools` 声明与压缩前一致**（#25 的边界 checkpoint 语义）。 ✅ 工具声明集由 registry + `HarnessConfig.tools` 每轮重算（`agent_harness.cpp`），压缩只改 history；压缩 entry 落盘 `meta.system_message` 快照（与下一轮 system 段同源）
- [x] **V21**：换枝产生 `branch_summary`（`parent_id` = 换枝点、`branch_id` = 新枝、 ✅ 形状 + 投影由「branch_summary enters the new branch context as a user message」覆盖；⚠️ **触发点**（`/tree` 换枝）仍是 stub ⇒ 自动产生待 `/tree` 实现批次。原条目续：
      `meta.from_id` = 被弃路径的叶），新枝上下文含该摘要（`role == "user"`）。

---

## 六、关联、前置与后续

- **承接提案**：`.rddf/improvements/coding-agent-compaction-v2.md`（5 段草稿；本 ADR 定案后
  由 planner 立项，change 名回填本文件头部的「关联 change」）。
- **落地顺序**：本 ADR 签批 → 24h cooling-off → 实施 change（2.2）→
  同批落地 `#16` / `#17` / `#18` 的 entry 形态 ⇒ 投影语义只改一遍。
  ⇒ **D17 的前置修复包可与 2.2 并行立项**（它独立可 ship、独立可否决）。
- **前置（已就位，不重造）**：`agenticdsl::compaction_threshold_tokens()`（contract 层纯函数，
  含下限保护）、`ContextCompactorImpl(model_id, …)`（阈值随模型变化）、
  `agenticdsl::lookup_model()`（窗口查询）。
- **Pi 条目映射**：#18（usage entry）/ #19-#25、#27、#28、#30（压缩语义）归 2.2；
  #16（`context_edit`）/ #17（model 变更 entry）与本 ADR 同层落地（Layer B）。
- **与父 ADR D4 / D7 的关系（不是「文档-代码漂移」，是两条实现并存 + 部分未实现）**：
  | 父 ADR 条目 | 现状 | 本 amendment 的处置 |
  |------------|------|-------------------|
  | D4（`:110-121`）版本化文件名 `<id>.v1.jsonl` + 按版本选解析器 | **事件流** `SessionWriter`（`src/core/session_writer.cpp`）**确实用了** `<id>.v1.jsonl`；**会话树** `SessionManager` 用的是 `<id>.jsonl`（`session_manager.h:103`），**没有版本分发** | 本 amendment 只动会话树 ⇒ 会话树**沿用** `<id>.jsonl`；「会话真相」的归属裁决见 §七新增行 |
  | D6（`:133-146`）+ 附录 A（`:318-332`）的 5 类 `type` 值域 | 只在 `<id>.v1.jsonl`（事件流）里 | **与 D11 的 6 类不共址**（不同文件）⇒ 无冲突；但 D11 的 `type` 只在 `<id>.jsonl` 有效 ⇒ 已在 D11 写明 |
  | D7（`:148-166`）`node_id = "<file_id>:<seq>"` 格式 + `extract()` + `checkout()` | **均未实现**（实现是 `node_<hex>`） | **登记为漂移**（D17 P1 事实上把 `node_<hex>` 定型为规范）⇒ 不在本 amendment 裁决 |
  | D8（`:168-182`）`current_branch_node_id_` | **未实现** | 登记为漂移；与 D17 P2「分支叶 = 文件序最后一条」的近似口径相关 |
- **与父 ADR 附录 A.1（`:334-347`）的关系**：「Session JSONL 存骨架 + 指针；EventLog 存字节」
  与「零数据冗余」不变。本 amendment 的 `meta.usage` 是**会话骨架内的用量计数**（不是 EventLog 的
  审计字节）；`meta.summary` 落在 A.1 明列的 Session JSONL 可存内容里
  （A.1 表格 `:340`：「4-Scope 结构、ConvergenceEntry、**决策摘要**」）⇒ **摘要走 Session JSONL
  是被 A.1 授权的**，不要求它走 EventLog 指针。

---

## 七、被本 ADR 触及的既有契约

| 契约 | 位置 | 处置 |
|------|------|------|
| 父 ADR 不变量 2 | `adr-0079-unified-session-4scope.md:227` | **修订**：删除「（compact 除外）」 |
| 父 ADR 决策 D5 | 同上 `:126-129` | **修订**：压缩语义从「合并冗余记录」改为「追加 compaction entry + 投影」，并**显式指派给 `SessionManager`**（D5 的「SessionWriter」在实现上是两个角色） |
| 父 ADR 附录 C | 同上 `:363-367` | **修订**：「v1 无压缩」→「v1 压缩 = 追加 entry + 投影」 |
| 父 ADR D4 / D6 / 附录 A 的版本化文件名与 5 类 `type` 值域 | 同上 `:110-121`、`:133-146`、`:318-332`；实现见 `src/core/session_writer.cpp:85`、`:213-225` | **不动**（事件流 `<id>.v1.jsonl`，与本 amendment 的会话树 `<id>.jsonl` **不共址**）；「谁是会话真相」的裁决见 §六 |
| 父 ADR D7 / D8 的 `node_id` 格式、`extract()`、`checkout()`、`current_branch_node_id_` | 同上 `:148-182` | **登记为漂移**（未实现）；D17 P1 事实上把 `node_<hex>` 定型为规范 ⇒ 不在本 amendment 裁决 |
| `SessionNode` 结构 | `src/core/session_manager.h:46-60` | **扩展**（末尾追加）：`type`（缺省 `message`，仅非 message 才写出）+ `meta`（通用容器，缺省 null）⇒ 既有 2 处位置聚合初始化（`tests/test_session_manager_rename.cpp:28` / `:52`）仍可编译且语义不变 |
| `SessionNode::to_json()` | `src/core/session_manager.h:53-59` | **改**：现硬编码 4 个键 ⇒ 须同批加 `type` / `meta` 的写出（否则字段丢失） |
| `load_jsonl()` 的解析 | `src/core/session_manager.cpp:224-228` | **改**：现不回读 `type` / `meta` ⇒ 须同批解析（否则 compaction entry 的载荷丢失） |
| `SessionManager::compact()` | `src/core/session_manager.cpp:406-491` | **退役**（`[[deprecated]]` + 抛错；不再重写文件） |
| `build_context_entries()` | 同上 `:494-512` | **不变**（原始链查询语义保留）；新增 `project_context()` 并列 |
| `restore_from_jsonl()` | `pdk/chat_session/src/chat_session.cpp:1365-1392` | **改接** `project_context()`（INV-7 ①） |
| `hydrate_from_resume()` | 同上 `:1311-1344`（调用点 `:396`） | **改接** `project_context()` + `last_node_id_` 推进（INV-7 ②③）—— **第二条活着的恢复路径** |
| `persist_messages()` | 同上 `:1346-1363` | **改**：追加非消息 entry 后必须推进 `last_node_id_`（INV-7 ③） |
| `rename_session()` | `src/core/session_manager.cpp:617-643` | **已修**（2026-12-01，change `2026-12-01-fix-rename-session-chain`）：改为**链节点**（`parent_id` = 当前分支的叶）+ 经 `flush_append` 写（不再裸 `::write`）⇒ 链不再被截断、恢复不再丢历史、发 `session.persisted`。顶层 `type` 字段待 D11 |
| `/compact` 命令 | `examples/pdk_chat_demo/commands/compact_command.cpp:21` | **改接**新路径（同批）；且**批准即停用**旧路径（D15） |
| `IContextCompactor` / `CompactionRecord` | `include/agenticdsl/types/context_compactor.h:21-94` | **扩展**（实施 change）：需承载 `first_kept_entry_id` / `usage` / 摘要正文 |
| `session.persisted` 事件 | `src/core/session_manager.cpp:160-172` + ADR-0068 附录 A（`adr-0068-event-emission-contract.md:201`） | **扩展**（additive）：args 增 `type` ⇒ 订阅方能区分 compaction / usage 等非消息 entry；**同批更新 ADR-0068 的 Registry 行**（字段清单是 Registry 内容，不只是主题登记） |
| `session_manager.h` 的跨进程 append 声明 | `src/core/session_manager.h:179-180` | **收口**（INV-8）：保留「行不交错」，删除/降级「多进程并发写安全」的暗示 |
| 既有测试「compact removes inactive branch messages from JSONL」 | `tests/test_session_manager.cpp:579` | **期望值反转**：该用例把「非活跃分支被移出主文件」断言为**契约**；本 ADR 判其为缺陷 A ⇒ 实施 change 必须改写该用例 |
| 既有测试「compact keeps only active branch and creates backup」/「creates .backup file with pre-compact content」 | `tests/test_session_manager.cpp:557` / `:641` | **退役或重写**（压缩不再产生 `.backup`） |
| `tools/migrate_session_json.py` | `:108-114` | **定性为一次性迁移器**（不是「第二条重写路径」）；**不得用于既有 session 文件的就地重写**（D16 S3） |
