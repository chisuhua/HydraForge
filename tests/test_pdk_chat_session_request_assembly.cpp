// tests/test_pdk_chat_session_request_assembly.cpp
// 功能描述：请求组装（Phase 2.1 / Pi #7 #8 #9 #10 #62）单元测试
// 设计依据：openspec/changes/2026-12-01-request-assembly/{design.md §四, specs/request-assembly/spec.md}
// 覆盖：分段渲染 / 按名 patch 三态 / AGENTS.md 发现（override 替换、祖先链顺序、git-root 上界）/
//       no-context-files / SYSTEM.md 替换 + APPEND_SYSTEM.md 追加 / 一站式组装 / 库侧默认关
// 作者：HydraForge pi-alignment Phase 2.1
// 最后修改日期：2026-12-01
//
// ⚠️ 所有用例都在**临时目录**建树，不依赖本仓的 AGENTS.md（否则测试会随文档漂移）。

#include <core/engine.h>
#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/illm_turn.h"        // ITurnProvider（记录请求）
#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/pdk/chat_session.h"          // ChatSession / AgentConfig 默认值
#include "common/tools/registry.h"
#include "core/engine.h"
#include "pdk/chat_session/src/request_assembly.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace hydraforge::pdk;
namespace fs = std::filesystem;

namespace {

/// 自包含临时目录（不依赖 test_helpers，避免与本文件的依赖面耦合）。
class TempDir {
 public:
  TempDir() {
    std::random_device rd;
    auto base = fs::temp_directory_path() /
                ("hydraforge-reqasm-" + std::to_string(rd()));
    fs::create_directories(base);
    path_ = base;
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path_, ec);
  }
  const fs::path& path() const { return path_; }

  void write(const fs::path& rel, const std::string& content) const {
    const fs::path full = path_ / rel;
    fs::create_directories(full.parent_path());
    std::ofstream out(full);
    out << content;
  }
  void make_dir(const fs::path& rel) const {
    fs::create_directories(path_ / rel);
  }

 private:
  fs::path path_;
};

}  // namespace

TEST_CASE("render: fixed order and empty sections produce nothing",
          "[request-assembly][pi-8]") {
  SystemPromptSections s;
  s.preamble = "P";
  s.rules = "R";
  s.cwd = "/work";

  const std::string out = render_system_prompt(s);

  REQUIRE(out == "P\n\nR\n\n/work");
  // 未填的段不产生字符（含不产生空行）
  REQUIRE(out.find("\n\n\n") == std::string::npos);
  REQUIRE(out.front() == 'P');
  REQUIRE(out.back() == 'k');
}

TEST_CASE("render: every empty set renders to empty string",
          "[request-assembly][pi-8]") {
  REQUIRE(render_system_prompt(SystemPromptSections{}).empty());
}

TEST_CASE("patch: nullopt keeps, empty deletes, value replaces",
          "[request-assembly][pi-8]") {
  SystemPromptSections base;
  base.preamble = "P";
  base.rules = "R";
  base.cwd = "/work";

  SystemPromptPatch patch;
  patch.preamble = std::nullopt;             // 不动
  patch.rules = std::string{};               // 删除
  patch.cwd = std::string("/other");         // 替换

  const auto patched = apply_patch(base, patch);

  REQUIRE(patched.preamble == "P");
  REQUIRE(patched.rules.empty());
  REQUIRE(patched.cwd == "/other");
}

TEST_CASE("patch: render(apply_patch) equals direct construction",
          "[request-assembly][pi-8]") {
  SystemPromptSections base;
  base.preamble = "old-preamble";
  base.tools = "[available tools] a, b";
  base.rules = "old-rules";
  base.cwd = "/old";

  SystemPromptPatch patch;
  patch.preamble = std::string("new-preamble");
  patch.rules = std::string("new-rules");

  SystemPromptSections expected;
  expected.preamble = "new-preamble";
  expected.tools = "[available tools] a, b";
  expected.rules = "new-rules";
  expected.cwd = "/old";

  REQUIRE(render_system_prompt(apply_patch(base, patch)) ==
          render_system_prompt(expected));
}

