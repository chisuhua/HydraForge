# loop-runtime-execution-scope-e1-5 Specification

## Purpose
TBD - created by archiving change loop-runtime-execution-scope-e1-5. Update Purpose after archive.

## Requirements

### Requirement: run 级执行作用域 MUST 是 provider 的**唯一**权威，在**所有可达子引擎路径**上成立

scope 命中时 provider 取值唯一来源 = run scope resolver，MUST NOT 回退 TLS 权威路径

#### Scenario: 取消域 MUST 贯通到工具执行、调度器、子引擎、并行 worker 与 **DSL fork 分支内的 tool_call/dsl_call**

- **WHEN** 取消或异常结束后 CancellationRegistry 活跃条目数 MUST 归零
- **THEN** provider 生命周期 MUST 由宿主明确持有，MUST NOT 出现悬垂
