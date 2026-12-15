# pdk-standalone-header-closure

**优先级**: 🟠 P2
**阶段**: post-4 | **分类**: post-4 | **类型**: tooling
**主题**: PDK 独立仓头闭包不完整：17 个 contract 头里 7 个无法独立编译
**Baseline items**: （无）

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-15；AC-1…AC-5 全兑现 —— 见各条证据。⚠️ AC-2 的**口径**经修正后才可满足，见 AC-2 段与下方「口径修正」）

## Why

`hydraforge-pdk` 独立仓对外发布 **17 个 contract 头**（`PDK_CONTRACT_DEPS`，
`scripts/sync-pdk.sh:63-81`），但它们**并不自洽**：把安装树里的头逐个编译，**7 个直接编不过**。

2026-12-14 实测（干净 prefix 安装后，`g++ -std=c++23 -I <prefix>/include -fsyntax-only`）：

| # | contract 头 | 缺失的 include |
|---|---|---|
| 1 | `i_llm_provider_decorator.h` | `common/llm/llm_types.h` |
| 2 | `itool_registry.h` | `common/llm/llm_tool.h` |
| 3 | `itool_hook_registry.h` | `core/types/tool_result.h` |
| 4 | `iagent_hook_registry.h` | `core/types/tool_result.h` |
| 5 | `iinteraction_bus.h` | `agenticdsl/contract/bus_event.h` |
| 6 | `iextension_registry.h` | `agenticdsl/contract/icommand_registry.h` |
| 7 | `ievaluator.h` | `agenticdsl/types/reward_signal.h` |

其余 **10 个可以独立编译**。

**为什么此前没被发现**：独立仓的 standalone 测试只 include `<hydraforge/pdk/pdk.h>`
（宏入口），**从不碰 contract 头**；`tests/test_sync_pdk_contract.sh` 的 AC-4 只校验
「发布出去的合同头 include 集合 ⊆ 清单」（⊆ 单向），不校验「每个头自身能否编译」。
⇒ 两个守卫都不覆盖这条路径，缺口因此长期不可见。

**为什么现在做**：`find_package(hydraforge)`（D1）落地后，**下游的真实消费路径不再经过
PDK 的 contract 头**（Runtime 包自带全部头）⇒ 这条债**不阻塞任何东西**，但它是
`hydraforge-pdk` 自己的对外承诺：别人 `find_package(hydraforge_pdk)` + include
`<agenticdsl/contract/itool_registry.h>` 会直接编译失败。

## What Changes

补齐缺失的 3 类头，使 17 个 contract 头**逐个可独立编译**：

**(a) `include/` 树里"该发未发"的 5 个**（同源，只是没进清单）：
`agenticdsl/contract/bus_event.h` · `agenticdsl/contract/icommand_registry.h` ·
`agenticdsl/pdk/command_macros.h` · `agenticdsl/types/execution_trace.h` ·
`agenticdsl/types/reward_signal.h`

**(b) `src/` 树里 header-only 的 2 个**（加进 `PDK_HEADER_DEPS` 的 src→include 映射）：
`src/common/llm/llm_tool.h` · `src/common/llm/llm_types.h`

**(c) `src/` 树里**带 `.cpp` 实现**的 1 个** —— 这条决定 PDK 是否还是 header-only：
`src/core/types/tool_result.h` + `src/core/types/tool_result.cpp`（204 行，全是工厂
`success`/`error` 与 `to_json`/`from_json`）。两条路：
- (c1) 把这 204 行**内联进头** ⇒ PDK 保持 header-only（与 ADR-0021 P1/P3 一致）；
- (c2) 让 PDK 变成「头 + 一个静态库」⇒ 需修订 ADR-0021 的 header-only 承诺。

