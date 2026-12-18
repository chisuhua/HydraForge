// src/modules/plugin/plugin_loader.cpp
// 文件头注释
// 功能描述：PluginLoader 类实现 — 动态加载 PDK 编译的 .so 插件 (per ADR-0022 §2-3)。
//          Linux only: dlopen/dlsym/dlclose 实现 (RTLD_NOW | RTLD_LOCAL)。
//          含 ABI 版本检查 + 路径白名单 (Layer 1 安全) + 自动搜索路径。
//          析构时 dlclose 所有 handle (RAII 资源管理)。
//          Phase 5 (OpenSpec `phase5-illmprovider-call-chain-v2` §6):
//            - 5 符号查找 + pdk_plugin_init 调用 + pdk_plugin_fini 缓存
//            - unload_plugin 按生命周期顺序释放 (shared_ptr → fini → erase → dlclose)
//            - create_llm_provider() 抽象方法实现
//            - load_all 循环依赖检测 + 缺失依赖报错 (MVP)
//          Phase 6a (OpenSpec `pdk-manifest-validation` §4):
//            - manifest-first 加载流程 (ManifestFinder → ManifestValidator → dlopen)
//            - require_manifest 参数 (默认 false, 保留向后兼容现有 12 PDK .so)
//            - IInteractionBus 事件发射 (plugin.manifest.invalid / plugin.manifest.missing)
//            - PIMPL-lite: Impl 结构体含 bus_ 指针 + manifest_ 缓存
// 设计依据：ADR-0022 §1.3 加载流程 + §2.1 搜索路径 + §5.1 路径白名单
//          + ADR-0041 §1 PluginLoader lifecycle extension
//          + openspec/changes/phase5-illmprovider-call-chain-v2/specs/plugin-loader/spec.md
//          + openspec/changes/pdk-manifest-validation (Phase 6a §4)
// 作者：AgenticDSL Phase 1 Sprint 5 → Phase 5 B2 → Phase 6a §4
// 最后修改日期：2026-08-10 (Phase 6a §4: manifest-first flow + PIMPL)

#ifdef __linux__

#include "agenticdsl/plugin/plugin_loader.h"
#include "agenticdsl/contract/event_builder.h"
#include "agenticdsl/contract/itool_hook_registry.h"
#include "agenticdsl/contract/itool_registry.h"
#include "agenticdsl/contract/iextension_registry.h"
#include "agenticdsl/contract/iinteraction_bus.h"
#include "agenticdsl/pdk/manifest_finder.h"
#include "agenticdsl/pdk/manifest_validator.h"
#include "agenticdsl/plugin/agent_lifecycle_emitter.h"
#include "common/llm/llm_types.h"
#include "common/log/log.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace hydraforge {

namespace {

void log_error(const std::string& msg) { LOG_ERROR("[PluginLoader] " << msg); }
void log_warn(const std::string& msg) { LOG_WARN("[PluginLoader] " << msg); }
void log_info(const std::string& msg) { LOG_INFO("[PluginLoader] " << msg); }

/// SDK 安装 prefix 的插件根（可重定位，由可执行文件位置推导）。
///
/// `AGENTICDSL_INSTALL_SDK=ON` 的 `cmake --install` 把插件装到
/// `<prefix>/lib/pdk/<name>/libX.so`（pdk/*/CMakeLists.txt 的 install 规则）。
/// `HYDRAFORGE_PLUGIN_PATH` 等既有搜索路径都不含 install prefix，
/// 且 `load_all` 只扫目录一层 ⇒ `<prefix>/lib/pdk` 一直扫不到。
/// 这里从 `/proc/self/exe` 推导 `<exe_dir>/../lib/pdk`（以及
/// `<exe_dir>/../lib/hydraforge/plugins` 单层布局），由 `get_search_paths()`
/// 与 `apply_path_whitelist()` 共用（同一推导，避免两处漂移）。
std::vector<std::string> sdk_install_plugin_roots() {
  std::vector<std::string> roots;
#if defined(__linux__)
  std::error_code ec;
  std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (!ec && !exe.empty()) {
    const std::filesystem::path prefix = exe.parent_path().parent_path();
    roots.push_back((prefix / "lib" / "pdk").lexically_normal().string());
    roots.push_back((prefix / "lib" / "hydraforge" / "plugins").lexically_normal().string());
  }
#endif
  return roots;
}

/// 规范化前缀（带尾 `/`）—— 供白名单前缀匹配用。
std::string normalized_root_prefix(const std::string& root) {
  std::error_code ec;
  std::filesystem::path canon = std::filesystem::weakly_canonical(std::filesystem::path{root}, ec);
  std::string s = (ec ? std::filesystem::path{root} : canon).string();
  if (!s.empty() && s.back() != '/') s += '/';
  return s;
}

std::vector<std::string> split_dependencies(const char* raw) {
  std::vector<std::string> result;
  if (!raw || raw[0] == '\0') return result;

  std::string s(raw);
  std::string current;
  for (char c : s) {
    if (c == ',' || c == ' ' || c == '\t') {
      if (!current.empty()) {
        result.push_back(current);
        current.clear();
      }
    } else {
      current += c;
    }
  }
  if (!current.empty()) result.push_back(current);
  return result;
}

/// 只服务 `pdk_register_hooks` 的注册代理：给插件注册的 hook 打上来源标签，
/// 卸载时 `unregister_source(插件名)` 才能只撤销它的 hook
/// （ADR-0069 §7 条件 6 的机制化；不改 `pdk_register_hooks` 的 ABI）。
class SourcedHookRegistry final : public ::agenticdsl::IToolHookRegistry {
 public:
  SourcedHookRegistry(::agenticdsl::IToolHookRegistry& inner, std::string source)
      : inner_(inner), source_(std::move(source)) {}

