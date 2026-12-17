#include <catch_amalgamated.hpp>
#include <initializer_list>
#include <vector>
#include "cli_args_parser.h"

namespace {
pdk_chat_demo::CliParseResult parse(std::initializer_list<const char*> values) {
  std::vector<char*> argv;
  for (const char* value : values) argv.push_back(const_cast<char*>(value));
  return pdk_chat_demo::parse_cli_args(static_cast<int>(argv.size()), argv.data());
}
}

TEST_CASE("parser accepts mock mode", "[cli][stage3]") {
  char program[] = "pdk_chat_demo";
  char mock[] = "--mock";
  char* argv[] = {program, mock};
  const auto result = pdk_chat_demo::parse_cli_args(2, argv);
  REQUIRE(result.ok);
  CHECK(result.options.mock);
  CHECK_FALSE(result.options.print);
  CHECK(result.options.mode.empty());
}

TEST_CASE("declaration table contains exactly the seventeen flags", "[cli][stage3]") {
  const auto& table = pdk_chat_demo::cli_flag_declarations();
  REQUIRE(table.size() == 17);  // 1.4b2 增 --tools / --no-tools；transcript 批次增 --transcript；
                                // Phase 2.1 增 --no-context-files；
                                // Pi 4.3 增 --trust / --yolo（ADR-0092 B3）；
                                // coding-agent-toolcall-streaming 增 --enable-streaming
  // 新增的两项必须在**表尾**（既有下标不漂移 —— 上面 CHECK(table[N]) 都按下标断言）
  CHECK(table[14].long_name == "trust");
  CHECK(table[15].long_name == "yolo");
  CHECK(table[16].long_name == "enable-streaming");
  CHECK(table[0].long_name == "mock");
  CHECK(table[1].long_name == "session");
  CHECK(table[2].long_name == "print");
  CHECK(table[2].short_name == "p");
  CHECK(table[3].long_name == "provider");
  CHECK(table[4].long_name == "mode");
  CHECK(table[5].long_name == "fork");
  CHECK(table[6].long_name == "name");
  CHECK(table[10].long_name == "tools");
  CHECK(table[11].long_name == "no-tools");
  CHECK(table[9].long_name == "allow-training-capture");
  CHECK(table[12].long_name == "transcript");
  CHECK(table[13].long_name == "no-context-files");
}

TEST_CASE("--enable-streaming parses into the option", "[cli_parser][toolcall_streaming]") {
  auto with = parse({"pdk_chat_demo", "--enable-streaming"});
  REQUIRE(with.ok);
  CHECK(with.options.enable_streaming);

  auto without = parse({"pdk_chat_demo"});
  REQUIRE(without.ok);
  CHECK_FALSE(without.options.enable_streaming);
}

TEST_CASE("--no-context-files parses into the option", "[cli_parser][pi-9]") {
  auto with = parse({"pdk_chat_demo", "--no-context-files"});
  REQUIRE(with.ok);
  CHECK(with.options.no_context_files);

  auto without = parse({"pdk_chat_demo"});
  REQUIRE(without.ok);
  CHECK_FALSE(without.options.no_context_files);
}

TEST_CASE("--tools and --no-tools parse into the tool exposure options",
          "[cli_parser][tools][stage3]") {
  auto result = parse({"pdk_chat_demo", "--tools", "fs/read,shell/exec",
                       "--no-tools", "internal/*"});
  REQUIRE(result.ok);
  CHECK(result.options.tools == "fs/read,shell/exec");
  CHECK(result.options.no_tools == "internal/*");
}

TEST_CASE("all declarations map to CliOptions", "[cli][stage3]") {
  const auto result = parse({"pdk_chat_demo", "--mock", "--session", "demo-session", "-p",
                             "--provider", "deepseek", "--mode", "json"});
  REQUIRE(result.ok);
  CHECK(result.options.mock);
  CHECK(result.options.session_id == "demo-session");
  CHECK(result.options.print);
  CHECK(result.options.provider == "deepseek");
  CHECK(result.options.mode == "json");
}

TEST_CASE("optional values have explicit defaults", "[cli][stage3]") {
  const auto result = parse({"pdk_chat_demo"});
  REQUIRE(result.ok);
  CHECK_FALSE(result.options.mock);
  CHECK_FALSE(result.options.print);
  CHECK(result.options.mode.empty());
  CHECK(result.options.positional.empty());
  CHECK(result.options.session_id.empty());
  CHECK(result.options.provider.empty());
}

TEST_CASE("mock and session remain independent", "[cli][stage3]") {
  char a[] = "pdk_chat_demo"; char b[] = "--mock"; char c[] = "--session"; char d[] = "demo-session";
  char* argv[] = {a, b, c, d};
  const auto result = pdk_chat_demo::parse_cli_args(4, argv);
  REQUIRE(result.ok);
  CHECK(result.options.mock);
  CHECK(result.options.session_id == "demo-session");
}

