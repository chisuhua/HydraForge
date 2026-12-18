// src/common/tools/secure_tool_registry.cpp
// 文件头注释
// 功能描述：SecureToolRegistry 装饰器实现（ADR-0004 §5 最小实施）
//          同步路径：check_security → ToolRegistry::call_tool 透传
//          安全检查项：
//            1. disabled_tools_ 黑名单 → PermissionDenied
//            2. 工具未注册 → ToolNotRegistered
//            3. 工具名 "fs." 前缀 + args["path"] → PathPolicy.check
//            4. 工具名 "shell.exec" + args["command"] → ShellGuard.is_dangerous
// 关联：ToolRegistry（被装饰对象）通过 ToolRegistry& 或 shared_ptr 传入
// 设计依据：ADR-0004 (ToolRegistry 安全模型) §5
// 作者：docs-code-drift-audit-2026-06 change
// 最后修改日期：2026-06-13

#include "agenticdsl/tools/secure_tool_registry.h"

#include "common/tools/registry.h"
#include "common/policy/dangerous_patterns.h"  // 2026-12-18: 命令类参数键单一清单

#include <utility>

namespace agenticdsl {

// =====================================================================
// 构造
// =====================================================================

SecureToolRegistry::SecureToolRegistry(ToolRegistry& registry)
    : registry_ref_(&registry),
      registry_holder_(&registry, [](ToolRegistry*) { /* no-op deleter for non-owning */ }) {
  // 当以引用构造时，holder 仅观察生命周期（引用由调用方保证）
}

SecureToolRegistry::SecureToolRegistry(std::shared_ptr<ToolRegistry> registry)
    : registry_shared_(std::move(registry)),
      registry_holder_(registry_shared_) {
  registry_ref_ = registry_shared_.get();
}

// =====================================================================
// 安全管理 API
// =====================================================================

void SecureToolRegistry::disable_tool(const std::string& tool_name) {
  std::lock_guard<std::mutex> lock(mutex_);
  disabled_tools_[tool_name] = true;
}

void SecureToolRegistry::enable_tool(const std::string& tool_name) {
  std::lock_guard<std::mutex> lock(mutex_);
  disabled_tools_.erase(tool_name);
}

bool SecureToolRegistry::is_disabled(const std::string& tool_name) const {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = disabled_tools_.find(tool_name);
  return it != disabled_tools_.end() && it->second;
}

void SecureToolRegistry::set_path_policy(const std::string& tool_name, PathPolicy policy) {
  std::lock_guard<std::mutex> lock(mutex_);
  tool_policies_[tool_name] = std::move(policy);
}

PathPolicy SecureToolRegistry::get_path_policy(const std::string& tool_name) const {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = tool_policies_.find(tool_name);
  if (it != tool_policies_.end()) {
    return it->second;  // 拷贝
  }
  return default_policy_;
}

void SecureToolRegistry::set_default_path_policy(PathPolicy policy) {
  std::lock_guard<std::mutex> lock(mutex_);
  default_policy_ = std::move(policy);
}

PathPolicy SecureToolRegistry::get_default_path_policy() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return default_policy_;
}

// =====================================================================
// 内部：安全检查
// =====================================================================

std::optional<SecurityError> SecureToolRegistry::check_security(
    const std::string& tool_name,
    const std::unordered_map<std::string, std::string>& args) const {
  // Step 1: 禁用黑名单
  if (is_disabled(tool_name)) {
    return SecurityError{
        SecurityError::Code::PermissionDenied,
        "Tool '" + tool_name + "' is disabled by security policy",
        tool_name,
        "disabled=true"
    };
  }

  // Step 2: 工具注册检查（必须先有 base registry 引用）
  if (!registry_ref_) {
    return SecurityError{
        SecurityError::Code::ToolNotRegistered,
        "Internal: registry_ref_ is null",
        tool_name,
        "no_base_registry"
    };
  }
  if (!registry_ref_->has_tool(tool_name)) {
    return SecurityError{
        SecurityError::Code::ToolNotRegistered,
        "Tool '" + tool_name + "' is not registered",
        tool_name,
        "not_in_registry"
    };
  }

  // Step 3: 文件系统工具 → 路径策略
  // 启发式：工具名以 "fs." 开头 + args 含 "path" 键 → 走 PathPolicy
  if (tool_name.rfind("fs.", 0) == 0) {
    auto path_it = args.find("path");
    if (path_it != args.end()) {
      PathPolicy policy = get_path_policy(tool_name);
      auto result = policy.check(path_it->second);
      if (!result.allowed) {
        return SecurityError{
            SecurityError::Code::PathViolation,
            "Path '" + path_it->second + "' " + result.reason,
            tool_name,
            result.matched_denied.value_or("unknown")
        };
      }
    }
  }

  // Step 4: Shell 工具 → 危险命令检测
  // 工具名是 shell 命令执行器 + args 含命令类键 → 走 ShellGuard。
  // ⚠ 2026-12-18：真实注册名是 "shell/exec"（斜杠），此前后只认 "shell.exec"（点）
  //   ⇒ 守卫对真实工具恒不生效（实测同一命令两种名字一放一拦）。两种写法都认。
  const bool is_shell_exec_tool = (tool_name == "shell.exec" || tool_name == "shell/exec");
  if (is_shell_exec_tool) {
    for (const auto key : policy::DangerousPatterns::kCommandArgKeys) {
      auto cmd_it = args.find(std::string(key));
      if (cmd_it == args.end()) continue;
      if (ShellGuard::is_dangerous(cmd_it->second)) {
        return SecurityError{
            SecurityError::Code::DangerousCommand,
            "Shell command contains dangerous pattern",
            tool_name,
            cmd_it->second
        };
      }
    }
  }

  return std::nullopt;  // 全部通过
}