  void register_pre_hook(const std::string& tool_glob,
                         ::agenticdsl::PreHook hook,
                         int priority,
                         ::agenticdsl::HookErrorPolicy policy) override {
    inner_.register_pre_hook_from(source_, tool_glob, std::move(hook), priority, policy);
  }

  void register_post_hook(const std::string& tool_glob,
                          ::agenticdsl::PostHook hook,
                          int priority,
                          ::agenticdsl::HookErrorPolicy policy) override {
    inner_.register_post_hook_from(source_, tool_glob, std::move(hook), priority, policy);
  }

  ::agenticdsl::PreHookResult apply_pre_hooks(
      const ::agenticdsl::ToolMetadata& meta,
      const ::agenticdsl::ToolCallContext& ctx,
      const std::unordered_map<std::string, std::string>& args,
      std::vector<std::string>& warnings) const override {
    return inner_.apply_pre_hooks(meta, ctx, args, warnings);
  }

  ::agenticdsl::ToolResult apply_post_hooks(
      const ::agenticdsl::ToolMetadata& meta,
      const ::agenticdsl::ToolCallContext& ctx,
      ::agenticdsl::ToolResult result,
      std::vector<std::string>& warnings) const override {
    return inner_.apply_post_hooks(meta, ctx, std::move(result), warnings);
  }

  void clear() override { inner_.clear(); }
  void register_pre_hook_from(const std::string& source_id,
                              const std::string& tool_glob,
                              ::agenticdsl::PreHook hook,
                              int priority,
                              ::agenticdsl::HookErrorPolicy policy) override {
    inner_.register_pre_hook_from(source_id, tool_glob, std::move(hook), priority, policy);
  }
  void register_post_hook_from(const std::string& source_id,
                               const std::string& tool_glob,
                               ::agenticdsl::PostHook hook,
                               int priority,
                               ::agenticdsl::HookErrorPolicy policy) override {
    inner_.register_post_hook_from(source_id, tool_glob, std::move(hook), priority, policy);
  }
  void unregister_source(const std::string& source_id) override {
    inner_.unregister_source(source_id);
  }

 private:
  ::agenticdsl::IToolHookRegistry& inner_;
  std::string source_;
};

std::string next_trace_id() {
  static std::atomic<uint64_t> counter{0};
  return "pl-" + std::to_string(counter.fetch_add(1, std::memory_order_relaxed));
}

void emit_invalid_manifest(::agenticdsl::IInteractionBus* bus,
                            const std::string& path,
                            const std::vector<::agenticdsl::pdk::ValidationError>& errors) {
  if (!bus) return;
  nlohmann::json err_arr = nlohmann::json::array();
  for (const auto& e : errors) {
    err_arr.push_back({{"field", e.field},
                       {"reason", e.reason},
                       {"value", e.value},
                       {"expected", e.expected}});
  }
  nlohmann::json args{{"path", path}, {"errors", err_arr}};
  nlohmann::json meta{{"phase", "manifest_validation"},
                      {"trace_id", next_trace_id()}};
  try {
    bus->emit(::agenticdsl::EventBuilder("plugin.manifest.invalid")
                  .args(args)
                  .meta(meta)
                  .build());
  } catch (...) {
    log_warn("emit plugin.manifest.invalid threw exception (ignored)");
  }
}

void emit_missing_manifest(::agenticdsl::IInteractionBus* bus,
                            const std::string& path,
                            bool fallback_loaded) {
  if (!bus) return;
  nlohmann::json args{{"path", path}, {"fallback_loaded", fallback_loaded}};
  nlohmann::json meta{{"phase", "manifest_lookup"},
                      {"trace_id", next_trace_id()}};
  try {
    bus->emit(::agenticdsl::EventBuilder("plugin.manifest.missing")
                  .args(args)
                  .meta(meta)
                  .build());
  } catch (...) {
    log_warn("emit plugin.manifest.missing threw exception (ignored)");
  }
}

} // namespace

