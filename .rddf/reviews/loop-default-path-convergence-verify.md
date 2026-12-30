# loop-default-path-convergence 验收报告

**日期**: 2026-12-31（实测；内容全部来自命令输出，未手抄）
**change**: `loop-default-path-convergence`（ADR-0095 v1.1 amendment **T1 切片**：126 格路由矩阵 + DefaultContract + V3 弃用信号 + V6 T1 前置迁移项 + EXP-1..4b）
**实现基线**: `9eba4b40`（worktree 建树点 = 本次实现提交之前的 main `HEAD`）
**执行位置**: worktree `/workspace/main/HydraForge/.rddf/wt/loop-default-path-convergence`（分支 `openspec/loop-default-path-convergence`）
**构建预算**: `build-budget.sh` = 2（并发受容器预算约束）
**范围**: T1（**零生产默认值翻转**）——不碰 `include/agenticdsl/pdk/chat_session.h` 的 `enable_turn_loop` 默认值、不碰 `pdk/chat_session/src/chat_session.cpp` 的 `from_json` 默认值、不碰 ADR-0095 D1–D5 正文；**T2 不在本次实施**。

---

## 一、判据映射（ADR-0095 v1.1 amendment → 本切片实现）

| amendment 落点 | 判据 | 本切片实现 / 证据 |
|---|---|---|
| D-A2（V1 四态真值表 126 格） | 7 开关形态 S1–S7 × 3 provider × 3 能力位 × 2 mock | `tests/test_pdk_chat_session_route_matrix.cpp` 的 `kCells[126]` 静态表 + `classify_cell()` 四态分类 |
| D-A2（`kExpectedDefaultTurnLoop` 字面量） | 缺省格期望由字面量常量驱动（严禁由 `AgentConfig{}`/`from_json` 初始化） | `:39` `constexpr bool kExpectedDefaultTurnLoop = false;`；独立 `TEST_CASE`「V1 DefaultContract …」四处对拍 |
| D-A2（fail-fast 错误码读总线） | 禁读 `ChatResult.error_code`；`harness.run.error.payload.data["error_code"]` | `run_one_cell()` 订阅 `harness.run.error` 读 `error_code`；`classify_cell()` 用 `harness_run_error_code` |
| D-A3（V3 `false` 分支弃用信号） | 有效值 false ⇒ 总线信号；不改 `success`/`error_code`/路由；不复活 `loop.*` | `pdk/chat_session/src/chat_session.cpp:892-901` `emit_topic("chat.turn_loop.deprecated", …)`；`docs/adr/adr-0068` Appendix A 登记行；测试 `[v3]` 用例 |
| D-A4（T1 / T2 切片） | T1 = 矩阵 + V3 信号 + V6 前置；T2 = 三处常量翻转 + 文档收尾（**不实施**） | 三处常量仍 `false`（见 AC-9）；V6 前置见 AC-7 |
| D-A7(b)（V6 时点拆分） | T1 只允许「显式 pin 当前有效值 `false`」；依赖新默认值的收尾标 T2 | `docs/architecture/loop-default-path-v6-migration-list.md`（A/B/C 分类 + 阶段列 + 机判方式） |

---

## 二、AC 逐条实测（命令原文 + 输出摘要）

**改动面**（`git diff --name-only` + `git ls-files --others --exclude-standard`）：

