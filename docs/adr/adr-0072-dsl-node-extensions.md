# ADR-0072: DSL 节点扩展 (stream: / $var / declarative style / backend:)

## 状态

✅ **Approved** (2026-12-12 作者签批 — 翻牌依据：见下方「2026-12-12 翻牌记录」段)
**历史翻牌记录（2026-09-02，原文保留不改）**：🟡 **Partial** (2026-09-02 — 翻牌依据：D3 `declarative style` + D5 `双语法共存期基础设施` 在 ADR 仍 🔍 Proposed 时 ship，违反 [STATUS-GLOSSARY.md](../../adr-management/STATUS-GLOSSARY.md) "Proposed = 未到实施阶段" 定义；按本项目治理惯例 [ADR-0073 增量翻牌路径](./adr-0073-tool-json-schema-contract.md) 由 🔍 Proposed → 🟡 Partial；D1 `stream:true` + D4 `backend:` 字段未实施，D2 `$var` 因 Evidence Gate = Conditional 未触发维持 N/A（**2026-12-10 真实 3 模型重测：parse_valid 38% ⇒ FAIL，仍不触发**）)
**⚠️ 2026-12-09 订正**：上段是 **2026-09-02 翻牌时点**的记录（当时 D1 / D4 确实未 ship），
**当前各决策的实施状态以下表为准** —— D4 已于 2026-09-03 ship、D1 为「契约+实现 ship 但**生产未接线**」
（见下表 D1 行与 §附录 A）。整体 Status 维持 `🟡 Partial` 不变。
**⚠️ 2026-12-12 订正**：上一条的「维持 `🟡 Partial`」结论**已过时** —— 本 ADR 已于 **2026-12-12**
由作者签批翻为 `✅ Approved`（依据见「2026-12-12 翻牌记录」段）；上方 2026-09-02 / 2026-12-09 两段
**原文保留不改**，仅作历史留痕。

**翻牌时点状态分类**：
| 决策 | 节点/字段 | 当前状态 | 备注 |
|------|----------|:---:|------|
| **D1** | `stream: true` 扩展到所有 tool_call/dsl_call (shell_exec 留 W5) | ✅ **已 ship（2026-12-12 翻牌：裁决已出 + 实现已落）** | 阶段 A (2026-09-03 commit `c61a6d0`): parser 字段透传. 阶段 B (2026-09-04): IStreamHandle L1 契约层 + BufferedStreamHandle/CallbackStreamHandle 参考实现 + NodeExecutor `set_stream_sink()` 注入点 + 2 类节点 (tool_call/dsl_call) V1 切片回放. shell_exec NodeType 不存在 (per `node.h:22-34` NodeType 枚举) —— W5 交付的是 D4 `backend:` parser, **未新增** shell_exec NodeType. ⚠️ **2026-12-09 订正**：① **生产零接线**（`set_stream_sink` 生产侧零调用 ⇒ `stream: true` 在真实运行里只打 WARN 后照常同步执行）② 语义是**完成后切片回放**、非实时（`utf8_chunks` 更把整份输出全量物化）③ 本 ADR §D1「实施」清单里 **4 项 ❌ 未实现**（`ToolResult.stream_handle`〔推/拉方向相反〕/ `tool.execution.stream.chunk` 事件 / ToolCoordinator post-hook 收 stream 事件 / 「复用 `ILLMProvider::generate_stream()`」未复用）+ **4 项 ⚠️ 载体或机制不同**（`ToolCall` 字段载体〔ADR 引用的头文件不存在〕/ `stream_handle` 路径与命名 / `stream_chunk_size`〔实际固定 64〕/ 3 处分流少 `shell.exec` 一类 + 背压机制）④ 生产接线与实时化已独立立项（`.rddf/improvements/tool-execution-update-streaming.md`）。逐项核对见 §附录 A。⑤ **2026-12-09 生产接线已落地**（change `2026-12-09-tool-execution-update-streaming`）：`DSLEngine::set_stream_sink()` 可选注入（默认 `nullptr` ⇒ 行为不变），配置透传到 `NodeExecutor`；`stream: true` 的 tool_call 节点把工具**执行中的增量**直接推给 sink（工具不产出增量时回退 V1 切片回放）。同时 `tool.execution.update` 成为工具增量的生产事件（ADR-0068 附录 A v2.2）。⚠️ 上面 ③ 的 4 项 ❌ **仍未实现**（`ToolResult.stream_handle` / `tool.execution.stream.chunk` / post-hook 收 stream / 复用 `generate_stream`）——本批实现的是**另一条**（推、context 传参）通道，不是那 4 项的替代声明。⚠️ **2026-12-09 scope 收敛**：这 4 项 **不再是待补 TODO**（`ToolResult.stream_handle` 不采用 / `tool.execution.stream.chunk` 已被 `tool.execution.update` 取代 / 「复用 `ILLMProvider::generate_stream()` 模式」记为解释偏差 / post-hook 收 stream **未决**——契约与代码均留后，见 amendment D7），裁决见 [ADR-0072 v1.1 amendment](./adr-0072-amendment-d1-scope.md)；**D1 整体仍 🟡 Partial**（**post-hook 收 stream 未决**；⚠️ Evidence Gate 已于 2026-12-10 做**真实 3 模型重测** = FAIL，见 [baseline](../../audits/2026-12-10-execution-baseline-real.md)）。**⚠️ 2026-12-12 订正**：上句「D1 整体仍 🟡 Partial（post-hook 收 stream 未决）」**已过时** —— post-hook 收 stream 已由补充 ADR [`adr-0072-d1-post-hook-stream-contract.md`](adr-0072-d1-post-hook-stream-contract.md)（✅ Approved 2026-12-12）裁决 + change `2026-12-12-adr0072-post-hook-stream-impl`（commit `41c13108`）落地 ⇒ **D1 = ✅ 已 ship**（判据：裁决已出 + 实现已落）；上方 4 项 ❌ / 4 项 ⚠️ 的 as-built 逐项记录**原文保留**，见 §附录 A |
| **D2** | `$var` 替代 `{{ }}` | ⏸ N/A | 触发条件 parse-valid < 85%。[2026-09-02 Evidence Gate 决议 = Conditional](../../audits/2026-09-02-evidence-gate-v1.md)（依据是 **mock** 88.24%）→ 未触发。**2026-12-10 依据升级为真实数据**：[真实 3 模型 baseline](../../audits/2026-12-10-execution-baseline-real.md) `parse_valid` **38%**（3 模型 × 54 golden task，`api_errors = 0`；加字段 schema 的对照实验 60%）⇒ **仍 < 85%**，D2 继续不触发。⚠️ 该数字与新 prompt 绑定、**不可**与旧 mock 数字直接比较（口径见 baseline §一） |
| **D3** | `declarative style` (`exec:` 语法糖) | ✅ **已 ship** | `src/modules/parser/declarative_style.{h,cpp}` (C6: ADR-0072 D3 标注) + `markdown_parser.cpp:164,198` 集成钩子 + `tests/test_dsl_extensions.cpp` |
| **D4** | `backend:` 字段 | ✅ **已 ship (2026-09-03)** | `src/modules/parser/node_factory.cpp:37-47` (backend 提取 + `env:`→`env_vars:` 别名 + 并存时 `env_vars:` 优先) + `tests/test_dsl_extensions.cpp:410-509` W5 测试 (backend/docker + backward-compat) + `docs/specs/dsl.md:1548-1553` REQ-W5-001. ADR-0075 D4 backend_policy.h 已 ship + DSL 解析器对接闭环. OpenSpec archive: `2026-09-03-adr-0072-d4-backend-parser/`. 翻牌依据: dual-agent 调研 (2026-10-14) 独立验证. **ADR 维持 🟡 Partial** (D1 的 post-hook 收 stream 仍未决；Evidence Gate 已于 2026-12-10 做真实 3 模型重测 = FAIL，不再是未做项). **⚠️ 2026-12-12 订正**：上句「ADR 维持 🟡 Partial」**已过时** —— 本 ADR 已于 2026-12-12 由作者签批翻为 `✅ Approved`（依据见 §2026-12-12 翻牌记录）；D2 达终态 N/A（触发条件未达）、D6 维持 OFF（终态） |
| **D5** | 双语法共存期基础设施 | ✅ **已 ship (D3 arm)** | D3 arm (`exec: ↔ type: tool_call`) 共存基础设施已 ship（含 `dual_syntax_lint.cpp` C7 + `test_dsl_extensions.cpp` backward compat）；D2 arm（`$var ↔ {{}}`）未触发 N/A（等真实 3 模型 baseline FAIL）|
| **D6** | `try/catch/finally` 节点族 | ⛔ OFF | ADR-0071 §3.C "默认不做"；不计入翻牌范围 |

