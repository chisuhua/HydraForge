# Proposal — PDK 独立仓同步（发布面与源码一致）

## Why

`src/common/policy/execution_policy.h` 在 `scripts/sync-pdk.sh` 的 **`PDK_HEADER_DEPS`**
（**不是** `PDK_CONTRACT_DEPS`）里 ⇒ 它**会被同步**到独立仓
`/workspace/main/hydraforge-pdk/include/common/policy/execution_policy.h`。

2026-12-08 上一轮给 `ToolMetadata::category` 加了 fail-safe 默认
（`= ToolCategory::Execute`，ADR-0092 D6 的 MUST）⇒ **已发布副本仍是旧版**（实测 diff 确认）。

- **影响**：PDK 插件作者拿到的 `ToolMetadata` 语义与主仓不一致 ——
  未初始化的 `category` 在主仓是 `Execute`、在独立仓是**未定义值**。
  ⇒ 这正是 ADR-0092 D6 要消灭的那种「读未定义内存做安全判定」。
- **判定**：不阻塞主仓，但属于「**发布面与源码不一致**」。

## What Changes

1. 跑一次 `PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh`
   ⇒ 把 `PDK_HEADER_DEPS` + `PDK_CONTRACT_DEPS` 的头同步到独立仓并**发布**。
2. **同步前**确认独立仓工作区干净（脚本第 879 行是 `git add -A`
   ⇒ **任何本地改动都会被发布出去**）。
3. 同步后核对：发布副本与主仓**逐字节一致**；独立仓 standalone 构建 + `ctest` + examples 全过。

### 两个依赖列表的区别（别混）

| 列表 | 内容 | 数量 |
|---|---|---|
| `PDK_CONTRACT_DEPS` | 只含 `contract/*.h` | 17 |
| `PDK_HEADER_DEPS` | 含 `common/policy/execution_policy.h` + `tools/schema_generation.h`（**传递依赖**，否则独立仓编译失败） | 2 |

## Acceptance Criteria

- [ ] **AC-1 同步前独立仓干净**：`git -C /workspace/main/hydraforge-pdk status --short` 为空
      ⇒ 否则 `git add -A` 会把无关内容发布出去。
- [ ] **AC-2 同步执行成功**：17/17 contract 头 + `execution_policy.h` 同步完成；
      独立仓产出 commit 且**已 push**（`git push origin main`）。
- [ ] **AC-3 发布副本与主仓一致**：实测 `diff` 发布副本 vs 主仓源文件 = **完全一致**。
- [ ] **AC-4 独立仓自身验证通过**：standalone 构建 + `ctest`（3/3）+ 两个 examples 全过
      ⇒ 证明同步没有破坏独立仓。
- [ ] **AC-5 未夹带无关内容**：本次 commit 只含**预期的那一个**变更文件
      ⇒ 证明 `git add -A` 没扫到脏内容。
- [ ] **AC-6 缺口登记闭环**：`docs/architecture/2026-12-08-pi-alignment-gap-review.md` §3.1
      标注「已同步关闭」+ 记录实测证据。

## Out of Scope

- **PDK 独立仓的其它治理**（双仓同步脚本本身、tag 发布、`hydraforge-pdk` 的 README 策略）——
  本 change 只做「把这一次的发布面缺口清掉」。
- **本仓 `PDK_CONTRACT_DEPS` 列表的增删** —— 不动。
