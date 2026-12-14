// tests/test_pdk_chat_session_skill_scope.cpp
// 文件头注释
// 功能描述：Pi #57 残余的守卫 —— **`allowed-tools` ⇒ 未列工具对模型不可见**。
//
//          锁定 3 件事：
//          1. **技能作用域生效时**，模型收到的声明集**只含**作用域内的工具
//             （未列出的工具**不下发** ⇒ 模型看不见）；
//          2. **作用域为空列表**（技能未列任何工具）⇒ 模型**看不到任何工具**；
//          3. **无作用域** ⇒ 声明集与既有行为一致（零回归）。
//
//          机制落点：harness 的 **per-turn 工具暴露度**（复用 1.4 的 `excludes` 机制
//          ⇒ 被排除的工具视同 `kHidden` ⇒ 不进声明集、不进索引）。
//
// 设计依据：pdk/chat_session/src/agent_harness.h（SkillScopeResolver）
// 作者：AgenticDSL / pi-alignment phase 3.2c
// 最后修改日期：2026-12-03

#include <core/engine.h>
#include "catch_amalgamated.hpp"

#include "agent_harness.h"

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/contract/llm_protocol.h"
#include "agenticdsl/pdk/chat_session.h"
#include "common/tools/registry.h"
#include "core/engine.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace agenticdsl;
using hydraforge::pdk::AgentHarness;
using hydraforge::pdk::HarnessConfig;

namespace {

/// 记录请求的 provider（spy）：第一轮回一个工具调用，第二轮直接回答。
class SpyTurnProvider : public ITurnProvider {
 public:
  std::vector<TurnRequest> requests;

  TurnResponse generate(const TurnRequest& request, std::stop_token) override {
    requests.push_back(request);
    TurnResponse resp;
    if (requests.size() == 1) {
      resp.ok = true;
      resp.text = "calling";
      ToolCall call;
      call.id = "call-1";
      call.name = "demo/read";
      call.arguments = "{}";
      resp.tool_calls.push_back(call);
    } else {
      resp.ok = true;
      resp.text = "done";
    }
    resp.finish_reason = "stop";
    return resp;
  }
};

ToolMetadata meta_of(const std::string& name) {
  ToolMetadata m;
  m.name = name;
  m.description = name;
  m.domain = "demo";
  m.category = ToolCategory::ReadOnly;
  m.min_layer = LayerProfile::Workflow;
  return m;
}

std::vector<std::string> declared_tool_names(const TurnRequest& req) {
  std::vector<std::string> names;
  for (const auto& spec : req.tools) names.push_back(spec.name);
  return names;
}

}  // namespace

TEST_CASE("skill scope hides the tools the skill did not list", "[extension][pi57]") {
  ToolRegistry registry;
  registry.register_tool_function(
      "demo/allowed", meta_of("demo/allowed"),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json::object();
      });
  registry.register_tool_function(
      "demo/other", meta_of("demo/other"),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json::object();
      });
  registry.register_tool_function(
      "demo/read", meta_of("demo/read"),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json::object();
      });

  auto provider = std::make_shared<SpyTurnProvider>();
  AgentHarness harness(registry, nullptr);
  harness.set_provider(provider);

  // 技能作用域解析器：恒返回「只允许 demo/allowed」。
  HarnessConfig cfg;
  cfg.max_turns = 3;
  cfg.supports_native_tool_calls = true;
  cfg.skill_scope_resolver = [](const std::string&, const std::string&)
      -> std::optional<std::vector<std::string>> {
    return std::vector<std::string>{"demo/allowed"};
  };
  harness.set_config(cfg);

  const auto result = harness.run("hello", {}, "sess-scope");
  REQUIRE(result.ok);
  REQUIRE(provider->requests.size() == 2);

  // 第 1 轮（作用域**尚未**生效：解析器在第 1 轮就返回作用域 ⇒ 第 1 轮也应收窄）
  // ⇒ 断言**每一轮**的声明集都只含作用域内的工具。
  for (const auto& req : provider->requests) {
    const auto names = declared_tool_names(req);
    REQUIRE(std::find(names.begin(), names.end(), "demo/allowed") != names.end());
    REQUIRE(std::find(names.begin(), names.end(), "demo/other") == names.end());
  }
}