TEST_CASE("--mode json is not mock", "[cli][stage3]") {
  char a[] = "pdk_chat_demo"; char b[] = "--mode"; char c[] = "json";
  char* argv[] = {a, b, c};
  const auto result = pdk_chat_demo::parse_cli_args(3, argv);
  REQUIRE(result.ok);
  CHECK(result.options.mode == "json");
  CHECK_FALSE(result.options.mock);
}

// Pi #65：`--offline` 是死 flag（无本地模型路径），已从 CLI 表面删除。
TEST_CASE("--offline is gone from the CLI surface", "[cli][pi-65]") {
  const auto result = parse({"pdk_chat_demo", "--offline"});
  CHECK_FALSE(result.ok);
  CHECK(result.error.find("offline") != std::string::npos);
}

TEST_CASE("--mode rejects an unknown value", "[cli][pi-65]") {
  // ⚠️ 2026-12-02：本用例原用 "rpc" 当「未知值」样本 —— 3.1 的 RPC 模式上线后
  // "rpc" **是**合法模式值 ⇒ 样本换成真正未知的 "bogus"（用例意图不变：未知值必须被拒）。
  const auto result = parse({"pdk_chat_demo", "--mode", "bogus"});
  CHECK_FALSE(result.ok);
  CHECK(result.error.find("interactive|print|json|rpc") != std::string::npos);
}

// Pi #67/#68：`--mode rpc` 是合法模式值（3.1 的 RPC 命令面）。
TEST_CASE("--mode rpc is accepted", "[cli][pi-67][pi-68]") {
  const auto result = parse({"pdk_chat_demo", "--mode", "rpc"});
  CHECK(result.ok);
  CHECK(result.options.mode == "rpc");
}

// Pi #65：位置参数（print 模式的 prompt）。stub cxxopts 曾让 flag 吞掉紧随其后的
// 非 '-' 参数（`-p "prompt"` 的 prompt 被静默丢弃）—— 本用例锁住修复。
TEST_CASE("positional arguments survive a preceding flag", "[cli][pi-65]") {
  const auto result = parse({"pdk_chat_demo", "-p", "hello", "world"});
  REQUIRE(result.ok);
  CHECK(result.options.print);
  REQUIRE(result.options.positional.size() == 2);
  CHECK(result.options.positional[0] == "hello");
  CHECK(result.options.positional[1] == "world");

  const auto long_form = parse({"pdk_chat_demo", "--print", "hello"});
  REQUIRE(long_form.ok);
  REQUIRE(long_form.options.positional.size() == 1);
  CHECK(long_form.options.positional[0] == "hello");
}

// Pi #65：模式优先级 = 显式 `--mode` > `--print` > stdin 是否 TTY（非 TTY 降级到 print）。
TEST_CASE("resolve_cli_mode follows mode > print > tty", "[cli][pi-65]") {
  pdk_chat_demo::CliOptions explicit_mode;
  explicit_mode.mode = "json";
  CHECK(pdk_chat_demo::resolve_cli_mode(explicit_mode, true) == "json");

  pdk_chat_demo::CliOptions print_flag;
  print_flag.print = true;
  CHECK(pdk_chat_demo::resolve_cli_mode(print_flag, true) == "print");

  pdk_chat_demo::CliOptions bare;
  CHECK(pdk_chat_demo::resolve_cli_mode(bare, true) == "interactive");
  CHECK(pdk_chat_demo::resolve_cli_mode(bare, false) == "print");
}

TEST_CASE("invalid input returns a diagnostic and nonzero parse status", "[cli][stage3]") {
  char a[] = "pdk_chat_demo"; char b[] = "--not-a-real-flag"; char* argv[] = {a, b};
  const auto unknown = pdk_chat_demo::parse_cli_args(2, argv);
  CHECK_FALSE(unknown.ok);
  CHECK(unknown.error.find("not-a-real-flag") != std::string::npos);
  CHECK(unknown.error.find("--help") != std::string::npos);
  char c[] = "--session"; char* missing[] = {a, c};
  const auto no_value = pdk_chat_demo::parse_cli_args(2, missing);
  CHECK_FALSE(no_value.ok);
  CHECK(no_value.error.find("session") != std::string::npos);
  CHECK(no_value.error.find("--help") != std::string::npos);
}

