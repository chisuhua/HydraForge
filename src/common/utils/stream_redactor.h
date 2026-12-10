// src/common/utils/stream_redactor.h
// 功能描述：流式 chunk 的最小脱敏实现（change 2026-12-10-stream-redaction-gate，design D6）
//
// ⚠️ **这不是完整脱敏**（不要读成安全保证）：
//   · 只覆盖 `credential::scan` 能识别的形态（sk-/ghp_/AKIA/xox*/PRIVATE KEY 块）
//   · **跨块不保证**（敏感词被切成两块时漏）
//   · 不覆盖：裸值（`printenv SECRET` 的输出）、base64/hex 编码、JSON 转义后的形态、私钥正文中间部分
// ⇒ 命名刻意用 `minimal_credential_redactor` 而不是 `default_*`
#ifndef AGENTICDSL_COMMON_UTILS_STREAM_REDACTOR_H
#define AGENTICDSL_COMMON_UTILS_STREAM_REDACTOR_H

#include <memory>

#include "agenticdsl/contract/i_stream_redactor.h"

namespace agenticdsl {

/// 规则集标识（会出现在 `tool.execution.end` 的 `stream.ruleset` 摘要里，便于审计区分版本）
inline constexpr const char* kMinimalCredentialRuleset = "minimal-credential/v1";

/**
 * @brief 最小凭证脱敏器：**就地遮蔽**命中区间（`***`），**不**整块拒绝
 *
 * 为什么遮蔽而不拒绝（design D6 的 S6 修正）：`credential::scan` 只报告区间、不改内容；
 * 若对「含凭证的块」返回 false，**整块内容会消失**（数据丢失），且对非敏感工具也生效。
 * 整块拒绝只留给**显式策略**，不是默认行为。
 *
 * ⚠️ 无跨调用可变状态（并行调用安全）；无 carry（`on_stream_end` 返回 false）。
 */
class MinimalCredentialRedactor : public IStreamRedactor {
 public:
  bool redact(std::string& chunk, const RedactionContext& ctx) override;
  bool on_stream_end(std::string& tail, const RedactionContext& ctx) override;

  /// 统计：被遮蔽的命中总数（测试与审计用；非线程安全，单调用内累加）
  std::size_t redacted_findings() const { return redacted_findings_; }

 private:
  std::size_t redacted_findings_ = 0;
};

/// 工厂（命名不用 `default` —— 见文件头）
std::unique_ptr<IStreamRedactor> make_minimal_credential_redactor();

}  // namespace agenticdsl

#endif  // AGENTICDSL_COMMON_UTILS_STREAM_REDACTOR_H
