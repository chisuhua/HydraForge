// tests/test_session_persistence.cpp
// T1 Session 持久化测试: save-restore, corrupted JSON, stale cleanup
// 关联: openspec/changes/pdk-chat-demo-v1-recap/tasks.md §T1

#include "catch_amalgamated.hpp"

#include <agenticdsl/pdk/chat_session.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/event_builder.h>
#include <agenticdsl/contract/iinteraction_bus.h>
#include <core/types/tool_result.h>
#include "test_helpers/mock_bus.h"

using namespace hydraforge::pdk;

namespace {

// RAII 临时目录 fixture
class TempDir {
public:
    explicit TempDir(const std::string& prefix = "hf_test_") {
        auto t = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() / (prefix + std::to_string(t));
        std::filesystem::create_directories(path_);
        path_str_ = path_.string();
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    const std::string& str() const { return path_str_; }
    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
    std::string path_str_;
};

void write_file(const std::filesystem::path& p, const std::string& content) {
    std::ofstream f(p);
    f << content;
}

}  // namespace

TEST_CASE("session persistence: save and restore across processes", "[session][persistence]") {
    TempDir tmp;
    auto bus = std::make_shared<agenticdsl::test::MockBus>();

    AgentConfig agent;
    agent.enable_turn_loop = false;  // V6 T1 pin (ADR-0095 V6 / loop-default-path-convergence)
    agent.provider = "mock";
    SessionConfig sess;
    sess.persist_dir = tmp.str();

    // 进程 1: 保存 session
    std::string saved_id;
    {
        ChatSession s1(nullptr, bus, nullptr, agent, sess);
        saved_id = s1.session_id();
        // 手动塞入 history (绕过 chat() - 避免 LLM 调用)
        // 利用 save_to_disk 落盘
        REQUIRE(s1.save_to_disk());
        REQUIRE(std::filesystem::exists(tmp.path() / (saved_id + ".json")));
    }

    // 进程 2: 恢复 session
    {
        ChatSession s2(nullptr, bus, nullptr, agent, sess);
        REQUIRE(s2.load_from_disk(saved_id));
        REQUIRE(s2.session_id() == saved_id);
        // history 为空但 session 恢复成功
        REQUIRE(s2.history().empty());
    }
}

TEST_CASE("session persistence: corrupted JSON degrades gracefully", "[session][persistence]") {
    TempDir tmp;
    auto bus = std::make_shared<agenticdsl::test::MockBus>();

    AgentConfig agent;
    agent.enable_turn_loop = false;  // V6 T1 pin (ADR-0095 V6 / loop-default-path-convergence)
    SessionConfig sess;
    sess.persist_dir = tmp.str();

    // 写入损坏的 JSON 文件
    auto corrupt_path = tmp.path() / "sess_corrupt.json";
    write_file(corrupt_path, "{ this is not valid json ]]]");

    ChatSession s(nullptr, bus, nullptr, agent, sess);
    // 损坏 JSON 应返回 false 而非抛异常
    REQUIRE_FALSE(s.load_from_disk("sess_corrupt"));
    // session_id 未被覆盖 (保持新生成的)
    REQUIRE_FALSE(s.session_id().empty());
}

TEST_CASE("session persistence: stale cleanup removes old files", "[session][persistence]") {
    TempDir tmp;
    auto bus = std::make_shared<agenticdsl::test::MockBus>();

    AgentConfig agent;
    agent.enable_turn_loop = false;  // V6 T1 pin (ADR-0095 V6 / loop-default-path-convergence)
    SessionConfig sess;
    sess.persist_dir = tmp.str();

    // 创建一个合法的 session 文件
    {
        ChatSession s(nullptr, bus, nullptr, agent, sess);
        REQUIRE(s.save_to_disk());
    }

    // 创建一个 "陈旧" 文件 - 手动设置 mtime 为 >24h 前
    auto stale_path = tmp.path() / "sess_old.json";
    write_file(stale_path, R"({"schema_version":1,"session_id":"sess_old","history":[]})");

    // 将 stale 文件的 mtime 设为 25h 前
    auto old_time = std::filesystem::file_time_type::clock::now()
                    - std::chrono::hours(25);
    std::filesystem::last_write_time(stale_path, old_time);

    // 验证两个文件都在
    auto sessions = ChatSession::list_sessions(tmp.str());
    REQUIRE(sessions.size() >= 2);

    // 执行清理 (max_age = 86400s = 24h)
    ChatSession::cleanup_stale(tmp.str(), 86400);

    // stale 文件应被删除, 新文件保留
    REQUIRE_FALSE(std::filesystem::exists(stale_path));
    auto sessions_after = ChatSession::list_sessions(tmp.str());
    REQUIRE(sessions_after.size() == 1);
    REQUIRE(sessions_after[0] != "sess_old");
}

TEST_CASE("session persistence: list_sessions scans persist_dir", "[session][persistence]") {
    TempDir tmp;
    auto bus = std::make_shared<agenticdsl::test::MockBus>();

    AgentConfig agent;
    agent.enable_turn_loop = false;  // V6 T1 pin (ADR-0095 V6 / loop-default-path-convergence)
    SessionConfig sess;
    sess.persist_dir = tmp.str();

    // 保存 3 个 sessions
    std::vector<std::string> ids;
    for (int i = 0; i < 3; ++i) {
        ChatSession s(nullptr, bus, nullptr, agent, sess);
        REQUIRE(s.save_to_disk());
        ids.push_back(s.session_id());
    }

    auto sessions = ChatSession::list_sessions(tmp.str());
    REQUIRE(sessions.size() == 3);
    // 验证每个 id 都在列表中
    for (const auto& id : ids) {
        bool found = false;
        for (const auto& sid : sessions) {
            if (sid == id) { found = true; break; }
        }
        REQUIRE(found);
    }
}

TEST_CASE("session persistence: schema version mismatch rejected", "[session][persistence]") {
    TempDir tmp;
    auto bus = std::make_shared<agenticdsl::test::MockBus>();

    AgentConfig agent;
    agent.enable_turn_loop = false;  // V6 T1 pin (ADR-0095 V6 / loop-default-path-convergence)
    SessionConfig sess;
    sess.persist_dir = tmp.str();

    // 写入 schema_version=999 的文件
    auto bad_path = tmp.path() / "sess_v999.json";
    write_file(bad_path, R"({"schema_version":999,"session_id":"sess_v999","history":[]})");

    ChatSession s(nullptr, bus, nullptr, agent, sess);
    REQUIRE_FALSE(s.load_from_disk("sess_v999"));
}

// ────────────────────────────────────────────────────────────────
// 1.5 会话持久化统一（JSONL 单写者）
//   - 注入了 SessionManager ⇒ legacy JSON 快照**不再**产生（单写者）
//   - 加载：JSONL 优先；JSONL 为空但有 legacy JSON ⇒ 先迁移再恢复
//   - 验收：harness 一轮后，SessionManager 侧 build_context 与内存 history 逐条同源
// ────────────────────────────────────────────────────────────────

#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <common/tools/registry.h>
#include <core/session_manager.h>

namespace {

/// 单响应 turn provider（1 turn 文本，不触发工具）。
class OneShotTurnProvider : public agenticdsl::ITurnProvider {
 public:
  std::string text = "ok from provider";
  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&, std::stop_token) override {
    agenticdsl::TurnResponse r;
    r.ok = true;
    r.text = text;
    return r;
  }
};

/// 带一个可执行工具的 registry（harness 需要非空 registry）。
agenticdsl::ToolRegistry make_registry_with_echo() {
  agenticdsl::ToolRegistry registry;
  agenticdsl::ToolMetadata meta{
      .name = "demo/echo",
      .description = "Echo the input back",
      .domain = "demo",
      .category = agenticdsl::ToolCategory::ReadOnly,
      .min_layer = agenticdsl::LayerProfile::Workflow,
      .approval = agenticdsl::ApprovalPolicy{}};
  registry.register_tool_function(
      "demo/echo", meta,
      [](const std::unordered_map<std::string, std::string>& args) {
        auto it = args.find("input");
        return nlohmann::json{{"echo", it == args.end() ? std::string() : it->second}};
      });
  return registry;
}

std::vector<std::string> roles_of(const std::vector<nlohmann::json>& msgs) {
  std::vector<std::string> out;
  out.reserve(msgs.size());
  for (const auto& m : msgs) out.push_back(m.value("role", std::string()));
  return out;
}

std::vector<std::string> contents_of(const std::vector<nlohmann::json>& msgs) {
  std::vector<std::string> out;
  out.reserve(msgs.size());
  for (const auto& m : msgs) out.push_back(m.value("content", std::string()));
  return out;
}

}  // namespace

