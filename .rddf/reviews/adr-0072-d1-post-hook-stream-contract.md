# 审稿报告：`adr-0072-d1-post-hook-stream-contract`

> 产物：`docs/adr/adr-0072-d1-post-hook-stream-contract.md`
> 流程：architect → **oracle（先行）** → critic（arch 档）
> 状态：oracle 已 REJECT 并处置；**critic 进行中**；作者未签批

## 一、oracle 第 1 轮（2026-12-11）

**判定：REJECT**（4 组问题，均属"契约与 as-built 不符"）

| # | 问题 | 处置 |
|---|---|---|
| 1 | 首稿把**三条时序不同**的路径写成同一 as-built：V1 回放在 `dispatch_to_tool` 返回**之后**（`node_executor.cpp:417-449`），晚于 post-hook 与 `end`，且回放内容来自 post-hook **修改后**的 `ToolResult.data` ⇒ 「chunk 先于 post-hook」只对实时 push 成立；回放只增 `rejected/emitted` 不增 `offered` | **已改**：D1 拆 P1/P2/P3 三条路径；D4.1 表分别给「实时全拒」与「回放全拒」两种计数形态；P2 的流审计盲区**显式登记为已知盲区（不修）** |
| 2 | D4 未完整裁决：预取消不发 `start`/`end`（只 `audit.denied`）；`dsl_call` 无 `ToolResult`/无 post-hook/无工具事件；`dsl_call` 回放不适用 fail-closed；**`on_stream_end` 全仓零调用点**而 spec 已要求 | **已改**：D4 拆「现行契约 / 目标契约」两表；D4.3 单列 `dsl_call`；**新增 D5** 裁决 `on_stream_end` 的调用点、次数与 tail 去向 |
| 3 | D2 的「只读、非拥有」不是类型事实：`stream_counters` 是 owning `shared_ptr` 且 atomic 公开；hook 还能看到/使用 `ctx.stream_chunk` 与 `stream_redactor`；头注释说「MUST 分配」而首稿说「可以传空」；`CoordinatorBackend` 实际不分配 ⇒ 空指针是现实路径 | **已改**：D2 改**三态**（非空 / ObservationUnavailable）+ **禁止逃逸四条**（不得留存、不得改计数、不得调 `stream_chunk`、不得借 redactor 外发）+ 快照语义；头注释冲突**登记为实现 change 待修** |
| 4 | 事件摘要形状写错（实际 `{emitted,rejected,suppressed,ruleset}`，**无 `offered`**）；失败时 `end` 用通用 `"tool.error"`，不会自动带 `Cancelled`；`ToolResult.ok` 是唯一状态判定依据却未在 D4 表中要求 `ok=false` | **已改**：事实 4 更正；D4.1/D4.2 增加 `ok=false` 要求；新增事实 8（`"tool.error"`）与事实 10（执行中不可取消） |

**oracle 的其他建议采纳情况**：

- 「契约 ADR 可先签批，ADR-0072 实现状态必须等代码与守卫」→ **采纳**：Verification 最后一条明写「本 ADR 签批后 ADR-0072 **仍为 🟡 Partial**」。
- 「版本化 JSON 摘要（`meta["stream_summary"]`）是漏掉的更轻路径」→ **采纳**：新增选项 G（未选，未来可评估），并删除「未来只能破坏性变更」的绝对表述。
- 「`emitted` 应定义为『通过闸口并交给下游』而非字节数/必然送达」→ 未单列（原稿未暗示字节数；D4/D5 用「帧/块」表述）。

## 二、critic 第 1 轮（arch 档，2026-12-11）

**判定：REJECT**（`mergeable: no`，`scope_exceeded: false`）—— 2 个 BLOCKER + 7 个 SHOULD_FIX + 3 NITS

