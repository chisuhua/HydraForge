// examples/pdk_chat_demo/tests/test_skill_frontmatter.cpp
// 功能描述：Agent Skills frontmatter 规范化（Pi #57 / 3.2c）。
//
// 覆盖：
//  - 四键解析：name / description / allowed-tools / disable-model-invocation；
//  - `allowed-tools` 两种写法（`a, b` 与 `[a, b]`）+「未声明 ≠ 空列表」；
//  - `disable-model-invocation: true` ⇒ 该技能**不注入**模型的 `<available_skills>` 段；
//  - `allowed-tools` ⇒ 执行期的工具白名单（frontmatter 声明则替换，未声明则**保留**基线
//    白名单 ⇒ 不放宽既有沙箱）。
//
// ⚠️ 本文件只覆盖到**能力面派生**为止（frontmatter ⇒ capability）。
// 「越权工具在子进程侧被拒（"tool not allowed"）」是**派生之后**的**执行侧**行为
// （既有代码 `src/modules/skill_interpreter/skill_interpreter.cpp` 的 `dispatch_call_tool`），
// 它的端到端守卫在 `tests/test_skill_interpreter.cpp` 的用例 **7.4b**
// （断言：越权工具**未执行** + 拒绝原因可见）—— 不在本文件里重复断言。
//
// 作者：AgenticDSL Pi 对齐 Phase 3（3.2c）
// 最后修改日期：2026-12-03

#include "catch_amalgamated.hpp"

#include "agenticdsl/skill/skill_frontmatter.h"
#include "agenticdsl/skill/skill_interpreter.h"

#include <pdk/chat_session/src/request_assembly.h>

#include <string>
#include <vector>

using namespace agenticdsl;

namespace {

const char* kSkillWithFrontmatter =
    "---\n"
    "name: code-review-run\n"
    "version: 0.3\n"
    "description: 运行 code-review 工具审查代码文件\n"
    "allowed-tools: fs.read, code_review/run\n"
    "---\n"
    "call_tool(\"fs.read\", {\"path\": \"x\"})\n"
    "return done\n";

}  // namespace

TEST_CASE("skill frontmatter: the four keys are parsed", "[skill][frontmatter][pi-57]") {
  const auto fm = parse_skill_frontmatter(kSkillWithFrontmatter);
  REQUIRE(fm.name == "code-review-run");
  REQUIRE(fm.description == "运行 code-review 工具审查代码文件");
  REQUIRE(fm.has_allowed_tools);
  REQUIRE(fm.allowed_tools.size() == 2);
  REQUIRE(fm.allowed_tools[0] == "fs.read");
  REQUIRE(fm.allowed_tools[1] == "code_review/run");
  REQUIRE_FALSE(fm.disable_model_invocation);
}

TEST_CASE("skill frontmatter: allowed-tools accepts both list spellings",
          "[skill][frontmatter][pi-57]") {
  const auto bracketed = parse_skill_frontmatter(
      "---\nname: a\nallowed-tools: [fs.read, code_review/run]\n---\nbody\n");
  REQUIRE(bracketed.has_allowed_tools);
  REQUIRE(bracketed.allowed_tools.size() == 2);
  REQUIRE(bracketed.allowed_tools[0] == "fs.read");

  const auto comma = parse_skill_frontmatter(
      "---\nname: a\nallowed-tools: fs.read,code_review/run\n---\nbody\n");
  REQUIRE(comma.has_allowed_tools);
  REQUIRE(comma.allowed_tools.size() == 2);
}

TEST_CASE("skill frontmatter: absent allowed-tools is not an empty allow-list",
          "[skill][frontmatter][pi-57]") {
  const auto fm = parse_skill_frontmatter("---\nname: a\n---\nbody\n");
  REQUIRE_FALSE(fm.has_allowed_tools);
  REQUIRE(fm.allowed_tools.empty());

  // 显式声明为空 ⇒ 「不许用任何工具」与「未声明」**不同**
  const auto empty = parse_skill_frontmatter("---\nname: a\nallowed-tools:\n---\nbody\n");
  REQUIRE(empty.has_allowed_tools);
  REQUIRE(empty.allowed_tools.empty());
}

TEST_CASE("skill frontmatter: disable-model-invocation hides the skill from the model",
          "[skill][frontmatter][pi-57]") {
  const auto fm = parse_skill_frontmatter(
      "---\nname: hidden-skill\ndescription: d\ndisable-model-invocation: true\n---\nbody\n");
  REQUIRE(fm.disable_model_invocation);

  // 该技能**不进入** `<available_skills>` 段（模型看不见）
  std::vector<hydraforge::pdk::SkillEntry> skills;
  hydraforge::pdk::SkillEntry visible;
  visible.name = "visible";
  visible.description = "d";
  visible.location = "/tmp/visible/SKILL.md";
  skills.push_back(visible);
  hydraforge::pdk::SkillEntry hidden = visible;
  hidden.name = "hidden-skill";
  hidden.disable_model_invocation = true;
  skills.push_back(hidden);

  const auto rendered = hydraforge::pdk::render_skills_section(skills);
  REQUIRE(rendered.find("visible") != std::string::npos);
  REQUIRE(rendered.find("hidden-skill") == std::string::npos);
}

TEST_CASE("skill frontmatter: allowed-tools drives the execution capability",
          "[skill][frontmatter][pi-57]") {
  const auto base = default_skill_capability();
  REQUIRE(base.allowed_tools.size() == 2);   // demo 的默认白名单

  // 显式声明 ⇒ **替换**
  const auto declared = skill_capability_from_frontmatter(kSkillWithFrontmatter, base);
  REQUIRE(declared.allowed_tools.size() == 2);
  REQUIRE(declared.allowed_tools[0] == "fs.read");

  // 未声明 ⇒ **保留基线**（不放宽既有沙箱）
  const auto undeclared =
      skill_capability_from_frontmatter("---\nname: a\n---\nbody\n", base);
  REQUIRE(undeclared.allowed_tools == base.allowed_tools);
}
