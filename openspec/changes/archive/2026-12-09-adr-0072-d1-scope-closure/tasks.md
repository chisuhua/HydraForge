# Tasks — ADR-0072 §D1 未实现项收敛

> 门禁目录：`build-test`。
> **角色分段**：`architect` 段已完成文档层（1.1–1.5）；oracle 两轮 REJECT（4 + 5 个 BLOCKER）已闭合
> （见 `design.md` §D0 与 amendment 状态段）；**critic 两轮 REJECT（3 + 2 个 BLOCKER）已全部闭合**，
> 其中 B1/B2 的闭合已做成**可机判**（守卫判据 ⑩⑪ + 突变体 7/8）。已用满 §评审预算的 2 轮。
> `architect` **不能勾本文件**（`openspec/changes/**` 不在其写集）⇒ 勾选统一在 builder 段。

## 0. 证据固定（builder，已完成）

- [x] 0.1 建 change 工件（`.openspec.yaml` / proposal / design / tasks / specs）。
- [x] 0.2 `design.md` D0 固化 F1–F10 事实 + 复跑命令；D1–D6 取舍。
- [x] 0.3 裁决：作者 2026-12-09 同意 A′/B′/C′/D′；librarian + metis 复审；oracle 两轮 REJECT → 已按
      4 + 5 个 BLOCKER 逐条修订。

## 1. architect 段（文档层，已完成）

- [x] 1.1 新建 `docs/adr/adr-0072-amendment-d1-scope.md`（250 行，六段；含 Verification 组 A/B/C）。
- [x] 1.2 ADR-0072：§状态表 D1 行 + §D1 **只加 1 行指针** + 附录 A 末尾 + §影响范围旧路径订正。
- [x] 1.3 ADR-0060:276 祈使句改为「不得再加 `stream_handle` 一类字段」+ 终态信封理由 + 指路。
- [x] 1.4 ADR-0068 附录 A `tool.execution.update` 行：`session_id` **进 payload 栏** + 两位置与缺省差异 + 覆盖边界。
- [x] 1.5 `docs/specs/dsl.md` REQ-W4-001-B：覆盖矩阵（含必要条件）+「当前零 redaction」+ payload 差异。
- [x] 1.6 **critic**（`review_profile: arch`）—— 跑了 **2 轮**（预算已满）：第 1 轮 REJECT（3 BLOCKER +
      10 SHOULD_FIX + 6 NITS）→ 修 → 第 2 轮 REJECT（2 BLOCKER + 5 SHOULD_FIX + 3 NITS）→ 修（B1/B2 的闭合
      已做成可机判：判据 ⑩⑪ + 突变体 7/8）。**B3 由第 2 轮按代码核实闭合**。
- [x] 1.7 审稿报告落 `.rddf/reviews/adr-0072-d1-scope.md`（含两轮 critic 的逐条闭合 + 守卫实测数据）。
- [x] 1.8 Status 翻转 🔍 Proposed → ✅ Approved（2026-12-10 作者批准；前置已满足：AC-8 两个提案已进索引 +
      AC-7 守卫已实跑）。⚠️ 同批：作者裁定**选项 H 另立提案** ⇒ 新增
      `.rddf/improvements/adr-0072-d1-stream-sensitive-tool-optout.md`（H 的 owner 由此关闭「待定」）。

## 2. builder 段

- [x] 2.0 **同步 change 工件**（以 amendment 为准）：proposal AC-1..AC-9 重写（删「≈15 处」「单块尽力而为」
      「2 汇点」「字面量不存在」等旧口径）；`specs/adr-d1-scope/spec.md` 重写（废止「同段必须有不采用」）；
      `tasks.md` 本文件按新守卫规格重写；`.openspec.yaml` 记 oracle 两轮 verdict。
- [x] 2.1 **语义守卫（新增 C++ 测试）** `tests/test_tool_result_value_semantics.cpp`：
      - 编译期 `static_assert(std::is_copy_constructible_v<ToolResult> && std::is_copy_assignable_v<ToolResult>)`
      - 运行时「拷贝独立性」：拷贝 → 改副本 → 原不变
      - 运行时「JSON round-trip」：`to_json` → `from_json` → 关键字段等价
      - 词法辅助断言：`ToolResult` 无 `shared_ptr` / `unique_ptr` / `IStreamHandle` 成员