**翻牌触发**：2026-09-02 实施 `from-roadmap-phase-6c-execution-dsl` change（OpenSpec change，已 ship），翻牌 OpenSpec 待建：`2026-09-02-adr-0072-flip-to-partial`（per single-dev mode 治理：issue + Self-Review Checklist + 24h cooling-off）。

**证据基础**：
- D3 ship 实证：`src/modules/parser/declarative_style.cpp:2`（文件头注释 "C6: ADR-0072 D3 declarative style `exec: [...]` 解析"）+ `src/modules/parser/declarative_style.h:2`（同样注释）+ `src/modules/parser/CMakeLists.txt:4` 注册
- D5 ship 实证：`src/modules/parser/markdown_parser.cpp:38,164,198` 三处 C6 集成钩子
- 测试覆盖：`tests/test_dsl_extensions.cpp`（per ADR-0072 C6 spec "test_dsl_extensions 4 cases"）
- 治理异常文档化：D3/D5 实施先于 ADR 翻牌（per single-dev mode 治理允许）

**翻牌后保留 Proposed 属性的部分**（2026-09-02 翻牌时点记录）：D1（强制必补）/ D4（强制必补）当时未 ship，ADR 维持 🟡 Partial 而非 ✅ Approved；后续 Evidence Gate 真实 3 模型重测（Sprint 25+ carry-over）若 FAIL 触发 D2，则 D5 双语法共存期需要 6 个月双语法过渡。
**⚠️ 2026-12-09 订正**：D4 已于 2026-09-03 ship（见上表 D4 行）；D1 见上表 D1 行（生产未接线）。
ADR 维持 `🟡 Partial` 的原因（**2026-12-10 更新**）—— D1 仍不完整（**post-hook 收 stream 未决**，见 v1.1 amendment §D7）。⚠️ 原列的第二条理由「Evidence Gate 真实 3 模型重测未做」**已消除**：2026-12-10 已完成（`parse_valid` 38% ⇒ FAIL），见 [baseline](../../audits/2026-12-10-execution-baseline-real.md)。

> **订正（2026-12-12）**：最后这条理由**也已消除** —— post-hook 收 stream 已由
> [`adr-0072-d1-post-hook-stream-contract.md`](adr-0072-d1-post-hook-stream-contract.md)（✅ Approved 2026-12-12）
> 裁决（D1/D2/D4/D5），且 D4.2/D5 已由 change `2026-12-12-adr0072-post-hook-stream-impl` 落地（commit `41c13108`）。
> ⇒ **本 ADR 已无「未决」项**；整体状态 `🟡 Partial` → `✅ Approved` 的翻牌由作者裁决
> （状态与理由的最终写法以作者签批为准）。⚠️ 补充 ADR 的 D1 明确：post-hook **不参与流**（只能读 `stream_counters`），
> 因此「D1 已完整」的判据是**裁决已出 + 实现已落**，不是「hook 能消费流」。

### 2026-12-12 翻牌记录（作者签批 → ✅ Approved）

**签批**：作者于 2026-12-12 批准 ADR-0072 由 `🟡 Partial` 翻为 `✅ Approved`（本次会话内显式确认）。
**签批前提**（逐条可核对，均为已落地事实，非推断）：

| # | 翻牌条件项（§复审节点 line「D1+D4+D2+D3+D5 全 ship + D6 维持 OFF」） | 状态 | 证据 |
|---|---|---|---|
| 1 | **D1** `stream: true` 扩展到所有 tool_call/dsl_call | ✅ 完成（裁决已出 + 实现已落） | 生产接线已落地（change `2026-12-09-tool-execution-update-streaming`）；post-hook 收 stream 的**契约**已由补充 ADR [`adr-0072-d1-post-hook-stream-contract.md`](adr-0072-d1-post-hook-stream-contract.md)（✅ Approved 2026-12-12）裁决，**实现**已由 change `2026-12-12-adr0072-post-hook-stream-impl` 落地（commit `41c13108` / `1447ab51`）；文本层守卫 `scripts/check-stream-end-call-sites.sh`（ctest `housekeeping_stream_end_call_sites`）+ 语义层守卫 `test_stream_end_call_sites` / `test_tool_cancel_semantics` |
| 2 | **D2** `$var` 替代 `{{ }}` | ⏸ N/A（触发条件未达，**非未决**） | 触发条件 = Evidence Gate `parse_valid < 85%` ⇒ `GateStatus::Fail`。真实 3 模型实测 38%（2026-12-10）虽 < 85%，但根因是 **prompt 未给字段 schema**（对照实验加 schema 约束 → 60%）；ADR-0074 §D4 的 FAIL 档补救路径是「加 few-shot / 强化 schema 约束」而非迁移 `$var`。v2 重测 `parse_valid 0.994` ⇒ PASS ⇒ 触发条件不再成立。⇒ 维持「不迁移到 `$var`」，**依据由 mock 换成真实数据**（状态不变） |
| 3 | **D3** `declarative style` (`exec:`) | ✅ 已 ship | `src/modules/parser/declarative_style.{h,cpp}` + `markdown_parser.cpp:164,198` + `tests/test_dsl_extensions.cpp` |
| 4 | **D4** `backend:` 字段 | ✅ 已 ship (2026-09-03) | `src/modules/parser/node_factory.cpp:37-47` + `docs/specs/dsl.md:1548-1553` REQ-W5-001 + ADR-0075 D4 闭环 |
| 5 | **D5** 双语法共存期基础设施 | ✅ 已 ship (D3 arm) | `dual_syntax_lint.cpp` C7 + backward-compat 测试；D2 arm 未触发 ⇒ 不启动 6 个月双语法共存期 |
| 6 | **D6** `try/catch/finally` 节点族 | ⛔ OFF（维持） | ADR-0071 §3.C「默认不做」；OFF 是**终态**不是未决项 |

