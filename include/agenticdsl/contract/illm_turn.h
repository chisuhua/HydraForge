// include/agenticdsl/contract/illm_turn.h
// harness turn 体的 provider 契约（L3）：ITurnProvider + TurnRequest / TurnResponse。
//
// 设计依据：ADR-0090 §二.4（harness = L4 内部结构，provider 必须经契约层持有）、
//           §二.5（用量口径：provider 不给 usage 时估算并标 `estimated=true`，禁止写死常量）、
//           ADR-0091 §二.1（messages 数组是协议必需）。
//
// 为什么不用 `std::expected<GenerationResult, LLMError>` 直接暴露：
//   `LLMError` 定义在 `src/common/llm/llm_types.h`（L1）⇒ 契约层会反向依赖 L1，
//   违反 ADR-0021 §3.5 / ADR-0090 §二.4。此处用 `ok` + `error_message` 保持契约自足；
//   错误码映射由 L1 适配器（`src/common/llm/turn_provider_adapter.h`）负责。
#pragma once

#include "agenticdsl/contract/llm_protocol.h"
#include "agenticdsl/contract/model_catalog.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace agenticdsl {

/// 一次 turn 的 provider 请求：完整的消息序列 + 工具声明集。
struct TurnRequest {
  std::vector<ChatMessage> messages;  // 必须非空（含 system/user/assistant/tool 的完整对话）
  std::vector<ToolSpec> tools;        // 空 = 不下发 tools 字段（= 旧行为）
  std::string model;                  // 空 = 使用 provider 默认模型
  /// 思考级别（Pi #17；**空 = 不请求**）。
  ///
  /// ⚠️ MUST 用 `optional` 而非裸值：裸值没有「未设置」态 ⇒ 会被迫给一个默认级别
  /// ⇒ 每次请求都带级别 ⇒ 改变既有请求体，且可能撞上 provider 侧的
  /// 「该模型不支持此级别」可读拒绝（#45 的裁剪语义）。
  /// 空 = **不请求**（不下发任何思考字段）；有值 = 本次请求**显式指定**。
  /// ⚠️ **空 ≠ 「沿用 provider 侧配置」**：本仓 provider 侧**没有** thinking_level 的
  ///    配置来源（`config_.thinking_level` 零读点、provider 配置文件亦无该键）
  ///    ⇒ 「空」就是**完全不请求**。（此契约在 `PDK_CONTRACT_DEPS` 里 ⇒ 已发布到独立仓。）
  std::optional<ThinkingLevel> thinking_level;
};

/// 一次 turn 的用量。
struct TurnUsage {
  std::uint64_t prompt_tokens = 0;
  std::uint64_t completion_tokens = 0;
  /// USD 成本（微单位口径由账本定义；这里是 USD 浮点）。
  ///
  /// ADR-0096 D4/H3：`TurnProviderAdapter` 可按既有价目表填入（便于 run ledger 统一准入/投影）。
  /// 旧路径保持 `cost_usd==0 && cost_known==false` ⇒ `not_applicable`（不伪装精确值）。
  double cost_usd = 0.0;
  /// cost_usd 是否来自已知价目表/已知 0 价（local/gguf/llama）。
  /// - true  + cost_usd>0  ⇒ exact
  /// - true  + cost_usd==0 ⇒ known zero-price（local）=> not_applicable
  /// - false + cost_usd>0  ⇒ 默认价估算（estimated，不得标 exact）
  /// - false + cost_usd==0 ⇒ 无成本信息（not_applicable）
  bool cost_known = false;
  /// provider 未返回 usage、由适配器**估算**得到时为 true（§二.5 禁止写死常量）。
  bool estimated = false;
};

/// 一次 turn 的 provider 响应。
struct TurnResponse {
  bool ok = false;
  /// 文本回复。**可为空**：模型选择调用工具而非回答时 text 为空是正常情况，
  /// 调用方不得把空 text 当成错误（见 `tool_calls`）。
  std::string text;
  std::vector<ToolCall> tool_calls;
  TurnUsage usage;
  /// provider 的原始结束原因（如 `"stop"` / `"length"` / `"tool_calls"`）。
  /// 空 = provider 未提供。`"length"` 表示**输出被截断**（可恢复，见 ADR-0079 v1.3 #27）。
  std::string finish_reason;
  /// `ok == false` 时非空（可读原因，供模型/用户修复）。
  std::string error_message;
  /// Phase 4.2 / #48：**实际派发的物理模型**等路由结果。
  /// ⚠️ 与 `GenerationResult::routing` 是**同一个类型** ⇒ L1 适配器只需一行整体拷贝
  ///    ⇒ 部分字段漏拷在结构上不可能（design D5.1）。
  /// ⚠️ 未装配路由 ⇒ 全空（`physical_model` 空 ⇒ 调用方不写 model 字段 ⇒ 逐字等价）。
  RoutingOutcome routing;
};

/// token 级流式增量回调：参数是本轮 assistant 文本的**增量**（delta，不是累计）。
/// 调用方负责累加；回调按上游到达顺序调用（单线程）。
using TurnStreamCallback = std::function<void(const std::string& delta)>;

/// harness turn 体所需的最小 provider 契约。
class ITurnProvider {
 public:
  virtual ~ITurnProvider() = default;

  /// 同步生成一次响应。实现**不得**抛异常：失败以 `ok=false` + `error_message` 表达。
  ///
  /// @param token 取消令牌 —— 实现应把它透传给底层 provider，使中止能中断在途调用
  ///              （取消语义与 DSL 路径一致，见 `ILLMProvider::generate`）。
  virtual TurnResponse generate(const TurnRequest& request, std::stop_token token) = 0;

  /// 可选：真增量流式生成（`coding-agent-harness-token-streaming`，2026-12-16）。
  ///
  /// 默认实现返回 `false` ⇒ 表示「该 provider 不支持流式」；harness 回落 `generate()`
  /// （**行为逐字不变**，不产生 `harness.token.delta` 事件）。
  /// 支持流式的实现：在生成过程中把**增量**文本回调给 `on_delta`，并把完整响应写入
  /// `out`（与 `generate()` 同形：text / tool_calls / usage / finish_reason / routing），
  /// 最后返回 `true`。实现同样**不得**抛异常；取消经 `token` 检查。
  virtual bool generate_stream(const TurnRequest& request, std::stop_token token,
                               const TurnStreamCallback& on_delta, TurnResponse& out) {
    (void)request;
    (void)token;
    (void)on_delta;
    (void)out;
    return false;
  }
};

}  // namespace agenticdsl
