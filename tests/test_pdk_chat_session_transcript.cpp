// tests/test_pdk_chat_session_transcript.cpp
// transcript（SessionWriter）在 chat 路径的启用（`coding-agent-transcript-enablement`）。
//
// 覆盖：
//  - 默认关：不建目录、不产文件
//  - 开启后：conversation.user_message / assistant_message 落到 <persist>/transcripts/<id>.v1.jsonl
//  - C 裁决守卫（ADR-0090 §二.6）：白名单 13 项且不含 `harness.*`，transcript 中没有 harness 行
//  - 同一 ChatSession 连续 3 次 chat ⇒ user 行恰好 3 条（不会因 writer 重建而翻倍）
//  - 跨会话隔离：同一 bus 上两个 session 各写自己的文件
//  - 失败轮只写 user 行（不把错误当 assistant 对话）
//  - 目录 0700 / 文件 0600
#include <core/engine.h>
#include "catch_amalgamated.hpp"

#include "agenticdsl/pdk/chat_session.h"
#include "agenticdsl/contract/inmemory_bus.h"
#include "common/tools/registry.h"
#include "core/engine.h"
#include "core/session_writer.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <unistd.h>

using hydraforge::pdk::AgentConfig;
using hydraforge::pdk::ChatSession;
using hydraforge::pdk::SessionConfig;

namespace {

std::string make_temp_dir() {
  // 每个 fixture 独占一个目录：共用固定路径会让后建的 fixture 删掉前一个的目录
  // （其 writer 的文件句柄指向已删除 inode ⇒ 写入静默丢失，测试互相污染）。
  static int counter = 0;
  auto base = std::filesystem::temp_directory_path() /
              ("hf-transcript-test-" + std::to_string(::getpid()) + "-" +
               std::to_string(++counter));
  std::filesystem::remove_all(base);
  std::filesystem::create_directories(base);
  return base.string();
}

agenticdsl::ToolRegistry make_registry(bool loop_ok = true) {
  agenticdsl::ToolRegistry registry;
  agenticdsl::ToolMetadata meta{};
  meta.name = "loop/run";
  meta.description = "mock loop/run";
  meta.domain = "loop";
  meta.category = agenticdsl::ToolCategory::Execute;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  registry.register_tool_function(
      "loop/run", meta,
      [loop_ok](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
        if (!loop_ok) {
          return nlohmann::json{{"ok", false}, {"error", "boom"}};
        }
        return nlohmann::json{{"ok", true},
                              {"response", "mock reply"},
                              {"steps", 1},
                              {"tokens_used", 3},
                              {"cost_usd", 0.0}};
      });
  return registry;
}

struct Fixture {
  std::unique_ptr<agenticdsl::DSLEngine> engine;
  std::shared_ptr<agenticdsl::InMemoryBus> bus = std::make_shared<agenticdsl::InMemoryBus>();
  std::unique_ptr<agenticdsl::ToolRegistry> registry;
  std::unique_ptr<ChatSession> session;
  std::string dir;
  std::string transcript_dir;

  Fixture(bool enable_transcript, bool loop_ok = true) {
    dir = make_temp_dir();
    transcript_dir = (std::filesystem::path(dir) / "transcripts").string();
    engine = std::make_unique<agenticdsl::DSLEngine>(std::vector<agenticdsl::ParsedGraph>{});
    engine->set_interaction_bus(bus);
    registry = std::make_unique<agenticdsl::ToolRegistry>(make_registry(loop_ok));
    AgentConfig agent_cfg;  // enable_turn_loop 默认 false ⇒ 走 legacy loop/run
    agent_cfg.enable_turn_loop = false;  // V6 T1 pin (ADR-0095 V6 / loop-default-path-convergence)
    SessionConfig session_cfg;
    session_cfg.persist_dir = dir;
    session_cfg.enable_transcript = enable_transcript;
    session = std::make_unique<ChatSession>(engine.get(), bus, registry.get(), agent_cfg,
                                            session_cfg);
  }

  std::vector<nlohmann::json> read() {
    return agenticdsl::SessionWriter::read(session->session_id(), transcript_dir);
  }
};

int count_role(const std::vector<nlohmann::json>& rows, const std::string& role) {
  int n = 0;
  for (const auto& r : rows) {
    if (r.value("type", "") == "conversation" && r.value("role", "") == role) ++n;
  }
  return n;
}

}  // namespace

TEST_CASE("transcript is off by default", "[transcript][chat-session]") {
  Fixture fx(/*enable_transcript=*/false);
  auto result = fx.session->chat("hi");
  REQUIRE(result.success);
  fx.session->flush_transcript();
  REQUIRE_FALSE(std::filesystem::exists(fx.transcript_dir));
  REQUIRE(fx.read().empty());
}

