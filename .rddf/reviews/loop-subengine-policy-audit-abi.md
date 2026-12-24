# loop-subengine-policy-audit — ABI / 发布面判定

- **change**: `loop-subengine-policy-audit`（ADR-0097 V1–V6 / AC-E3-9）
- **基线**: `1a60761e`（E3 立项 commit；`git rev-parse HEAD` 实施基点 = `85437bf3`）
- **判定**: **compatible**
- **方法**: `git diff <base> -- <发布面头清单>` + 人工核对符号/布局变更 + 独立仓本地重建（`PDK_SYNC_NO_GIT=1`）

## 1. 发布面清单核对

`scripts/sync-pdk.sh` 的发布面头清单（`PDK_HEADER_DEPS` / `PDK_EXTRA_PUBLIC_HEADERS` /
`PDK_CONTRACT_DEPS`）**未改动**：`git diff 1a60761e -- scripts/sync-pdk.sh` 为空。

## 2. 实际触碰的发布面头（`1a60761e` → 工作树）

| 文件 | 状态 | 改动性质 |
|---|---|---|
| `src/core/types/tool_result.h` | 发布面（`PDK_HEADER_DEPS`，同步到独立仓 `include/core/types/tool_result.h`） | **additive**：新增 `enum class DenialReason`、`denial_reason_to_string()`、`map_denial_to_error_code()`（均 header-only inline）。**未修改**既有 `ErrorCode` 枚举值、`ToolResult` 字段/布局、既有函数签名。 |
| `include/agenticdsl/tools/tool_call_executor.h` | **不在**发布面清单（不在 `PDK_HEADER_DEPS` / `PDK_CONTRACT_DEPS` / `PDK_EXTRA_PUBLIC_HEADERS`） | 仅 `execute_one_call` 内部拒绝码折叠改调单点映射函数（inline 函数体，无公开签名变化）。 |

其余改动全部位于内部源/测试与 `pdk/loop_agent/src/pdk_entry.cpp`（PDK 插件实现，非发布头）。

## 3. 符号 / 布局分析

- `ToolResult` 结构体：无新增/删除字段，无对齐或大小变化（diff 未触及 struct 定义）。
- 新增 `DenialReason` 为独立 `enum class`，不改变任何既有类型布局。
- 新增 inline 函数为 header-only，不导出强符号；旧二进制插件不依赖它们仍可链接。
- `ErrorCode` 既有枚举项与值未变。

## 4. 结论

**compatible**（source-compatible & binary-compatible：既有 PDK 消费方无需改动即可继续编译/链接；
新增能力只在重新编译后可见）。

## 5. 证据

- `git diff 1a60761e -- scripts/sync-pdk.sh` ⇒ 空（发布面清单零变更）
- `git diff 1a60761e --name-only -- include/agenticdsl src/core/types/tool_result.h src/common/policy/execution_policy.h src/common/llm/llm_tool.h src/common/llm/llm_types.h src/common/llm/llm_config.h src/common/llm/turn_provider_adapter.h`
  ⇒ 仅 `include/agenticdsl/tools/tool_call_executor.h` 与 `src/core/types/tool_result.h`
- `git diff 1a60761e -- src/core/types/tool_result.h` ⇒ 仅 `+68` 行 additive（`@@ -214,6 +214,74 @@`），无删除行
- 独立仓本地重建：`PDK_SYNC_NO_GIT=1 PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh` ⇒ **rc=0**；输出 `Standalone build + tests + examples passed`（ctest 3/3 PASS；examples `model_catalog_demo` / `pdk_tool_demo` 通过）；未 commit / 未 push 独立仓。
- 全量验证：`ctest --test-dir build-test -LE must_realllm` ⇒ **396/396 PASS**（`housekeeping_pdk_closure` worktree 下 SKIP）；`bash tests/test_sync_pdk_contract.sh` ⇒ 0 错误。