TEST_CASE("discover: reads AGENTS.md from the work dir",
          "[request-assembly][pi-9]") {
  TempDir tmp;
  tmp.make_dir("repo/.git");
  tmp.write("repo/AGENTS.md", "repo-rules");

  const auto files = discover_context_files(
      ContextDiscoveryOptions{(tmp.path() / "repo").string(), false});

  REQUIRE(files.size() == 1);
  REQUIRE(files[0].content == "repo-rules");
  REQUIRE(files[0].path.find("AGENTS.md") != std::string::npos);
}

TEST_CASE("discover: AGENTS.override.md replaces AGENTS.md in the same dir",
          "[request-assembly][pi-9]") {
  TempDir tmp;
  tmp.make_dir("repo/.git");
  tmp.write("repo/AGENTS.md", "base-rules");
  tmp.write("repo/AGENTS.override.md", "override-rules");

  const auto files = discover_context_files(
      ContextDiscoveryOptions{(tmp.path() / "repo").string(), false});

  REQUIRE(files.size() == 1);
  REQUIRE(files[0].content == "override-rules");
}

TEST_CASE("discover: ancestor chain is outer-to-inner and override keeps parent",
          "[request-assembly][pi-9]") {
  TempDir tmp;
  tmp.make_dir("repo/.git");
  tmp.write("repo/AGENTS.md", "parent-rules");
  tmp.write("repo/sub/AGENTS.override.md", "child-rules");

  const auto files = discover_context_files(
      ContextDiscoveryOptions{(tmp.path() / "repo" / "sub").string(), false});

  REQUIRE(files.size() == 2);
  REQUIRE(files[0].content == "parent-rules");
  REQUIRE(files[1].content == "child-rules");
}

TEST_CASE("discover: chain stops at the git root",
          "[request-assembly][pi-9]") {
  TempDir tmp;
  // 仓库之外的祖先：不得被读取
  tmp.write("outside/AGENTS.md", "outside-rules");
  tmp.make_dir("outside/repo/.git");
  tmp.write("outside/repo/AGENTS.md", "repo-rules");

  const auto files = discover_context_files(
      ContextDiscoveryOptions{(tmp.path() / "outside" / "repo").string(), false});

  REQUIRE(files.size() == 1);
  REQUIRE(files[0].content == "repo-rules");
}

TEST_CASE("discover: no git root means work dir only (no unbounded climb)",
          "[request-assembly][pi-9]") {
  TempDir tmp;
  // 祖先目录有 AGENTS.md，但工作目录及其祖先都**没有 .git**
  tmp.write("AGENTS.md", "ancestor-rules");
  tmp.make_dir("plain");
  tmp.write("plain/AGENTS.md", "workdir-rules");

  const auto files = discover_context_files(
      ContextDiscoveryOptions{(tmp.path() / "plain").string(), false});

  REQUIRE(files.size() == 1);
  REQUIRE(files[0].content == "workdir-rules");
}

TEST_CASE("assemble: context files off ⇒ rules empty, on ⇒ rules present",
          "[request-assembly][pi-9]") {
  TempDir tmp;
  tmp.make_dir("repo/.git");
  tmp.write("repo/AGENTS.md", "repo-rules");

  AssembleOptions off;
  off.work_dir = (tmp.path() / "repo").string();
  off.load_context_files = false;
  const std::string sys_off = assemble_chat_system_prompt(off);
  REQUIRE(sys_off.find("repo-rules") == std::string::npos);
  // cwd 段仍在（开关只决定**是否读文件**，不决定是否注入 system 消息）
  REQUIRE(sys_off.find((tmp.path() / "repo").string()) != std::string::npos);

  AssembleOptions on = off;
  on.load_context_files = true;
  REQUIRE(assemble_chat_system_prompt(on).find("repo-rules") != std::string::npos);

  // `--no-context-files` 的底层开关同样生效
  ContextDiscoveryOptions dis{off.work_dir, /*no_context_files=*/true};
  REQUIRE(discover_context_files(dis).empty());
}

