# ADR-0072 v1.1 amendment 补充决策：post-hook 与流的契约、流终止语义

## 状态

**✅ Approved**（2026-12-12 作者批准）

> **签批依据**：oracle 2 轮 + critic 2 轮（第 1 轮 REJECT 的 2 个 BLOCKER 已闭合；复审 APPROVE_WITH_CONDITIONS / **0 BLOCKER**；9 SHOULD_FIX + 4 NITS 全处置）。审稿留痕见 `.rddf/reviews/adr-0072-d1-post-hook-stream-contract.md`。
> ⚠️ **「已批准」≠「已落地」**：D4.2（入口取消 ⇒ `Cancelled` + `start`/`end` 成对）与 D5（`on_stream_end` 四调用点）属实现 change ⇒ **ADR-0072 仍为 🟡 Partial**。
> → **2026-12-12 已落地并签批**：D4.2/D5 由 change `2026-12-12-adr0072-post-hook-stream-impl` 落地（commit `41c13108` /
> `1447ab51`）⇒ 作者于 2026-12-12 签批 **ADR-0072 翻为 `✅ Approved`**（依据见
> `adr-0072-dsl-node-extensions.md` §2026-12-12 翻牌记录）。上段原文保留，仅作历史留痕。

> 本 ADR 只闭合 [ADR-0072 v1.1 amendment](adr-0072-amendment-d1-scope.md) **§D7 的两件事**（① chunk 与 post-hook 的关系；② 流终止 / 审计语义），不重开 §D1–§D6（`stream_handle` 永不引入、per-chunk post-hook 已否决）。

---

## 元数据

| 项 | 值 |
|---|---|
| Status | **✅ Approved**（2026-12-12 作者批准；双审 0 BLOCKER；**ADR-0072 已于 2026-12-12 一并签批翻为 ✅ Approved**，见 Verification 末项） |
| Date | 2026-12-11 |
| Author | HydraForge（architect 会话产出） |
| Parent | `docs/adr/adr-0072-amendment-d1-scope.md` §D7 |
| 关联 change | `backlog: adr-0072-d1-post-hook-stream-contract`（未立项） |
| 影响 baseline | Pi #35（`tool.execution.*`）—— 字段**不变** |
| AC 映射 | 暂缺（change 未立项） |
| 审稿留痕 | `.rddf/reviews/adr-0072-d1-post-hook-stream-contract.md` |

---

## 背景与问题

### 1. §D7 的两件事：owner 已 SHIPPED，但承担项未完成

§D7 的 owner 指向 `adr-0072-d1-stream-redaction` 工作项 7（流终止语义）。该提案已 ✅ SHIPPED，
但残余风险第 ⑤ 条自述「tail 语义 vacuous」。核对（2026-12-11）：`IStreamRedactor::on_stream_end`
已定义（`include/agenticdsl/contract/i_stream_redactor.h:56-66`），**全仓零生产调用点**，
最小实现返回 `false`（`src/common/utils/stream_redactor.cpp:33-35`）；而生效 spec **已要求**
「redactor 自己的 carry MUST 由 `on_stream_end` 交出并过闸后发出（或丢弃）」
（`openspec/specs/stream-redaction-gate/spec.md:103`）⇒ 契约已存在、实现为零。

### 2. **三条时序不同的路径**（首稿最大的错误来源）

| 路径 | 时点序列 | post-hook 与 chunk |
|---|---|---|
| **P1 实时 push**（工具实现 `stream_chunk`） | 工具产出 chunk（逐块过闸）→ 工具返回 → **post-hook** → `audit.completed` / `end` | chunk **先于** post-hook；hook 改不了已发块 |
| **P2 `tool_call` V1 回放**（工具未产流；**仅调度器路径**，`tool_coordinator_` 存在时） | 工具返回 → **post-hook** → `end` → **回放** post-hook 后的 `ToolResult.data` → `sink.close` | 回放**晚于** post-hook；内容来自 hook 修改后的结果；counters/end **不覆盖**回放 |
| **P3 `dsl_call` 真流式** | provider delta（逐块过闸）→ 终态机 → `sink.close`；**无 `ToolResult`/无 post-hook/无 `tool.execution.*`** | 不适用（无 hook 面） |

