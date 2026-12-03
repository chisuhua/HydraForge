# coding-agent-model-metadata

**优先级**: 🟢 P2 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §F (44-51)
**阶段**: pi-alignment P2（2.0 切片）+ P4（4.2） | **分类**: llm-runtime | **类型**: feature
**主题**: 模型目录（contextWindow/价格/模态）+ thinking level + 虚拟模型路由
**Baseline items**: #13 #45 #46 #47 #48 #50（#49 不采用；#51 前移到路线图 2.0 最小模型目录）

## Status: 🟡 PARTIAL（第 1 项切片 ✅ 已 ship 2026-12-01；其余归 Phase 4）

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

- [ ] 两个模型（不同 contextWindow）下，压缩阈值按各自窗口计算。
- [ ] 设置 thinking level=high 后，provider 请求体含对应字段（Recording Provider 断言）。
- [ ] 虚拟模型路由：同一请求的 `model_change` 记录选择，assistant 记录派发；`state` 跨请求保持。
      > **🟡 部分达成（2026-12-03 gap 复审）**：`model_change` entry **已**把 provider+model
      > 持久化进**会话分支**（`src/core/session_manager.cpp:733-739` + 生产写入方
      > `pdk/chat_session/src/chat_session.cpp:1922-1931`）⇒ 「选择随分支保存」这一半已落地
      > （基线 #50 因此由 ❌ 改记 🟡）；**仍缺**：①「虚拟模型 + 选择理由（reason）+ 路由 state」层
      > （`model_router.h:76-77` 的 `route()` 仍是纯选择，**结果在
      > `src/common/llm/orchestration_illm_provider.cpp:34-43` 被显式丢弃**）② assistant 行**不记**模型
      > （`chat_session.cpp:884-890`）③ 无「物理模型」概念（provider 侧别名不可见，基线 #48 仍 🟡）。
- [ ] 图片输入：mock provider 收到 image content block；超出上限自动压缩。
- [ ] 既有 8 个 provider 测试不回归。

## Capabilities

- 压缩可计算；reasoning 可控；路由可解释；多模态可用。

## Impact

- **改动面**：`src/common/llm/*`（请求/目录）、`pdk/model_router`、`pdk/chat_session`（元数据注入）。
- **风险**：模型目录数据源（pi.dev 式远程）不可用；先做静态目录 + 手填。
- **估时**：6 天。
- **依赖**：无（反向：**路线图 2.0 是压缩的前置**）。本提案拆两段：`contextWindow`/`maxOutput`/价格在 **Phase 2.0** 交付给压缩用；Phase 4 只做 thinking level / 路由 / 多模态。
