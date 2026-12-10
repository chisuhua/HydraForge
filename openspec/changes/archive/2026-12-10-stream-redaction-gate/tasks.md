# Tasks — 流式输出的脱敏闸口

> 门禁目录：`build-test`。TDD：先写守卫（红）→ 实现（绿）→ 突变体证明非空。
> ⚠️ 本 change 是**安全面**：任何「只堵一处」的实现都必须被判红（AC-1 的两个独立断言）。

## 0. 前置（✅）

- [x] 0.1 事实基线（design §D0：4 外发面与它们的可达路径；④′ 绕过 `stream_chunk`）。
- [x] 0.1b oracle 咨询（2026-12-10）⇒ 第一版两处硬错误已订正：①「2 个包裹点」漏了
      `NodeExecutor` **无 coordinator 的两处直接调用**（`:603`/`:623`）与 **`dsl_call` 回放**（`:170-176`）
      ②「不产增量」被 V1 回退反向击穿 ⇒ 改用 `offered/emitted/rejected/suppressed` 四计数。
- [x] 0.2 关键判断（修订后）：落点 = **1 个汇聚点**（`ToolRegistry::call_tool_with_context`）
      + **2 处回放**（`tool_call` 回退 / `dsl_call` 回放）。
- [x] 0.3 建 change 工件。

## 1. 接口（core 层，PDK 插件可读）

- [x] 1.1 `include/agenticdsl/contract/i_stream_redactor.h`：`IStreamRedactor`（`redact` + `on_stream_end`）
      + `RedactionContext`（tool_name / tool_sensitive / basis）。
- [x] 1.2 `make_minimal_credential_redactor()`（**不叫 default**；复用 `credential::scan` 的命中区间
      + Bearer 头值）；**就地遮蔽命中区间，不对整块返回 false**（D6 的 S6 修正）。
- [x] 1.2b `execution_policy.h` 只**前向声明** `class IStreamRedactor;`（不得 include 新 contract 头，
      否则 `tests/test_sync_pdk_contract.sh` 的「17 头」硬断言会红）。
- [x] 1.3 **不改** `ToolCallContext::stream_chunk` 签名（D2）。

## 2. 汇聚点：`ToolRegistry::call_tool_with_context`（覆盖全部增量路径）

- [x] 2.1 在 dispatch handler **之前**包裹非空 `ctx.stream_chunk`（**只包一次**，不得在调用方另包）。
- [x] 2.2 `ToolCallContext` 末尾追加 `IStreamRedactor* stream_redactor = nullptr`（非拥有，additive）。
- [x] 2.3 四计数（`offered` / `emitted` / `rejected` / `suppressed`）放**每次调用的副本**，
      不得放 registry / redactor 成员（并行会串）。
- [x] 2.4 **D4 fail-closed + 回退击穿防护**：敏感 + 无 redactor ⇒ `suppressed`，不产流**且禁止两类回放**；
      全部块被拒（`offered > 0 && emitted == 0`）⇒ **不得回放**。
- [x] 2.5 有 redactor ⇒ **所有工具**过基础扫描（不只敏感工具，D6）。

## 3. 两处回放（覆盖 ④′ / ④″）

- [x] 3.1 `tool_call` 回退（`streamed_chunks == 0`，`:293-301`）：逐块过闸。
- [x] 3.2 **`dsl_call` 回放**（`:170-176`）：逐块过闸（第一版漏掉这条）。
- [x] 3.3 两处回放**各自**受 `offered / suppressed` 门控（D4）。

## 4. 生命周期

- [x] 4.1 **三处**注入点都要补（缺任一处 = 那条路径恒「敏感 + 无 redactor」）：
      `DSLEngine`/`NodeExecutor`（DSL）、`BatchContext` + `AgentHarness → execute_tool_calls`（agent 回路）、
      **`CoordinatorBackend`（`:133` 自建 ctx，chat 生产主路径）**。
- [x] 4.2 redactor **可共享**但 `redact()` MUST NOT 持跨调用可变状态（carry/计数放 per-call）。
- [x] 4.3 不得让 redactor 的所有权跟着 sink 走（D5）。

## 5. 守卫（4 面 + 回退，两个独立断言）

- [x] 5.1 `tests/test_stream_redaction_gate.cpp`：
      - **AC-1a 增量路径**：注入 `LEAK-<uuid>` 标记串，经 redactor 改写 ⇒ bus payload 与 sink 都**无**该标记
      - **AC-1b 回放路径**：工具不产增量（回放）⇒ 同一标记串在 sink 中**无**出现
      - 两断言**各自独立**（判据：只堵落点 1 时 5.1b 必须红；只堵落点 2 时 5.1a 必须红）
- [x] 5.2 AC-2 拒绝语义：redactor 返回 false ⇒ bus / sink 都没有该 chunk（且不是空串）
- [x] 5.3 AC-3 fail-closed：敏感 + 无 redactor ⇒ 无增量；非敏感 + 无 redactor ⇒ 增量照旧
- [x] 5.4 AC-5 流终止：`tool.execution.end` 的**流状态摘要**（`stream{emitted,rejected,suppressed,ruleset}`，
      与 `ok`/`error_code` 分开；无闸口活动时**省略键** ⇒ 既有载荷不变）已实现并守卫。
      ⚠️ **诚实边界**：当前最小实现**无跨块 carry** ⇒ `on_stream_end` 的 tail 语义 **vacuous**
      （接口已预留，契约写明「没有 carry 的实现返回 false」）。若将来引入跨块 carry，
      须补「tail 过闸后发出 / 超时丢弃」的接线与用例。
- [x] 5.5 AC-6 性能：1k×64B 的过闸/不过闸耗时比 ≤ 1.5×（同一次运行内的比值）
- [x] 5.6 **突变体自检**（在 tasks 里记录实测）：① 去掉入口包裹 ⇒ 5.1a 红 ② 去掉回放过闸 ⇒ 5.1b 红
      ③ 把 redact 返回值忽略（拒绝变放行）⇒ 5.2 红

## 6. 文档与门禁

- [x] 6.1 `docs/specs/dsl.md`：闸口落点 + 「跨块不保证」「已流出不可撤回」+ D4 的行为变更（AC-7）。
- [x] 6.2 ADR-0068 附录 A：登记 `tool.execution.end` 新增的可选 `stream?` 字段（含 `truncated`）+
      说明 `update` 的 `seq` 因拒绝而不连续是预期；`update` 的 payload **不**加脱敏标记（避免改载荷）。
- [x] 6.2b **回填 ADR-0072 amendment §D4**：由「当前零保证」改为「有闸口 + best-effort（跨块不保证 /
      已流出不可撤回 / 不保证不外泄）」，并登记 fail-closed 降级已落地（D10）。
- [ ] 6.3 root `ctest -LE must_realllm` / examples / evolution 零回归；
      定向 `test_tool_stream_update` / `test_stream_runtime` / `test_tool_coordinator` / `test_coordinator_backend`
      零断言改动（AC-8）。
- [ ] 6.4 `adr_lint` / `docs_drift_audit` / `check_spec_baseline` / `rddf_status` / 索引 / `openspec validate --strict`。
- [ ] 6.5 归档 + 提案 `## Status`（`adr-0072-d1-stream-redaction` → SHIPPED）+ 索引同 commit。