证据：P2 `src/modules/executor/node_executor.cpp:417-449`；P2 回放门控 `:428-429`；
P2 仅在有 coordinator 时成立（`:740` 分支：无 coordinator ⇒ 无 post-hook，回放即原文）；
P3 `node_executor.cpp:262-273`。

### 3. `redact()` 的 **5 个调用点**（决定 D5 的可判定性）

| # | 调用点 | 路径 | 是否经闸口包装器 |
|---|---|---|---|
| R1 | `src/common/tools/registry.cpp:202-211` | P1 实时 | ✅（`apply_stream_gate` 的 lambda） |
| R2 | `node_executor.cpp:190-193` | P3 `dsl_call` **回放** | ❌ |
| R3 | `node_executor.cpp:237-245` | P3 **真流式** | ❌ |
| R4 | `node_executor.cpp:296-301` | P3 **尾帧**（`encoder.finish()`） | ❌ |
| R5 | `node_executor.cpp:440-444` | P2 **V1 回放** | ❌ |

### 4. as-built 事实（逐条已核对）

| # | 事实 | 证据 |
|---|---|---|
| 1 | `PostHook` 只拿 `ToolMetadata`/`ToolCallContext`/`ToolResult`；`PostHookResult` 内嵌 `ToolResult` 并按值返回 | `itool_hook_registry.h:26-39,66` |
| 2 | `ToolResult` **无**流字段（`ok` 是唯一状态判定依据），也无**交付模式**（后者只在 P3 `LlmStreamOutcome`） | `tool_result.h:73-80`；`llm_tool.h:44-48` |
| 3 | `ToolCallContext` 含 `stream_chunk`/`stream_redactor`/`stream_counters`（4 个公开 atomic） | `execution_policy.h:244-264` |
| 4 | `end` 的 `stream{}` = `{emitted, rejected, suppressed, ruleset}`，**不含 `offered`** | `tool_coordinator.cpp:430-438`；`dsl.md:1715` |
| 5 | P2 回放只增 `emitted`/`rejected`，**不增 `offered`**；该计数只在局部 `shared_ptr` 生命周期内可见，**不进审计面** | `node_executor.cpp:417,437-445` |
| 6 | **入口取消**与 **pre-hook Deny** 都**不发 `start`/`end`**；前者返回 `PermissionDenied`，后者同 | `tool_coordinator.cpp:470-484,497-510` |
| 7 | dtor 补发失败事件用通用 `"tool.error"`，不会自动带 `Cancelled` | `tool_coordinator.cpp:415-423` |
| 8 | `CoordinatorBackend` 不分配 `stream_counters` ⇒ **空是现实路径** | `coordinator_backend.cpp:132-142` |
| 9 | Coordinator 路径**执行中不可取消**（token 只在入口查；`call_tool_with_context` 无 token） | `tool_coordinator.cpp:463,471`；`itool_registry.h:113-118` |
| 10 | **P1 的闸口包装器没有「结束」回调** ⇒ `on_stream_end` 在 P1 无调用点（结构性缺口） | `registry.cpp:196-212` |

---

## 决策

### D1 — 分路径定义「chunk 与 post-hook 的关系」

- **P1**：chunk 先于 post-hook 外发；post-hook 修改 `ToolResult` **不影响**已发 chunk。
- **P2**（仅调度器路径）：**回放是 post-hook 之后的派生输出** ⇒ hook 对 `ToolResult.data` 的修改
  **会**改变回放内容（as-built）；`stream_counters` 与 `end` 的 `stream{}` **不覆盖**回放 ⇒
  「流审计完整性」对 P2 **不成立**，登记为**已知缺口（非被接受的目标设计）**，owner 与翻转条件见 D4.1。
- **P3**：无 `ToolResult`/post-hook/工具事件 ⇒ hook 面条款不适用；终止语义见 D4.3。

### D2 — hook 的流可观测性：**四态** + 逻辑只读 + 禁止逃逸

