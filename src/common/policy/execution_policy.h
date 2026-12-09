// src/common/policy/execution_policy.h
// 功能描述：执行策略模块的公共类型定义。集中定义 ToolMetadata / ToolCallContext
// / ToolCategory / ApprovalPolicy / LayerProfile 等值类型，作为
// IExecutionPolicy 接口（位于 include/agenticdsl/policy/iexecution_policy.h）
// 的输入参数与决策依据。三种模式策略（Plan / Agent / YOLO）依赖本头
//提供的类型实现 requires_approval 等决策。
// 设计依据：ADR-0031 (IExecutionPolicy) §1 + ADR-0004 (ToolRegistry 安全模型) §6-9
// 作者：AgenticDSL Phase3 / Track A
// 最后修改日期：2026-06-10
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>
#include <optional>

#include <nlohmann/json.hpp>

namespace agenticdsl {

/**
 * @brief工具安全分类（ADR-0004 §6）
 *
 * 用于将工具按风险等级分类，以供各模式策略与 Layer Profile 检查使用。
 */
enum class ToolCategory {
 ReadOnly, // 只读操作：ls / cat / grep / search
 WriteFile, // 文件写入：edit_file / create_file / delete_file
 Execute, // 命令执行：exec_shell / run_tests
 Network, // 网络操作：http_request / api_call
 StateModify //状态修改：set_mode / clear_context
};

/**
 * @brief 三模式审批策略（ADR-0004 §7 / ADR-0031 §1）
 *
 * 每个工具可独立声明在三种模式下是否需要用户审批，并提供一个
 * force_approval_always 安全底线（用于 delete_file 等危险工具）。
 */
struct ApprovalPolicy {
 bool requires_approval_in_plan = true; // Plan模式是否审批
 bool requires_approval_in_agent = true; // Agent模式是否审批
 bool requires_approval_in_yolo = false; // YOLO模式是否审批
 // 安全底线：即使 YOLO模式也强制审批的操作（如 delete_file）
 bool force_approval_always = false;
};

/**
 * @brief 调用层级限制（ADR-0004 §8）
 *
 *标识调用方所属的层级，用于限制不同层级的工具调用权限。
 * - Workflow (L2)：完全允许，沙箱内
 * - Thinking (L3)：只读工具
 * - Cognitive (L4)：禁止 tool_call（仅 state.read）
 */
enum class LayerProfile {
 Workflow =0,
 Thinking =1,
 Cognitive =2
};

/**
 * @brief工具元数据（ADR-0004 §9 / ADR-0031 §1）
 *
 *描述一个已注册工具的全部静态信息：名称、说明、所属域、安全分类、
 *最低调用层级以及审批策略。是 IExecutionPolicy::requires_approval
 * 的核心输入。
 */
/**
 * @brief 工具暴露度（1.4a / ADR-0091 §2.5 的「收窄」面）
 *
 * - kDirect  : 进模型声明集（带 input_schema）—— 默认值，等同引入本字段之前的行为
 * - kDeferred: 只进「可用工具索引」（name + description，无 schema）；按需激活属 1.4b
 * - kHidden  : 不进任何模型可见产物；按名调用也拒绝（错误码与「未注册」相同，防止枚举）
 * - kModelOnly: 进模型声明集（模型可见），但**执行前必须过审批门**；未注入审批门 ⇒ 默认拒绝
 *              （1.4b3；门控实现见 `tool_call_executor.h` 的 approval gate 缝）
 *
 * @note 新增枚举与字段**必须在结构体末尾**追加：全仓既有 ToolMetadata{...} 聚合初始化
 *       （含位置化初始化与 DECLARE_TOOL* 宏展开）依赖「前面字段顺序不变 + 新字段有默认值」。
 */
enum class ToolExposure { kDirect, kDeferred, kHidden, kModelOnly };

struct ToolMetadata {
  std::string name; // 例如 "code::edit_file"
  std::string description; //工具用途描述
  std::string domain; //工具所属域，例如 "code"
  // fail-safe 默认（ADR-0092 D6 的 MUST）：默认值 MUST NOT 是 ReadOnly ——
  // 无策略路径的判定（FailClosedReadOnlyPolicy）直接比较本字段，未初始化值会让
  // 「读未定义内存做安全判定」。取 Execute ⇒ 未填时落进 D6 的拒绝格。
  ToolCategory category = ToolCategory::Execute; // 安全分类
  LayerProfile min_layer; //最低调用层级
  ApprovalPolicy approval; // 三模式审批策略