| 级别 | 问题 | 处置 |
|---|---|---|
| **BLOCKER 1** | 「`on_stream_end` 恰好一次」的调用点集合**不可判定**：`redact()` 有 5 个调用点，仅 R1 经闸口包装器；spec 的 MUST 对回放/`dsl_call` 路径无调用点也无豁免；且 D5 列的「取消/超时」在 Coordinator 不可达 | **已改**：背景 §3 新增 5 调用点表；**D5 改逐调用点矩阵**（R1/R2/R3/R5 MUST、R4 不调）；新增事实 12（P1 包装器无结束回调）；可达性诚实标注，Verification 改为「每个**可达**点」 |
| **BLOCKER 2** | **缺回滚路径**（全文 `回滚` 0 命中）；父 amendment 记录「回滚不能只 revert 文档」 | **已改**：新增 `## 回滚路径`（5 步 + 不可回滚项） |
| S1 | D4.1 写「可作为当前验收依据」违反父 ADR 的「as-built 已知缺口，非被接受的目标设计」登记口径 | **已改**：标题改名 + 新增缺口表（owner/翻转条件） |
| S2 | D2 两态不足：实际 ≥4 态（「非空」≠「挂了闸口」） | **已改**：四态表 |
| S3 | D2 未与 `spec.md:48-50` 调和；头注释修正未进 Verification | **已改**：加调和段 + Verification 项 |
| S4 | D5 的 tail 计数是推导而非 spec 原文 | **已改**：写明推导依据（spec:48-49/:91）+ spec delta 归口 |
| S5 | 选项表未覆盖父提案的 B（hook 中间件） | **已改**：补 B′ 并逐条否决 |
| S6 | D4.1 未列 pre-hook Deny 路径（同样无 `start`/`end`） | **已改**：表中新增该行 + 缺口表 |
| S7 | Verification 缺治理同步项（残余风险⑤、improvement Status、索引、计数） | **已改**：Verification 末两项 |
| S8 | 守卫落点/形态未定 | **已改**：分文本层/语义层 + ctest 注册 |
| NITS ×3 | P2 需限定「仅调度器路径」；事实 5 需标「不进审计面」；取消/超时需标前瞻 | **已采纳** |

## 三、critic 第 2 轮（复审，只验 BLOCKER 闭合）—— 2026-12-11

**判定：APPROVE_WITH_CONDITIONS**（`mergeable: yes`，`scope_exceeded: false`，**0 BLOCKER**）

- **B1 闭合 ✅**：5 个 `redact()` 调用点经 critic 逐点复读与代码一致；D5 改为逐调用点矩阵；取消/超时可达性已诚实标注 ⇒ 第 1 轮的自相矛盾消除。
- **B2 闭合 ✅**：`## 回滚路径` 覆盖 4 项 revert + 不可回滚项，与父 amendment `:216-223` 口径一致。

**SHOULD_FIX（9 条）已全部处置**（不触发第三轮）：

| # | 问题 | 处置 |
|---|---|---|
| S1 | D2 四态漏 fail-closed（敏感+无 redactor） | 改**五态**（补「非空、被抑制」），标题改「当前 5 态，非穷举声明」 |
| S2 | D5 MUST 缺前置条件 | 加「仅当该点确实调用过 `redact`」+ 无 redactor / 无消费者两种不调情形 |
| S3 | 可达性枚举漏 P2 回放与 R2 | 改为**矩阵驱动**清单；Verification 按 R1/R2/R3/R5 列 |
| S4 | 头注释只改第一句（第二句无实现依据） | Verification 改为**整段重写**并说明第二句为何须删 |
| S5 | 回滚缺治理同步三项 | 回滚第 5 步增 improvement Status / 索引 / 残余风险⑤ |
| S6 | 入口取消的 `start` 次序与 ADR-0069 §5 冲突 | D4.2 加注，归口实现 change 裁决 |
| S7 | R1 tail 相对 post-hook 未定死 | D5 R1 明确「工具返回后、**post-hook 之前**」 |
| S8 | carry 的 per-call 隔离机制未写 | D5 增注：本 ADR 只定义调用义务，隔离机制归实现 change（可能需接口评审） |
| S9 | D2 态②含推演草稿 | 清理为结论句 |

**NITS（4 条）已采纳**：spec 行号校正（`:99` / `:103`）；事件 `stream{}` 改为「2 计数 + suppressed + ruleset」；
R1 时机补「agent 回路无 `end`」；状态符与正文口径统一。

**结论：ADR 状态转 `🔍 Proposed`**（`adr_lint` 已通过）。签批属作者动作。

## 四、待办（收口前）

- [ ] `docs/active-status.md` ADR 计数 91 → 92（`docs_drift_audit` 现报 1 DRIFT）—— **不在 architect 写集**
      （`arch_paths` = `docs/adr` / `docs/architecture` / `docs/specs`）⇒ 需切 builder 或由作者处理
- [ ] improvement `adr-0072-d1-post-hook-stream-contract` 状态：决策已出、实现未做 ⇒ 建议 `PARTIAL`
- [ ] 作者签批 `🔍 Proposed` → `✅ Approved`（**签批后 ADR-0072 仍为 🟡 Partial**）