**⇒ 条件满足**：D1/D3/D4/D5 已完成、D2 达终态 N/A（非未决）、D6 维持 OFF ⇒ 本 ADR 满足 §复审节点
的翻牌条件，由作者签批翻为 `✅ Approved`。

**⚠️ 本次翻牌的边界（不扩大承诺）**：
- 翻的是**本 ADR 的整体状态**，不改动任何决策内容（D1–D6 的裁决与 as-built 记录一律原文保留）。
- D1 的「完成」判据 = **裁决已出 + 实现已落**（补充 ADR 的 D1 明确 post-hook 不参与流），
  **不是**「hook 能消费流」——后者已被明确否决，不是待补项。
- ⚠️ **D1 的 as-built 逐项差异（4 项 ❌ / 4 项 ⚠️ 载体不同）仍见 §附录 A**，翻牌不抹除该记录；
  其中 `ToolResult.stream_handle` **不采用** / `tool.execution.stream.chunk` **已被 `tool.execution.update` 取代** /
  「复用 `generate_stream` 模式」**记为解释偏差** —— 三项是 scope 收敛的终态，不是「未实现」。
- ⚠️ **治理异常仍留痕**：2026-09-02 翻牌先于实施（单开发模式允许，但已文档化）—— 本次翻牌不追溯清理该记录。
- ⚠️ **本次是状态翻牌，不是新决策**：无需 24h cooling-off（无新决策内容落地），但仍按 single-dev 模式
  记录作者签批时点以备追溯。

**关联同步点**（本次一并更新，避免跨文档口径不一致）：
`docs/adr/adr-0072-amendment-d1-scope.md` §D6（其「维持 Partial」结论已于 2026-12-12 失效）·
`docs/adr/adr-0072-d1-post-hook-stream-contract.md` Verification 末项（D4.2/D5 守卫已落地）·
`docs/active-status.md` ADR 计数（Approved 67→68 / Partial 11→10，以 `tools/doc_metrics.py` 实测为准）·
`docs/adr-management/relationships.md`（自动生成，重跑 `tools/adr_relationships.py`）。

## 领域

L0 运行时 / DSL 语言演进 / 节点族扩展 / LLM-DSL 协同

## 关联

### 父 ADR
- [ADR-0071 — LLM-native AgenticDSL 架构](./adr-0071-llm-native-agenticdsl-architecture.md) §决策 D3 (本 ADR 是 D3 的具体实施: 5 个 DSL 节点/字段扩展)
- ADR-0071 §3.A 必补 / §3.B 条件性 / §3.C 不做 — 优先级分层 (本 ADR 严格遵守)
- ADR-0071 §决策 D5 (本 ADR `$var` 与 `$var`/`{{}}` 双语法共存期 6 个月)

### 上游锚定
- [ADR-0008 — 结构化 Context](./adr-0008-structured-context.md) — `$var` 引用 LayeredContext.working.data.* 路径
- [ADR-0073 — Tool JSON Schema 契约](./adr-0073-tool-json-schema-contract.md) — ToolMetadata V3 schema 是 stream/ 后端选型的约束接口
- [ADR-0074 — Prompt Engineering + Evidence Gate](./adr-0074-prompt-evidence-gate.md) — §决策 D4 Evidence Gate 是本 ADR §决策 D2 (D2 $var) 和 §决策 D6 (D6 try/catch 默认不做) 的触发条件
- [ADR-0075 — EnvBackend Local + Docker](./adr-0075-env-backend-local-docker.md) — §决策 D4 `backend:` 字段 (本 ADR D4 衔接)

### 平行/下游
- ADR-0076 (DSL Engine as MCP Server) — 本 ADR stream: 字段可作为 MCP `tools/call` 扩展 (Phase 7+)

### 规范
- [`docs/specs/dsl.md`](../specs/dsl.md) v3.10 — 当前 DSL 规范 (本 ADR 实施后升至 v3.11)
- [`docs/specs/architecture.md`](../specs/architecture.md) §2.1 — 三层架构 (D6 try/catch 必须不违反此约束)
- Inja template syntax `{{ }}` — 当前 Context 插值 (本 ADR `$var` 双语法共存期)

---

## 背景

### 问题

ADR-0071 §决策 D3 列出 5 个 LLM-native 必需的 DSL 节点/字段扩展。当前 5 个具体空白:

1. **`stream: true` 仅 LLM** — `dsl.md §5.5.3` 只对 `dsl_call` 生效; `tool_call` / `shell.exec` 无法流式输出 (用户需求: 长输出实时显示)
2. **`$var` 替代 `{{ }}` 未引入** — Inja `{{ }}` 与 Markdown fenced DSL 频繁冲突, LLM parse 失败率高 (ADR-0074 D3 baseline 测量)
3. **declarative style 缺失** — 当前 imperative `type: tool_call` + `tool: ...` 语法冗长, LLM-friendly declarative style 未提供
4. **`backend:` 字段未落地** — ADR-0071 D3 §3.A "无 env: 声明" 已识别; ADR-0075 D4 实施重命名为 `backend:`, 本 ADR 衔接
5. **`try/catch` 节点族空白** — LLM 无法声明错误恢复; 但 ADR-0071 §3.C 明确 "默认不做" (违反 3 层架构)

### 解决方案

按 ADR-0071 §3.A/3.B/3.C 优先级分层实施 5 个节点/字段扩展:

| 决策 | 节点/字段 | ADR-0071 优先级 | 触发条件 |
|------|----------|:---:|------|
| **D1** | `stream: true` 扩展到所有 tool_call / shell.exec / dsl_call | §3.A 必补 | 直接实施 |
| **D2** | `$var` 替代 `{{ }}` | §3.B 条件性 | ADR-0074 Evidence Gate parse-valid < 85% |
| **D3** | declarative style (`exec:` 语法糖) | §3.B 条件性 | 用户反馈 + 85% ≤ parse-valid < 90% (Evidence Gate 临界带) |
| **D4** | `backend:` 字段 | §3.A 必补 | 直接实施 (ADR-0075 D4 已设计) |
| **D5** | 双语法共存期 6 个月 | §3.D breaking change 政策 | D2+D3 触发后强制 |
| **D6** | `try/catch/finally` 节点族 | §3.C 不做 | 默认 OFF; 子图表达力不足证明 + Evidence Gate PASS |

### 已实证证据

- **ADR-0071 §3.A/3.B/3.C 已分层**: 5 个扩展的优先级 + 触发条件已权威定义
- **Inja `{{ }}` 与 Markdown 冲突**: `docs/specs/dsl.md` 已记录 (line 141)
- **`stream: true` LLM 流式已 ship**: `dsl.md §5.5.3` + `examples/agent_loop/` 演示
- **ToolCoordinator hook 体系** (ADR-0069): stream callback 可作为 post-hook 注入

---

## 决策

### D1. `stream: true` 扩展到所有 tool_call / shell.exec / dsl_call

**目标**: 所有调用类节点支持流式输出, 解决长输出实时显示 + LLM 训练数据采集粒度问题。

**当前状态** (per `docs/specs/dsl.md §5.5.3`):

