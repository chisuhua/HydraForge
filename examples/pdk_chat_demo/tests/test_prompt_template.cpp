// examples/pdk_chat_demo/tests/test_prompt_template.cpp
// 功能描述：prompt 模板的**参数切分与占位符规范**（Pi #58 / 3.2b）。
//
// 覆盖两层：
//  1. **纯函数**（`agenticdsl/pdk/prompt_template.h`，公共单一实现）：
//     `$1` / `$@` / `${1:-default}` / `$$` / 未知占位符 / 引号切分 / 转义；
//  2. **集成**（`expand_prompt_template`，chat 主路径实际用的那个）：
//     `/review src/a.cpp` ⇒ 正文里的 `$1` 展开成 `src/a.cpp`（AC 的正例）；
//     并锁住 **Phase 2.1 的历史行为不变**（`$ARGUMENTS` = 原始参数串、仅首个替换；
//     无占位符 ⇒ 参数追加到末尾）。
//
// 作者：AgenticDSL Pi 对齐 Phase 3（3.2b / baseline #58）
// 最后修改日期：2026-12-03

#include "catch_amalgamated.hpp"

#include <agenticdsl/pdk/prompt_template.h>

#include <pdk/chat_session/src/request_assembly.h>

#include <string>
#include <vector>

using namespace hydraforge::pdk;

namespace {

/// 用 `args` 切分 + 展开（纯函数层的便捷封装）。
std::string expand(const std::string& body, const std::string& raw_args) {
  return expand_template_placeholders(body, parse_template_args(raw_args), raw_args);
}

}  // namespace

TEST_CASE("prompt template: positional args expand by position", "[pi-58][prompt-template]") {
  REQUIRE(expand("review $1", "src/a.cpp") == "review src/a.cpp");
  REQUIRE(expand("$1 and $2", "a b") == "a and b");
  // 多位数字 ⇒ 第 N 个参数（规范已写明；单数字形式见 `${10}`）
  const auto many = parse_template_args("a1 a2 a3 a4 a5 a6 a7 a8 a9 a10 a11 a12");
  REQUIRE(expand("$12", "a1 a2 a3 a4 a5 a6 a7 a8 a9 a10 a11 a12") == "a12");
  REQUIRE(expand("${12}", "a1 a2 a3 a4 a5 a6 a7 a8 a9 a10 a11 a12") == "a12");
  REQUIRE(many.size() == 12);
}

TEST_CASE("prompt template: a missing positional expands to an empty string",
          "[pi-58][prompt-template]") {
  REQUIRE(expand("review $1", "") == "review ");
  REQUIRE(expand("review $2", "only-one") == "review ");
  // 所有出现处都替换
  REQUIRE(expand("$1/$1", "x") == "x/x");
}

TEST_CASE("prompt template: $@ expands to all args", "[pi-58][prompt-template]") {
  REQUIRE(expand("all: $@", "a b c") == "all: a b c");
  REQUIRE(expand("$@", "") == "");
}

TEST_CASE("prompt template: ${1:-default} falls back when unset or empty",
          "[pi-58][prompt-template]") {
  REQUIRE(expand("${1:-fallback}", "") == "fallback");
  REQUIRE(expand("${1:-fallback}", "given") == "given");
  // $1 存在但为空 ⇒ 同样用默认值
  REQUIRE(expand("${1:-fallback}", "\"\"") == "fallback");
  // ${1} 等价于 $1
  REQUIRE(expand("${1}", "v") == "v");
  REQUIRE(expand("${1}", "") == "");
}

TEST_CASE("prompt template: $$ is a literal dollar and unknown placeholders survive",
          "[pi-58][prompt-template]") {
  REQUIRE(expand("cost: $$5", "") == "cost: $5");
  REQUIRE(expand("unknown $x here", "") == "unknown $x here");
  // 未闭合的 ${ ⇒ 原样保留
  REQUIRE(expand("bad ${1", "") == "bad ${1");
}

TEST_CASE("prompt template: args are split with shell-style quoting",
          "[pi-58][prompt-template]") {
  const auto args = parse_template_args("src/a.cpp \"two words\" 'three words' escaped\\ space");
  REQUIRE(args.size() == 4);
  REQUIRE(args.positional[0] == "src/a.cpp");
  REQUIRE(args.positional[1] == "two words");
  REQUIRE(args.positional[2] == "three words");
  REQUIRE(args.positional[3] == "escaped space");

  // 单引号内**不转义**
  const auto literal = parse_template_args("'a\\b'");
  REQUIRE(literal.size() == 1);
  REQUIRE(literal.positional[0] == "a\\b");

  // 空引号 ⇒ 一个**空**参数
  const auto empty = parse_template_args("\"\"");
  REQUIRE(empty.size() == 1);
  REQUIRE(empty.positional[0].empty());
}

TEST_CASE("prompt template: $ARGUMENTS keeps the legacy raw-string semantics",
          "[pi-58][prompt-template]") {
  // 历史语义：原始参数串（**未经切分**、含引号），且**仅首个**出现处被替换。
  REQUIRE(expand("args: $ARGUMENTS", "\"a b\"") == "args: \"a b\"");
  REQUIRE(expand("$ARGUMENTS and $ARGUMENTS", "x") == "x and $ARGUMENTS");
}

TEST_CASE("prompt template: expand_prompt_template expands $1 for a template command",
          "[pi-58][prompt-template]") {
  std::vector<PromptTemplate> templates;
  PromptTemplate review;
  review.name = "review";
  review.body = "请审查 $1 的改动（作者 $2）";
  templates.push_back(review);

  const auto expanded = expand_prompt_template("/review src/a.cpp alice", templates);
  REQUIRE(expanded.has_value());
  REQUIRE(*expanded == "请审查 src/a.cpp 的改动（作者 alice）");

  // 未命中的模板名 ⇒ nullopt（原文透传，由上层决定）
  REQUIRE_FALSE(expand_prompt_template("/nope x", templates).has_value());
}

TEST_CASE("prompt template: legacy expansion behavior is unchanged",
          "[pi-58][prompt-template]") {
  std::vector<PromptTemplate> templates;

  // ① `$ARGUMENTS` ⇒ 原始参数串替换（Phase 2.1 语义）
  PromptTemplate legacy;
  legacy.name = "legacy";
  legacy.body = "参数：$ARGUMENTS";
  templates.push_back(legacy);
  const auto legacy_out = expand_prompt_template("/legacy a b", templates);
  REQUIRE(legacy_out.has_value());
  REQUIRE(*legacy_out == "参数：a b");

  // ② 正文**无占位符** ⇒ 参数追加到末尾（末尾补换行）
  PromptTemplate plain;
  plain.name = "plain";
  plain.body = "固定正文";
  templates.push_back(plain);
  const auto plain_out = expand_prompt_template("/plain a b", templates);
  REQUIRE(plain_out.has_value());
  REQUIRE(*plain_out == "固定正文\na b");
}

TEST_CASE("prompt template: has_template_placeholder detects every placeholder form",
          "[pi-58][prompt-template]") {
  REQUIRE(has_template_placeholder("$1"));
  REQUIRE(has_template_placeholder("x $12 y"));
  REQUIRE(has_template_placeholder("$@"));
  REQUIRE(has_template_placeholder("${1:-d}"));
  REQUIRE(has_template_placeholder("$ARGUMENTS"));
  REQUIRE_FALSE(has_template_placeholder("no placeholder"));
  REQUIRE_FALSE(has_template_placeholder("$$5"));   // `$$` 是转义，不是占位符
}