// === PIMPL-lite Impl (Phase 6a §4) ===
struct PluginLoader::Impl {
  // weak_ptr style: 不拥有 IInteractionBus, 由外部注入
  ::agenticdsl::IInteractionBus* bus_ = nullptr;

  // ADR-0069 §8.1: hook registry 由宿主注入 (non-owning)；nullptr ⇒ 不注册 hook
  ::agenticdsl::IToolHookRegistry* hook_registry_ = nullptr;

  // ADR-0069 §8.1（同一归属规则适用于全部扩展面）：扩展注册对象由宿主注入 (non-owning)；
  // nullptr ⇒ 不调用插件的 pdk_register_extension（零行为变化）。
  ::agenticdsl::IExtensionRegistry* extension_registry_ = nullptr;

  // manifest 缓存 (key = .so 路径, 用于 cross-validation)
  std::map<std::string, ::agenticdsl::pdk::Manifest> manifest_cache_;
};

// === PluginLoader 实现 ===

PluginLoader::PluginLoader() : impl_(std::make_unique<Impl>()) {}

PluginLoader::~PluginLoader() {
  // RAII: 析构时按 Phase 5 lifecycle 顺序清理所有已加载 handle
  //   1. 清空 provider_refs (释放 loader 持有的 weak_ptr, 不影响 caller 的 shared_ptr)
  //   2. 调用 pdk_plugin_fini (若存在, 失败仅记 ERROR 不抛异常)
  //   3. dlclose(handle)
  for (auto& lp : loaded_) {
    lp.provider_refs.clear();
    if (lp.fini_fn) {
      using PluginFiniFn = void (*)();
      auto fini_fn = reinterpret_cast<PluginFiniFn>(lp.fini_fn);
      try {
        fini_fn();
      } catch (...) {
        log_error("pdk_plugin_fini() threw exception during destructor for " +
                  std::string(lp.info.name) + " (ignored)");
      }
    }
    if (lp.handle) {
      dlclose(lp.handle);
      lp.handle = nullptr;
    }
    ::agenticdsl::emit_agent_lifecycle_event(impl_->bus_,
        ::agenticdsl::AgentLifecycleState::kTerminated,
        lp.info.name, lp.info.name, "", "", "destructor");
  }
  loaded_.clear();
}

void PluginLoader::set_interaction_bus(
    ::agenticdsl::IInteractionBus* bus) {
  impl_->bus_ = bus;
}

void PluginLoader::clear_interaction_bus() {
  impl_->bus_ = nullptr;
}

void PluginLoader::set_hook_registry(::agenticdsl::IToolHookRegistry* registry) {
  impl_->hook_registry_ = registry;
}

bool PluginLoader::any_loaded_plugin_exports_hooks() const {
  for (const auto& lp : loaded_) {
    if (lp.exports_hooks) return true;
  }
  return false;
}

void PluginLoader::set_extension_registry(
    ::agenticdsl::IExtensionRegistry* registry) {
  impl_->extension_registry_ = registry;
}

bool PluginLoader::any_loaded_plugin_exports_extension() const {
  for (const auto& lp : loaded_) {
    if (lp.exports_extension) return true;
  }
  return false;
}

std::vector<std::string> PluginLoader::get_search_paths() const {
  std::vector<std::string> paths;

  // 1. 环境变量 (最高优先级, 可指定多个路径 : 分隔)
  if (const char* env = std::getenv("HYDRAFORGE_PLUGIN_PATH")) {
    std::string s(env);
    size_t start = 0;
    while (start < s.size()) {
      size_t pos = s.find(':', start);
      if (pos == std::string::npos) {
        pos = s.size();
      }
      if (pos > start) {
        paths.push_back(s.substr(start, pos - start));
      }
      start = pos + 1;
    }
  }

  // 2. ./plugins/ (工作目录) —— Pi 4.3 / #60：受**项目信任判定**控制。
  //    未信任时该目录**不进搜索路径**（等价于不存在），不是"加载后拒绝"。
  //    用户级 `~/.hydraforge/plugins/` 与系统目录不受此开关影响。
  if (include_project_scope_) {
    paths.push_back("./plugins/");
  }

  // 3. ~/.hydraforge/plugins/ (用户目录)
  if (const char* home = std::getenv("HOME")) {
    std::string home_str(home);
    paths.push_back(home_str + "/.hydraforge/plugins/");
  }

  // 3.5 SDK 安装 prefix（可重定位：由 /proc/self/exe 推导；插件在 <root>/<name>/ 子目录）
  for (const auto& sdk_root : sdk_install_plugin_roots()) {
    paths.push_back(sdk_root);
  }

  // 4. /usr/local/lib/hydraforge/plugins/ (系统目录)
  paths.push_back("/usr/local/lib/hydraforge/plugins/");

  return paths;
}

