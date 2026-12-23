// pdk/chat_session/src/agent_harness.h
// harness turn 体（ADR-0090 §二.1 / §二.4 / §二.6 / §二.7）。
//
// 职责（**唯一**的循环持有者）：
//   prompt → assemble → provider → tool calls → 执行 → 回填 → 判断继续
//
// 边界（刻意不做）：
//  - DSL（`lib/loop/*.agent.md`）**不**参与本循环 —— 它是「另一种编排形态」，仍由
//    `loop/run` 工具提供（ADR-0090 §二.2：DSL 是单趟编排器，不决定要不要再来一轮）。
//  - provider 经 `ITurnProvider` 契约持有（PDK 公开头不得直接 include common/llm/*，
//    ADR-0021 §3.5 / ADR-0090 §二.4）。
//  - 工具执行复用 `execute_tool_calls`（顺序执行 + `role:"tool"` 回填 + 事件）。
//  - 事件由本组件**单点发射**：`harness.turn.*` / `harness.run.*`（ADR-0090 §二.6）。
//  - 预算计账（§二.5 的 `BudgetController::try_consume_llm_call()`）：由 `ChatSession`
//    通过 `set_llm_call_consumer` 接上宿主的 BudgetController（见 `chat_session.cpp`）；
//    未注入 consumer ⇒ 不消耗调用配额。（原「本批未接」注记已过时，2026-12-16 订正）
//
// 计数口径（ADR-0090 §2.1，**唯一定义**）：turn 数 = provider 响应次数。
// 一次响应内的 N 个工具调用仍计 1 turn。
#pragma once

#include "agenticdsl/contract/iinteraction_bus.h"
#include "agenticdsl/contract/illm_turn.h"
#include "agenticdsl/contract/iextension_registry.h"
#include "agenticdsl/contract/model_catalog.h"
#include "agenticdsl/contract/tool_exposure_policy.h"
#include "agenticdsl/contract/tool_approval.h"
#include "agenticdsl/tools/tool_execution_backend.h"   // IToolExecutionBackend（#34）
#include "agenticdsl/tools/tool_output_truncation.h"   // ToolOutputLimit（1.6 / #39）
#include "agenticdsl/contract/itool_registry.h"
#include "agenticdsl/contract/llm_protocol.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace agenticdsl {
// ADR-0096 D4：run 级单账本（定义在 src/common/runtime/run_ledger.h —— 内部头，
// 不进 PDK 发布面；此处只需前向声明即可持有 shared_ptr）。
class RunLedger;
}  // namespace agenticdsl

