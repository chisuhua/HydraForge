// tests/test_extension_state_store.cpp
// 文件头注释
// 功能描述：扩展自定义状态（Pi #55）的守卫 —— **写 → 重启 → 读回**。
//
//          锁定 4 件事：
//          1. 写：扩展状态落成会话 entry（`type: "custom"`）⇒ 与会话同生命周期；
//          2. **重启后读回**：新建一个 `SessionManager` 打开**同一个会话**（重读文件）
//             ⇒ 之前写的状态仍能读到；
//          3. **不进模型上下文**：`project_context` 的投影里**没有**这些状态
//             （与 `usage` / `compaction` 同口径）；
//          4. 隔离：不同扩展 id 的状态互不串；无存储 / 空扩展 id ⇒ 写入被拒。
//
// 设计依据：ADR-0079 v1.3 D18（entry 形状层）+ src/core/extension_state_store.h
// 作者：AgenticDSL / pi-alignment phase 3.2b
// 最后修改日期：2026-12-03

#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/iextension_registry.h"
#include "common/extensions/extension_registry.h"
#include "core/extension_state_store.h"
#include "core/session_manager.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace agenticdsl;

namespace {

/// 临时目录（RAII）。
struct TempDir {
  std::filesystem::path path;
  explicit TempDir(const std::string& tag) {
    path = std::filesystem::temp_directory_path() /
           ("hydraforge-ext-state-" + tag + "-" +
            std::to_string(::getpid()) + "-" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};

std::unique_ptr<SessionManager> make_manager(const std::filesystem::path& dir) {
  auto sm = std::make_unique<SessionManager>(dir);
  sm->open("sess-ext-state");
  // 「重启」的读路径与 ChatSession::hydrate_from_resume 一致：open + load_jsonl
  // （open 只 seed 计数器，不把文件读进内存索引 ⇒ 不 load 就读不到任何 entry）。
  sm->load_jsonl();
  return sm;
}

}  // namespace

TEST_CASE("extension state is written as a custom session entry", "[extension][pi55]") {
  TempDir tmp("write");
  auto sm = make_manager(tmp.path);
  ExtensionStateStore store(sm.get());

  REQUIRE(store.append_extension_state("my.ext", nlohmann::json{{"count", 3}}));
  // 写侧落在**会话 entry 层** ⇒ 用会话自身的读接口能看见这条 custom entry。
  const auto chain = sm->build_context_entries(sm->last_entry_id());
  bool found_custom = false;
  for (const auto& node : chain) {
    if (node.type == "custom") {
      found_custom = true;
      REQUIRE(node.meta["extension_id"] == "my.ext");
      REQUIRE(node.meta["payload"]["count"] == 3);
    }
  }
  REQUIRE(found_custom);
}

TEST_CASE("extension state survives a restart", "[extension][pi55]") {
  TempDir tmp("restart");
  {
    auto sm = make_manager(tmp.path);
    ExtensionStateStore store(sm.get());
    REQUIRE(store.append_extension_state("my.ext", nlohmann::json{{"count", 1}}));
    REQUIRE(store.append_extension_state("my.ext", nlohmann::json{{"count", 2}}));
    REQUIRE(store.append_extension_state("other.ext", nlohmann::json{{"x", "y"}}));
  }
  // 「重启」= 换一个 SessionManager 打开**同一个会话**（重新读文件）。
  {
    auto sm = make_manager(tmp.path);
    ExtensionStateStore store(sm.get());
    const auto states = store.read_extension_state("my.ext");
    REQUIRE(states.size() == 2);
    REQUIRE(states[0]["count"] == 1);
    REQUIRE(states[1]["count"] == 2);

    const auto other = store.read_extension_state("other.ext");
    REQUIRE(other.size() == 1);
    REQUIRE(other[0]["x"] == "y");

    const auto all = store.read_all_extension_state();
    REQUIRE(all.size() == 2);
  }
}

TEST_CASE("extension state does not enter the model context", "[extension][pi55]") {
  TempDir tmp("projection");
  auto sm = make_manager(tmp.path);
  ExtensionStateStore store(sm.get());
  REQUIRE(store.append_extension_state("my.ext", nlohmann::json{{"count", 1}}));

  // 投影（模型实际看到的）里**不得**出现扩展状态。
  const auto projected = sm->project_context(sm->last_entry_id());
  for (const auto& message : projected) {
    const std::string text = message.dump();
    REQUIRE(text.find("my.ext") == std::string::npos);
  }
}

TEST_CASE("extension state writes are rejected without a session or extension id",
          "[extension][pi55]") {
  TempDir tmp("reject");
  ExtensionStateStore no_session;
  REQUIRE_FALSE(no_session.append_extension_state("my.ext", nlohmann::json::object()));

  auto sm = make_manager(tmp.path);
  ExtensionStateStore store(sm.get());
  REQUIRE_FALSE(store.append_extension_state("", nlohmann::json::object()));
  REQUIRE(store.read_extension_state("").empty());
}

TEST_CASE("the extension registry exposes the state store", "[extension][pi55]") {
  ExtensionRegistry registry;
  // 未注入 ⇒ 无状态能力（nullptr），且不得崩。
  REQUIRE(registry.extension_state() == nullptr);

  TempDir tmp("inject");
  auto sm = make_manager(tmp.path);
  ExtensionStateStore store(sm.get());
  registry.set_extension_state_store(&store);
  REQUIRE(registry.extension_state() == &store);
  REQUIRE(registry.extension_state()->append_extension_state("my.ext",
                                                            nlohmann::json{{"k", 1}}));
  REQUIRE(registry.extension_state()->read_extension_state("my.ext").size() == 1);
}
