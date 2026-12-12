# adr-0072-d1-post-hook-stream-contract

**优先级**: 🟠 P1（ADR-0072 维持 🟡 Partial 的**唯一**剩余理由；无 owner 则永久停在 Partial）
**来源**: 2026-12-11 一致性复核 + B3/C1 端到端验证后的残留盘点（非推测：`grep` 无 active change / 无 improvement 承载）
**阶段**: pi-alignment 收尾 | **分类**: architecture / contract | **类型**: decision-gap
**主题**: post-hook 与 `stream` 的交互契约（hook 是否/如何消费流）+ 流终止语义
**Baseline items**: （无；架构契约）

## Status: ✅ SHIPPED（2026-12-12，change `2026-12-12-adr0072-post-hook-stream-impl` 已归档）

> **已落地**：ADR-0072 **D4.2**（入口取消 ⇒ `Cancelled` + `start`/`end` 成对）与 **D5**
> （`on_stream_end` 四个 MUST 调用点 R1/R2/R3/R5；R4 与无 redactor 路径不调；tail 过闸后计 `emitted`/`rejected`）。
> 守卫：`tests/test_stream_end_call_sites.cpp`（9 cases / 24 assertions）+ `tests/test_tool_cancel_semantics.cpp`
> （2 cases / 16 assertions）+ 5 个单点突变体（各自实测变红）。commit `41c13108`。
> ⚠️ **2 项残留（已登记、不阻塞本提案的「实现」目标）**：
> ① ADR-0072 amendment **§D7 的指针改写**（需 **architect** 修订已签批 ADR，builder 不单方面改决策文字）；
> ② `on_stream_end` 调用点集合的**文本层机判守卫**（建议独立 change，与 ① 一并做）。
> ⇒ **ADR-0072 是否可 `🟡 Partial` → `✅ Approved` 由作者裁决**（实质实现已落地，剩 §D7 指针与文本守卫）。

## Why

### 1. ADR-0072 停在 🟡 Partial，而剩余理由**只有一条**

ADR-0072 的三组工作项（D1 语义、事件契约、真流式）在 2026-12-10/11 已落地：

| 工作项 | 状态 | 证据 |
|---|---|---|
| `stream_handle` **永不**引入（D1 amendment 语义） | ✅ 已决 | `docs/adr/adr-0072-amendment-d1-scope.md` |
| sensitive tool opt-out + 脱敏闸口 | ✅ SHIPPED | `.rddf/improvements/adr-0072-d1-stream-redaction.md`（B1/B2 四笔提交） |
| DSL 真流式（`dsl_call` + 终态机） | ✅ SHIPPED | `openspec/changes/archive/2026-12-11-dsl-call-realtime-streaming/` |
| 事件 payload 归一（`session_id` → `meta`） | ✅ SHIPPED | `openspec/changes/archive/2026-12-10-tool-event-payload-unification/` |
| **post-hook 收 stream** | ❌ **未决** | 本文件 |

`adr-0072-d1-stream-sensitive-tool-optout` 的 proposal 明确把「③ post-hook 收 stream」**排除在 scope 外**；
当前**没有任何 active change / improvement 承载它**（`openspec/changes/` 只有 `archive/`）。

### 2. 这不是「可选增强」——它决定 hook 能否对流做任何事

现状：`ToolHookRegistry` 的 post-hook 在工具执行**之后**收到 `ToolResult`（终态信封）。
而 D1 amendment 已定：`ToolResult` **不承载活跃流**（`stream_handle` 永不引入）。

⇒ 两条推论：

1. **hook 结构上无法在流进行中干预**（不能逐块脱敏/拦截/改写）—— 脱敏只能由
   `IStreamRedactor`（execute 内的闸口）做，hook 拿不到。
2. **hook 也拿不到「流发生过什么」**（除非读 `ToolResult` 里我们额外塞的摘要，
   而那是**未定契约**：字段名、时机、内容都还没定）。

⚠️ 这两条**不是缺陷**，是尚未决策的边界。但如果不决策，任何依赖 post-hook 做
「流后审计 / 流后告警 / 流后重定向」的实现都会各自发明字段，重演 ADR-0072 要解决的
「双轨语义」。

### 3. 三个候选方案各自有真实代价（需 architect 裁决）