```
 M .rddf/improvements/loop-default-path-convergence.md          （P0：补 ## 关键场景 段 + 语义要求 5 段化）
 M .rddf/roadmap/objectives/objective-loop-runtime-hardening.md （§11 台账 +1 行 append-only）
 M docs/active-status.md                                       （ctest 计数 416/402 → 417/403 + 新 target 说明）
 M docs/adr/adr-0068-event-emission-contract.md                （Appendix A 登记 chat.turn_loop.deprecated 一行）
 M examples/pdk_chat_demo/config.json                          （V6 T1：显式 pin enable_turn_loop=false）
 M examples/pdk_chat_demo/tests/{test_budget_alert,test_chat_session_events,test_chat_session_loop_result_ok,test_command_compact,test_e2e_mock,test_e2e_real_llm,test_session_persistence}.cpp  （V6 T1：显式 pin false）
 M pdk/chat_session/src/chat_session.cpp                       （V3 弃用信号，+12 行局部）
 M tests/test_pdk_chat_session{.cpp,_dtor.cpp,_recovery.cpp,_request_assembly.cpp,_transcript.cpp}  （V6 T1：显式 pin false / legacy_agent()）
?? .rddf/plans/loop-default-path-convergence.md                （P1 计划）
?? .rddf/reviews/loop-default-path-convergence-experiments.md  （AC-5 实验记录）
?? .rddf/reviews/loop-default-path-convergence-verify.md       （本验收报告）
?? docs/architecture/loop-default-path-v6-migration-list.md    （AC-7 机读迁移清单）
?? openspec/changes/loop-default-path-convergence/             （proposal / specs / tasks / .openspec.yaml）
?? tests/test_pdk_chat_session_route_matrix.cpp                （AC-1/2/3/4 矩阵 + DefaultContract + V3 用例）
```