TEST_CASE("empty skill scope hides every tool", "[extension][pi57]") {
  ToolRegistry registry;
  registry.register_tool_function(
      "demo/allowed", meta_of("demo/allowed"),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json::object();
      });

  auto provider = std::make_shared<SpyTurnProvider>();
  AgentHarness harness(registry, nullptr);
  harness.set_provider(provider);

  HarnessConfig cfg;
  cfg.max_turns = 1;
  cfg.supports_native_tool_calls = true;
  cfg.skill_scope_resolver = [](const std::string&, const std::string&)
      -> std::optional<std::vector<std::string>> {
    return std::vector<std::string>{};   // 空列表 = 一个工具都不许
  };
  harness.set_config(cfg);

  const auto result = harness.run("hello", {}, "sess-scope-empty");
  REQUIRE(result.ok);
  REQUIRE(provider->requests.size() == 1);
  // 模型**看不到任何工具**（声明集为空）。
  REQUIRE(declared_tool_names(provider->requests[0]).empty());
}

TEST_CASE("no skill scope keeps the declaration set unchanged", "[extension][pi57]") {
  ToolRegistry registry;
  registry.register_tool_function(
      "demo/allowed", meta_of("demo/allowed"),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json::object();
      });
  registry.register_tool_function(
      "demo/other", meta_of("demo/other"),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json::object();
      });

  auto provider = std::make_shared<SpyTurnProvider>();
  AgentHarness harness(registry, nullptr);
  harness.set_provider(provider);

  HarnessConfig cfg;
  cfg.max_turns = 1;
  cfg.supports_native_tool_calls = true;
  // 不设 skill_scope_resolver ⇒ 无作用域 ⇒ 既有行为。
  harness.set_config(cfg);

  const auto result = harness.run("hello", {}, "sess-scope-none");
  REQUIRE(result.ok);
  REQUIRE(provider->requests.size() == 1);
  const auto names = declared_tool_names(provider->requests[0]);
  REQUIRE(std::find(names.begin(), names.end(), "demo/allowed") != names.end());
  REQUIRE(std::find(names.begin(), names.end(), "demo/other") != names.end());
}

TEST_CASE("calling a tool outside the skill scope is denied as unregistered",
          "[extension][pi57]") {
  ToolRegistry registry;
  registry.register_tool_function(
      "demo/allowed", meta_of("demo/allowed"),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json::object();
      });
  registry.register_tool_function(
      "demo/other", meta_of("demo/other"),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json::object();
      });

  // 第 1 轮点名调用**作用域外**的工具（模型幻觉式调用）。
  class OutOfScopeProvider : public ITurnProvider {
   public:
    std::vector<TurnRequest> requests;
    TurnResponse generate(const TurnRequest& request, std::stop_token) override {
      requests.push_back(request);
      TurnResponse resp;
      resp.ok = true;
      resp.finish_reason = "stop";
      if (requests.size() == 1) {
        resp.text = "calling";
        ToolCall call;
        call.id = "call-1";
        call.name = "demo/other";
        call.arguments = "{}";
        resp.tool_calls.push_back(call);
      } else {
        resp.text = "done";
      }
      return resp;
    }
  };

  auto provider = std::make_shared<OutOfScopeProvider>();
  AgentHarness harness(registry, nullptr);
  harness.set_provider(provider);

  HarnessConfig cfg;
  cfg.max_turns = 3;
  cfg.supports_native_tool_calls = true;
  cfg.skill_scope_resolver = [](const std::string&, const std::string&)
      -> std::optional<std::vector<std::string>> {
    return std::vector<std::string>{"demo/allowed"};
  };
  harness.set_config(cfg);

  const auto result = harness.run("hello", {}, "sess-scope-deny");
  REQUIRE(result.ok);                       // 拒绝是**工具结果**，run 继续
  REQUIRE(provider->requests.size() == 2);

  // 第 2 轮的请求体里能看到被拒的回填（按「未注册」处理，不暴露「它被隐藏」）。
  bool denied = false;
  for (const auto& msg : provider->requests[1].messages) {
    if (msg.content.find("is not registered") != std::string::npos) denied = true;
  }
  REQUIRE(denied);
}

// ── ChatSession 接线（端到端：作用域由会话自己从 SKILL.md 的 frontmatter 解析） ──
namespace {

/// 自包含临时目录（不依赖 test_helpers）。
class TempDir {
 public:
  TempDir() {
    std::random_device rd;
    auto base = std::filesystem::temp_directory_path() /
                ("hydraforge-skillscope-" + std::to_string(rd()));
    std::filesystem::create_directories(base);
    path_ = base;
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }
  const std::filesystem::path& path() const { return path_; }