TEST_CASE("short and long print spellings are equivalent", "[cli][stage3]") {
  char a[] = "pdk_chat_demo"; char b[] = "-p"; char c[] = "--print";
  char* short_argv[] = {a, b}; char* long_argv[] = {a, c};
  const auto short_result = pdk_chat_demo::parse_cli_args(2, short_argv);
  const auto long_result = pdk_chat_demo::parse_cli_args(2, long_argv);
  REQUIRE(short_result.ok); REQUIRE(long_result.ok);
  CHECK(short_result.options.print); CHECK(long_result.options.print);
}

TEST_CASE("--fork populates fork_node_id", "[cli][stage3][session-tree]") {
  char a[] = "pdk_chat_demo"; char b[] = "--fork"; char c[] = "node_42";
  char* argv[] = {a, b, c};
  const auto result = pdk_chat_demo::parse_cli_args(3, argv);
  REQUIRE(result.ok);
  CHECK(result.options.fork_node_id == "node_42");
}

TEST_CASE("--name populates session_name", "[cli][stage3][session-tree]") {
  char a[] = "pdk_chat_demo"; char b[] = "--name"; char c[] = "my-debug-session";
  char* argv[] = {a, b, c};
  const auto result = pdk_chat_demo::parse_cli_args(3, argv);
  REQUIRE(result.ok);
  CHECK(result.options.session_name == "my-debug-session");
}

TEST_CASE("combined --session and --fork parse both", "[cli][stage3][session-tree]") {
  char a[] = "pdk_chat_demo"; char b[] = "--session"; char c[] = "sess_abc";
  char d[] = "--fork";     char e[] = "node_42";
  char* argv[] = {a, b, c, d, e};
  const auto result = pdk_chat_demo::parse_cli_args(5, argv);
  REQUIRE(result.ok);
  CHECK(result.options.session_id == "sess_abc");
  CHECK(result.options.fork_node_id == "node_42");
}

TEST_CASE("--fork missing value at end-of-args is rejected", "[cli][stage3][session-tree]") {
  char a[] = "pdk_chat_demo"; char b[] = "--fork";
  char* argv[] = {a, b};
  const auto result = pdk_chat_demo::parse_cli_args(2, argv);
  CHECK_FALSE(result.ok);
  CHECK(result.error.find("--help") != std::string::npos);
}

TEST_CASE("--system-prompt overwrites default via cli flag", "[cli_parser][system_prompt]") {
  char a[] = "pdk_chat_demo";
  char b[] = "--system-prompt";
  char c[] = "Be terse.";
  char* argv[] = {a, b, c};
  const auto r = pdk_chat_demo::parse_cli_args(3, argv);
  REQUIRE(r.ok);
  REQUIRE(r.options.system_prompt == "Be terse.");
  REQUIRE(r.options.append_system_prompt.empty());
}

TEST_CASE("--append-system-prompt sets only append field", "[cli_parser][system_prompt]") {
  char a[] = "pdk_chat_demo";
  char b[] = "--append-system-prompt";
  char c[] = "Always end with a joke.";
  char* argv[] = {a, b, c};
  const auto r = pdk_chat_demo::parse_cli_args(3, argv);
  REQUIRE(r.ok);
  REQUIRE(r.options.system_prompt.empty());
  REQUIRE(r.options.append_system_prompt == "Always end with a joke.");
}

TEST_CASE("--help mentions both system-prompt flags", "[cli_parser][system_prompt][help]") {
  char a[] = "pdk_chat_demo";
  char b[] = "--help";
  char* argv[] = {a, b};
  const auto r = pdk_chat_demo::parse_cli_args(2, argv);
  REQUIRE(r.show_help);
  CHECK(r.help.find("--system-prompt") != std::string::npos);
  CHECK(r.help.find("--append-system-prompt") != std::string::npos);
}

TEST_CASE("--allow-training-capture parses to true", "[cli][stage3][training-capture]") {
  char a[] = "pdk_chat_demo"; char b[] = "--allow-training-capture"; char* argv[] = {a, b};
  const auto result = pdk_chat_demo::parse_cli_args(2, argv);
  REQUIRE(result.ok);
  CHECK(result.options.allow_training_capture);
  CHECK_FALSE(result.options.mock);
}

TEST_CASE("--allow-training-capture default false", "[cli][stage3][training-capture]") {
  char a[] = "pdk_chat_demo";
  char* argv[] = {a};
  const auto result = pdk_chat_demo::parse_cli_args(1, argv);
  REQUIRE(result.ok);
  CHECK_FALSE(result.options.allow_training_capture);
}

TEST_CASE("missing value after --system-prompt returns error with help", "[cli_parser][system_prompt]") {
  char a[] = "pdk_chat_demo";
  char b[] = "--system-prompt";
  char* argv[] = {a, b};
  const auto r = pdk_chat_demo::parse_cli_args(2, argv);
  CHECK_FALSE(r.ok);
  CHECK(r.error.find("--help") != std::string::npos);
}
