# Tasks — ADR-0092 §D3 的 B6 核对

## Phase 1 — 逐项核对（6 取代 + 1 登记）

- [x] **T1.1 #1**：`phase4-mcp-client/design.md:168` 原文**实测存在**；登记见
      `docs/active-status.md` §ADR-0092 表 #1 行
- [x] **T1.2 #2**：`design.md:125` 原文实测存在；登记见表 #2 行
- [x] **T1.3 #3**：`tasks.md:57`（8b）原文实测存在；登记见表 #3 行
- [x] **T1.4 #4**：`tasks.md:58`（8c）原文实测存在；登记见表 #4 行
- [x] **T1.5 #5**：`spec.md:91-95` 原文实测存在；登记见表 #5 行
- [x] **T1.6 #6**：`spec.md:125-130` 原文实测存在；登记见表 #6 行
- [x] **T1.7 登记**：`docs/active-status.md` 的「不复用 ADR-0004 的 `Deny` 编码」段 +
      守卫 `test_mcp_tool_registry.cpp` 的 `ADR-0092 A5/A6` 实测存在

## Phase 2 — 核对两条「形态约束」

- [x] **T2.1** spec delta 形态：`git ls-files openspec/specs | grep -ci mcp` = **0**
      ⇒ 无基线 ⇒ MUST 用 `## ADDED Requirements`；实测 4.3 change 的 spec 头**确实是**
      `## ADDED Requirements`（**不是** `## MODIFIED`）
- [x] **T2.2** 归档正文不动：`git log -- openspec/changes/archive/2026-12-05-phase4-mcp-client/`
      = **1 个 commit**（只有归档那一个）⇒ 未被事后改动

## Phase 3 — 订正核对中暴露的过期表述

- [x] **T3.1** `docs/adr/adr-0092-external-tool-security-defaults.md` §D3 的「现状订正」
      ⇒ 订正「命令侧仍现造元数据、`node_executor` 仍现造元数据」（**已过期**，`7868cf99` 已修）
      并把「路径 3 不成立」的**理由**换成真实剩余缺口（裸 coordinator 无 exposure 分支）
- [x] **T3.2** `docs/active-status.md` §ADR-0092 表 #5 行 ⇒ 同步换依据
- [x] **T3.3** 4.3 归档 spec ⇒ 加**只含注释**的可追溯注记（Requirement 段 + Scenario 段各一）
      ⇒ 不改任何判定文字

## Phase 4 — 勾 B6

- [x] **T4.1** ADR-0092 §Verification 组 B 的 **B6 行** ⇒ `[ ]` → `[x]` + 记录取证
      （6 项取代义务 + 1 项登记的逐项出处 + 两条形态约束的核对结果）
- [x] **T4.2** ADR-0092 元数据「关联 change」行 ⇒ 补本 change 的指针
      （B6 现在已核 ⇒ 那一行的「B6 部分未核」也要一起订正）

## Phase 5 — 门禁

- [x] **T5.1** `python3 tools/adr_lint.py` ⇒ ✓
- [x] **T5.2** `python3 tools/docs_drift_audit.py` ⇒ **0 DRIFT 0 WARNING**
- [x] **T5.3** `python3 tools/gen-improvement-index.py --check` ⇒ ✓（101 份）
- [x] **T5.4** `openspec validate --strict` ⇒ valid
- [x] **T5.5** 覆盖率口径**不动**（as-built §三.2 保持 `65.5/81 = 80.9%` / O1 60）

## Phase 6 — 收口

- [x] **T6.1** 归档（`git mv` 单目录 + `git add -f`）
- [x] **T6.2** commit（`[Reverse Indicator]` 五字段）；`git add` 与 `git commit` 分两次调用
- [x] **T6.3** push 前问用户

## 执行记录

> 填实测数据。

### Phase 1 — 逐项核对（实测，6 取代 + 1 登记 = **7/7 全部落地**）

