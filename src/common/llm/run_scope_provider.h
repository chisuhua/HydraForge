// src/common/llm/run_scope_provider.h
// 功能描述：ADR-0096 D1/D2 的 run 级 provider 视图（RunScopeProvider）。
//          转发到宿主持有的 provider（非拥有），并把本次 run 的取消 token 注入
//          每一次 generate / generate_stream。
// 设计依据：ADR-0096（loop 执行作用域权威）D1/D2
// 作者：HydraForge loop-runtime-execution-scope-e1
// 最后修改日期：2026-12-22
#pragma once

#include <memory>
#include <stop_token>
#include <vector>

#include "common/llm/llm_types.h"

namespace agenticdsl {

/// ADR-0096 D1/D2：run 级 provider 视图。
///
/// 转发到宿主持有的 provider（**非拥有**），并把本次 run 的取消 token 注入**每一次**
/// generate / generate_stream —— 于是子引擎内部的 `generate_subgraph`（其自身传空 token）
/// 也落在同一取消域内。
///
/// ⚠ 不得在此处叠加计费装饰（宿主已传已装饰 provider ⇒ 二次装饰会双计）。
class RunScopeProvider final : public ILLMProvider {
 public:
  RunScopeProvider(ILLMProvider& inner, std::stop_token token)
      : inner_(inner), token_(token) {}

  std::expected<GenerationResult, LLMError> generate(const GenerationRequest& req,
                                                     std::stop_token) override {
    return inner_.generate(req, token_);
  }

  std::unique_ptr<IGenerationStream> generate_stream(const GenerationRequest& req,
                                                     std::stop_token) override {
    return inner_.generate_stream(req, token_);
  }

  std::vector<ModelInfo> available_models() const override {
    return inner_.available_models();
  }

 private:
  ILLMProvider& inner_;
  std::stop_token token_;
};

}  // namespace agenticdsl
