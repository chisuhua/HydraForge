# e1-5-tls-whitelist-symbol-anchor

**优先级**: 🟠 P2
**阶段**: post-4 | **分类**: post-4 | **类型**: tooling-debt
**主题**: E1.5 V1-e tls_parent_provider 行号白名单 → 符号锚点（抗行号漂移，纯测试改动）
**Baseline items**: （无）
**架构依据**: [ADR-0096](../../docs/adr/adr-0096-loop-execution-scope-authority.md) V1（AC-E15-1(d)「TLS 命中行白名单」子项；规范判据句「harness/chat 路径无 TLS 权威（legacy TLS 仅作显式 fallback）」）+ [.rddf/reviews/adr-0096-e1-5-tls-whitelist-ruling.md](../reviews/adr-0096-e1-5-tls-whitelist-ruling.md)（architect 2026-12-31 裁决：采纳符号锚点，**不需 ADR-0096 amendment**）+ [.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-verify.md](../reviews/adr-0023-v1-1-subengine-wire-envelope-verify.md) §7.1（脆弱化实测回归证据）
**delta**: added e1-5-tls-whitelist-symbol-anchor
**语义要求**: E1.5 V1-e 白名单键 MUST 由绝对行号改为符号锚点（判据 = 命中行归属符号 ∈ 白名单符号集 且 每符号非重叠 occurrence ≤ 上界） | 归属符号 ∈ 白名单符号集且每符号 occurrence ≤ 上界 | 行位移不假红 | 在 `pdk/loop_agent/src/pdk_entry.cpp` 增删注释或空行后重跑 `test_meta_loop_bridge` | 用例仍 PASS ;; 归属规则 MUST 覆盖匿名 namespace 内文件作用域声明 / 函数体 / `register_tool_function*` 的 lambda 范围，并剥离注释与字符串字面量 | 匹配 `register_tool_function("<name>", ...)` 与 `register_tool_function_contextual(...)` 等注册形态；文件作用域（匿名 `namespace {` 内、函数/lambda 外）归 `tls_parent_provider`；函数体归函数名；注册 lambda 体内归注册名；不可归属 ⇒ FAIL | 归纳确定性 | 扫描当前代码命中（`pdk_entry.cpp` 9 行 / 10 occurrence） | 归入 5 个允许符号，occurrence 1/1/4/2/2 ;; 判别力 MUST NOT 因行号锚改符号锚而削弱 | 非白名单符号新增引用、白名单符号 occurrence 超上界、不可归属命中均须 FAIL；同一行两次引用按 occurrence 计 2 | 负向消融 | 在非白名单函数插入一行 `tls_parent_provider` 引用 / 在白名单 handler 内增加第 5 处 occurrence 后跑用例 | 用例 FAIL 且输出报出符号/行号/计数 ;; 纯测试改动 MUST NOT 改生产代码或其它断言 | `pdk_entry.cpp` 零 diff；不改 ADR-0096 判据句与 V 勾选；不改其它用例/断言 | 范围锁 | 对比 `<change-base>` 与最终 diff | 仅 `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（+验收报告/台账）被改

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-31：E1.5 V1-e 行号白名单 → 符号锚点切片归档 —— 实现 commit `eacb31ae`（main `476d529e`）：`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` 新增同文件匿名 namespace tokenizer + 归属扫描 helper（剥离注释/字符串/raw-string/字符字面量 → 括号配对作用域栈 → 符号归属），V1-e 用例改为符号锚点白名单（5 符号 + occurrence 上界 1/1/4/2/2 = 9 行 / 10 occurrence；`:945` 同行两次计 2；匿名 namespace 内文件作用域声明归 `tls_parent_provider`；`register_tool_function*` handler lambda 归注册名；不可归属 ⇒ FAIL）；清理 `#if 0` 旧行号表；验收报告 `.rddf/reviews/e1-5-tls-whitelist-symbol-anchor-verify.md`（AC-1..AC-12 + 6 组消融）；归档 `openspec/changes/archive/2026-12-31-e1-5-tls-whitelist-symbol-anchor/` + `openspec/specs/e1-5-tls-whitelist-symbol-anchor/spec.md`；**ADR-0096 V1 括注指针回填 = architect 验收后独立 commit 待办**（AC-9；builder 未代改 ADR））

