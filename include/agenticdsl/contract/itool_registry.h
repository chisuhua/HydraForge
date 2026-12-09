// agenticdsl/contract/itool_registry.h
// 文件头注释
// 功能描述：IToolRegistry 抽象接口 — Phase 1 P1 引擎解耦 (ADR-0019 §1.4 退出标准)
//          替代 engine.h 直接 include common/tools/registry.h
//          工具注册表抽象：屏蔽 ToolRegistry 完整类型依赖
// 设计依据：ADR-0004 (ToolRegistry 安全模型) + ADR-0019 §1.4 + ADR-0023 §C.3
//          + openspec/changes/2026-06-15-residual-engine-h-decoupling T2
// 作者：AgenticDSL Phase 1 P1.T2
// 最后修改日期：2026-06-18
#pragma once

#include "common/llm/llm_tool.h"       // ILLMTool 定义 (T2 hotfix: 实际在 llm_tool.h, 不是 llm_types.h)
#include "common/llm/llm_types.h"      // LLMParams / Result
#include "common/policy/execution_policy.h"  // ToolMetadata definition (P1.T2)

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

namespace agenticdsl {

/**
 * @brief 工具注册表抽象接口 (ADR-0023 §C.3 标准化)
 *
 * 包含 12 个虚函数 (P1.T2 v3 9 个 + C4 Phase 4.0 DB1 unregister_tool_function
 * + 2026-12-09 两个带默认实现的扩展入口: register_tool_function_contextual /
 * call_tool_with_context) 外加 2 个非虚 JSON 便捷方法 (call_tool_json /
 * register_tool_function_json, 参见 openspec/changes/2026-07-17-hydraforge-itoolregistry-json-args/)。
 *
 * 总计 14 个公开方法 (12 virtual + 2 non-virtual JSON convenience)。
 *
 * 基础查询 (3):
 *   - has_tool(name) const
 *   - call_tool(name, args) -> json
 *   - list_tools() const
 *
 * 函数工具注册 (1, 模板桥接):
 *   - register_tool_function(name, std::function<json(args)>)
 *     (替代 v2 的 register_tool 模板 — C++ 禁止模板虚函数)
 *
 * LLM 工具管理 (4):
 *   - register_llm_tool(name, tool, default_params)
 *   - is_llm_tool(name) const
 *   - get_llm_params(name) const
 *   - call_llm_tool(name, prompt, params) -> json
 *
 * 成本回调 (1):
 *   - set_cost_callback(cb)
 *
 * 不在接口 (9 之外的 ToolRegistry 公共方法):
 *   - register_tool (template) — 模板无法 virtual, 改用 register_tool_function 桥接
 *   - has_cost_callback — 零调用点, YAGNI 移除
 *
 * 实现类:
 *   - ToolRegistry (src/common/tools/registry.h) — 主实现
 *   - SecureToolRegistry (include/agenticdsl/tools/secure_tool_registry.h) —
 *     委托式多继承 (v3 修订, 保持现有 registry_ref_ 成员, 9 override 委托到 wrapped ToolRegistry)
 */
class IToolRegistry {
 public:
  // === Cost tracking 回调签名 ===
  // 阶段 4 任务 4.2: 在 call_llm_tool 成功后, 回调此钩子
  using CostCallback = std::function<void(int tokens, const std::string& model)>;

  // === 函数工具类型别名 (替代 v2 模板 register_tool) ===
  // 桥接: ToolRegistry::register_tool<Func> 内部委托到 register_tool_function(this, fn)
  using ToolFunc = std::function<nlohmann::json(
      const std::unordered_map<std::string, std::string>&)>;

  /**
   * @brief JSON-native tool function signature (paired with call_tool_json).
   *
   * Use this when your plugin receives complex/typed arguments and wants
   * to avoid manual json::parse() at every call site.
   *
   * v1 limitation: default registry impl does NOT store ToolFuncJson
   * separately; handlers registered via register_tool_function_json will
   * have their args re-stringified when called via call_tool(map) and
   * re-parsed when called via call_tool_json(). True zero-copy is a v2
   * optimization (override these methods in ToolRegistry).
   */
  using ToolFuncJson = std::function<nlohmann::json(const nlohmann::json&)>;

  /// 带上下文的工具实现签名（2026-12-09 追加，见 change
  /// `2026-12-09-tool-execution-update-streaming`）。
  ///
  /// 与 `ToolFunc` 的唯一差别是能拿到 `ToolCallContext` ⇒ 工具可从
  /// `ctx.stream_chunk` 把**执行中的部分输出**推给调用方（`shell/exec` 即此路径）。
  /// 旧签名保持不变：两者可共存，未注册 contextual handler 的工具走旧路径。
  using ToolFuncContextual = std::function<nlohmann::json(
      const std::unordered_map<std::string, std::string>&, const ToolCallContext&)>;

  virtual ~IToolRegistry() = default;

  // === 基础查询 (3) ===

  virtual bool has_tool(const std::string& name) const = 0;
  virtual nlohmann::json call_tool(
      const std::string& name,
      const std::unordered_map<std::string, std::string>& args) = 0;