| AC | 命令 | 期望 | 实测 | 输出摘要 |
|---|---|---|---|---|
| AC-1 | `ctest --test-dir build-test -N \| grep -c test_pdk_chat_session_route_matrix` | == 1 | rc=0 | `1` |
| AC-1 | `grep -n 'TEST_NAME MATCHES "\^test_pdk_chat_session"' tests/CMakeLists.txt` / `file(GLOB SINGLE_TEST_SOURCES` | 规则命中 | rc=0 | `267` / `305` |
| AC-1 | `cmake -S . -B build-test`（新增 `.cpp` 后重跑顶层 configure） | 重生成 | rc=0 | `-- Build files have been written to: …/build-test` |
| AC-1 | `cmake -S . -B /tmp/opencode/wt-noexamples-build -DCMAKE_BUILD_TYPE=Release -DAGENTICDSL_BUILD_TESTS=ON -DAGENTICDSL_BUILD_EXAMPLES=OFF` + `cmake --build … --target test_pdk_chat_session_route_matrix` + 运行 | target 存在且通过 | rc=0 | `All tests passed (509 assertions in 3 test cases)`；`ctest -R test_pdk_chat_session_route_matrix` ⇒ `1/1 Passed` |
| AC-2 | `grep -c '^    {"S' tests/test_pdk_chat_session_route_matrix.cpp` | == 126 | rc=0 | `126` |
| AC-2 | `./build-test/tests/test_pdk_chat_session_route_matrix` | 全绿 | rc=0 | `All tests passed (509 assertions in 3 test cases)` |
| AC-2 | 表内断言：`executed == 126`、`ids.size() == 126`、每组（S1..S7）各 18（组边界 + 末尾）、分维计数 | 全过 | 见上 | 断言由用例内部 `CHECK` 保证（失败则 rc != 0） |
| AC-3 | `grep -n "classify_cell\|kUnclassified" tests/test_pdk_chat_session_route_matrix.cpp` | 四态 + 未归类 | rc=0 | `:322` `classify_cell`；`:463` `CHECK(got != RouteClass::kUnclassified)`；`:491` `CHECK(unclassified == 0)` |
| AC-3 | 三元组分类实现（循环 1 次 + `mock_fallback` 真值表 + `run.done==0`；FNP 含 `error_message` 含 `enable_turn_loop`；FCU `gen==0`；HR `gen>=1 && done>=1 && success`） | 逐格匹配 | 见上 | 126 格全过（`CHECK(got == expected_route(cell))`） |
| AC-3 | `grep -n "ChatResult.error_code\|res.error_code" tests/test_pdk_chat_session_route_matrix.cpp` | 不读 `result.error_code` 判 fail-fast | rc=0 | 无命中断言（仅 `struct SignalOut` 的 `error_code` 字段供 AC-6 断言 `success`/`error_code` 未被信号改动） |
| AC-4 | `grep -n "kExpectedDefaultTurnLoop = " tests/test_pdk_chat_session_route_matrix.cpp` | 字面量 `false` | rc=0 | `:39` `constexpr bool kExpectedDefaultTurnLoop = false;` |
| AC-4 | DefaultContract 用例：`CHECK(kExpectedDefaultTurnLoop == AgentConfig{}.enable_turn_loop)` / `s2` / `s3` | 3 条全执行且过 | rc=0 | 3 cases 全绿（`--list-tests` 见下） |
| AC-5 | 见 §三 与 `.rddf/reviews/loop-default-path-convergence-experiments.md` | 54/36/18/90/45 | 相符 | EXP-1=54（S1/S2/S3）、EXP-2=36（S1/S2）、EXP-3=18（S3）、EXP-4a=90（S1/S2/S3/S6/S7）、EXP-4b=45 |
| AC-6 | `./build-test/tests/test_pdk_chat_session_route_matrix "[v3]"` | false 发 1 次 / true 0 次 | rc=0 | `[v3]` 用例：signals==1（false）/ 0（true）；`payload_flag==false`；`loop_prefix_events==0`；`success==true` 且 `error_code` 为空（两分支） |
| AC-7 | `python3 -c "import json;d=json.load(open('examples/pdk_chat_demo/config.json'));assert d['agent']['enable_turn_loop'] is False"` | 键存在且 false | rc=0 | 输出 `True False`（`'enable_turn_loop' in agent` / value） |
| AC-7 | 机扫 C 类（见 migration-list §分类口径） | C == 0 | rc=0 | `C count = 0`（处置前 42 处） |
| AC-7 | `grep -n "V6 T1 pin" <42 个文件>` / 清单 §C 明细 42 行（29 命名变量 + 13 `legacy_agent()`） | 逐行命中 | rc=0 | 清单 §C 42 行；`pins 29 + inline 13` |
| AC-7 | `docs/architecture/loop-default-path-v6-migration-list.md`（表列：路径/当前来源/处置/阶段/机判方式） | 覆盖 D4 五类 + `chat_session.h:172` 注释 T2 + README/架构文档 T2 + compaction/transcript 登记 | rc=0 | 126 行，含 §D4 类别覆盖映射 |
| AC-8 | `ctest --test-dir build-test -LE must_realllm --output-on-failure` | exit 0 | rc=0 | `100% tests passed, 0 tests failed out of 403`（1 skipped: `housekeeping_pdk_closure`） |
| AC-8 | `grep -nE '\[\.\]\|\[!shouldfail\]\|\[!mayfail\]\|must_realllm\|\[realllm\]\|\bSKIP\(' tests/test_pdk_chat_session_route_matrix.cpp \| wc -l` | == 0 | rc=0 | `0` |
| AC-9 | `grep -n "enable_turn_loop = false" include/agenticdsl/pdk/chat_session.h` | 未改 | rc=0 | `174:    bool enable_turn_loop = false;` |
| AC-9 | `grep -n 'a.value("enable_turn_loop", false)' pdk/chat_session/src/chat_session.cpp` | 未改 | rc=0 | `167:        cfg.agent.enable_turn_loop = a.value("enable_turn_loop", false);` |
| AC-9 | `git diff --name-only -- docs/adr/adr-0095-default-loop-path-convergence.md docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md \| wc -l` | == 0 | rc=0 | `0` |
| AC-10 | `proposal.md` 顶部「依赖声明（AC-10）」块（amendment 生效前置 + T2 不在本次实施） | 在场 | rc=0 | 见 `openspec/changes/loop-default-path-convergence/proposal.md` 头部 |
| AC-11 | 单 commit revert ⇒ 回到基线 `9eba4b40`（其 commit-gate 实测全绿）；T1 为纯增量（新增测试/信号/清单） | 可回滚 | 见 §四 | 见 §四「回滚」条 |
| AC-12 | `git diff -U0 \| grep -nE '^\+.*默认.*true'` | 空 | rc=0 | 无输出；`chat_session.h:172` 注释未改（T2） |
| AC-13 | `grep -n '状态' docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md`（首行） | ✅ Approved | rc=0 | `✅ Approved`（2026-12-28 生效原子动作，commit `7ff31330`） |
| AC-13 | `python3 tools/adr_lint.py` / `check_adr_status_parity.py` / `docs_drift_audit.py` / `gen-improvement-index.py --check` / `check_rddf_status.py` / `check_agents_md_shape.py` / `verify_agents_migration.py` / `check_improvement_ledger.py` / `openspec validate --specs` | 全绿 | rc=0 | 见下方「文档守卫全量」 |
| AC-14 | `.rddf/reviews/loop-default-path-convergence-experiments.md`（命令/期望/实测/恢复后 git diff 空） | 在场 | rc=0 | 391 行，EXP-1..4b 全部 + cell_id 列表 + 恢复核对 |
| AC-14 | 126 行表随测试源码入库（表驱动静态数组） | 在场 | rc=0 | `kCells[126]` |
| AC-15 | migration-list / 报告使用 `file :: symbol` 锚点，行号仅括注快照 | 满足 | rc=0 | 表「路径」列用 `file :: symbol` 形式 |

