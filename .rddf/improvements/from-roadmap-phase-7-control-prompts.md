# from-roadmap-phase-7-control-prompts

## Status: ⏸ GATED by ADR-0076 翻牌（+ 服务化路线未决，2026-12-15）

> 历史说明：GATED by Phase 7a 不启动 (2026-09-02, 3/6 FAIL) — 2026-09-02 cleanup.
> MCP prompts schema 依赖 Phase 7a 启动.
> 复评时机: Sprint 25+ U4 完成后.
> 详见 `proposal-suggestions.md` §3.3.
> ⚠️ **本块的「复评时机」已达成**（Sprint 25+ U4 于 2026-09-03 ship）⇒ 本次复评结论见下。

> **2026-12-15 复评：暂缓理由改写** —— 原理由「Phase 7a 3/6 FAIL（2026-09-02）」**已失效**
> （C1 2026-09-03 ✅ / C5 2026-12-11 ✅ ⇒ 现 **5/6 PASS**；唯一 FAIL 是 C2 Solo Dev 容量，
> 外部约束且 `--relaxed` 下非阻塞 ⇒ `scripts/control-plane-eval.py --dry-run --relaxed`
> 判定 = `Conditional`、exit 0）。
>
> 真正的阻塞是**架构面**的，不是门禁数字：
> ① **ADR-0076（DSL Engine as MCP Server）仍是 🔍 Proposed** —— 其 ship 门槛写的是
>    「AgentForge ≥ Sprint 25 milestone（**已达成**）+ Solo Dev 容量 ≥2 人（**未达成**）」；
> ② 本组要做的是 **MCP server 方向**（把引擎变成可被外部驱动的服务）⇒ 与 ADR-0050
>    「Phase 6 服务化（Candidate B）结构性暂缓」是同一件事的两种说法 ⇒ **服务化路线未决**。
>
> ⚠️ 现状核对（2026-12-15 实测）：核心**只有 MCP client**（`src/common/mcp/*`，已 ship），
> **server 侧完全未实现**（无 `src/modules/control`、无 `pdk/mcp_stdio_server`；
> JSON-RPC 在核心里只作为 client 的帧/错误格式出现）⇒ 本组**不是**已 ship 能力的重复。
>
> **复评触发条件**（二者满足即可启动）：① ADR-0076 由 Proposed 翻牌（oracle → critic 双审）；
> ② 作者裁定服务化路线（Phase 6 Candidate B 是否启动）。


**优先级**: P0 | **来源**: from-roadmap (phase-7/control-prompts) ⏸ Phase 7b gated
**阶段**: phase-7 | **分类**: control-prompts
**类型**: feature
**主题**: MCP prompts；select_subgraphs；Evidence Gate审计

## 架构依据

ADR-0079 Control Plane `control-prompts` 项是 Phase 7b 启动后才解锁（依赖 ADR-0074 baseline V0-V3 + Evidence Gate 决议）：

- MCP `prompts/*` 暴露将 HydraForge 内部 `.agent.md` subgraphs 转换为 LLM-friendly 模板。
- ADR-0074 baseline V0-V3（V1 schema 约束 + V2 few-shot + V3 两阶段注入）为 prompts 模板的 schema 基础。
- Evidence Gate 决议（ADR-0074 D4，parse-valid ≥85% + task-success L1 ≥70%）决定 prompts 是否 ship。

## 范围

- **In Scope**:
  - `pdk/mcp_stdio_server/` 注册 MCP `prompts/list` + `prompts/get` 方法。
  - `prompts/list` 列出 lib/inference/* (engine.md, model.md, session.md) 等 stdlib subgraphs 作为可选 prompt 模板。
  - `prompts/get` 返回指定 prompt 模板内容（包含 few-shot examples + golden suite 引用）。
  - `select_subgraphs` 工具：用户选择 lib/* 子图作为 prompt 上下文（经 IToolRegistry 暴露）。
  - `evidence_gate_audit` 工具：审计最近 100 次 LLM 调用的 parse-valid + task-success 指标（ADR-0074 D4 决议依据）。
  - 3 类测试：prompts/list 列举 / prompts/get 内容 / evidence_gate_audit 指标生成。
- **Out of Scope**:
  - resources/* 暴露（→ control-resources 同期）。
  - 提示模板动态生成（依赖 ADR-0074 V2/V3 实施，留独立 follow-up）。
  - 用户自定义 prompt 模板上传（无 UI 入口需求）。

## 关键场景

- GIVEN pdk_chat_demo 启动 + lib/inference/* subgraphs 已 ship
  WHEN 外部 MCP client 发送 `prompts/list`
  THEN 返回 `inference/engine`、`inference/model`、`inference/session` 等模板列表 + description。

- GIVEN 外部 client 发送 `prompts/get` name=`inference/engine`
  WHEN server 处理
  THEN 返回模板内容（含 ADR-0074 V1 schema 约束 + V2 few-shot 引用）。

- GIVEN pdk_chat_demo 已运行 50 个 session
  WHEN 调用 `evidence_gate_audit`
  THEN 返回 `{parse_valid: 0.83, task_success_l1: 0.65, sample_count: 50}` JSON（未达 Evidence Gate 阈值）。

- GIVEN parse-valid ≥ 85%
  WHEN evidence_gate_audit 调用
  THEN 返回 PASS 决策提示，phase-7 启动条件 `control-prompts` 可勾选。

## 技术约束

- MUST prompts 列表仅暴露 lib/* stdlib subgraphs，禁止暴露用户自定义 subgraph（无审计机制）。
- MUST prompts/get 内容包含 ADR-0074 baseline 版本元数据（V0/V1/V2/V3 标识）。
- MUST evidence_gate_audit 指标采样至少 30 个 session 才有统计意义（< 30 返回 insufficient_data）。
- MUST NOT 暴露 raw LLM 调用历史（含 secret 数据），仅暴露聚合指标。
- MUST 阻塞于 ADR-0074 baseline ship（Phase 6c C3）+ Evidence Gate 决议（Phase 6c C4）。

## 验收标准

- prompts/list + prompts/get E2E 测试通过。
- select_subgraphs + evidence_gate_audit 工具注册并响应。
- evidence_gate_audit insufficient_data 路径测试通过（< 30 session 拒绝）。
- ctest 全量零回归。
- 阻塞 phase-7b 启动评估 `control-prompts` 项 ✅。\n\n## Status: ⏸ GATED by Phase 7a 不启动 (2026-09-02, 3/6 FAIL)\n\n**Status 段补全** (per Pattern #10 hygiene, 2026-10-15 audit verification):\n\n**5-维判定**:\n- 维度 1 self-declared: header `> **status: GATED by Phase 7a 不启动 (2026-09-02, 3/6 FAIL)**` 已标注\n- 维度 2 archive: ❌ (Phase 7 不启动)\n- 维度 3 commit: ✅ commit `911d19f` 2026-09-03 治理 commits\n- 维度 4 ADR: 关联 ADR-0079 Control Plane 评估\n- 维度 5 fallback: Phase 7a 不启动决策 (per 6c-control-plane-eval C2 实证)\n\n**判定结论**: ⏸ GATED (Phase 7a 不启动 → 7b 阻塞 → 本提案保留作 Phase 7+ 启动时设计意图参考)\n\n**Pattern 沉淀**: Phase 7 7 个 control-* 提案头注 GATED 已标注 (per 911d19f), 缺 ## Status 段. 本 commit 补全标准化 Status 段.