  /**
   * @brief 带上下文调用工具（2026-12-09 追加；**带默认实现 ⇒ 非破坏**）
   *
   * 已注册 contextual handler 的实现应 override：先用 context 调 handler，
   * 否则退回 `call_tool(name, args)`（默认实现即如此）。
   * 默认实现保证「只实现旧接口的注册表」行为完全不变。
   */
  virtual nlohmann::json call_tool_with_context(
      const std::string& name,
      const std::unordered_map<std::string, std::string>& args,
      const ToolCallContext& /*ctx*/) {
    return call_tool(name, args);
  }

  /**
   * @brief Call a tool with nlohmann::json arguments (non-virtual convenience).
   *
   * Default implementation converts json args to unordered_map<string,string>
   * (stringifying non-string values) and delegates to call_tool(name, map).
   *
   * @warning Type loss: integers/bools/arrays/objects are serialized to JSON
   *          strings via .dump(). Downstream handlers registered via
   *          register_tool_function (the map variant) will receive the string
   *          form and need json::parse to recover types. To avoid this,
   *          register via register_tool_function_json.
   */
  nlohmann::json call_tool_json(const std::string& name, const nlohmann::json& args) {
    std::unordered_map<std::string, std::string> map_args;
    for (auto& [k, v] : args.items()) {
      map_args[k] = v.is_string() ? v.get<std::string>() : v.dump();
    }
    return call_tool(name, map_args);
  }
  virtual std::vector<std::string> list_tools() const = 0;

  /// 返回所有已注册工具的元数据（name + ToolMetadata，含 input_schema）。顺序不作保证。
  ///
  /// ADR-0091 §二.6：必须是**纯虚** —— 不用默认 no-op，否则未 override 的实现会
  /// 静默返回空声明集（模型看不到任何工具，正是要消灭的症状）。调用方在拿不到
  /// metadata 时必须**显式降级**（仅名字 + 一句话描述），不得静默下发空 tools。
  virtual std::vector<std::pair<std::string, ToolMetadata>> list_metadata() const = 0;

  // === 函数工具注册 (1, 模板桥接) ===

  /**
   * @brief 注册函数工具 (类型擦除 std::function 形式)
   * @param name 工具名称
   * @param fn 工具实现 (类型擦除后的 std::function)
   *
   * 替代 ToolRegistry::register_tool<Func> 模板成员函数 (C++ 禁止模板虚函数).
   * ToolRegistry::register_tool<Func> 内部委托到 register_tool_function(name, fn).
   */
  virtual void register_tool_function(std::string name, ToolMetadata meta, ToolFunc fn) = 0;

  /**
   * @brief 注册带上下文的工具（2026-12-09 追加；**带默认实现 ⇒ 非破坏**）
   *
   * 默认实现退化：丢弃 context，委托给旧 `register_tool_function` ⇒ 既有实现类
   * 不 override 也能编译，且工具照常可调用（拿不到增量输出）。
   * `ToolRegistry` override 它以保留 context（COW 快照里单独一张表）。
   */
  virtual void register_tool_function_contextual(std::string name, ToolMetadata meta,
                                                 ToolFuncContextual fn) {
    register_tool_function(std::move(name), std::move(meta),
        [fn = std::move(fn)](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
          static const ToolCallContext kEmpty{};
          return fn(args, kEmpty);
        });
  }

  /**
   * @brief 注销函数工具 (no-op if name not found)
   * @param name 工具名称
   */
  virtual void unregister_tool_function(const std::string& name) = 0;

  /**
   * @brief Register a tool that takes nlohmann::json args (non-virtual convenience).
   *
   * Default implementation wraps the ToolFuncJson to accept
   * unordered_map<string,string> (re-stringifying map values into a json
   * object) and delegates to register_tool_function.
   *
   * @note v1 does NOT store ToolFuncJson separately; for true zero-copy,
   *       ToolRegistry subclasses should override this method to maintain
   *       a parallel tools_json_ map.
   */
  void register_tool_function_json(std::string name, ToolMetadata meta, ToolFuncJson fn) {
    register_tool_function(std::move(name), std::move(meta),
        [fn = std::move(fn)](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
          nlohmann::json json_args;
          for (auto& [k, v] : args) {
            json_args[k] = v;
          }
          return fn(json_args);
        });
  }

  // === LLM 工具管理 (4) ===

  virtual void register_llm_tool(
      std::string name,
      std::unique_ptr<ILLMTool> tool,
      const LLMParams& default_params = {}) = 0;
  virtual bool is_llm_tool(const std::string& name) const = 0;
  virtual const LLMParams& get_llm_params(const std::string& name) const = 0;
  virtual nlohmann::json call_llm_tool(
      const std::string& name,
      const std::string& prompt,
      const LLMParams& params = {}) = 0;

  // === 成本回调 (1) ===

  /**
   * @brief 设置成本跟踪回调
   * @param cb 回调 (空回调可禁用成本跟踪)
   *
   * 调用方负责保证 callback 生命周期. Engine 在每次 run() 启动时设置一次.
   */
  virtual void set_cost_callback(CostCallback cb) = 0;

  // === 故意省略 ===
  // - has_cost_callback() const: 零调用点 (YAGNI 移除)
  // - register_tool<Func>(name, func): 模板无法 virtual, 改用 register_tool_function 桥接
};

}  // namespace agenticdsl