  void write(const std::filesystem::path& rel, const std::string& content) const {
    const std::filesystem::path full = path_ / rel;
    std::filesystem::create_directories(full.parent_path());
    std::ofstream out(full);
    out << content;
  }

 private:
  std::filesystem::path path_;
};

/// 脚本化 provider：第 1 轮用 `fs/read` 读入技能 SKILL.md，第 2 轮直接回答。
class SkillReadingTurnProvider : public ITurnProvider {
 public:
  explicit SkillReadingTurnProvider(std::string skill_md) : skill_md_(std::move(skill_md)) {}

  std::vector<TurnRequest> requests;

  TurnResponse generate(const TurnRequest& request, std::stop_token) override {
    requests.push_back(request);
    TurnResponse resp;
    if (requests.size() == 1) {
      resp.ok = true;
      resp.text = "reading the skill";
      ToolCall call;
      call.id = "call-1";
      call.name = "fs/read";
      call.arguments = nlohmann::json{{"path", skill_md_}}.dump();
      resp.tool_calls.push_back(call);
    } else {
      resp.ok = true;
      resp.text = "done";
    }
    resp.finish_reason = "stop";
    return resp;
  }

 private:
  std::string skill_md_;
};

}  // namespace

TEST_CASE("ChatSession: reading a skill's SKILL.md narrows the tools the model sees",
          "[extension][pi57][chat_session]") {
  TempDir tmp;
  tmp.write("repo/.hydraforge/skills/demo-skill/SKILL.md",
            "---\nname: demo-skill\ndescription: demo skill\n"
            "allowed-tools: demo/allowed\n---\nbody\n");
  const std::string skill_md =
      (tmp.path() / "repo/.hydraforge/skills/demo-skill/SKILL.md").string();

  ToolRegistry registry;
  {
    ToolMetadata fs_meta;
    fs_meta.name = "fs/read";
    fs_meta.description = "Read file content";
    fs_meta.domain = "fs";
    fs_meta.category = ToolCategory::ReadOnly;
    fs_meta.min_layer = LayerProfile::Workflow;
    fs_meta.read_only = true;
    registry.register_tool_function(
        "fs/read", fs_meta,
        [](const std::unordered_map<std::string, std::string>&) {
          return nlohmann::json::object();
        });
  }
  registry.register_tool_function(
      "demo/allowed", meta_of("demo/allowed"),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json::object();
      });
  registry.register_tool_function(
      "demo/other", meta_of("demo/other"),
      [](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json::object();
      });

  auto engine = std::make_unique<DSLEngine>(std::vector<ParsedGraph>{});
  auto bus = std::make_shared<InMemoryBus>();
  engine->set_interaction_bus(bus);

  hydraforge::pdk::AgentConfig agent_cfg;
  agent_cfg.enable_turn_loop = true;                     // harness 路径
  agent_cfg.load_context_files = false;
  agent_cfg.context_work_dir = (tmp.path() / "repo").string();

  hydraforge::pdk::SessionConfig session_cfg;
  session_cfg.persist_dir = "";                          // 不落盘

  hydraforge::pdk::ChatSession session(engine.get(), bus, &registry, agent_cfg,
                                      session_cfg);
  auto provider = std::make_shared<SkillReadingTurnProvider>(skill_md);
  session.set_provider(provider);
  session.set_model_capabilities(true);                  // ADR-0091 §二.7.4

  REQUIRE(session.chat("hello").success);
  REQUIRE(provider->requests.size() >= 2);

  // 第 1 轮：还没有读入任何技能 ⇒ 三件工具都对模型可见。
  const auto first = declared_tool_names(provider->requests[0]);
  REQUIRE(std::find(first.begin(), first.end(), "fs/read") != first.end());
  REQUIRE(std::find(first.begin(), first.end(), "demo/allowed") != first.end());
  REQUIRE(std::find(first.begin(), first.end(), "demo/other") != first.end());

  // 第 2 轮：模型刚读入 `demo-skill` 的 SKILL.md（frontmatter
  // `allowed-tools: demo/allowed`）⇒ **只有** `demo/allowed` 对模型可见。
  const auto second = declared_tool_names(provider->requests[1]);
  REQUIRE(std::find(second.begin(), second.end(), "demo/allowed") != second.end());
  REQUIRE(std::find(second.begin(), second.end(), "demo/other") == second.end());
  REQUIRE(std::find(second.begin(), second.end(), "fs/read") == second.end());
}
