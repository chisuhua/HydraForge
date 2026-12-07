# 待裁项处置方案 —— oracle → critic 审查留痕

> **日期**：2026-12-07｜ **对象**：Pi 对齐 7 个待定项的**处置方案**（非代码 diff）
> **审查链**：oracle `ses_db3d117adffe8d2kXI3exLCxQn`（`判定: APPROVE`）
> → critic `ses_db3c97cb2ffe40OfO4iGZBH1Es`（**REJECT**，1 BLOCKER + 6 SHOULD_FIX，`mergeable: no`）
> **预算**：本方案第 1 轮 critic 已用；**闭合复审 deferred 到 D4 ADR 落笔那一轮**
> （§审查配对 architect 行：BLOCKER 闭合由 ADR 的 oracle→critic 一并验），**不静默当作已过**。

## 1. 这条链改变了什么（先记结论，免得后来人以为方案是拍脑袋来的）

| 项 | 我最初的判断 | 审查后的判断 | 谁纠正的 |
|---|---|---|---|
| **R-5** | 「实现偏离设计 ⇒ 是 bug，实施方可自决翻转」 | **错**。实现与设计**一致**，矛盾在 design vs Pi ⇒ 属**作者裁决的设计变更**，不得由实施方自决 | oracle 提出，调用方回读原文独立复核确认 |
| **R-1** | 「维持现状 + 加 `head=` 样本」 | 措辞自相矛盾（加样本**就是**改错误文案）。改为：**判定语义不变**，仅补归因样本；触发条件改硬 | critic |
| **R-4** | 「生效 spec 已锁死允许集合」 | **伪前提**。MCP 无生效 spec（见 §3 取证）⇒ 落点必须是新 change 的 `## ADDED` | critic（BLOCKER） |
| **单元 B / T2.5** | 「动公开头 ⇒ 需 architect 确认措辞」 | **错**。`src/common/tools/registry.h` 不是公开契约头（公开面在 `include/agenticdsl/`），且 `itool_registry.h` 无任何并发承诺 ⇒ 不需 ADR、不触 PDK 同步 | critic |
| **push** | 「建议推送」 | 改写为「**待作者确认后**推送；本轮不推」——原措辞会被执行方读成自决授权 | critic |
| **R-3** | 一份 ADR 装 D4 + exposure + 描述取值 | **拆两篇**：①「安全默认 + exposure 允许集合」一篇 ADR；② title/description 取值降级为该 change 的 design 决策 | critic（一文档一决策） |
| **R-2** | 不做（理由偏口味） | 理由改成**可判据**（跨仓耦合 + 该资产未被本仓任何测试引用） | critic NIT |

## 2. critic BLOCKER 与逐条应答

**BLOCKER（arch/通用兜底）**：「生效 spec 已锁死」是把**未决写成已决**，且会导致
R-5/D4 的 spec delta 误用 `## MODIFIED`（基线不存在 ⇒ 归档失败）。

- **处置：已修**。方案口径改为「MCP 暴露度约束从未提升为生效 spec，唯一规范文本在归档 change 内」；
  R-4/R-5 落点 = 新 change 的 `## ADDED Requirements`；并把该现象登记为治理缺口
  （`rddf-status-governance` 新增第 6 条 What Changes + 一条可判定 AC）。

**SHOULD_FIX（6 条，逐条应答）**

1. **(arch) 一 ADR 三决策点** → **采纳**，拆两篇（见 §1 R-3 行）。若坚持合并则每个决策都要带
   备选表 + 取舍 + 回滚，否则升级为 BLOCKER 2 ——「各一行结论」的写法已踩线。
2. **(arch)「外部工具一律过审批门」须限定路径** → **采纳**。该结论只在 `CoordinatorBackend`
   路径成立（裸 `ToolCoordinator` 无 exposure 分支，已由 `test_mcp_tool_registry` 的
   `MCP governance boundary` 两用例钉住）；且 D4 ADR 必须**显式取代**归档
   `design.md:168`（那里写的是「属实现选择」），否则 ADR 与归档 design 对同一问题给出相反归类。
3. **(plan) R-1 措辞自相矛盾** → **采纳**，已按 §1 改写提案 Impact 段与落地记录段。
4. **(plan) 单元 B 缺一条边界声明** → **采纳**。须在 `tool-registry-read-safety/tasks.md` 登记：
   「**B 的守卫不构成 D4 口径已钉死的证据**」（B 的负向对照只锁并发读 race，不锁
   exposure / 描述取值）⇒ 已列入 Phase 2 待办。