void PluginLoader::set_include_project_scope(bool include) {
  include_project_scope_ = include;
}

bool PluginLoader::check_compatibility(const PluginInfo& info) const {
  // Dual ABI dispatch (per ADR-0041 §1.5): 接受 V1 (老 .so) + V2 (新 .so)
  for (uint32_t v : SUPPORTED_ABI_VERSIONS) {
    if (info.abi_version == v) return true;
  }
  return false;
}

// Dual ABI unified read: 读 V1 或 V2 统一返回 PluginInfoV2
// 老 V1 .so 的 dependencies 默认为空字符串
static PluginInfoV2 read_plugin_info_unified(void* info_handle) {
  // 安全读取前 4 字节 (abi_version 字段)
  uint32_t abi_version = 0;
  std::memcpy(&abi_version, info_handle, sizeof(uint32_t));

  if (abi_version == 1) {
    PluginInfoV1 raw;
    std::memcpy(&raw, info_handle, sizeof(PluginInfoV1));
    PluginInfoV2 unified{};
    unified.abi_version = raw.abi_version;
    std::strncpy(unified.name, raw.name, sizeof(unified.name));
    unified.major_version = raw.major_version;
    unified.minor_version = raw.minor_version;
    unified.patch_version = raw.patch_version;
    std::strncpy(unified.description, raw.description, sizeof(unified.description));
    std::strncpy(unified.capabilities, raw.capabilities, sizeof(unified.capabilities));
    unified.dependencies[0] = '\0';  // V1 无此字段 → 空字符串
    return unified;
  }

  // 当前版本 (V2) — 直接 memcpy
  PluginInfoV2 raw;
  std::memcpy(&raw, info_handle, sizeof(PluginInfoV2));
  return raw;
}

bool PluginLoader::apply_path_whitelist(const std::string& path) const {
  namespace fs = std::filesystem;

  // 路径规范化 (解析 symlink + ..)
  std::error_code ec;
  fs::path canonical_path = fs::weakly_canonical(fs::path{path}, ec);
  if (ec) {
    log_warn("path canonicalization failed for: " + path);
    canonical_path = fs::path{path};
  }

  std::string canonical = canonical_path.string();

  // 1. 环境变量路径: 信任 (开发者明确意图), 但仍受黑名单约束
  if (const char* env = std::getenv("HYDRAFORGE_PLUGIN_PATH")) {
    std::string s(env);
    size_t pos = 0;
    while (pos < s.size()) {
      size_t colon = s.find(':', pos);
      if (colon == std::string::npos) {
        colon = s.size();
      }
      std::string allowed = s.substr(pos, colon - pos);
      if (!allowed.empty() && allowed.back() != '/') {
        allowed += '/';
      }
      if (canonical.find(allowed) == 0) {
        return true;  // 环境变量路径 + 黑名单后续检查
      }
      pos = colon + 1;
    }
  }

  // 2. 白名单路径 (前缀匹配)
  static const std::vector<std::string> whitelist = {
    "./plugins/",
    "/usr/local/lib/hydraforge/plugins/",
  };

  for (const auto& allowed : whitelist) {
    if (canonical.find(allowed) == 0) {
      return true;
    }
  }

  // 2.5 SDK 安装 prefix 插件根（与 get_search_paths 同一推导 ⇒ 白名单与发现路径一致）
  for (const auto& sdk_root : sdk_install_plugin_roots()) {
    const std::string pref = normalized_root_prefix(sdk_root);
    if (!pref.empty() && canonical.find(pref) == 0) {
      return true;
    }
  }

  // 3. HOME 路径 (用户目录)
  if (const char* home = std::getenv("HOME")) {
    std::string user_plugins = std::string(home) + "/.hydraforge/plugins/";
    if (canonical.find(user_plugins) == 0) {
      return true;
    }
  }

  // 4. 黑名单 (敏感路径)
  static const std::vector<std::string> blacklist = {
    "/etc/", "/proc/", "/sys/", "/tmp/", "/dev/",
  };

  for (const auto& denied : blacklist) {
    if (canonical.find(denied) == 0) {
      log_warn("path in blacklist, rejected: " + canonical);
      return false;  // 黑名单优先
    }
  }

  // 5. 未在白名单: 拒绝
  log_warn("path not in whitelist, rejected: " + canonical);
  return false;
}

