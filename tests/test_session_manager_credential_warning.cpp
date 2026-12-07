// tests/test_session_manager_credential_warning.cpp
// 功能描述：会话 JSONL 落盘面的凭证告警（Pi 对齐 Phase 4.3 / baseline #64，落点 (a)）
//
// 判据（两条，缺一即不算做到）：
//   1. 写入含 `sk-` 形态串的 entry ⇒ 告警流里出现一次告警，**且点名文件**；
//   2. 落盘内容 **逐字节不变**（自动脱敏会破坏回放与可审计性 ⇒ 只提示不改）。
//
// 负向对照（见本文件最后一个 SECTION）：不含凭据的 entry ⇒ 告警流为空。
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07
#include "catch_amalgamated.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "core/session_manager.h"

namespace fs = std::filesystem;

namespace {

fs::path make_temp_dir(const std::string& tag) {
  const auto dir = fs::temp_directory_path() /
                   ("hydraforge-cred-" + tag + "-" +
                    std::to_string(static_cast<long long>(::getpid())) + "-" +
                    std::to_string(std::rand()));
  fs::create_directories(dir);
  return dir;
}

std::string read_file(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

}  // namespace

TEST_CASE("session JSONL write warns on credential shapes without altering content",
          "[session_manager][credential]") {
  const auto dir = make_temp_dir("warn");
  agenticdsl::SessionManager mgr(dir);

  std::ostringstream warn;
  mgr.set_credential_warning_stream(&warn);
  auto handle = mgr.open("cred-session");

  agenticdsl::SessionNode node;
  node.id = mgr.next_node_id();
  node.parent_id = "";
  node.branch_id = "main";
  node.content = {{"role", "user"},
                  {"text", "my key is sk-0123456789abcdef0123456789abcd ok"}};

  SECTION("命中 ⇒ 告警一次并点名文件") {
    mgr.flush_append(node);
    const std::string message = warn.str();
    INFO("warning: " << message);
    REQUIRE(message.find("cred-session.jsonl") != std::string::npos);
    REQUIRE(message.find("未被修改") != std::string::npos);
    // ⚠️ 告警不得回显凭证本体
    REQUIRE(message.find("0123456789abcdef") == std::string::npos);

    SECTION("落盘内容逐字节不变") {
      const std::string on_disk = read_file(handle.jsonl_path);
      const std::string expected = node.to_json().dump() + "\n";
      REQUIRE(on_disk == expected);
      REQUIRE(on_disk.find("sk-0123456789abcdef0123456789abcd") != std::string::npos);
    }
  }

  SECTION("负向对照：普通内容不产生告警") {
    agenticdsl::SessionNode benign;
    benign.id = mgr.next_node_id();
    benign.parent_id = "";
    benign.branch_id = "main";
    benign.content = {{"role", "user"}, {"text", "this is a perfectly ordinary message"}};
    mgr.flush_append(benign);
    REQUIRE(warn.str().empty());
  }

  fs::remove_all(dir);
}

TEST_CASE("session export path also warns (fork/export is the share surface)",
          "[session_manager][credential][export]") {
  const auto dir = make_temp_dir("export");
  agenticdsl::SessionManager mgr(dir);

  std::ostringstream warn;
  mgr.set_credential_warning_stream(&warn);
  auto handle = mgr.open("src-session");

  agenticdsl::SessionNode node;
  node.id = mgr.next_node_id();
  node.parent_id = "";
  node.branch_id = "main";
  node.content = {{"role", "user"}, {"text", "AKIAIOSFODNN7EXAMPLE"}};
  mgr.flush_append(node);
  mgr.load_jsonl();  // 导出前置：索引需已填充

  warn.str("");
  mgr.export_branch_from("main", "", "exported-session");
  const std::string message = warn.str();
  INFO("export warning: " << message);
  REQUIRE(message.find("exported-session.jsonl") != std::string::npos);

  fs::remove_all(dir);
}
