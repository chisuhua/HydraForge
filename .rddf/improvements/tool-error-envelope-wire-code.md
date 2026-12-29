# tool-error-envelope-wire-code

**优先级**: 🟠 P2
**阶段**: post-4 | **分类**: post-4 | **类型**: governance
**主题**: ADR-0023 v1.1 错误信封 lossless wire code 的 as-built 追溯记录（实现 commit 19313ef9；轻量路径，无 openspec change）
**Baseline items**: （无）
**架构依据**: [ADR-0023 v1.1 amendment](../../docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md)（✅ Approved 2026-12-21；V1–V5）、[ADR-0023](../../docs/adr/adr-0023-tool-result-standard.md)（主 ADR）；as-built 细节指针：[loop-cleanup-plan-2026-12.md](../../docs/architecture/loop-cleanup-plan-2026-12.md) L-C3 段（:154-188）与 [.rddf/reviews/loop-decision-package-2026-12-21.md](../../.rddf/reviews/loop-decision-package-2026-12-21.md)（签批链）

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-22：追溯记录落盘；实现 commit `19313ef957b87c2be97dee4dd5fe440616ae5a9d`；轻量路径，无 openspec change；残余 3 项（PDK 工具产出端切 canonical / 真 LLM E2E / 独立 `hydraforge-pdk` 构建验证）不属本提案，见 `loop-cleanup-plan-2026-12.md:186`）

## metis 结论（2026-12-22 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 要的不是「再写一份 md」，而是给 architect **可直接粘贴的 ADR 头两行文本**（`关联 change` / `AC 映射`）；每条论断都要能被 `git` 与 `ctest` 反驳 | 正文给出两段字面串 + 逐条「命令 → 期望输出」判据；AC 全部 commit 锚定 |
| 歧义（P0） | ① 「全链路」与实测证据层数不匹配（新测试只覆盖 envelope 层与 executor/coordinator 层，**不过子引擎/harness**）；② 混批 commit 的 C3 文件集归属写错（`test_agent_harness.cpp` 的 +82 实为 L-C9 与 ADR-0095 阶段 A，`grep -c error_code` = 0）；③ `Status` 词需先裁决（✅ 与 🟡 二选一） | ① V1 拆成 envelope / executor–coordinator / 子引擎桥接三层，各写「已证」与「**未覆盖的跳**」 ② C3 文件表按实测重列 + 切分判据 `grep -c error_code <file>`，明文不含 `test_agent_harness.cpp`；`tools/docs_drift_audit.py` 标注「跨切面」 ③ 裁决 `✅ SHIPPED`，同一行括号写明 3 项残余不属本提案（不用双词式） |
| 歧义（P1） | 追溯型 AC 的形态未定义（HEAD grep 会漂移 vs commit 锚定）；冲突/归一化字段形状未点名；新建入口只能建 OPEN（落盘需 4 步） | AC 统一「commit 锚定 + 现跑 ctest + 零代码改动包」三段式；点名 `meta.error_code_conflict`（4 键对象）/ `meta.error_code_normalized`（布尔）/ `ok=true` 清 3 键；What Changes 写死 4 步落盘序列 |
| 缺失 AC | 缺「提案落盘 + 守卫」「链接可解析」「commit 锚点」「符号锚点」「测试名锚点」「行为判据」「不新增枚举值」「边界切分」「残余不误并入」「给 architect 的字面文本」「零代码改动包」「覆盖矩阵空格」 | 全部补齐为 AC-1..AC-12，每条带期望数字（4 / 4 / 4 / 8 / 0 / ≥1） |
| AI slop 风险 | 「✅ 已实现、V1–V5 全通过」= 空话复述；照抄 ADR §Verification 造成第二份事实源；整段搬运 loop-cleanup-plan 造成第三份；把 `docs_drift_audit` 的白名单当功能 | 每行必带单条可反驳命令；不抄 ADR 正文（只引判据编号 + 指针）；loop-cleanup-plan 只引行号；白名单条目明确写为「测试口径豁免，不是产品能力」 |
| 边界情况 | 混批 commit 归属；ADR v1.1 与主 ADR 同号；ADR-TRACKING-01 将对 5 份 12-21 ADR 同时告警；「未新增枚举值」的证据陷阱（`string_to_error_code` 那行必然 `+ ErrorCode::Unknown`）；PDK 发布面只有 `src/core/types/tool_result.h` | 文件级切分判据入 AC-8；amendment 不计入 ADR 总数（`docs/active-status.md:5`）只登记不修；warning 上下文登记 + 处置归 architect；枚举判据改用 diff 负向对照（排除该行）+ as-of 声明；发布面边界写明，不声称 standalone 已验证 |
| 建议修改 | P0 4 条 / P1 6 条 / P2 5 条 | 全部处置：P0-1 文件集重列 / P0-2 V1 分层 / P0-3 Status 裁决 / P0-4 落盘 4 步 + P0-5 architect 字面文本与 warning 上下文；P1-6 commit 锚定 / P1-7 TEST_CASE 具名 / P1-8 字段形状 / P1-9 枚举负向对照 / P1-10 PDK 边界 / P1-11 零代码改动包 + 链接可解析；P2-12 明确不做清单 / P2-13 估时压到 ≤0.5 天 + 漂移风险以 commit 锚定缓解 / P2-14 表格 ≤5 行 + 细节走指针 / P2-15 metis 小节 / P2-16 `--kind governance` / `--phase post-4` / `--priority 🟠 P2` |