5. **(build) 越权面（push / ADR 写盘）** → **采纳**。push 改为待确认；`docs/adr/` 新增 ADR
   属 architect 权限，builder 不代写。
6. **(build) T2.5 定性错误** → **采纳**（见 §1）。新措辞仍须与 Phase 2 实际落地一致：
   `tasks.md:20` 已禁写「`ToolRegistry` 是线程安全的」，而 `registry.h:92-93` 现文本承诺
   「读路径不加锁」⇒ 改后措辞不得暗示已加锁（与实现的无锁快照读矛盾）。

**NIT（3 条）**：R-2 理由写成可判据 → 已采纳；「公开头」术语统一为「src 内头注释」→ 已采纳；
ADR 内加指向 `design.md:168` 的取代说明 → 记入 D4 会话输入。

## 3. 取证（调用方本人复核，非转述）

```
git ls-files openspec/specs | wc -l              = 28
ls openspec/specs/ | wc -l                       = 116
git ls-files openspec/specs | grep -ci mcp       = 0
git ls-files openspec/changes/archive/2026-12-05-phase4-mcp-client/  = 5   （归档正文入 git）
.gitignore:42-44   openspec/changes/archive/ · config.yaml · openspec/specs/
```

R-5 的三方原文：

- `archive/2026-12-05-phase4-mcp-client/design.md:81`
  = `| description / title | description | **title 缺失时用 description** |` ⇒ **title 优先**
- 同 change `tasks.md:199` = 「**照 D4.2 实现「title 优先，缺失才用 description」**，并用测试把它钉住」
- 本仓 `tests/test_mcp_tool_registry.cpp:318` 注释引设计原文；`src/common/mcp/mcp_registry.cpp:77` 与之一致
- Pi `packages/coding-agent/src/extensions/mcp/tools.ts:139`
  = `tool.description?.trim() || title || 合成兜底` ⇒ **description 优先**

⇒ 结论：实现 == 本仓设计 ≠ Pi。**改它需要作者裁决，不是 bug 修复。**

单元 B 相关的两条：

- `include/agenticdsl/contract/itool_registry.h` grep `线程|加锁|thread|concurren|mutex|mutable|假设` = **0 命中**
  ⇒ 接口头不带并发承诺 ⇒ T2.5 只改 `src/common/tools/registry.h` 注释，不触 contract、不触 PDK 同步。
- `design.md:168` 原文：「外部工具的审批默认档位是否需要写成 **ADR 级决策**（本设计取「一律走审批门」，
  **属实现选择**）」⇒ D4 若升为 ADR 级，必须显式取代这句。

## 4. 现场观察（不确定，如实记）

工作区存在**并发会话**：`/tmp/opencode/asan_probe{,2}.sh` 于 00:47/00:48 新建，内容
`cd /workspace/project/CppTLM` ⇒ **不碰 HydraForge 源文件**（`src/common/tools/` 自 12-03 未变）
⇒ 单元 B 无写冲突。但 `openspec/specs/` 在两次命令之间出现过 `phase4-mcp` 条目又消失、
目录 mtime 在 `12-06_11:13` 与 `10-19_12:08` 之间变动，**原因未查明**；该现象与
`.gitignore:44`「每机临时」定性一致，恰好构成 §3 那条治理缺口的现场证据。

## 5. 交给作者的最小拍板集（2 决策 + 1 确认）

1. **D4 签批**：外部工具审批默认档 + MCP exposure 允许集合（是否维持 `model_only`/`hidden`）；
   含路径限定与对 `design.md:168` 的显式取代。产出 = ADR ①。
2. **R-5 一行**：模型可见描述取值是否改为 Pi 口径（`description`(trim 非空) → `title` → 合成兜底）。
   是 ⇒ ADR ②（或 change 内 design 决策）+ 独立 commit 翻转实现与那条钉住的测试 + `## ADDED` delta。
3. **push 确认**：`d211b671`（单元 A）是否推送 `origin/main`。

其余 4 项（R-1 两件小事、R-2 登记、单元 B 开工、BLOCKER 落点改写）由实施方按默认口径执行，
已在本文件与对应提案/tasks.md 留痕。
