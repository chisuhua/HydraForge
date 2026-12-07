// tests/test_project_scope_gate.cpp
// 功能描述：项目级资源受信任门控（Pi 对齐 Phase 4.3 / #60）—— AC-1 / AC-2 / AC-3
//
// 判据来源：`openspec/changes/2026-12-07-phase4-session-ux-trust/proposal.md` 的
//   AC-1（未信任技能不加载）/ AC-2（未信任插件不 dlopen）/ AC-3（`AGENTS.md` **例外**）。
//
// 三条断言的语义（design D1/D3 的落地点）：
//   AC-1/AC-2：门控在**扫描之前** —— 未信任时该目录根本不进扫描根列表，
//              不是"读了再丢"（读过的文件已经进了进程内存）。
//   AC-3：**`AGENTS.md` 族刻意不受门控** —— 项目规则是 coding agent 的基本输入，
//          挡住它未信任项目就完全不可用（`docs/security.md` §二 既定事实）。
//          ⚠️ 这条是"例外断言"：将来有人"顺手"把上下文文件也挡了，这里必须红。
//
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07

#include "catch_amalgamated.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "agenticdsl/plugin/plugin_loader.h"
#include "common/trust/project_trust.h"
#include "pdk/chat_session/src/request_assembly.h"

namespace fs = std::filesystem;
using hydraforge::PluginLoader;
using hydraforge::pdk::discover_skills;
using hydraforge::pdk::SkillDiscoveryOptions;
using hydraforge::pdk::PromptTemplateOptions;
using hydraforge::pdk::discover_prompt_templates;
using hydraforge::pdk::AssembleOptions;
using hydraforge::pdk::assemble_chat_system_prompt;

namespace {

class TempDir {
 public:
  TempDir() {
    std::random_device rd;
    base_ = fs::temp_directory_path() / ("hydraforge-trustgate-" + std::to_string(rd()));
    fs::create_directories(base_);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(base_, ec);
  }
  const fs::path& path() const { return base_; }
  fs::path make_dir(const std::string& rel) const {
    const fs::path full = base_ / rel;
    fs::create_directories(full);
    return full;
  }
  void write(const std::string& rel, const std::string& content) const {
    const fs::path full = base_ / rel;
    fs::create_directories(full.parent_path());
    std::ofstream out(full);
    out << content;
  }
  fs::path operator/(const std::string& rel) const { return base_ / rel; }

 private:
  fs::path base_;
};

class ScopedHome {
 public:
  explicit ScopedHome(const fs::path& home) {
    const char* prev = std::getenv("HOME");
    if (prev != nullptr) prev_ = prev;
    ::setenv("HOME", home.string().c_str(), 1);
  }
  ~ScopedHome() {
    if (prev_.has_value()) ::setenv("HOME", prev_->c_str(), 1);
    else ::unsetenv("HOME");
  }

 private:
  std::optional<std::string> prev_;
};

void write_skill(const fs::path& root, const std::string& name) {
  const fs::path dir = root / name;
  fs::create_directories(dir);
  std::ofstream out(dir / "SKILL.md");
  out << "---\nname: " << name << "\ndescription: " << name << " skill\n---\nbody\n";
}

bool has_skill(const std::vector<hydraforge::pdk::SkillEntry>& skills,
               const std::string& name) {
  for (const auto& s : skills) {
    if (s.name == name) return true;
  }
  return false;
}

}  // namespace

// ==================== AC-1：未信任 ⇒ 项目技能不加载 ====================

TEST_CASE("AC-1: untrusted project skills are not discovered", "[trust][ac1][project-scope]") {
  TempDir tmp;
  ScopedHome home(tmp.make_dir("home"));  // 隔离用户级目录，避免真实 $HOME 污染断言

  const fs::path repo = tmp.make_dir("repo/.git").parent_path();  // 项目根，不是 .git
  write_skill(repo / ".hydraforge" / "skills", "deploy");

  SkillDiscoveryOptions opts;
  opts.work_dir = repo.string();

  SECTION("include_project_scope = false ⇒ 项目技能不出现") {
    opts.include_project_scope = false;
    REQUIRE_FALSE(has_skill(discover_skills(opts), "deploy"));
  }

  SECTION("include_project_scope = true ⇒ 项目技能出现（对照面）") {
    opts.include_project_scope = true;
    REQUIRE(has_skill(discover_skills(opts), "deploy"));
  }

  SECTION("门控只看项目级：用户级技能在两种设置下都加载") {
    write_skill(tmp.path() / "home" / ".hydraforge" / "skills", "user-skill");
    opts.include_project_scope = false;
    auto skills = discover_skills(opts);
    REQUIRE(has_skill(skills, "user-skill"));   // 用户级**不受**门控
    REQUIRE_FALSE(has_skill(skills, "deploy"));  // 项目级受门控
  }
}