## Why

**现状事实（可复核，2026-12-22）**：

- **ADR 裁决与实现同批落地**：[ADR-0023 v1.1 amendment](../../docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md)（✅ Approved 2026-12-21）与 C3 实现在**同一 commit** `19313ef957b87c2be97dee4dd5fe440616ae5a9d`（2026-12-21）内 ⇒ 既不是「先签批后实施」，也不是「先实施后签批」。
- **仓库内无任何 change / improvement 记录**：ADR 的「**关联 change**」仍是 `backlog: tool-error-envelope-wire-code`（待 planner 立项）、「**AC 映射**」仍是「↔ 实施 change AC（立项后回填）」⇒ 审计链断：ADR 判据 ↔ 实现符号 ↔ 测试 ↔ commit 四者之间没有任何可复核的连接。
- **同批 commit 混了多个切片**：`19313ef9` 同时含 L-C7（解析层拒绝 fork 分支内 `generate_subgraph`）、L-C9（取消域链接）、L-C2a、ADR-0095 阶段 A 与 4 份 ADR 文档 ⇒ 「C3 落了什么」**不能靠 commit 边界判定**，须按文件级切分（切分判据见 AC-8）。
- **C3 的实际落点（实测）**：`src/core/types/tool_result.h`（字段优先级读取 + 冲突来源 + 信封归一化 + round-trip）、`include/agenticdsl/tools/tool_call_executor.h`（raw JSON 不再把结构化码覆盖成 `Unknown`；`make_tool_message` 投影 canonical wire code；`tool.execution.end` 携带具体 code）、`src/common/tools/tool_coordinator.cpp`（同一优先级归一；`tool.audit.completed` 不再固定 `tool.error`）、测试 `tests/test_tool_result.cpp` + `tests/test_tool_event_payload_shape.cpp`（tag `[error_envelope]`，共 8 个新 TEST_CASE）；`tools/docs_drift_audit.py` 的 +10 行是**跨切面**豁免（同时服务 ADR-0094/0095/0096 的字符串码），不是 C3 功能。
- **残余 3 项不属本提案**：工具产出端（各 PDK 工具）逐个切换到 canonical 字段的审计、真实 LLM E2E 覆盖、独立 `hydraforge-pdk` 构建验证（`docs/architecture/loop-cleanup-plan-2026-12.md:186`）。

**为什么现在做**：ADR-0023 v1.1 的实现已 ship，但任何按 V1–V5 做验收的 auditor 都无法从仓库内复核「哪条判据由哪个符号与哪个 TEST_CASE 兑现」；本提案只补这条连接，**不重开实现**。

