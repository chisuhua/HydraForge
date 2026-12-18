// include/agenticdsl/contract/itool_hook_registry.h
// 功能描述：ToolCoordinator 工具调用链 pre/post hook L3 契约
// 设计依据：ADR-0069 §决策 3 / ADR-0043 tool_glob 约定
// 作者：AgenticDSL Phase 6 / adr-0069-tool-coordinator-hooks change
// 最后修改日期：2026-08-04
#pragma once

#include "common/policy/execution_policy.h"  // ToolMetadata, ToolCallContext
#include "core/types/tool_result.h"          // ToolResult

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace agenticdsl {

enum class HookErrorPolicy { FailClosed, FailOpen };

struct PreHookResult {
  enum Action { Continue, Deny, ModifyArgs } action = Continue;
  std::unordered_map<std::string, std::string> modified_args;
  std::string deny_reason;
};

struct PostHookResult {
  bool modify_result = false;
  ToolResult modified_result;
};

using PreHook = std::function<PreHookResult(
    const ToolMetadata&,
    const ToolCallContext&,
    const std::unordered_map<std::string, std::string>& args)>;

using PostHook = std::function<PostHookResult(
    const ToolMetadata&,
    const ToolCallContext&,
    const ToolResult&)>;

class IToolHookRegistry {
 public:
  virtual ~IToolHookRegistry() = default;

  virtual void register_pre_hook(const std::string& tool_glob,
                                 PreHook hook,
                                 int priority,
                                 HookErrorPolicy policy) = 0;

  virtual void register_post_hook(const std::string& tool_glob,
                                  PostHook hook,
                                  int priority,
                                  HookErrorPolicy policy) = 0;

  // Execute matching pre-hooks in priority order and return the final action.
  // `warnings` accumulates FailOpen exception messages.
  virtual PreHookResult apply_pre_hooks(
      const ToolMetadata& meta,
      const ToolCallContext& ctx,
      const std::unordered_map<std::string, std::string>& args,
      std::vector<std::string>& warnings) const = 0;

  // Execute matching post-hooks in priority order and return the final result.
  // FailClosed exceptions become an error ToolResult; FailOpen exceptions are
  // recorded in `warnings` and the original result is returned.
  virtual ToolResult apply_post_hooks(
      const ToolMetadata& meta,
      const ToolCallContext& ctx,
      ToolResult result,
      std::vector<std::string>& warnings) const = 0;

  // 清空所有已注册 hook。
  //
  // 契约（ADR-0069 §决策 7 条件 6）：hook 是插件 `.so` 内的函数指针（封装在 std::function 里），
  // 宿主在 `dlclose` 插件**之前**必须清空 registry，否则残留的可调用体会指向已卸载的代码。
  // 默认 no-op 是为了不破坏既有实现（接口是纯虚的，新增纯虚会打断所有 mock）；
  // 真实实现（ToolHookRegistry）必须覆盖为真正清空。
  virtual void clear() {}

  // ===== 来源可撤销注册（2026-12-18，把上面条件 6 机制化）=====
  //
  // 背景：只靠「宿主记得手动 clear()」时，任何一条遗漏的卸载路径都会在 dlclose 后留下
  // 悬垂可调用体（实测：pdk_chat_demo 的三条早退路径都没 clear，而 budget_agent 确实
  // 注册了 pre-hook）⇒ 让 **loader** 能按来源撤销，而不是要求每个宿主记得清空。
  //
  // ⚠ 默认实现转调既有 register_* / no-op ⇒ 不感知来源的旧实现行为不变
  //   （与 clear() 同一 ABI 兼容策略：追加在末尾，不改既有槽位）。
  virtual void register_pre_hook_from(const std::string& source_id,
                                      const std::string& tool_glob,
                                      PreHook hook,
                                      int priority,
                                      HookErrorPolicy policy) {
    (void)source_id;
    register_pre_hook(tool_glob, std::move(hook), priority, policy);
  }

  virtual void register_post_hook_from(const std::string& source_id,
                                       const std::string& tool_glob,
                                       PostHook hook,
                                       int priority,
                                       HookErrorPolicy policy) {
    (void)source_id;
    register_post_hook(tool_glob, std::move(hook), priority, policy);
  }

  // 撤销某来源注册的全部 hook（其他来源与无来源的不受影响）。
  virtual void unregister_source(const std::string& /*source_id*/) {}
};

}  // namespace agenticdsl

// ADR-0069 §8.3：hook 注册符号的 canonical ABI 声明。
//
// 插件 MUST include 本头并定义该符号（不再是各插件自行 `extern "C"` 声明）；
// registry 由**宿主**拥有并经 PluginLoader 转发（§8.1：loader 只负责加载，不自建 registry）。
extern "C" void pdk_register_hooks(::agenticdsl::IToolHookRegistry& registry);

