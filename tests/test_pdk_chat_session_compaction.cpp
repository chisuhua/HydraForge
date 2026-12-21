// tests/test_chat_session_compaction.cpp
// 功能描述：压缩 v2 在 chat 路径的检查点与溢出恢复（ADR-0079 v1.3 / Pi #19 #20 #21 #27 #30）
// 设计依据：openspec/changes/2026-12-01-compaction-v2-adr0079/specs/compaction-v2/spec.md
// 作者：HydraForge compaction-v2 change
// 最后修改日期：2026-12-01
#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/contract/model_catalog.h>
#include <agenticdsl/pdk/chat_session.h>
#include <common/tools/registry.h>
#include <core/session_manager.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace hydraforge::pdk;
namespace fs = std::filesystem;

namespace {

class TempDir {
 public:
  TempDir() {
    static std::atomic<int> counter{0};
    path_ = fs::temp_directory_path() /
            ("hf_compaction_chat_" + std::to_string(counter.fetch_add(1)) + "_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(path_);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path_, ec);
  }
  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

/// 超大消息体（≈ 1000 token，按 chars/4 估算）
std::string big_text(const std::string& tag) {
  return tag + std::string(4000, 'x');
}

/// 可编排的 turn provider：记录请求、按队列返回 finish_reason。
class ScriptedProvider : public agenticdsl::ITurnProvider {
 public:
  std::vector<std::string> finish_reasons;  // 依次消费；耗尽后默认 "stop"
  std::atomic<int> calls{0};
  std::vector<agenticdsl::TurnRequest> requests;

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest& req,
                                    std::stop_token) override {
    requests.push_back(req);
    const int idx = calls.fetch_add(1);
    agenticdsl::TurnResponse resp;
    resp.ok = true;
    // 摘要请求（单条 user + 固定模板开头）⇒ 返回短摘要；其余返回大体量文本，
    // 以便「上下文超过阈值」在少数几轮内可达。
    const bool is_summary = req.messages.size() == 1 &&
                            req.messages.front().content.rfind("Summarize", 0) == 0;
    resp.text = is_summary ? std::string("SUMMARY-BODY") : big_text("answer-");
    resp.finish_reason = idx < static_cast<int>(finish_reasons.size())
                             ? finish_reasons[static_cast<std::size_t>(idx)]
                             : std::string{"stop"};
    return resp;
  }
};

int count_compaction_entries(agenticdsl::SessionManager& mgr) {
  int n = 0;
  for (const auto& node : mgr.load_jsonl()) {
    if (node.type == "compaction") ++n;
  }
  return n;
}

struct Fixture {
  TempDir tmp;
  std::shared_ptr<agenticdsl::InMemoryBus> bus = std::make_shared<agenticdsl::InMemoryBus>();
  agenticdsl::ToolRegistry registry;
  agenticdsl::SessionManager mgr{tmp.path()};
  AgentConfig agent;
  SessionConfig sess;
  std::shared_ptr<ScriptedProvider> provider = std::make_shared<ScriptedProvider>();
  std::unique_ptr<ChatSession> session;
  std::string sid = "sess_compact";