## What Changes

### In Scope（本提案交付物 = 记录本身；零代码改动）

- **落盘一份 as-built 追溯记录**：给出「ADR 判据（V1–V5）↔ 实现符号（commit 锚定）↔ 测试文件:TEST_CASE ↔ commit 全长 hash ↔ 判定命令」对照表 + 逐层覆盖矩阵（含**未覆盖的跳**）。
- **给 architect 两段可直接粘贴的字面文本**：ADR 头的 `**关联 change**:` 与 `**AC 映射**:` 替换行（含 commit 全长 hash 与「轻量路径，无 openspec change」）⇒ architect 回填时无需重做调研。
- **登记 ADR-TRACKING-01 的上下文**：0023 v1.1 / 0094 / 0095 / 0096 / 0097 五份 2026-12-21 批准的 ADR 共享同一 warning 面（`tools/adr_lint.py` 的 ADR-TRACKING-01）⇒ 处置归 architect 统一裁决，本提案只登记上下文与复核命令。

### Out of Scope（明确不做）

- **零代码改动**：不改 `src/**`、`include/**`、`tests/**`、`docs/**`（含 ADR 头与 `docs/adr-management/relationships.md`）；不新增守卫脚本或 ctest；不建 openspec change；不补测试；不动 `docs/architecture/loop-cleanup-plan-2026-12.md` 与 `.rddf/reviews/**`。
- 不重新打开 C3 实现：不顺手补 PDK 工具产出端切 canonical、不补真 LLM E2E、不补独立仓构建验证（3 项残余见上）。
- 不改 `ErrorCode` 枚举面（ADR D1 允许未来另行裁决提升扩展码；本记录只登记 as-of `19313ef9` 的快照）。
- 不动 `docs/active-status.md` 的 ADR 总数口径（amendment 不计入 ADR 总数，见 `docs/active-status.md:5`）。
- 不顺手修 `docs/adr-management/relationships.md` 的日期列（自动生成文件，手工改会引新漂移）。

## Acceptance Criteria

（追溯型 AC 统一三段式：**commit 锚定的证据存在** + **现跑的行为判据** + **零代码改动包**；每条给出「命令 → 期望输出」。）