### 断言数 / 用例清单

```
$ ./build-test/tests/test_pdk_chat_session_route_matrix --list-tests
```

- `V1 route matrix: 126 cells (7 switch forms x 3 providers x 3 capability x 2 mock)` `[pdk][chat_session][route-matrix]`
- `V1 DefaultContract: literal constant vs three production default sources` `[pdk][chat_session][route-matrix][default-contract]`
- `V3: enable_turn_loop=false emits a deprecation signal; true does not` `[pdk][chat_session][route-matrix][v3]`

### 文档守卫全量（AC-13 实测）

```
$ python3 tools/adr_lint.py
✓ 所有 ADR 通过 lint 检查
$ python3 tools/docs_drift_audit.py
SUMMARY: 0 DRIFT items, 0 WARNING items detected
$ python3 tools/check_adr_status_parity.py
✓ 7 标签白名单 · 逐文件状态对拍无分歧（对拍 86 份 / 不一致 0 项）
$ python3 tools/gen-improvement-index.py --check
OK: 索引与 134 份提案一致
$ python3 tools/check_rddf_status.py
134 份 / 违规 0 项 — SHIPPED 99 · PARTIAL 6 · OPEN 2 · GATED 5 · SUPERSEDED 13 · CANCELLED 8 · FUTURE-TRACKER 1
$ python3 tools/check_agents_md_shape.py
OK: 形态合规
$ python3 tools/verify_agents_migration.py
OK: 2 个迁移的迁入段与历史原文 **list 完全相等**
$ python3 tools/check_improvement_ledger.py
手写表 38 行 / 提案 134 份 / 带标记 23 份 · 违规 0 项
$ openspec validate --specs
Totals: 141 passed, 0 failed (141 items)
```

---

## 三、判别力实验（AC-5）

完整命令、输出摘要与 `cell_id` 列表见 **`.rddf/reviews/loop-default-path-convergence-experiments.md`**。汇总：

| 实验 | 临时改动（仅此一处） | 失败格数 | 期望 | 相符 |
|---|---|---|---|---|
| EXP-1 | `kExpectedDefaultTurnLoop` `false`→`true` | **54**（S1/S2/S3 各 18） | 54 | ✅ |
| EXP-2 | `chat_session.h:174` 默认值 `false`→`true` | **36**（S1+S2） | 36 | ✅ |
| EXP-3 | `chat_session.cpp:167` `a.value("enable_turn_loop", false)`→`true` | **18**（仅 S3） | 18 | ✅ |
| EXP-4a | `chat_session.cpp:886` `harness_requested` 恒 `true` | **90**（S1/S2/S3/S6/S7） | 90 | ✅ |
| EXP-4b | `chat_session.cpp:1043` `mock_fallback` 恒 `"true"` | **45**（5 形态 × 3 provider × 3 能力位 × 非 mock） | 45 | ✅ |

