#ifndef AGENTICDSL_COMMON_TOOLS_REGISTRY_H
#define AGENTICDSL_COMMON_TOOLS_REGISTRY_H

// 文件头注释
// 功能描述：工具注册表 —— 支持函数工具和 LLM 工具两种类型
//          新增 cost tracking 回调钩子（阶段 4 任务 4.2）
//          Phase 1 P1.T2 (2026-06-18): 实现 IToolRegistry 抽象接口 (9 override)
//          2026-12-07 (change 2026-12-05-tool-registry-read-safety):
//            函数工具面改 **COW 不可变快照**（design D1–D6）⇒ 读写可并发；
//            `llm_tools_` / `cost_callback_` **明确不在保证范围**（见 private 段边界说明）。
//            ⚠️ 不动 `IToolRegistry` 任何签名 ⇒ 不触 contract、不触 PDK 双仓同步。
// 作者：tech-debt-and-doc-cleanup change + Phase 1 P1
// 最后修改日期：2026-12-07 [tool-registry-read-safety Phase 2: COW 快照]

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <functional>
#include <vector>

#include <nlohmann/json.hpp>

#include "agenticdsl/contract/itool_registry.h"  // P1.T2: IToolRegistry 抽象接口
#include "agenticdsl/contract/itool_registry_streaming.h"  // 2026-12-11: 流式扩展（Q2① 独立可选接口）
#include "common/llm/llm_tool.h"

namespace agenticdsl {

/**
 * @brief 工具注册表主实现
 *
 * Phase 1 P1.T2 (2026-06-18): 实现 IToolRegistry 9 虚函数.
 * C4 Phase 4.0 DB1 (2026-09-21): 加 unregister_tool_function (第 10 个虚函数, 供 harness-rsi-pilot tools_remove 路径用)
 * register_tool<Func> 模板保持 (非虚), 内部委托到 register_tool_function 虚函数.
 */
// 2026-12-11（Q2①）：实现**独立的**流式扩展接口 ⇒ `IToolRegistry` 的 vtable **一个槽位都不动**
// （既有实现 / 独立仓插件零影响）。⚠️ `ToolRegistry` 自身是多继承 ⇒ 它自己的 vtable 变了，
// 但它是**具体类**（宿主内），**没有**外部实现继承它 ⇒ 安全。
class ToolRegistry : public IToolRegistry, public IToolRegistryStreaming {
public:
    // === Cost tracking 回调签名 (从 IToolRegistry 继承 CostCallback) ===
    using CostCallback = IToolRegistry::CostCallback;
    using ToolFunc = IToolRegistry::ToolFunc;

    ToolRegistry();

// === 函数工具注册 (模板) ===
// P1.T2 v3: 模板成员函数保持 (不 virtual), 内部委托到 register_tool_function 虚函数
template<typename Func>
void register_tool(std::string name, ToolMetadata meta, Func&& func) {
  ToolFunc erased = [fn = std::forward<Func>(func)](
      const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
    return fn(args);
  };
  register_tool_function(std::move(name), std::move(meta), std::move(erased));
}

    // === IToolRegistry 10 虚函数实现 (P1.T2 9 个 + C4 DB1 unregister_tool_function) ===

    // 基础查询 (3)
    bool has_tool(const std::string& name) const override;
    nlohmann::json call_tool(
        const std::string& name,
        const std::unordered_map<std::string, std::string>& args) override;
    std::vector<std::string> list_tools() const override;

    // 函数工具注册 (1, 模板桥接)
    void register_tool_function(std::string name, ToolMetadata meta, ToolFunc fn) override;
    // 2026-12-09：带上下文的注册/调用（contract 里是带默认实现的非纯虚 ⇒ 本类是 override）
    void register_tool_function_contextual(std::string name, ToolMetadata meta,
                                           ToolFuncContextual fn) override;
    nlohmann::json call_tool_with_context(
        const std::string& name,
        const std::unordered_map<std::string, std::string>& args,
        const ToolCallContext& ctx) override;
    void unregister_tool_function(const std::string& name) override;

