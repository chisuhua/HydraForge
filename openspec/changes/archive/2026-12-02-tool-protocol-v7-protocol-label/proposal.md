# 提案 — ADR-0091 §二.7.3：V7 协议标注键（`meta["protocol"]`）

## Why

ADR-0091 §二.7.3（作者裁决 Q3-A）已把标注键写死，但**全仓零命中** ⇒ 消费者无法回答
「这条工具结果是从哪条协议来的」。后果：

- native 与 free_text 两条路径的结果**不可区分** ⇒ 线上问题归因不了；
- 「provider 支持但调用失败 ⇒ **不得**降级为 free_text」（§二.4）这条禁令**不可观测**；
- 阶段 F 与阶段 A 的 `protocol` 取值若混用，无法事后分辨。

metis 命中的实施风险：**「本地拒绝」有两份物理代码**（执行回路的 `local_reject` 与
Coordinator 的拒绝分支）⇒ 「收尾处统一打标」必须落在**唯一**的位置，否则会漏标或重标
（重标会覆盖 `protocol` 值）。

## What Changes

1. **打标位置 = 执行回路收尾处**（ADR-0091 §二.7.3 明文）：`execute_tool_calls` 在
   「backend 返回后、截断前」统一打标 ⇒ **成功 / 失败 / 本地拒绝（hidden、审批拒绝、未注册）全覆盖**。
   只打一次（收尾处）⇒ 天然规避「重标覆盖」。
2. **键与值域**：`ToolResult.meta["protocol"]`，值域 `{"native_tool_call", "free_text"}`（二选一，不得混用）。
3. **键缺席语义**：回路之外产生的 `ToolResult`（DSL / `loop_agent` 路径）**不带**该键 ⇒
   消费者读作「**不适用**」，**不是** native。
4. **阶段 F**：按 ADR §三「阶段 F 的退出条件 = 阶段 A 落地」，F 的序列化分支**从未实现**
   ⇒ `protocol_stage` 键全仓零命中（两键互斥天然成立）⇒ 判据记为**不适用**并留证。
5. **不得降级**的可观测形式：自由文本解析器带调用计数（`free_text_parse_count()`），
   原生路径**不得**触碰它 ⇒ 「provider 支持但调用失败」时错误照上报、解析器未被调用。

## Acceptance

- [x] native 路径下**所有**经执行回路的 `ToolResult`（成功 / 未注册 / 审批拒绝 / hidden）
      `meta["protocol"] == "native_tool_call"`。
- [x] free_text 路径 `meta["protocol"] == "free_text"`。
- [x] 回路之外的结果**不含** `protocol` 键。
- [x] 阶段 F 不适用：无结果含 `protocol_stage`（F 从未实现）。
- [x] capability=true + provider 返回 `InvalidRequest` ⇒ 错误照上报，
      自由文本解析器**调用计数不变**。
- [x] 标注不覆盖既有 `meta` 字段（`error_code` 等仍在）。
- [x] 全量 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter` 不降；
      examples 树 `ctest -LE must_realllm` 不降。

## Capabilities

- agent-runtime：工具结果可按协议归因（native / free_text / 不适用）。
- 公开 API：`execute_tool_calls` 新增**末尾带默认值**的参数 ⇒ 既有调用点零修改。
- 事件面：无新增事件（标注在结果 meta 内，不进事件 payload）。

## Impact

- 受影响文件：`include/agenticdsl/tools/tool_call_executor.h`（枚举 + 参数 + 打标）、
  `pdk/chat_session/src/agent_harness.cpp`（传协议）、`include/agenticdsl/tools/free_text_tool_call.h`
  与 `src/common/tools/free_text_tool_call.cpp`（解析器调用计数）。
- 关联 ADR：ADR-0091 §二.4 / §二.7.3 / §五 V7；ADR-0091 §三（阶段 F 退出条件）。
