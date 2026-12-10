// include/agenticdsl/contract/i_stream_redactor.h
// 功能描述：流式输出的**脱敏闸口**接口（change 2026-12-10-stream-redaction-gate）
//
// 决策来源：ADR-0072 v1.1 amendment（✅ Approved 2026-12-10）§D4 —— 流式通道**当前零 redaction**，
// 已流出即不可撤回。本接口定义「过闸」的形态与语义；具体规则集由实现提供。
//
// ⚠️ **本头有意不进 `PDK_CONTRACT_DEPS`**（清单里硬断言 17 头）：
// 闸口在**宿主侧**包裹 `stream_chunk`，PDK 插件不需要 include 本头。
//
// ⚠️ **三条语义边界（不得含糊）**：
//   1. **单块内 best-effort**：能判定的替换；**跨块不保证**（敏感词被切成两块时可能漏）。
//      UTF-8 carry 只保证**码点完整**，与「敏感词跨块」是两个问题，不得互相推导。
//   2. **已流出不可撤回**：渲染 / 落盘 / 发 bus 之后无法收回。
//   3. **拒绝 = 该块不出现**（不是「改写为空串继续发」—— 下游会误以为流还在推进）。
#ifndef AGENTICDSL_CONTRACT_ISTREAM_REDACTOR_H
#define AGENTICDSL_CONTRACT_ISTREAM_REDACTOR_H

#include <string>

#include "common/policy/execution_policy.h"  // ToolMetadata / SensitivityBasis（判定依据的类型）

namespace agenticdsl {

/// 规则集标识：出现在 `tool.execution.end` 的 `stream.ruleset` 摘要里（审计据此区分规则版本）
inline constexpr const char* kStreamRulesetMinimalCredential = "minimal-credential/v1";

/**
 * @brief 一次脱敏调用的上下文（**per-call**，不含跨调用的可变状态）
 *
 * ⚠️ 实现 MUST NOT 把流状态（carry / 计数 / 当前 token）存成成员变量 ——
 * 并行工具调用会共用同一个 redactor 实例，成员态会串流。
 */
struct RedactionContext {
  std::string tool_name;
  bool tool_sensitive = true;  // classify_tool_sensitivity(...).sensitive（未表态 ⇒ 敏感）
  SensitivityBasis basis = SensitivityBasis::kUndeclared;
};

/**
 * @brief 流式 chunk 的脱敏闸口
 *
 * 调用方（宿主侧闸口）对每个 chunk 调一次 `redact`；返回 false 表示**拒绝**该块。
 */
class IStreamRedactor {
 public:
  virtual ~IStreamRedactor() = default;

  /**
   * @brief 就地改写 chunk；返回 false ⇒ 拒绝（该块 MUST NOT 出现在任何外发面）
   *
   * 就地改写的理由：高频路径下每块多一次分配会被量级放大（见 change 的 design D7 性能门槛）。
   * 返回 bool 的理由：脱敏失败时「改写为空串继续发」等于静默丢弃 + 让下游误以为还有内容。
   */
  virtual bool redact(std::string& chunk, const RedactionContext& ctx) = 0;

  /**
   * @brief 流终止时交出 **redactor 自己的** carry（没有 carry 的实现返回 false 即可）
   *
   * ⚠️ 它**不**负责工具自身的 UTF-8 carry —— 那个由生产者持有并无条件 flush
   * （`pdk/shell_tools` 在超时路径也一样 flush）⇒ 闸口**不能**承诺「超时丢弃尾部」。
   */
  virtual bool on_stream_end(std::string& tail, const RedactionContext& ctx) {
    (void)tail;
    (void)ctx;
    return false;
  }
};

}  // namespace agenticdsl

#endif  // AGENTICDSL_CONTRACT_ISTREAM_REDACTOR_H