**(d) 守卫**：给 `tests/test_sync_pdk_contract.sh` 加一条**双向**判据 ——
「发布的每个 contract 头都必须能在**只给安装树 include** 的条件下通过 `-fsyntax-only`」。
现有 AC-4 是 ⊆，把 43 个头缺失/7 个头编不过的情况全部放行了。
（`tools/check_pdk_closure.py` 已能算 J1/J2，但它**尚未注册 ctest** —— 它对当前状态 exit 1。）

**明确不做**：
- 不做 `install(EXPORT)` 全量导出（那条路要改约 20 个 CMakeLists 的 70 处裸路径，
  与 D1 的 SDK 打包无关）；
- 不把 `agent_loops/*`（6 个）与 `cross_cutting/*`（8 个）塞进 PDK —— `DEFINE_AGENT`
  已在 ADR-0089 v1.4 标 `[[deprecated]]`，这些头属**废弃面**；
- 不改 pi 对齐的任何条目状态。

## Acceptance Criteria

- [x] **AC-1** 17 个 `PDK_CONTRACT_DEPS` 头**逐个**在「只给独立仓安装树 include」的条件下
      `g++ -std=c++23 -fsyntax-only` 通过（17/17，当前 10/17）。
      > **✅ 2026-12-15 达成：17/17**。实测命令 = `python3 tools/check_pdk_closure.py --compile-face`
      > （重建发布面 install 树 → 逐个 `-std=c++23 -fsyntax-only`；守卫 = ctest `housekeeping_pdk_contract_face`，
      > 28.8s）。修法 = **(a)** 5 个 include/ 头进 `PDK_EXTRA_PUBLIC_HEADERS` + **(b)** 4 个 src/ 头进
      > `PDK_HEADER_DEPS`（`llm_tool` / `llm_types` / **`llm_config`**（llm_types 的传递依赖，本轮新发现）
      > / `tool_result`）+ **(c) 选 c1**（`tool_result` 的 4 个方法全内联进头，删 `tool_result.cpp`）。
- [x] **AC-2** `tools/check_pdk_closure.py` 对**当前状态** exit 0（J1 公共面纯净化 +
      J2 双向闭包全绿），并已注册为 ctest housekeeping（带 `--self-test` 的判别力自检）。
      > **⚠️ 2026-12-15 口径修正（必须先做，否则 AC-2 不可满足）**：原 J1/J2 以
      > 「monorepo 的 **27 个 pdk 入口头**」为口径量「独立仓的发布面」，而**两者不同构**
      > —— 独立仓的 4 个 pdk 入口头（`pdk.h`/`tool_macros.h`/`agent_macros.h`/`safe_exec.h`）是
      > **sync 生成的 standalone 形态**（`agent_macros.h` 是带 stub 的改写版，**不是** monorepo 那份
      > 文件）⇒ 原口径要求独立仓发布 monorepo 的 pdk 入口头 + 其 30 个 include/ + 16 个 src/ 依赖
      > ⇒ **其中含已废弃面**（`agent_loops/*` 6 + `cross_cutting/*` 8）⇒ **与本提案「明确不做」互斥**
      > ⇒ **AC-2 原文不可满足**。
      > **修正后的口径**（= 本提案「附」段的原意「只针对已承诺发布的 17 个 contract 头的自洽性」）：
      > 阻塞判据只针对**独立仓已承诺发布的 contract 面**；monorepo 侧的公共面纯净化降级为
      > **诊断项**（J1′，**不阻塞** —— 修它需把 `src/core/types/{budget,context,node}.h` 等搬进
      > `include/`（100+ 文件），且 **SDK 层已由 `install(DIRECTORY src/core/ src/common/)` 覆盖**
      > ⇒ 不是坏包问题）。
      > **✅ 达成（2026-12-15）**：`python3 tools/check_pdk_closure.py` ⇒ **exit 0**
      > （J1 发布面纯净化 0 处未发布 · J2 期望 32 / 实有 32 全等；J1′ 诊断 12 处留档）。
      > 已注册 ctest：`housekeeping_pdk_closure`（0.74s；独立仓缺失时 exit 2 ⇒
      > `SKIP_RETURN_CODE 2` ⇒ 显式 **Skipped**，不是静默通过）。
      > `--self-test` 通过（新增 T1 四清单解析 + T3 J1 判别力 3 例突变体）。