`stream_counters` 是计数的可见面。hook 技术上还能看到 `ctx.stream_chunk` / `ctx.stream_redactor`，
但契约**禁止**使用它们对外发。

**状态空间（当前 5 态，非穷举声明）**（不是两态 —— 「非空」不等于「挂了闸口」）：

| 态 | 判定依据 | 含义 |
|---|---|---|
| ① 空 | `!stream_counters` | **ObservationUnavailable**：未观测流；**不是**「没有流」/「零计数」/「可回放」 |
| ② 非空、未经闸口 | `stream_redactor == nullptr` 且**非**敏感 ⇒ `apply_stream_gate` 原样返回 | 计数对象存在但流未过闸；生产者经 `stream_chunk` 直接外发，**计数不增** |
| ③ 非空、被抑制（fail-closed） | `stream_redactor == nullptr` 且敏感 ⇒ `suppressed=true` | 不产流、禁止两类回放；`ok` 不受影响 |
| ④ 非空、有闸口、无外发 | `stream_redactor != nullptr` 且 `offered==0` | 闸口在但工具未产流 |
| ⑤ 非空、有闸口、有外发 | `offered>0` | 正常路径 |

⚠️ **与 `spec.md:48-50` 的调和**：「每次调用 MUST 独立记录计数」的**前提是计数器存在**；
态 ① 属「调用方未提供」，不落入该 MUST（该 MUST 的适用范围由实现 change 补 spec delta 明确，
本 ADR 不擅自改 spec）。

**逻辑只读（MUST NOT）**：post-hook MUST NOT
1. 复制/留存 `shared_ptr<StreamGateCounters>` 到 hook 生命周期外；
2. 调用 `store`/`fetch_add` 改计数（`end` 与审计读同一对象）；
3. 调用 `ctx.stream_chunk` 追加外发；4. 借 `ctx.stream_redactor` 参与外发。

**快照语义**：4 个计数各自 atomic、**非同一快照** ⇒ MUST NOT 假定 `offered == emitted + rejected`。

### D3 — **不**给 `ToolResult` 追加流摘要；未来优先评估版本化 JSON 摘要

- 否决理由见选项 A/B。
- 交付模式属调用方单次语义（`LlmStreamOutcome.mode`），不进 hook 面。
- ⚠️ **不是「未来只能破坏性变更」**：`ToolResult::meta` 与 `details` 是既有 JSON 扩展点，
  将来若需摘要，**先**评估 `meta["stream_summary"]`（版本化、additive、零 ABI）；
  本 ADR 不选它，是为避免 counters 与 JSON 双真源（选项 G）。

### D4 — 流终止语义

#### D4.1 现行 as-built 与**已知缺口**（非被接受的目标设计）

| 形态 | 路径 | 工具终态 | 事件/审计 | 计数 |
|---|---|---|---|---|
| 正常结束 | P1/P2 | `ok=true` | `end` 正常 | 实时：实际值；回放：只加 `emitted` |
| 敏感 + 无 redactor（fail-closed） | P1 | `ok` 由工具决定（**不得**因抑制改失败） | `suppressed=true` | `offered=0` |
| redactor 全拒（实时） | P1 | 终态不受影响 | `end` 正常 | `offered>0, emitted=0, rejected=offered` |
| redactor 全拒（**V1 回放**） | P2 | 终态不受影响 | `end` **不含**回放计数 | `offered=0, rejected>0`（进程内可见，**不进审计面**） |
| **入口取消** | Coordinator | `PermissionDenied`（**缺口**） | **只发 `audit.denied`，无 `start`/`end`**（**缺口**） | 不产生 |
| **pre-hook Deny** | Coordinator | `PermissionDenied` | **无 `start`/`end`**（**同族缺口**） | 不产生 |
| 工具失败/异常 | P1/P2 | `ok=false` + `error_code` | dtor 补发 `end`，`error_code="tool.error"` | 按实际 |

**已知缺口（本 ADR 登记，不承诺修复）**：

