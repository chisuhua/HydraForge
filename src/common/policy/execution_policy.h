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

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <stop_token>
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
 * - kModelOnly: 进模型声明集（模型可见）—— `exposure` **只决定可见性，不承担审批语义**
 *              （ADR-0092 §D2 已解耦：审批判据只看 `ToolCategory` / `ApprovalPolicy`；
 *               本地无 backend 执行回路的 1.4b3 审批缝仍在 `tool_call_executor.h`，
 *               但审批结果不由本枚举字段派生）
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

  // ===== 输出敏感性（change 2026-12-10-stream-sensitive-tool-classification；末尾追加）=====
  // 语义：本工具的输出**可能**包含秘密（凭据 / 令牌 / 私钥 / 个人数据）。
  //
  // ⚠️ 与上面四个注解**不是**同一个维度，MUST NOT 互相替代：
  //   · `destructive` 描述**副作用**（会删/会覆盖），不是「输出含秘密」；
  //   · `read_only` 描述**不改状态**，而最可能读出秘密的工具恰恰常是只读的（`shell/env`、
  //     读 `.env` / 私钥文件的读取类工具）⇒ 用 read_only 反推「安全」是**相反**结论；
  //   · `open_world` 只覆盖「与外部交互」，漏掉本地命令执行（`shell/exec` 的 `env`）。
  //
  // 判定入口是 free function `classify_tool_sensitivity()`（见下）—— 不要在本结构上加成员函数：
  // 它是 aggregate，仓内大量使用 `{.name = ..., .read_only = ...}` 指定初始化。
  //
  // ⚠️ **三态**（`std::optional<bool>` 而非 `bool`）：
  //   · `nullopt` = **未声明** ⇒ **按敏感处理**（fail-safe；见 classify_tool_sensitivity）
  //   · `true`    = 显式声明「输出可能含秘密」⇒ 敏感
  //   · `false`   = 显式声明「已确认不敏感」⇒ **非**敏感（这是唯一的放行通道）
  // 用裸 `bool` 会让「默认 false」与「显式 false」不可区分 ⇒ 「显式声明才放行」这条
  // fail-safe 判据无法成立（实测确认）。指定初始化仍可写 `.sensitive_output = true`。
  std::optional<bool> sensitive_output;
};

/**
 * @brief 判定「工具输出敏感性」时的**依据**（供审计与下游策略解释「为什么」）
 *
 * ⚠️ 刻意**不**按 `category` / `open_world` 猜：`ReadOnly` 与「输出安全」不是同一件事 ——
 * `fs/read` 与 `shell/env` 都是只读，而它们恰恰最可能读出秘密。按 category 兜底会把
 * 最该保护的路径判成非敏感（本 change 的 design D2 曾据此否决 5 个替代方案，同一错误不能在
 * 兜底里重犯）。
 */
enum class SensitivityBasis {
  kExplicitTrue,  // 显式声明 true ⇒ 敏感
  kExplicitFalse, // 显式声明 false ⇒ 非敏感（唯一放行通道）
  kUndeclared,    // **未声明** ⇒ 按敏感处理（fail-safe 默认）
};

/**
 * @brief 工具输出敏感性的判定结果
 *
 * `basis` MUST NOT 被当作可选信息丢弃 —— 闸口（要不要过闸）与默认策略（敏感工具是否默认
 * 允许流式）对「为什么」的需求不同；只传 bool 会让两侧各自重建判定逻辑，必然漂移。
 */
struct ToolSensitivity {
  bool sensitive;
  SensitivityBasis basis;
};

/**
 * @brief 工具输出敏感性的**唯一**判定入口（change 2026-12-10-stream-sensitive-tool-classification）
 *
 * 判定规则（MUST NOT 调整顺序）：
 *   ① `sensitive_output` 有值 ⇒ 取值（true/false）+ 对应 basis
 *   ② **未声明** ⇒ 判**敏感**（kUndeclared，fail-safe）
 *
 * ⚠️ **唯一的放行通道是显式声明 `false`** —— 不存在「按 category 推断为非敏感」的路径。
 * 这是有意的：`ReadOnly` / `open_world` 都无法区分「读系统状态」与「读用户秘密」。
 *
 * ⚠️ **`kUndeclared` 不等于「已验证敏感」**，正如显式 false 不等于「已证明安全」：
 * 本函数只回答「要不要过闸 / 要不要默认关流式」的**默认姿态**，不是内容审计。
 *
 * inline + 头文件实现：PDK `.so` 也要能调，而 `execution_policy.h` 属 `PDK_CONTRACT_DEPS`
 * （只同步头、不链宿主符号）；判定本身无状态、无依赖，放头里不引入 ODR/链接负担。
 */
