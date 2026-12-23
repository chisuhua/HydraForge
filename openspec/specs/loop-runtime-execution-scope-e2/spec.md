# loop-runtime-execution-scope-e2 Specification

## Purpose
TBD - created by archiving change loop-runtime-execution-scope-e2. Update Purpose after archive.

## Requirements

### Requirement: 每次 `chat()` 的 run MUST 只有一个权威用量账本

harness / ChatResult / CostTracker / ToolUsage 聚合 / 事件 MUST 是该账本的**只读投影**，MUST NOT 互相相加作为总用量

#### Scenario: 一次真实 provider 响应 MUST 只提交一次扣费，重复投递 usage MUST NOT 改变账本

- **WHEN** 用量维度 MUST 逐项标注精度（exact / estimated / unavailable / not_applicable），MUST NOT 以 0 伪装不可用
- **THEN** 父子预算 MUST 走「准入 + 结算」两阶段，并发分支 MUST 原子预留
