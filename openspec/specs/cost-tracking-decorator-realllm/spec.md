# cost-tracking-decorator-realllm Specification

## Purpose
TBD - created by archiving change cost-tracking-decorator-realllm. Update Purpose after archive.
## Requirements
### Requirement: decorated generate 真实 LLM SHALL charge budget on success

`CostTrackingDecorator::decorate_generate` SHALL 在真实 deepseek LLM 成功返回时触发 `budget_->record_llm_call(total_tokens, req.params.model)` 调用 (call_count=1, last_tokens > 0), 验证 cost 扣费链路真实工作.

#### Scenario: CostTrackingDecorator real LLM charge success
- GIVEN real deepseek configured
- AND CostTrackingDecorator 构造 (2 参 ctor: provider + MockBudget, 模型名经 req.params.model 透传)
- WHEN `decorator.generate(req, {})` 返回 success (含 prompt_tokens + completion_tokens)
- THEN `MockBudget.call_count == 1`
- AND `MockBudget.last_tokens > 0`
- AND `MockBudget.last_tokens <= 2000` (经验上限, 防 100-token → 100k token bug)
- AND `MockBudget.last_model` 透传自 req.params.model

### Requirement: 100-token prompt 真实 LLM 计费 SHALL equal prompt + completion tokens

`CostTrackingDecorator::decorate_generate` SHALL 在真实 deepseek LLM 成功返回时传递 `prompt_tokens + completion_tokens` 之和至 `MockBudget.last_tokens` (exact match, 非近似), 验证 token 计数路径无 off-by-one / 重计 / 漏计 bug.

#### Scenario: 100-token prompt real LLM charge exact match
- GIVEN real deepseek configured
- AND prompt 为 100 char (真实 LLM 自行估算 token 数)
- WHEN `decorator.generate(req, {})` 返回 success
- THEN `MockBudget.call_count == 1`
- AND `MockBudget.last_tokens == result.value().prompt_tokens + result.value().completion_tokens` (exact match)
- AND `MockBudget.last_tokens > 0` (sanity: 真实 LLM 必有 token)

### Requirement: streaming 路径 TrackingStream 析构兜底 SHALL charge budget

`CostTrackingDecorator::decorate_generate_stream` 返回的 `TrackingStream` SHALL 在析构时 (poll 完至少 1 chunk 后 unique_ptr 离开 scope) 触发 `budget_->record_llm_call(req.params.max_tokens, model_name_)`, 兜底保证 budget 无遗漏.

#### Scenario: CostTrackingDecorator streaming real LLM destructor fallback
- GIVEN real deepseek configured
- AND req.params.max_tokens = 2048 (LLMConfig 默认值, 自文档化)
- AND 模拟调用方 poll 至少 1 chunk 后 unique_ptr 析构
- WHEN `stream` 析构触发 `TrackingStream::~TrackingStream`
- THEN `MockBudget.call_count == 1`
- AND `MockBudget.last_tokens == req.params.max_tokens` (= 2048, 析构兜底确定性)
- AND `stream != nullptr` 验证 CloudLLMAdapter generate_stream 契约 (永不返回 nullptr)

### Requirement: scope 边界 (Out of Scope)

本 change SHALL NOT 修改 `cost_tracking_decorator.cpp` 生产代码或 `IBudgetController` 接口; 下列 SHALL 明确排除在 scope 外.

#### Scenario: cost_tracking_decorator.cpp 生产代码 SHALL NOT be changed
- 理由: cost 打点逻辑稳定契约 (REQ-IPD-002 Sprint 5 ship), 不修改
- AND max_tokens_estimate_ 兜底机制已 ship, 不调整
- AND prompt vs completion 分别计费属 IBudgetController 内部, 不在本 change

#### Scenario: Multi-thread CostTrackingDecorator SHALL NOT be in this change
- 理由: Phase D 单线程, CostTrackingDecorator::decorate_generate 自身无并发
- AND 多 worker 并发 cost 验证属 Wave 3 Phase G (ContextCompactor) scope

#### Scenario: IBudgetController 接口扩展 SHALL NOT be in this change
- 理由: MockBudget 已记录必要字段 (call_count / last_tokens / last_model)
- AND IBudgetController 接口稳定 (Sprint 5 ship), 不扩字段