  explicit Fixture(bool with_provider = true, bool enable_turn_loop = true) {
    agent.provider = "mock";
    // ADR-0095 阶段 A：显式 enable_turn_loop=true 缺 provider 会 fail-fast（不再隐式落 legacy）。
    // 依赖 legacy loop/run 的用例必须显式 enable_turn_loop=false。
    agent.enable_turn_loop = enable_turn_loop;
    // 阈值 = 16384 - 15000 = 1384 token（≈ 5536 chars）；两条 3000 字符消息即可超过
    agent.compaction_reserve_tokens = 15000;
    agent.compaction_keep_recent_tokens = 500;  // 切点靠近尾部
    sess.persist_dir = tmp.path().string();
    mgr.open(sid);
    session = std::make_unique<ChatSession>(nullptr, bus, &registry, agent, sess, nullptr,
                                            nullptr, nullptr, nullptr, &mgr);
    if (with_provider) session->set_provider(provider);
    // ADR-0091 §二.7.4：装配期能力位（脚本化 provider 走原生协议路径）。
    session->set_model_capabilities(true);
  }
};

}  // namespace

TEST_CASE("compaction triggers before a prompt once the projection exceeds the threshold",
          "[compaction][chat][checkpoint][pi-20]") {
  Fixture f;
  bool before_seen = false;
  bool success_seen = false;
  std::size_t tokens_before = 0;
  std::string first_kept;
  f.bus->subscribe("context.compact.before", [&](const agenticdsl::BusEvent& ev) {
    before_seen = true;
    tokens_before = ev.payload.data.value("tokens_before", 0);
    REQUIRE(ev.payload.data.value("reason", std::string{}) == "before_prompt");
  });
  f.bus->subscribe("context.compact.success", [&](const agenticdsl::BusEvent& ev) {
    success_seen = true;
    first_kept = ev.payload.data.value("first_kept_entry_id", std::string{});
    REQUIRE(ev.payload.data.value("tokens_after", 0) <
            static_cast<std::size_t>(ev.payload.data.value("tokens_before", 0)));
  });

  REQUIRE(f.session->chat(big_text("first-")).success);
  // 第一轮：文件里还没有历史 ⇒ 不压缩
  REQUIRE(count_compaction_entries(f.mgr) == 0);
  REQUIRE(f.session->chat(big_text("second-")).success);
  f.bus->wait_for_drain();

  REQUIRE(before_seen);
  REQUIRE(success_seen);
  REQUIRE(tokens_before > 0);
  REQUIRE_FALSE(first_kept.empty());
  REQUIRE(count_compaction_entries(f.mgr) == 1);

  // 摘要置顶：投影以 system 快照（若有）+ 带固定前缀的 user 摘要开头
  const auto hist = f.session->history();
  REQUIRE_FALSE(hist.empty());
  std::size_t first_user = hist.size();
  for (std::size_t i = 0; i < hist.size(); ++i) {
    if (hist[i]["role"].get<std::string>() == "user") { first_user = i; break; }
  }
  REQUIRE(first_user < hist.size());
  if (first_user == 1) {
    // 有 system 快照 ⇒ 它必须在摘要**之前**（V5b）
    REQUIRE(hist[0]["role"].get<std::string>() == "system");
  }
  REQUIRE(hist[first_user]["content"].get<std::string>().find(
              "The conversation history before this point was compacted") == 0);
}

TEST_CASE("host gate can cancel a compaction",
          "[compaction][chat][gate][pi-30]") {
  Fixture f;
  f.session->set_compaction_gate(
      [](const CompactionRequest&) { return CompactionDecision::kCancel; });
  bool failed_seen = false;
  f.bus->subscribe("context.compact.failed", [&](const agenticdsl::BusEvent& ev) {
    failed_seen = true;
    REQUIRE(ev.payload.data.value("reason", std::string{}) == "cancelled");
  });

  REQUIRE(f.session->chat(big_text("a-")).success);
  REQUIRE(f.session->chat(big_text("b-")).success);
  f.bus->wait_for_drain();

  REQUIRE(failed_seen);
  REQUIRE(count_compaction_entries(f.mgr) == 0);
}

TEST_CASE("host summarizer replaces the summary body",
          "[compaction][chat][summarizer][pi-30]") {
  Fixture f;
  f.session->set_compaction_summarizer([](const std::string&) { return std::string("CUSTOM"); });

  REQUIRE(f.session->chat(big_text("a-")).success);
  REQUIRE(f.session->chat(big_text("b-")).success);

  int n = 0;
  for (const auto& node : f.mgr.load_jsonl()) {
    if (node.type != "compaction") continue;
    ++n;
    REQUIRE(node.meta["summary"].get<std::string>() == "CUSTOM");
  }
  REQUIRE(n == 1);
}

TEST_CASE("without a provider compaction fails visibly instead of silently",
          "[compaction][chat][no-provider]") {
  Fixture f(/*with_provider=*/false, /*enable_turn_loop=*/false);
  // 无 provider + 显式 enable_turn_loop=false => chat 走 legacy loop/run 路径，需要一个 mock 工具
  f.registry.register_tool_function(
      "loop/run",
      agenticdsl::ToolMetadata{.name = "loop/run",
                               .description = "mock",
                               .domain = "loop",
                               .category = agenticdsl::ToolCategory::Execute,
                               .min_layer = agenticdsl::LayerProfile::Workflow,
                               .allowed_layers = {agenticdsl::LayerProfile::Workflow}},
      [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
        return nlohmann::json{{"ok", true}, {"response", big_text("r-")}, {"steps", 1},
                              {"tokens_used", 0}, {"cost_usd", 0.0}};
      });

  std::string reason;
  f.bus->subscribe("context.compact.failed", [&](const agenticdsl::BusEvent& ev) {
    reason = ev.payload.data.value("reason", std::string{});
  });

  REQUIRE(f.session->chat(big_text("a-")).success);
  REQUIRE(f.session->chat(big_text("b-")).success);
  f.bus->wait_for_drain();

  REQUIRE(reason == "no_provider");
  REQUIRE(count_compaction_entries(f.mgr) == 0);
}

TEST_CASE("a truncated response triggers exactly one compaction retry",
          "[compaction][chat][overflow][pi-27]") {
  Fixture f;
  // 第一轮正常；第二轮首次调用返回 length（截断）；重跑返回 stop
  f.provider->finish_reasons = {"stop", "length"};
  // 只让「溢出恢复」那次压缩生效（before_prompt 被门控取消）⇒ 可确定性观察重试
  f.session->set_compaction_gate([](const CompactionRequest& req) {
    return req.reason == "before_prompt" ? CompactionDecision::kCancel
                                         : CompactionDecision::kProceed;
  });

  REQUIRE(f.session->chat(big_text("a-")).success);
  const auto r = f.session->chat(big_text("b-"));
  f.bus->wait_for_drain();

  REQUIRE(r.success);
  // 两次 provider 调用：第一次截断 + 重跑一次
  // 1(chat1) + 1(截断) + 1(摘要) + 1(重试)
  REQUIRE(f.provider->calls.load() == 4);
  REQUIRE(count_compaction_entries(f.mgr) == 1);
}

TEST_CASE("below threshold nothing happens",
          "[compaction][chat][noop]") {
  Fixture f;
  int events = 0;
  f.bus->subscribe("context.compact.before", [&](const agenticdsl::BusEvent&) { ++events; });

  REQUIRE(f.session->chat("short question").success);
  REQUIRE(f.session->chat("another short question").success);
  f.bus->wait_for_drain();

  REQUIRE(events == 0);
  REQUIRE(count_compaction_entries(f.mgr) == 0);
}

TEST_CASE("manual compaction ignores the threshold",
          "[compaction][chat][manual]") {
  Fixture f;
  REQUIRE(f.session->chat(big_text("only-")).success);
  const std::size_t written = f.session->compact_now();
  REQUIRE(written > 0);
  REQUIRE(count_compaction_entries(f.mgr) == 1);
}

TEST_CASE("switching branches leaves a branch summary in the new branch",
          "[compaction][chat][branch-summary][pi-28]") {
  Fixture f;
  REQUIRE(f.session->chat(big_text("a-")).success);
  const std::string main_leaf = f.mgr.get_branch_leaf("main");
  REQUIRE_FALSE(main_leaf.empty());
  const std::string side = f.mgr.fork(main_leaf, "side");
  REQUIRE_FALSE(side.empty());

  const std::size_t written = f.session->switch_branch_with_summary(side);
  REQUIRE(written > 0);

  bool found = false;
  for (const auto& node : f.mgr.load_jsonl()) {
    if (node.type != "branch_summary") continue;
    found = true;
    REQUIRE(node.branch_id == side);
    REQUIRE(node.meta["from_id"].get<std::string>() == main_leaf);
    REQUIRE(node.parent_id == main_leaf);  // 换枝点
  }
  REQUIRE(found);

  // 新枝上下文含该摘要（role == user，带 branch 前缀）
  bool has_branch_summary = false;
  for (const auto& m : f.session->history()) {
    if (!m.is_object() || !m.contains("content") || !m["content"].is_string()) continue;
    if (m["content"].get<std::string>().find(
            "The following is a summary of a branch") != std::string::npos) {
      has_branch_summary = true;
      REQUIRE(m["role"].get<std::string>() == "user");
    }
  }
  REQUIRE(has_branch_summary);
}

// ==================== Pi #17：模型变更落成 entry ====================

TEST_CASE("set_model records a model_change entry and affects the next request",
          "[compaction][chat][model-change][pi-17]") {
  Fixture f;
  REQUIRE(f.session->chat(big_text("a-")).success);
  const auto before = f.mgr.load_jsonl().size();

  REQUIRE(f.session->set_model("deepseek-chat"));

  const auto loaded = f.mgr.load_jsonl();
  REQUIRE(loaded.size() == before + 1);
  REQUIRE(loaded.back().type == "model_change");
  REQUIRE(loaded.back().meta["model"].get<std::string>() == "deepseek-chat");

  // 下一轮请求用新模型
  REQUIRE(f.session->chat("hello").success);
  REQUIRE(f.provider->requests.back().model == "deepseek-chat");

  // model_change 不进上下文
  for (const auto& m : f.session->history()) {
    if (!m.is_object() || !m.contains("content") || !m["content"].is_string()) continue;
    REQUIRE(m["content"].get<std::string>() != "deepseek-chat");
  }
}

// ==================== Pi #17：思考级别变更落成 entry ====================

TEST_CASE("set_thinking_level records a thinking_level entry and affects the next request",
          "[compaction][chat][thinking-level][pi-17]") {
  Fixture f;
  REQUIRE(f.session->chat(big_text("a-")).success);
  const auto before = f.mgr.load_jsonl().size();

  REQUIRE(f.session->set_thinking_level(agenticdsl::ThinkingLevel::medium));

  // ① 落 entry（类型 + 可读名载荷，不是整数字面量）
  const auto loaded = f.mgr.load_jsonl();
  REQUIRE(loaded.size() == before + 1);
  REQUIRE(loaded.back().type == "thinking_level");
  REQUIRE(loaded.back().meta["thinking_level"].get<std::string>() == "medium");

  // ② 下一轮请求带该级别
  REQUIRE(f.session->chat("hello").success);
  REQUIRE(f.provider->requests.size() >= 1);
  const auto& last_req = f.provider->requests.back();
  REQUIRE(last_req.thinking_level.has_value());
  REQUIRE(*last_req.thinking_level == agenticdsl::ThinkingLevel::medium);

  // ③ thinking_level 不进上下文
  for (const auto& m : f.session->history()) {
    if (!m.is_object() || !m.contains("content") || !m["content"].is_string()) continue;
    REQUIRE(m["content"].get<std::string>() != "medium");
  }
}

TEST_CASE("no thinking level is requested until one is set",
          "[compaction][chat][thinking-level][pi-17]") {
  Fixture f;
  REQUIRE(f.session->chat("hello").success);
  REQUIRE(f.provider->requests.size() >= 1);
  // 未设置 ⇒ 不请求（请求体逐字节不变）
  REQUIRE_FALSE(f.provider->requests.back().thinking_level.has_value());
}

// ==================== Pi #16：context_edit ====================

TEST_CASE("edit_context rewrites the projection and keeps the original entry",
          "[compaction][chat][context-edit][pi-16]") {
  Fixture f;
  REQUIRE(f.session->chat("first question").success);
  REQUIRE(f.session->chat("second question").success);

  const auto ids = f.session->history_entry_ids();
  REQUIRE(ids.size() >= 3);  // user1 / assistant1 / user2 (+ assistant2 可能尚未刷新)
  // 定位第一条 user 消息
  const std::string target = ids[0];
  REQUIRE_FALSE(target.empty());

  REQUIRE(f.session->edit_context(target, std::string("EDITED-QUESTION")));

  const auto hist = f.session->history();
  REQUIRE_FALSE(hist.empty());
  REQUIRE(hist[0]["content"].get<std::string>() == "EDITED-QUESTION");

  // 原始 entry 不变（INV-3）
  bool original_intact = false;
  for (const auto& node : f.mgr.load_jsonl()) {
    if (node.id != target) continue;
    original_intact = node.content["content"].get<std::string>() == "first question";
  }
  REQUIRE(original_intact);
}

TEST_CASE("edit_context with null replacement drops the message from the context",
          "[compaction][chat][context-edit][pi-16]") {
  Fixture f;
  REQUIRE(f.session->chat("secret question").success);
  const auto ids = f.session->history_entry_ids();
  REQUIRE_FALSE(ids.empty());

  REQUIRE(f.session->edit_context(ids[0], std::nullopt));
  for (const auto& m : f.session->history()) {
    if (!m.is_object() || !m.contains("content") || !m["content"].is_string()) continue;
    REQUIRE(m["content"].get<std::string>() != "secret question");
  }
}

TEST_CASE("edit_context rejects an unknown entry id",
          "[compaction][chat][context-edit][guard]") {
  Fixture f;
  REQUIRE(f.session->chat("q").success);
  REQUIRE_FALSE(f.session->edit_context("node_does_not_exist", std::string("x")));
}

TEST_CASE("SessionConfig::compact_threshold_tokens overrides the model-derived threshold",
          "[compaction][chat][threshold-override]") {
  Fixture f;
  // 模型窗口推导的阈值远高于这两条短消息；显式覆盖到 1 ⇒ 必然触发
  f.session.reset();
  SessionConfig cfg = f.sess;
  cfg.compact_threshold_tokens = 1;
  auto session = std::make_unique<ChatSession>(nullptr, f.bus, &f.registry, f.agent, cfg,
                                               nullptr, nullptr, nullptr, nullptr, &f.mgr);
  session->set_provider(f.provider);
  // ADR-0091 §二.7.4：装配期能力位（脚本化 provider 走原生协议路径）。
  session->set_model_capabilities(true);

  REQUIRE(session->chat("first").success);
  REQUIRE(session->chat("second").success);
  int n = 0;
  for (const auto& node : f.mgr.load_jsonl()) {
    if (node.type == "compaction") ++n;
  }
  REQUIRE(n >= 1);
}
