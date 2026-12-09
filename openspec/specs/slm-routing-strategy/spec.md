# slm-routing-strategy Specification

## Purpose
TBD - created by archiving change 2026-08-24-adr-0061-04-slm-routing. Update Purpose after archive.
## Requirements
### Requirement: SLM 优先选择带 fast/slm tag 的模型

The system MUST prefer models tagged with "fast" or "slm" when routing requests, falling back to non-SLM models only when no SLM candidate satisfies constraints.

#### Scenario: SLM 桶优先返回最便宜

- **GIVEN** candidates = `[{gpt-3.5-turbo, tags: [general, fast]}, {gpt-4, tags: [general, reasoning]}]`
- **AND** required_tags = ["general"]
- **AND** budget_remaining 未设置
- **WHEN** 调用 `SLMModelRouterPolicy::route(ctx, candidates)`
- **THEN** 返回 `"gpt-3.5-turbo"`（SLM 桶中 per_token_cost 最低）

#### Scenario: 无 SLM 候选时 fallback 非 SLM 桶

- **GIVEN** candidates = `[{gpt-4, tags: [general, reasoning]}, {claude-3-opus, tags: [general, reasoning, code]}]`
- **AND** 无 fast/slm tag
- **WHEN** 调用 `route(ctx, candidates)`
- **THEN** 返回 `"gpt-4"`（非 SLM 桶 fallback → per_token_cost 最低）

#### Scenario: required_tags 过滤

- **GIVEN** candidates = `[{gpt-3.5-turbo, tags: [general, fast]}, {gpt-4, tags: [reasoning]}]`
- **AND** required_tags = ["reasoning"]
- **WHEN** 调用 `route(ctx, candidates)`
- **THEN** 返回 `"gpt-4"`（gpt-3.5-turbo 不含 reasoning tag → 排除 → SLM 桶空 → fallback）

#### Scenario: budget_remaining 过滤

- **GIVEN** candidates = `[{gpt-3.5-turbo, tags: [general, fast], per_token_cost: 0.002}, {gpt-4, tags: [general, reasoning], per_token_cost: 0.03}]`
- **AND** budget_remaining = 0.001
- **WHEN** 调用 `route(ctx, candidates)`
- **THEN** 抛 `ModelRoutingError(NoViableModel, "no model satisfies slm/tag/budget constraints")`

#### Scenario: 空 candidates 抛异常

- **GIVEN** candidates 为空
- **WHEN** 调用 `route(ctx, candidates)`
- **THEN** 抛 `ModelRoutingError(NoViableModel)`

### Requirement: 桶内排序按 per_token_cost 升序

The system MUST sort candidates within each bucket (SLM / non-SLM) by `per_token_cost` ascending, returning the cheapest viable model.

#### Scenario: SLM 桶内多候选按 cost 排序

- **GIVEN** SLM candidates = `[{model-A, per_token_cost: 0.005}, {model-B, per_token_cost: 0.001}, {model-C, per_token_cost: 0.003}]`
- **WHEN** 调用 `route(ctx, candidates)`（SLM 桶非空）
- **THEN** 返回 `"model-B"`（SLM 桶内 cost 最低）

### Requirement: Plugin 接口一致性

The SLM router MUST be a SHARED library compatible with the existing `pdk_register_tools` and `pdk_plugin_info` Plugin contract.

#### Scenario: Plugin 元数据符合 PluginInfo V2

- **WHEN** dlopen libhydraforge_model_router_slm.so
- **THEN** 读取 `pdk_plugin_info` 导出符号
- **AND** `name == "hydraforge_model_router_slm"`
- **AND** `abi_version == hydraforge::CURRENT_ABI_VERSION` (= 2)
- **AND** `description == "SLMModelRouter - SLM-first routing (NVIDIA 2025)"`
- **AND** `capabilities 包含 "model_routing"` 和 `"slm"`

#### Scenario: 注册 model_router/slm 工具

- **WHEN** PluginLoader 调用 `pdk_register_tools(registry)`
- **THEN** `registry` 含 `"model_router/slm"` 工具
- **AND** ToolMetadata V2: domain="model_router", category=ReadOnly, approval=yolo only