bool PluginLoader::load_so(const std::string& path,
                           ::agenticdsl::IToolRegistry& registry,
                           bool strict_version,
                           bool require_manifest) {
  // Phase 6a §4: manifest-first 加载流程
  // Step A: find manifest
  auto manifest_path = ::agenticdsl::pdk::ManifestFinder::find(path);
  if (manifest_path) {
    // Step B: validate manifest
    std::ifstream f(*manifest_path);
    std::stringstream ss;
    ss << f.rdbuf();
    auto validation = ::agenticdsl::pdk::ManifestValidator::validate(ss.str());
    if (!validation.valid) {
      log_error("manifest validation failed for " + path + ": invalid pdk_manifest.json");
      emit_invalid_manifest(impl_->bus_, path, validation.errors);
      return false;  // Reject before dlopen
    }
    // Cache manifest for cross-validation
    impl_->manifest_cache_[path] = *validation.manifest;
  } else if (require_manifest) {
    log_error("manifest not found for " + path + " but require_manifest=true");
    emit_missing_manifest(impl_->bus_, path, /*fallback_loaded=*/false);
    return false;  // Reject - no manifest found
  } else {
    log_warn("manifest not found for " + path + " (legacy .so, continuing without validation)");
    emit_missing_manifest(impl_->bus_, path, /*fallback_loaded=*/true);
  }

  // 1. 路径白名单检查 (Layer 1 安全)
  if (!apply_path_whitelist(path)) {
    log_error("path rejected by whitelist: " + path);
    return false;
  }

  // 2. dlopen (RTLD_NOW: 立即解析所有符号, RTLD_LOCAL: 局部符号可见性)
  void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!handle) {
    log_error("dlopen failed for " + path + ": " + dlerror());
    return false;
  }

  // 3. 读取 PluginInfo (dlsym 后零代码执行)
  auto* info_handle = dlsym(handle, "pdk_plugin_info");
  if (!info_handle) {
    log_error("dlsym pdk_plugin_info failed for " + path + ": " + dlerror());
    dlclose(handle);
    return false;
  }

  // 3.5 Dual ABI dispatch: 读 V1/V2 统一为 PluginInfoV2
  PluginInfoV2 info = read_plugin_info_unified(info_handle);

  // 3.6 Phase 6a §4: cross-validate manifest abi_version vs PluginInfo abi_version
  auto it = impl_->manifest_cache_.find(path);
  if (it != impl_->manifest_cache_.end()) {
    const auto& m = it->second;
    if (m.abi_version != info.abi_version) {
      log_warn("abi_version mismatch: manifest=" + std::to_string(m.abi_version) +
                " plugin=" + std::to_string(info.abi_version) +
                " for " + path + " (PluginInfo wins per ADR-0052 §决策 4)");
    }
    // Erase from cache after cross-validation (not stored in LoadedPlugin)
    impl_->manifest_cache_.erase(it);
  }

  // 4. ABI 版本检查
  if (!check_compatibility(info)) {
    std::ostringstream oss;
    oss << "ABI version mismatch: plugin=" << info.abi_version
        << " runtime=" << CURRENT_ABI_VERSION << " (path=" << path << ")";
    if (strict_version) {
      log_error(oss.str());
      dlclose(handle);
      return false;
    }
    log_warn(oss.str() + " (non-strict, continuing)");
  }

  // 5. 读取 register_tools 函数
  using RegisterFn = void (*)(::agenticdsl::IToolRegistry&);
  auto register_fn = reinterpret_cast<RegisterFn>(
      dlsym(handle, "pdk_register_tools"));
  if (!register_fn) {
    log_error("dlsym pdk_register_tools failed for " + path + ": " + dlerror());
    dlclose(handle);
    return false;
  }

  // 6. 调用 register_tools
  register_fn(registry);

  // 6.5 ADR-0069 §8.1 / §8.3：hook 注册符号（可选）。
  //     registry 由**宿主**注入并经本 loader 转发；loader 绝不自建 registry
  //     （自建会把治理开关的所有权从宿主转移给插件，ADR-0069 §8.1 明文否决）。
  using RegisterHooksFn = void (*)(::agenticdsl::IToolHookRegistry&);
  auto* register_hooks_fn = reinterpret_cast<RegisterHooksFn>(
      dlsym(handle, "pdk_register_hooks"));
  if (register_hooks_fn != nullptr) {
    if (impl_->hook_registry_ != nullptr) {
      // 2026-12-18：经来源代理注册 ⇒ unload 时可只撤销本插件的 hook
      // （直接传裸 registry 会让 hook 永久留在宿主里，dlclose 后即悬垂）。
      SourcedHookRegistry sourced(*impl_->hook_registry_, std::string(info.name));
      register_hooks_fn(sourced);
      log_info("pdk_register_hooks() called for " + path);
    } else {
      // 不 fail：未注入 = 零行为变化；但要留痕（否则插件声明的治理意图静默作废）。
      log_warn("plugin " + std::string(info.name) +
               " exports pdk_register_hooks but no IToolHookRegistry was injected "
               "(ADR-0069 §8.1) — hooks not registered");
    }
  }

  // 6.6 ADR-0069 §8.1 / §8.3：扩展注册符号（可选）。
  //     registry 由**宿主**注入并经本 loader 转发；loader 绝不自建 registry
  //     （与 hook 面同一条归属规则，见 ADR-0069 §8.2「归属规则对 D3-A 全部扩展面生效」）。
  using RegisterExtensionFn = void (*)(::agenticdsl::IExtensionRegistry&);
  auto* register_extension_fn = reinterpret_cast<RegisterExtensionFn>(
      dlsym(handle, "pdk_register_extension"));
  if (register_extension_fn != nullptr) {
    if (impl_->extension_registry_ != nullptr) {
      register_extension_fn(*impl_->extension_registry_);
      log_info("pdk_register_extension() called for " + path);
    } else {
      // 不 fail：未注入 = 零行为变化；但要留痕（否则插件声明的扩展意图静默作废）。
      log_warn("plugin " + std::string(info.name) +
               " exports pdk_register_extension but no IExtensionRegistry was injected "
               "(ADR-0069 §8.1) — extension handlers not registered");
    }
  }

  // 7. 新增 Phase 5 符号查找 (三者均为可选)
  using CreateLLMProviderFn = std::shared_ptr<::agenticdsl::ILLMProvider>(*)(const void*);
  auto* create_llm_provider_fn =
      reinterpret_cast<CreateLLMProviderFn>(dlsym(handle, "pdk_create_llm_provider"));

  using PluginInitFn = bool (*)();
  auto* init_fn = reinterpret_cast<PluginInitFn>(dlsym(handle, "pdk_plugin_init"));

  using PluginFiniFn = void (*)();
  auto* fini_fn = reinterpret_cast<PluginFiniFn>(dlsym(handle, "pdk_plugin_fini"));

  // 8. 调用 pdk_plugin_init (若存在)
  if (init_fn) {
    if (!init_fn()) {
      log_error("pdk_plugin_init failed for " + path + ": init returned false");
      ::agenticdsl::emit_agent_lifecycle_event(impl_->bus_,
          ::agenticdsl::AgentLifecycleState::kError, info.name, info.name,
          "", "INIT_FAILED", "pdk_plugin_init returned false");
      dlclose(handle);
      return false;
    }
    log_info("pdk_plugin_init() called successfully for " + path);
    ::agenticdsl::emit_agent_lifecycle_event(impl_->bus_,
        ::agenticdsl::AgentLifecycleState::kSpawned, info.name, info.name,
        std::to_string(info.major_version) + "." +
        std::to_string(info.minor_version) + "." +
        std::to_string(info.patch_version));
  }

  // 9. 记录到 loaded_ 列表
  LoadedPlugin lp;
  lp.handle = handle;
  lp.info = info;  // POD 拷贝 (PluginInfoV2 = PluginInfo)
  lp.path = path;