TEST_CASE("enabled transcript records conversation rows for a chat turn",
          "[transcript][chat-session]") {
  Fixture fx(/*enable_transcript=*/true);
  auto result = fx.session->chat("hi");
  REQUIRE(result.success);
  REQUIRE(result.response == "mock reply");
  fx.session->flush_transcript();

  const auto rows = fx.read();
  REQUIRE(count_role(rows, "user") == 1);
  REQUIRE(count_role(rows, "assistant") == 1);

  const auto path = std::filesystem::path(fx.transcript_dir) / (fx.session->session_id() + ".v1.jsonl");
  REQUIRE(std::filesystem::exists(path));

  // payload 自带 session_id（SessionWriter 只写 payload.data，meta 不落盘）
  bool user_has_sid = false;
  for (const auto& r : rows) {
    if (r.value("type", "") == "conversation" && r.value("role", "") == "user") {
      user_has_sid = r["payload"].value("session_id", "") == fx.session->session_id();
    }
  }
  REQUIRE(user_has_sid);
}

TEST_CASE("transcript never contains harness topics (ADR-0090 §2.6 ruling)",
          "[transcript][chat-session][pi-guard]") {
  const auto& topics = agenticdsl::SessionWriter::whitelisted_topics();
  REQUIRE(topics.size() == agenticdsl::SessionWriterConfig::kWhitelistedTopicCount);
  REQUIRE(topics.size() == 13);
  for (const auto& t : topics) {
    REQUIRE(t.rfind("harness.", 0) != 0);
  }

  Fixture fx(/*enable_transcript=*/true);
  REQUIRE(fx.session->chat("hi").success);
  fx.session->flush_transcript();
  for (const auto& r : fx.read()) {
    REQUIRE_FALSE(r.dump().find("harness.") != std::string::npos);
  }
}

TEST_CASE("three chats produce exactly three user rows (single writer)",
          "[transcript][chat-session]") {
  Fixture fx(/*enable_transcript=*/true);
  for (int i = 0; i < 3; ++i) {
    REQUIRE(fx.session->chat("turn " + std::to_string(i)).success);
  }
  fx.session->flush_transcript();
  const auto rows = fx.read();
  REQUIRE(count_role(rows, "user") == 3);
  REQUIRE(count_role(rows, "assistant") == 3);
}

TEST_CASE("transcript files are isolated per session on a shared bus",
          "[transcript][chat-session]") {
  Fixture a(/*enable_transcript=*/true);
  Fixture b(/*enable_transcript=*/true);
  // 让两个 session 共享同一个 bus
  b.engine->set_interaction_bus(a.bus);
  // 重建 b 的 session 以使用 a 的 bus（构造顺序决定 writer 的订阅对象）
  SessionConfig cfg;
  cfg.persist_dir = b.dir;
  cfg.enable_transcript = true;
  AgentConfig agent_cfg;
  agent_cfg.enable_turn_loop = false;  // V6 T1 pin (ADR-0095 V6 / loop-default-path-convergence)
  b.session = std::make_unique<ChatSession>(b.engine.get(), a.bus, b.registry.get(), agent_cfg, cfg);

  REQUIRE(a.session->chat("from a").success);
  REQUIRE(b.session->chat("from b").success);
  a.session->flush_transcript();
  b.session->flush_transcript();

  auto read_of = [](const std::string& dir, const std::string& id) {
    return agenticdsl::SessionWriter::read(
        id, (std::filesystem::path(dir) / "transcripts").string());
  };
  const auto rows_a = read_of(a.dir, a.session->session_id());
  const auto rows_b = read_of(b.dir, b.session->session_id());
  REQUIRE(count_role(rows_a, "user") == 1);
  REQUIRE(count_role(rows_b, "user") == 1);
  for (const auto& r : rows_a) {
    REQUIRE(r["payload"].value("session_id", "") == a.session->session_id());
  }
  for (const auto& r : rows_b) {
    REQUIRE(r["payload"].value("session_id", "") == b.session->session_id());
  }
}

TEST_CASE("failed turn writes the user row but no assistant row",
          "[transcript][chat-session]") {
  Fixture fx(/*enable_transcript=*/true, /*loop_ok=*/false);
  auto result = fx.session->chat("hi");
  REQUIRE_FALSE(result.success);
  fx.session->flush_transcript();
  const auto rows = fx.read();
  REQUIRE(count_role(rows, "user") == 1);
  REQUIRE(count_role(rows, "assistant") == 0);
}

TEST_CASE("transcript dir and file permissions are 0700 / 0600",
          "[transcript][chat-session]") {
  Fixture fx(/*enable_transcript=*/true);
  REQUIRE(fx.session->chat("hi").success);
  fx.session->flush_transcript();

  const auto dir_perms = std::filesystem::status(fx.transcript_dir).permissions();
  REQUIRE((dir_perms & std::filesystem::perms::group_all) == std::filesystem::perms::none);
  REQUIRE((dir_perms & std::filesystem::perms::others_all) == std::filesystem::perms::none);

  const auto file = std::filesystem::path(fx.transcript_dir) / (fx.session->session_id() + ".v1.jsonl");
  const auto file_perms = std::filesystem::status(file).permissions();
  REQUIRE((file_perms & std::filesystem::perms::group_all) == std::filesystem::perms::none);
  REQUIRE((file_perms & std::filesystem::perms::others_all) == std::filesystem::perms::none);
  REQUIRE(std::filesystem::exists(file));
}