- [x] **AC-1 提案落盘与守卫**：`python3 tools/gen-improvement-index.py --check` exit 0；`python3 tools/check_improvement_ledger.py` exit 0；`ctest --test-dir build-test -R "housekeeping_improvement_index|housekeeping_improvement_ledger|housekeeping_rddf_status" --output-on-failure` 全 pass；提案内 `## Status:` 恰 1 行且词与 emoji 合词表（`✅ SHIPPED`），手写表该行 Status 单元同词。
- [x] **AC-2 正文链接可解析**：提案内所有相对 `.rddf/improvements/` 的 md 链接目标存在（至少覆盖 `../../docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md`、`../../docs/architecture/loop-cleanup-plan-2026-12.md`、`../../.rddf/reviews/loop-decision-package-2026-12-21.md`、`../../src/core/types/tool_result.h`、`../../include/agenticdsl/tools/tool_call_executor.h`、`../../src/common/tools/tool_coordinator.cpp`、`../../tests/test_tool_result.cpp`、`../../tests/test_tool_event_payload_shape.cpp`）；判据 = 提取链接后逐个 `test -f`（⚠ 提案正文断链目前**无守卫**，靠人工或一行 `grep` 复核）。
- [x] **AC-3 commit 锚点**：提案至少一处写全长 hash `19313ef957b87c2be97dee4dd5fe440616ae5a9d`；`git cat-file -e 19313ef957b87c2be97dee4dd5fe440616ae5a9d^{commit}` exit 0；C3 文件集每个文件在 `git show --stat 19313ef9 -- <file>` 中有非零 diff。
- [x] **AC-4 符号锚点（commit 内存在，非 HEAD）**：`git show 19313ef9:src/core/types/tool_result.h` 中 `ExtractedErrorFields` ≥5、`extract_error_fields` ≥3、`raw_json_is_failure` ≥1、`ensure_error_envelope` ≥4、`apply_extracted_error` ≥2；`git show 19313ef9:include/agenticdsl/tools/tool_call_executor.h` 中 `error_code_conflict` ≥1；`git show 19313ef9 -- src/common/tools/tool_coordinator.cpp | grep -c '^+.*error_code'` ≥1。
- [x] **AC-5 测试名锚点**：`grep -c 'TEST_CASE("ADR-0023 v1.1:' tests/test_tool_result.cpp` = 4；`grep -c '\[error_envelope\]' tests/test_tool_result.cpp` = 4；`grep -c '\[error_envelope\]' tests/test_tool_event_payload_shape.cpp` = 4；`git diff 19313ef9~1 19313ef9 -- tests/test_tool_result.cpp tests/test_tool_event_payload_shape.cpp | grep -c '^+TEST_CASE'` = 8。每条 V 行点名具体 TEST_CASE 字符串（如 V2 ↔ `ADR-0023 v1.1: extension wire code round-trips without enum inflation`；V3 ↔ `ADR-0023 v1.1: error field priority and conflict are deterministic`；V5 ↔ `ADR-0023 v1.1: envelope invariants are table-driven`）。
- [x] **AC-6 行为判据（现跑）**：`ctest --test-dir build-test -R '^(test_tool_result|test_tool_event_payload_shape)$' --output-on-failure` exit 0（ctest 名 = binary 名，`tests/CMakeLists.txt` 用 `file(GLOB "test_*.cpp")`，本提案不新增测试文件 ⇒ 无需改 CMake）。
- [x] **AC-7 「未新增 `ErrorCode` 枚举值」的证明**：① `git diff 19313ef9~1 19313ef9 -- src/core/types/tool_result.h | grep -E '^[+-].*enum class ErrorCode|^[+-]\s+[A-Za-z]+,'` 输出为空（⚠ 不要用 `grep -c ErrorCode`：同 commit 的 `string_to_error_code` 有一行必然的 `+ ErrorCode::Unknown`，会假判）；② `grep -c 'ErrorCode::Unknown' tests/test_tool_event_payload_shape.cpp` ≥2；③ 明示这是 **as-of `19313ef9`** 的快照（未来按 ADR 流程另行裁决时可变更）。
- [x] **AC-8 C3 边界切分可复核**：提案的 C3 文件表 == 按切分判据（`grep -c error_code <file>` > 0，测试文件按 `[error_envelope]`/TEST_CASE 名）筛出的文件集（显式列例外并各给理由）；并明文**不含** `examples/pdk_chat_demo/tests/test_agent_harness.cpp`（`grep -c error_code` = 0 ⇒ 属 L-C9 与 ADR-0095 阶段 A）。
- [x] **AC-9 残余不误并入**：提案写明 3 项残余并给 `docs/architecture/loop-cleanup-plan-2026-12.md:186` 行号；并写明 PDK 发布面**只有** `src/core/types/tool_result.h`（`scripts/sync-pdk.sh` 的 `PDK_HEADER_DEPS`），`tool_call_executor.h` / `tool_coordinator.cpp` 不在发布面 ⇒ 不得声称「已覆盖 standalone」，也不得声称「完全不影响 standalone」。
- [x] **AC-10 给 architect 的可复制文本**（**2026-12-29 注**：③ 的处置结果见 `9858f8ea`（2026-12-26）已消除 ADR-TRACKING-01 warning —— 实际处置为**保留 `:5` 的 `⏳ tracking: pending` 不动**（既非『接受 warning』也非加 `shipped`））：提案给出两段 `grep -F` 可查的字面串 —— ① `**关联 change**:` 替换行：`` `.rddf/improvements/tool-error-envelope-wire-code.md`（✅ SHIPPED，2026-12-22 追溯记录；实现 commit `19313ef9`；轻量路径，无 openspec change） ``（照 `adr-0094:7` 先例）；② `**AC 映射**:` 替换行：V1–V5 ↔ 本文 AC 编号；③ ADR-TRACKING-01 处置建议（接受 warning，或由 architect 加 `⏳ tracking: shipped`）+ 复核命令 `python3 tools/adr_lint.py`。
- [x] **AC-11 改动面包与零代码**：本次改动路径集 ⊂ {`.rddf/improvements/tool-error-envelope-wire-code.md`, `.rddf/improvement-suggestions.md`, `.rddf/state/.planner-handoff.json`}；`src/**`、`include/**`、`tests/**`、`docs/**` 零改动；判据 = 提交后 `git show --stat <commit> | grep -E '^\s+(src|include|tests|docs)/'` 为空。（**2026-12-29 核验**：承接提交 `22b5b080` 为 planner 批（同批另含 objective 与 `loop-runtime-execution-scope`），`src/include/tests/docs` 零改动；本记录自身改动 ⊂ 该集合）
- [x] **AC-12 覆盖矩阵的空格如实标注**：V1 按三层分列并各写「已证 / **未覆盖的跳**」—— ① envelope 层（`tests/test_tool_result.cpp`，含 `PermissionDenied`/`ToolNotRegistered`/`Cancelled`/`BudgetExhausted`/`ProviderNotConfigured` 表驱动行）已证；② executor/coordinator 层（`tests/test_tool_event_payload_shape.cpp`，no-backend/backend 回路、tool message、`tool.execution.end`、`tool.audit.completed`、校验拒绝 `InvalidParams`）已证；③ 子引擎桥接层只断 JSON 键（`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`），**无 C3 专用 wire code 断言** ⇒ 不得写「6 码全链路逐层实证」。（**2026-12-29 注**：上项为 **as-of `19313ef9` 快照** —— 后续 examples 树已新增窄路径跨层断言（`test_meta_loop_bridge.cpp:1132-1202`、`test_subengine_error_code_e2e.cpp:255,264`），但**工具信封全链仍受 V1 实现缺口阻塞** ⇒ 本条「只断 JSON 键」作为全仓现状描述已过时、作为 as-of 快照仍成立、「不得写 6 码全链路逐层实证」结论仍成立）

