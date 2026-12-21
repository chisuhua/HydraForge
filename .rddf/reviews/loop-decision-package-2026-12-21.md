# 审稿记录：Loop 体系文档修订 + ADR 决策包（2026-12-21）

**审稿对象**：
- `docs/architecture/loop-architecture-2026-12.md`
- `docs/architecture/loop-cleanup-plan-2026-12.md`
- `docs/architecture/loop-contracts-observability-2026-12.md`
- `docs/architecture/sota-agent-engine-principles-2026-12.md`
- `docs/adr/adr-0095-default-loop-path-convergence.md`
- `docs/adr/adr-0096-loop-execution-scope-authority.md`
- `docs/adr/adr-0097-subengine-capability-approval-audit.md`
- `docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md`

**状态**：**2026-12-21 作者批准（用户裁决）** — ADR-0095 / ADR-0096 / ADR-0097 / ADR-0023 v1.1 amendment 签批为 ✅ Approved；ADR-0094 同日 as-built 签批（D4/D6/V7 限制保留，待 ADR-0096 实施同步）。本记录登记审稿、处置与签批依据。

---

## 一、metis（前置 gap 分析）

- session：`ses_d6890977affeAslG8nvV8BoGkn`（已完成）
- 输出 6 节：隐藏意图 / 需求歧义 / AI slop 风险 / 缺失的验收标准 / 边界情况 / 建议修改。
- 已按建议处置：区分默认路径 / 显式启用路径 / 推荐组合；标注 ADR-0094 实现已落地但状态仍 Proposed；L-C3 改为 `ToolCallExecutor` + `ToolCoordinator` 两处实际路径；L-C8 列为 P1 清理债；SOTA 文档加非规范性/非本轮验收声明并降级 Phase 2–4；`ExecutionContext`/`SubEngineContract` 标为示意非定稿；L-C7 验收改为确定性拒绝+负向测试（后在 oracle 复核中进一步按入口取证）。

## 二、oracle（架构审查，并行修正前的判定）

- session：`ses_d6888b122ffevcgEd1GeT2GxhL`（已完成）
- 判定：`判定: REJECT`（审查域：其他审查）
- 核心根因及处置：

| oracle 根因 | 处置 |
|---|---|
| `ChatSession::request_stop()` 停止 registry `stop_source`，harness 使用未链接的 `current_token_` | 新增 `L-C9`（P0，默认翻转硬前置）；写入 ADR-0095 D4/V4、ADR-0096 D1/V2 |
| `ITurnProvider` 与 `ILLMProvider` 双接口；`set_llm_provider()` 不保留 L1 句柄 | ADR-0096 D2 定显式 provider resolver/bundle（L3/L1 能力模型）；L-C4 更新 |
| 共享 `ErrorCode` 无 `ProviderNotConfigured`，未知字符串映射 `Unknown`，ADR-0094 D3 禁新增枚举值 | 新增 ADR-0023 v1.1 amendment（lossless wire string + 已知 typed enum）；L-C3/L-I6 更新 |
| 默认路径 / 默认暴露 meta-loop / 完整 `ExecutionContext` 过度捆绑 | 拆成 ADR-0095（默认路径）/ ADR-0096（run scope）/ ADR-0097（子引擎边界）；默认 harness 与默认暴露 meta-loop 分离（0095 D3） |
| 事实过期：`max_steps`、fork 重建行为、meta 文档「解析错误无修复回路」/「生产桥」矛盾 | 清理文档改为 max_steps 已退役历史清理；fork 改为按入口取证（串行 execute 后续节点可触发 / execute_parallel 无重建）并补两入口测试；meta-loop 文档统一为「实现已落地、ADR-0094 仍 Proposed」并修正 retry 表述 |
| 审批默认 auto-approve；工具面与审批面混用；`uncensored` 逃生口风险 | ADR-0097 D1 工具面/审批面两轴分离，工具面默认 `isolated`，审批服从 ADR-0092 fail-closed；禁止引入 `uncensored` |
| 用量多源相加会双计 | ADR-0096 D4 单账本多投影（HarnessRunResult/ChatResult/CostTracker/事件/ToolUsage 均为投影，禁止相加） |
| 非 ADR 事项清单（I2a/I2b/I4/I5/I7/I8、C7/manifest、C8 删除） | 清理计划 §四 按 oracle 顺序重排；仅决策点进 ADR，其余走 OpenSpec/后续设计/ADR-0089 v1.4 |
| 三项待用户裁决 | 保持未决：默认翻转时间窗、父子预算同时耗尽优先级（下放 OpenSpec 真值表）、错误码 lossless 表示（ADR-0023 amendment 待签批） |

