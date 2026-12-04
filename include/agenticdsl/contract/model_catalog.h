// include/agenticdsl/contract/model_catalog.h
// 最小模型目录（Phase 2.0 / Pi 条目 #51「按实际物理模型计算窗口/压缩阈值」）。
//
// 目的：给「窗口 / 压缩阈值」提供**数据**。现状是零模型元数据
//       （baseline §F #51 = ❌「无 contextWindow 数据」）⇒ 压缩阈值只能写死。
//
// 分层：本头在 contract 层（L3）⇒ core 与 PDK 均可 include，
//       且 PDK 公开头不需要反向依赖 src/common/llm/*（ADR-0021 §3.5）。
// 实现：header-only（数据表 + 纯函数）—— 不引入链接期依赖，
//       PDK 同步（scripts/sync-pdk.sh）只需拷这一个头文件。
//
// Phase 4.2（提案 coding-agent-model-metadata）在本头追加：
//   - thinking level 数据面（#45/#46）：`ThinkingLevel` + `ModelDescriptor::thinking_levels`
//     + `sampling_by_level` + 三态映射自由函数 `thinking_request_fields`
//   - 虚拟模型目录（#47）：`VirtualModelCatalog` + 内置静态表 + 加载期校验（id 冲突 / 候选同质性）
// 仍然不做：
//   - 虚拟模型的**派发**（装饰器在 `src/common/llm/routing_provider.*`，不在这层）
//   - 多模态**请求构造**（本头只声明输入模态）
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace agenticdsl {

/// 模型支持的输入模态（2.0 只声明，不构造请求）。
enum class ModelModality {
  Text,
  Image,
  Audio,
};

/// 思考级别（Phase 4.2 / #45；Pi 的 7 档收窄为 4 档 —— 见 design D1）。
///
/// ⚠️ 只收窄**档位**，不收窄语义：`off` = 明确不下发；未设置（nullopt）同样不下发。
enum class ThinkingLevel { off, low, medium, high };

/// 可读名（日志 / 错误信息 / 配置解析共用；**不要**在各处另写 switch）。
inline const char* thinking_level_name(ThinkingLevel level) {
  switch (level) {
    case ThinkingLevel::off:
      return "off";
    case ThinkingLevel::low:
      return "low";
    case ThinkingLevel::medium:
      return "medium";
    case ThinkingLevel::high:
      return "high";
  }
  return "off";
}

/// 级别 → 采样覆盖（#46；**逐键**覆盖，未设的键保持下一档的值）。
struct SamplingOverride {
  std::optional<double> temperature;
  std::optional<double> top_p;
  std::optional<std::int64_t> max_tokens;
};

/// 价格（每百万 token）。
///
/// ⚠️ `currency` 存在的原因：DashScope 按 CNY 计价、OpenAI/Anthropic/DeepSeek 按 USD。
/// 若只存一个数字就必须做汇率换算 ⇒ 引入一个没有权威来源的汇率（编造风险）。
/// 存币种、各算各的 ⇒ 事实保真。
struct ModelPrice {
  double input_per_mtok = 0.0;   ///< 0.0 = 未知（**不表示免费**）
  double output_per_mtok = 0.0;  ///< 0.0 = 未知（**不表示免费**）
  std::string currency = "USD";  ///< "USD" / "CNY"
};

/// 目录取值的来源 —— 使任一次取值可追溯（「这个窗口是谁说的？」）。
enum class ModelCatalogSource {
  Static,   ///< 内置静态表命中
  Provider, ///< provider 自述（available_models）覆盖
  Default,  ///< 未收录 ⇒ 保守默认（须告警）
};

/// 一个物理模型的最小元信息（2.0 切片：压缩与成本需要的字段）。
struct ModelDescriptor {
  std::string id;
  std::string provider;
  std::int64_t context_window = 0;  ///< tokens（0 = 未知）
  std::int64_t max_output = 0;      ///< tokens（0 = 未知）
  std::vector<ModelModality> input_modalities;
  ModelPrice price;
  // ── Phase 4.2（#45/#46）additive ──
  /// 该模型**声明支持**的思考级别；**空集 = 未声明（未知）**，不是「都不支持」。
  /// ⚠️ 内置表只给**可核验的推理模型**预置；其余留空（不编造厂商能力）。
  std::vector<ThinkingLevel> thinking_levels;
  /// 级别 → 采样覆盖；空 = 该模型不预置（厂商默认值未知 ⇒ 不编造）。
  std::map<ThinkingLevel, SamplingOverride> sampling_by_level;
  /// 取值来源（由 `lookup_model` 覆写；表内条目留默认即可）。
  ModelCatalogSource source = ModelCatalogSource::Default;
};

/// 未收录模型的保守默认窗口（tokens）。
///
/// 取 16384 的理由（design.md D4）：
///   - **偏小是安全的失败模式**：窗口假设过大 ⇒ 请求超出模型真实窗口 ⇒ provider 400
///     （硬失败、任务丢）；假设过小 ⇒ 提前压缩（软失败，任务继续）。
///   - 不取更小的值（如 8192）：主流模型窗口 ≥128K，未收录模型若按 8192 算
///     ⇒ 阈值退化为半窗（4K）⇒ 几乎每轮都压缩，细节反复丢失。
///   - 真正的成本控制靠目录收录（主流模型都在表内）+ 2.2 的按模型可配阈值。
inline constexpr std::int64_t kDefaultContextWindow = 16384;
/// 未收录模型的保守默认输出上限（tokens）。
inline constexpr std::int64_t kDefaultMaxOutput = 4096;
/// 压缩预留 token 数（roadmap §四 2.2 的 `reserveTokens` 默认口径；2.0 先落常量）。
inline constexpr std::int64_t kDefaultReserveTokens = 16384;
/// 压缩阈值的最小值 —— 防止「预留 > 窗口」时阈值退化到接近 0（几乎立刻触发压缩）。
inline constexpr std::int64_t kMinCompactionThreshold = 1024;

/// 未收录模型时的告警出口。
///
/// ⚠️ 刻意**不**写死到 stderr：contract 层不引日志依赖。
/// 调用方注入自己的实现（生产：`LOG_WARN`；测试：捕获到字符串以断言）。
using ModelCatalogWarn = std::function<void(const std::string&)>;

/// 内置静态模型表（精确 id 匹配；**不是白名单** —— 未命中走保守默认）。
///
/// ⚠️ **人手快照**（快照日期 2026-12-01）：窗口与价格取自官方模型卡 / 定价页，
/// **会漂移**（DeepSeek 调过价、qwen 分档）。2.0 不做远程刷新
/// ⇒ 取值可能过期。真实成本仍以 provider 实际返回为准（CostTrackingDecorator）。
inline const std::vector<ModelDescriptor>& builtin_model_catalog() {
  static const std::vector<ModelDescriptor> kCatalog = {
      // id, provider, context_window, max_output, 模态, 价格
      {"qwen-plus", "dashscope", 131072, 8192, {ModelModality::Text},
       {0.8, 2.0, "CNY"}},
      {"deepseek-chat", "deepseek", 131072, 8192, {ModelModality::Text},
       {0.27, 1.10, "USD"}},
      {"gpt-4o-mini", "openai", 128000, 16384, {ModelModality::Text},
       {0.15, 0.60, "USD"}},
      {"gpt-4o", "openai", 128000, 16384,
       {ModelModality::Text, ModelModality::Image}, {2.50, 10.00, "USD"}},
      {"gpt-4-turbo", "openai", 128000, 4096, {ModelModality::Text, ModelModality::Image},
       {10.00, 30.00, "USD"}},
      {"gpt-4.1", "openai", 1047576, 32768, {ModelModality::Text, ModelModality::Image},
       {2.00, 8.00, "USD"}},
      {"gpt-4.1-mini", "openai", 1047576, 32768, {ModelModality::Text, ModelModality::Image},
       {0.40, 1.60, "USD"}},
      {"claude-3-5-sonnet", "anthropic", 200000, 8192,
       {ModelModality::Text, ModelModality::Image}, {3.00, 15.00, "USD"}},
      {"claude-3-5-haiku", "anthropic", 200000, 8192,
       {ModelModality::Text, ModelModality::Image}, {0.80, 4.00, "USD"}},
      {"claude-3-opus", "anthropic", 200000, 4096,
       {ModelModality::Text, ModelModality::Image}, {15.00, 75.00, "USD"}},
      {"deepseek-reasoner", "deepseek", 131072, 65536, {ModelModality::Text},
       {0.55, 2.19, "USD"}},
      // 推理模型（`reasoning_effort` 是它的文档化参数）⇒ 声明 4 档。
      // ⚠️ 价格留 0 = **未知**（不编造）；窗口/输出上限按公开模型卡。
      {"o3-mini", "openai", 200000, 100000, {ModelModality::Text}, {0.0, 0.0, "USD"},
       {ThinkingLevel::off, ThinkingLevel::low, ThinkingLevel::medium,
        ThinkingLevel::high}},
      // 本地 mock：窗口与既有测试断言一致（tests/test_model_router_policy.cpp:82），
      // 无计费 ⇒ 价格留 0（= 未知 / 不适用）。
      {"mock-llm-v1", "mock", 4096, 4096, {ModelModality::Text}, {0.0, 0.0, "USD"}},
  };
  return kCatalog;
}

/// 压缩触发阈值换算（纯函数，2.2 直接复用，不另起一套）。
///
/// 规则（design.md D5）：
///   1. `threshold = 窗口 - 预留`；
///   2. 若 `threshold < kMinCompactionThreshold` ⇒ 退化为「窗口的一半」
///      （预留超过窗口时 —— 小窗口模型 / 保守默认窗口 —— 直接相减会得负数，
///        而 `threshold <= 0` 会让 `should_compact()` 恒真 ⇒ 每轮都压缩）；
///   3. 阈值恒为正，且恒小于窗口（否则压缩永远不触发）。
inline std::int64_t compaction_threshold_tokens(const ModelDescriptor& model,
                                                std::int64_t reserve_tokens) {
  const std::int64_t window =
      model.context_window > 0 ? model.context_window : kDefaultContextWindow;
  std::int64_t threshold = window - reserve_tokens;
  if (threshold < kMinCompactionThreshold) {
    threshold = window / 2;
  }
  if (threshold < 1) {
    threshold = 1;
  }
  if (threshold >= window) {
    threshold = window > 1 ? window - 1 : 1;
  }
  return threshold;
}

/// 查表（不含 provider 覆盖）。
///
/// @param model_id 模型 id（精确匹配）
/// @return 静态表命中 ⇒ `source == Static`；未收录 ⇒ 保守默认 + `source == Default`
inline ModelDescriptor lookup_model(const std::string& model_id) {
  for (const auto& entry : builtin_model_catalog()) {
    if (entry.id == model_id) {
      ModelDescriptor out = entry;
      out.source = ModelCatalogSource::Static;
      return out;
    }
  }
  ModelDescriptor out;
  out.id = model_id;
  out.provider = "unknown";
  out.context_window = kDefaultContextWindow;
  out.max_output = kDefaultMaxOutput;
  out.input_modalities = {ModelModality::Text};
  out.source = ModelCatalogSource::Default;
  return out;
}

/// 查表 + provider 自述覆盖。
///
/// 优先级（design.md D1）：**provider 自述 > 静态表 > 保守默认**。
/// 理由：#51 的语义是「按**实际物理模型**计算」⇒ 谁真正在跑就听谁的。
/// provider 自述来自 `ILLMProvider::available_models()` —— 对本机 llama/http 适配器
/// 是真实的 `n_ctx`，比任何静态表都准。
///
/// ⚠️ 前提：provider 的自述值必须可信。已知占位值（cloud 适配器硬编码 4096）
///    已在同批修正为「按目录查真实窗口」。
///
/// @param provider_models provider 自述列表（由 L1 适配器从 `ModelInfo` 转来）
/// @param warn            未收录时的告警出口（nullptr = 不告警）
inline ModelDescriptor lookup_model(
    const std::string& model_id,
    const std::vector<ModelDescriptor>& provider_models,
    ModelCatalogWarn warn = nullptr) {
  ModelDescriptor out = lookup_model(model_id);
  const bool static_hit = out.source == ModelCatalogSource::Static;

  for (const auto& pm : provider_models) {
    if (pm.id != model_id) continue;
    // provider 只在自述了非零窗口时才有资格覆盖（0 = 未知）。
    if (pm.context_window > 0) {
      out.context_window = pm.context_window;
      out.source = ModelCatalogSource::Provider;
    }
    if (pm.max_output > 0) {
      out.max_output = pm.max_output;
    }
    if (!pm.input_modalities.empty()) {
      out.input_modalities = pm.input_modalities;
    }
    if (pm.price.input_per_mtok > 0.0 || pm.price.output_per_mtok > 0.0) {
      out.price = pm.price;
    }
    // provider 名只在静态表未命中时采用（静态表命中时以表为准，避免两边命名不一致）。
    if (!static_hit && !pm.provider.empty()) {
      out.provider = pm.provider;
    }
    break;
  }

  if (out.source == ModelCatalogSource::Default && warn) {
    warn("model '" + model_id +
         "' not in catalog; using conservative default context_window=" +
         std::to_string(kDefaultContextWindow) + " max_output=" +
         std::to_string(kDefaultMaxOutput));
  }
  return out;
}

// ============================================================================
// Phase 4.2 / #45：thinking 级别 → provider 请求字段（**三态 + 未请求**，见 design D1）
// ============================================================================

/// 一次 thinking 映射的结果。
///
/// ⚠️ 四个状态**必须可区分**：`kUnsupported`（本仓对已知 provider 无映射）与
/// `kUnknownProvider`（provider 名不在表内）**都是「不下发」，但告警文案不同**
/// ⇒ 合并成一个「失败」会丢掉可操作性（oracle 预审第 7 条）。
struct ThinkingFields {
  enum class State {
    kNotRequested,    ///< 级别 = off（或未设置）⇒ 不下发，**既不告警也不失败**
    kSupported,       ///< 有映射 ⇒ 下发 `key = value`
    kUnsupported,     ///< 已知 provider，但本仓无该 provider 的映射 ⇒ 不下发 + 告警
    kUnknownProvider, ///< provider 名不在映射表内 ⇒ 不下发 + 告警（点名 provider）
  };
  State state = State::kNotRequested;
  std::string key;    ///< 仅 `kSupported` 时非空（当前恒为 `reasoning_effort`）
  std::string value;  ///< 仅 `kSupported` 时非空（`low` / `medium` / `high`）
};

/// provider × 级别 → 请求字段（纯函数，可单测）。
///
/// ⚠️ `provider` 取的是 **factory 的 backend 名**（`llm_provider_factory.cpp` 的
///    "openai" / "anthropic" / "deepseek" / "minimax" / "qwen" / "moonshot" / "mock" /
///    "custom" / "local"），**不是**目录条目的 `provider` 字段（目录把 qwen-plus 记成
///    "dashscope"）⇒ 用错来源会落到 `kUnknownProvider`。
///
/// **本仓只实现 OpenAI 系的 `reasoning_effort`**（design D1：所有云端 backend 共用同一个
/// OpenAI 兼容 adapter ⇒ 一套映射即可）。其余已知 provider 记 `kUnsupported`
/// —— 含义是「**本仓未实现该 provider 的映射**」，不是断言厂商不支持。
inline ThinkingFields thinking_request_fields(const std::string& provider,
                                              ThinkingLevel level) {
  if (level == ThinkingLevel::off) {
    return ThinkingFields{};  // kNotRequested：既有行为逐字不变
  }
  if (provider == "openai") {
    ThinkingFields f;
    f.state = ThinkingFields::State::kSupported;
    f.key = "reasoning_effort";
    f.value = thinking_level_name(level);
    return f;
  }
  static const char* kKnownProviders[] = {"anthropic", "deepseek", "minimax",
                                          "qwen",      "moonshot", "local",
                                          "mock",      "custom"};
  for (const char* known : kKnownProviders) {
    if (provider == known) {
      ThinkingFields f;
      f.state = ThinkingFields::State::kUnsupported;
      return f;
    }
  }
  ThinkingFields f;
  f.state = ThinkingFields::State::kUnknownProvider;
  return f;
}

// ============================================================================
// Phase 4.2 / #47：虚拟模型目录（**纯查表**；派发在 `RoutingProvider` 装饰器）
// ============================================================================

/// 一个虚拟模型（用户可见的名字）→ 候选物理模型（真正派发的 id）。
///
/// ⚠️ `id` 必须**不等于任何物理 id**（HC-3）：否则「虚拟优先」会让物理模型不可达，
/// 且加载期查重会把内置表自己拒掉。
struct VirtualModelDescriptor {
  std::string id;
  std::vector<std::string> candidates;  ///< 物理模型 id（非空）
};

struct VirtualModelCatalog {
  std::vector<VirtualModelDescriptor> entries;

  const VirtualModelDescriptor* find(const std::string& id) const {
    for (const auto& e : entries) {
      if (e.id == id) return &e;
    }
    return nullptr;
  }
};

/// 内置虚拟模型表（**人手快照**，与物理表同纪律：不联网刷新）。
///
/// ⚠️ HC-3：虚拟 id 一律**另起命名**（`auto-*`）—— `deepseek-chat` / `gpt-4o-mini`
/// 只作 `candidates`，绝不作虚拟 id。
inline const VirtualModelCatalog& builtin_virtual_models() {
  static const VirtualModelCatalog kVirtual = [] {
    VirtualModelCatalog c;
    c.entries.push_back({"auto-mock", {"mock-llm-v1"}});
    c.entries.push_back({"auto-chat", {"deepseek-chat", "gpt-4o-mini"}});
    c.entries.push_back({"auto-fast", {"gpt-4o-mini", "qwen-plus"}});
    return c;
  }();
  return kVirtual;
}

/// 加载期校验的一条问题（id = 出问题的虚拟条目）。
struct VirtualModelIssue {
  std::string id;
  std::string message;
};

/// 物理表里是否有该 id（虚拟 id 不得与之同名）。
inline bool is_builtin_physical_id(const std::string& id) {
  for (const auto& m : builtin_model_catalog()) {
    if (m.id == id) return true;
  }
  return false;
}

/// 目录加载期校验：**返回空 = 合法**。
///
/// 规则（design D4.2）：
///  1. 虚拟 id 重复 ⇒ 拒；
///  2. 候选为空 / 含空 id ⇒ 拒；
///  3. 虚拟 id 与**物理** id 同名 ⇒ 拒（HC-3，不静默覆盖）；
///  4. 候选的工具调用能力**异质** ⇒ 拒（能力已知时才判定；未知不误杀）。
///
/// @param tool_use_of 候选模型是否支持工具调用（`nullopt` = 未知）。
///        ⚠️ 装配期传 `available_models()` 的派生查询；内置表自检时可省略。
inline std::vector<VirtualModelIssue> validate_virtual_models(
    const VirtualModelCatalog& catalog,
    const std::function<std::optional<bool>(const std::string&)>& tool_use_of = nullptr,
    const std::vector<std::string>& known_physical_ids = {}) {
  std::vector<VirtualModelIssue> issues;
  for (std::size_t i = 0; i < catalog.entries.size(); ++i) {
    const auto& v = catalog.entries[i];
    if (v.id.empty()) {
      issues.push_back({v.id, "virtual model has an empty id"});
      continue;
    }
    for (std::size_t j = 0; j < i; ++j) {
      if (catalog.entries[j].id == v.id) {
        issues.push_back({v.id, "duplicate virtual model id: " + v.id});
        break;
      }
    }
    // 撞名检查：内置物理表 **或** provider 运行时宣告的物理模型（后者才是真实存在的那些）。
    bool collides = is_builtin_physical_id(v.id);
    for (const auto& pid : known_physical_ids) {
      if (pid == v.id) {
        collides = true;
        break;
      }
    }
    if (collides) {
      issues.push_back(
          {v.id, "virtual id '" + v.id +
                     "' collides with a physical model id; use a distinct virtual name"});
    }
    if (v.candidates.empty()) {
      issues.push_back({v.id, "virtual model '" + v.id + "' has no candidates"});
      continue;
    }
    for (const auto& cand : v.candidates) {
      if (cand.empty()) {
        issues.push_back({v.id, "virtual model '" + v.id + "' has an empty candidate id"});
      }
    }
    if (!tool_use_of) continue;
    std::vector<std::string> tools;
    std::vector<std::string> no_tools;
    for (const auto& cand : v.candidates) {
      const auto cap = tool_use_of(cand);
      if (!cap.has_value()) continue;  // 未知 ⇒ 不判定
      (*cap ? tools : no_tools).push_back(cand);
    }
    if (!tools.empty() && !no_tools.empty()) {
      std::string msg = "virtual model '" + v.id +
                        "' has heterogeneous candidates (tool use): supports={";
      for (std::size_t k = 0; k < tools.size(); ++k) {
        msg += (k ? "," : "") + tools[k];
      }
      msg += "} not_supports={";
      for (std::size_t k = 0; k < no_tools.size(); ++k) {
        msg += (k ? "," : "") + no_tools[k];
      }
      msg += "}; the wire protocol would differ per turn";
      issues.push_back({v.id, msg});
    }
  }
  return issues;
}

}  // namespace agenticdsl