    // LLM 工具管理 (4)
    void register_llm_tool(
        std::string name,
        std::unique_ptr<ILLMTool> tool,
        const LLMParams& default_params = {}) override;
    bool is_llm_tool(const std::string& name) const override;
    const LLMParams& get_llm_params(const std::string& name) const override;
    nlohmann::json call_llm_tool(
        const std::string& name,
        const std::string& prompt,
        const LLMParams& params = {}) override;

    // === 2026-12-11 流式扩展（`IToolRegistryStreaming`，Q2① 独立可选接口）===
    // 语义：`call_llm_tool_stream` 在 LLM 工具支持时**边生成边**回调增量（`mode = kLiveDelta`），
    // 否则**一次性**回调全文（`mode = kOneShot`）⇒ 调用方**必须**看 `mode` 判断是否实时
    // （仓内已实证「有流接口 ≠ 真流式」：部分 provider 的 `generate_stream` 是全文后回放）。
    LlmStreamOutcome call_llm_tool_stream(
        const std::string& name,
        const std::string& prompt,
        const LLMParams& params,
        const std::function<void(std::string)>& on_chunk) override;

    /// @brief 该 LLM 工具**是否**支持真流式（静态提示，**不可**替代逐次的 `mode`）
    bool supports_llm_streaming(const std::string& name) const override;

    // 成本回调 (1)
    void set_cost_callback(CostCallback cb) override { cost_callback_ = std::move(cb); }

    // === 不在 IToolRegistry 的 ToolRegistry 公共方法 (保持兼容) ===
    // has_cost_callback: 零调用点 (YAGNI 移除, 但 ToolRegistry 仍可作为诊断 API 保留)
    bool has_cost_callback() const { return static_cast<bool>(cost_callback_); }

    // 元数据访问
    [[nodiscard]] std::vector<std::pair<std::string, ToolMetadata>> list_metadata() const override;

private:
    void register_default_tools();

    /**
     * @brief 函数工具面的**不可变**快照（design D1/D3）
     *
     * 构造后永不修改 ⇒ 读者取到 shared_ptr 之后可以**完全不持锁**地遍历/查表；
     * 且引用计数保证「进行中的调用」期间 handler 的 std::function 一定存活
     * （并发 unregister 只是发布新快照，旧快照跟着这份 shared_ptr 活到调用返回）
     * —— 这正是 AC-3 免 heap-use-after-free 的机制，也是本批不选 shared_mutex 的理由。
     */
    struct Snapshot {
        std::unordered_map<std::string, ToolFunc> tools;
        std::unordered_map<std::string, ToolMetadata> metadata;
        // 2026-12-09：带上下文实现（只给 `call_tool_with_context` 用）。
        // 注册 contextual handler 时 `tools` 里也会放一份忽略 context 的 shim
        // ⇒ `has_tool` / `list_tools` / 旧 `call_tool` 仍然工作（降级不炸）。
        std::unordered_map<std::string, ToolFuncContextual> tools_ctx;
    };

    /// 读者入口：临界区内只做一次 shared_ptr 拷贝（"极短"是有实测的，见 AC-5）。
    std::shared_ptr<const Snapshot> load_snapshot() const;

    /// 注册校验（调用方必须持 `mutation_mutex_`；校验失败时旧快照不动 ⇒ 失败零状态变更）。
    void validate_registration_locked(const Snapshot& current, const std::string& name,
                                      const ToolMetadata& meta) const;