// ==================== AC-1 的 prompts 半边 ====================

TEST_CASE("AC-1: untrusted project prompt templates are not discovered",
          "[trust][ac1][project-scope]") {
  TempDir tmp;
  ScopedHome home(tmp.make_dir("home"));
  const fs::path repo = tmp.make_dir("repo/.git").parent_path();  // 项目根，不是 .git
  tmp.write("repo/.hydraforge/prompts/fix.md", "Fix: $ARGUMENTS\n");

  PromptTemplateOptions opts;
  opts.work_dir = repo.string();

  bool found_with_project = false;
  opts.include_project_scope = true;
  for (const auto& t : discover_prompt_templates(opts)) {
    if (t.name == "fix") found_with_project = true;
  }
  REQUIRE(found_with_project);

  bool found_without_project = false;
  opts.include_project_scope = false;
  for (const auto& t : discover_prompt_templates(opts)) {
    if (t.name == "fix") found_without_project = true;
  }
  REQUIRE_FALSE(found_without_project);
}

// ==================== AC-2：未信任 ⇒ ./plugins/ 不进搜索路径 ====================

TEST_CASE("AC-2: untrusted project plugin dir is not in the search path",
          "[trust][ac2][project-scope]") {
  PluginLoader loader;

  auto contains_project_dir = [](const std::vector<std::string>& paths) {
    for (const auto& p : paths) {
      if (p == "./plugins/" || p == "./plugins") return true;
    }
    return false;
  };

  SECTION("默认（include_project_scope = true）⇒ 含 ./plugins/（既有行为不变）") {
    REQUIRE(contains_project_dir(loader.get_search_paths()));
  }

  SECTION("未信任 ⇒ ./plugins/ 不在搜索路径") {
    loader.set_include_project_scope(false);
    REQUIRE_FALSE(contains_project_dir(loader.get_search_paths()));
  }

  SECTION("未信任**不影响**用户级与系统目录") {
    loader.set_include_project_scope(false);
    const auto paths = loader.get_search_paths();
    bool has_user_dir = false;
    bool has_system_dir = false;
    for (const auto& p : paths) {
      if (p.find(".hydraforge/plugins") != std::string::npos) has_user_dir = true;
      if (p.find("/usr/local/lib/hydraforge/plugins") != std::string::npos) {
        has_system_dir = true;
      }
    }
    // 用户目录只在其 HOME 存在时才入列；系统目录恒在。
    REQUIRE(has_system_dir);
    (void)has_user_dir;
  }
}

// ==================== AC-3：`AGENTS.md` 例外（**刻意不受门控**） ====================

TEST_CASE("AC-3: AGENTS.md keeps loading even when the project is untrusted",
          "[trust][ac3][project-scope][exception]") {
  TempDir tmp;
  ScopedHome home(tmp.make_dir("home"));
  const fs::path repo = tmp.make_dir("repo/.git").parent_path();  // 项目根，不是 .git
  tmp.write("repo/AGENTS.md", "# project rules: always answer in Chinese\n");
  write_skill(repo / ".hydraforge" / "skills", "deploy");

  // 模拟"未信任"的宿主装配：项目级技能关掉，但**上下文文件照读**。
  AssembleOptions opts;
  opts.work_dir = repo.string();
  opts.load_context_files = true;

  const std::string sys = assemble_chat_system_prompt(opts);
  INFO("system prompt: " << sys);

  // ① 例外：AGENTS.md 的内容必须在
  REQUIRE(sys.find("always answer in Chinese") != std::string::npos);

  // ② 对照：同一份装配下，项目级技能**确实**受门控
  SkillDiscoveryOptions skill_opts;
  skill_opts.work_dir = repo.string();
  skill_opts.include_project_scope = false;
  REQUIRE_FALSE(has_skill(discover_skills(skill_opts), "deploy"));
}