lp.create_llm_provider_fn = reinterpret_cast<void*>(create_llm_provider_fn);  // 可选, 缓存指针
lp.fini_fn = reinterpret_cast<void*>(fini_fn);  // 可选, 缓存指针
  lp.exports_hooks = (register_hooks_fn != nullptr);
  lp.exports_extension = (register_extension_fn != nullptr);
  loaded_.push_back(lp);

  log_info("loaded plugin: " + std::string(info.name) +
           " v" + std::to_string(info.major_version) + "." +
           std::to_string(info.minor_version) + "." +
           std::to_string(info.patch_version));
  return true;
}

std::size_t PluginLoader::load_all(::agenticdsl::IToolRegistry& registry) {
  std::size_t total_loaded = 0;

  auto paths = get_search_paths();
  for (const auto& search_path : paths) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path search_dir{search_path};
    if (!fs::exists(search_dir, ec) || !fs::is_directory(search_dir, ec)) {
      continue;  // 路径不存在或非目录, 跳过
    }

    // 候选 *.so：目录本身 + **一层子目录**（SDK 安装布局是 lib/pdk/<name>/libX.so）
    std::vector<fs::path> candidates;
    auto collect_so = [&](const fs::path& d) {
      std::error_code iter_ec;
      for (const auto& entry : fs::directory_iterator{d, iter_ec}) {
        if (iter_ec) break;
        if (!entry.is_regular_file(iter_ec)) continue;
        if (entry.path().extension() == ".so") candidates.push_back(entry.path());
      }
    };
    collect_so(search_dir);
    for (const auto& entry : fs::directory_iterator{search_dir, ec}) {
      if (ec) break;
      if (entry.is_directory(ec)) collect_so(entry.path());
    }
    std::sort(candidates.begin(), candidates.end());

    for (const auto& path : candidates) {
      std::string path_str = path.string();
      if (load_so(path_str, registry, true)) {
        total_loaded++;
      }
    }
  }

  // Phase 5: 依赖验证 (post-load, MVP: 循环检测 + 缺失依赖报错)
  if (total_loaded > 0) {
    std::vector<std::pair<std::string, std::string>> plugin_deps;
    plugin_deps.reserve(loaded_.size());
    for (const auto& lp : loaded_) {
      plugin_deps.emplace_back(std::string(lp.info.name),
                               std::string(lp.info.dependencies));
    }

    auto [missing, circular] = validate_dependencies(plugin_deps);
    for (const auto& err : missing) {
      log_error("dependency validation: " + err);
    }
    for (const auto& err : circular) {
      log_error("dependency validation: " + err);
    }
  }

  return total_loaded;
}

