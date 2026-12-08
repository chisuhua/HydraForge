# Tasks — PDK 独立仓同步

## Phase 1 — 前置（发布前的必要条件）

- [x] **T1.1** 确认独立仓路径 = `/workspace/main/hydraforge-pdk`（**不是** `/tmp` 那个）
- [x] **T1.2** **确认独立仓工作区干净**（`git -C … status --short` 为空）
      ⇒ 否则 `git add -A` 会把无关内容发布出去
- [x] **T1.3** 确认 `execution_policy.h` 在 `PDK_HEADER_DEPS`（**不是** `PDK_CONTRACT_DEPS`）
- [x] **T1.4** 实测发布副本 vs 主仓的 diff（确认缺口真实存在）

## Phase 2 — 同步

- [x] **T2.1** `PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh`
- [x] **T2.2** 核对同步输出：17/17 contract 头 + `execution_policy.h`
- [x] **T2.3** 核对 commit 只含**预期的那一个**变更文件（AC-5）
- [x] **T2.4** 核对已 push（`git push origin main`）

## Phase 3 — 验证

- [x] **T3.1** `diff` 发布副本 vs 主仓源文件 ⇒ **完全一致**（AC-3）
- [x] **T3.2** 独立仓 standalone 构建 + `ctest`（3/3）+ examples 全过（AC-4）
- [x] **T3.3** 独立仓工作区同步后仍然干净

## Phase 4 — 收口

- [x] **T4.1** `docs/architecture/2026-12-08-pi-alignment-gap-review.md` §3.1 ⇒ 标注「已同步关闭」+ 记录实测
- [x] **T4.2** 门禁：本 change **不改生产代码** ⇒ 跑 `adr_lint` + `docs_drift_audit` +
      `gen-improvement-index --check` + `openspec validate --strict`
- [x] **T4.3** 归档（`git mv` 单目录 + `git add -f`）+ commit（`[Reverse Indicator]` 五字段）
- [x] **T4.4** push 前问用户

## 执行记录

> 填实测数据，不填「应该通过」。

### Phase 1 — 前置（实测）

| 项 | 实测 |
|---|---|
| 独立仓路径 | `/workspace/main/hydraforge-pdk`（`git remote -v` ⇒ `git@github.com:chisuhua/hydraforge-pdk.git`，分支 `main`） |
| **同步前工作区干净**（AC-1） | `git -C /workspace/main/hydraforge-pdk status --short` = **空**（`git status` 全文 = `nothing to commit, working tree clean`；`On branch main / Your branch is up to date with 'origin/main'`） |
| 依赖列表归属（AC-1 相关） | `scripts/sync-pdk.sh:49-52` 的 `PDK_HEADER_DEPS` 含 `src/common/policy/execution_policy.h\|include/common/policy/execution_policy.h` ⇒ **不是** `PDK_CONTRACT_DEPS` |
| 缺口真实存在（AC-3 前置） | 实测 `diff` 发布副本 vs 主仓 ⇒ **有差异**：发布副本是 `ToolCategory category;`，主仓是 `ToolCategory category = ToolCategory::Execute;` + 3 行 fail-safe 注释 |

### Phase 2 — 同步（实测）

`PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh` ⇒

| 项 | 实测 |
|---|---|
| contract 头（AC-2） | **17/17** 同步完成（`ilogger.h` … `model_catalog.h` / `iextension_registry.h`） |
| 独立仓自有内容 | `extra_tests/` 与 `examples/` 均**保留**（脚本按存在性保留，未覆盖） |
| commit（AC-5） | `e88e402` `feat(pdk): sync v0.1.0 from HydraForge monorepo` ⇒ **1 file changed, 4 insertions(+), 1 deletion(-)** ⇒ **只有 `include/common/policy/execution_policy.h`** ⇒ 没有把无关内容发布出去 |
| push（AC-2） | `To github.com:chisuhua/hydraforge-pdk.git` / `5fe116e..e88e402  main -> main` ⇒ **已发布** |

### Phase 3 — 验证（实测）

| 项 | 实测 |
|---|---|
| **发布副本 == 主仓**（AC-3） | `diff /workspace/main/hydraforge-pdk/include/common/policy/execution_policy.h src/common/policy/execution_policy.h` = **无输出** ⇒ **逐字节一致** |
| 独立仓 standalone 构建（AC-4） | ✅（脚本内建验证步骤） |
| 独立仓 `ctest`（AC-4） | **3/3 通过，31 断言**（`test_tool_metadata_standalone` 等） |
| 独立仓 examples（AC-4） | ✅ `model_catalog_demo`（thinking level 四档输出正常）+ `pdk_tool_demo`（`demo_echo` / `safe_exec` 正常） |
| 独立仓工作区同步后（AC-5） | `git status --short` = **空**（干净） |

### Phase 4 — 收口

- `docs/architecture/2026-12-08-pi-alignment-gap-review.md` §3.1 ⇒ 标注「已同步关闭」+ 记录实测证据。
- 门禁：本 change **不改生产代码** ⇒
  `adr_lint` ✓ / `docs_drift_audit` 0 DRIFT 0 WARNING / `gen-improvement-index --check` ✓（101 份）/
  `openspec validate --strict` valid。
- 覆盖率口径**不动**（as-built §三.2 保持 `65.5/81 = 80.9%` / O1 60）。
