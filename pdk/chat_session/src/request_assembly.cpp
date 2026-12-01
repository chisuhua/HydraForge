// pdk/chat_session/src/request_assembly.cpp
// 请求组装实现。设计依据：openspec/changes/2026-12-01-request-assembly/design.md

#include "request_assembly.h"

#include <algorithm>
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

}  // namespace hydraforge::pdk