```yaml
- type: dsl_call
  target: llm.call
  args: {prompt: "...", max_tokens: 1000}
  stream: true              # ✅ 已支持
- type: tool_call
  tool: fs.read
  arguments: {path: "/etc/hostname"}
  # ❌ 不支持 stream (一次性返回)
```

**扩展后** (本 ADR):

```yaml
- type: tool_call
  tool: fs.read
  arguments: {path: "/var/log/syslog"}
  stream: true              # ✅ 新增
  stream_chunk_size: 4096   # 每次 callback 推送字节数 (default: 1024)

- type: shell.exec
  cmd: "tail -f /var/log/syslog"
  stream: true              # ✅ 新增 (shell 流式, 复用 ADR-0075 LocalBackend pipe)

- type: dsl_call
  target: llm.call
  args: {prompt: "..."}
  stream: true              # 已支持 (无变化)
```

**流式协议**:

1. **回调接口**: 复用 `ILLMProvider::generate_stream()` 模式
2. **Stream handle**: `ToolResult.stream_handle` (类似 `std::unique_ptr<IStreamHandle>`)
3. **API**: `while (auto chunk = handle->next()) { /* process */ }`
4. **背压**: `IInteractionBus` event-driven (Phase 2 ADR-0030 V2 衔接)

**实施**:

- `include/agenticdsl/types/tool_call.h` — ToolCall 增加 `stream` + `stream_chunk_size` 字段
- `src/common/llm/stream_handle.h/cpp` — IStreamHandle 接口 + ToolStreamHandle 实现
  —— ⚠️ **2026-12-09 订正**：该路径**不存在**（实际在 `include/agenticdsl/contract/i_stream_handle.h` + `src/common/runtime/stream_handle.{h,cpp}`）；**ToolStreamHandle 这个类从未存在**（`grep -rn ToolStreamHandle` = 0，实际是 `BufferedStreamHandle` / `CallbackStreamHandle` 两个参考实现）。
- `src/modules/executor/node_executor.cpp` — tool_call / shell.exec / dsl_call 3 处分流逻辑
- ToolCoordinator execute 流支持 stream response (post-hook 收到 stream 事件)