| # | 被取代原文的**实测**（打开归档文件按行号定位） | 现行结论的实测位置 | 判定 |
|---|---|---|---|
| 1 | `openspec/changes/archive/2026-12-05-phase4-mcp-client/design.md:168` ⇒「外部工具的审批默认档位是否需要写成 **ADR 级决策**（本设计取「一律走审批门」，**属实现选择**）」✅ 存在 | `docs/active-status.md` §ADR-0092 表 #1 行 | ✅ 落地 |
| 2 | 同 `design.md:125` ⇒「`exposure` \| `ToolMetadata::exposure` \| 复用 **1.4** 的四档（direct / model_only / deferred / hidden）」✅ 存在 | 表 #2 行 | ✅ 落地 |
| 3 | 同 `tasks.md:57`（8b）⇒「**审批门真的生效**的凭证 = `ToolMetadata::exposure == kModelOnly`…」✅ 存在 | 表 #3 行 | ✅ 落地 |
| 4 | 同 `tasks.md:58`（8c）⇒「**[冲突待裁]** design **D5** 允许 server 级 `exposure` 取 1.4 四档…」✅ 存在 | 表 #4 行 | ✅ 落地 |
| 5 | 同 `specs/phase4-mcp-client/spec.md:91-95` ⇒「使 MCP 工具与宿主自有工具**同权**受治理（声明集、参数校验、**审批**、hook、审计、输出截断）」✅ 存在 | 表 #5 行 | ✅ 落地（**依据需换**，见 Phase 3） |
| 6 | 同 `spec.md:125-130` ⇒「#### Scenario: 工具受审批门约束 … AND MUST NOT 执行工具」✅ 存在 | 表 #6 行 | ✅ 落地 |
| 登记 | `docs/adr/adr-0004-toolregistry-security.md:825` 的 `Deny → {true,true,true,true}` ✅ 存在 | `docs/active-status.md` §ADR-0092 的「1 项登记」段 + 守卫 `test_mcp_tool_registry.cpp` 的 `ADR-0092 A5/A6` | ✅ 落地 |

⇒ **6 条引用的行号全部准确**（引用**没有漂移**）—— 这是核对的主要风险点，实测排除。

### Phase 2 — 两条形态约束（实测）

| 约束 | 实测 | 判定 |
|---|---|---|
| **spec delta 的形态**：`openspec/specs/` 下无 `phase4-mcp-client` 基线 ⇒ MUST 用 `## ADDED Requirements` | `git ls-files openspec/specs \| grep -ci mcp` = **0**（无基线）⇒ MUST 用 ADDED；实测 4.3 change 的 spec 头**确实是** `## ADDED Requirements`（`grep -n "^## \(ADDED\|MODIFIED\) Requirements"` 只有 ADDED 一行） | ✅ 形态正确 |
| **归档正文不动** | `git log --oneline -- openspec/changes/archive/2026-12-05-phase4-mcp-client/` = **1 个 commit**（`52b1d0b0` 归档那一个）；`git log --since=2026-12-07 -- <该目录>` = **空** ⇒ 未被事后改动 | ✅ 遵守 |

### Phase 3 — 订正过期表述（实测发现 3 处）

| # | 位置 | 过期内容 | 订正为 |
|---|---|---|---|
| 1 | `docs/adr/adr-0092-external-tool-security-defaults.md` §D3 的「现状订正」 | 「命令侧仍现造元数据、`node_executor` 仍现造元数据」⇒ **已过期**（`7868cf99` 把两侧都改成真查注册表） | 订正 + 把「路径 3 不成立」的**理由**换成真实剩余缺口：**裸 `ToolCoordinator` 没有 exposure 分支**（`tool_coordinator.h:75-77` vs `coordinator_backend.cpp:106-111`）⇒ `kModelOnly` 的 MCP 工具在路径 3 上不 fail-closed |
| 2 | `docs/active-status.md` §ADR-0092 表 #5 行 | 同上（路径 3 的缺口理由） | 同步换依据（并补 `2026-12-08-fix-node-executor-caller-layer` 使路径 3 **能**走到审批门这一事实） |
| 3 | 4.3 归档 spec（`specs/session-trust-gate/spec.md`） | Requirement 段的说明 + Scenario「路径 3 的**元数据**缺口」（GIVEN 写着「元数据是**现场构造**的」） | 加**只含注释**的可追溯注记（两处）⇒ **不改任何判定文字**，且指向 ADR + active-status 的权威表述 |

⚠️ **结论未变**：「同权」仍在**路径 1/2** 成立、路径 3 仍是已知缺口 ⇒ §D3 的 #5/#6 降级**继续有效**、
§D2 的解除条件**仍未满足**。**换的是依据，不是结论。**

### Phase 4 — 勾 B6

- [x] **T4.1** ADR-0092 §Verification 组 B 的 B6 行 ⇒ `[x]` + 逐项取证表 + 两条形态约束的核对结果
      + 「结论未变、依据已换」的说明
- [x] **T4.2** ADR-0092 元数据「关联 change」行 ⇒ 补三个落地 change 的指针
      （`2026-12-08-adr-0092-group-b-implementation` / `2026-12-08-fix-node-executor-caller-layer` /
      `2026-12-08-adr-0092-b6-verification`），并订正「B6 部分未核」的旧措辞

### Phase 5 — 门禁（实测）

| 项 | 实测 |
|---|---|
| `tools/adr_lint.py` | ✓ |
| `tools/docs_drift_audit.py` | **0 DRIFT 0 WARNING** |
| `tools/gen-improvement-index.py --check` | ✓（101 份） |
| `openspec validate --strict` | valid |

覆盖率口径**不动**（as-built §三.2 保持 `65.5/81 = 80.9%` / O1 60）。