| 缺口 | owner / 翻转条件 |
|---|---|
| P2 回放的流审计不完整（回放不计 `offered`、`end` 不反映回放） | 实现 change `adr-0072-d1-post-hook-stream-contract`；翻转条件 = 回放阶段有自己的审计项或被显式豁免进 spec |
| 入口取消 / pre-hook Deny 不发 `start`/`end`（违反 ADR-0091 §二.2.4「每个调用都有终态事件」） | 同上；翻转条件 = `start`/`end` 成对覆盖该两条路径 |

#### D4.2 目标契约（**未实现**，不得作为当前行为证据）

| 形态 | 要求 | 现状 |
|---|---|---|
| 入口取消 | `ok=false` + `error_code=Cancelled`；`start`/`end` 成对；`audit.denied` 保留 | ❌ `PermissionDenied` + 无 `start`/`end` |
| 执行中取消 | **不承诺**（需给 `call_tool_with_context` 加 token ⇒ PDK 契约变更，另开 ADR） | ❌ 不支持（明确不做） |
| `on_stream_end` | 见 D5 | ❌ 零调用点 |

⚠️ **「`start`/`end` 成对」的次序冲突未决**：取消检查在 `tool_coordinator.cpp:471`（**pre-hooks 之前**，`:493`），
而 ADR-0069 §5 规定「`tool.execution.start` 发射点 = pre_hooks 之后（含最终生效 args）」
⇒ 若在取消点直接发 `start`，与 ADR-0069 §5 字面冲突。**归口实现 change 裁决**（调整次序或同步注记 ADR-0069 §5），
本 ADR 只要求「成对」这一结果。

#### D4.3 `dsl_call`（P3）终止语义（并列，不套用 `ToolResult`）

取消/失败 ⇒ `LlmStreamOutcome.cancelled`/`error` → `LLMError` → `sink.close(error)` → 节点抛异常
（已实现）；已发 chunk 保留；无 post-hook/工具事件；**不适用** P1 的 fail-closed（`node_executor.cpp:182-186`）。

### D5 — `on_stream_end`：**逐调用点**的调用义务（不是「闸口调一次」）

⚠️ 首稿把「谁调」写成「闸口包装器」，但 `redact` 有 **5 个调用点**且只有 R1 经包装器
（见背景 §3），且 **P1 的包装器没有结束回调**（事实 10）⇒ 必须按调用点裁决。

| 调用点 | `on_stream_end` | 时机 | 返回值处理 |
|---|---|---|---|
| R1 P1 实时（`registry.cpp` 闸口） | **MUST 调一次** | 工具返回后、**post-hook 之前**（本路径若有 `end` 则在其前） | `true` ⇒ tail 须再过 `redact`：通过则作为最后一帧外发（`emitted+1`），被拒则 `rejected+1` 并丢弃；`false` ⇒ 无 tail |
| R2 P3 `dsl_call` 回放 | **MUST 调一次** | 回放循环结束后、`sink.close` 前 | 同上 |
| R3 P3 真流式 | **MUST 调一次** | 终态机结束（成功/失败/取消）后、`sink.close` 前 | 同上 |
| R4 P3 尾帧（`encoder.finish()`） | **不调** | — | 尾帧是**编码器** carry，不是 redactor carry |
| R5 P2 V1 回放 | **MUST 调一次** | 回放循环结束后、`sink.close` 前 | 同上 |

**统一前置条件**：上表四条 MUST **仅当该点确实调用过 `redact` 时**生效 ——
无 redactor（态 ②/③）或**无消费者**（`registry.cpp:165` 提前返回 ⇒ 闸口未安装）时**不调** `on_stream_end`。

**可达性（矩阵驱动，诚实标注）**：当前 as-built 可达 = **R1（正常/失败）· R2 · R3（正常/失败/取消）· R5**；
**P1 的取消/超时不可达**（事实 9）；R1 的「结束回调」本身也需实现（事实 10：包装器无结束点）。

