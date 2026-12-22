# loop-runtime-execution-scope Specification

## Purpose
TBD - created by archiving change loop-runtime-execution-scope-e1. Update Purpose after archive.

## Requirements

### Requirement: run 级执行作用域 MUST 是 provider 的唯一权威

每次 chat() 创建的根 run scope MUST 持有本次 run 的 provider 解析结果；scope 命中时 scope 为唯一权威，MUST NOT 依赖 thread_local tls_parent_provider；仅注册 L3 ITurnProvider 时 meta-loop MUST 返回 ProviderNotConfigured 原文而非 Unknown

#### Scenario: scope 命中时不得回退 TLS

- **WHEN** 同一 run 同时设置 TLS provider 与 scope provider 后发起子引擎调用
- **THEN** 请求 MUST 走 scope provider，MUST NOT 走 TLS provider

### Requirement: 取消域 MUST 贯通到工具执行、调度器、子引擎与并行 worker

根 run scope 的取消域 MUST 传播到工具执行、调度器节点、子引擎与并行 worker；取消或异常结束后 CancellationRegistry 活跃条目数 MUST 归零；取消为协作式，MUST NOT 承诺强杀不配合的 provider

#### Scenario: 外部取消与 request_stop() 都能取消在途子调用

- **WHEN** provider 调用、工具执行、generate_subgraph 生成中或并行 worker 中在途时触发外部 stop_token 或 request_stop()
- **THEN** ChatResult.success MUST 为 false 且 harness.run.error 的 error_code MUST 为 Cancelled，且取消结束后注册项 MUST 为 0

### Requirement: provider 错误码 MUST 无损穿过失败信封、tool message 与事件/审计

失败信封的权威 wire code MUST 为 meta.error_code；tool message、tool.execution.end 与 tool.audit.completed MUST 携带同一 wire code，MUST NOT 降级为 Unknown，MUST NOT 新增 ErrorCode 枚举值以表达扩展码

#### Scenario: ProviderNotConfigured 原文保留

- **WHEN** meta-loop 因未配置 provider 失败后检查 tool message、tool.execution.end 与 tool.audit.completed 的 error_code
- **THEN** 三处 MUST 均为 ProviderNotConfigured

### Requirement: 旧契约 MUST 保持兼容且回滚 MUST NOT 依赖 TLS 权威

set_llm_provider 与 set_provider 的旧签名 MUST 保持可用；loop/meta_loop 的入参 schema MUST 保持 prompt 与 context 不变；回滚路径 MUST NOT 退回 TLS 权威路径；ADR-0094 的旧断言 MUST 改写而非删除

#### Scenario: 旧签名与旧入参 schema 不破

- **WHEN** 既有调用方不改动而重新编译并运行既有测试
- **THEN** 既有测试 MUST 全部通过，且 loop/meta_loop 的 input_schema MUST 仍只声明 prompt 与 context
