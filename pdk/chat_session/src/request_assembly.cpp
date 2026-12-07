// pdk/chat_session/src/request_assembly.cpp
// 请求组装实现。设计依据：openspec/changes/2026-12-01-request-assembly/design.md

#include "request_assembly.h"

#include "agenticdsl/skill/skill_frontmatter.h"
#include "agenticdsl/pdk/prompt_template.h"   // Pi #58：模板占位符规范的公共单一实现

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

namespace hydraforge::pdk {
namespace {

namespace fs = std::filesystem;

/// 读整个文件；失败 ⇒ 返回 false（不抛）。
bool read_file(const fs::path& path, std::string* out) {
  std::error_code ec;
  if (!fs::is_regular_file(path, ec) || ec) return false;
  std::ifstream in(path, std::ios::binary);
  if (!in.is_open()) return false;
  std::ostringstream oss;
  oss << in.rdbuf();
  if (in.bad()) return false;
  *out = oss.str();
  return true;
}

/// 工作目录（空 ⇒ cwd），返回绝对路径。
fs::path resolve_work_dir(const std::string& work_dir) {
  std::error_code ec;
  fs::path p = work_dir.empty() ? fs::current_path(ec) : fs::path(work_dir);
  if (ec) return {};
  fs::path canon = fs::weakly_canonical(p, ec);
  if (ec) return p;
  return canon;
}

/// 从 dir 向上找最近的含 `.git` 的目录（含 dir 自身）；找不到 ⇒ 空。
fs::path find_git_root(const fs::path& dir) {
  std::error_code ec;
  fs::path cur = dir;
  while (!cur.empty()) {
    if (fs::exists(cur / ".git", ec)) return cur;
    const fs::path parent = cur.parent_path();
    if (parent == cur || parent.empty()) break;
    cur = parent;
  }
  return {};
}

/// 该目录贡献的上下文文件（每目录只取一个，按候选顺序）。
bool read_dir_context_file(const fs::path& dir, std::string* path_out,
                           std::string* content_out) {
  static const char* kCandidates[] = {"AGENTS.override.md", "AGENTS.md",
                                      "AGENTS.MD", "CLAUDE.md"};
  for (const char* name : kCandidates) {
    const fs::path candidate = dir / name;
    if (read_file(candidate, content_out)) {
      *path_out = candidate.string();
      return true;
    }
  }
  return false;
}

std::vector<fs::path> ancestor_chain_outer_to_inner(const fs::path& work_dir) {
  // 上界 = 最近的含 .git 的目录；找不到 ⇒ 只用工作目录（**不向 / 无界上爬**）。
  const fs::path git_root = find_git_root(work_dir);
  if (git_root.empty()) return {work_dir};

  std::vector<fs::path> chain;
  fs::path cur = work_dir;
  while (true) {
    chain.push_back(cur);
    if (cur == git_root) break;
    const fs::path parent = cur.parent_path();
    if (parent == cur || parent.empty()) break;  // 防御：git_root 必是 work_dir 的祖先
    cur = parent;
  }
  std::reverse(chain.begin(), chain.end());  // 外层 → 内层
  return chain;
}

}  // namespace

std::string render_system_prompt(const SystemPromptSections& sections) {
  const std::string* parts[] = {&sections.preamble,  &sections.tools,
                                &sections.rules,     &sections.docs,
                                &sections.project_context, &sections.skills,
                                &sections.cwd};
  std::string out;
  for (const std::string* p : parts) {
    if (p->empty()) continue;  // 空段不产生任何字符（含不产生空行）
    if (!out.empty()) out += "\n\n";
    out += *p;
  }
  return out;
}

SystemPromptSections apply_patch(const SystemPromptSections& base,
                                 const SystemPromptPatch& patch) {
  SystemPromptSections out = base;
  auto apply = [](std::string* target, const std::optional<std::string>& value) {
    if (!value.has_value()) return;  // nullopt ⇒ 不动
    *target = *value;                // 空串 ⇒ 删除（渲染时跳过）；有值 ⇒ 替换
  };
  apply(&out.preamble, patch.preamble);
  apply(&out.tools, patch.tools);
  apply(&out.rules, patch.rules);
  apply(&out.docs, patch.docs);
  apply(&out.project_context, patch.project_context);
  apply(&out.skills, patch.skills);
  apply(&out.cwd, patch.cwd);
  return out;
}

std::vector<ContextFile> discover_context_files(const ContextDiscoveryOptions& opts) {
  std::vector<ContextFile> out;
  if (opts.no_context_files) return out;

  const fs::path work_dir = resolve_work_dir(opts.work_dir);
  if (work_dir.empty()) return out;

  for (const auto& dir : ancestor_chain_outer_to_inner(work_dir)) {
    ContextFile file;
    if (read_dir_context_file(dir, &file.path, &file.content)) {
      out.push_back(std::move(file));
    }
  }
  return out;
}

SystemFiles load_system_files(const std::string& work_dir) {
  SystemFiles files;
  const fs::path dir = resolve_work_dir(work_dir);
  if (dir.empty()) return files;
  read_file(dir / "SYSTEM.md", &files.replace);
  read_file(dir / "APPEND_SYSTEM.md", &files.append);
  return files;
}

std::string assemble_chat_system_prompt(const AssembleOptions& opts) {
  SystemPromptSections sections;
  sections.preamble = opts.user_system_prompt;

  if (opts.load_context_files) {
    const auto files = discover_context_files(ContextDiscoveryOptions{opts.work_dir});
    std::string rules;
    for (const auto& f : files) {
      if (f.content.empty()) continue;
      if (!rules.empty()) rules += "\n\n";
      rules += f.content;
    }
    sections.rules = std::move(rules);
  }

  // SYSTEM.md 替换 preamble；APPEND_SYSTEM.md 追加到末尾（二者独立生效，不合并）。
  const SystemFiles sys_files = load_system_files(opts.work_dir);
  if (!sys_files.replace.empty()) {
    sections.preamble = sys_files.replace;
  }

  // Pi #11：技能只注入 name/description/location（全文按需读取）。
  // 与上下文文件**同受** `load_context_files` 控制 —— 两者都是「读项目/用户目录下的文件」，
  // 拆成两个开关只会让嵌入方漏关一个。
  if (opts.load_context_files) {
    SkillDiscoveryOptions skill_opts;
    skill_opts.work_dir = opts.work_dir;
    skill_opts.extra_roots = opts.resource_roots;   // Pi #56：追加的资源目录
    skill_opts.include_project_scope = opts.include_project_scope;  // Pi 4.3 / #60
    sections.skills = render_skills_section(discover_skills(skill_opts));
  }

  const fs::path work_dir = resolve_work_dir(opts.work_dir);
  if (!work_dir.empty()) sections.cwd = work_dir.string();

  std::string out = render_system_prompt(sections);
  if (!sys_files.append.empty()) {
    if (!out.empty()) out += "\n\n";
    out += sys_files.append;
  }
  if (!opts.append_system_prompt.empty()) {
    if (!out.empty()) out += "\n\n";
    out += opts.append_system_prompt;
  }
  return out;
}


// ==================== Pi #11：技能发现 ====================

namespace {

/// 扫一个 skills 根目录：每个含 `SKILL.md` 的**子目录**是一个技能。
void scan_skill_root(const fs::path& root, std::vector<SkillEntry>* out) {
  std::error_code ec;
  if (!fs::is_directory(root, ec) || ec) return;
  for (const auto& entry : fs::directory_iterator(root, ec)) {
    if (ec) return;
    if (!entry.is_directory()) continue;
    const fs::path skill_md = entry.path() / "SKILL.md";
    std::string content;
    if (!read_file(skill_md, &content)) continue;
    SkillEntry se;
    se.name = entry.path().filename().string();
    // Pi #57 / 3.2c：frontmatter 四键的**公共**解析点（`skill_frontmatter.h`）
    const agenticdsl::SkillFrontmatter fm = agenticdsl::parse_skill_frontmatter(content);
    if (!fm.name.empty()) se.name = fm.name;
    se.description = fm.description;
    se.disable_model_invocation = fm.disable_model_invocation;
    // Pi #57 残余：技能**允许**的工具（未列出的工具对模型不可见）。
    se.allowed_tools = fm.allowed_tools;
    se.has_allowed_tools = fm.has_allowed_tools;
    se.location = skill_md.string();
    out->push_back(std::move(se));
  }
}

fs::path user_home_dir() {
  const char* home = std::getenv("HOME");
  return home != nullptr ? fs::path(home) : fs::path{};
}

}  // namespace

std::vector<SkillEntry> discover_skills(const SkillDiscoveryOptions& opts) {
  std::vector<SkillEntry> found;
  if (opts.include_user_scope) {
    const fs::path home = user_home_dir();
    if (!home.empty()) scan_skill_root(home / ".hydraforge" / "skills", &found);
  }
  // Pi 4.3 / #60：项目级技能受**项目信任判定**控制（design D1）。
  // ⚠️ 门控在**扫描之前**：未信任时该目录根本不进扫描根列表 —— 不是"读了再丢"。
  const fs::path wd = resolve_work_dir(opts.work_dir);
  if (!wd.empty() && opts.include_project_scope) {
    scan_skill_root(wd / ".hydraforge" / "skills", &found);
  }
  // Pi #56：**追加**的资源目录（宿主/插件注入）⇒ 扫在默认目录之后 ⇒ 同名时追加目录胜。
  for (const auto& root : opts.extra_roots) {
    if (root.kind != ResourceKind::kSkill || root.path.empty()) continue;
    scan_skill_root(fs::path(root.path), &found);
  }

  // 项目级覆盖用户级同名技能（后扫到的胜出 —— 项目根在后）
  std::vector<SkillEntry> deduped;
  for (const auto& se : found) {
    bool replaced = false;
    for (auto& existing : deduped) {
      if (existing.name == se.name) {
        existing = se;
        replaced = true;
        break;
      }
    }
    if (!replaced) deduped.push_back(se);
  }
  std::sort(deduped.begin(), deduped.end(),
            [](const SkillEntry& a, const SkillEntry& b) { return a.name < b.name; });
  return deduped;
}

std::string render_skills_section(const std::vector<SkillEntry>& skills) {
  if (skills.empty()) return {};
  std::string out = "<available_skills>\n";
  for (const auto& s : skills) {
    // Pi #57 / 3.2c：`disable-model-invocation: true` ⇒ **不注入**（模型不可见）
    if (s.disable_model_invocation) continue;
    out += "  <skill>\n";
    out += "    <name>" + s.name + "</name>\n";
    out += "    <description>" + s.description + "</description>\n";
    out += "    <location>" + s.location + "</location>\n";
    out += "  </skill>\n";
  }
  out += "</available_skills>";
  return out;
}

// ==================== Pi #12：prompt 模板 ====================

namespace {

void scan_prompt_root(const fs::path& root, std::vector<PromptTemplate>* out) {
  std::error_code ec;
  if (!fs::is_directory(root, ec) || ec) return;
  for (const auto& entry : fs::directory_iterator(root, ec)) {
    if (ec) return;
    if (!entry.is_regular_file()) continue;
    if (entry.path().extension() != ".md") continue;
    std::string body;
    if (!read_file(entry.path(), &body)) continue;
    PromptTemplate t;
    t.name = entry.path().stem().string();
    t.body = std::move(body);
    t.path = entry.path().string();
    out->push_back(std::move(t));
  }
}

}  // namespace

std::vector<PromptTemplate> discover_prompt_templates(const PromptTemplateOptions& opts) {
  std::vector<PromptTemplate> found;
  if (opts.include_user_scope) {
    const fs::path home = user_home_dir();
    if (!home.empty()) scan_prompt_root(home / ".hydraforge" / "prompts", &found);
  }
  // Pi 4.3 / #60：同 skills —— 项目级 prompt 模板同样受信任判定控制。
  const fs::path wd = resolve_work_dir(opts.work_dir);
  if (!wd.empty() && opts.include_project_scope) {
    scan_prompt_root(wd / ".hydraforge" / "prompts", &found);
  }
  // Pi #56：**追加**的资源目录（宿主/插件注入）⇒ 扫在默认目录之后 ⇒ 同名时追加目录胜。
  for (const auto& root : opts.extra_roots) {
    if (root.kind != ResourceKind::kPrompt || root.path.empty()) continue;
    scan_prompt_root(fs::path(root.path), &found);
  }

  std::vector<PromptTemplate> deduped;
  for (const auto& t : found) {
    bool replaced = false;
    for (auto& existing : deduped) {
      if (existing.name == t.name) {
        existing = t;
        replaced = true;
        break;
      }
    }
    if (!replaced) deduped.push_back(t);
  }
  std::sort(deduped.begin(), deduped.end(),
            [](const PromptTemplate& a, const PromptTemplate& b) { return a.name < b.name; });
  return deduped;
}

std::optional<std::string> expand_prompt_template(
    const std::string& input, const std::vector<PromptTemplate>& templates) {
  if (input.size() < 2 || input.front() != '/') return std::nullopt;
  const std::size_t space = input.find(' ');
  const std::string name = input.substr(1, space == std::string::npos ? std::string::npos
                                                                     : space - 1);
  if (name.empty()) return std::nullopt;
  const std::string raw_args =
      space == std::string::npos ? std::string{} : input.substr(space + 1);

  for (const auto& t : templates) {
    if (t.name != name) continue;
    // Pi #58：位置参数规范（`$1` / `$@` / `${1:-default}` + shell 风格引号）落在
    // **公共单一实现** `agenticdsl/pdk/prompt_template.h`（header-only）。
    // ⚠️ `$ARGUMENTS`（Phase 2.1 的历史语义 = 原始参数串、仅首个替换）由该实现保留。
    const TemplateArgs args = parse_template_args(raw_args);
    std::string out = expand_template_placeholders(t.body, args, raw_args);
    // 历史兼容：正文**无任何占位符** ⇒ 参数追加到末尾（Pi #12 的原语义，保持不变）。
    if (!raw_args.empty() && !has_template_placeholder(t.body)) {
      if (!out.empty() && out.back() != '\n') out += '\n';
      out += raw_args;
    }
    return out;
  }
  return std::nullopt;
}

}  // namespace hydraforge::pdk
