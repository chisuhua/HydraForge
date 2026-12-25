# loop-subengine-policy-audit-v2-v4-closure — ABI / 发布面判定

- **change**: `loop-subengine-policy-audit-v2-v4-closure`（ADR-0097 V2/V3/V4 收口；AC-3）
- **基线**: `7188e81e`（E3.5 P0/P1 产物 commit；实施基点）
- **判定**: **breaking**（发布面 `ToolCallContext` 追加 `subengine_audit_sink` 成员 ⇒ `sizeof` 变；源码兼容）
- **方法**: `git diff <base> -- <发布面头清单>` + 人工核对符号/布局变更（独立仓重建不在本 change 范围）

## 1. 发布面清单核对

`scripts/sync-pdk.sh` 的发布面头清单（`PDK_HEADER_DEPS` / `PDK_EXTRA_PUBLIC_HEADERS` /
`PDK_CONTRACT_DEPS`）**未改动**：`git diff 7188e81e -- scripts/sync-pdk.sh` 为空。

## 2. 实际触碰的发布面头（`7188e81e` → 工作树）

| 文件 | 状态 | 改动性质 |
|---|---|---|
| `src/common/policy/execution_policy.h`（`PDK_HEADER_DEPS` ⇒ 独立仓 `include/common/policy/execution_policy.h`） | 发布面 | **additive 成员**：`ToolCallContext` 末尾追加 `std::shared_ptr<IAuditSink> subengine_audit_sink;` + 前置声明 `class IAuditSink;`（不新增 include）。**未修改**既有成员 / 既有函数签名 / 枚举值。 |

其余改动全部位于内部源/测试：`pdk/loop_agent/src/pdk_entry.cpp`（插件实现）、
`src/modules/executor/node_executor.{h,cpp}`（内部头）、`tests/**`、`examples/**`。

## 3. 布局 / ABI 分析（如实）

- `ToolCallContext` 追加 1 个 `std::shared_ptr` 成员（16 字节）⇒ **`sizeof(ToolCallContext)` 变大** ⇒
  对**以该头编译的既有二进制**（PDK 消费者）为 **binary ABI breaking**（按值/按引用传该 struct 的
  调用边界会错位）。**源码兼容**：既有源码不改即可重编；新增成员有默认值（空）。
- `IAuditSink` 仅**前置声明**（定义在内部头 `src/common/policy/subengine_contract.h`，不进发布面）
  ⇒ 发布面无新增头 / 无新增符号依赖（`std::shared_ptr<T>` 允许不完整类型）。
- 不改变任何既有枚举值 / `ToolResult` 布局 / 既有函数签名。
- 为什么必须触碰发布面：父侧（工具调用方）要能按 invocation 提供一个可读的审计 sink，
  唯一 per-call 通道就是 `ToolCallContext`（其余通道为空 / 受限，见 design.md D2）。
  **不粉饰为 compatible。**

## 4. 结论

**breaking**（发布面 struct 追加成员）。`tests/test_sync_pdk_contract.sh` 清单口径不变（无新增发布头 ⇒ 仍 PASS）；
独立仓重建 / 发布不在本 change 范围（需用户确认同步时机，见 handoff governance_tasks）。

## 5. 证据

- `git diff 7188e81e -- scripts/sync-pdk.sh` ⇒ 空
- `git diff 7188e81e -- src/common/policy/execution_policy.h` ⇒ 仅 +2 处（前置声明 + 成员）
- `bash tests/test_sync_pdk_contract.sh` ⇒ 结果见验收报告