TEST_CASE("session persistence: JSONL is the single writer when a SessionManager is injected",
          "[session][persistence][jsonl-writer]") {
  TempDir tmp;
  auto bus = std::make_shared<agenticdsl::test::MockBus>();

  AgentConfig agent;
  agent.enable_turn_loop = false;  // V6 T1 pin (ADR-0095 V6 / loop-default-path-convergence)
  agent.provider = "mock";
  SessionConfig sess;
  sess.persist_dir = tmp.str();

  agenticdsl::SessionManager mgr(tmp.path());
  ChatSession s(nullptr, bus, nullptr, agent, sess, nullptr, nullptr, nullptr, nullptr, &mgr);

  const std::string id = s.session_id();
  // 单写者：不再产生 legacy JSON 快照
  REQUIRE(s.save_to_disk());
  REQUIRE_FALSE(std::filesystem::exists(tmp.path() / (id + ".json")));

  // 未注入 SessionManager 的宿主仍走 legacy 快照（向后兼容）
  ChatSession legacy_only(nullptr, bus, nullptr, agent, sess);
  REQUIRE(legacy_only.save_to_disk());
  REQUIRE(std::filesystem::exists(tmp.path() / (legacy_only.session_id() + ".json")));
}

TEST_CASE("session persistence: JSONL restore rebuilds history from the tree",
          "[session][persistence][jsonl-restore]") {
  TempDir tmp;
  auto bus = std::make_shared<agenticdsl::test::MockBus>();

  AgentConfig agent;
  agent.enable_turn_loop = false;  // V6 T1 pin (ADR-0095 V6 / loop-default-path-convergence)
  agent.provider = "mock";
  SessionConfig sess;
  sess.persist_dir = tmp.str();

  const std::string sid = "sess_jsonl";
  {
    agenticdsl::SessionManager mgr(tmp.path());
    mgr.open(sid);
    std::string parent;
    for (const auto& msg : std::vector<nlohmann::json>{
             nlohmann::json{{"role", "user"}, {"content", "hello"}},
             nlohmann::json{{"role", "assistant"}, {"content", "world"}}}) {
      agenticdsl::SessionNode node;
      node.id = mgr.next_node_id();
      node.parent_id = parent;
      node.branch_id = "main";
      node.content = msg;
      mgr.flush_append(node);
      parent = node.id;
    }
  }

  agenticdsl::SessionManager mgr2(tmp.path());
  ChatSession s(nullptr, bus, nullptr, agent, sess, nullptr, nullptr, nullptr, nullptr, &mgr2);
  REQUIRE(s.load_from_disk(sid));
  REQUIRE(s.session_id() == sid);
  REQUIRE(roles_of(s.history()) == std::vector<std::string>{"user", "assistant"});
  REQUIRE(contents_of(s.history()) == std::vector<std::string>{"hello", "world"});
}