std::vector<PluginInfo> PluginLoader::list_loaded() const {
  std::vector<PluginInfo> result;
  result.reserve(loaded_.size());
  for (const auto& lp : loaded_) {
    result.push_back(lp.info);  // POD 拷贝
  }
  return result;
}

bool PluginLoader::unload_plugin(const std::string& name) {
  for (auto it = loaded_.begin(); it != loaded_.end(); ++it) {
    if (std::string(it->info.name) == name) {
      // Phase 5 lifecycle (per REQ-PL-IPD-002 Scenario "lifecycle 顺序保证"):
      //   1. 释放 loader 持有的 shared_ptr<ILLMProvider> (weak_ptr refs 不阻塞)
      //   2. 调用 pdk_plugin_fini (失败仅记 ERROR, 不抛异常)
      //   3. 从 loaded_ 移除
      //   4. dlclose(handle)
      it->provider_refs.clear();

      if (it->fini_fn) {
        using PluginFiniFn = void (*)();
        auto fini_fn = reinterpret_cast<PluginFiniFn>(it->fini_fn);
        try {
          fini_fn();
          log_info("pdk_plugin_fini() called for " + name);
        } catch (...) {
          log_error("pdk_plugin_fini() threw exception for " + name + " (ignored)");
        }
      }
      ::agenticdsl::emit_agent_lifecycle_event(impl_->bus_,
          ::agenticdsl::AgentLifecycleState::kTerminated,
          it->info.name, it->info.name);

      void* handle = it->handle;
      const std::string plugin_name(it->info.name);
      loaded_.erase(it);

      // 2026-12-18：dlclose 之前必须撤销本插件注册的 hook（ADR-0069 §7 条件 6）。
      // 此前只靠宿主手动 clear()，任何遗漏的路径都会在 dlclose 后留下悬垂可调用体。
      if (impl_->hook_registry_ != nullptr) {
        impl_->hook_registry_->unregister_source(plugin_name);
      }

      if (handle) {
        dlclose(handle);
      }
      log_info("unloaded plugin: " + name);
      return true;
    }
  }
  log_warn("plugin not found for unload: " + name);
  return false;
}

std::shared_ptr<::agenticdsl::ILLMProvider>
PluginLoader::create_llm_provider(const std::string& plugin_name,
                                  const void* config) {
  // Pi #52：**统一注册面优先** —— 插件经 `pdk_register_extension` 注册的 provider 工厂
  // （宿主注入的扩展注册对象）先被 consulted；未注册 ⇒ 回落到既有
  // `pdk_create_llm_provider` 符号（ABI 兼容路径）。
  // ⚠️ 两条路径**同一份语义**（按插件名取工厂），不是两套存储。
  if (impl_->extension_registry_ != nullptr) {
    auto factory = impl_->extension_registry_->extension_provider_factory(plugin_name);
    if (factory) {
      auto provider = factory(config);
      if (provider) {
        for (auto& lp : loaded_) {
          if (std::string(lp.info.name) == plugin_name) {
            lp.provider_refs.push_back(provider);
            break;
          }
        }
      }
      return provider;
    }
  }

  for (auto& lp : loaded_) {
    if (std::string(lp.info.name) != plugin_name) continue;

    if (!lp.create_llm_provider_fn) {
      return nullptr;
    }
    using CreateLLMProviderFn =
        std::shared_ptr<::agenticdsl::ILLMProvider>(*)(const void*);
    auto fn = reinterpret_cast<CreateLLMProviderFn>(lp.create_llm_provider_fn);
    auto provider = fn(config);
    if (provider) {
      lp.provider_refs.push_back(provider);
    }
    return provider;
  }
  throw std::runtime_error("plugin " + plugin_name + " unloaded");
}

