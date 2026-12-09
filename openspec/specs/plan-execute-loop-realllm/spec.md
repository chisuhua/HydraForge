# plan-execute-loop-realllm Specification

## Purpose
TBD - created by archiving change plan-execute-loop-realllm. Update Purpose after archive.
## Requirements
### Requirement: plan_phase 真实 LLM 产出可解析 DSL

`PlanExecuteLoop::plan_phase` 真实 deepseek LLM SHALL 产出含 AgenticDSL markdown 的响应, 且 `DSLEngine::continue_with_generated_dsl` SHALL 能成功解析 (不抛异常). 解析成功后 `result.final_context.working["meta"]["plan_appended"]` SHALL 为 `true`.

#### Scenario: PlanExecuteLoop plan_phase produces parseable DSL with real LLM
- GIVEN real deepseek configured
- AND PlanExecuteLoop 构造 (engine + 真实 provider 传入)
- WHEN run("compute 2+3", ctx) 触发 plan_phase
- THEN plan_phase LLM 输出含 AgenticDSL markdown
- AND `DSLEngine::continue_with_generated_dsl(dsl)` 解析成功 (不抛异常)
- AND `result.final_context.working["meta"]["plan_appended"] == true`

### Requirement: verify_phase 真实 LLM 含 "yes"

`PlanExecuteLoop::verify_phase` 真实 deepseek LLM SHALL 响应包含 "yes" (大小写不敏感 substring 匹配), verify_phase SHALL 返回 `true`, loop SHALL 终止成功 (`result.success == true`).

#### Scenario: PlanExecuteLoop verify_phase responds "yes" with real LLM
- GIVEN real deepseek configured
- AND mock pre-fills plan_phase 响应 (合法 DSL, mock 路径)
- AND verify_phase 走真实 LLM
- WHEN run() 触发 verify_phase
- THEN LLM 响应文本经 lowercase + substring 包含 "yes"
- AND verify_phase 返回 true
- AND `result.success == true` (loop 成功完成)

#### Scenario: PlanExecuteLoop verify_phase case-insensitive match
- GIVEN verify_phase LLM 响应可能是 "yes" / "Yes" / "YES" / "Yes, success" 等
- WHEN run() 触发 verify_phase
- THEN 大小写不敏感 substring 匹配覆盖所有常见变体
- AND result.success 反映 verify 判定

### Requirement: end-to-end 真实 LLM 全链路

`PlanExecuteLoop::run` 真实 deepseek SHALL 完成三阶段 (plan → execute → verify) 全链路, 最终 `result.success == true`, `result.message == "PlanExecuteLoop: completed successfully"`. 多次串行 run SHALL 不 panic, `retries_used <= 3`.

#### Scenario: PlanExecuteLoop end-to-end run("compute 2+3") real LLM
- GIVEN real deepseek configured
- AND PlanExecuteLoop 构造 (engine + 真实 provider 传入)
- WHEN run("compute 2+3", ctx) 完整三阶段
- THEN plan_phase 产出可解析 DSL
- AND execute_phase 追加 DSL 到 engine
- AND verify_phase LLM 响应含 "yes"
- AND `result.success == true`, `result.message == "PlanExecuteLoop: completed successfully"`

#### Scenario: End-to-end graceful on LLM flake (鲁棒性)
- GIVEN 真实 LLM 输出不可控 (plan DSL 可能格式瑕疵, verify 可能 "no")
- WHEN 多次 run 串行执行
- THEN 系统不 panic, result.message 有意义
- AND retries_used ≤ 3 (PlanExecuteLoop 上限)

### Requirement: scope 边界修正 (scope 扩展记录)

本 change SHALL 修正 §Scope Boundaries (Out) 与 ship 代码的矛盾: 原 §Scope Boundaries
声明 "❌ 不修改 `plan_execute_loop.h` 生产代码", 但 ship commit `af9df52` 已
修改该文件 (加 2 处 `req.params.model.clear()`). Scope 扩展 SHALL 反映实际 ship
行为 — Wave 2 实施时发现 Wave 1 #1 Oracle 独立审查 (ses_f7f5ef175ffeGKhxXLfBJjzLVX)
遗漏了 `plan_execute_loop.h:208/254` 2 个潜伏面, 立即扩展 scope 补 clear()
(per AGENTS.md 模式 #1). 拆独立 change 反而会让测试先对着已知坏路径写.

**修正后的 scope 边界**:

#### Scenario: 2 站点 model 遮蔽 SHALL be fixed in this change
- GIVEN plan_execute_loop.h:208 (plan_phase) + :254 (verify_phase) 是 Oracle
  漏掉的 LLMParams 默认遮蔽潜伏面
- WHEN 本 change 实施
- THEN 加 `req.params.model.clear()` + AGENTS.md 模式 #1 "NOT redundant" 注释
- AND 现有 spec.md §Scope 边界 (Out) 的 "❌ 不修改 PlanExecuteLoop production code"
  SHALL 被本 requirement 覆盖 (scope 扩展决策已记录)

#### Scenario: verify_phase 判定逻辑 ("yes" substring) SHALL NOT be changed
- 理由: 现有契约保持稳定, 大小写不敏感 substring 是 ship 契约
- AND prompt 设计改进属 prompt-engineering follow-up, 不在本 change

#### Scenario: Token passthrough SHALL NOT be in this change
- 理由: plan_phase / verify_phase 已正确传 `token` 参数 (line 217/268)
- AND 多线程 stop_token 透传断裂属独立 fix-up changes

#### Scenario: Multi-thread PlanExecuteLoop SHALL NOT be in this change
- 理由: PlanExecuteLoop 单线程 run(), 多线程 risk 不适用
- AND 即使 SerializingDecorator 启用, 不影响此 change (单线程 path)