## metis 结论（2026-12-31 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 真目标是「未来 loop 切片继续改 `pdk_entry.cpp` 时该用例不再假红」，不是只换一套看起来新的白名单；且不得因此放松 E1.5 判别力（新增 TLS 读取点仍要红）、不惊动 Gate 3/4 / ADR 签批面；planner 只出 improvement + handoff + 台账 | 目标口径写进 Why/Capabilities（「抗行位移 + 新增读取点可判」）；Out of Scope 锁定零生产/零 ADR；AC-5/6/7 的负向消融把判别力做实 |
| 歧义（P0） | ① **上界单位自相矛盾**：occurence 计法下 `:945`（`if (tls_parent_provider && tls_parent_provider != new_provider)`）是同一行 **2 occurrence** ⇒ `loop/set_parent_provider` 为 **4**，全文件 **9 行 / 10 occurrence**，architect 裁决里的 `1/1/3/2/2` 是**行计数**（非 occurrence）；② 文件作用域声明（`:510`）实际位于匿名 `namespace {`（`:48–894`）内 ⇒ 词法深度为 1，不能写 `brace_depth == 0`；③ 注册名规则只写 `register_tool_function`，漏 `register_tool_function_contextual` / `child.get_tool_registry().register_tool_function_contextual`；④ 不可归属命中无 fail-closed 明文；⑤ `**delta**` 形态应为 `added <name>` | ① 全篇按 **occurrence** 写 **1/1/4/2/2**（9 行 / 10 occurrence），并注明 architect 裁决的 `3` 系行计数（建议 architect 后续微回填该数字；本提案不回写裁决记录）；② 归属规则明写「匿名 namespace 内且不在任何函数/lambda 体」归 `tls_parent_provider`、不得归 `extract_agenticdsl_block`/`resolve_loop_provider`；③ 扩写为 `register_tool_function*` 全形态 + lambda 花括号范围限定；④ 不可归属 ⇒ FAIL；⑤ `delta: added e1-5-tls-whitelist-symbol-anchor` |
| 歧义（P1） | ① AC-1 与 AC-9 时序冲突（change diff 不得含 `docs/adr/`，architect 回填另 commit）；② AC-9 以 checkbox 出现易被 verifier 判不满足；③ AC-7「或说明其它文件范围」过软（实测 `#if 0` 仅 `:1804` 一处）；④ AC-8 缺 `AGENTDSL_BUILD_EXAMPLES=ON` 前置声明；⑤ 语义要求第 1 条「命中行集合 ⊆ 白名单」与「occurrence 上界」表述混写、第 4 条混入 architect 动作；⑥ AC-1 缺 `<change-base>` 解析与恢复判据；⑦ 缺索引/ledger 守卫 AC | ① AC-1 限定「本 change diff 不含 `docs/adr/`；architect 后续回填另 commit」；② AC-9 拆为 **builder 侧**（报告登记待办 + §11 台账行，可勾）与 architect 侧（另 commit）两段；③ AC-7 钉死整文件 `#if 0` == 0；④ AC-8 加 `CMakeCache` 前置检查/配置命令；⑤ 语义要求重写（符号 ∈ 白名单且 occurrence ≤ 上界；architect 动作只留 AC-9/Impact）；⑥ AC-1 写 `<change-base>` 解析方式 + 恢复用 `git checkout --`；⑦ AC-14 加 `gen-improvement-index --check` / `check_improvement_ledger` |
| AI slop 风险 | ① 写迷你 C++ 词法分析器（数百行 tokenizer）② 照抄行号表换壳（`vector<int>` → 相对锚点仍漂）③ 回溯最近 `register_tool_function` 的假归属（不限定 lambda 花括号范围 ⇒ 把后面函数的命中误归白名单注册名）④ 把「位置守卫」写成「分支语义守卫」（移动读取点到**新文件**不成立）⑤ 顺手扩大改动（连带删注释/其它用例）⑥ 过度合成人造用例 | ① helper 限同文件内小型自由函数（建议 ≤ ~80 行）：剥离注释/字符串/raw/字符 → 括号配对建作用域栈 → 归属；不新增文件/不改 CMake/不建共享头；② AC-8a 裸行号残留 grep == 0 且白名单为符号→上界映射；③ AC-6d 专项消融（在 `loop/run_verify` 注册之后的非白名单函数插一行不得回溯到 `loop/run_verify`）；④ Capabilities 改写为「同文件内新增或移动到非白名单符号」，并登记「单文件扫描边界（将来拆文件需同步扩围）」；⑤ AC-1 + AC-7 限定 `:1804–1806` 的 `#if 0` 块、不许动其它断言/用例；⑥ AC-6 采最小充分合成负例（4–5 条） |
| 缺失的验收标准 | 缺：occurrence 上界真的会红（同符号加第 5 处）；lambda 归属边界（`loop/decide_react` 内插引用 / 最后注册之后插）；AC-6 为「剥离前后一致」空断言（当前 `tls_parent_provider` 不在任何字符串里）；无行号残留 grep；不可归属 fail-closed；总账数字（9 行/10 occurrence/3 处注释被剥离）；`EXAMPLES=ON` 前置；台账/索引工具；AC-9 builder 侧 done-when | 落为 **AC-1..AC-14**（新增 AC-6 合成负例 / AC-6b occurrence 上界消融 / AC-6c `loop/decide_react` lambda 消融 / AC-6d 末尾非白名单函数反例 / AC-8a 无行号残留 grep；由本表处置列覆写 AC-6/7/8/9/11/14） |
| 边界情况 | 匿名 namespace（`:48–894`）使文件作用域命中深度 1、`namespace fs = ...` 无块、`extern "C" const PluginInfo pdk_plugin_info = {...}` 带花括号初始化；字符串/raw-string/字符字面量内的 `{}` 与 `)`（`:491–494` raw-string regex 含 `)` 与反引号）；多层嵌套块（lambda 内嵌 `try/catch`/`if`）归属须取最外层注册 lambda；注册名跨行（`:916/917` 等）；同一行两次引用（`:945`）；`tls_parent_provider_x` 前缀/后缀标识符边界；行内 `//`/块注释；预处理条件（`#if 0` 块命中计入未定义）；拆文件/改名会导致单文件扫描静默漏检（`hits` 非空不防范围收窄）；相对路径寻址 `pdk/loop_agent/src/pdk_entry.cpp`；消融后恢复与 build 树一致性；`--repeat until-fail` 稳定性 | 全部写入「边界与夹具约束」段 + AC-3/6/6d；同符号内分支条件放宽的盲区已在 architect 裁决「分工边界」写明（由 AC-E15-1(a)–(c) 运行时矩阵守护） |
| 建议修改 | P0 5 条 / P1 10 条（含 15 条清单） | 全部采纳并落入本文件：P0-1..5 对应上表歧义 P0①–⑤；P1-6..15 对应 AC-6/6b/6c/6d、AC-8a、AC-9/AC-1/AC-8/AC-7/AC-14 与 Capabilities/helper 边界改写 |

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
- **为什么现在做**：`pdk_entry.cpp` 仍会随 loop 相关切片增删行 ⇒ 该用例会在主仓口径（`EXAMPLES=ON`）门禁反复假红；
  越早换符号锚越少「行数中性重排」式脆弱规避。