std::pair<std::vector<std::string>, std::vector<std::string>>
PluginLoader::validate_dependencies(
    const std::vector<std::pair<std::string, std::string>>& plugin_deps) {
  std::vector<std::string> missing_errors;
  std::vector<std::string> circular_errors;

  if (plugin_deps.empty()) {
    return {missing_errors, circular_errors};
  }

  // 构建 name → deps 的 map (用于后续查找)
  std::map<std::string, std::vector<std::string>> dep_map;
  for (const auto& [name, deps_str] : plugin_deps) {
    dep_map[name] = split_dependencies(deps_str.c_str());
  }

  // 1. 缺失依赖检测：每个 plugin 的每个依赖项必须在 loaded plugin 集合中
  std::set<std::string> known_names;
  for (const auto& [name, _] : plugin_deps) {
    known_names.insert(name);
  }

  for (const auto& [name, deps_str] : plugin_deps) {
    auto deps = split_dependencies(deps_str.c_str());
    for (const auto& dep : deps) {
      if (known_names.find(dep) == known_names.end()) {
        std::ostringstream oss;
        oss << "plugin '" << name << "' depends on '" << dep
            << "' which is not loaded";
        missing_errors.push_back(oss.str());
      }
    }
  }

  // 2. 循环依赖检测：A 依赖 B 且 B 依赖 A
  std::vector<std::string> plugin_names;
  for (const auto& [name, _] : plugin_deps) {
    plugin_names.push_back(name);
  }

  for (size_t i = 0; i < plugin_names.size(); ++i) {
    for (size_t j = i + 1; j < plugin_names.size(); ++j) {
      const auto& name_a = plugin_names[i];
      const auto& name_b = plugin_names[j];

      auto it_a = dep_map.find(name_a);
      auto it_b = dep_map.find(name_b);
      if (it_a == dep_map.end() || it_b == dep_map.end()) continue;

      bool a_depends_on_b = std::find(it_a->second.begin(), it_a->second.end(),
                                      name_b) != it_a->second.end();
      bool b_depends_on_a = std::find(it_b->second.begin(), it_b->second.end(),
                                      name_a) != it_b->second.end();

      if (a_depends_on_b && b_depends_on_a) {
        std::ostringstream oss;
        oss << "circular dependency detected: '" << name_a << "' ↔ '" << name_b << "'";
        circular_errors.push_back(oss.str());
      }
    }
  }

  return {missing_errors, circular_errors};
}

} // namespace hydraforge

#else  // !__linux__

// 非 Linux 平台: PluginLoader 为 stub 实现, 所有方法返回失败或空结果
// 跨平台 dlopen 抽象见 ADR-0022 Phase 2
namespace hydraforge {

PluginLoader::PluginLoader() : impl_(std::make_unique<Impl>()) {}
PluginLoader::~PluginLoader() = default;
std::vector<std::string> PluginLoader::get_search_paths() const { return {}; }
bool PluginLoader::check_compatibility(const PluginInfo& /*info*/) const { return false; }
bool PluginLoader::apply_path_whitelist(const std::string& /*path*/) const { return false; }
bool PluginLoader::load_so(const std::string& /*path*/,
                           ::agenticdsl::IToolRegistry& /*registry*/,
                           bool /*strict_version*/,
                           bool /*require_manifest*/) { return false; }
std::size_t PluginLoader::load_all(::agenticdsl::IToolRegistry& /*registry*/) { return 0; }
std::vector<PluginInfo> PluginLoader::list_loaded() const { return {}; }
bool PluginLoader::unload_plugin(const std::string& /*name*/) { return false; }
std::shared_ptr<::agenticdsl::ILLMProvider>
PluginLoader::create_llm_provider(const std::string& /*plugin_name*/,
                                  const void* /*config*/) {
  return nullptr;
}
std::pair<std::vector<std::string>, std::vector<std::string>>
PluginLoader::validate_dependencies(
    const std::vector<std::pair<std::string, std::string>>& /*plugin_deps*/) {
  return {};
}
void PluginLoader::set_interaction_bus(::agenticdsl::IInteractionBus* /*bus*/) {}
void PluginLoader::clear_interaction_bus() {}
void PluginLoader::set_hook_registry(::agenticdsl::IToolHookRegistry* /*registry*/) {}
bool PluginLoader::any_loaded_plugin_exports_hooks() const { return false; }
void PluginLoader::set_extension_registry(
    ::agenticdsl::IExtensionRegistry* /*registry*/) {}
bool PluginLoader::any_loaded_plugin_exports_extension() const { return false; }

} // namespace hydraforge

#endif  // __linux__