| 方案 | 内容 | 代价 |
|---|---|---|
| **A. 只给摘要**（最小） | post-hook 收到 `ToolResult.stream` 摘要（`delivery_mode` / `bytes` / `cancelled` / `truncated`），**不给句柄** | hook 无法逐块干预；但契约最小、零 ABI 风险。需要定「摘要字段 + 何时填」 |
| **B. hook 注册 sink 中间件**（最大） | 允许 hook 在执行**前**注册一个流中间件（`IStreamRedactor` 已存在类似物） | 强能力，但等于把「脱敏闸口」与「hook」两条路合并 ⇒ 与 B2 的「单点汇聚」冲突（两个闸口） |
| **C. hook 在流结束后拿到完整 `stream` 对象（只读）** | 类似 A，但给一个**已结束**的 handle（可重放/查错） | 与 D1「`ToolResult` 不承载活跃流」的边界最接近；但要定义「已结束 handle 的生命周期与重放语义」 |

## What Changes

**本提案只做决策与契约，不做实现**（实现是对应 change 的事）：

1. 由 **architect** 在 oracle → critic 双审后选定 A / B / C（或明确「维持现状：hook 永远拿不到流」，
   并将 ADR-0072 该条标为「已决：不做」）。**四种结果都必须落 ADR 文字**。
2. 按决策结果更新：
   - `docs/adr/adr-0072-amendment-d1-scope.md`（D6/F 段）；
   - `docs/adr/adr-0072-dsl-node-extensions.md`（若涉及节点语义）；
   - `docs/adr/adr-0068-event-emission-contract.md` 附录 A（若新增事件/字段）；
   - 生效 spec（若新增 Requirement）。
3. 若选 A/C：额外定义 `ToolResult` 的摘要字段（**注意它不是 `stream_handle`**，
   不违反 D1）与填充时机；若选 B：必须先论证与「单点汇聚闸口」不产生双闸口。

## Acceptance Criteria

- [ ] **决策已落 ADR 文字**：A / B / C / 「不做」四者之一，且含「被否方案为何更差」的逐条理由。
- [ ] 若涉及新字段/事件：`docs/adr/adr-0068-event-emission-contract.md` 附录 A 同步登记
      （含 owner / 发射时机 / payload 形状）。
- [ ] 若涉及新字段：`ToolResult` 或 `ToolHookRegistry` 的布局变更评估写明
      **ABI 影响**（`itool_registry.h` 经 PDK 暴露 ⇒ 仅纯数据字段可追加，虚方法不得追加）。
- [ ] 有一道**机判守卫**：`grep` 级即可（例如「ADR-0072 不得再出现『post-hook 未决』而未标注状态」），
      并给出**空变异对照**（未改文档时不报错）。
- [ ] ADR-0072 的最终状态有依据：要么能翻正（全部工作项已决），要么写明「仍 Partial 的原因」。
- [ ] oracle + critic 双审记录落 `.rddf/reviews/`（architect 路径）。

## Capabilities

- post-hook 的能力边界**有明确契约**（能做什么 / 不能做什么），不再靠读实现猜测。
- 脱敏闸口与 hook 的职责边界**单一真源**（避免两处都能改流）。
- ADR-0072 可以给出终态，而不是长期挂 Partial。

## Impact

- **改动面（决策阶段）**：`docs/adr/adr-0072-*.md` + 可能的 ADR-0068 附录 A + 1 个守卫脚本；
  **不改** `src/`。
- **改动面（后续实现，另开 change）**：`ToolResult` 摘要字段（additive）、`ToolHookRegistry` 调用点、
  对应守卫与测试。
- **风险**：选 B 会与 B2 的「单点汇聚脱敏」产生双闸口 ⇒ 必须在决策时否掉或合并；
  选 C 需要定义「已结束 handle」的生命周期（易滑向 `stream_handle` 的复辟，需对照 D1）。
- **估时**：决策 + ADR 文字 0.5–1 天（architect）；若选 A/C 的实现 1–2 天（另开 change）。
- **依赖**：B2（脱敏闸口）已 SHIPPED，本提案必须在**其最终契约**上裁决（不要以旧版 opt-out 为前提）。

## 为什么必须现在立项（而不是等下次撞到）

ADR-0072 是 Wave 3 的输入契约之一；它长期挂 Partial 会让「ADR 状态」失去可信度
（无法区分「真的没做」与「做完了但没人关」）。且当前**无 owner** ⇒ 不立项就永远不会有人处理。