- **口径订正（metis 指出）**：architect 裁决文中「当前 9 处：1/1/3/2/2」为**行计数**；按裁决同一句规定的
  **非重叠 occurrence** 计：`:945` 同行为 2 occurrence ⇒ **`loop/set_parent_provider` 为 4**，全文件
  **9 行 / 10 occurrence**（`1/1/4/2/2`）。本提案按 occurrence 口径实现；建议 architect 后续微回填裁决数字。

## What Changes

**In Scope（纯 examples 树测试改动）**：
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

**Out of Scope（明确不做）**：
- **零生产改动**：`pdk/loop_agent/src/pdk_entry.cpp` 零 diff；不改 `src/` / `include/` / `tests/`（根树）/ `CMakeLists.txt` / 其它 examples 用例/断言。
- **不改 ADR**：本 change 的 diff **不含** `docs/adr/`（ADR-0096 V1 括注指针回填 = **architect 验收后另 commit**，见 AC-9）；不改已归档 E1.5 improvement / `design.md` / 归档 change。
- **不放宽断言**：不删用例、不改其它断言、不新增 `SKIP` / `[.]` / `[!shouldfail]` / `must_realllm` 标签。
- **不引入 AST/编译期分支证明**（裁决已排除过度设计）：符号白名单只锁位置/符号归属，运行时分支条件回归由 AC-E15-1(a)–(c) 运行时矩阵守护。

## 关键场景

