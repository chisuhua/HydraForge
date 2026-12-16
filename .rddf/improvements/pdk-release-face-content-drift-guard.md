# pdk-release-face-content-drift-guard

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: test
**主题**: check_pdk_closure 只查闭包形状不比对内容：monorepo↔独立仓同名头漂移实测抓不到
**Baseline items**: （无）

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-16；AC-1…AC-5 全兑现 —— 见各条证据）

## Why

**本轮（2026-12-16）实测漂移，而守卫全绿**：

- A1（`coding-agent-harness-token-streaming`）改了 monorepo 的
  `include/agenticdsl/contract/illm_turn.h`（新增 `TurnStreamCallback` +
  `ITurnProvider::generate_stream`）—— 该头在 `PDK_CONTRACT_DEPS`（17 个 contract 头之一，
  `scripts/sync-pdk.sh:105-115` 附近的数组）。
- 独立仓 `hydraforge-pdk` 未重新 sync ⇒ 独立仓的 `illm_turn.h` 是**旧版**（diff 实测）。
- 但 `tools/check_pdk_closure.py`（ctest `housekeeping_pdk_closure`）与
  `verify_pdk_contract_face.sh` 都**没发现**：它们检查的是「发布面集合 / 闭包形状
  （J1 纯净化 + J2 双向闭包）」，**不比对同名头的内容**。
- 靠人工 `diff -rq` 才发现漂移；若不补守卫，下一次「改了 contract 头却没 sync」会继续静默分叉。

> 注：`sync-pdk.sh` 的 contract 头/extra 头/header_deps 是**逐字复制**（`cp`）⇒ 两边内容
> 天然应一致；不一致 = 「忘了 sync」或「独立仓被手改」。

## What Changes

给 `tools/check_pdk_closure.py` 加一条**内容一致性**判据（J3）：

- 对 `sync-pdk.sh` 的**复制型**发布面清单（`PDK_CONTRACT_DEPS` 17 头 +
  `PDK_EXTRA_PUBLIC_HEADERS` 5 头 + `PDK_HEADER_DEPS`（src→include 映射））逐条比较
  monorepo 源文件与独立仓对应路径的**内容哈希**；不一致 ⇒ **exit 1**，并打印
  「monorepo vs 独立仓有差异的文件」+ 提示「跑 scripts/sync-pdk.sh」。
- **生成型**文件（`include/hydraforge/pdk/pdk.h` / 生成的 `agent_macros.h` / `README.md` /
  `CMakeLists.txt`）**不在**内容比较范围（它们由 sync 生成/改写 ⇒ 形态不同，比较会假红）；
  可另列「生成物存在性」判据（已在既有 J1/J2 范围）。
- **独立仓缺失**时仍按既有约定 **exit 2（SKIP）**，不改变 `SKIP_RETURN_CODE 2` 语义。
- 自检（`--self-test`）加一对突变体：改一个头的一个字节 ⇒ 必须红；同步后必须绿。

**明确不做**：
- 不新增第二个「发布真源」（清单仍解析 `scripts/sync-pdk.sh` 的数组，不从别处抄一份）；
- 不把内容比较做成「monorepo 全 include/ 比独立仓」——独立仓只发布子集（会报假缺）。

## Acceptance Criteria

- [x] **AC-1** 内容漂移必红：monorepo 某 contract 头与独立仓同名头不同 ⇒ `check_pdk_closure.py`
      exit 1 并点名文件（突变体 / 负向对照实测）。
      > **✅ 2026-12-16 实测**：把独立仓临时副本的 `illm_turn.h` 末尾加一行注释后 `--pdk-repo` 指向它 ⇒
      > exit 1，输出 `J3 发布面内容一致 …… ❌（检查 30 个逐字复制文件）` + 点名 `illm_turn.h`。
- [x] **AC-2** 当前状态（sync 后）全绿：`housekeeping_pdk_closure` 仍 exit 0；耗时仍 ≤ 2s。
      > **✅ 2026-12-16 实测**：`check_pdk_closure.py` exit 0（J1/J2/J3 全 ✅，J3 检查 **30** 个逐字复制文件）；
      > ctest `housekeeping_pdk_closure` PASS（0.74s 级）。
- [x] **AC-3** 独立仓缺失时仍 exit 2（SKIP），既有语义不变（`verify_pdk_contract_face.sh` 不回归）。
      > **✅ 2026-12-16 核对**：`main()` 的 exit 2 分支未改（`not rep['pdk_repo_present']`）；
      > `--compile-face` 路径未触及。
- [x] **AC-4** 清单从 `scripts/sync-pdk.sh` 的既有数组解析（不硬编码文件数 / 不抄第二份清单）。
      > **✅ 2026-12-16 达成**：`sync_copy_pairs()` 复用 `load_sync_lists()`（`PDK_CONTRACT_DEPS` /
      > `PDK_HEADER_DEPS` / `PDK_EXTRA_PUBLIC_HEADERS` / `PDK_STANDALONE_ENTRY_HEADERS`）；
      > 生成型（`pdk.h` / `agent_macros.h`）列入 `_GENERATED_STANDALONE_ENTRY` 排除。
- [x] **AC-5** `--self-test` 覆盖内容漂移突变体（有判别力）。
      > **✅ 2026-12-16 达成**：自检新增 **T4**（4 断言）：同步后无漂移 · 一字节不同捕到 · standalone 复制型入口头漂移也报 · 生成型 `pdk.h` 不同不算漂移；全部 PASS。

## Capabilities

- 「monorepo 改了发布面头却忘了 sync 独立仓」从**靠人记/人工 diff**变成**门禁变红**。

## Impact

- **改动面**：`tools/check_pdk_closure.py`（+ 自检）。
- **风险**：解析 `sync-pdk.sh` 数组的解析器需稳健（数组跨多行 / 注释行 `#`）；生成型文件须排除（否则假红）。
- **估时**：0.5 天。
- **依赖**：无（当前独立仓已 sync 到 2026-12-16 版本）。