namespace hydraforge::pdk {

/// Pi #57 残余：**技能作用域**解析器（harness 侧 per-turn 工具暴露度）。
///
/// 参数 = 上一轮**最后一次工具调用**（工具名 + 参数 JSON 字符串；首轮为空串）。
/// 返回：
/// - `std::nullopt` ⇒ 当前**没有**技能作用域（模型看到全部工具 ⇒ 既有行为逐字不变）；
/// - 工具名列表     ⇒ 该作用域下模型**只应看到**这些工具
///   （**空列表** = 该技能未列任何工具 ⇒ 模型看不到任何工具）。
///
/// ⚠️ 语义由**提供方**（宿主 / 会话）定义：harness 只负责「拿到作用域 ⇒ 收窄可见集」。
/// 本仓的技能调用路径 = **模型读入技能的 SKILL.md**（`request_assembly` 的
/// `<available_skills>` 段只给 name/description/location，全文按需读）⇒
/// 提供方据此把「刚读入的技能」的 `allowed-tools` 作为作用域返回。
using SkillScopeResolver = std::function<std::optional<std::vector<std::string>>(
    const std::string& tool_name, const std::string& arguments)>;

/// harness run 的配置（由 AgentConfig 派生）。
struct HarnessConfig {
  int max_turns = 50;               ///< §二.10：旧的 agent 步数上限语义并入此处
  bool fold_turns = true;           ///< §二.7：多 turn 折叠为一条 assistant 消息
  std::vector<std::string> tools;   ///< 工具活动集（点名；空 = 全部已注册工具）
  std::string model;                ///< 空 = 使用 provider 默认模型
  /// 思考级别（Pi #17；**空 = 不请求**）。见 `TurnRequest::thinking_level`。
  std::optional<agenticdsl::ThinkingLevel> thinking_level;
  /// 运行时暴露度策略（1.4b2，可为 nullptr）。
  std::shared_ptr<const agenticdsl::ToolExposurePolicy> exposure_policy;
  /// 审批门控（1.4b3）：`kModelOnly` 工具执行前必须过它；**空 ⇒ 默认拒绝**（安全默认）。
  agenticdsl::ToolApprovalGate approval_gate;
  /// 工具执行后端（#34）：非空时校验/审批/审计/事件全部交给它（ADR-0091 §二.2.3/§二.2.4）；
  /// 空 = 走内建执行回路（不校验 schema，事件由回路自己发）。生命周期由宿主保证。
  agenticdsl::IToolExecutionBackend* tool_backend = nullptr;
  /// 输出截断（1.6 / ADR-0091 §二.2.5，Pi #39）：50KB / 2000 行先到者；`dump_root` 空 = 不落盘。
  /// 默认值即契约阈值 —— 不配置也生效（否则长输出会直接冲爆上下文）。
  agenticdsl::ToolOutputLimit tool_output_limit;
  /// ADR-0091 §二.7.4：**装配期能力位**（能力表 `available_models()` 的投影）。
  ///
  /// - `true`  ⇒ provider 支持原生工具调用 ⇒ 下发 `tools` 字段，走原生协议路径。
  /// - `false` ⇒ provider 不支持 ⇒ **不下发** `tools` 字段，走自由文本 fallback（§二.4）。
  /// - `nullopt` ⇒ **未填** ⇒ `run()` 启动即 fail-fast（错误信息点名 `available_models()`）。
  ///
  /// 为什么是 `optional` 而不是裸 `bool`（ADR-0091 §二.7.4 已裁决）：
  /// `= false` 会让「宿主忘了装配」**静默**退化成 free_text（有能力却不用 = §二.6
  /// 要消灭的静默退化）；`= true` 会让无能力的 provider 每轮 `InvalidRequest`。
  /// `optional` + fail-fast 把代价留在**装配期**而非转嫁最终用户。
  std::optional<bool> supports_native_tool_calls;
  /// Pi #53：扩展注册对象（**宿主拥有**，non-owning）。
  ///
  /// - `nullptr` ⇒ 零扩展事件、零 `transform_context`（既有行为逐字不变）。
  /// - 非空 ⇒ harness 在下列点位派发扩展事件：
  ///   `session.start` / `input.received` / `turn.start` / `message.assembled`（门控）/
  ///   `model.selected` / `model.response` / `turn.decision`（门控）/
  ///   `tool.before_call`（门控）/ `tool.after_call` / `session.end`。
  ///   门控类被拒绝 ⇒ 本次 run 以 `stop_reason=error` 结束（附拒绝理由）。
  agenticdsl::IExtensionRegistry* extension_registry = nullptr;

  /// Pi #57 残余：**技能作用域**解析器（可选）。
  /// 非空且返回作用域 ⇒ 本轮的**可见工具集**被收窄到该作用域
  /// （未列出的工具视同 `kHidden` ⇒ **不下发给模型**，与 1.4 暴露度策略同一机制）。
  /// 空 ⇒ 无技能作用域（模型看到全部工具，既有行为不变）。
  SkillScopeResolver skill_scope_resolver;
};

/// 一次 run 的结果。
struct HarnessRunResult {
  bool ok = false;
  std::string response;                     ///< 最终文本（settled 时非空）
  std::vector<agenticdsl::ChatMessage> messages;  ///< 折叠后的 assistant 消息（§二.7）
  int turns = 0;                           ///< provider 响应次数（§2.1 计数口径）
  int tool_calls = 0;                      ///< 实际执行的工具调用次数
  std::string stop_reason;                 ///< "settled" | "max_turns" | "cancelled" | "error"
  std::string error_message;
  /// 机器可读错误码（如 "BudgetExhausted" / "ProviderError"）；空 = 无。
  std::string error_code;
  std::uint64_t tokens_used = 0;           ///< 各 turn usage 累加
  double cost_usd = 0.0;
  // ===== ADR-0096 D4：run 级单账本的**只读投影**（逐维度；禁止跨维度相加）=====
  /// input token 维读数（provider 响应口径；挂账本时 = 账本 input 维投影）。
  std::uint64_t input_tokens = 0;
  /// output token 维读数（同上）。
  std::uint64_t output_tokens = 0;
  /// 约束三元组（design §D5）：scope ∈ run|subengine|turn|none；kind ∈ max_*|none。
  /// 未触顶 ⇒ scope="none"、kind="none"、also=""。
  std::string constraint_scope = "none";
  std::string constraint_kind = "none";
  std::string constraint_also;
  /// 未 settled 终止（cancelled / error / max_turns）时宿主输入队列的**只读快照**（#6 回吐）。
  /// 快照**不消费**队列 —— 消息仍留在队列里可被宿主再读一次（ADR-0090 V5「不丢」）。
  std::vector<std::string> pending_messages;
  /// Phase 4.2 / #48：**最后一次 turn** 的路由结果（实际派发的物理模型等）。
  /// ⚠️ 未装配路由 ⇒ 全空 ⇒ 宿主据此**不写** model 字段（逐字等价）。
  agenticdsl::RoutingOutcome routing;
};

class AgentHarness {
 public:
  AgentHarness(agenticdsl::IToolRegistry& registry, agenticdsl::IInteractionBus* bus);

