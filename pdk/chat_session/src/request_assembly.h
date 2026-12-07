// pdk/chat_session/src/request_assembly.h
// 请求组装（Phase 2.1 / Pi #7 #8 #9 #10 #62）。
//
// 职责：把「模型看到的规则输入」从**单一字符串**升级为**具名分段**，并负责上下文文件的发现：
//   - system prompt 分段 + 按名 patch（#8）
//   - 上下文文件发现：工作目录 + 祖先链，AGENTS.override.md 同目录替换（#9）
//   - SYSTEM.md 替换 / APPEND_SYSTEM.md 追加（#10）
//   - 上下文文件不受项目信任门控（#62，事实成立 ⇒ 文档化，见 docs/security.md）
//
// 边界（刻意不做）：
//   - 技能**全文**加载：只注入 name/description/location（Pi #11 的设计目的就是不让技能膨胀上下文）
//   - `context_edit` / model 变更 entry（#16/#17）：属会话层（`SessionManager`），不在本模块
//
// 已落地：分段 + patch（#8）· 上下文文件发现（#9）· SYSTEM.md/APPEND（#10）· 技能注入（#11）·
// prompt 模板展开（#12，`discover_prompt_templates` / `expand_prompt_template`）
//
// 设计依据：openspec/changes/2026-12-01-request-assembly/design.md
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "agenticdsl/pdk/resource_roots.h"   // Pi #56：资源目录可扩展

