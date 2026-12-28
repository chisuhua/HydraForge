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

---

## 六、ADR-0023 v1.1 指针回填 + V2–V5 证据勾选（2026-12-29 · architect 侧事实回填）

> **触发**：ADR-0023 v1.1 头部 `:9`/`:10` 仍是**立项前占位**（`:9` 指向 `backlog: tool-error-envelope-wire-code`（待 planner 立项）`、
> `:10` AC 映射写「立项后回填」）⇒ 而追溯 improvement `.rddf/improvements/tool-error-envelope-wire-code.md` 已于
> 2026-12-22 **✅ SHIPPED**（轻量路径，**无 openspec change**），实现 commit `19313ef9` ⇒ 指针陈旧、AC 映射从未回填。
> **授权口径**：`.rddf/reviews/adr-0095-v1-1-amendment-routing-matrix-review.md:47-48` 列为「待 architect 侧单独回填」，
> 同处 `:47` 明写「**无批准门**」；objective `:192` 同口径 ⇒ 本次是**事实回填 + 判据闭合状态登记**，非新决策。

### 6.1 oracle（会话 `ses_d4253cc21ffeJKttFDsaNhHzrF`）

**判定: APPROVE** —— 批准范围 = **仅按其逐字文本替换 `:9`/`:10`/`:90-94`**；V2–V5 勾 `[x]`、V1 保持 `[ ]` 且归属性质
裁定为「**需实现修复 + 补测试**」；`:5` `⏳ tracking: pending` 原样不动；原判据句（`：` 之后）逐字节不变。
oracle 明列会判 **REJECT** 的变体：把 V1 勾成 `[x]`、把切片写成「零生产改动的纯测试补证」、顺手把 `:5` 改为 `shipped`。

**关键事实修正（oracle 实读 HEAD 代码得出，比任务材料严峻）**：V1 字面「端到端」只逐层实证到 2/3 层，且 ③ 段
（子引擎→桥接→harness）**不是纯测试缺口，而是真实的丢码实现缺口** —— 子引擎内部工具以信封返回失败码时，六码全部经
`handle_tool_errors`（`src/modules/executor/node_executor.cpp:1188` 读 typed `error_code.value_or(Unknown)` 而非
`meta.error_code`；`:1203-1214` 仅特判 `Retry`/`Abort`/`Skip`，其余入 `default:` 抛裸 `std::runtime_error`）→
`src/modules/scheduler/execution_session.cpp:358-366`（catch 只对 `ToolCallDeniedError` 设 `error_code` ⇒ 裸异常 ⇒ `nullopt`）→
`src/core/types/execution_result.h:24`（`std::optional<ErrorCode> error_code;` **无 wire 串载体**）→
`pdk/loop_agent/src/pdk_entry.cpp:194-199,863-869,1365-1367` 输出 `"Unknown"`，且该非空 `"Unknown"` 经下游
`extract_error_fields` 不触发 `error_code_normalized` 留痕 ⇒ 外层 lossless 只透传**已被洗掉**的 `Unknown`。
已证跨层样本均属窄路径（外层 pre-run guard / `deny_tool_call` 策略拒绝 / 预算准入特判）⇒ 不推及全 V1。

⇒ 归属具名切片 `adr-0023-v1-1-subengine-wire-envelope`（性质 = **需实现修复 + 补测试**，禁新增 `ErrorCode` 枚举值，D1 不变），
闭合时点 = objective `done-when #4` 评审前；**V1 保持 `[ ]`**。

**ADR-TRACKING-01 处置**：`:5` 的 `⏳ tracking: pending` **原样保留** —— `tools/adr_lint.py` 的 tracking 规则以该标记豁免
（`pending` 与 `shipped` 同样豁免）⇒ 本 ADR **今天本就没有该 warning**；improvement AC-10③ 的「五份共享 warning 面」
是 2026-12-22 的过时快照（已被 `9858f8ea` 消除）⇒ 不是「接受 warning」，而是「保留已就位的 pending 不动」；
且本文**无 openspec change 可归档 + V1 未闭合** ⇒ 改 `shipped` 会越界并伪造终态。