inline ToolSensitivity classify_tool_sensitivity(const ToolMetadata& meta) {
  if (meta.sensitive_output.has_value()) {
    return ToolSensitivity{*meta.sensitive_output,
                           *meta.sensitive_output ? SensitivityBasis::kExplicitTrue
                                                  : SensitivityBasis::kExplicitFalse};
  }
  // 未声明 ⇒ **按敏感处理**（fail-safe）。理由：流式输出一旦流出即不可撤回
  // （ADR-0072 v1.1 amendment §D4），而「这个工具的输出来自哪里」在注解里表达不出来
  // （`fs/read` / `shell/env` 都是 ReadOnly 却最可能读出秘密）⇒ 猜错一侧的代价不对称：
  // 判敏感只多一道闸（可显式声明 false 放行），判非敏感则是**静默泄漏**。
  return ToolSensitivity{true, SensitivityBasis::kUndeclared};
}

/**
 * @brief工具调用上下文（ADR-0031 §1）
 *
 *描述一次工具调用的运行时上下文，作为 IExecutionPolicy决策的辅助输入。
 * 当前主要承载 Session标识、调用方层级、目标路径、舰队模式标记以及
 * 本 Session 内累计调用次数。
 */
// 前向声明：`execution_policy.h` 在 `PDK_CONTRACT_DEPS` 里（硬断言 17 头）⇒ **不得** include
// 新的 contract 头（`i_stream_redactor.h` 会反过来 include 本头）。指针成员只需前向声明。
class IStreamRedactor;

// ===== ADR-0096 D1/D2 additive: run 级执行作用域 =============================
// 前向声明（发布面不依赖 internal src 头）。
class ILLMProvider;

/// ADR-0096 D2：L1 provider 解析器（**非拥有**；返回 nullptr ⇒ 无 L1 视图）。
using LlmProviderResolver = std::function<ILLMProvider*()>;

/// ADR-0096 D1/D2：run 级执行作用域（provider 解析 + 取消域）。
/// 传递方式：按值拷贝 resolver（无悬垂风险）+ 拷贝 token。
struct RunScope {
  LlmProviderResolver llm_provider;   ///< 空 ⇒ 无 L1 视图
  std::stop_token cancel_token{};     ///< 空 token ⇒ 旧语义（不可取消）
};

/**
 * @brief 一次工具调用的流式闸口计数（change 2026-12-10-stream-redaction-gate，design D4）
 *
 * **调用方建 / 闸口写 / 调用方读** —— 为什么必须挂在这里：`call_tool_with_context` 收的是
 * `const ToolCallContext&`，若计数只放闸口栈上，**帧外不可观测**，而三个消费者全在帧外：
 * `node_executor` 的回放决策（`streamed_chunks == 0` 时是否回放）、`dsl_call` 回放、
 * `tool.execution.end` 的流状态摘要。
 *
 * ⚠️ 语义要点：**回放只允许在 `offered == 0 && !suppressed` 时发生**。
 * 否则「全部块被 redactor 拒绝」或「敏感工具无 redactor 被抑制」会被回退路径
 * **重新送出终态原文** —— 那是闸口最容易制造的反向泄漏。
 */
struct StreamGateCounters {
  std::atomic<std::uint64_t> offered{0};    // 工具调用过回调的次数（无论下游是否接受）
  std::atomic<std::uint64_t> emitted{0};    // 实际写出外发面的块数
  std::atomic<std::uint64_t> rejected{0};   // 被 redactor 拒绝的块数
  std::atomic<bool> suppressed{false};      // 敏感 + 无 redactor ⇒ 整体抑制
};

// ===== ADR-0096 D4 / E2: run 级单账本（前向声明；定义在 common/runtime/run_ledger.h）=====
class RunLedger;
class IAuditSink;   // ADR-0097 V4（E3.5 AC-3）：前置声明（定义在 common/policy/subengine_contract.h）

// ===== ADR-0099 D2（2026-12-26）：发布头 C′ 形态 — 前向声明 + 别名单一定义 =====
// `IExecutionPolicy` 只做前置声明（定义在 include/agenticdsl/policy/iexecution_policy.h）；
// `ApprovalRequest` 只做前置声明（定义在 include/agenticdsl/policy/approval_types.h）。
// `ApprovalCallback` 别名在此定义（approval_types.h 复用同一别名，保持单一定义）。
class IExecutionPolicy;
struct ApprovalRequest;
using ApprovalCallback = std::function<bool(const ApprovalRequest& req, int timeout_ms)>;