TEST_CASE("assemble: SYSTEM.md replaces preamble, APPEND_SYSTEM.md appends",
          "[request-assembly][pi-10]") {
  TempDir tmp;
  tmp.make_dir("repo/.git");
  tmp.write("repo/SYSTEM.md", "custom-preamble");

  AssembleOptions opts;
  opts.work_dir = (tmp.path() / "repo").string();
  opts.user_system_prompt = "builtin-preamble";

  const std::string replaced = assemble_chat_system_prompt(opts);
  REQUIRE(replaced.find("custom-preamble") != std::string::npos);
  REQUIRE(replaced.find("builtin-preamble") == std::string::npos);

  tmp.write("repo/APPEND_SYSTEM.md", "tail-rules");
  const std::string both = assemble_chat_system_prompt(opts);
  REQUIRE(both.find("custom-preamble") != std::string::npos);  // 替换仍生效
  REQUIRE(both.rfind("tail-rules") != std::string::npos);      // 追加在末尾
}

TEST_CASE("assemble: end-to-end carries AGENTS.md into the system prompt",
          "[request-assembly][pi-9]") {
  TempDir tmp;
  tmp.make_dir("repo/.git");
  tmp.write("repo/AGENTS.md", "PROJECT RULES: read before editing");

  AssembleOptions opts;
  opts.work_dir = (tmp.path() / "repo").string();
  opts.load_context_files = true;
  opts.user_system_prompt = "You are a coding agent.";

  const std::string sys = assemble_chat_system_prompt(opts);

  REQUIRE(sys.find("You are a coding agent.") != std::string::npos);
  REQUIRE(sys.find("PROJECT RULES: read before editing") != std::string::npos);
  REQUIRE(sys.find((tmp.path() / "repo").string()) != std::string::npos);
}

TEST_CASE("AgentConfig: context files are off by default (library-side)",
          "[request-assembly][pi-9]") {
  AgentConfig cfg;
  cfg.enable_turn_loop = false;  // V6 T1 pin (ADR-0095 V6 / loop-default-path-convergence)
  REQUIRE(cfg.load_context_files == false);
  REQUIRE(cfg.context_work_dir.empty());
}

TEST_CASE("assemble: no context files present ⇒ only cwd, no crash",
          "[request-assembly][pi-9]") {
  TempDir tmp;
  tmp.make_dir("repo/.git");  // 空仓库：没有任何 AGENTS.md / SYSTEM.md

  AssembleOptions opts;
  opts.work_dir = (tmp.path() / "repo").string();
  opts.load_context_files = true;

  const std::string sys = assemble_chat_system_prompt(opts);
  REQUIRE(sys.find("AGENTS") == std::string::npos);
  REQUIRE(sys.find("SYSTEM.md") == std::string::npos);
  REQUIRE(sys.find((tmp.path() / "repo").string()) != std::string::npos);
}

// ── ChatSession 接线（端到端：ChatSession → harness → provider 的首个请求） ──

namespace {

/// 记录每次 `TurnRequest` 的 provider（模型行为不可控，但**我方发出的**可严格断言）。
class RecordingTurnProvider : public agenticdsl::ITurnProvider {
 public:
  std::vector<agenticdsl::TurnRequest> requests;

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest& request,
                                    std::stop_token) override {
    requests.push_back(request);
    agenticdsl::TurnResponse resp;
    resp.ok = true;
    resp.text = "done";
    resp.usage.prompt_tokens = 3;
    resp.usage.completion_tokens = 1;
    resp.usage.estimated = true;
    return resp;
  }
};

}  // namespace

