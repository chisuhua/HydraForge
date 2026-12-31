# e1-5-tls-whitelist-symbol-anchor

**ac_sharing**: full
**source_improvement**: e1-5-tls-whitelist-symbol-anchor
**siblings**: []

## Why

- **现状（脆弱行号白名单）**：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 的 E1.5 V1-e 用例
  `E1.5: no TLS authority on scope path — hit lines are whitelisted (V1-e)`（`tls-witness` 标签）读取
  `pdk/loop_agent/src/pdk_entry.cpp` 源码，收集非注释的 `tls_parent_provider` 命中行，并以**绝对行号白名单**
  `{510, 517, 945, 947, 949, 1439, 1447, 1486, 1496}` 断言 `命中 ⊆ 白名单`（并含 `#if 0` 旧行号表 `:1804–1806`）。
- **实测回归**：`adr-0023-v1-1-subengine-wire-envelope` 切片对 `pdk_entry.cpp` 的净行数变化（−1 行）令 9 处命中行
  整体后移 ⇒ 用例 FAIL（`tls_parent_provider hit line 513`），当轮只能以「行数中性重排」规避
  （`.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-verify.md` §7.1）—— 任何注释/空行改动都会再次撞红。
- **architect 裁决（2026-12-31）**：采纳**符号锚点**白名单（`.rddf/reviews/adr-0096-e1-5-tls-whitelist-ruling.md`）：
  白名单键由行号换为「命中行所属符号」；**不需 ADR-0096 amendment**（V1 规范判据句未规定白名单键，判据形态
  不变；E1.5 已归档 improvement / design 的 `file:line` 编码属历史实现，append-only 不改写）；**纯测试改动**由 planner
  立项（本提案）→ builder 实施。
…

> 完整 Why 见 `.rddf/improvements/e1-5-tls-whitelist-symbol-anchor.md`

## What Changes

**In Scope**:

