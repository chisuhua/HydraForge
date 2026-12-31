# e1-5-tls-whitelist-symbol-anchor 验收报告

- **change**: `e1-5-tls-whitelist-symbol-anchor`
- **base (change-base)**: `87d54964`（builder 开工基线 = main HEAD；`git rev-parse HEAD` 实测）
- **worktree**: `.rddf/wt/e1-5-tls-whitelist-symbol-anchor`（branch `openspec/e1-5-tls-whitelist-symbol-anchor`）
- **date**: 2026-12-31
- **AC 来源**: `.rddf/improvements/e1-5-tls-whitelist-symbol-anchor.md` / `openspec/changes/e1-5-tls-whitelist-symbol-anchor/proposal.md`
- **architect 裁决**: `.rddf/reviews/adr-0096-e1-5-tls-whitelist-ruling.md`

## AC 逐条判定

- [x] **AC-1（范围锁）**：`git diff --name-only 87d54964 -- src/ pdk/ include/ tests/ CMakeLists.txt docs/adr/` **空**（实测见 §AC-1）；改动仅 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（+ 本验收报告 + objective §11 台账）。`pdk/loop_agent/src/pdk_entry.cpp` 零 diff（消融后 `git checkout -- pdk/loop_agent/src/pdk_entry.cpp` 并校验 diff 为空）。
- [x] **AC-2（行位移不敏感 · 正证）**：`pdk_entry.cpp` 顶部预置 3 行注释/空行 ⇒ `test_meta_loop_bridge "[tls-witness]"` **PASS**（rc=0，14 assertions）；恢复后 `git diff -- pdk/loop_agent/src/pdk_entry.cpp` 为空。记录见 §AC-2。
- [x] **AC-3（符号归属规则落地）**：扫描结果 5 符号，映射见 §映射表（9 行 / 10 occurrence，1/1/4/2/2）；文件作用域声明 `:510` 归 `tls_parent_provider`（匿名 `namespace {` 内、非函数/lambda 体、不按 `brace_depth==0`）；三个 handler lambda 归 `register_tool_function("…")` 注册名（跨行调用、限 lambda 花括号范围）；`resolve_loop_provider` 归函数名；不可归属记录为空（`scan.unattributed.empty()` 断言通过）。
- [x] **AC-4（白名单符号集与 occurrence 上界）**：白名单写死 5 符号 + 上界 **1/1/4/2/2**（`std::map<std::string,int>` 符号→上界；occurrence 按 token 计数，`:945` 同行两次计 2）；`total_occurrences > 0` 与 `occurrence_count` 非空断言保留。
- [x] **AC-5（负向消融 · 非白名单符号）**：`run_process_task` 内插 `(void)tls_parent_provider;` ⇒ **FAIL** rc=1，输出 `kv.first := "run_process_task"` / `total occurrences=11`；恢复后 PASS。见 §AC-5。
- [x] **AC-6（合成负例 · 解析稳健/标识符边界）**：非白名单函数内插 `// tls_parent_provider`、`/* tls_parent_provider */`、`"tls_parent_provider"`、`R"(tls_parent_provider)"`、`tls_parent_provider_x` ⇒ **PASS**（14 assertions，total 仍 10）；现有 3 处行首注释（`:210/:238/:244`）被剥离的实测：raw `grep -n tls_parent_provider` 命中 12 行（9 代码行 + 3 注释行），token 扫描得 9 行 / 10 occurrence。见 §AC-6。
- [x] **AC-6b（负向消融 · occurrence 上界可红）**：`loop/set_parent_provider` handler lambda 内加第 5 处 occurrence ⇒ **FAIL** rc=1，`kv.first := "loop/set_parent_provider"` / `kv.second := 5` / `5 <= 4`；恢复后 PASS。
- [x] **AC-6c（负向消融 · 注册 lambda 归属）**：`loop/decide_react` 注册 lambda 内插一行引用 ⇒ 归 `loop/decide_react` ⇒ **FAIL** rc=1（`kv.first := "loop/decide_react"`）；恢复后 PASS。
- [x] **AC-6d（反例 · 偏移后不得回溯假归属）**：`loop/run_verify` 注册之后文件尾部新增 `static void ac6d_probe() { (void)tls_parent_provider; }` ⇒ **FAIL** rc=1 且 CAPTURE 显示 `kv.first := "ac6d_probe"`（**不是** `loop/run_verify`）；恢复后 PASS。
- [x] **AC-7（清理 `#if 0` 旧表）**：`grep -c '#if 0' examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` = **0**；未删其它断言/用例（仅 V1-e 用例与新增 helper）。
- [x] **AC-8（门禁 · 前置声明）**：`grep AGENTICDSL_BUILD_EXAMPLES build-test/CMakeCache.txt` ⇒ `AGENTICDSL_BUILD_EXAMPLES:BOOL=ON`；`ctest --test-dir build-test -R test_meta_loop_bridge --output-on-failure` ⇒ Passed；`--repeat until-fail:5` ⇒ 5/5 Passed；默认门禁 `ctest --test-dir build-test -LE must_realllm --output-on-failure` ⇒ 100% tests passed, 0 tests failed out of 401，1 skipped(`housekeeping_pdk_closure`，既有 skip)，rc=0；worktree 全量 `cmake --build build-test` ⇒ rc=0。
- [x] **AC-8a（无行号残留）**：V1-e 用例段白名单容器为 `std::map<std::string,int>`；非注释行无裸行号常量（唯一含 `945` 的为注释里 as-of 出处说明，AC 明文允许）；`grep` 见 §AC-8a。
- [x] **AC-9（ADR-0096 指针回填 = 两段式）**：**builder 侧 done-when 已满足** —— 本报告登记 architect 待办（见下「architect 待办」）+ objective §11 台账行（见 §AC-11）；未代改 ADR。
- [x] **AC-10（不放宽 / 不越界）**：未改其它断言/用例；未加 `SKIP` / `[.]` / `[!shouldfail]` / `must_realllm`（V1-e guard grep 0）；`tests/`、`src/`、`pdk/`、`include/`、`docs/adr/` 零 diff；无新增生产 API/事件/枚举；helper 为同文件内匿名 namespace 自由函数（未新增文件、未改 CMake、未建跨树共享头）。
- [x] **AC-11（文档）**：本文件 + objective §11 台账 append-only +1 行；含 AC 逐条命令/输出摘要、映射表、消融记录、行位移证据。
- [x] **AC-12（索引/台账守卫）**：`python3 tools/gen-improvement-index.py --check`、`python3 tools/check_improvement_ledger.py`、`python3 tools/check_rddf_status.py` rc=0（见 §AC-12）。