- **不得在 `suppressed` 路径调用**（敏感 + 无 redactor ⇒ 无 redactor）。
- **工具自身的 UTF-8 carry 不归 redactor**（生产者无条件 flush；spec 明确不承诺「超时丢弃尾部」）。
- **tail 计数的依据**：spec `:48-49`（`emitted`=实际写出块数、`rejected`=被拒块数）与 `:99`
  （拒绝或抑制**不改**工具终态）⇒ tail 通过 = 一个写出块 ⇒ `emitted+1`。⚠️ 这是**推导**而非 spec 逐字；
  spec delta（把 tail 计数写进 Requirements）归口**实现 change**，须与归档同 commit（AGENTS.md spec 基线规则）。
- **carry 的 per-call 隔离机制未定**：`i_stream_redactor.h:30-32` 禁止实现把 carry/计数存成员变量
  （并行工具调用共用实例会串流），而接口（`redact(chunk, ctx)` / `on_stream_end(tail, ctx)`）
  **没有 per-call 状态键**。⇒ 本 ADR 只定义**调用义务**；carry 的隔离持有归实现 change
  （可能需要接口评审，另开 ADR）。

---

## 选项对比表

| 方案 | 结论 | 理由 |
|---|---|---|
| **A. `ToolResult` 追加流摘要** | ❌ 否决 | `PostHookResult` 内嵌 `ToolResult` 且按值跨 DSO；`itool_hook_registry.h` 在 `PDK_CONTRACT_DEPS`（17 头）⇒ 新旧 DSO 混用时返回对象布局风险 |
| **B. 改 `PostHook` 签名** | ❌ 否决 | 所有 hook 实现/mock 需同步改，并把流语义扩散到第二套函数契约 |
| **B′. hook 注册 sink 中间件**（父提案的 B） | ❌ 否决 | 与「脱敏闸口**单点汇聚**」冲突 ⇒ 两个闸口、两条外发路径，谁先谁后无法单元裁决；且 hook 生命周期跨调用 ⇒ 中间件注册/卸载需新的所有权契约 |
| **C. 分路径把 as-built 升契约（本 ADR）** | ✅ **采纳** | 零布局变化；D5 按调用点矩阵化；缺口显式登记（非「被接受的目标设计」） |
| D. per-chunk post-hook | ❌ 否决（沿用 §D7） | `modify_result` 语义崩；chunk 已外发不可撤回 |
| E. 按 ID 独立查询接口 | ❌ 否决 | 跨 DSO 状态存储 + 生命周期 + 第二真源 |
| F. 只写文档、不改任何 MUST | ❌ 否决 | 预取消无 `start`/`end`、错误码不一致、`on_stream_end` 零调用点都会继续存在 |
| **G. 版本化 JSON 摘要（`meta["stream_summary"]`）** | ⏸ 未选（未来可评估） | additive、零 ABI；不选是为避免 counters 与 JSON 双真源 |

---

## 回滚路径

本 ADR **无代码改动**，但回滚不止「revert 一个文件」（父 amendment 已记录「守卫与 amendment 强耦合 ⇒ 回滚不能只 revert 文档」，`adr-0072-amendment-d1-scope.md:216-223`）：

1. **revert 本文件**（`docs/adr/adr-0072-d1-post-hook-stream-contract.md`）；
2. **revert §D7 的指针**并把两件事的 owner **还原**为 `adr-0072-d1-stream-redaction` 工作项 7
   （该提案已 SHIPPED，还原后在文档上重新变成「owner 已关闭但承担项未完成」的已知矛盾 ——
   这是回滚的**显式代价**，必须一并写入 amendment）；
3. **revert 三处文档同步**：ADR-0068 附录 A 口径、`docs/specs/dsl.md` REQ-W4-001-B、头注释修正；
4. **revert 守卫注册**（若已落）：移除 ctest `housekeeping_*` 与 `scripts/` 下的判据脚本；
5. **revert 计数与治理同步**：`docs/active-status.md` ADR 计数 92→91 + 状态统计回退；
   **revert 本 improvement 的 Status** 并重新生成索引（`gen-improvement-index.py`，`--check` 必须绿）；
   **revert 父提案残余风险 ⑤ 的闭合登记**（若已写）。