### 6.2 critic（会话 `ses_d423b5e0dffeXGm83PDT1O7jdE`，`review_profile: arch`）

**APPROVE / mergeable: yes / scope_exceeded: false / BLOCKER 0 / SHOULD_FIX 0 / NITS 0**（未凑数）。
独立核验：diff 实测仅 7 行、`:4`/`:5`/D1–D4/选项表/后果段逐字节未动；**丢码根因链 4 处锚点本人实测吻合**；
V2–V5 的「判据主语 ↔ 证据」逐条成立；两处「次级分支未做单变量隔离」的标注**如实**（V3 相邻优先级 2>3、3>4 由
`extract_error_fields` 固定顺序代码直证；V5 含 `error`/`success:false` 的失败载荷同时带 `ok:false`）；V4 的范围注把
「投影函数证据」与「端到端断言」明确切开；「需实现修复 + 补测试」与本文 D1（不新增 `ErrorCode` 枚举值）/ D2（canonical 优先）
无冲突；`:10` 的三处误读面（SHIPPED ⇒ 判据全过 / 引用的 AC 自己都没勾 / AC-11「docs 零改动」与本次回填自相矛盾）已挡住；
**视图同步判断确认** —— STATUS-GLOSSARY `:43` 规则 2 的触发条件是「ADR **状态变更**」，本轮 `:4` 仍 ✅ Approved、`:5` 仍 pending
⇒ 不触发；`docs/README.md:116` 现值与 ADR 一致，`relationships.md` / `active-status.md` 无需动，全 docs 无他处引用旧
`backlog: tool-error-envelope` 指针。

### 6.3 落盘验证（architect 实测）

`grep -c '^- \[x\]'` = **4**、`grep -c '^- \[ \]'` = **1**（回填后）；`ctest --test-dir build-test -R
'^(test_tool_result|test_tool_event_payload_shape)$'` = **2/2 PASS**；`grep -c 'TEST_CASE("ADR-0023 v1.1:'` = 4、
`grep -c '\[error_envelope\]'` = 4/4；`git show 19313ef9:src/core/types/tool_result.h` 的 `ExtractedErrorFields` /
`extract_error_fields` 在场；门禁四件套（`adr_lint` / `check_adr_status_parity` / `docs_drift_audit` / `doc_metrics`）**rc=0**；
零代码改动 ⇒ 无需重跑业务测试。

### 6.4 后续（本次不做，归属明确）

- **planner / builder 侧**：按 Gate 5 立具名切片 `adr-0023-v1-1-subengine-wire-envelope`（独立 improvement + openspec change；
  承接 wire string 透传载体 + `handle_tool_errors`/桥接读取修复 + 根 `tests/` 6 码 × backend/no-backend ×
  tool message/end/audit 全链断言；禁 `SKIP`/`[.]`/`[!shouldfail]`/`must_realllm`）；切片验收全绿后由 architect 复核改 V1 `[x]`。
  另：objective `:191` 的「0/5 未勾」快照在本次回填后过时（现为 4 勾 1 未勾）⇒ 按 append-only 纪律追加纠正指针（planner 域）。
- **improvement 维护方**：核 `.rddf/improvements/tool-error-envelope-wire-code.md` 的 `AC-1..AC-12` 勾选状态（Status 已 ✅ SHIPPED
  但 12 条 AC 全为 `[ ]`）：补勾时须对 AC-10③ 加注「`9858f8ea` 已消除 warning，实际处置为保留 `:5` `pending`」，
  对 AC-12 注明「as-of `19313ef9` 快照；后续 examples 树已新增窄路径跨层断言，但工具信封全链仍受 V1 实现缺口阻塞」。