## 映射表（9 行 / 10 occurrence）

| 行 | occurrence | 归属符号 | 依据 |
|---|---|---|---|
| 510 | 1 | `tls_parent_provider` | 匿名 `namespace {`（`:48–894`）内文件作用域声明；不在任何函数/lambda 体 |
| 517 | 1 | `resolve_loop_provider` | `inline ILLMProvider* resolve_loop_provider(...)` 函数体内 |
| 945 | 2 | `loop/set_parent_provider` | setter handler lambda（注册名跨行 `:916/917`）；同行两次 occurrence |
| 947 | 1 | `loop/set_parent_provider` | 同上（LOG_WARN 行） |
| 949 | 1 | `loop/set_parent_provider` | 同上（赋值行） |
| 1439 | 1 | `loop/run_plan` | `registry.register_tool_function("loop/run_plan", ...)` handler lambda |
| 1447 | 1 | `loop/run_plan` | 同上 |
| 1486 | 1 | `loop/run_verify` | `registry.register_tool_function("loop/run_verify", ...)` handler lambda |
| 1496 | 1 | `loop/run_verify` | 同上 |

计数总计：`tls_parent_provider` 1 / `resolve_loop_provider` 1 / `loop/set_parent_provider` **4** / `loop/run_plan` 2 / `loop/run_verify` 2 = **10 occurrence**（9 行；`:945` 同行两处）。
白名单上界与之一致（`map` 见测试源码；来源：architect 裁决 + metis occurrence 口径订正）。

## 消融与证据摘要

### §AC-1 范围锁
- `git diff --name-only 87d54964 -- src/ pdk/ include/ tests/ CMakeLists.txt docs/adr/` ⇒ 空
- `git diff --stat -- pdk/loop_agent/src/pdk_entry.cpp` ⇒ 空
- 改动文件：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`、本报告、objective §11、`openspec/changes/…`（P0/P1 产物）、`.rddf/plans/…`

### §AC-2 行位移正证
- 预置 `// ablation: shift line numbers\n\n\n` 于 `pdk_entry.cpp` 顶部 ⇒ `test_meta_loop_bridge "[tls-witness]"` rc=0 `All tests passed (14 assertions in 1 test case)`；恢复后 diff 为空。

### §AC-5 非白名单符号消融
```
REQUIRE( it != whitelist.end() )  with messages:
  total occurrences=11
  kv.first := "run_process_task"
  kv.second := 1
```
rc=1；恢复后 PASS。