TEST_CASE("ChatSession: harness path puts AGENTS.md into the first request system",
          "[request-assembly][pi-9][chat_session]") {
  TempDir tmp;
  tmp.make_dir("repo/.git");
  tmp.write("repo/AGENTS.md", "RULES: always read AGENTS.md before editing");

  agenticdsl::ToolRegistry registry;
  auto engine = std::make_unique<agenticdsl::DSLEngine>(
      std::vector<agenticdsl::ParsedGraph>{});
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  engine->set_interaction_bus(bus);

  AgentConfig agent_cfg;
  agent_cfg.enable_turn_loop = true;                       // harness 路径
  agent_cfg.load_context_files = true;                     // 显式开（库默认关）
  agent_cfg.context_work_dir = (tmp.path() / "repo").string();
  agent_cfg.system_prompt = "You are a coding agent.";

  SessionConfig session_cfg;
  session_cfg.persist_dir = "";                            // 不落盘

  ChatSession session(engine.get(), bus, &registry, agent_cfg, session_cfg);

  auto provider = std::make_shared<RecordingTurnProvider>();
  session.set_provider(provider);
  // ADR-0091 §二.7.4：装配期能力位（脚本化 provider 走原生协议路径）。
  session.set_model_capabilities(true);

  const auto result = session.chat("hello");
  REQUIRE(result.success);
  REQUIRE_FALSE(provider->requests.empty());

  const auto& first = provider->requests.front().messages;
  REQUIRE_FALSE(first.empty());
  REQUIRE(first.front().role == "system");
  REQUIRE(first.front().content.find("You are a coding agent.") != std::string::npos);
  REQUIRE(first.front().content.find("RULES: always read AGENTS.md before editing") !=
          std::string::npos);
}

TEST_CASE("ChatSession: load_context_files=false keeps the system prompt bare",
          "[request-assembly][pi-9][chat_session]") {
  TempDir tmp;
  tmp.make_dir("repo/.git");
  tmp.write("repo/AGENTS.md", "SHOULD NOT APPEAR");

  agenticdsl::ToolRegistry registry;
  auto engine = std::make_unique<agenticdsl::DSLEngine>(
      std::vector<agenticdsl::ParsedGraph>{});
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  engine->set_interaction_bus(bus);

  AgentConfig agent_cfg;
  agent_cfg.enable_turn_loop = true;
  agent_cfg.load_context_files = false;  // 库默认
  agent_cfg.context_work_dir = (tmp.path() / "repo").string();
  agent_cfg.system_prompt = "bare prompt";

  SessionConfig session_cfg;
  session_cfg.persist_dir = "";

  ChatSession session(engine.get(), bus, &registry, agent_cfg, session_cfg);

  auto provider = std::make_shared<RecordingTurnProvider>();
  session.set_provider(provider);
  // ADR-0091 §二.7.4：装配期能力位（脚本化 provider 走原生协议路径）。
  session.set_model_capabilities(true);

  REQUIRE(session.chat("hello").success);
  REQUIRE_FALSE(provider->requests.empty());
  const auto& first = provider->requests.front().messages;
  REQUIRE_FALSE(first.empty());
  REQUIRE(first.front().role == "system");
  REQUIRE(first.front().content.find("SHOULD NOT APPEAR") == std::string::npos);
}

// ==================== Pi #11：技能注入（只注入 name / description / location） ====================

namespace {

/// 临时把 HOME 指向测试目录（技能/模板的「用户级」根在 `$HOME` 下）。
class ScopedHome {
 public:
  explicit ScopedHome(const fs::path& home) {
    const char* prev = std::getenv("HOME");
    if (prev != nullptr) prev_ = prev;
    ::setenv("HOME", home.string().c_str(), 1);
  }
  ~ScopedHome() {
    if (prev_.has_value()) {
      ::setenv("HOME", prev_->c_str(), 1);
    } else {
      ::unsetenv("HOME");
    }
  }

 private:
  std::optional<std::string> prev_;
};

void write_skill(const fs::path& root, const std::string& name,
                 const std::string& description) {
  const fs::path dir = root / name;
  fs::create_directories(dir);
  std::ofstream out(dir / "SKILL.md");
  out << "---\nname: " << name << "\ndescription: " << description << "\n---\n\n# body\n";
}

}  // namespace