  void set_provider(std::shared_ptr<agenticdsl::ITurnProvider> provider);
  void set_config(const HarnessConfig& config);

  /// ADR-0091 §二.7.4：装配期能力位（能力表的投影）。
  ///
  /// 宿主在**持有 `ILLMProvider` 的装配点**读 `available_models()` ⇒ 用
  /// `agenticdsl::native_tool_capability()` 得出结论 ⇒ 经 `ChatSession` 的同名入口
  /// 转发到本方法。**未设置 ⇒ `run()` 启动即 fail-fast**（错误信息点名
  /// `available_models()`），避免「有能力却静默走 free_text」的退化。
  void set_model_capabilities(std::optional<bool> supports_native_tool_calls);

  /// 运行期改模型（Pi #17：`model_change` entry 的落点是会话层，harness 只负责用它发请求）。
  void set_model(const std::string& model);

  /// 运行期改思考级别（Pi #17；与 `set_model` 同型 —— harness 只负责用它发请求，
  /// entry 的落点在会话层）。
  ///
  /// 传入 `std::nullopt` = **不请求**任何思考字段（= 回到「未设置」态）。
  /// ⚠️ 这**不是**「回到 provider 侧配置」—— 本仓 provider 侧**没有** thinking_level 的
  ///    配置来源（`config_.thinking_level` 零读点、provider 配置文件亦无该键）。
  /// 本仓的公开入口 `ChatSession::set_thinking_level` 只接受具体级别（不提供「取消」），
  /// 因为宿主侧尚无「查询当前生效级别」的来源可供对照。
  void set_thinking_level(std::optional<agenticdsl::ThinkingLevel> level);

  /// 每次 provider 调用前的一次性额度检查（ADR-0090 §二.5）。
  ///
  /// harness 直连 provider 的调用**不进** DSL 的 `max_llm_calls`，因此必须由注入方
  /// （ChatSession）把 `BudgetController::try_consume_llm_call()` 接进来；返回 false 表示
  /// 额度用尽 ⇒ 本次 run 以 `stop_reason=error` + `BudgetExhausted` 结束（已完成的部分结果保留）。
  void set_llm_call_consumer(std::function<bool()> consumer);

  /// 注入审批门控（1.4b3）：`kModelOnly` 工具执行前必须过它；**空 ⇒ 默认拒绝**。
  void set_approval_gate(agenticdsl::ToolApprovalGate gate);

  /// 注入工具执行后端（#34）：校验/审批/审计/事件全交给它（单点发射）。
  void set_tool_backend(agenticdsl::IToolExecutionBackend* backend);

  /// 注入扩展注册对象（Pi #53）：非空时 harness 派发扩展事件 + 应用 `transform_context`。
  /// 生命周期由宿主保证（harness **不持有**）；空 = 无扩展面。
  void set_extension_registry(agenticdsl::IExtensionRegistry* registry) {
    config_.extension_registry = registry;
  }

  /// #5 turn 边界取一条 steering 消息：返回 nullopt = 无排队消息。
  ///
  /// harness 在**每个 turn 结束后**调用一次（含「本轮已 respond」的那一轮 —— 取到消息就
  /// 不 settle，带上它再跑一轮）。取到即作为**下一轮的 user 消息**注入本 run 的对话增量。
  /// **不**在这里取 follow-up：follow-up 的语义是「本次 run 结束后再开一轮」，由宿主输入循环消费。
  void set_steering_source(std::function<std::optional<std::string>()> source);