    // === 并发保证的精确边界（T2.5）=====================================
    // 这里原本写的是「读路径不加锁，假设写路径单线程或外部同步」——那是归档 change
    // `harness-rsi-remove-governance` 的 design D3 为 G1 单一用例选的**最小并发面**，
    // 不是本类永久的承诺。本批（`2026-12-05-tool-registry-read-safety`）把函数工具面
    // 纳入保证，故替换为下面这段。⚠️ 简化成「ToolRegistry 是线程安全的」就是**假话**
    // ——因为下表两个排除项仍在。
    //
    // ✅ **有保证**：函数工具面（下面 snapshot_ 里的 tools / metadata 两张表）。
    //    读写可并发；读者看到的永远是**某个完整时间点的切片**，不会读到"写了一半"的表。
    // ❌ **明确排除**（design D1；⚠️ 排除的是**整个 LLM 工具面**，不是只有 get_llm_params 一个方法）：
    //    · `llm_tools_` 上的**全部四个方法**都没有并发保证：
    //        - `get_llm_params()` 返回 `const LLMParams&`
    //          （`agenticdsl/contract/itool_registry.h`），引用会逃逸出任何锁/快照的保护期；
    //          要纳入保证必须改 contract 签名 ⇒ 属停下交回项（另立 change + PDK 双仓同步）。
    //        - `is_llm_tool()` / `call_llm_tool()` —— **无锁读** `llm_tools_`，
    //          与持锁写的 `register_llm_tool()` 并发即 data race（与引用逃逸无关）。
    //        - `register_llm_tool()` 同名覆盖时旧 `ILLMTool` 在**持锁期间**析构 ⇒
    //          若某个实现的析构会回调注册表或 join 读注册表的线程，就会与读者相互挡住
    //          （本仓现有实现无此形态，登记为已知暴露面）。
    //      ⇒ 读成「只有 get_llm_params 不安全」是错的。
    //    · `cost_callback_` —— `set_cost_callback` 无同步；`run()` 启动时设一次，非并发面。
    //    · **moved-from 实例**：移动后 `mutation_mutex_` 与 `snapshot_` 均为空 ⇒
    //      对 moved-from 对象调用任何读/写方法都是未定义（改动前读路径只是返回空、属良性，
    //      本批不再假装它仍然良性）。生产侧只把 registry **移入**成员/临时对象，
    //      不存在 moved-from 复用（`agent_composition.cpp:35/111`、`secure_tool_registry.cpp:34`）。
    // ⚠️ **不保证跨调用原子性**（TOCTOU，design D5）：`has_tool(name)` 与紧随其后的
    //    `call_tool(name, ...)` 之间可能跨了两个快照 ⇒ 前者 true、后者报 Tool not found。
    //    语义是**以 call_tool 的结果为准**（有守卫钉住）；要真原子需新增 API（如 try_call），
    //    那同样是 contract 变更 ⇒ 停下交回项。
    //
    // 代价（写明，别当成免费）：读者与写者共用 mutation_mutex_，写者持锁期间完成
    // 「拷快照 + 改 + 发布」。N=203 时一次整表拷贝实测 ≈ 50–90 µs ⇒ 写风暴期间
    // 读者的 load_snapshot() 可能等到这个量级。本仓写极少（启动期 + 显式 resync），
    // 故取「单锁 ⇒ 无锁序面」而不是再加一把 publish 锁。
    std::shared_ptr<const Snapshot> snapshot_ = std::make_shared<const Snapshot>();

    // D3: 写-写互斥 + 发布点 + 读者拷 shared_ptr 的临界区（同一把锁 ⇒ 不存在锁序问题）。
    // unique_ptr 是为了保持 ToolRegistry **可移动**（硬约束 2；裸 std::mutex 与
    // std::atomic<shared_ptr> 都不可移动。实测依赖：test_agent_composition.cpp:28、
    // test_pdk_chat_session_protocol_labeling.cpp:147/176）。
    std::unique_ptr<std::mutex> mutation_mutex_ = std::make_unique<std::mutex>();

    // LLM tool storage
    struct LLMToolEntry {
        std::unique_ptr<ILLMTool> tool;
        LLMParams default_params;
    };
    std::unordered_map<std::string, LLMToolEntry> llm_tools_;

// 成本跟踪回调（由 DSLEngine 在 run() 时注入）
  CostCallback cost_callback_;
};

} // namespace agenticdsl

#endif // COMMON_TOOLS_REGISTRY_H