TEST_CASE("skills: discovery finds SKILL.md dirs and injects only metadata",
          "[request-assembly][skills][pi-11]") {
  TempDir tmp;
  const fs::path home = tmp.path() / "home";
  const fs::path work = tmp.path() / "work";
  fs::create_directories(home);
  fs::create_directories(work);
  ScopedHome scoped(home);

  write_skill(home / ".hydraforge" / "skills", "review", "review code");
  write_skill(work / ".hydraforge" / "skills", "deploy", "deploy the app");

  const auto skills = discover_skills(SkillDiscoveryOptions{work.string()});
  REQUIRE(skills.size() == 2);
  REQUIRE(skills[0].name == "deploy");   // 按 name 排序
  REQUIRE(skills[1].name == "review");
  REQUIRE(skills[1].description == "review code");
  REQUIRE(skills[1].location.find("SKILL.md") != std::string::npos);

  const std::string section = render_skills_section(skills);
  REQUIRE(section.find("<available_skills>") == 0);
  REQUIRE(section.find("<name>review</name>") != std::string::npos);
  REQUIRE(section.find("<location>") != std::string::npos);
  // 全文不进 system 段（只给路径）
  REQUIRE(section.find("# body") == std::string::npos);
}

TEST_CASE("skills: project scope overrides user scope by name",
          "[request-assembly][skills][pi-11]") {
  TempDir tmp;
  const fs::path home = tmp.path() / "home";
  const fs::path work = tmp.path() / "work";
  fs::create_directories(home);
  fs::create_directories(work);
  ScopedHome scoped(home);

  write_skill(home / ".hydraforge" / "skills", "dup", "user version");
  write_skill(work / ".hydraforge" / "skills", "dup", "project version");

  const auto skills = discover_skills(SkillDiscoveryOptions{work.string()});
  REQUIRE(skills.size() == 1);
  REQUIRE(skills[0].description == "project version");
}

TEST_CASE("skills: assemble injects the section only when context files are on",
          "[request-assembly][skills][pi-11]") {
  TempDir tmp;
  const fs::path home = tmp.path() / "home";
  const fs::path work = tmp.path() / "work";
  fs::create_directories(home);
  fs::create_directories(work);
  ScopedHome scoped(home);
  write_skill(work / ".hydraforge" / "skills", "deploy", "deploy the app");

  AssembleOptions off;
  off.work_dir = work.string();
  off.load_context_files = false;
  REQUIRE(assemble_chat_system_prompt(off).find("<available_skills>") == std::string::npos);

  AssembleOptions on;
  on.work_dir = work.string();
  on.load_context_files = true;
  REQUIRE(assemble_chat_system_prompt(on).find("<available_skills>") != std::string::npos);
}

// ==================== Pi #12：prompt 模板展开 ====================

TEST_CASE("prompt templates: discover and expand $ARGUMENTS",
          "[request-assembly][templates][pi-12]") {
  TempDir tmp;
  const fs::path home = tmp.path() / "home";
  const fs::path work = tmp.path() / "work";
  fs::create_directories(home);
  fs::create_directories(work);
  ScopedHome scoped(home);

  fs::create_directories(work / ".hydraforge" / "prompts");
  {
    std::ofstream out(work / ".hydraforge" / "prompts" / "fix.md");
    out << "Fix the following issue:\n$ARGUMENTS\n";
  }
  {
    std::ofstream out(work / ".hydraforge" / "prompts" / "plain.md");
    out << "Do the thing.\n";
  }

  const auto templates = discover_prompt_templates(PromptTemplateOptions{work.string()});
  REQUIRE(templates.size() == 2);

  const auto expanded = expand_prompt_template("/fix login is broken", templates);
  REQUIRE(expanded.has_value());
  REQUIRE(expanded->find("Fix the following issue:") == 0);
  REQUIRE(expanded->find("login is broken") != std::string::npos);
  REQUIRE(expanded->find("$ARGUMENTS") == std::string::npos);

  // 无占位符 ⇒ 参数追加到末尾
  const auto appended = expand_prompt_template("/plain extra args", templates);
  REQUIRE(appended.has_value());
  REQUIRE(appended->find("Do the thing.") == 0);
  REQUIRE(appended->find("extra args") != std::string::npos);

  // 未命中 ⇒ nullopt（原文透传，不报错）
  REQUIRE_FALSE(expand_prompt_template("/nope x", templates).has_value());
  REQUIRE_FALSE(expand_prompt_template("plain text", templates).has_value());
}
