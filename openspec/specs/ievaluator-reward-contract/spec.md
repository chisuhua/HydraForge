# ievaluator-reward-contract Specification

## Purpose
TBD - created by archiving change 2026-08-26-ship-ievaluator-reward-contract. Update Purpose after archive.
## Requirements
### Requirement: IEvaluator 是评估执行的抽象接口

The IEvaluator MUST provide a pure virtual interface for evaluating a single execution trace, returning a scalar reward signal in `[-1.0, 1.0]` or a three-valued Verdict.

#### Scenario: 评估 happy path

- **GIVEN** 一个 ExecutionTrace（包含 final_result.ok + trace_id）
- **AND** 一个 IEvaluator 子类（TaskSuccessEvaluator V1 实现）
- **WHEN** 调用 `evaluator->evaluate(trace)`
- **THEN** 返回 RewardSignal.quality ∈ {Excellent, Acceptable, Poor}
- **AND** RewardSignal.scalar ∈ [-1.0, 1.0]

#### Scenario: 比较两个轨迹

- **GIVEN** 两个 ExecutionTrace（a 与 b）
- **AND** 一个 IEvaluator 子类
- **WHEN** 调用 `evaluator->compare(a, b)`
- **THEN** 返回 +1（a 更好）, -1（b 更好）, 或 0（平局）

#### Scenario: 评估器不修改输入 trace

- **GIVEN** 一个 ExecutionTrace
- **WHEN** 调用 `evaluator->evaluate(trace)` 多次
- **THEN** trace 内容保持不变（评估 side-effect-free，per ADR-0083 §不变量 4）

#### Scenario: 评估器线程安全

- **GIVEN** 一个 IEvaluator 子类实例
- **WHEN** 多个线程并发调用 `evaluate()`
- **THEN** 无数据竞争（评估器无状态或仅 readonly 状态，per ADR-0083 §不变量 3）

### Requirement: V1 TaskSuccessEvaluator 基于 ToolResult.ok 简化实现

The TaskSuccessEvaluator MUST be the V1 default evaluator that maps `ToolResult.ok` to RewardSignal.quality.

#### Scenario: ok=true → Excellent

- **GIVEN** ExecutionTrace.final_result.ok = true
- **WHEN** 调用 `TaskSuccessEvaluator::evaluate(trace)`
- **THEN** 返回 `RewardSignal::excellent(1.0)`

#### Scenario: ok=false → Poor

- **GIVEN** ExecutionTrace.final_result.ok = false
- **WHEN** 调用 `TaskSuccessEvaluator::evaluate(trace)`
- **THEN** 返回 `RewardSignal::poor(1.0)`

### Requirement: Setter 注入而非构造注入

CognitiveWorker 和 DomainWorkerPool 的构造签名 MUST 保持不变。IEvaluator MUST 通过可选 setter 注入。

#### Scenario: setter 注入 evaluator

- **GIVEN** CognitiveWorker 已构造（evaluator=nullptr）
- **WHEN** 调用 `worker.set_evaluator(std::make_shared<TaskSuccessEvaluator>())`
- **THEN** 后续任务完成时调用 evaluate() 并发射 evaluation.result 事件

#### Scenario: null evaluator 不发射事件

- **GIVEN** CognitiveWorker 已构造（evaluator=nullptr）
- **WHEN** 任务完成
- **THEN** 不调用 evaluate()，不发射 evaluation.result 事件（无崩溃）

### Requirement: evaluation.result 事件 schema

evaluation.result 事件 MUST 在 cognitive.task.completed / domain.task.completed 之后发射。

#### Scenario: evaluation.result 事件字段

- **GIVEN** CognitiveWorker 任务完成且已设置 evaluator
- **WHEN** 任务执行完成
- **THEN** 发射 `evaluation.result` 事件，payload 符合以下 schema：

```json
{
  "evaluation_id": "eval_<uuid>",
  "schema_version": "v1",
  "evaluator_type": "TaskSuccessEvaluator",
  "trace_ref": "<trace_id>",
  "quality": "Excellent",
  "scalar": 1.0,
  "confidence": 1.0,
  "evaluation_refs": []
}
```

#### Scenario: evaluation_id 唯一性

- **GIVEN** 每次 evaluate() 调用
- **WHEN** 生成 evaluation_id
- **THEN** 格式为 `eval_<uuid>`，跨调用全局唯一

#### Scenario: scalar 范围验证

- **GIVEN** RewardSignal 构造或工厂方法调用
- **WHEN** scalar 值超出 [-1.0, 1.0] 区间
- **THEN** 抛 `std::out_of_range`

### Requirement: ExecutionTrace 与 TraceRecord 的边界定义

ExecutionTrace MUST 用于评估输入，TraceRecord MUST 用于执行追踪。

#### Scenario: ExecutionTrace 构造

- **GIVEN** 任务完成后的 ToolResult
- **WHEN** CognitiveWorker/DomainWorkerPool 需要评估时
- **THEN** 构造 ExecutionTrace { final_result: ToolResult, trace_id: string }

#### Scenario: ExecutionTrace 不包含 TraceRecord

- **GIVEN** ExecutionTrace
- **THEN** 仅含 final_result（ToolResult）+ trace_id（string）+ 可选 metadata
- **AND** 不直接包含 TraceRecord 数组（TraceRecord 是细粒度节点追踪）

### Requirement: V2 评估器明确 out of scope

The following evaluators SHALL NOT be implemented in this change:

#### Scenario: BehavioralEquivalenceEvaluator V2

- **THEN** BehavioralEquivalenceEvaluator **不**在本 change 实现
- **AND** 留作 OpenSpec follow-up change（提议名: `ship-evaluator-v2-composite`）

#### Scenario: CompositeEvaluator V2

- **THEN** CompositeEvaluator **不**在本 change 实现
- **AND** 留作 OpenSpec follow-up change（提议名: `ship-evaluator-v2-composite`）

---

