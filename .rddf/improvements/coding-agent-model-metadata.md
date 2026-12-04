# coding-agent-model-metadata

**优先级**: 🟢 P2 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §F (44-51)
**阶段**: pi-alignment P2（2.0 切片）+ P4（4.2） | **分类**: llm-runtime | **类型**: feature
**主题**: 模型目录（contextWindow/价格/模态）+ thinking level + 虚拟模型路由
**Baseline items**: #13 #45 #46 #47 #48 #50（#49 不采用；#51 前移到路线图 2.0 最小模型目录）

## Status: ✅ SHIPPED (2026-12-05)

**Ship evidence（2026-12-05，Pi 对齐 Phase 4.2）**：change
`openspec/changes/2026-12-04-phase4-model-metadata-routing/`（归档 `archive/2026-12-05-phase4-model-metadata-routing/`）。
六条 baseline 条目 **#13 #45 #46 #47 #48 #50** 全部 ❌/🟡 → ✅（as-built §三.2）。
守卫：`tests/test_model_catalog`（23 例 / 126 断言）+ `tests/test_model_thinking_level`（7 例 / 51 断言）+
`tests/test_model_virtual_routing`（20 例 / 89 断言）+ `tests/test_multimodal_input`（5 例 / 27 断言）+
`examples/pdk_chat_demo/tests/test_model_physical_observability`（6 例 / 43 断言）+
`examples/pdk_chat_demo/tests/test_tool_model_router`（3 例 / 9 断言）。
**显式降级/边界**：图片**只校验不缩放**（4.5 MiB 解码字节上限 ⇒ 超限可读拒绝，不重编码）；
thinking 只 4 档（不含 Pi 的 `max`）；`reason` 只 `user`/`direct`；
L1→L3 依赖漂移（`routing_provider.h`）需 architect 裁定下沉 contract。

**Ship evidence**（2026-12-01，Pi 对齐 Phase 2.0）：

- ✅ **第 1 项「模型目录」的最小切片**（`contextWindow` / `maxOutput` / 输入模态 / 价格 + 取值来源）：
  `include/agenticdsl/contract/model_catalog.h`（header-only，L3）+ `src/common/llm/model_catalog_adapter.{h,cpp}`
  + `src/core/context_compactor.{h,cpp}` 的 model-id 构造路径 + `cloud_adapter` 的 4096 占位值修正。
  守卫 `tests/test_model_catalog.cpp`（13 例 / 50 assertions）。
  归档 `openspec/changes/archive/2026-12-01-model-catalog-minimal/`。
  **AC-1 已覆盖**（两个不同 `contextWindow` 的模型 ⇒ 两个不同压缩阈值）。
- ⏸ **第 2–6 项**（thinking level / 采样覆盖 / 虚拟路由 / 实际物理模型记录 / 多模态请求构造）
  仍归 **Phase 4（4.2）**，当前无工作项 —— 因此本提案整体为 🟡 而非 ✅。

## Why

- 压缩阈值需要 `contextWindow`，但现在没有模型元数据（`contextTokens` 无从计算）。
- 无 thinking level：reasoning 模型的「思考预算」不可控；只能用「换模型名」规避（`test_helpers/real_llm_env.h:111,128`）。
- `pdk/model_router` 有 4 种策略，但不是请求级路由，无 state / reason，选择与派发不分。
- 无输入模态声明：`ModelCapability::Vision` 只是标签，请求体从不带图。

## What Changes

1. 模型目录：`id / provider / contextWindow / maxOutput / input(modalities) / pricing / thinkingLevels`；本地 JSON + 可选远程刷新。
2. thinking level 一等公民：`off / low / medium / high`（按模型裁剪），映射到 provider 原生参数（OpenAI `reasoningEffort` / Anthropic `thinkingBudgetTokens` / Google `thinking.budgetTokens`）。
3. 按级别采样覆盖（模型默认 → 级别覆盖 → 请求覆盖）。
4. 虚拟模型路由：选择（虚拟模型+虚拟级别）→ 派发（物理模型+物理级别）；记录 `reason`（user/continuation/retry/direct）与 `state`（随分支保存）。
5. assistant 消息记录**实际物理模型**；压缩阈值按物理模型计算。
6. 多模态输入：`input` 含 `image` 时构造图片 content block；尺寸/字节上限（默认 2000×2000 / 4.5MiB）。

## Acceptance Criteria

- [x] 两个模型（不同 contextWindow）下，压缩阈值按各自窗口计算。
      > 2026-12-01 ship（2.0 切片）：`model_catalog.h` + `compaction_threshold_tokens()`；守卫 `test_model_catalog`。
- [x] 设置 thinking level=high 后，provider 请求体含对应字段（Recording Provider 断言）。
      > 2026-12-05 ship：`test_model_thinking_level` 的 Recording Provider 用例断言请求体含
      > `reasoning_effort`；裁剪两态（支持集合不含 / 未收录）走 fail-fast 可读错误。
- [x] 虚拟模型路由：同一请求的 `model_change` 记录选择，assistant 记录派发；`state` 跨请求保持。
      > 2026-12-05 ship（原 🟡 三点全部闭合）：① `RoutingProvider` + `RoutingOutcome{virtual_model,
      > physical_model, reason, state}`（`src/common/llm/routing_provider.{h,cpp}`，接在
      > `engine.decorate_provider` 末尾 ⇒ 两处装配点都覆盖）；② assistant 消息记**实际物理模型**
      > （五跳 + 折叠路径重建的那条）；③ 「物理模型」成为一等概念（usage entry `physical_model` +
      > `model.response` 载荷 additive + 压缩阈值按它计算）。
      > 「state 跨请求保持」= 路由结果写进 usage entry 的 `meta.routing`，与 `model_change` 同属
      > 会话**分支链**的 append-only entry。⚠️ **未**单独构造「换枝后可见」场景断言。
- [x] 图片输入：mock provider 收到 image content block。
      > 2026-12-05 ship：`test_multimodal_input`（5 例 / 27 断言）—— OpenAI `content: [...]` 形态 +
      > `data:` URL 解码字节上限 + 远程 URL 豁免 + 本地 adapter 可读拒绝 + 无块逐字节不变。
      > ⚠️ **「超出上限自动压缩」降级为「可读拒绝」**（design D6：无图像解码依赖 ⇒ 不做重编码；
      > 建议用户本地缩放后重试）。
- [x] 既有 8 个 provider 测试不回归。
      > 2026-12-05 实测：core `ctest -LE must_realllm` **314/314**、examples **46/46**、
      > `adr_lint` ✓、`docs_drift_audit` **0 DRIFT / 0 WARNING**。

## Capabilities

- 压缩可计算；reasoning 可控；路由可解释；多模态可用。

## Impact

- **改动面**：`src/common/llm/*`（请求/目录）、`pdk/model_router`、`pdk/chat_session`（元数据注入）。
- **风险**：模型目录数据源（pi.dev 式远程）不可用；先做静态目录 + 手填。
- **估时**：6 天。
- **依赖**：无（反向：**路线图 2.0 是压缩的前置**）。本提案拆两段：`contextWindow`/`maxOutput`/价格在 **Phase 2.0** 交付给压缩用；Phase 4 只做 thinking level / 路由 / 多模态。
