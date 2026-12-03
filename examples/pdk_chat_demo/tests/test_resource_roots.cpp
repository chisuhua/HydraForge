// examples/pdk_chat_demo/tests/test_resource_roots.cpp
// 功能描述：**资源发现目录**可扩展（Pi #56 / 3.2b）。
//
// 覆盖：
//  - 环境变量 `HYDRAFORGE_RESOURCE_DIRS` 的解析（`kind=path` / 裸 path / 未知 kind 忽略）；
//  - **追加目录**被扫描 ⇒ 「新增 `prompts/x.md` 后模板命令可用」且**不改代码**
//    （AC 正例：只 export 环境变量，目录里的模板即刻可用）；
//  - 追加目录的**优先级**（同名时追加目录胜，与「项目级覆盖用户级」同向）；
//  - skills 目录同样可扩展。
//
// 作者：AgenticDSL Pi 对齐 Phase 3（3.2b / baseline #56）
// 最后修改日期：2026-12-03

#include "catch_amalgamated.hpp"

#include <agenticdsl/pdk/resource_roots.h>

#include <pdk/chat_session/src/request_assembly.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace hydraforge::pdk;

namespace {

namespace fs = std::filesystem;

/// 临时目录（RAII）。
class TempDir {
 public:
  TempDir() {
    path_ = fs::temp_directory_path() /
            ("res-roots-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
    fs::create_directories(path_);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path_, ec);
  }
  fs::path path() const { return path_; }

 private:
  fs::path path_;
};

/// 写一个文件（父目录自动创建）。
void write_file(const fs::path& p, const std::string& content) {
  fs::create_directories(p.parent_path());
  std::ofstream out(p);
  out << content;
}

/// 环境变量的**保存 / 恢复**守卫（避免污染同进程内的其它用例）。
class ScopedEnv {
 public:
  explicit ScopedEnv(const char* name) : name_(name) {
    const char* old = std::getenv(name);
    had_old_ = old != nullptr;
    if (had_old_) old_ = old;
  }
  ~ScopedEnv() {
    if (had_old_) {
      setenv(name_.c_str(), old_.c_str(), 1);
    } else {
      unsetenv(name_.c_str());
    }
  }
  void set(const std::string& value) const { setenv(name_.c_str(), value.c_str(), 1); }
  void clear() const { unsetenv(name_.c_str()); }

 private:
  std::string name_;
  std::string old_;
  bool had_old_ = false;
};

std::vector<PromptTemplate> find_template(const std::vector<PromptTemplate>& v,
                                           const std::string& name) {
  for (const auto& t : v) {
    if (t.name == name) return {t};
  }
  return {};
}

}  // namespace

TEST_CASE("resource roots: env value is parsed into typed roots", "[pi-56][resource-roots]") {
  const auto roots = parse_resource_roots("prompts=/opt/prompts:skills=/opt/skills");
  REQUIRE(roots.size() == 2);
  REQUIRE(roots[0].kind == ResourceKind::kPrompt);
  REQUIRE(roots[0].path == "/opt/prompts");
  REQUIRE(roots[1].kind == ResourceKind::kSkill);
  REQUIRE(roots[1].path == "/opt/skills");

  // 裸路径 ⇒ 作用于**全部**类别
  const auto bare = parse_resource_roots("/opt/all");
  REQUIRE(bare.size() == 2);
  REQUIRE(bare[0].kind == ResourceKind::kPrompt);
  REQUIRE(bare[1].kind == ResourceKind::kSkill);

  // 未知 kind ⇒ 忽略（容忍拼写错误与未来新增类别）
  REQUIRE(parse_resource_roots("themes=/opt/themes").empty());
  REQUIRE(parse_resource_roots("prompts=/a:themes=/b").size() == 1);
  // 空项 / 空路径 ⇒ 忽略
  REQUIRE(parse_resource_roots("").empty());
  REQUIRE(parse_resource_roots("prompts=").empty());
}

TEST_CASE("resource roots: env var is the no-code-change entry point", "[pi-56][resource-roots]") {
  ScopedEnv env(kResourceRootsEnvVar);
  env.clear();
  REQUIRE(resource_roots_from_env().empty());

  env.set("prompts=/opt/prompts");
  const auto roots = resource_roots_from_env();
  REQUIRE(roots.size() == 1);
  REQUIRE(roots[0].kind == ResourceKind::kPrompt);
  REQUIRE(roots[0].path == "/opt/prompts");
}

TEST_CASE("resource roots: an extra prompts dir is scanned (no code change)",
          "[pi-56][resource-roots]") {
  TempDir dir;
  write_file(dir.path() / "prompts" / "x.md", "审查 $1\n");

  PromptTemplateOptions opts;
  opts.extra_roots = {ResourceRoot{ResourceKind::kPrompt, dir.path().string() + "/prompts"}};

  const auto templates = discover_prompt_templates(opts);
  const auto found = find_template(templates, "x");
  REQUIRE(found.size() == 1);
  REQUIRE(found[0].body == "审查 $1\n");

  // ⇒ 「新增 prompts/x.md 后模板命令可用」：命令能命中并展开
  const auto expanded = expand_prompt_template("/x src/a.cpp", templates);
  REQUIRE(expanded.has_value());
  REQUIRE(*expanded == "审查 src/a.cpp\n");
}

TEST_CASE("resource roots: an extra dir wins over the project-level default",
          "[pi-56][resource-roots]") {
  TempDir project;
  TempDir extra;
  write_file(project.path() / ".hydraforge" / "prompts" / "same.md", "默认版本\n");
  write_file(extra.path() / "same.md", "追加版本\n");

  PromptTemplateOptions opts;
  opts.work_dir = project.path().string();
  opts.extra_roots = {ResourceRoot{ResourceKind::kPrompt, extra.path().string()}};

  const auto templates = discover_prompt_templates(opts);
  const auto found = find_template(templates, "same");
  REQUIRE(found.size() == 1);
  // 追加目录扫在默认目录**之后** ⇒ 同名时追加目录胜
  REQUIRE(found[0].body == "追加版本\n");
}

TEST_CASE("resource roots: an extra skills dir is scanned", "[pi-56][resource-roots]") {
  TempDir dir;
  write_file(dir.path() / "skills" / "my-skill" / "SKILL.md",
             "---\nname: my-skill\ndescription: d\n---\nbody\n");

  SkillDiscoveryOptions opts;
  opts.extra_roots = {ResourceRoot{ResourceKind::kSkill, dir.path().string() + "/skills"}};

  const auto skills = discover_skills(opts);
  bool found = false;
  for (const auto& s : skills) {
    if (s.name == "my-skill") found = true;
  }
  REQUIRE(found);
}

TEST_CASE("resource roots: the default discovery behavior is unchanged", "[pi-56][resource-roots]") {
  // 不给追加目录 ⇒ 与改动前一致（项目级 `.hydraforge/prompts` 仍被扫到）
  TempDir project;
  write_file(project.path() / ".hydraforge" / "prompts" / "def.md", "默认\n");

  PromptTemplateOptions opts;
  opts.work_dir = project.path().string();
  const auto templates = discover_prompt_templates(opts);
  REQUIRE(find_template(templates, "def").size() == 1);
}