/// ADR-0099 D2/D3/D5/D6/D7：父审批传播载荷（`ToolCallContext` 的 additive 聚合成员）。
///
/// 门控（D3）：`policy` / `transport` / 两轴 provenance 仅在对应轴显式注入时填充
/// （`propagation_requested = policy_explicit || transport_explicit`）。
/// `depth` / `chain` 是结构元数据，**不受门控**（每次调用都携带；宿主 depth=0、空链）。
/// `deadline` 仅当 transport 轴显式时填充。
struct ParentApprovalPropagation {
  std::shared_ptr<IExecutionPolicy> policy;  // 策略轴（显式注入时非空）
  ApprovalCallback transport;                // transport 轴（完整保真）
  bool policy_explicit = false;              // D3 两轴 provenance
  bool transport_explicit = false;
  int depth = 0;                             // D5（宿主 = 0；每层 +1）
  std::optional<std::chrono::steady_clock::time_point> deadline;  // D7（仅 transport 显式时）
  std::string chain;                         // D6 传播链（`a:b#1 -> c:d#2`）
};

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

 // ===== 2026-12-10 additive: 流式脱敏闸口（change 2026-12-10-stream-redaction-gate）=====
 // 非拥有；`nullptr` ⇒ 无闸口（默认）。生命周期由**注入方**保证：MUST 活过所有以它为闸口的调用。
 //
 // ⚠️ 行为变更（有意，见该 change 的 design D4）：**敏感工具 + 无 redactor ⇒ 不产出增量**
 //    （`stream_counters->suppressed = true`，且**禁止两类回放**），工具终态结果不受影响。
 //    非敏感工具 + 无 redactor ⇒ 行为与改动前逐字节一致。
 IStreamRedactor* stream_redactor = nullptr;

 // 本次调用的闸口计数（见上）。**凡安装 `stream_chunk` 或需要流审计的路径** MUST 非空；
 // 为空 = **ObservationUnavailable**（ADR-0072 D2 五态中的态①）—— **不是**「没有流」、
 // **不是**「零计数」、**不是**「可回放」。（2026-12-12 订正：原文「为空时闸口按不可回放处理」
 // 在代码中**无对应实现** —— P2 回放门控读的是 `NodeExecutor` 的局部 counters。）
 std::shared_ptr<StreamGateCounters> stream_counters;

 // ===== ADR-0096 D1/D2 additive: run 级执行作用域 =============================
 /// 本次 run 的取消域（协作取消）。空 token ⇒ 旧语义（该次调用不可取消）。
 std::stop_token cancel_token{};
 /// 本次 run 的 L1 provider 解析器（**非拥有**；返回 nullptr ⇒ 无 L1 视图 ⇒ 子引擎
 /// 返回 ProviderNotConfigured）。
 /// ⚠ 刻意用**函数对象**而非裸 `ILLMProvider*` 字段：生命周期与解析规则由宿主/执行
 ///   作用域持有（ADR-0096 D2），本结构**不得**改回裸指针。
 LlmProviderResolver llm_provider_resolver;

 // ===== ADR-0096 D4 / E2 additive: run 级单账本（只读投影视图；所有权在宿主 run scope）=====
 /// 非拥有语义但共享控制块 ⇒ 生命周期 ≥ 所有已 join 子调用（ADR-0096 D4）。
 std::shared_ptr<RunLedger> run_ledger;

 // ===== ADR-0097 V4 additive（E3.5 AC-3）：父侧可读的子引擎审计 sink =========
 /// 非空 ⇒ loop 子引擎**必须**用它作为审计 sink（父侧可读 records）；空 ⇒ 每次调用新建。
 /// 共享所有权；**按 invocation 隔离**由调用方负责（每次调用建一个新的）。
 /// ⚠️ 本成员为 addendum：追加后 ToolCallContext 的 sizeof 变化（发布面二进制 ABI breaking，
 ///    源码兼容）—— 判定见 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`。
 std::shared_ptr<IAuditSink> subengine_audit_sink;

 // ===== ADR-0099 D2 additive：父审批传播载荷（生产 `loop/*` 子引擎路径） =====
 /// 一个 additive 聚合成员（一次 ABI breaking，而非多次）：策略轴 + 完整 ApprovalCallback +
 /// 两轴 provenance + depth + deadline + 传播链。仅在宿主显式注入两轴之一时，两轴字段才被
 /// 填充；`depth`/`chain` 始终携带（默认链同样受 D5 深度上限 / D6 审计复合键约束）。
 /// ⚠️ 追加后 ToolCallContext 的 sizeof 变化（发布面二进制 ABI breaking，源码兼容）
 ///    —— 判定见 `.rddf/reviews/loop-parent-policy-propagation-channel-abi.md`。
 ParentApprovalPropagation parent_approval;
};

} // namespace agenticdsl
