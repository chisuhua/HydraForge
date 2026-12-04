// src/common/llm/routing_provider.cpp
// 功能描述：虚拟模型路由装饰器实现（Phase 4.2 / Pi #47 #48）
// 设计依据：openspec/changes/2026-12-04-phase4-model-metadata-routing/design.md D4
// 作者：HydraForge pi-alignment Phase 4.2
// 最后修改日期：2026-12-04

#include "common/llm/routing_provider.h"

#include <algorithm>
#include <exception>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>

namespace agenticdsl {

namespace {

/// provider 家族归一（目录里的 `provider` 与 factory 的 backend 名不完全一致）。
///
/// ⚠️ 目录把 `qwen-plus` 的 provider 记成 `dashscope`（DashScope 开放平台），
///    而 factory 的 backend 名是 `qwen` ⇒ 不归一则「同族候选」判定会落空。
inline std::string provider_family(const std::string& raw) {
  if (raw == "dashscope") return "qwen";
  return raw;
}

/// 目录里出现过的 provider 家族集合（= 「该家族有已知物理模型」）。
inline std::set<std::string> catalog_families() {
  std::set<std::string> out;
  for (const auto& m : builtin_model_catalog()) {
    out.insert(provider_family(m.provider));
  }
  return out;
}

}  // namespace

RoutingProvider::RoutingProvider(std::unique_ptr<ILLMProvider> inner,
                                 std::shared_ptr<pdk::IModelRouter> router,
                                 VirtualModelCatalog catalog,
                                 std::function<pdk::RoutingContext()> ctx_factory)
    : inner_(std::move(inner)),
      router_(std::move(router)),
      catalog_(std::move(catalog)),
      ctx_factory_(std::move(ctx_factory)) {
  if (!inner_) {
    throw std::invalid_argument("RoutingProvider: inner provider must not be null");
  }
  if (!router_) {
    throw std::invalid_argument(
        "RoutingProvider: router must not be null (caller should skip wrapping)");
  }
}

std::vector<pdk::ModelCapability> RoutingProvider::candidates_of(
    const VirtualModelDescriptor& v) const {
  std::vector<pdk::ModelCapability> out;
  out.reserve(v.candidates.size());
  for (const auto& id : v.candidates) {
    const auto desc = lookup_model(id);
    pdk::ModelCapability cap;
    cap.model_id = id;
    cap.model_name = id;
    cap.n_ctx = static_cast<int>(desc.context_window);
    cap.max_tokens = static_cast<int>(desc.max_output);
    // 价格（**仅 USD**：目录里 qwen-plus 是 CNY ⇒ 混币种比较会得出错误排序）。
    // ⚠️ 未知价（CNY / 未收录）**不能**留 0：cost 策略按 `per_token_cost` **升序**取最便宜
    //    ⇒ 0 会被当成「严格最便宜」，而目录口径明写「0.0 = 未知（**不表示免费**）」⇒
    //    用 +∞ 把未知价候选**排到末尾**（带预算时会被预算过滤器排除 ⇒ 语义正确：
    //    「不知道价格 ⇒ 不能承诺它在预算内」）。
    if (desc.price.currency == "USD" && desc.price.input_per_mtok > 0.0) {
      cap.per_token_cost = desc.price.input_per_mtok / 1'000'000.0;
    } else {
      cap.per_token_cost = std::numeric_limits<double>::infinity();
    }
    // 目录不携带「是否支持工具调用」⇒ 不臆造：保守标 false（策略若按此过滤会退化到
    // 「按成本/延迟排序」；这也是 design D4.2 让装配层另做同质性校验的原因）。
    cap.supports_function_call = false;
    // ⚠️ `avg_latency_ms` 目录无数据 ⇒ 留默认（= 未知）；延迟策略在多个候选间会退化为
    //    「等值排序」⇒ 已知限制，见 change 的「遗留」段。
    out.push_back(std::move(cap));
  }
  return out;
}

std::vector<pdk::ModelCapability> RoutingProvider::servable_candidates(
    const VirtualModelDescriptor& v) const {
  const auto all = candidates_of(v);
  const auto served = inner_->available_models();
  if (served.empty()) {
    return all;  // 下游模型表为空 ⇒ 能力未知 ⇒ 不过滤（不误杀）
  }

  std::set<std::string> served_ids;
  std::set<std::string> served_families;
  for (const auto& mi : served) {
    served_ids.insert(mi.name);
    served_families.insert(provider_family(mi.provider));
  }
  // 下游家族在目录里**不存在**（如 http adapter 的 `local` / `custom`）⇒ 无法用家族判定
  // ⇒ 只认「下游明确宣告的 id」。
  const bool family_known =
      std::any_of(served_families.begin(), served_families.end(),
                  [](const std::string& f) {
                    return catalog_families().count(f) > 0;
                  });

  std::vector<pdk::ModelCapability> out;
  for (auto& cap : all) {
    if (served_ids.count(cap.model_id) > 0) {
      out.push_back(std::move(cap));
      continue;
    }
    if (!family_known) continue;  // 家族未知 ⇒ 只认已宣告的 id
    const auto desc = lookup_model(cap.model_id);
    if (served_families.count(provider_family(desc.provider)) > 0) {
      out.push_back(std::move(cap));
    }
  }
  return out;
}

std::expected<std::pair<GenerationRequest, RoutingOutcome>, LLMError>
RoutingProvider::route_request(const GenerationRequest& req) const {
  RoutingOutcome outcome;
  outcome.reason = "direct";
  outcome.physical_model = req.params.model;
  // `state` = **路由策略自述**（router 名，如 "cost"）⇒ 与 `reason`（谁触发的路由）正交。
  // ⚠️ 与 `reason` 的区分：`reason` = 谁让这次请求走了路由（用户显式选虚拟模型 / 直连）；
  //    `state` = 当期生效的路由策略（装配期注入的那一个）。
  outcome.state = router_ ? router_->name() : std::string();

  const VirtualModelDescriptor* v = catalog_.find(req.params.model);
  if (v == nullptr) {
    return std::make_pair(req, outcome);  // 非虚拟 ⇒ 透传
  }

  // ⚠️ `VirtualModelDescriptor::strategy` 已删除：策略由**装配期注入的那一个**决定，
  //    目录不再声明「策略名」⇒ 不会出现「目录说 cost、实际跑 latency」的静默违背。
  auto candidates = servable_candidates(*v);
  if (candidates.empty()) {
    // spec 的「无可用候选 ⇒ 可读失败」的真实落点：**下游 provider 家族里没有可服务的候选**
    // （不是「条目候选为空」—— 那条在装配期就被挡住了）。
    std::string served_ids;
    for (const auto& mi : inner_->available_models()) {
      if (!served_ids.empty()) served_ids += ", ";
      served_ids += mi.name;
    }
    return std::unexpected(LLMError{
        LLMError::Code::InvalidRequest,
        "virtual model '" + v->id + "' has no candidate served by the current provider" +
            (served_ids.empty() ? "" : " (provider serves: " + served_ids + ")")});
  }

  // 候选的**工具调用能力异质** ⇒ 拒绝（spec MUST；能力已知才判定，未知不误杀）。
  // ⚠️ 生产可触发性受限：需要 provider 同时宣告 ≥2 个候选且能力不同 ⇒ 见「遗留」段。
  {
    std::vector<std::string> tools;
    std::vector<std::string> no_tools;
    for (const auto& mi : inner_->available_models()) {
      bool is_candidate = false;
      for (const auto& cap : candidates) {
        if (cap.model_id == mi.name) {
          is_candidate = true;
          break;
        }
      }
      if (!is_candidate) continue;
      bool tool_use = false;
      for (const auto cap : mi.capabilities) {
        if (cap == ILLMProvider::ModelCapability::ToolUse) {
          tool_use = true;
          break;
        }
      }
      (tool_use ? tools : no_tools).push_back(mi.name);
    }
    if (!tools.empty() && !no_tools.empty()) {
      std::string msg = "virtual model '" + v->id +
                        "' has heterogeneous candidates (tool use): supports={";
      for (std::size_t k = 0; k < tools.size(); ++k) {
        msg += (k ? "," : "") + tools[k];
      }
      msg += "} not_supports={";
      for (std::size_t k = 0; k < no_tools.size(); ++k) {
        msg += (k ? "," : "") + no_tools[k];
      }
      msg += "}; the wire protocol would differ per turn";
      return std::unexpected(
          LLMError{LLMError::Code::InvalidRequest, msg});
    }
  }

  const pdk::RoutingContext ctx = ctx_factory_ ? ctx_factory_() : pdk::RoutingContext{};
  std::string physical;
  try {
    physical = router_->route(ctx, candidates);
  } catch (const std::exception& e) {
    return std::unexpected(LLMError{LLMError::Code::InvalidRequest,
                                    "routing failed for virtual model '" + v->id +
                                        "': " + e.what()});
  }

  const bool is_candidate =
      std::any_of(candidates.begin(), candidates.end(),
                  [&](const pdk::ModelCapability& c) { return c.model_id == physical; });
  if (!is_candidate) {
    // 策略返回表外模型 ⇒ 拒绝（不静默派发到未声明的地方）。
    return std::unexpected(LLMError{
        LLMError::Code::InvalidRequest,
        "router returned '" + physical + "' which is not a servable candidate of virtual model '" +
            v->id + "'"});
  }

  GenerationRequest routed = req;  // 复制后改写（不改调用方的 request）
  routed.params.model = physical;
  outcome.physical_model = physical;
  outcome.virtual_model = v->id;
  outcome.reason = "user";  // 用户显式指定虚拟模型
  return std::make_pair(std::move(routed), std::move(outcome));
}

std::expected<GenerationResult, LLMError> RoutingProvider::generate(
    const GenerationRequest& req, std::stop_token token) {
  auto routed = route_request(req);
  if (!routed.has_value()) {
    return std::unexpected(std::move(routed.error()));
  }
  auto result = inner_->generate(routed->first, token);
  if (result.has_value()) {
    result->routing = routed->second;
  }
  return result;
}

std::unique_ptr<IGenerationStream> RoutingProvider::generate_stream(
    const GenerationRequest& req, std::stop_token token) {
  auto routed = route_request(req);
  if (!routed.has_value()) {
    // 流式接口无 expected 出口 ⇒ 与 cloud adapter 同口径：返回带 error() 的空流。
    class RoutingErrorStream : public IGenerationStream {
     public:
      explicit RoutingErrorStream(LLMError e) : err_(std::move(e)) {}
      std::optional<std::string> next(std::stop_token) override { return std::nullopt; }
      bool is_active() const override { return false; }
      std::optional<LLMError> error() const override { return err_; }

     private:
      LLMError err_;
    };
    return std::make_unique<RoutingErrorStream>(routed.error());
  }
  return inner_->generate_stream(routed->first, token);
}

std::vector<ILLMProvider::ModelInfo> RoutingProvider::available_models() const {
  auto models = inner_->available_models();
  // 虚拟模型也要**可被发现**（否则用户无法选择它 ⇒ #47 的「选择」半边缺失）。
  // ⚠️ capabilities **留空**：ADR-0091 §二.7.4 的能力位 = 「任一模型宣告 ToolUse ⇒ true」，
  //    虚拟条目宣告能力会让原生协议判定被污染（虚拟模型背后可能是 free_text 模型）。
  // ⚠️ context_window = 0 = 未知（虚拟模型的窗口取决于当轮选中的物理模型 ⇒ 不臆造）。
  //    ⚠️ **已知后果**：按模型名查目录算压缩阈值的调用方会退到保守默认（16384）⇒
  //    虚拟模型可能**提前压缩**；见 change 的「遗留」段。
  for (const auto& v : catalog_.entries) {
    ILLMProvider::ModelInfo mi;
    mi.name = v.id;
    mi.provider = "virtual";
    mi.context_window = 0;
    models.push_back(std::move(mi));
  }
  return models;
}

}  // namespace agenticdsl