- `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 的 E1.5 V1-e 用例（允许同文件小型自由函数 helper，
  建议 ≤ ~80 行；**不新增文件、不改 CMake、不建跨树共享头**）：
  - 白名单由「行号表」→「**符号锚点**」：扫描非注释的 `tls_parent_provider` 命中行 → 归属到符号 ⇒
    `归属符号 ∈ 白名单符号集` 且 `每符号非重叠 occurrence ≤ 上界`。
  - **归属规则（写死）**：
    ① **文件作用域**（匿名 `namespace {` 内且**不在任何函数/lambda 体** —— 不得假设 `brace_depth == 0`）：
       归符号 `tls_parent_provider`（`pdk_entry.cpp:510` 属此类，**不得**归 `extract_agenticdsl_block` 或 `resolve_loop_provider`）；
    ② 函数体内归所在函数名；
    ③ 匿名 lambda 体内归其所属 `registry.register_tool_function("<name>", ...)` / `register_tool_function_contextual(...)`
       等 `register_tool_function*` 调用的**注册名**（支持跨行调用；归属须限定在**该注册调用的 lambda 花括号范围**内）；
    ④ **不可归属 ⇒ FAIL**（不得忽略、不得回退到外层函数名/最近注册名）；
    ⑤ 扫描前**剥离**注释、普通字符串字面量、raw-string（本文件含 raw-string regex 与带 `{}` 的 JSON 字符串）与字符字面量；
       命中匹配按**标识符边界**（`tls_parent_provider_x` / `my_tls_parent_provider` 不命中）。
  - **白名单符号集 + 上界（occurrence）**：`tls_parent_provider` 1 / `resolve_loop_provider` 1 /
    `loop/set_parent_provider` 4 / `loop/run_plan` 2 / `loop/run_verify` 2（共 10 occurrence / 9 行；只允许 ≤ 上界）。
  - **计数**：按**非重叠出现次数（occurrence）**计（同一行两次计 2）；保留 `hits` **非空**断言（防扫描失效假绿）。
  - 清理 `:1804–1806` 的 `#if 0` 旧行号表块（不得顺带动其它断言/用例；`:1803/:1807–1811` 注释可同步更新）。
- 新验收报告 `.rddf/reviews/e1-5-tls-whitelist-symbol-anchor-verify.md`；objective §11 台账 +1 行（append-only）。

### 关键场景

1. **行位移不敏感**：`pdk_entry.cpp` 增删注释/空行（整体后移或前移）⇒ 符号归属不变 ⇒ E1.5 V1-e 用例仍 PASS（旧行号表会 FAIL）。
2. **9 行 / 10 occurrence 归属**：`tls_parent_provider`（声明，匿名 namespace 内文件作用域）/ `resolve_loop_provider`（legacy 兜底）/ `loop/set_parent_provider`（3 行 / **4 occurrence**，`:945` 同行两处）/ `loop/run_plan`（2 处）/ `loop/run_verify`（2 处）⇒ 5 符号、occurrence `1/1/4/2/2`。
3. **负向消融 · 非白名单符号**：在非白名单函数（如 `run_process_task` / `extract_agenticdsl_block`）插一行 `tls_parent_provider` 引用 ⇒ 用例 FAIL，输出报出符号/行号；恢复后 PASS。
4. **负向消融 · occurrence 上界**：在 `loop/set_parent_provider` lambda 内临时加第 5 处 occurrence（或在 `:945` 同行再加一处）⇒ 用例 FAIL 且输出含符号名与计数（4→5）；恢复后 PASS。
5. **负向消融 · lambda 归属边界**：① 在非白名单注册 lambda（如 `loop/decide_react`）内插一行引用 ⇒ 归 `loop/decide_react` ⇒ FAIL；② 在最后白名单注册（`loop/run_verify`）**之后**的非白名单函数体内插一行 ⇒ **不得**回溯归到 `loop/run_verify`（专打「回溯最近注册名」假绿）⇒ FAIL。
6. **解析稳健（合成负例）**：在非白名单函数临时插 `// tls_parent_provider`、`/* tls_parent_provider */`、普通字符串 `"tls_parent_provider"`、raw-string `R"(tls_parent_provider)"`、`tls_parent_provider_x` ⇒ 用例仍 PASS 且计数仍为 9 行 / 10 occurrence（注释/字符串/标识符边界不污染）。
7. **未知归属 fail-closed**：命中落在未被 `register_tool_function*` 包裹的 lambda / 其它不可归属位置 ⇒ FAIL（合成片段或临时插入验证）。
8. **ADR 指针回填（architect，验收后另 commit）**：change 验收后 architect 在 ADR-0096 `:10` AC 映射与 `:101` V1 括注把 AC-E15-1(d)「TLS 命中行白名单」的现行实现编码指向符号锚点；builder 只登记待办、不代改 ADR。

**Out of Scope**:

- **零生产改动**：`pdk/loop_agent/src/pdk_entry.cpp` 零 diff；不改 `src/` / `include/` / `tests/`（根树）/ `CMakeLists.txt` / 其它 examples 用例/断言。
- **不改 ADR**：本 change 的 diff **不含** `docs/adr/`（ADR-0096 V1 括注指针回填 = **architect 验收后另 commit**，见 AC-9）；不改已归档 E1.5 improvement / `design.md` / 归档 change。
- **不放宽断言**：不删用例、不改其它断言、不新增 `SKIP` / `[.]` / `[!shouldfail]` / `must_realllm` 标签。
- **不引入 AST/编译期分支证明**（裁决已排除过度设计）：符号白名单只锁位置/符号归属，运行时分支条件回归由 AC-E15-1(a)–(c) 运行时矩阵守护。

## Capabilities

- E1.5 V1-e 守卫从「任何 `pdk_entry.cpp` 行数变化都假红」变成「抗行号漂移，只对**同文件内新增或移动到非白名单符号的 TLS 读取点**报红」（单文件扫描边界见上）。
- 「新增 TLS 读取点」仍可机判（非白名单符号消融 / occurrence 上界消融 / lambda 归属边界消融 / 偏移后回溯反例均可复现）。
- `resolve_loop_provider` / `set_parent_provider` / legacy 直调（`run_plan`/`run_verify`）的允许面被显式符号化（只锁位置，不锁分支条件）。
- ADR-0096 V1 的 AC-E15-1(d) 证据指针与现行实现对齐（验收后由 architect 回填，避免读者被引向已归档的 `file:line` 旧编码）。

## Impact

- **改动面**：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（仅 E1.5 V1-e 用例 + 同文件小型 helper + `:1804–1806` `#if 0` 清理）；新验收报告；objective §11 台账 +1 行。**零生产代码**（`pdk_entry.cpp` 零 diff）、**零 CMake 改动**、**零 ADR 改动**（AC-9 architect 待办）。
- **风险**：① 归属解析需正确剥离字符串/raw-string 且识别跨行 `register_tool_function*`；② 文件级声明（`:510`）在匿名 namespace 内，深度为 1，按「回溯最近函数」会误归 `extract_agenticdsl_block`；③ 符号白名单锁位置不锁分支条件（残余由 AC-E15-1(a)–(c) 守护）；④ 单文件扫描边界（拆文件需扩围）；⑤ 该用例在 examples 树（`AGENTICDSL_BUILD_EXAMPLES=OFF` 默认 CI 不编译）⇒ 回归只在主仓口径 / examples 目标构建可见。
- **估时**：小（1 个测试用例 + 本地 helper 改写 + 4 次消融）。
- **依赖**：architect 裁决已出（`.rddf/reviews/adr-0096-e1-5-tls-whitelist-ruling.md`）；无代码/ADR 前置。ADR-0096 括注指针回填（AC-9）验收后由 architect 另 commit 执行。

## Acceptance

- [ ] **AC-1（范围锁）**：`<change-base>` = builder 开工基线（`git rev-parse HEAD` 实测，planner 本轮提交后）；`git diff --name-only <change-base> -- src/ pdk/ include/ tests/ CMakeLists.txt docs/adr/` **全空**（architect 的 ADR-0096 回填属验收后另 commit，不在本 change diff 内）；改动仅 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（+ 新验收报告 + objective §11 台账 +1 行）。**临时消融改动用 `git checkout -- pdk/loop_agent/src/pdk_entry.cpp` 恢复并校验 `git diff -- <file>` 为空**。
- [ ] **AC-2（行位移不敏感 · 正证）**：临时在 `pdk_entry.cpp` 顶部插入空行/注释（或删注释）→ 重跑 `ctest --test-dir build-test -R test_meta_loop_bridge --output-on-failure`（`EXAMPLES=ON` 配置）⇒ **PASS**；恢复后 `git diff` 对 `pdk_entry.cpp` 为空。记录命令与输出。
- [ ] **AC-3（符号归属规则落地）**：符号解析满足：匿名 `namespace {` 内文件作用域声明行归 `tls_parent_provider`（**不得**归 `extract_agenticdsl_block` / `resolve_loop_provider`）；三个匿名 lambda handler 归其 `register_tool_function("<name>", ...)` 注册名（跨行调用、限 lambda 花括号范围）；`resolve_loop_provider` 归函数名。报告给出 9 行 / 10 occurrence 命中 → 符号映射表并与实测一致。
- [ ] **AC-4（白名单符号集与 occurrence 上界）**：白名单显式写死 5 符号 + 上界 **1/1/4/2/2**（注释注明来源 = 裁决 + occurrence 口径订正）；**按非重叠 occurrence 计**（同一行两次引用计 2）；`hits` 非空断言保留。
- [ ] **AC-5（负向消融 · 非白名单符号）**：在非白名单函数插入一行 `tls_parent_provider` 引用（临时）⇒ 用例 **FAIL**，且输出（`INFO`/`CAPTURE`）含符号名或行号定位；恢复后 PASS。记录命令与输出。
- [ ] **AC-6（合成负例 · 解析稳健/标识符边界）**：临时在非白名单函数插 `// tls_parent_provider`、`/* tls_parent_provider */`、普通字符串、raw-string、`tls_parent_provider_x` ⇒ 用例仍 **PASS** 且计数仍 9 行 / 10 occurrence；记录 3 处现有行首注释（`:210/:238/:244`）被剥离的实测。
- [ ] **AC-6b（负向消融 · occurrence 上界可红）**：在 `loop/set_parent_provider` lambda 内临时加第 5 处 occurrence ⇒ 用例 **FAIL** 且输出含符号名与计数（4→5）；恢复后 PASS。
- [ ] **AC-6c（负向消融 · 注册 lambda 归属）**：在非白名单注册 lambda（如 `loop/decide_react`）内插一行 references ⇒ 归 `loop/decide_react` ⇒ **FAIL**；恢复后 PASS。
- [ ] **AC-6d（反例 · 偏移后不得回溯假归属）**：在 `loop/run_verify` 注册**之后**的非白名单函数体内插一行引用 ⇒ **不得**归到 `loop/run_verify`（须 FAIL 且报出该函数符号或不可归属）；恢复后 PASS。
- [ ] **AC-7（清理 `#if 0` 旧表）**：`grep -c '#if 0' examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` **== 0**（当前仅 `:1804` 一处）；不得删其它断言/用例；`git diff` 仅 E1.5 V1-e 用例（+ helper / 邻近注释）。
- [ ] **AC-8（门禁 · 前置声明）**：`grep AGENTICDSL_BUILD_EXAMPLES build-test/CMakeCache.txt` 为 `ON`（否则先 `cmake -S . -B build-test -DAGENTICDSL_BUILD_EXAMPLES=ON ...` 重配）；`ctest --test-dir build-test -R test_meta_loop_bridge --output-on-failure` 全绿；`--repeat until-fail:5` 通过；默认门禁 `ctest --test-dir build-test -LE must_realllm --output-on-failure` **rc=0**（无新增 skipped/豁免标签）。
- [ ] **AC-8a（无行号残留）**：V1-e 用例段内裸行号常量 `510|517|945|947|949|1439|1447|1486|1496` 的 `grep` 计数 **== 0**（允许注释里的 as-of 出处说明）；白名单容器为「符号→上界映射」，不含 `std::vector<int> whitelist{...}`。
- [ ] **AC-9（ADR-0096 指针回填 = 两段式）**：**builder 侧 done-when** = 验收报告登记「architect 待办：ADR-0096 `:10` AC 映射与 `:101` V1 括注把 AC-E15-1(d) 的现行实现编码指向符号锚点（不重写已归档 E1.5 记录）」+ objective §11 台账行；**不代改 ADR**。architect 侧回填 = 验收后独立 commit（不在本 change diff / AC-1 内）。
- [ ] **AC-10（不放宽 / 不越界）**：不改其它断言、不删用例、不加 `SKIP` / `[.]` / `[!shouldfail]` / `must_realllm` 标签（V1-e 用例/helper `grep` 计数 == 0）；不改 `tests/`、`src/`、`pdk/`、`include/`、`docs/adr/`；不新增生产 API/事件/枚举；helper 为同文件内小型自由函数（不新增文件、不改 CMake、不建跨树共享头）。
- [ ] **AC-11（文档）**：验收报告 `.rddf/reviews/e1-5-tls-whitelist-symbol-anchor-verify.md` 含 AC 逐条命令与输出摘要 + 9 行/10 occurrence 命中→符号映射表 + 消融记录（AC-5/6/6b/6c/6d）+ 行位移证据；objective §11 台账 append-only +1 行。
- [ ] **AC-12（索引/台账守卫）**：`python3 tools/gen-improvement-index.py --check` 与 `python3 tools/check_improvement_ledger.py` rc=0（planner Status / metis 段落盘后重跑）。