  // ===== V2 extensions (C4 Sprint 14, Oracle 2026-06-29) =====
  std::vector<LayerProfile> allowed_layers;
  double cost_estimate = 0.0;
  int timeout_ms = 30000;

  // ===== V3 extensions (ADR-0073 D2, Phase 6c C8) =====
  std::optional<nlohmann::json> input_schema;
  std::optional<nlohmann::json> output_schema;
  enum class ValidationMode { Strict, Warn, Ignore };
  ValidationMode validation_mode = ValidationMode::Strict;

  // ===== 1.4a: 暴露度（末尾追加，默认 kDirect ⇒ 既有行为不变）=====
  ToolExposure exposure = ToolExposure::kDirect;

  // ===== #43: 工具注解（ADR-0091 §6.1 并入；末尾追加，默认 false ⇒ 既有行为不变）=====
  // 语义对齐 MCP tool annotations（readOnlyHint / destructiveHint / idempotentHint / openWorldHint）：
  //   read_only   只读 —— 不改变外部状态（可用于「免审批」判定）
  //   destructive 具破坏性 —— 可能删除/覆盖（审批门应据此收紧）
  //   idempotent  幂等 —— 重复执行结果相同（可用于安全重试）
  //   open_world  与外部世界交互 —— 网络/第三方服务（副作用不可控）
  // 消费方：审批门（`ToolApprovalGate` 收到整个 ToolMetadata）+ `tool.execution.start` 审计 payload。
  // **不下发到 provider**：OpenAI/DeepSeek 的 tools schema 无对应字段（下发会 400）；
  // MCP 路线的注解下发归 Phase 4.1。
  bool read_only = false;
  bool destructive = false;
  bool idempotent = false;
  bool open_world = false;
};

/**
 * @brief工具调用上下文（ADR-0031 §1）
 *
 *描述一次工具调用的运行时上下文，作为 IExecutionPolicy决策的辅助输入。
 * 当前主要承载 Session标识、调用方层级、目标路径、舰队模式标记以及
 * 本 Session 内累计调用次数。
 */
struct ToolCallContext {
 std::string session_id; //所属 Session标识
 std::string caller_layer; // 调用方层级，例如 "cognitive"
 std::string target_path; //目标文件 /目录路径
 bool is_in_fleet_mode = false; // 是否在舰队模式中
 size_t call_count_this_session =0; // 本 Session 第几次调用
 std::string trace_id; // 可选 trace ID (audit 关联, 空=不写入 meta)
 // ===== ADR-0091 §二.7.1 (V5 事件配对): additive 字段 ========================
 // provider 给的 ToolCall.id —— `tool.execution.start` / `tool.execution.end` 的**配对键**。
 // ⚠️ 禁止用 Coordinator 内部生成的 `request_id` 冒充 (两者不同源 ⇒ 两条事件流无法互相配对)。
 // 空 = 该路径不提供 (DSL / loop_agent 路径)。
 std::string tool_call_id;

 // ===== 2026-12-09 additive: 工具执行中的增量输出通道 =======================
 // 非空 ⇒ 工具（如 shell/exec）应把**已产生的部分输出**逐块推给该回调；
 // 空 ⇒ 无消费者（默认）—— 工具 MUST NOT 为汇报而改变行为（零行为变化）。
 //
 // ⚠️ 边界：回调只在**调用线程**上被调用。工具若自起线程生产输出，需要自己转发
 //    （跨 DSO 的线程局部通道不可行：TLS 不跨 .so 统一，见 change 的 design D1）。
 // ⚠️ chunk 必须是 UTF-8 安全前缀（不得在多字节码点中间切断）。
 std::function<void(std::string)> stream_chunk;
};

} // namespace agenticdsl