- [x] **AC-3** 守卫有**判别力**：删掉 `PDK_CONTRACT_DEPS` 任一项 ⇒ AC-1 的守卫必红；
      回归一个缺失 include ⇒ 必红（禁止「恒绿断言」）。
      > **✅ 达成（2026-12-15）**：`scripts/verify_pdk_contract_face.sh`（ctest `housekeeping_pdk_contract_face`）
      > = ① 正常判据（17/17 必须绿）② **两个突变体必须红**：
      > `--mutate drop-extra`（砍 `PDK_EXTRA_PUBLIC_HEADERS` 第 1 项）与
      > `--mutate drop-header-dep`（砍 `PDK_HEADER_DEPS` 第 1 项）⇒ 实测 rc=1 ✔。
      > `--self-test` 的 T3 另给 J1 的 3 个突变体（未发布的内部头被抓到 / 已发布的不再报 /
      > include/ 下的头不算泄漏）。
- [x] **AC-4** 若选 (c1)：`tool_result` 内联后 `ctest -LE must_realllm` 不降
      （369+ 基线）；若选 (c2)：ADR-0021 的 header-only 承诺**已修订**且新契约写入其 §7.4。
      > **✅ 选 c1（2026-12-15）**：4 个方法（`success`/`error`/`to_json`/`from_json`）+ 2 个
      > ErrorCode↔string 映射**全内联进 `tool_result.h`**（`inline`），**删 `tool_result.cpp`**
      > （CMakeLists 同步）。**为什么 c1 而非 c3**：独立仓是 **INTERFACE（header-only）库**
      > （ADR-0021 P1/P3）⇒ c3（只内联 success/error，把 to_json/from_json 留 .cpp）会把
      > 一个**悬垂链接依赖留在已发布的头里**（消费方一调 `to_json` 就链接失败）。
      > **代价（诚实记录）**：SDK（`hydraforge::runtime`）不再导出这 4 个符号（改为消费方 TU 内的
      > inline 弱符号）⇒ 对**已编译的**二进制是 ABI 变化；本仓 SDK 尚无预编译消费方
      > （AgentForge 从源码重建）⇒ 可接受。
      > **实测**：全量重编通过（`cmake --build build-test` exit 0）⇒
      > `ctest -LE must_realllm` **375/375 PASS**（373 + 2 个新守卫；不降）。
- [x] **AC-5** 两个 `pdk.h` 的分叉被消除或显式化：monorepo `include/agenticdsl/pdk/pdk.h`
      引入 `model_router.h`，独立仓的 `pdk.h` 没有 ⇒ 二者**今天已经是两个不同接口**，
      要么对齐，要么在 README 里写明「standalone 入口是子集」。
      > **✅ 显式化（2026-12-15）**：独立仓 `README.md` 新增「**入口头差异**」段（由
      > `scripts/sync-pdk.sh` 的 `generate_readme` 生成）—— 逐头说明：
      > `pdk.h`（4 子头 vs 3 子头：`model_router.h` 不在 contract 面 ⇒ 不发布）、
      > `agent_macros.h`（monorepo 原版 vs **standalone 改写版**）、`tool_macros.h`/`safe_exec.h`（一致）
      > ⇒ 明确写「**standalone 入口是 monorepo 入口的子集**」+「消费方按 contract 面编程」。
      > 同时 README 的 Repository Structure 更新为**实际发布面**（新增 contract 面 / extra /
      > header deps 的目录清单）+ 加「已发布面的自洽性（守卫）」段指向两个 ctest。

### 实施落点（2026-12-15）