TEST_CASE("session persistence: legacy JSON snapshot is migrated into the JSONL tree",
          "[session][persistence][migration]") {
  TempDir tmp;
  auto bus = std::make_shared<agenticdsl::test::MockBus>();

  AgentConfig agent;
  agent.enable_turn_loop = false;  // V6 T1 pin (ADR-0095 V6 / loop-default-path-convergence)
  agent.provider = "mock";
  SessionConfig sess;
  sess.persist_dir = tmp.str();

  // 旧形态快照：ChatSession::save_to_disk 写出的 "history" 数组
  const std::string sid = "sess_legacy";
  write_file(tmp.path() / (sid + ".json"),
             R"({"schema_version":1,"session_id":"sess_legacy","history":[)"
             R"({"role":"user","content":"old question"},{"role":"assistant","content":"old answer"}]})");

  agenticdsl::SessionManager mgr(tmp.path());
  ChatSession s(nullptr, bus, nullptr, agent, sess, nullptr, nullptr, nullptr, nullptr, &mgr);
  REQUIRE(s.load_from_disk(sid));
  REQUIRE(roles_of(s.history()) == std::vector<std::string>{"user", "assistant"});
  REQUIRE(contents_of(s.history()) == std::vector<std::string>{"old question", "old answer"});
  // 迁移后 JSONL 树存在 ⇒ 单写者接管
  REQUIRE(std::filesystem::exists(tmp.path() / (sid + ".jsonl")));
}

TEST_CASE("session persistence: harness turn and SessionManager agree on the same messages",
          "[session][persistence][parity]") {
  TempDir tmp;
  auto bus = std::make_shared<agenticdsl::test::MockBus>();

  AgentConfig agent;
  agent.provider = "mock";
  agent.enable_turn_loop = true;
  SessionConfig sess;
  sess.persist_dir = tmp.str();

  auto registry = make_registry_with_echo();
  agenticdsl::SessionManager mgr(tmp.path());
  const std::string sid = "sess_parity";
  mgr.open(sid);

  ChatSession s(nullptr, bus, &registry, agent, sess, nullptr, nullptr, nullptr, nullptr, &mgr);
  s.set_provider(std::make_shared<OneShotTurnProvider>());
  // ADR-0091 §二.7.4：装配期能力位（脚本化 provider 走原生协议路径）。
  s.set_model_capabilities(true);

  auto result = s.chat("hello jsonl");
  REQUIRE(result.success);

  // 内存侧：user + assistant
  const auto hist_roles = roles_of(s.history());
  REQUIRE(hist_roles == std::vector<std::string>{"user", "assistant"});

  // JSONL 侧：build_context_entries 与内存逐条同源（验收判据）
  const auto loaded = mgr.load_jsonl();
  REQUIRE(loaded.size() == hist_roles.size());
  const auto entries = mgr.build_context_entries(loaded.back().id);
  REQUIRE(entries.size() == hist_roles.size());
  for (size_t i = 0; i < entries.size(); ++i) {
    REQUIRE(entries[i].content.value("role", std::string()) == hist_roles[i]);
    REQUIRE(entries[i].content.value("content", std::string()) ==
            contents_of(s.history())[i]);
  }
}
