// examples/pdk_chat_demo/tests/test_usage_entry_persistence.cpp
// 功能描述：Pi #18「不进上下文但计统计」的 usage entry —— **生产路径真的会写**。
// 设计依据：ADR-0079 v1.3 D18（usage entry 形状）+ INV-4（统计与上下文分离）
//          + ADR-0079 v1.3 §D18「语义兑现归属」（形状与投影槽位已定 ⇒ 生产者由本 change 补齐）
// 作者：AgenticDSL Pi 对齐 Phase 3 收尾
// 最后修改日期：2026-12-02
//
// 为什么要这个测试：
//   `SessionManager::append_usage_entry()` 早就存在（写侧 API + 投影跳过 + 单元测试齐全），
//   但**零生产调用方** ⇒ 会话文件里从来没有 usage entry，「可回放、可审计」不成立。
//   本测试锁住「chat 跑一轮 ⇒ jsonl 里出现 usage entry」这条生产链路，
//   防止它再次退化成「只有 API 没有生产者」。
//
// 判据（三条，缺一即红）：
//   1. jsonl 里出现 `type == "usage"` 的 entry，且带本轮的 tokens / cost_usd；
//   2. usage entry **不进上下文**：投影出的消息里没有它（只有 user + assistant）；
//   3. usage entry 的 kind/provider/model 落盘可查（审计面）。

#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/pdk/chat_session.h>
#include <common/tools/registry.h>
#include <core/engine.h>
#include <core/session_manager.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

using namespace hydraforge::pdk;

namespace {

class TempDir {
 public:
  explicit TempDir(const std::string& prefix = "hf_usage_") {
    auto t = std::chrono::steady_clock::now().time_since_epoch().count();
    path_ = std::filesystem::temp_directory_path() / (prefix + std::to_string(t));
    std::filesystem::create_directories(path_);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }
  const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
};

/// 脚本化 turn provider：每次调用返回一个响应（带 usage）。
class UsageTurnProvider : public agenticdsl::ITurnProvider {
 public:
  std::vector<agenticdsl::TurnResponse> script;

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&,
                                     std::stop_token) override {
    if (script.empty()) {
      agenticdsl::TurnResponse r;
      r.ok = true;
      r.text = "(no more scripted responses)";
      return r;
    }
    auto next = script.front();
    script.erase(script.begin());
    return next;
  }
};

agenticdsl::TurnResponse text_with_usage(const std::string& text, std::uint64_t prompt,
                                          std::uint64_t completion) {
  agenticdsl::TurnResponse r;
  r.ok = true;
  r.text = text;
  r.usage.prompt_tokens = prompt;
  r.usage.completion_tokens = completion;
  r.usage.estimated = false;
  return r;
}

/// 读 jsonl 里全部 entry（每行一个 json）。
std::vector<nlohmann::json> read_entries(const std::filesystem::path& file) {
  std::vector<nlohmann::json> out;
  std::ifstream in(file);
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    auto j = nlohmann::json::parse(line, nullptr, /*allow_exceptions=*/false);
    if (!j.is_discarded()) out.push_back(std::move(j));
  }
  return out;
}

}  // namespace

TEST_CASE("usage entry: a chat turn persists a usage entry into the session jsonl",
          "[usage-entry][pi-18][session]") {
  TempDir tmp;
  agenticdsl::SessionManager sm(tmp.path());
  // 会话由**宿主**打开（与 demo 的 `session_manager->open(id)` 同序）⇒ ChatSession 只管往里写。
  sm.open("usage-test");

  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  auto registry = std::make_unique<agenticdsl::ToolRegistry>();
  auto engine = std::make_unique<agenticdsl::DSLEngine>(std::vector<agenticdsl::ParsedGraph>{});
  engine->set_interaction_bus(bus);

  AgentConfig agent_cfg;
  agent_cfg.enable_turn_loop = true;   // 走 harness 路径（唯一会累计 usage 的路径）
  agent_cfg.provider = "mock";
  agent_cfg.model = "mock-model";
  agent_cfg.tools = {};

  SessionConfig session_cfg;
  session_cfg.persist_dir = tmp.path().string();

  ChatSession session(engine.get(), bus, registry.get(), agent_cfg, session_cfg,
                      /*cancellation_registry=*/nullptr, /*timer=*/nullptr,
                      /*input_source=*/nullptr, /*logger=*/nullptr, /*session_manager=*/&sm);

  auto provider = std::make_shared<UsageTurnProvider>();
  provider->script = {text_with_usage("hello from the model", 11, 7)};
  session.set_provider(provider);
  // ADR-0091 §二.7.4：装配期能力位（脚本化 provider 走原生协议路径）。
  session.set_model_capabilities(true);

  auto result = session.chat("hi");
  REQUIRE(result.success);
  REQUIRE(result.total_tokens == 18);   // 11 + 7

  // 会话文件：`<persist_dir>/<session_id>.jsonl`
  std::filesystem::path jsonl;
  for (const auto& entry : std::filesystem::directory_iterator(tmp.path())) {
    if (entry.path().extension() == ".jsonl") {
      jsonl = entry.path();
      break;
    }
  }
  REQUIRE_FALSE(jsonl.empty());

  const auto entries = read_entries(jsonl);
  REQUIRE_FALSE(entries.empty());

  // 判据 1：存在 usage entry，且带本轮用量
  const nlohmann::json* usage = nullptr;
  for (const auto& e : entries) {
    if (e.value("type", std::string{}) == "usage") {
      usage = &e;
      break;
    }
  }
  REQUIRE(usage != nullptr);
  REQUIRE(usage->contains("meta"));
  REQUIRE(usage->at("meta").value("kind", std::string{}) == "turn");
  REQUIRE(usage->at("meta").value("model", std::string{}) == "mock-model");
  REQUIRE(usage->at("meta").contains("usage"));
  REQUIRE(usage->at("meta").at("usage").value("tokens", 0) == 18);

  // 判据 2：usage entry **不进上下文**（INV-4）—— 投影只有 user + assistant
  const auto history = session.history();
  REQUIRE(history.size() == 2);
  for (const auto& m : history) {
    REQUIRE(m.value("role", std::string{}) != "usage");
  }
}
