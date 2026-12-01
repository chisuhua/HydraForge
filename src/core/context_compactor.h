// src/core/context_compactor.h
// 功能描述：上下文压缩器实现 PIMPL-lite 头文件
//          完整类型定义在 .cpp，前向声明在 .h 以减少编译依赖
// 设计依据：ADR-0007 (上下文压缩) + .rddf/plans/context-compactor.md
// 作者：AgenticDSL context-compactor change
// 最后修改日期：2026-08-13
#ifndef AGENTICDSL_CORE_CONTEXT_COMPACTOR_H
#define AGENTICDSL_CORE_CONTEXT_COMPACTOR_H

#include "agenticdsl/contract/model_catalog.h"
#include "agenticdsl/types/context_compactor.h"

#include <cstdint>
#include <memory>
#include <string>

namespace agenticdsl {

// 前向声明 - 完整类型在 .cpp 中定义
class ContextCompactorImpl;

/**
 * @brief 上下文压缩器实现类 (PIMPL-lite)
 *
 * 使用 PIMPL 模式将完整实现隐藏在 .cpp 中，减少编译依赖
 */
class ContextCompactorImpl final : public IContextCompactor {
public:
  /**
   * @brief 构造函数（显式阈值）
   * @param threshold          触发压缩的 token 阈值
   * @param llm                LLM 提供者
   * @param bus                事件总线
   *
   * ⚠️ 既有路径，行为不变。阈值与模型脱钩（由调用方自行保证）。
   */
  ContextCompactorImpl(size_t threshold,
                      std::shared_ptr<ILLMProvider> llm,
                      std::shared_ptr<IInteractionBus> bus);

  /**
   * @brief 构造函数（按模型算阈值 —— Phase 2.0 / Pi 条目 #51）
   * @param model_id           物理模型 id（空 = 用保守默认窗口）
   * @param llm                LLM 提供者
   * @param bus                事件总线
   * @param reserve_tokens     压缩预留 token 数（默认 16384）
   *
   * 阈值 = 该模型窗口换算而来（见 model_catalog.h::compaction_threshold_tokens）。
   * 未收录模型 ⇒ 保守默认窗口 + 一次 LOG_WARN 告警。
   */
  ContextCompactorImpl(std::string model_id,
                      std::shared_ptr<ILLMProvider> llm,
                      std::shared_ptr<IInteractionBus> bus,
                      std::int64_t reserve_tokens = agenticdsl::kDefaultReserveTokens);

  ~ContextCompactorImpl() override;

  /// 当前生效的压缩触发阈值（tokens）。
  std::int64_t threshold_tokens() const;

  /// 当前生效的模型条目（`source` 标明取值来源：静态表 / provider 自述 / 保守默认）。
  const agenticdsl::ModelDescriptor& model() const;

  void on_compact_before(const std::string& session_id,
                         size_t tokens_before) override;

  std::string compact(const std::string& history_json,
                      ILLMProvider& llm) override;

  void on_compact_after(const std::string& session_id,
                        size_t tokens_before,
                        size_t tokens_after) override;

  size_t count_tokens(const std::string& context_json) const override;

  bool should_compact(size_t token_count) const override;

  CompactionRecord make_record(size_t tokens_before,
                              size_t tokens_after,
                              size_t summary_length) const override;

private:
  // PIMPL-lite: 完整实现细节在 .cpp
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace agenticdsl

#endif  // AGENTICDSL_CORE_CONTEXT_COMPACTOR_H