## Capabilities

- **不新增运行时能力**；把「已实现但不可追溯」变成「可追溯」：ADR V1–V5 ↔ 实现符号 ↔ TEST_CASE ↔ commit 四者可逐条复核（审计链闭合）。
- 为 architect 提供 ADR 头两行的**可直接粘贴**文本 + ADR-TRACKING-01 处置上下文 ⇒ ADR 指针回填不再需要重做调研。
- 明确记录「全链路」三层各自的覆盖与**未覆盖的跳** ⇒ 后续验收不会把「envelope 层已证」误读成「端到端已证」。

## Impact

- **改动面**：新增 `.rddf/improvements/tool-error-envelope-wire-code.md`；修改 `.rddf/improvement-suggestions.md`（手写表行 + 生成段，生成段由 `tools/gen-improvement-index.py` 写）；`.rddf/state/.planner-handoff.json`（登记）。**零** `src/`/`include/`/`tests/`/`docs/` 改动。
- **风险**：记录自身会漂移（符号名与行号随重构失效）⇒ 缓解 = **commit 锚定**（`git show 19313ef9:<path>`）+ 全文标注 as-of `19313ef9`，不写「当前 HEAD 如此」；ADR-TRACKING-01 warning 会自 2026-12-22 起对 5 份 12-21 批准的 ADR 同时出现（warning 级非阻断），处置归 architect 统一裁决。
- **估时**：≤0.5 天（记录落盘 + 守卫 + 3 个 housekeeping ctest 复核）。
- **依赖**：ADR-0023 v1.1（✅ Approved 2026-12-21）；实现 commit `19313ef957b87c2be97dee4dd5fe440616ae5a9d`；签批链 `.rddf/reviews/loop-decision-package-2026-12-21.md`；无前置 OpenSpec change；**后续动作**：ADR 的「关联 change」+「AC 映射」回填属 **architect** 侧（本提案只给字面文本，不改 ADR）。
