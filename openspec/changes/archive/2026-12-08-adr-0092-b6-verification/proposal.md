# Proposal — ADR-0092 §D3 的 B6 核对（6 项取代义务 + 1 项登记）

## Why

ADR-0092 §Verification 组 B 的 **B6** 是组 B 唯一**未勾**的一项：

> **B6** §D3 的 **6 项取代义务 + 1 项登记**全部落地（逐项清单见 ADR §D3 表）。
> ⚠️ **本轮未核**（属 4.3 change 的 design/spec 文档面）⇒ 记账为「部分/未核」，
> **不得读成「已确认未做」**。

⇒ 只要 B6 没核，ADR-0092 的组 B 就永远挂着「部分/未核」，
下一轮接手的人会**重新怀疑**这 6 项取代关系到底落没落地（这正是本仓 Pattern #10 反复出现的漂移形态）。

## What Changes

1. **逐条核对** §D3 表的 6 项取代义务 + 1 项登记：每项给出**可核对的取证**（文件 + 行号 + 现状）。
2. **核对 spec delta 的形态**（§D3 写死的那条）：`openspec/specs/` 下无 `phase4-mcp-client` 基线
   ⇒ 降级 MUST 写成**新 change 的 `## ADDED Requirements`**（MUST NOT `## MODIFIED`）。
3. **核对「归档正文不动」**：取代关系 MUST 只记录在 ADR + `docs/active-status.md`；
   若需归档侧可追溯 ⇒ **另起一个只改注释的 commit**。
4. **订正核对中暴露的过期表述**（本次发现 3 处，见下）。

### 本次核对**实际发现**的过期表述（这才是这项工作的价值）

核对过程暴露：**ADR-0092 §D3 的「现状订正」**与 **4.3 归档 spec 的 GIVEN 前提**都写着
「路径 3 的元数据是**现场构造**的」⇒ 这条**已过期**：

- `7868cf99`（ADR-0092 B1/B2）已把**两侧**都改成**真查注册表**
  （命令侧 `lookup_tool_metadata()`；`node_executor` `list_metadata()`）；
- `2026-12-08-fix-node-executor-caller-layer` 又修掉路径 3 上 `caller_layer` 缺失导致
  **审批判定到不了**的问题 ⇒ 路径 3 现在**能**走到审批门。

⇒ **缺口仍在，但理由已换**：不再是「元数据丢失」，而是
**裸 `ToolCoordinator` 没有 exposure 分支** ⇒ `kModelOnly` 的 MCP 工具在路径 3 上
**不产生** fail-closed（守卫 `test_mcp_tool_registry.cpp` 的 `MCP governance boundary`）。

⇒ **B6 的结论（「同权」只在路径 1/2 成立）不变**，但**依据**必须换成真实缺口，
否则下一轮会照着过期前提做错决策。

## Acceptance Criteria

- [ ] **AC-1 六项取代义务逐条有取证**：每项给出「被取代原文的**文件 + 行号**」+
      「现行结论的**文件 + 行号**」，且**实测原文确实存在**（不是照抄 ADR 里的引用）。
- [ ] **AC-2 一项登记有取证**：`docs/active-status.md` 的「不复用 `Deny` 编码」段 +
      守卫用例名。
- [ ] **AC-3 spec delta 形态正确**：`openspec/specs/` 无 `phase4-mcp-client` 基线
      （`git ls-files openspec/specs | grep -ci mcp` = 0）⇒ 落地 MUST 是 `## ADDED Requirements`
      （实测确认）。
- [ ] **AC-4 归档正文未被事后改动**：`git log -- openspec/changes/archive/2026-12-05-phase4-mcp-client/`
      只有归档那一个 commit ⇒ 取代关系确实只落在 ADR + active-status。
- [ ] **AC-5 过期表述已订正**：ADR-0092 §D3 的「现状订正」+
      `docs/active-status.md` §ADR-0092 表 #5 行 ⇒ 换成真实剩余缺口。
- [ ] **AC-6 归档侧只改注释**（若改）：4.3 归档 spec 的新增内容 MUST **只含注释**
      ⇒ 不改任何 Requirement / Scenario 的判定文字。
- [ ] **AC-7 B6 勾上**：ADR-0092 §Verification 组 B 的 B6 行 ⇒ 改为 `[x]` + 记录取证。
- [ ] **AC-8 门禁**：`adr_lint` ✓ / `docs_drift_audit` 0 DRIFT 0 WARNING /
      `gen-improvement-index --check` ✓ / `openspec validate --strict` valid。

## Out of Scope

- **路径 3 的 exposure 分支缺口本身**（裸 `ToolCoordinator` 无 exposure 分支）
  —— 那是 ADR-0092 §D2 的解除条件，属独立议题。
- **改归档正文**：§D3 明文规定「归档正文不动」⇒ 只允许**只改注释**的可追溯注记。