### §AC-6 合成负例
插入 `// tls_parent_provider`、`/* tls_parent_provider */`、`"tls_parent_provider"`、`R"(tls_parent_provider)"`、`tls_parent_provider_x` ⇒ rc=0 `All tests passed (14 assertions in 1 test case)`（total occurrences 仍 10，`unattributed` 空）。
原始 grep 行数：`grep -n tls_parent_provider pdk/loop_agent/src/pdk_entry.cpp` = 12 行 = 9 代码行 + 3 行首注释（`:210` `:238` `:244`，tokenizer 剥离注释）。

### §AC-6b occurrence 上界消融
```
REQUIRE( kv.second <= it->second )  with messages:
  total occurrences=11
  kv.first := "loop/set_parent_provider"
  kv.second := 5
  expansion: 5 <= 4
```
rc=1；恢复后 PASS。

### §AC-6c 注册 lambda 归属消融
插入 `loop/decide_react` handler lambda ⇒ rc=1 `kv.first := "loop/decide_react"`；恢复后 PASS。

### §AC-6d 末尾非白名单函数反例
追加 `static void ac6d_probe() { (void)tls_parent_provider; }` ⇒ rc=1 `kv.first := "ac6d_probe"`（未归 `loop/run_verify`）；恢复后 PASS。

### §AC-8 门禁
worktree 全量构建：`cmake --build build-test -j2` ⇒ `BUILD_RC=0`（0 error）。
- 前置：`grep AGENTICDSL_BUILD_EXAMPLES build-test/CMakeCache.txt` ⇒ `AGENTICDSL_BUILD_EXAMPLES:BOOL=ON`
- `ctest --test-dir build-test -R test_meta_loop_bridge --output-on-failure` ⇒ Passed（1.5s）
- `ctest --test-dir build-test -R test_meta_loop_bridge --repeat until-fail:5` ⇒ 5/5 Passed
- 默认门禁 `ctest --test-dir build-test -LE must_realllm --output-on-failure`：**100% tests passed, 0 tests failed out of 401**，`CTEST_RC=0`；skipped 仅既有 `2 - housekeeping_pdk_closure`（无新增 skipped / 标签）。

### §AC-8a 无行号残留
- `grep -c '#if 0' examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` = 0
- V1-e 用例段白名单为 `std::map<std::string, int>`（无 `std::vector<int>`）；非注释行无 `510|517|945|947|949|1439|1447|1486|1496`（仅注释 as-of 出处行含 `945`，AC 明文允许）
- `grep -nE 'SKIP|\[\.\]|must_realllm|shouldfail' examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` ⇒ 0（no new tags）

### §AC-11 objective 台账
`.rddf/roadmap/objectives/objective-loop-runtime-hardening.md` §11 append-only +1 行（见文末变更）。

### §AC-12 守卫
- `python3 tools/gen-improvement-index.py --check` ⇒ OK
- `python3 tools/check_improvement_ledger.py` ⇒ 违规 0
- `python3 tools/check_rddf_status.py` ⇒ rddf status OK

## architect 待办（AC-9 · 验收后独立 commit，不在本 change diff 内）

> ADR-0096 `:10` AC 映射与 `:101` V1 括注把 AC-E15-1(d)「TLS 命中行白名单」的**现行实现编码**指向符号锚点
> （`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 的 V1-e 用例 = `scan_tls_parent_provider_symbols`
> 符号锚点：5 符号 + occurrence 1/1/4/2/2；不重写已归档 E1.5 记录；不改判据句与 V 勾选）。
> builder 未代改 ADR（`docs/adr/` 零 diff）。

## 遗留清扫

- 本次改动范围内的 TODO / 半截实现 / 临时调试日志 / 被 skip 测试 / 未替换 mock：无（`grep -n 'TODO\|FIXME\|std::cout\|printf'` 在改动区段无新增;helper 无日志输出）。
- 消融临时改动已恢复：`git diff -- pdk/loop_agent/src/pdk_entry.cpp` 为空。
- 旧的 `#if 0` 行号表已删除（AC-7）。
- 备注：helper 体量约 260 行（含 tokenizer/括号配对/作用域栈，匿名 namespace 内）；metis 曾建议 ≤ ~80 行，实际因「剥离注释/字符串/raw-string/字符字面量 + 作用域栈 + 注册 lambda 跨行识别」的最小充分实现需要词法处理，以同文件自由函数集中实现（无新文件/无 CMake/无共享头），登记为设计取舍。