  /// #6 未 settled 终止时取宿主队列快照（**只读**，不消费）：cancelled / error / max_turns 各路径写入
  /// `HarnessRunResult::pending_messages` 供宿主回吐给输入侧。
  void set_pending_snapshot(std::function<std::vector<std::string>()> snapshot);

  /// 每轮 provider 调用前的检查点（Pi #20「工具批次后」/ ADR-0079 v1.3）。
  ///
  /// 参数 = **本次请求**的 token 估算（历史 + 用户输入 + 本轮已累积的 tool 回填）。
  /// ⚠ 宿主的压缩对象是**已落盘**的投影，而 run 内的 `conversation` 尚未落盘 ——
  /// 只看落盘量会漏掉「单次 run 内被工具输出撑爆」的场景，故把请求体量一并告知。
  ///
  /// 返回 `nullopt` = 历史不变；返回非空 = **用新历史替换**本次 run 的 history
  /// （宿主压缩后重投影的结果）。run 内的 `conversation` **不受影响**。
  void set_turn_boundary_hook(std::function<std::optional<std::vector<agenticdsl::ChatMessage>>(
                                  std::size_t request_tokens)> hook);

  /// 执行一次 run：从 user_input 到 agent_settled（或 max_turns / 错误）。
  ///
  /// @param history 先前会话消息（可为空）
  /// @param session_id 事件里的会话标识（可为空）
  /// @param scope ADR-0096 D1/D2：run 级执行作用域（尾部默认参数 ⇒ 既有调用点零改动）；
  ///              nullptr ⇒ 旧语义（工具执行路径不带 cancel token / 无 L1 provider 视图）。
  /// @param ledger ADR-0096 D3/D4：run 级**唯一权威用量账本**（尾部默认参数 ⇒ 既有调用点零改动）。
  ///              非空 ⇒ 每 turn「准入 → provider 调用 → 结算」，且本结构的用量字段是
  ///              账本的**只读投影**（不再就地累加）；nullptr ⇒ 旧语义（就地累加）。
  HarnessRunResult run(const std::string& user_input,
                        const std::vector<agenticdsl::ChatMessage>& history,
                        const std::string& session_id = "",
                        std::stop_token token = {},
                        const agenticdsl::RunScope* scope = nullptr,
                        std::shared_ptr<agenticdsl::RunLedger> ledger = nullptr);

 private:
  /// 该工具是否被隐藏（1.4a kHidden）：按 registry 元数据判定，与白名单无关。
  bool is_hidden_tool(const std::string& name) const;

  agenticdsl::IToolRegistry& registry_;
  agenticdsl::IInteractionBus* bus_;
  std::shared_ptr<agenticdsl::ITurnProvider> provider_;
  HarnessConfig config_;
  std::function<bool()> llm_call_consumer_;
  std::function<std::optional<std::string>()> steering_source_;      ///< #5（turn 边界取消息）
  std::function<std::vector<std::string>()> pending_snapshot_;       ///< #6（中止时队列快照）
  /// 每轮 provider 调用前的检查点（Pi #20「工具批次后」）：非空返回 = 替换本次 run 的历史。
  std::function<std::optional<std::vector<agenticdsl::ChatMessage>>(std::size_t)>
      turn_boundary_hook_;
  /// 1.4b1：会话级「已激活」工具名（按需激活的 deferred 工具）。
  /// 刻意**不进 registry** —— registry 是引擎级且读路径未加锁，挂在它上面会跨会话泄漏。
  std::vector<std::string> activated_;
  /// Pi #57 残余：上一轮**最后一次**工具调用（供技能作用域解析器判断
  /// 「模型是否刚读入了某个技能」）。
  std::string last_tool_name_;
  std::string last_tool_args_;
  /// 本轮生效的暴露度策略（含技能作用域）—— 同时作为**按名调用**的闸口
  /// （1.4：`excludes` 命中的工具不可按名调用）。
  std::shared_ptr<const agenticdsl::ToolExposurePolicy> current_exposure_policy_;
};

}  // namespace hydraforge::pdk