- oracle 建议开工顺序已落入 `loop-cleanup-plan-2026-12.md §四`：决策包 → 独立正确性小改（L-C9 先修、L-C7 取证/拒绝、manifest 对齐、C2a 去假成功/假 usage）→ C3 错误信封 → E1/E2/E3 垂直切片 → 默认翻转两阶段 → 后续观测/能力。

## 三、critic（arch 档，第 1 轮）

- session：`ses_d68662ec6ffeBzrzWO2vdwxc8u`
- 结论：`APPROVE_WITH_CONDITIONS` / `mergeable: yes` / `scope_exceeded: false` / **0 BLOCKER**
- 预算：critic 第 1 轮（上限 2 轮）；无 BLOCKER ⇒ 不触发复审。
- **第 2 轮（对齐审计增量核对）**：`APPROVE` / `mergeable: yes` / `scope_exceeded: false` / **0 BLOCKER / 0 SHOULD_FIX**；上一轮 3 SHOULD_FIX + 2 NITS 确认全部闭合；唯一 NIT 为 `turn-loop-example` 的 `data.error_code` 断言在 ADR-0023 amendment 兼容期后需迁移 —— 已在该文档加注，见 `.rddf/reviews/loop-doc-alignment-2026-12-21.md`。

### SHOULD_FIX 处置（3 条，均已修）

| # | finding | 处置 |
|---|---|---|
| 1 | `adr-0096:6` 写「本文修订 ADR-0094 D4/D6/V7」，但 ADR-0094 仍 Proposed，无「修订」效力 | 改为独立「与 ADR-0094 的关系（前瞻）」行：两者均签批后 D1/D3/D4/D5 取代之，签批/实施时同步改写 ADR-0094 条款与测试断言；父决策行只标状态 |
| 2 | `adr-0095` V5「`loop.*` 事件 grep 为 0」字面会命中工具名 | 改为引用 ADR-0090 V9 精确模式与路径：`grep -rn "loop\.turn\|loop\.decision\|loop\.done\|loop\.error" src/ pdk/ examples/` = 0（已实测 0） |
| 3 | L-C9 归属三处不一致（0096 写「随之修复」；0095/清理计划写独立小修先行） | ADR-0096 D1 补：L-C9 可由独立小修先行；已先行则本文只约束取消域语义与 E1 重建/回归验收，不重复实现两套链接逻辑 |

### NITS 处置（2 条，均已修）

| # | finding | 处置 |
|---|---|---|
| 1 | ADR-0097「删除 `uncensored` 逃生口」措辞暗示代码存在该开关 | 改为「禁止引入通用 `uncensored` 逃生口（现状代码不存在，以 grep/负向测试确保不引入）」；清理计划/契约文档同口径同步 |
| 2 | ADR-0023 amendment D1「建议固定为 `meta.error_code`」削弱裁决性 | 改为「固定为 `meta.error_code`（canonical 字段）」 |

## 四、验证证据

- `python3 tools/adr_lint.py` → ✓ 所有 ADR 通过（仅有既有 `adr-0090` ADR-TRACKING-01 warning）
- `python3 tools/check_adr_status_parity.py` → 对拍 82 份 / 不一致 0 项
- `python3 tools/docs_drift_audit.py` → `SUMMARY: 0 DRIFT items, 1 WARNING items detected`（既有 active-status ctest 格式 warning）
- `git diff --check` → 通过
- 退役事件族实测：`grep -rn "loop\.turn\|loop\.decision\|loop\.done\|loop\.error" src/ pdk/ examples/ | wc -l` → `0`
- 新文档相对链接检查：新增/修改文档无损坏链接（既有 README 旧链接未在本批范围）
- `docs/active-status.md` 计数按 `tools/doc_metrics.py` 实测更新：97 ADR / 70 Approved / 15 Proposed（amendment 不计入总数）

## 五、仍待用户裁决

1. **默认路径翻转时间窗**：ADR-0095 已定方向与前置（L-C9 先修 → 阶段 A fail-fast → 阶段 B 默认翻转），但未定具体启用日期/窗口。
2. **父子预算同时耗尽的优先级**：ADR-0096 D3 要求 OpenSpec 阶段给出真值表，但「父优先还是子优先 / 取 min / 预留」的商业取舍需作者确认。
3. **错误码 lossless 表示**：ADR-0023 v1.1 amendment 采用「已知 typed enum + lossless wire string（canonical `meta.error_code`）」，需作者签批确认。
4. **ADR-0094 状态处置**：实现已落地（commit `38d0ae04`，V1–V8 已勾）但 ADR 仍 🔍 Proposed；需作者裁决 as-built 签批 / 拒绝 / superseded（oracle 建议 as-built 签批）。