恢复后：`grep -c "EXP-"` 三文件均 0；基线复跑 `All tests passed (509 assertions in 3 test cases)`。
> 本表为**最终测试版本**上的复跑记录（含加固断言后）；断言总数：EXP-1 54 failed（496 total：route-matrix only）、
> EXP-2 38 failed（36 格 + 2 DefaultContract）、EXP-3 19 failed（18 格 + 1 DefaultContract）、
> EXP-4a 90 failed、EXP-4b 91 failed（45 格 × 2 + `unclassified == 0` 计数断言 1）。cell 分布与期望逐一相符。

---

## 四、边界声明

- **零生产默认值翻转**：`chat_session.h:174` 与 `chat_session.cpp:167` 仍为 `false`（AC-9 实测）；ADR-0095 / amendment 零 diff。
- **T2 未实施**：三处常量（`chat_session.h:174` / `chat_session.cpp:167` / 测试常量）翻转、V6 文档/注释收尾、ADR-0095 V1 `[x]` 回填均为 T2（Gate 3 放行后）——本次不做。
- **V3 信号形态**：总线事件 `chat.turn_loop.deprecated`（payload `enable_turn_loop=false`、`hint`；`session_id` 由 `emit_topic` 注入）；**不**改 `success`/`error_message`/`error_code`/路由；**不**复活 `loop.*` 主题（测试订阅 `loop.*` 断言 0 次）。已登记 `docs/adr/adr-0068` Appendix A（registry 行，非决策正文；先例 commit `57cd99d1`）。
- **V6 T1 处置边界**：42 个 C 类构造点只允许「显式 pin `false`」；13 处内联 `AgentConfig{}` 改经同文件匿名 namespace 的 `legacy_agent()`（内部 `a.enable_turn_loop = false`）——保持原语义（缺省即 false），不依赖新默认值。
- **`registry==nullptr` 不入 126 格**（metis P1-⑩ 口径：该格在 legacy 缺省态下会因 `chat_session.cpp:1033` 无空指针检查而崩溃）。
- **回滚（AC-11）**：T1 是纯增量（新增测试文件 / 局部信号 / 清单 / 显式 pin），单 commit revert 后即回到基线 `9eba4b40` —— 该基线在上一切片归档收尾的 commit-gate 中 `ctest --test-dir build-test -LE must_realllm -j4` 实测全绿（`402/402`）。本次不回滚基线内任何既有行为。
- **不代勾 ADR-0095 V1 / V4**：`docs/adr/adr-0095-default-loop-path-convergence.md` 相对基线零 diff。
- **objective 只在 §11 台账追加 1 行**（append-only），不改 Gate 3 四条件正文与状态快照行。

---

## 五、遗留清扫（in-scope）

- 本次范围内**无** TODO / FIXME / 半截实现 / 注释掉的代码 / 临时调试日志 / 被 skip 的测试 / 未替换的 mock / 临时 fallback 分支。
  - `grep -nE 'TODO|FIXME|XXX|HACK' tests/test_pdk_chat_session_route_matrix.cpp docs/architecture/loop-default-path-v6-migration-list.md` → 0 命中。
  - 新增/修改的 42 处 pin 均为正式显式赋值（`// V6 T1 pin` 注释），非临时开关。
  - `grep -nE '\[\.\]|\[!shouldfail\]|\[!mayfail\]|must_realllm|\[realllm\]|\bSKIP\(' tests/test_pdk_chat_session_route_matrix.cpp | wc -l` → `0`。
  - 实验用的临时改动已全部从备份恢复（`grep -c "EXP-"` 三文件 0；重建后基线 509 assertions 全绿）。
  - 构建用的临时目录（`/tmp/opencode/wt-noexamples-build`）在工作区外，不入库。
- **范围外历史遗留（仅记录，不顺手清理）**：`.rddf/wt/adr-0023-v1-1-subengine-wire-envelope`（上一切片遗留 worktree，其分支 tip 已是 main 祖先）仍在磁盘上；是否删除交用户裁决。