// =====================================================================
// 公开调用入口
// =====================================================================

SecureToolRegistry::Result SecureToolRegistry::call_direct(
    const std::string& tool_name,
    const std::unordered_map<std::string, std::string>& args) {
  // Step 1: 安全检查
  if (auto err = check_security(tool_name, args)) {
    Result r;
    r.allowed = false;
    r.error = std::move(*err);
    return r;
  }

  // Step 2: 透传
  return call_passthrough(tool_name, args);
}

SecureToolRegistry::Result SecureToolRegistry::call_passthrough(
    const std::string& tool_name,
    const std::unordered_map<std::string, std::string>& args) {
  // disabled 检查仍生效（passthrough 不绕过黑名单）
  if (is_disabled(tool_name)) {
    Result r;
    r.allowed = false;
    r.error = SecurityError{
        SecurityError::Code::PermissionDenied,
        "Tool '" + tool_name + "' is disabled",
        tool_name,
        "disabled=true"
    };
    return r;
  }

  if (!registry_ref_ || !registry_ref_->has_tool(tool_name)) {
    Result r;
    r.allowed = false;
    r.error = SecurityError{
        SecurityError::Code::ToolNotRegistered,
        "Tool '" + tool_name + "' is not registered",
        tool_name,
        "not_in_registry"
    };
    return r;
  }

  // 透传：try/catch 吸收 ToolRegistry 内部异常
  try {
    Result r;
    r.allowed = true;
    r.payload = registry_ref_->call_tool(tool_name, args);
    return r;
  } catch (const std::exception& e) {
    Result r;
    r.allowed = false;
    r.error = SecurityError{
        SecurityError::Code::Unknown,
        std::string("Tool execution exception: ") + e.what(),
        tool_name,
        "exception_caught"
    };
    return r;
  }
}

// =====================================================================
// IToolRegistry 9 override 实现 (P1.T2 新增, 委托式多继承)
// =====================================================================

// 基础查询 (3)

// 注: has_tool 在 SecureToolRegistry 中需要返回 "未禁用且已注册" 的复合状态
// 为保持装饰器语义, 仍返回 wrapped ToolRegistry 的 has_tool (调用方需结合 is_disabled 自行判断)
bool SecureToolRegistry::has_tool(const std::string& name) const {
  return registry_ref_ && registry_ref_->has_tool(name);
}

namespace {
nlohmann::json secure_error_to_json(const SecureToolRegistry::Result& r) {
  nlohmann::json err;
  err["success"] = false;
  err["error_code"] = static_cast<int>(r.error.code);
  err["error_message"] = r.error.message;
  err["tool_name"] = r.error.tool_name;
  err["details"] = r.error.details;
  return err;
}
}  // namespace

nlohmann::json SecureToolRegistry::call_tool(
    const std::string& name,
    const std::unordered_map<std::string, std::string>& args) {
  // 走 call_direct 走安全检查, 然后 Result.allowed + payload → json 转换
  Result r = call_direct(name, args);
  if (r.allowed) {
    return r.payload;
  }
  // 安全检查失败: 返回结构化错误 JSON
  return secure_error_to_json(r);
}

