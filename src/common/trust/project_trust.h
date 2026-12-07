// src/common/trust/project_trust.h
// 功能描述：项目信任判定（Pi 对齐 Phase 4.3 / #60 #61）
//
// 设计依据：`openspec/changes/2026-12-07-phase4-session-ux-trust/design.md`
//   D2（接口形态）/ D3（默认不信任）/ D4（用户级落盘）。
//
// **三条硬约束（写错就是安全语义错误）**：
//   1. **决策顺序**：CLI 显式 → 已存决策 → 询问。非交互环境下"询问"**退化为不信任**，
//      MUST NOT 挂起等待输入。
//   2. **持久化落点是用户级**（`$HOME/.hydraforge/trust.json`），
//      MUST NOT 读/写项目内的信任文件 —— 那是**被审对象自带通行证**。
//   3. **失败即不信任**：找不到项目根（无 `.git`）、文件损坏、`decision` 字面量未知
//      ⇒ 一律按「无已存决策」处理；默认值是不信任，MUST NOT 静默信任。
//
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace agenticdsl {
namespace trust {

enum class Decision { kTrusted, kUntrusted };

/// 交互询问回调：参数是项目根，返回用户决策。
/// **做成回调而不是读 stdin** —— 审批/询问不能裸读进程 stdin（该 fd 已被输入源占用，
/// 见 `chat-agent-cli` 与 design D5 的同源理由），且回调让测试可注入（不挂起）。
using AskFn = std::function<Decision(const std::filesystem::path&)>;

/// @brief 项目根 = 自 `work_dir` 向上找到的**最近**含 `.git` 的目录。
///
/// 与 `docs/security.md` §二 的上下文文件发现**同一口径** —— 不引入第二套"项目根"定义。
/// @return 规范化后的绝对路径；`work_dir` 不存在 / 向上无 `.git` ⇒ `std::nullopt`
///         （**失败即不信任**，调用方据此判 `kUntrusted`）
std::optional<std::filesystem::path> find_project_root(
    const std::filesystem::path& work_dir);

/// @brief 已存的信任决策（`$HOME/.hydraforge/trust.json`）。
/// @return 无记录 / 文件损坏 / 结构不对 / `decision` 字面量未知 ⇒ `std::nullopt`
///         （三者**同等**对待：都走"无已存决策"分支，不静默信任）
std::optional<Decision> load_saved_decision(const std::filesystem::path& project_root);

/// @brief 持久化一条决策到 `$HOME/.hydraforge/trust.json`（用户级）。
/// @return 写入成功与否（**失败不抛** —— 信任写盘失败不该让主流程崩；调用方按未持久化处理）
bool save_decision(const std::filesystem::path& project_root, Decision decision);

/// @brief 默认信任文件路径：`$HOME/.hydraforge/trust.json`（HOME 未设置 ⇒ 空串）。
std::string default_trust_file_path();

/// @brief 按固定顺序解析最终决策。
/// @param cli_override CLI 显式给定（`nullopt` = 没给）
/// @param interactive  能否交互（`false` ⇒ 不可询问）
/// @param ask          询问回调（可为空；`interactive == false` 时**不会被调用**）
///
/// 顺序：`cli_override` → 已存决策 → （可交互 ? 询问 : `kUntrusted`）
Decision resolve_project_trust(const std::filesystem::path& project_root,
                               std::optional<Decision> cli_override,
                               bool interactive,
                               const AskFn& ask = {});

}  // namespace trust
}  // namespace agenticdsl