**不可回滚项**：本 ADR 登记的**残余风险事实**（P2 审计盲区、入口取消/pre-hook Deny 无 `start`/`end`、
`on_stream_end` 零调用点）在回滚后仍然为真 ⇒ 必须保留在父 amendment 的已知残留表里，
不得随回滚一起删除（否则等于把已知缺口从记录中抹掉）。

---

## 后果 / 代价

**正面**：§D7 两件事各有裁决（①=D1/D2，②=D4/D5）；D5 首次按**调用点**给出可判定义务；
空 counters 从猜测变**五态**；零 ABI 变化。

**负面 / 明确不做**：post-hook 永远看不到交付模式/字节数/截断；**P2 回放审计不完整**（盲区）；
Coordinator 执行中不可取消。**风险**：D4.2/D5 是**目标契约**、当前未实现 ⇒ 本 ADR **不能**作为
「ADR-0072 翻 ✅」的依据；头注释与 spec 的「MUST 分配」口径需在实现 change 里收敛。

---

## Verification（前瞻判据）

- [ ] §D7 两件事各有指向本 ADR 的裁决句（**待 architect 修订 amendment**；本 change 不改已签批 ADR）（①→D1/D2；②→D4/D5），且 §D6 状态描述同步。
- [x] `adr-0068` 附录 A 的 `stream{}` 口径 = 事实 4（**2 计数 `emitted`/`rejected` + `suppressed` + `ruleset`，无 `offered`**）。
- [x] `docs/specs/dsl.md` REQ-W4-001-B 与本 ADR D2/D4 一致（含 P2 回放不计 `offered`）。
- [x] **`execution_policy.h:261-262` 整段重写**：第一句改为「凡安装 `stream_chunk` 或需流审计的路径 MUST 非空」；
      第二句「为空时按不可回放处理」**需删除或改写** —— 该断言在代码中无对应实现（P2 回放门控读的是
      `node_executor.cpp:417` 的局部 `gate_counters`，`registry.cpp` 侧对 null counters 只跳过计数）。无 ABI 影响。
- [ ] 机判守卫（**文本层**）：`ToolResult` 无流字段 / `PostHook` 签名无流参数 /
      `on_stream_end` 调用点集合 == D5 矩阵（含**空变异对照**）—— **未做**，建议独立 change。
- [x] 机判守卫（**语义层**）：空 counters 的 hook 被解释为 ObservationUnavailable；
      注册为 ctest（`test_stream_end_call_sites` / `test_tool_cancel_semantics`）。
- [x] 实现 change 守卫：**P1 全拒 / P2 正常回放 / P2 全拒 / P3 真流式取消 / 空 counters / suppressed 路径 hook 判定** 六反例；
      且 `on_stream_end` 按 **D5 矩阵的每个可达点各恰好一次**（**R1 正常/失败 · R2 · R3 正常/失败/取消 · R5**；R4 不调），
      tail 外发/丢弃与 `emitted`/`rejected` 一致。
- [ ] **治理同步**：父提案 `adr-0072-d1-stream-redaction.md` 残余风险 ⑤ 的闭合登记；
      本 improvement Status（当前 🔴 OPEN）与索引（`gen-improvement-index --check`）；
      `docs/active-status.md` ADR 计数 91→92。
- [x] **ADR-0072 状态**：本 ADR 签批后**仍为 🟡 Partial**，直到 D4.2/D5 实现与守卫落地。
      → **2026-12-12 已闭合**：D4.2/D5 由 change `2026-12-12-adr0072-post-hook-stream-impl` 落地（commit `41c13108` /
      `1447ab51`），文本层守卫 `scripts/check-stream-end-call-sites.sh`（ctest `housekeeping_stream_end_call_sites`）+
      语义层守卫 `test_stream_end_call_sites` / `test_tool_cancel_semantics` 均已注册 ⇒
      作者于 2026-12-12 签批 ADR-0072 翻为 `✅ Approved`（依据见 `adr-0072-dsl-node-extensions.md`
      §2026-12-12 翻牌记录）。本条原文保留，勾选为闭合记录。