**⚠️ as-built 订正（2026-12-09）**：上面的「实施」清单是**决策原文（as-designed）**，
实际落地与它**不一致** —— 逐项核对（4 项 ❌ 未实现 + 4 项 ⚠️ 载体/机制不同）、
治理漂移（生产未接线）与 **YIELD 节点区分**见 **[附录 A — D1 as-built 订正](#附录-a--d1-as-built-订正2026-12-09-实测)**。

> **⚠️ 本节 scope 已由 v1.1 amendment 收敛（2026-12-09）** —— 上面的「实施」清单**不再是待补 TODO**：
> `ToolResult.stream_handle` **不采用**（`ToolResult` 保持可拷贝值类型）、`tool.execution.stream.chunk`
> **已被** `tool.execution.update` 取代、「复用 `generate_stream` 模式」记为**解释偏差**、
> post-hook 收 stream **未决**（流式脱敏边界见 amendment D4；post-hook 收 stream 的契约与代码均留后，见 D7）；覆盖矩阵与 payload 两形态见
> **[ADR-0072 v1.1 amendment — D1 scope 收敛](./adr-0072-amendment-d1-scope.md)**。
> ⚠️ **整体 Status 仍为 🟡 Partial**（**post-hook 收 stream 未决**；Evidence Gate 已于 2026-12-10 做真实 3 模型重测 = FAIL，不再是未做项），本 amendment **不改变**它。


### D2. `$var` 替代 `{{ }}` — Evidence Gate 条件性触发

**触发条件**: ADR-0074 Evidence Gate D4 `parse-valid < 85%` 测量结果。

> **2026-12-10 真实测量（本条依据已从 mock 升级）**：[Evidence Gate 真实 3 模型 baseline](../../audits/2026-12-10-execution-baseline-real.md)
> —— 3 模型（`subq-savant-1.4-free` / `mimo-v2.6-flash` / `qwen3.8-flash`）× 54 golden task
> = 162 样本，`parse_valid` **0.383**、`api_errors = 0` ⇒ **FAIL（< 85%）** ⇒ **D2 继续不触发**。
> ⚠️ **两条口径必须连着读**：① 该数字绑定**新 prompt**（格式约束版），与 2026-09-02 的 mock 88.24%
> **不可直接比较**；② 失败主因是「节点字段不全」（`out_of_range` 80 次 + `Missing output_keys` 15 次），
> 加字段 schema 的对照实验升到 0.600 —— **仍 < 85%**，故「不触发」的结论成立。

**目标**: 引入 `$var` 语法替代 Inja `{{ }}`, 解决 Markdown fenced DSL 频繁冲突。

**双语法对比**:

| 语法 | 例子 | 优点 | 缺点 |
|------|------|------|------|
| Inja `{{ }}` | `Working dir: {{ ctx.working.data.workdir }}` | 已 ship; 模板逻辑强 | 与 Markdown 冲突 (`{{ ... }}` 在 fenced block 内被误解析) |
| `$var` | `Working dir: $ctx.working.data.workdir` | 与 Markdown 兼容; LLM-friendly | 需新增解析器 |

**新语法**:

```yaml
- type: assign
  target: $ctx.working.data.user_id
  value: $ctx.working.data.input.user_id

- type: assert
  condition: $ctx.working.data.count > 0
  message: "Count must be positive"

- type: tool_call
  tool: github.get_pr
  arguments:
    repo: $ctx.working.data.repo
    pr_number: $ctx.working.data.pr_id
```

**双语法共存期 6 个月** (per ADR-0071 §3.D):

- **Phase 1** (引入后 0-3 月): `{{ }}` 与 `$var` 同时支持, LLM Prompt V3 标注首选 `$var`
- **Phase 2** (3-6 月): 默认 deprecation warning on `{{ }}`; LLM Prompt V3.5 强调 `$var`
- **Phase 3** (6 月后): `{{ }}` 解析支持移除, `$var` 成为唯一语法

**实施**:

- `include/agenticdsl/types/value_ref.h` — ValueRef AST 节点 (`$ctx.path.to.field`)
- `src/modules/parser/value_ref_parser.cpp` — `$var` 语法解析 (正则 + AST)
- `src/modules/executor/value_ref_resolver.cpp` — 运行时 $var → LayeredContext 路径解析

**风险**:

- LLM 训练数据需重标注 (`{{ }}` → `$var`), 估时 +1 周 (ADR-0074 衔接)
- 已 ship 的 `examples/` 7 个 demo 需迁移 (向后兼容期内可选)

### D3. declarative style (`exec:` 语法糖) — 用户反馈 + parse-valid 临界触发

**触发条件** (BOTH 必需):

1. 用户反馈 (declarative style 受欢迎)
2. ADR-0074 Evidence Gate 测量 `85% ≤ parse-valid < 90%` (Evidence Gate 临界带 — gate 已 PASS 但距稳定还有 5% 余量, declarative style 作为进一步优化路径)

**为何用临界带而非 `< 90%`**: 避免与 ADR-0074 D4 GO gate (≥85%) 冲突 — 若 gate 85% PASS 时 D3 永远不触发, 路径失效; 临界带 85% ≤ x < 90% 明确 D3 是"已可用但待优化"区间的优化路径, 不与 gate 重叠。

**目标**: 引入 LLM-friendly 节点语法, 简化 imperative 风格。

**当前 imperative 风格** (default):

```yaml
- type: tool_call
  tool: fs.read
  arguments:
    path: "/etc/hostname"
```

**新 declarative 风格** (语法糖):

```yaml
- exec: fs.read
  with:
    path: "/etc/hostname"
```

或更紧凑 (单行):

```yaml
- exec: "fs.read --path=/etc/hostname"
```

**实施**:

- 解析器增加 `exec:` 节点识别 (MarkdownParser §决策 D2)
- `exec:` 节点 transform 为 `type: tool_call` + `tool: <name>` + `arguments: <with>` (零运行时开销, 仅 syntactic sugar)
- LLM Prompt V3.5 标注 declarative style 优先

**优先级**:

- 用户反馈主导 — 仅在用户偏好 declarative 时启用
- 默认仍 imperative (向后兼容, 不强制)

### D4. `backend:` 字段 — 衔接 ADR-0075 §决策 D4 (已设计, 本 ADR 实施)

**目标**: DSL 节点 `shell.exec` / `dsl_call` 显式声明执行后端, 多环境隔离。

**当前草案** (per ADR-0071 §3):

```yaml
- type: shell.exec
  cmd: "ls -la /tmp"
  env: production          # ⚠️ 与 ExecOptions.env 冲突
```

**重命名 + 新字段后** (per ADR-0075 D4 + 本 ADR D4):

```yaml
- type: shell.exec
  cmd: "ls -la /tmp"
  env_vars:                # ExecOptions.env 重命名 (向后兼容 1 Sprint 别名)
    DEBUG: "1"
  backend: local           # 本 ADR 新增: 执行目标 (D4)
  timeout: 30000
```

**字段语义**:

| 字段 | 作用域 | 例子 |
|------|--------|------|
| `env_vars` | 进程环境变量 | `DEBUG=1`, `PATH=...` |
| `backend` | 执行目标 | `local`, `docker:container_xyz`, `docker:python:3.12` |
| `working_dir` | 工作目录 | `/workspace` |

**默认值**:

- 缺省 `backend: local` (向后兼容)
- 缺省 `env_vars: {}` (不继承 parent env)
- 缺省 `working_dir: $ctx.working.data.cwd` (LayeredContext.working.data.cwd)

**LLM Prompt V3 标注**:

- "若需沙箱隔离, 显式 `backend: docker:<image>`; 默认 local 仅适用 trusted context"
- ADR-0074 D5 两阶段 prompt 注入包含 backend 选择提示

**实施细节** (见 ADR-0075 §决策 D4):

- DSL 解析器支持 `backend:` 字段 + `env:` → `env_vars:` 别名 (1 Sprint 后删除别名)
- ToolCoordinator pre-hook (EnvValidationHook) 强制 backend policy
- 审计: `env.backend.exec.{start,end}` 事件 (ADR-0068)

### D5. 双语法共存期 (Breaking Change 政策)

**目标**: ADR-0071 §3.D 强制 6 月双语法共存期, 避免破坏现有 LLM 训练数据 + 已 ship 示例。

**适用范围** (D2+D3 触发后):

- D2 `$var` ↔ `{{ }}` 共存 6 月
- D3 `exec:` ↔ `type: tool_call` 共存 6 月
- D4 `env:` ↔ `env_vars:` 共存 1 Sprint (短, 非 6 月)

**共存机制**:

1. **解析器同时支持**: 两套语法都解析为同一 AST (内部表示统一)
2. **Lint 工具**: `tools/dsl_lint.py` 报告已 deprecated 语法使用情况
3. **Prompt 模板**: 每月更新 LLM Prompt V3.x, 渐进标注首选语法
4. **JSONL 训练数据**: 重标注按月, 旧样本保留 (Wave 5+ Fine-tune 用)
5. **弃用警告**: 解析时 `stderr` 输出 deprecated 提示 (不报错)

**移除条件**:

- 6 月后 + LLM Prompt V4 全部使用新语法 + 训练数据 ≥90% 新语法

### D6. `try/catch/finally` 节点族 — 默认 OFF, Gated (per ADR-0071 §3.C)

**触发条件** (BOTH 必需):

1. **子图表达力不足证明**: 现有 20+ stdlib 子图 (auth/human/math/utils/inference) 无法表达 LLM 频繁生成的错误恢复模式 (e.g. "retry 3 times then fallback")
2. **ADR-0074 Evidence Gate PASS**: Wave 2 → Wave 3 推进已成功, parse-valid ≥85% + task-success 阈值达标

**目标** (触发后): LLM 声明式表达错误恢复, 减少 imperative retry 代码。

**节点语法** (草案, 触发后定稿):

```yaml
- try:
    steps:
      - tool_call: github.get_pr
        arguments: {pr_id: $ctx.working.data.pr_id}
  catch:
    - on_error: ERR_NETWORK
      steps:
        - assign: $ctx.working.data.retry_count
          value: $ctx.working.data.retry_count + 1
        - if: $ctx.working.data.retry_count < 3
          then: [retry from try]
  finally:
    - tool_call: audit.log
      arguments: {event: "pr_check_done"}
```

**约束** (per ADR-0071 §3.C):

- ❌ **不破坏 3 层架构** (`specs/architecture.md §2.1`) — try/catch 必须在 L1 层, 不下沉到 L0
- ❌ **不引入新错误码** — 复用 ADR-0031 IExecutionPolicy + ErrorCode 体系
- ❌ **不绕过 ApprovalHandler** — catch 步骤仍需 approval

**默认 OFF 理由** (per ADR-0071 §3.C):

> ❌ **原生 `try/catch/finally` 节点族（默认不做）**——违反 3 层架构（dsl.md §2.1）。先做子图，原生节点族需证明子图表达力不足。

**实施** (触发后, 估时 3-4 周):

- `src/modules/parser/error_handling_parser.cpp` — try/catch/finally AST 节点
- `src/modules/executor/try_catch_executor.cpp` — 错误传播 + catch 匹配 + finally 执行
- `tools/dsl_lint.py` — 错误处理深度检查 (避免 catch-all 黑洞)
- 训练数据: 50+ error recovery examples 采集

---

## 不变量

### 长期不变量

1. **D1 `stream: true` 是可选字段** — 缺省 false (向后兼容)
2. **D2 `$var` 触发前, 仅 `{{ }}` 语法** — ADR-0074 Evidence Gate parse-valid < 85% 测量前置条件
3. **D3 declarative style 仅语法糖** — 运行时 AST 与 imperative 风格一致
4. **D4 `backend:` 缺省 `local`** — 已 ship 示例零修改运行
5. **D5 双语法共存期严格 6 月** — 不得提前删除旧语法 (除非满足 D5 移除条件)
6. **D6 `try/catch` 默认 OFF** — ADR-0071 §3.C 权威; 触发前不实施
7. **所有扩展优先 stdlib 子图实现** — LLM-native 收益优先来自子图, 原生节点族是 fallback

### LLM 训练数据不变量

```
JSONL 训练数据 (ADR-0074 D6) 必须标注 syntax_version: "v3.10" | "v3.11"
v3.10 样本用 {{ }}; v3.11+ 样本用 $var
混用样本按 deprecated 标记, 用于 Phase 2 警告训练
```

### 解析器不变量

```
DSL 解析器 MUST 支持以下语法 (v3.11):
- type: tool_call + arguments (imperative, 默认)
- exec: + with (declarative, D3 触发后)
- stream: true (D1 强制)
- backend: <spec> (D4 强制)
- $var 引用 (D2 触发后)
- {{ }} 引用 (D2 触发后, 6 月共存期)
- try/catch/finally (D6 触发后, 默认 OFF)
```

---

## 风险

### 高风险

| 风险 | 缓解 |
|------|------|
| **D2 `$var` 与 Inja `{{ }}` 解析冲突** — 共存期两套语法同时解析, 优先级混乱 | 解析器明确优先级: `$var` 在 fenced block 优先, `{{ }}` 在 line text 优先; LLM Prompt V3.x 明确首选 `$var`; CI 测试覆盖混用 |
| **D3 declarative style 解析歧义** — `exec: foo` 可能被误识为普通文本 | 解析器 require `exec:` 在 YAML list item 首字段 (`- exec:`), 其他位置视为文本 |
| **D6 `try/catch` 触发后破坏 3 层架构** — catch handler 跨层调用 | ADR-0071 §3.C 约束强制: catch 步骤必须在 L1 层, 不下沉 L0; Linter 检查; 架构组评审 |

### 中风险

| 风险 | 缓解 |
|------|------|
| **D4 `backend:` 字段强制后, 已 ship DSL 文件 migration** — 现有 `.agent.md` 仍用 `env:` 字段 | 向后兼容: 解析器接受 `env:` 作为 `env_vars:` 别名 (1 Sprint); Lint 报告需迁移文件 |
| **D1 `stream: true` 工具实现参差** — 部分 PDK 工具不支持流式 | ToolMetadata V3 增加 `supports_stream: bool` 字段 (ADR-0073 衔接); 解析器拒绝对不支持流式的工具启用 stream |
| **D2 `$var` 触发后训练数据重标注** — 50+ golden tasks 重写 + 30+ few-shot 重写 | 自动化转换脚本 (1 周); 双语法期间接受混用样本; 6 月后统一 |
| **D5 共存期 LLM Prompt 频繁更新** — 每月 V3.x 版本管理混乱 | Prompt 版本管理规范化 (ADR-0074 §决策 D3); changelog 记录每次更新; baseline 测量每次 prompt 变更后 24h 内 |

### 低风险

| 风险 | 缓解 |
|------|------|
| **D3 declarative style 用户偏好不明显** — 用户仍偏好 imperative | D3 触发条件之一是用户反馈; 不满足则不启用; 语法糖零成本 |
| **D6 `try/catch` 永不触发** — 子图表达力始终足够 | 良性, 表明 stdlib 设计良好; ADR-0072 状态保持 🟡 Partial (D1+D4 持续 N/A) |

---

## 替代方案

### 替代 1: 一次性实施所有 5 个扩展, 不分层 (拒绝)

**否决理由**: ADR-0071 §3.A/3.B/3.C 已分层, 违反优先级破坏 Wave 2 → Wave 3 推进节奏; Evidence Gate 无法测量 parse-valid 改善。

### 替代 2: D6 `try/catch` 直接启用, 不 gate (拒绝)

**否决理由**: ADR-0071 §3.C 明确 "默认不做"; 违反 3 层架构 (dsl.md §2.1); 子图表达力未经证明。

### 替代 3: D2 `$var` 直接启用, 不等 Evidence Gate (拒绝)

**否决理由**: ADR-0074 D4 Evidence Gate 测量 parse-valid 是 D2 触发条件; 提前启用成本高 (训练数据重标注); parse-valid ≥85% 表明 `{{ }}` 实际可行。

### 替代 4: 用新 DSL 文件格式替代现有 YAML (拒绝)

**否决理由**: 与 ADR-0071 §D3 "Wave 2 默认零 breaking change" 不兼容; 破坏现有 7 个 demo + 12 个 stdlib; LLM 训练数据全部失效。

### 替代 5: D1 `stream: true` 仅 LLM, 不扩展到 tool (拒绝)

**否决理由**: 与 ADR-0071 §3.A "stream: true (扩展到所有 tool) — shell/gRPC 也需流式" 不符; 长输出实时显示刚需。

### 替代 6: 自研新解析器替代 MarkdownParser (拒绝)

**否决理由**: 维护成本 × N; 破坏现有 7 个 demo 加载逻辑; MarkdownParser 已稳定 ship (115/115 ctest pass)。

---

## 影响范围

### 文档
- [`docs/specs/dsl.md`](../specs/dsl.md) — v3.10 → v3.11 (D1 强制 + D4 强制 + D2/D3/D6 conditional)
- `docs/specs/dsl-extensions-v3.11.md` (新增) — 5 个扩展详细规范 (触发条件 + 语法 + 实施)
- `docs/llm/syntax-migration-guide.md` (新增) — `{{ }}` → `$var` + imperative → declarative 迁移指南 (D5 共存期)

### 代码
- `include/agenticdsl/types/value_ref.h` (D2 触发后新增) — ValueRef AST 节点
- `src/modules/parser/value_ref_parser.cpp` (D2 触发后新增) — `$var` 语法解析
- `src/modules/parser/declarative_style_parser.cpp` (D3 触发后新增) — `exec:` 语法糖解析
- `src/modules/executor/value_ref_resolver.cpp` (D2 触发后新增) — 运行时 $var 解析
- `include/agenticdsl/types/tool_call.h` (D1 强制) — `stream` + `stream_chunk_size` 字段
  —— ⚠️ **该头文件不存在**；`stream` 实际落在 `Node::metadata["stream"]`（parser 透传）。
- `include/agenticdsl/contract/i_stream_handle.h` + `src/common/runtime/stream_handle.{h,cpp}`
  (D1 强制) — IStreamHandle 接口 + 2 个参考实现
  —— ⚠️ 原文写的 `src/common/llm/stream_handle.h/cpp` 路径不存在（实际在 contract 层 + runtime 层）。
- `src/modules/executor/node_executor.cpp` (D1 强制) — 3 处分流逻辑 (tool_call/shell.exec/dsl_call)
  —— ⚠️ 实际只有 **2 类**节点（`tool_call` / `dsl_call`）；`shell.exec` 不是 NodeType（`shell/exec` 是**工具**）。
- `src/modules/parser/markdown_parser.cpp` (D4 强制) — `backend:` 字段 + `env:` → `env_vars:` 别名 (衔接 ADR-0075 D4)
- `tools/dsl_lint.py` (D2/D3/D6 触发后新增) — 语法版本检查 + deprecated 警告

### 测试
- `tests/test_stream_tool_call.cpp` (D1 强制) — tool_call / shell.exec / dsl_call stream 路由
- `tests/test_stream_chunk_size.cpp` (D1 强制) — 流式 chunk size 控制 + 背压
- `tests/test_backend_field.cpp` (D4 强制) — `backend:` 解析 + `env:` 别名 (衔接 ADR-0075 测试)
- `tests/test_value_ref_parser.cpp` (D2 触发后新增) — `$var` 解析 + LayeredContext 路径
- `tests/test_declarative_style_parser.cpp` (D3 触发后新增) — `exec:` 语法糖 + imperative 等价
- `tests/test_dual_syntax_coexistence.cpp` (D5 触发后新增) — `{{ }}` + `$var` 共存 6 月
- `tests/test_try_catch_executor.cpp` (D6 触发后新增) — 错误传播 + catch 匹配 + finally

### 生态
- `examples/` 7 个 demo — D4 强制 (增加 `backend:` 示例); D1 强制 (部分 demo 启用 `stream: true`)
- `lib/` 12+ stdlib subgraphs — D4 强制 (重命名 `env:` → `env_vars:`); D1 强制 (部分 subgraphs 增加 stream)
- `data/training/*.jsonl` (ADR-0074 D6) — D2/D3 触发后重标注; D5 共存期间双版本

---

## 后续

### 短期 (Wave 2 Phase 2.4 Gating 检查)

1. 等待 ADR-0074 Evidence Gate D4 第一次测量结果 (parse-valid %)
2. 基于测量结果决定 D2 `$var` 是否触发
3. 收集 declarative style 用户反馈 (3 个月观察期)
4. 准备 D1 + D4 实施 (不依赖 gate)

### 中期 (Wave 2 Phase 2.4 实施, 估时 1-2 周)

5. **D1 强制实施**: `stream: true` 扩展到所有 tool_call / shell.exec / dsl_call
6. **D4 强制实施**: `backend:` 字段 (衔接 ADR-0075 D4)
7. DSL 规范 v3.10 → v3.11 升级
8. CI 测试覆盖: stream + backend + 强制字段

### D2 触发后 (条件性, 估时 2-3 周)

9. `$var` AST 节点 + 解析器
10. 双语法共存期启动 (6 月 countdown)
11. LLM Prompt V3.0 → V3.1 (标注 `$var` 优先)
12. 训练数据重标注 + V3.1 baseline 重测

### D3 触发后 (条件性, 估时 1 周)

13. `exec:` 语法糖解析器
14. LLM Prompt V3.5 (标注 declarative 优先)
15. 训练数据混用样本标注

### D6 触发后 (gated, 估时 3-4 周)

16. 子图表达力不足证明 (数据采集 + 分析)
17. `try/catch/finally` AST + executor + lint
18. 50+ error recovery examples 采集
19. 训练数据 V4.0 (error recovery 强化)

---

## 复审节点

- **2026-09-02 翻牌记录**: ADR-0072 状态从 🔍 Proposed → 🟡 Partial (D3 declarative style + D5 双语法共存期基础设施已 ship; D1+D4 待实施; D2 触发条件 Evidence Gate = Conditional 未达; D6 OFF; 治理异常"实施先于翻牌"已文档化)
- **D1 `stream:` 必补完成时**: ADR-0072 状态保持 🟡 Partial
- **D4 `backend:` 必补完成时**: ADR-0072 状态保持 🟡 Partial (D1+D4 全 ship 仅达到 §3.A 必补门槛)
- **D2 `$var` 触发时** (Evidence Gate 真实 3 模型重测 FAIL 即 parse-valid < 85%): 本 ADR 状态保持 🟡 Partial; 新增 §后续 Phase 2.5 (D2 实施 + D5 6 个月双语法共存期启动)
- **D1+D4+D2+D3+D5 全 ship + D6 维持 OFF** 时: ADR-0072 状态从 🟡 Partial → ✅ Approved
  → **2026-12-12 已达成并签批**：D1 ✅（裁决已出 + 实现已落，commit `41c13108`）/ D2 ⏸ N/A（触发条件未达 = 终态，非未决）/ D3 ✅ / D4 ✅ / D5 ✅ / D6 ⛔ OFF（终态）⇒ 翻为 `✅ Approved`，依据见 §2026-12-12 翻牌记录
- **DSL v3.11 ship 时**: spec 同步升级; Wave 3 Evidence Gate 复测

## 附录 A — D1 as-built 订正（2026-12-09 实测）

**本附录记录 §D1 决策「实施」清单（as-designed）与实际落地（as-built）的逐项差异。**
放在附录而非 §D1 正文，是按 `prompts/build.md` §architect 产出形态契约的
「Decision 章禁自长」（Decision 内推导子节 ≤ 40 行）+「正文三层分离」
（推导与证据外移，正文只留决策 + 指针）。逐项核对每行都有可复跑的命令证据：

| ADR D1 承诺 | as-built 实际 | 判定 |
|---|---|---|
| `ToolCall` 增加 `stream` + `stream_chunk_size`（default 1024） | `stream` 落在 `Node::metadata["stream"]`（parser 透传）。⚠️ ADR 引用的 `include/agenticdsl/types/tool_call.h` **文件根本不存在**；`ToolCallNode` 在 `src/core/types/node.h:149-161`，字段只有 `tool_name` / `arguments` / `output_keys`（**无** stream 相关字段）。**无** `stream_chunk_size`（`grep -rn stream_chunk_size src/ include/` = 0）；切片固定 `kStreamChunkSize = 64`（`node_executor.h:117`，非 1024） | ⚠️ 载体与取值均不同 |
| `src/common/llm/stream_handle.h/cpp` — IStreamHandle 接口 + ToolStreamHandle | 实际在 `include/agenticdsl/contract/i_stream_handle.h`（**contract 层**，5 虚函数）+ `src/common/runtime/stream_handle.{h,cpp}`（`BufferedStreamHandle` / `CallbackStreamHandle` 两个参考实现，**无** ToolStreamHandle，`grep -rn ToolStreamHandle` = 0） | ⚠️ 路径/命名不同 |
| `ToolResult.stream_handle`（调用方**拉**；handle 随结果返回） | **未实现**（`grep -rn stream_handle src/core/types/tool_result.h include/agenticdsl/contract/*.h` = 0）；实际是 `NodeExecutor::set_stream_sink()` **注入点**（生产者**推**），且是 **raw pointer 无所有权**（UAF 契约写在 `node_executor.h:83-90`）⇒ 不只是「推 vs 拉」，**生命周期方向也相反** | ❌ **方向相反** |
| 3 处分流逻辑（tool_call / shell.exec / dsl_call） | 只有 **2 类**（tool_call / dsl_call）；`shell.exec` **NodeType 不存在**（`node.h:22-34` 枚举无此项） | ⚠️ 少 1 类 |
| `tool.execution.stream.chunk` 事件（ADR-0068 衔接） | **未实现**（全仓 0 命中） | ❌ 未实现 —— ⚠️ 该事件名**已被取代**（从未实现；现为 `tool.execution.update`，见 §附录 B） |
| 背压：`IInteractionBus` event-driven（Phase 2 ADR-0030 V2 衔接） | `CallbackStreamHandle` **进程内**有界队列（capacity=32）+ CV 阻塞，**不经 bus**；且阻塞点是 `cv_full_`（`stream_handle.h:61`）⇒ **生产者在满队列上会阻塞**，与 ADR 的「event-driven 不阻塞」语义相反 | ⚠️ 机制不同 |
| ToolCoordinator execute 流支持 stream response（post-hook 收到 stream 事件） | **未实现**（`grep stream src/common/tools/tool_coordinator.*` 只命中 `ostringstream`） | ❌ 未实现 |
| 流式协议 #1「回调接口**复用 `ILLMProvider::generate_stream()` 模式**」 | **完全没复用**：`execute_dsl_node` 走 `tool_registry_.call_llm_tool`（`node_executor.cpp:145` / `:208`），`execute_tool_call` 走 `dispatch_to_tool`（`:277`），`generate_stream` **只出现在 `execute_yield`**（`:725`）⇒ **这一条才是「为什么不可能实时」的根因**（比「回放」二字更有解释力） | ❌ 未实现 |

**另有一条治理漂移**：D1 标 ✅（"阶段 A + 阶段 B ship"），但**生产侧从未接线** ——
`set_stream_sink` 在 `src/` `include/` `pdk/` `examples/` 里**零调用**（仅 `tests/` 调用），
`BufferedStreamHandle` / `CallbackStreamHandle` 在生产侧**零实例化**，
`src/core/engine.h` **零** stream 概念。
⇒ 真实运行里 DSL 写 `stream: true` 会命中 `node_executor.cpp:135` 的
`LOG_WARN("stream:true ignored: no sink registered for node: ...")`，然后**照常同步执行**。
⇒ 且**当前不存在任何合法公开路径注入 sink** —— `set_stream_sink` 只在 `src/` 内部头
（`src/modules/executor/node_executor.h:91`），`DSLEngine` **不暴露** `NodeExecutor`
⇒ 即便第三方插件想接线也接不上。

**⚠️ 勿与 YIELD 节点混淆（重要）**：本节所说的「未接线 / 非实时」**仅指 `stream: true` 这条路径**。
引擎的 **token 级流式是真实在产的** —— `YIELD` 节点（`YieldMode::NEXT` / `CONTINUE`）
在 `node_executor.cpp:715-750` 直接调 `llm_provider_->generate_stream(req, token)`
（用例见 `tests/test_dsl_semantics.cpp` 的 YIELD 场景）。
⇒ **YIELD 与 D1 的 `stream: true` 是两个不同原语**，D1 讲的是「**调用类节点**（tool_call / dsl_call）
的输出流式」，YIELD 讲的是「LLM 生成的 token 流」。
**D1 未落地 ≠ 引擎没有流式**（避免下一轮出现「ADR 说没流式，可 YIELD 明明有」的无谓回环）。

⇒ **D1 的实际状态 = 🟡 Partial**：contract 层 `IStreamHandle`（5 虚函数）+ 2 个参考实现
+ `set_stream_sink()` 注入点 + 2 类节点的 V1 切片回放
+ `tests/test_stream_runtime.cpp`（**实测 2026-12-09：19 cases / 75 assertions 全绿**；
原文档记的「15 PASS / 4 集成测试已知限制待 follow-up」为 2026-09-04 当时的快照，**已过时**）
+ `utf8_chunks` UTF-8 安全切片 **已 ship**（⚠️ 但它返回 `std::vector<std::string>`，**全量物化**
⇒ 回放前整份输出又被复制一遍，更硬地证明「非实时」）；
但**生产未接线** + **语义为回放非实时** + 上表 **4 项 ❌** 未实现。
⇒ **接线与「实时化」的后续工作已独立立项**：
`.rddf/improvements/tool-execution-update-streaming.md`（含 Pi #35 `tool.execution.update` 的生产者）。
⇒ **本 ADR 不改 D1 决策本身**（决策仍是「所有调用类节点支持流式输出」）。

**2026-12-09 补充（change `2026-12-09-tool-execution-update-streaming`）**：
上面第 4 段的「生产未接线」已**部分解除** —— `DSLEngine::set_stream_sink()` 成为公开注入路径
（默认 `nullptr` = 关闭），配置透传到 `NodeExecutor`；`stream: true` 的工具节点把**执行中的增量**
直接推给 sink（工具不产出增量时回退 V1 回放）。同时工具增量有了生产事件
`tool.execution.update`（ADR-0068 附录 A v2.2）。
⚠️ 本表**下列 4 项 ❌ 仍未实现**（**按名列出，不按序**；`ToolResult.stream_handle`〔**不采用**（从未实现）〕/
`tool.execution.stream.chunk`〔**已被取代**〕/ post-hook 收 stream〔**未决**（见 amendment D4 / D7）〕/
复用 `generate_stream`〔**解释偏差**〕）—— 本批实现的是**另一条**（推、context 传参）通道，
不是对那 4 项的替代声明；D1 因此仍为 🟡 Partial。
⚠️ **2026-12-09 scope 收敛**：其中 `ToolResult.stream_handle` **不采用**、
`tool.execution.stream.chunk` **已被取代**（现为 `tool.execution.update`）、
「复用 `generate_stream` 模式」记为**解释偏差**、post-hook 收 stream **未决**（见 amendment D4 / D7） ——
逐条见 [ADR-0072 v1.1 amendment — D1 scope 收敛](./adr-0072-amendment-d1-scope.md)。

> **⚠️ 2026-12-09 scope 收敛**：上表 4 项 ❌ **不再是待补 TODO** —— `stream_handle` **不采用**、
> `tool.execution.stream.chunk` **已被** `tool.execution.update` 取代、「复用 `generate_stream` 模式」
> 记为**解释偏差**、post-hook 收 stream **未决**（流式脱敏边界见 amendment D4；post-hook 收 stream 的契约与代码均留后，见 D7）。
> 逐条裁决与「未来若要结果携带流该走哪里」见
> [ADR-0072 v1.1 amendment — D1 scope 收敛](./adr-0072-amendment-d1-scope.md)。

**LLM 训练数据价值**:

- stream callback 触发 `tool.execution.update` 事件 (ADR-0068 附录 A v2.2 登记)
  —— ⚠️ 本段原文写的是 `tool.execution.stream.chunk`，该事件名**已被取代**（从未实现），
  逐条裁决见 [ADR-0072 v1.1 amendment — D1 scope 收敛](./adr-0072-amendment-d1-scope.md) D2/D3。
- 训练数据采集粒度提升: 一次性输出 → 流式 chunk 序列, 用于学习"何时停止"

---

*文档版本: v1.1*
*创建日期: 2026-08-03*
*作者: HydraForge 架构组*
*状态: 🟡 Partial (2026-09-02 翻牌 — D3+D5 已 ship per `from-roadmap-phase-6c-execution-dsl`, D1+D4 待实施, D2 因 Evidence Gate = Conditional 未触发维持 N/A, D6 per ADR-0071 §3.C 维持 OFF; 治理异常"实施先于翻牌"已文档化于头部状态行)*
> ⚠️ **2026-12-09 订正**：上面这行是 **2026-09-02 翻牌时点**的原始记录，**其中「D4 待实施」已过时**（D4 于 2026-09-03 ship，见 §状态 表的 D4 行）。
> **D1 与 D2/D6 的当前状态以 §状态 表为准**（D1 = 🟡 Partial「契约+实现 ship，生产未接线」，逐项见 §附录 A）。
> 整体 Status 仍为 `🟡 Partial`，翻牌依据不变。**§状态 表是状态的唯一真源，本节 footer 仅作历史留痕。**
> **⚠️ 2026-12-12 订正**：上面三行是 **2026-09-02 翻牌时点**的原始记录，**现已过时** —— 本 ADR 已于 2026-12-12
> 由作者签批翻为 `✅ Approved`（D1 = ✅ 已 ship，见 §状态 表 D1 行；依据见 §2026-12-12 翻牌记录）。本 footer 原文保留，仅作历史留痕。