- [x] 2.2 **文本守卫** `scripts/check-adr0072-d1-scope.sh`（ctest `housekeeping_adr0072_d1_scope`）：
      ① `tool_result.h` 无指针式所有权成员 ② 全仓无 `ToolStreamHandle` ③ `itool_hook_registry.h` 的
      `apply_post_hooks` 签名逐字未变 ④ ADR-0072 §D1 含「不采用」且 amendment 指针存在
      ⑤ ADR-0060 每处 `stream_handle` 提及**带否定词** ⑥ 旧事件名每次出现**带取代标记**
      ⑦ §影响范围旧路径标注**带订正标记** ⑧ ADR-0068 payload 栏含 `session_id`
      ⑨ `dsl.md` 含「当前流式路径不执行任何 redaction」
- [x] 2.3 **≥4 种负向对照实测变红**（`--self-test`，逐条注入后必须非零退出并已还原）：
      ① 注入 `std::unique_ptr` 成员（**编译期** static_assert 失败）② 注入 `std::shared_ptr` 成员
      （**文本层判据 ① 命中**）③ 恢复 ADR-0060 肯定句 ④ 恢复 ADR-0072 旧事件名且去掉取代标记
      ⑤ 删除 amendment 指针 ⑥ ADR-0068 payload 栏**整段**删掉 `session_id` 说明（判据 ⑧）
      ⇒ 实测 **6/6 变红 + 空变异对照保持绿**。
      ⚠️ **本条原要求的 ② 已按实测修订（不得静默留尾巴）**：原文要求「注入 `std::shared_ptr` 成员 ⇒
      **拷贝独立性用例失败**」——**实测做不到**：`ToolResult` 今日无共享成员可触碰，且新增的
      `shared_ptr` 成员**不在**枚举式成员类型白名单里（C++ 无反射）⇒ 语义层 3 个用例**全部仍绿**。
      该格只能由**文本层判据 ①**（扫头文件全文）兜住 ⇒ 已把该边界写进 `scripts/check-adr0072-d1-scope.sh`
      头注释与 amendment **A2/A4**，两层互补、缺一不可。
      **编译级对照**（`--self-test-compile`）另行实测 **2/2 变红**：注入 `unique_ptr` ⇒ 构建失败且原因唯一是
      「拷贝构造被删除」；把**已枚举**成员 `metadata` 改成 `shared_ptr` ⇒ 直接 `g++ -fsyntax-only` 命中白名单
      `static_assert`（⚠️ 不能用 `cmake --build` 验：测试 TU 依赖被改坏的库 ⇒ 根本不编它 ⇒ 假阴性）。
- [x] 2.4 **两个后续提案落盘 + 进索引**（AC-8，**签批前置**）：
      `adr-0072-d1-stream-redaction`（④ 代码、4 外发面、当前零保证、可验收出口、risk owner）、
      `tool-execution-event-contract-unification`（**3 个独立工作项**：① payload 归一 ② DSL 补发射
      ③ `dsl_call` 实时化）。跑 `python3 tools/gen-improvement-index.py` + `check_rddf_status.py`。
- [x] 2.5 `docs/active-status.md`：ADR 计数按 `doc_metrics.py` 实测更新（本 change +1）；
      D1 scope 收敛注记（**Status 不变**）；同步「4 项仍未实现」的措辞（已收敛，不再是待补 TODO）。
- [x] 2.6 `tools/docs_drift_audit.py`：把 17 头发布面清单名（`PDK_CONTRACT_DEPS`，非类名）加进
      `NON_IMPLEMENTED_SYMBOLS` ⇒ Scenario 4「类提取」不再把它当成待实现的类。
- [x] 2.7 门禁：root `ctest -LE must_realllm`、examples 51/51、evolution `-LE must_realllm` 9/9、
      `adr_lint`、`docs_drift_audit` 0/0、`check_spec_baseline`、`rddf_status`、索引 `--check`、
      `openspec validate --strict`。
- [x] 2.8 归档（`openspec archive` + `git add -f` 单目录）+ 同 commit 更新提案 `## Status` 与索引；
      commit 带 `[Reverse Indicator]` 五字段。