| 文件 | 改了什么 |
|---|---|
| `scripts/sync-pdk.sh` | `PDK_HEADER_DEPS` +4（(b)）；新增 `PDK_EXTRA_PUBLIC_HEADERS`（(a)，5 头）与 `PDK_STANDALONE_ENTRY_HEADERS`（4 头，供守卫的期望集用）；新增 `sync_extra_public_headers()`（挂进 DRY_RUN 与真实同步两条路径）；`generate_readme` 加「入口头差异」+「守卫」两段 |
| `tools/check_pdk_closure.py` | **口径修正**（J1 → 发布面纯净化；J2 → 发布面双向闭包；原 J1 降为诊断 J1′）；`load_sync_lists` 返回 4 清单；新增 `unpublished_internal_headers()`（可单测）+ `--compile-face` / `--mutate`（AC-1 + 判别力）；`main()` 独立仓缺失 ⇒ exit 2；`--self-test` 扩 T1/T3 |
| `src/core/types/tool_result.h` + 删 `.cpp` | (c1) 全内联（header-only）；`CMakeLists.txt` 去 `.cpp` |
| `scripts/verify_pdk_contract_face.sh`（新） | AC-1 + 两个突变体（判别力） |
| `CMakeLists.txt`（根） | 注册 `housekeeping_pdk_contract_face` + `housekeeping_pdk_closure`（`SKIP_RETURN_CODE 2`） |
| 独立仓 `hydraforge-pdk` | 重新 sync（32 头 + README）；见该仓 commit |

## Capabilities

- **从「发布 17 个头」→「发布 17 个可编译的头」**：外部消费者 `find_package(hydraforge_pdk)`
  后 include 任一 contract 头都能编过，而不是撞上 7 个里的某一个。
- **从「靠人记」→「有守卫」**：把头闭包从手写清单变成机械判据（双向），
  新增头/新增依赖时的漂移当场可见。
- PDK 的对外承诺变得**可证伪**：README 说「header-only 独立库」，守卫能验证它到底是不是。

## Impact

- **改动面**：
  `scripts/sync-pdk.sh`（`PDK_HEADER_DEPS` + 可能的头生成逻辑）·
  `tests/test_sync_pdk_contract.sh`（+1 双向判据）·
  `tools/check_pdk_closure.py`（注册 ctest）·
  `include/agenticdsl/pdk/pdk.h` 或独立仓 README（`pdk.h` 分叉）·
  若 (c1)：`src/core/types/tool_result.h`（+ 204 行内联，`tool_result.cpp` 变空或删除）
- **风险**：`tool_result.h` 是**全仓 115 处**位置聚合初始化的依赖头，内联会触发全量重编；
  内联若漏 `inline` 关键字会在多 TU 下 ODR 违规（需 TSan/链接期守卫）。
  ⇒ **建议 (c2) 之外的变体 (c3)**：保持 `tool_result.cpp`，但让 PDK 的
  `itool_registry.h` 等**只在需要实现时**才依赖它（把 `success`/`error` 改成
  `constexpr`/header-inline 的薄壳，序列化仍留 `.cpp`）—— 代价最小且不动 ABI。
- **估时**：**(a)+(b) 约 2h**（纯清单 + 复制）；**(d) 约 2h**（守卫 + 突变体）；
  **(c) 需先定 c1/c2/c3 约 0.5h 决策 + 2~4h 实施**。合计 **约 1 人日**。
- **依赖**：无。与 D1 SDK 包（`9c6692d3`）无关；与 pi 对齐无关。
  ⚠️ 但 `#52/#53` 的扩展面若将来要经 PDK 分发，本提案是前置。

## 附：为什么把「43 个头缺失」与「7 个头编不过」分开记

`tools/check_pdk_closure.py` 的 J2 报「期望 66 / 实有 23，缺 43」——那 43 个里包含
`agent_loops/*`（6）与 `cross_cutting/*`（8）等**废弃面/内部面**。把它们全发既不必要
也会扩大公共 ABI。本提案只针对**已承诺发布的 17 个 contract 头**的**自洽性**；
J2 的「43 缺」由 (d) 的双向守卫**收敛为显式清单**（该发/不该发各有依据），
而不是一次性全发。