1. **行位移不敏感**：`pdk_entry.cpp` 增删注释/空行（整体后移或前移）⇒ 符号归属不变 ⇒ E1.5 V1-e 用例仍 PASS（旧行号表会 FAIL）。
2. **9 行 / 10 occurrence 归属**：`tls_parent_provider`（声明，匿名 namespace 内文件作用域）/ `resolve_loop_provider`（legacy 兜底）/ `loop/set_parent_provider`（3 行 / **4 occurrence**，`:945` 同行两处）/ `loop/run_plan`（2 处）/ `loop/run_verify`（2 处）⇒ 5 符号、occurrence `1/1/4/2/2`。
3. **负向消融 · 非白名单符号**：在非白名单函数（如 `run_process_task` / `extract_agenticdsl_block`）插一行 `tls_parent_provider` 引用 ⇒ 用例 FAIL，输出报出符号/行号；恢复后 PASS。
4. **负向消融 · occurrence 上界**：在 `loop/set_parent_provider` lambda 内临时加第 5 处 occurrence（或在 `:945` 同行再加一处）⇒ 用例 FAIL 且输出含符号名与计数（4→5）；恢复后 PASS。
5. **负向消融 · lambda 归属边界**：① 在非白名单注册 lambda（如 `loop/decide_react`）内插一行引用 ⇒ 归 `loop/decide_react` ⇒ FAIL；② 在最后白名单注册（`loop/run_verify`）**之后**的非白名单函数体内插一行 ⇒ **不得**回溯归到 `loop/run_verify`（专打「回溯最近注册名」假绿）⇒ FAIL。
6. **解析稳健（合成负例）**：在非白名单函数临时插 `// tls_parent_provider`、`/* tls_parent_provider */`、普通字符串 `"tls_parent_provider"`、raw-string `R"(tls_parent_provider)"`、`tls_parent_provider_x` ⇒ 用例仍 PASS 且计数仍为 9 行 / 10 occurrence（注释/字符串/标识符边界不污染）。
7. **未知归属 fail-closed**：命中落在未被 `register_tool_function*` 包裹的 lambda / 其它不可归属位置 ⇒ FAIL（合成片段或临时插入验证）。
8. **ADR 指针回填（architect，验收后另 commit）**：change 验收后 architect 在 ADR-0096 `:10` AC 映射与 `:101` V1 括注把 AC-E15-1(d)「TLS 命中行白名单」的现行实现编码指向符号锚点；builder 只登记待办、不代改 ADR。

## Acceptance Criteria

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

## 边界与夹具约束（必须遵守）

- **作用域（易踩）**：`tls_parent_provider` 声明在匿名 `namespace {`（`:48–894`）内 → 文件作用域命中的词法深度为 **1**；实现**不得**用 `brace_depth == 0` 判文件作用域，须用「不在任何函数/lambda 体内」。`namespace fs = std::filesystem;`（`:46`）无块；`extern "C" const PluginInfo pdk_plugin_info = {...}`（`:903`）在文件作用域带花括号初始化列表。
- **字符串/raw-string/字符字面量**：JSON 字符串大量含 `{}`；raw-string（`:491–494`）含 `)` 与反引号；需处理 `)"` 终止、转义 `"`、字符字面量 `'{'`/`'}'`/`'"'`、跨行 raw-string 与跨行块注释。
- **归属层次**：`loop/set_parent_provider` lambda 内嵌 `try/catch` 与 `if{}`；归属须取**最外层注册 lambda**，不是最内层块，也不是外层命名函数 `pdk_register_tools`。
- **注册名跨行**：`register_tool_function(` 与 `"<name>"` 在不同行（`:916/917`、`:1416/1417`、`:1463/1464`）；`register_tool_function_contextual` 亦存在（`:992/:1022/:1057/:1118` 等）。
- **同一行两次引用**（`:945`）是 occurrence 计 2 的唯一样本；标识符边界匹配（`tls_parent_provider_x` 不命中）。
- **不可归属 ⇒ FAIL**；**预处理条件**：不做 `#if 0` 求值（命中计入并须显式白名单/裁决；当前 `pdk_entry.cpp` 无 `#if 0`）。
- **寻址**：保持相对路径 `pdk/loop_agent/src/pdk_entry.cpp`（不改 `__FILE__` 相对/上溯搜索）。
- **单文件扫描边界**：若将来 TLS 读取点移到新 `.cpp` 或 `pdk_entry.cpp` 拆分 ⇒ 本用例会静默漏检（`hits` 非空不防范围收窄）—— 登记为已知边界，拆文件时须同步扩围。
- **消融恢复**：临时改 `pdk_entry.cpp` 后 `git checkout -- pdk/loop_agent/src/pdk_entry.cpp`；若触发过重编须重同步 build 树（报告记明是否因消融重编）。
- **运行时分支盲区**：符号白名单只锁位置/符号归属，锁不住**同符号内分支条件放宽**（如把 `resolve_loop_provider` 的 `if (binding.scope_hit && binding.resolver)` 改宽松）—— 该语义由 AC-E15-1(a)–(c) 运行时矩阵守护（见裁决「分工边界」）。
- **本 change 不碰**：`src/` / `pdk/` / `include/` / `tests/`（根树）/ `CMakeLists.txt` / `docs/adr/` / 其它 examples 用例/断言。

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