nlohmann::json SecureToolRegistry::call_tool_with_context(
    const std::string& name,
    const std::unordered_map<std::string, std::string>& args,
    const ToolCallContext& ctx) {
  // 2026-12-09：安全层语义与 call_tool 完全一致，只是把 context 透传给 wrapped registry
  // （否则经 SecureToolRegistry 调用会丢掉 stream_chunk ⇒ 增量静默消失）。
  if (auto err = check_security(name, args)) {
    Result r;
    r.allowed = false;
    r.error = std::move(*err);
    return secure_error_to_json(r);
  }
  if (is_disabled(name)) {
    Result r;
    r.allowed = false;
    r.error = SecurityError{SecurityError::Code::PermissionDenied,
                            "Tool '" + name + "' is disabled", name, "disabled=true"};
    return secure_error_to_json(r);
  }
  if (!registry_ref_ || !registry_ref_->has_tool(name)) {
    Result r;
    r.allowed = false;
    r.error = SecurityError{SecurityError::Code::ToolNotRegistered,
                            "Tool '" + name + "' is not registered", name,
                            "not_in_registry"};
    return secure_error_to_json(r);
  }
  try {
    return registry_ref_->call_tool_with_context(name, args, ctx);
  } catch (const std::exception& e) {
    Result r;
    r.allowed = false;
    r.error = SecurityError{SecurityError::Code::Unknown,
                            std::string("Tool execution exception: ") + e.what(), name,
                            "exception_caught"};
    return secure_error_to_json(r);
  }
}

std::vector<std::string> SecureToolRegistry::list_tools() const {
  if (registry_ref_) {
    return registry_ref_->list_tools();
  }
  return {};
}

std::vector<std::pair<std::string, ToolMetadata>>
SecureToolRegistry::list_metadata() const {
  if (registry_ref_) {
    return registry_ref_->list_metadata();
  }
  return {};
}

// 函数工具注册 (1, 模板桥接 — 委托到 wrapped ToolRegistry)

void SecureToolRegistry::register_tool_function(std::string name, ToolMetadata meta, ToolFunc fn) {
  if (registry_ref_) {
    registry_ref_->register_tool_function(std::move(name), std::move(meta), std::move(fn));
  }
}

void SecureToolRegistry::register_tool_function_contextual(std::string name, ToolMetadata meta,
                                                           ToolFuncContextual fn) {
  if (registry_ref_) {
    registry_ref_->register_tool_function_contextual(std::move(name), std::move(meta),
                                                     std::move(fn));
  }
}

void SecureToolRegistry::unregister_tool_function(const std::string& name) {
  // D2: disabled 工具静默拒绝 unregister (与 call_direct disabled 语义一致)
  if (is_disabled(name)) {
    return;
  }
  if (registry_ref_) {
    registry_ref_->unregister_tool_function(name);
  }
}

// LLM 工具管理 (4) — 全部委托到 wrapped ToolRegistry (LLM 工具不涉及安全检查)

void SecureToolRegistry::register_llm_tool(
    std::string name,
    std::unique_ptr<ILLMTool> tool,
    const LLMParams& default_params) {
  if (registry_ref_) {
    registry_ref_->register_llm_tool(std::move(name), std::move(tool), default_params);
  }
}

bool SecureToolRegistry::is_llm_tool(const std::string& name) const {
  return registry_ref_ && registry_ref_->is_llm_tool(name);
}

const LLMParams& SecureToolRegistry::get_llm_params(const std::string& name) const {
  if (!registry_ref_) {
    static const LLMParams kEmpty{};
    return kEmpty;
  }
  return registry_ref_->get_llm_params(name);
}

nlohmann::json SecureToolRegistry::call_llm_tool(
    const std::string& name,
    const std::string& prompt,
    const LLMParams& params) {
  if (registry_ref_) {
    return registry_ref_->call_llm_tool(name, prompt, params);
  }
  return nlohmann::json{{"error", "registry_ref_ is null"}};
}

// 流式扩展 (2026-12-11, Q2①) — 委托到 wrapped registry；
// wrapped 不实现流式扩展 ⇒ 返回失败（**不流**，调用方自然回退既有路径）。

LlmStreamOutcome SecureToolRegistry::call_llm_tool_stream(
    const std::string& name, const std::string& prompt, const LLMParams& params,
    const std::function<void(std::string)>& on_chunk) {
  if (registry_ref_) {
    if (auto* streaming = dynamic_cast<IToolRegistryStreaming*>(registry_ref_)) {
      return streaming->call_llm_tool_stream(name, prompt, params, on_chunk);
    }
  }
  return LlmStreamOutcome{false, "streaming is not supported by the wrapped registry", 0,
                          LlmDeliveryMode::kOneShot, false};
}

bool SecureToolRegistry::supports_llm_streaming(const std::string& name) const {
  if (!registry_ref_) return false;
  if (auto* streaming = dynamic_cast<const IToolRegistryStreaming*>(registry_ref_)) {
    return streaming->supports_llm_streaming(name);
  }
  return false;
}

// 成本回调 (1) — 委托到 wrapped ToolRegistry

void SecureToolRegistry::set_cost_callback(CostCallback cb) {
  if (registry_ref_) {
    registry_ref_->set_cost_callback(std::move(cb));
  }
}

} // namespace agenticdsl