namespace hydraforge::pdk {

/// system prompt 的分段（渲染顺序固定，见 render_system_prompt）。
struct SystemPromptSections {
  std::string preamble;         ///< 身份 / 行为约定（CLI --system-prompt 或 SYSTEM.md）
  std::string tools;            ///< [available tools] 索引（harness 注入）
  std::string rules;            ///< AGENTS.md 族内容（上下文文件）
  std::string docs;             ///< 额外文档段（当前由 SYSTEM.md/APPEND 承载，本段预留）
  std::string project_context;  ///< 预留（Phase 3.2 的资源发现）
  std::string skills;           ///< 预留（#11 技能注入）
  std::string cwd;              ///< 工作目录
};

/// 渲染：非空分段按固定顺序拼接，段间恰好一个空行；空分段不产生任何字符。
std::string render_system_prompt(const SystemPromptSections& sections);

/// 按名 patch。
///
/// 三态语义（design.md D4）：
///   - `std::nullopt`  ⇒ **保持原样**（不动该段）
///   - `std::optional{""}` ⇒ **删除该段**
///   - 其它值            ⇒ **替换该段**
///
/// 用 optional 而不是「空串表示不动」的原因：「删除某段」是真实需求，
/// 而「不动」与「删成空」必须可区分。
struct SystemPromptPatch {
  std::optional<std::string> preamble;
  std::optional<std::string> tools;
  std::optional<std::string> rules;
  std::optional<std::string> docs;
  std::optional<std::string> project_context;
  std::optional<std::string> skills;
  std::optional<std::string> cwd;
};

/// 应用 patch（纯函数）。
SystemPromptSections apply_patch(const SystemPromptSections& base,
                                 const SystemPromptPatch& patch);

/// 上下文文件发现的选项。
struct ContextDiscoveryOptions {
  /// 工作目录（空 ⇒ 当前工作目录）。
  std::string work_dir;
  /// true ⇒ 完全不读上下文文件（`--no-context-files`）。
  bool no_context_files = false;
};

/// 一个已发现的上下文文件。
struct ContextFile {
  std::string path;     ///< 绝对路径（便于诊断）
  std::string content;  ///< 文件内容
};

/// 发现上下文文件（design.md D2）。
///
/// 规则：
///   - 从工作目录沿祖先链向上，**每个目录只取一个**文件；
///   - 候选顺序：`AGENTS.override.md` → `AGENTS.md` → `AGENTS.MD` → `CLAUDE.md`；
///   - 多个目录的结果按「**外层 → 内层**」拼接；
///   - 祖先链**止于最近的含 `.git` 的目录**；找不到 `.git` ⇒ 只用工作目录（不向 `/` 爬）；
///   - 文件不存在 / 不可读 ⇒ 跳过（上下文文件是可选输入，缺它不该中断会话）。
std::vector<ContextFile> discover_context_files(const ContextDiscoveryOptions& opts);

/// `SYSTEM.md`（替换 preamble）/ `APPEND_SYSTEM.md`（追加到末尾）的内容。
struct SystemFiles {
  std::string replace;
  std::string append;
};

/// 读取工作目录下的 SYSTEM.md / APPEND_SYSTEM.md（不存在 ⇒ 空串）。
SystemFiles load_system_files(const std::string& work_dir);

/// 一站式组装选项（供 ChatSession 调用）。
struct AssembleOptions {
  /// 工作目录（空 ⇒ 当前工作目录）。
  std::string work_dir;
  /// 是否读取上下文文件（**库侧默认 false**，见 design.md D5）。
  bool load_context_files = false;
  /// 用户给的 system prompt（非空 ⇒ 作为 `preamble`）。
  std::string user_system_prompt;
  /// 额外追加段（CLI `--append-system-prompt`；追加在最后）。
  std::string append_system_prompt;
  /// Pi #56：**追加**的资源目录（宿主注入；通常来自 `HYDRAFORGE_RESOURCE_DIRS`）。
  std::vector<ResourceRoot> resource_roots;
  /// Pi 4.3 / #60：技能段是否扫项目级 `.hydraforge/skills`（默认 `true` = 既有行为）。
  /// 宿主按项目信任判定传入（与 `SkillDiscoveryOptions::include_project_scope` 同义）。
  bool include_project_scope = true;
};

/// 组装最终 system 文本。
///
/// 返回空串 ⇒ 调用方**不应**注入 system 消息（与既有「system_prompt 为空则不插 system」一致）。
std::string assemble_chat_system_prompt(const AssembleOptions& opts);

// ==================== Pi #11：技能注入（只注入 name / description / location） ====================
//
// 语义（对齐 Pi）：**目录**即技能，含 `SKILL.md` 的子目录是 skill root；
// system 段只给「名字 + 一句话描述 + 路径」，全文由模型按需 `read` 加载。
// ⇒ 上下文不因技能数量膨胀（Pi 的 `<available_skills>` 设计目的）。

struct SkillEntry {
  std::string name;         ///< 技能名（frontmatter `name:`，缺省 = 目录名）
  std::string description;  ///< 一句话描述（frontmatter `description:`，缺省空）
  std::string location;     ///< `SKILL.md` 的绝对路径（模型据此按需读取全文）
  /// Pi #57 / 3.2c：frontmatter `disable-model-invocation: true` ⇒ 该技能**不注入**
  /// 模型的 `<available_skills>` 段（模型看不见；仍可被宿主显式调用）。
  bool disable_model_invocation = false;
  /// Pi #57 残余：frontmatter `allowed-tools`（技能**允许**的工具名列表）。
  /// 技能被模型读入后 ⇒ **未列出的工具对模型不可见**（见 harness 的技能作用域）。
  std::vector<std::string> allowed_tools;
  /// 是否**显式声明**了 `allowed-tools`（空列表 ≠ 未声明 —— 前者是「不许用任何工具」）。
  bool has_allowed_tools = false;
};

struct SkillDiscoveryOptions {
  std::string work_dir;  ///< 工作目录（空 ⇒ 当前目录）
  bool include_user_scope = true;  ///< 是否扫 `~/.hydraforge/skills`
  /// Pi #56：**追加**的资源目录（宿主/插件注入）。扫描顺序在默认目录**之后**
  /// ⇒ 同名时追加目录胜（与「项目级覆盖用户级」同向）。
  std::vector<ResourceRoot> extra_roots;
  /// Pi 4.3 / #60：是否扫**项目级** `<work_dir>/.hydraforge/skills`。
  ///
  /// ⚠️ 默认 `true` 是**保持既有行为**（本字段引入本身不改变任何调用方）；
  /// **宿主**应按项目信任判定传入（design D1：判定是发现层的**前置输入**，
  /// 不是"加载后过滤" —— 过滤意味着文件已被读过）。
  bool include_project_scope = true;
};

/// 发现技能（项目级覆盖用户级同名技能）。
std::vector<SkillEntry> discover_skills(const SkillDiscoveryOptions& opts);

/// 渲染 `<available_skills>` 段（空列表 ⇒ 空串 ⇒ 不产生分段）。
std::string render_skills_section(const std::vector<SkillEntry>& skills);

// ==================== Pi #12：prompt 模板展开（在「变成 user message 前」） ====================
//
// 语义（对齐 Pi）：`prompts/*.md` 里的每个文件是一个模板，`/name args` 调用；
// 模板内 `$ARGUMENTS` 被替换为参数（无占位符时参数追加到末尾）。
// ⚠ 与 demo 的内建命令（`/compact` / `/model` …）不冲突：内建命令先被 CommandRegistry 消费，
// 未命中的 `/x` 才走模板展开；模板也没命中 ⇒ 原文透传（不报错）。

struct PromptTemplate {
  std::string name;  ///< 文件名去掉 `.md`
  std::string body;  ///< 模板正文
  std::string path;  ///< 绝对路径（诊断用）
};

struct PromptTemplateOptions {
  std::string work_dir;
  bool include_user_scope = true;
  /// Pi 4.3 / #60：是否扫项目级 `<work_dir>/.hydraforge/prompts`。
  /// 语义与默认值同 `SkillDiscoveryOptions::include_project_scope`（默认 `true` = 既有行为）。
  bool include_project_scope = true;
  /// Pi #56：**追加**的资源目录（宿主/插件注入）。扫描顺序在默认目录**之后**
  /// ⇒ 同名时追加目录胜（与「项目级覆盖用户级」同向）。
  std::vector<ResourceRoot> extra_roots;
};

std::vector<PromptTemplate> discover_prompt_templates(const PromptTemplateOptions& opts);

/// 若 `input` 是 `/name ...` 且 `name` 命中模板 ⇒ 返回展开后的文本；否则 `nullopt`。
std::optional<std::string> expand_prompt_template(
    const std::string& input, const std::vector<PromptTemplate>& templates);

}  // namespace hydraforge::pdk
