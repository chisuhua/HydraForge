// examples/turn_loop/turn_loop.cpp
// 功能描述：turn_loop 示例 — harness turn loop + harness → loop/meta_loop（ADR-0094）组合。
//           默认 mock：确定性跑 S1–S10（可执行教学矩阵 + 负向守卫）；
//           --real-llm：真实 provider 跑 S1/S2/S3/S4/S6/S8（结构级断言 + 四态分类）。
// 设计依据：docs/architecture/turn-loop-example-2026-12.md（D1–D5 / S1–S10 / AC-1..AC-14）
//          openspec/changes/turn-loop-example/
// 作者：builder（rdd-builder P2）
// 最后修改日期：2026-12-20

#include "core/engine.h"
#include "common/llm/mock_provider.h"
#include "common/llm/llm_config.h"
#include "common/llm/llm_provider_factory.h"
#include "agenticdsl/contract/i_llm_provider_decorator.h"
#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/pdk/chat_session.h"
#include "agenticdsl/plugin/plugin_loader.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <unistd.h>  // getpid() — opencode-go 网关要求每个客户端带 x-opencode-session

namespace fs = std::filesystem;
namespace pdk = hydraforge::pdk;

namespace {

using agenticdsl::GenerationRequest;
using agenticdsl::GenerationResult;
using agenticdsl::ILLMProvider;
using agenticdsl::LLMError;
using agenticdsl::MockLLMProvider;
using agenticdsl::ToolCall;

constexpr const char* kDefaultSystemPrompt =
    "You are a turn-loop demo assistant. Prefer the provided tools when they fit the task.";
constexpr const char* kRealSystemPrompt =
    "You are a turn-loop demo assistant. You have two tools: calculate (arithmetic) and "
    "loop/meta_loop (generates and executes an AgenticDSL subgraph in a child engine). "
    "Call at most ONE tool per assistant response. When you use loop/meta_loop, pass a 'prompt' "
    "string describing exactly which AgenticDSL markdown block the subgraph generator should emit "
    "(heading ### AgenticDSL `/dynamic/<id>`, a ```yaml fence, # --- BEGIN AgenticDSL --- / "
    "# --- END AgenticDSL --- comments, graph_type: subgraph, and nodes). If the user gives a JSON "
    "object, pass it as the 'context' string. After tool results, reply briefly.";

constexpr const char* kDummyMain = R"(
### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/end"]}
  - {id: end, type: end}
# --- END AgenticDSL ---
```
)";

// ── 通用断言 ──────────────────────────────────────────────────────────────
void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

// ── provider 记录包装（记录全部 GenerationRequest：harness 请求为 messages，子引擎为 prompt）──
class RecordingProvider : public ILLMProvider {
 public:
  explicit RecordingProvider(std::unique_ptr<ILLMProvider> inner) : inner_(std::move(inner)) {}

  std::expected<GenerationResult, LLMError> generate(const GenerationRequest& req,
                                                     std::stop_token token) override {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      history_.push_back(req);
    }
    return inner_->generate(req, token);
  }

  std::unique_ptr<agenticdsl::IGenerationStream> generate_stream(
      const GenerationRequest& req, std::stop_token token) override {
    return inner_->generate_stream(req, token);
  }

  std::vector<ILLMProvider::ModelInfo> available_models() const override {
    return inner_->available_models();
  }

  std::vector<GenerationRequest> history() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return history_;
  }

 private:
  std::unique_ptr<ILLMProvider> inner_;
  mutable std::mutex mutex_;
  std::vector<GenerationRequest> history_;
};

// ── 总线事件捕获 ──────────────────────────────────────────────────────────
struct BusCapture {
  std::shared_ptr<agenticdsl::InMemoryBus> bus =
      std::make_shared<agenticdsl::InMemoryBus>();
  std::vector<std::string> topics;
  std::vector<nlohmann::json> payloads;

  BusCapture() {
    bus->subscribe("*", [this](const agenticdsl::BusEvent& e) {
      topics.push_back(e.topic);
      payloads.push_back(e.payload.data);
    });
  }

  ~BusCapture() { bus->wait_for_drain(); }

  void drain() { bus->wait_for_drain(); }

  int count(const std::string& topic) const {
    return static_cast<int>(std::count(topics.begin(), topics.end(), topic));
  }

  int count_prefix(const std::string& prefix) const {
    int n = 0;
    for (const auto& t : topics) {
      if (t.rfind(prefix, 0) == 0) ++n;
    }
    return n;
  }
};

struct ToolEnd {
  std::string tool;
  bool ok = false;
};

std::vector<ToolEnd> tool_ends_since(const BusCapture& cap, size_t topic_begin) {
  std::vector<ToolEnd> out;
  for (size_t i = topic_begin; i < cap.topics.size() && i < cap.payloads.size(); ++i) {
    if (cap.topics[i] != "tool.execution.end") continue;
    const auto& p = cap.payloads[i];
    if (!p.is_object()) continue;
    out.push_back(ToolEnd{p.value("tool", std::string()), p.value("ok", false)});
  }
  return out;
}

// ── 历史观测 helper（观测基准见架构文档 §五）──────────────────────────────
struct ToolEnvelope {
  std::string tool_name;
  std::string tool_call_id;
  nlohmann::json content;
};

std::vector<ToolEnvelope> tool_envelopes_from_history(
    const std::vector<GenerationRequest>& history) {
  std::vector<ToolEnvelope> out;
  std::set<std::string> seen;
  for (const auto& req : history) {
    for (const auto& msg : req.messages) {
      if (msg.role != "tool") continue;
      if (!msg.tool_call_id.empty() && !seen.insert(msg.tool_call_id).second) continue;
      nlohmann::json content;
      try {
        content = nlohmann::json::parse(msg.content);
      } catch (...) {
        content = nlohmann::json{{"raw", msg.content}};
      }
      out.push_back(ToolEnvelope{msg.tool_name, msg.tool_call_id, std::move(content)});
    }
  }
  return out;
}

std::optional<ToolEnvelope> find_tool_envelope(
    const std::vector<GenerationRequest>& history, const std::string& tool_name) {
  auto envs = tool_envelopes_from_history(history);
  for (auto it = envs.rbegin(); it != envs.rend(); ++it) {
    if (it->tool_name == tool_name) return *it;
  }
  return std::nullopt;
}

std::vector<std::string> child_generation_prompts(
    const std::vector<GenerationRequest>& history) {
  std::vector<std::string> out;
  for (const auto& req : history) {
    if (!req.prompt.empty()) out.push_back(req.prompt);
  }
  return out;
}

// ── 动态图 / mock 响应 helper ──────────────────────────────────────────────
std::string dynamic_graph(const std::string& id, const std::string& nodes) {
  return "### AgenticDSL `/dynamic/" + id +
         "`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\nnodes:\n" + nodes +
         "\n# --- END AgenticDSL ---\n```\n";
}

GenerationResult tool_response(std::string id, std::string name, std::string args) {
  GenerationResult r;
  r.tool_calls.push_back(ToolCall{std::move(id), std::move(name), std::move(args)});
  r.finish_reason = "tool_calls";
  r.prompt_tokens = 3;
  r.completion_tokens = 4;
  return r;
}

GenerationResult text_response(std::string text) {
  GenerationResult r;
  r.text = std::move(text);
  r.finish_reason = "stop";
  r.prompt_tokens = 3;
  r.completion_tokens = 4;
  return r;
}

// ── 插件定位 / env ─────────────────────────────────────────────────────────
std::string find_loop_agent_so(const hydraforge::PluginLoader& loader) {
#ifdef LOOP_AGENT_SO_PATH
  {
    const fs::path p(LOOP_AGENT_SO_PATH);
    std::error_code ec;
    if (fs::exists(p, ec)) return fs::canonical(p, ec).string();
  }
#endif
  for (const auto& dir : loader.get_search_paths()) {
    std::error_code ec;
    fs::path cand = fs::path(dir) / "loop_agent" / "libLoopAgent.so";
    if (fs::exists(cand, ec)) return fs::canonical(cand, ec).string();
  }
  for (const char* c : {"build-test/pdk/loop_agent/libLoopAgent.so",
                        "build/pdk/loop_agent/libLoopAgent.so",
                        "pdk/loop_agent/libLoopAgent.so"}) {
    std::error_code ec;
    const fs::path p(c);
    if (fs::exists(p, ec)) return fs::canonical(p, ec).string();
  }
  return {};
}

void ensure_plugin_path_env(const std::string& so_path) {
  if (std::getenv("HYDRAFORGE_PLUGIN_PATH")) return;
  std::error_code ec;
  fs::path p = fs::weakly_canonical(fs::path(so_path), ec);
  if (ec) p = fs::path(so_path);
  const fs::path pdk_dir = p.parent_path().parent_path();  // .../pdk/loop_agent/libLoopAgent.so
  if (!pdk_dir.empty()) {
    setenv("HYDRAFORGE_PLUGIN_PATH", pdk_dir.string().c_str(), 0);
  }
}

void ensure_loop_dir_env() {
  if (std::getenv("HYDRAFORGE_LOOP_DIR")) return;
#ifdef TURN_LOOP_SOURCE_DIR
  std::error_code ec;
  const fs::path dir = fs::path(TURN_LOOP_SOURCE_DIR) / "lib" / "loop";
  if (fs::exists(dir / "meta_loop.agent.md", ec)) {
    setenv("HYDRAFORGE_LOOP_DIR", dir.string().c_str(), 0);
  }
#endif
}

// ── 父引擎 typed calculate（与 examples/meta_loop.cpp:57-101 同款）──────────
void register_typed_calculate(agenticdsl::DSLEngine& engine) {
  auto& registry = engine.get_tool_registry();
  if (registry.has_tool("calculate")) registry.unregister_tool_function("calculate");

  agenticdsl::ToolMetadata meta;
  meta.name = "calculate";
  meta.description = "Evaluate a op b (op is one of + - * /)";
  meta.domain = "builtin";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.approval = agenticdsl::ApprovalPolicy{true, true, false, false};
  meta.input_schema = nlohmann::json{
      {"type", "object"},
      {"properties",
       {{"a", {{"type", "string"}}},
        {"b", {{"type", "string"}}},
        {"op", {{"type", "string"}, {"enum", nlohmann::json::array({"+", "-", "*", "/"})}}}}},
      {"required", nlohmann::json::array({"a", "b", "op"})}};

  engine.register_tool(
      "calculate", meta,
      [](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
        auto a_it = args.find("a");
        auto b_it = args.find("b");
        auto op_it = args.find("op");
        if (a_it == args.end() || b_it == args.end() || op_it == args.end()) {
          return nlohmann::json{{"error", "Missing arguments: a, b, op"}};
        }
        try {
          double a = std::stod(a_it->second);
          double b = std::stod(b_it->second);
          const std::string& op = op_it->second;
          if (op == "/" && b == 0.0) return nlohmann::json{{"error", "Division by zero"}};
          double result = 0.0;
          if (op == "+") result = a + b;
          else if (op == "-") result = a - b;
          else if (op == "*") result = a * b;
          else if (op == "/") result = a / b;
          else return nlohmann::json{{"error", "Unsupported operator: " + op}};
          return nlohmann::json{{"result", result}};
        } catch (const std::exception&) {
          return nlohmann::json{{"error", "Invalid number format"}};
        }
      });
}

// ── Runtime：声明顺序硬约束（loader 先于 engine；session 后于 engine）──────
struct Runtime {
  BusCapture capture;
  hydraforge::PluginLoader loader;  // 必须先于 engine 声明（析构 dlclose 晚于 registry）
  std::unique_ptr<agenticdsl::DSLEngine> engine;
  ILLMProvider* parent = nullptr;
  RecordingProvider* recorder = nullptr;
  MockLLMProvider* mock = nullptr;
  std::unique_ptr<pdk::ChatSession> session;
};

std::unique_ptr<Runtime> make_runtime(std::unique_ptr<ILLMProvider> provider,
                                      const std::string& system_prompt,
                                      const std::string& provider_name, const std::string& model,
                                      bool expect_mock, std::string& err) {
  auto rt = std::make_unique<Runtime>();
  if (expect_mock) rt->mock = dynamic_cast<MockLLMProvider*>(provider.get());

  auto recording = std::make_unique<RecordingProvider>(std::move(provider));
  rt->recorder = recording.get();

  try {
    rt->engine = agenticdsl::DSLEngine::from_markdown(kDummyMain);
  } catch (const std::exception& e) {
    err = std::string("DSLEngine init failed: ") + e.what();
    return nullptr;
  }
  if (!rt->engine) {
    err = "DSLEngine init returned null";
    return nullptr;
  }
  rt->engine->set_llm_provider(std::move(recording));
  rt->parent = rt->engine->get_llm_provider();
  if (!rt->parent) {
    err = "engine has no LLM provider";
    return nullptr;
  }

  ensure_loop_dir_env();
  const std::string so_path = find_loop_agent_so(rt->loader);
  if (so_path.empty()) {
    err = "libLoopAgent.so not found (check LOOP_AGENT_SO_PATH / build pdk/loop_agent)";
    return nullptr;
  }
  ensure_plugin_path_env(so_path);
  if (!rt->loader.load_so(so_path, rt->engine->get_tool_registry())) {
    const fs::path pdk_dir = fs::path(so_path).parent_path().parent_path();
    err = "failed to load plugin " + so_path +
          " (ensure HYDRAFORGE_PLUGIN_PATH includes " + pdk_dir.string() + ")";
    return nullptr;
  }

  {
    std::stringstream ss;
    ss << reinterpret_cast<uintptr_t>(rt->parent);
    std::unordered_map<std::string, std::string> args{{"provider_ptr", ss.str()}};
    auto result = rt->engine->get_tool_registry().call_tool("loop/set_parent_provider", args);
    if (!result.value("success", result.value("ok", false))) {
      err = "loop/set_parent_provider failed: " + result.dump();
      return nullptr;
    }
  }
  register_typed_calculate(*rt->engine);

  pdk::AgentConfig ac;
  ac.enable_turn_loop = true;
  ac.provider = provider_name.empty() ? "mock" : provider_name;
  ac.model = model.empty() ? "test" : model;
  ac.tools = {"calculate", "loop/meta_loop"};
  ac.system_prompt = system_prompt;
  ac.max_turns = 6;
  ac.budget_limit_usd = 0.5;
  ac.load_context_files = false;
  ac.compaction_enabled = false;

  pdk::SessionConfig sc;
  sc.persist_dir = "";
  sc.enable_input_thread = false;
  sc.enable_transcript = false;

  rt->session = std::make_unique<pdk::ChatSession>(
      rt->engine.get(), rt->capture.bus, &rt->engine->get_tool_registry(), ac, sc);
  rt->session->set_llm_provider(*rt->parent);
  rt->session->set_model_capabilities(
      agenticdsl::native_tool_capability(rt->parent->available_models()));
  return rt;
}

// ── 工具信封断言 helper ────────────────────────────────────────────────────
const nlohmann::json& require_ok_envelope(const ToolEnvelope& env, const std::string& tool) {
  require(env.content.value("ok", false),
          tool + " envelope ok!=true: " + env.content.dump());
  require(env.content.contains("data") && env.content["data"].is_object(),
          tool + " envelope missing data object");
  const auto& data = env.content["data"];
  require(data.value("ok", false), tool + " data.ok!=true: " + data.dump());
  return data;
}

// ── Mock S1–S3 ─────────────────────────────────────────────────────────────
void scenario_s1_mock() {
  auto mock = std::make_unique<MockLLMProvider>();
  mock->enqueue_response(tool_response("call_calc_1", "calculate",
                                       R"({"a":"2","b":"3","op":"+"})"));
  mock->enqueue_response(text_response("5"));

  std::string err;
  auto rt = make_runtime(std::move(mock), kDefaultSystemPrompt, "mock", "test", true, err);
  require(rt != nullptr, "S1 runtime assembly failed: " + err);

  auto r = rt->session->chat("Use calculate to compute 2 + 3.");
  rt->capture.drain();
  require(r.success, "S1 chat failed: " + r.error_message);
  require(r.total_steps == 2,
          "S1 expected total_steps=2, got " + std::to_string(r.total_steps));

  auto hist = rt->mock->call_history();
  auto env = find_tool_envelope(hist, "calculate");
  require(env.has_value(), "S1 no calculate tool envelope");
  require(env->content.value("ok", false), "S1 calculate envelope ok!=true");
  require(env->content.contains("data") && env->content["data"].is_object(),
          "S1 calculate envelope missing data");
  require(env->content["data"].value("result", 0.0) == 5.0, "S1 calculate result != 5.0");

  require(rt->capture.count("harness.turn.start") == 2, "S1 harness.turn.start != 2");
  require(rt->capture.count("harness.turn.decision") == 2, "S1 harness.turn.decision != 2");
  require(rt->capture.count("harness.turn.end") == 2, "S1 harness.turn.end != 2");
  require(rt->capture.count_prefix("loop.") == 0, "S1 retired loop.* event emitted");
}

void scenario_s2_mock() {
  auto mock = std::make_unique<MockLLMProvider>();
  const std::string args =
      nlohmann::json{{"prompt", "Generate one AgenticDSL block /dynamic/meta_step that calls "
                                "calculate(a=2,b=3,op=+) and assigns llm_generated=yes."}}
          .dump();
  mock->enqueue_response(tool_response("call_meta_2", "loop/meta_loop", args));
  mock->enqueue_response(text_response(dynamic_graph("meta_step", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step/calc"]}
    - {id: calc, type: tool_call, tool: calculate, arguments: {a: "2", b: "3", op: "+"}, output_keys: ["sum"], next: ["/dynamic/meta_step/done"]}
    - {id: done, type: assign, assign: {llm_generated: "yes"}}
)")));
  mock->enqueue_response(text_response("done"));

  std::string err;
  auto rt = make_runtime(std::move(mock), kDefaultSystemPrompt, "mock", "test", true, err);
  require(rt != nullptr, "S2 runtime assembly failed: " + err);

  auto r = rt->session->chat("Generate a subgraph through loop/meta_loop.");
  rt->capture.drain();
  require(r.success, "S2 chat failed: " + r.error_message);
  require(r.total_steps == 2,
          "S2 expected total_steps=2, got " + std::to_string(r.total_steps));

  auto hist = rt->mock->call_history();
  auto env = find_tool_envelope(hist, "loop/meta_loop");
  require(env.has_value(), "S2 no loop/meta_loop tool envelope");
  const auto& data = require_ok_envelope(*env, "loop/meta_loop");
  require(data.contains("dynamic_paths") && data["dynamic_paths"].is_array() &&
              !data["dynamic_paths"].empty(),
          "S2 dynamic_paths missing/empty");
  require(data.contains("results") && data["results"].is_object() &&
              data["results"].contains("paths"),
          "S2 results.paths missing");

  auto prompts = child_generation_prompts(hist);
  require(!prompts.empty(), "S2 no child generation prompt captured");
  const std::string& p = prompts.front();
  require(p.find("\"input_schema\"") != std::string::npos,
          "S2 child prompt missing input_schema");
  require(p.find("\"calculate\"") != std::string::npos,
          "S2 child prompt missing calculate");
  require(p.find("\"subgraph_depth_left\"") != std::string::npos,
          "S2 child prompt missing remaining_budget.subgraph_depth_left");
}

void scenario_s3_mock() {
  auto mock = std::make_unique<MockLLMProvider>();
  const std::string context_json = nlohmann::json{{"task", "ctx-7"}}.dump();
  const std::string args =
      nlohmann::json{{"prompt", "Generate a graph from the provided context."},
                     {"context", context_json}}
          .dump();
  mock->enqueue_response(tool_response("call_meta_3", "loop/meta_loop", args));
  mock->enqueue_response(text_response(dynamic_graph("meta_step", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step/done"]}
    - {id: done, type: assign, assign: {ctx_ran: "yes"}}
)")));
  mock->enqueue_response(text_response("done"));

  std::string err;
  auto rt = make_runtime(std::move(mock), kDefaultSystemPrompt, "mock", "test", true, err);
  require(rt != nullptr, "S3 runtime assembly failed: " + err);

  auto r = rt->session->chat("SECRET_HISTORY_XYZ please generate a graph from the context.");
  rt->capture.drain();
  require(r.success, "S3 chat failed: " + r.error_message);

  auto hist = rt->mock->call_history();
  auto env = find_tool_envelope(hist, "loop/meta_loop");
  require(env.has_value(), "S3 no loop/meta_loop tool envelope");
  require_ok_envelope(*env, "loop/meta_loop");

  auto prompts = child_generation_prompts(hist);
  require(!prompts.empty(), "S3 no child generation prompt captured");
  bool saw_ctx = false;
  bool saw_secret = false;
  for (const auto& p : prompts) {
    if (p.find("ctx-7") != std::string::npos) saw_ctx = true;
    if (p.find("SECRET_HISTORY_XYZ") != std::string::npos) saw_secret = true;
  }
  require(saw_ctx, "S3 child prompt missing context value ctx-7");
  require(!saw_secret, "S3 child prompt leaked harness history sentinel");
}

// ── Mock S4–S6 ─────────────────────────────────────────────────────────────
void scenario_s4_mock() {
  auto mock = std::make_unique<MockLLMProvider>();
  mock->enqueue_response(tool_response(
      "call_meta_4", "loop/meta_loop",
      nlohmann::json{{"prompt", "Generate a fork/join graph."}}.dump()));
  mock->enqueue_response(text_response(dynamic_graph("meta_step", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step/fork_node"]}
    - {id: fork_node, type: fork, branches: ["/dynamic/meta_step/left", "/dynamic/meta_step/right"], next: ["/dynamic/meta_step/join_node"]}
    - {id: left, type: assign, assign: {x_ran: "yes"}, next: ["/dynamic/meta_step/join_node"]}
    - {id: right, type: assign, assign: {y_ran: "yes"}, next: ["/dynamic/meta_step/join_node"]}
    - {id: join_node, type: join, wait_for: ["/dynamic/meta_step/left", "/dynamic/meta_step/right"], join_strategy: "all", next: ["/dynamic/meta_step/done"]}
    - {id: done, type: assign, assign: {merged: "{{ x_ran }}+{{ y_ran }}"}}
)")));
  mock->enqueue_response(text_response("done"));

  std::string err;
  auto rt = make_runtime(std::move(mock), kDefaultSystemPrompt, "mock", "test", true, err);
  require(rt != nullptr, "S4 runtime assembly failed: " + err);

  auto r = rt->session->chat("Generate a fork/join graph through loop/meta_loop.");
  rt->capture.drain();
  require(r.success, "S4 chat failed: " + r.error_message);

  auto hist = rt->mock->call_history();
  auto env = find_tool_envelope(hist, "loop/meta_loop");
  require(env.has_value(), "S4 no loop/meta_loop tool envelope");
  const auto& data = require_ok_envelope(*env, "loop/meta_loop");
  require(data.contains("dynamic_paths") && data["dynamic_paths"].is_array() &&
              !data["dynamic_paths"].empty(),
          "S4 dynamic_paths missing/empty");
}

void scenario_s5_mock() {
  auto mock = std::make_unique<MockLLMProvider>();
  mock->enqueue_response(tool_response(
      "call_meta_5", "loop/meta_loop",
      nlohmann::json{{"prompt", "Generate a graph with a nested generate_subgraph."}}.dump()));
  mock->enqueue_response(text_response(dynamic_graph("meta_step", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "hop2 last={{ last_generated }}", output_keys: ["next_paths"]}
)")));
  mock->enqueue_response(text_response(dynamic_graph("meta_step_2", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step_2/done"]}
    - {id: done, type: assign, assign: {leaf_ran: "yes"}}
)")));
  mock->enqueue_response(text_response("done"));

  std::string err;
  auto rt = make_runtime(std::move(mock), kDefaultSystemPrompt, "mock", "test", true, err);
  require(rt != nullptr, "S5 runtime assembly failed: " + err);

  auto r = rt->session->chat("Generate a two-hop graph through loop/meta_loop.");
  rt->capture.drain();
  require(r.success, "S5 chat failed: " + r.error_message);
  require(r.total_steps == 2,
          "S5 expected total_steps=2, got " + std::to_string(r.total_steps));

  auto hist = rt->mock->call_history();
  auto env = find_tool_envelope(hist, "loop/meta_loop");
  require(env.has_value(), "S5 no loop/meta_loop tool envelope");
  require_ok_envelope(*env, "loop/meta_loop");

  auto prompts = child_generation_prompts(hist);
  require(prompts.size() == 2,
          "S5 expected 2 child generation prompts, got " + std::to_string(prompts.size()));
  const std::string& hop2 = prompts[1];
  require(hop2.find("hop2 last=") != std::string::npos,
          "S5 hop2 prompt missing explicit last_generated reference");
  require(hop2.find("/dynamic/meta_step") != std::string::npos,
          "S5 hop2 prompt missing rendered last_generated path");
}

void scenario_s6_mock() {
  auto mock = std::make_unique<MockLLMProvider>();
  mock->enqueue_response(tool_response(
      "call_meta_6", "loop/meta_loop",
      nlohmann::json{{"prompt", "Generate a graph with llm_call then generate_subgraph."}}
          .dump()));
  mock->enqueue_response(text_response(dynamic_graph("meta_step", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step/llm"]}
    - {id: llm, type: llm_call, prompt_template: "say hi", output_keys: ["answer"], next: ["/dynamic/meta_step/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "answer={{ answer }}", output_keys: ["next_paths"]}
)")));
  mock->enqueue_response(text_response("hello-answer"));
  mock->enqueue_response(text_response(dynamic_graph("meta_step_2", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step_2/done"]}
    - {id: done, type: assign, assign: {leaf_ran: "yes"}}
)")));
  mock->enqueue_response(text_response("done"));

  std::string err;
  auto rt = make_runtime(std::move(mock), kDefaultSystemPrompt, "mock", "test", true, err);
  require(rt != nullptr, "S6 runtime assembly failed: " + err);

  auto r = rt->session->chat("Generate a graph using llm_call and then another generation.");
  rt->capture.drain();
  require(r.success, "S6 chat failed: " + r.error_message);

  auto hist = rt->mock->call_history();
  auto env = find_tool_envelope(hist, "loop/meta_loop");
  require(env.has_value(), "S6 no loop/meta_loop tool envelope");
  require_ok_envelope(*env, "loop/meta_loop");

  auto prompts = child_generation_prompts(hist);
  bool saw_writeback = false;
  for (const auto& p : prompts) {
    if (p.find("answer=hello-answer") != std::string::npos) saw_writeback = true;
  }
  require(saw_writeback, "S6 hop2 generation prompt missing llm_call writeback answer=hello-answer");
  require(prompts.size() <= 6,
          "S6 child LLM calls exceed template max_llm_calls:6 (" +
              std::to_string(prompts.size()) + ")");
}

// ── Mock S7–S10 ────────────────────────────────────────────────────────────
void scenario_s7_mock() {
  auto mock = std::make_unique<MockLLMProvider>();
  mock->enqueue_response(tool_response(
      "call_meta_7", "loop/meta_loop",
      nlohmann::json{{"prompt", "Keep generating nested graphs until budget stops."}}.dump()));
  mock->enqueue_response(text_response(dynamic_graph("meta_step", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step/gen2"]}
    - {id: gen2, type: generate_subgraph, prompt_template: "hop2", output_keys: ["p2"]}
)")));
  mock->enqueue_response(text_response(dynamic_graph("meta_step_2", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step_2/gen3"]}
    - {id: gen3, type: generate_subgraph, prompt_template: "hop3", output_keys: ["p3"]}
)")));
  mock->enqueue_response(text_response(dynamic_graph("meta_step_3", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step_3/gen4"]}
    - {id: gen4, type: generate_subgraph, prompt_template: "hop4", output_keys: ["p4"]}
)")));
  mock->enqueue_response(text_response("done"));

  std::string err;
  auto rt = make_runtime(std::move(mock), kDefaultSystemPrompt, "mock", "test", true, err);
  require(rt != nullptr, "S7 runtime assembly failed: " + err);

  auto r = rt->session->chat("Generate nested graphs until depth budget is exhausted.");
  rt->capture.drain();
  require(r.success, "S7 ChatResult.success expected true, got false: " + r.error_message);
  require(r.total_steps == 2,
          "S7 expected total_steps=2, got " + std::to_string(r.total_steps));

  auto hist = rt->mock->call_history();
  auto env = find_tool_envelope(hist, "loop/meta_loop");
  require(env.has_value(), "S7 no loop/meta_loop tool envelope");
  require(env->content.contains("data") && env->content["data"].is_object(),
          "S7 tool envelope missing data");
  const auto& data = env->content["data"];
  require(data.value("ok", true) == false, "S7 expected data.ok=false, got " + data.dump());
  require(data.value("terminated_by_budget", false) == true,
          "S7 expected data.terminated_by_budget=true");
  require(data.value("error_code", std::string()) == "BudgetExhausted",
          "S7 expected data.error_code=BudgetExhausted, got " + data.dump());

  auto prompts = child_generation_prompts(hist);
  require(prompts.size() == 3,
          "S7 expected 3 child generation prompts, got " + std::to_string(prompts.size()));
}

void scenario_s8_mock() {
  auto mock = std::make_unique<MockLLMProvider>();
  const std::string ctx1 = nlohmann::json{{"needle", "first-ctx"}}.dump();
  const std::string ctx2 = nlohmann::json{{"needle", "second-ctx"}}.dump();
  mock->enqueue_response(tool_response(
      "call_meta_8a", "loop/meta_loop",
      nlohmann::json{{"prompt", "Generate a graph for the first request."},
                     {"context", ctx1}}
          .dump()));
  mock->enqueue_response(text_response(dynamic_graph("meta_step", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step/done"]}
    - {id: done, type: assign, assign: {first_ran: "yes"}}
)")));
  mock->enqueue_response(text_response("first done"));
  mock->enqueue_response(tool_response(
      "call_meta_8b", "loop/meta_loop",
      nlohmann::json{{"prompt", "Generate a graph for the second request."},
                     {"context", ctx2}}
          .dump()));
  mock->enqueue_response(text_response(dynamic_graph("meta_step", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step/done"]}
    - {id: done, type: assign, assign: {second_ran: "yes"}}
)")));
  mock->enqueue_response(text_response("second done"));

  std::string err;
  auto rt = make_runtime(std::move(mock), kDefaultSystemPrompt, "mock", "test", true, err);
  require(rt != nullptr, "S8 runtime assembly failed: " + err);

  auto r1 = rt->session->chat("first request");
  rt->capture.drain();
  require(r1.success, "S8 chat1 failed: " + r1.error_message);
  auto r2 = rt->session->chat("second request");
  rt->capture.drain();
  require(r2.success, "S8 chat2 failed: " + r2.error_message);

  auto hist_json = rt->session->history();
  bool saw_first_done = false;
  for (const auto& m : hist_json) {
    if (!m.is_object()) continue;
    if (m.value("role", std::string()) == "assistant" &&
        m.value("content", std::string()) == "first done") {
      saw_first_done = true;
    }
  }
  require(saw_first_done, "S8 session history did not retain first assistant response");
  require(hist_json.size() >= 4,
          "S8 expected >=4 history messages after two chats, got " +
              std::to_string(hist_json.size()));

  auto hist = rt->mock->call_history();
  auto prompts = child_generation_prompts(hist);
  require(prompts.size() == 2,
          "S8 expected 2 child generation prompts, got " + std::to_string(prompts.size()));
  require(prompts[0].find("first-ctx") != std::string::npos,
          "S8 first child prompt missing first-ctx");
  require(prompts[1].find("second-ctx") != std::string::npos,
          "S8 second child prompt missing second-ctx");
  require(prompts[1].find("first-ctx") == std::string::npos,
          "S8 second child prompt leaked first-ctx (per-call reset broken)");
}

void scenario_s9_mock() {
  auto mock = std::make_unique<MockLLMProvider>();
  mock->enqueue_response(tool_response(
      "call_meta_9", "loop/meta_loop",
      nlohmann::json{{"prompt", "Generate two dynamic graphs."}}.dump()));
  mock->enqueue_response(text_response(
      dynamic_graph("m1", R"(
    - {id: start, type: start, next: ["/dynamic/m1/done"]}
    - {id: done, type: assign, assign: {m1_ran: "yes"}}
)") +
      dynamic_graph("m2", R"(
    - {id: start, type: start, next: ["/dynamic/m2/done"]}
    - {id: done, type: assign, assign: {m2_ran: "yes"}}
)")));
  mock->enqueue_response(text_response("done"));

  std::string err;
  auto rt = make_runtime(std::move(mock), kDefaultSystemPrompt, "mock", "test", true, err);
  require(rt != nullptr, "S9 runtime assembly failed: " + err);

  auto r = rt->session->chat("Generate two graphs in one loop/meta_loop call.");
  rt->capture.drain();
  require(r.success, "S9 chat failed: " + r.error_message);

  auto hist = rt->mock->call_history();
  auto env = find_tool_envelope(hist, "loop/meta_loop");
  require(env.has_value(), "S9 no loop/meta_loop tool envelope");
  const auto& data = require_ok_envelope(*env, "loop/meta_loop");
  require(data.contains("results") && data["results"].is_object() &&
              data["results"].contains("paths") && data["results"]["paths"].is_array() &&
              data["results"]["paths"].size() == 2,
          "S9 expected results.paths array size 2, got " + data.dump());
  require(data.contains("dynamic_paths") && data["dynamic_paths"].is_array() &&
              data["dynamic_paths"].size() == 2,
          "S9 expected dynamic_paths array size 2, got " + data.dump());
}

void scenario_s10_mock() {
  auto mock = std::make_unique<MockLLMProvider>();
  mock->enqueue_response(tool_response(
      "call_meta_10", "loop/meta_loop",
      nlohmann::json{{"prompt", "Generate a graph that calls the host tool fs/read."}}
          .dump()));
  mock->enqueue_response(text_response(dynamic_graph("meta_step", R"(
    - {id: start, type: start, next: ["/dynamic/meta_step/bad"]}
    - {id: bad, type: tool_call, tool: "fs/read", arguments: {path: "README.md"}, output_keys: ["content"]}
)")));
  mock->enqueue_response(text_response("done"));

  std::string err;
  auto rt = make_runtime(std::move(mock), kDefaultSystemPrompt, "mock", "test", true, err);
  require(rt != nullptr, "S10 runtime assembly failed: " + err);

  auto r = rt->session->chat("Generate a graph that tries to call fs/read.");
  rt->capture.drain();
  require(r.success, "S10 harness should still settle after tool error: " + r.error_message);

  auto hist = rt->mock->call_history();
  auto env = find_tool_envelope(hist, "loop/meta_loop");
  require(env.has_value(), "S10 no loop/meta_loop tool envelope");
  require(env->content.contains("data") && env->content["data"].is_object(),
          "S10 tool envelope missing data");
  const auto& data = env->content["data"];
  require(data.value("ok", true) == false, "S10 expected data.ok=false, got " + data.dump());
  require(data.value("error_code", std::string()) == "ToolNotRegistered",
          "S10 expected data.error_code=ToolNotRegistered, got " + data.dump());
}

// ── 真实 LLM provider 解析（示例内自实现，不 include tests helper）──────────
struct EnvProviderCfg {
  std::string provider_label;
  std::string backend;
  std::string model;
  std::string api_url;
  std::string api_endpoint;
  std::string api_key;
  std::vector<std::pair<std::string, std::string>> custom_headers;
};

std::string env_or_empty(const char* name) {
  const char* v = std::getenv(name);
  return (v && v[0] != '\0') ? std::string(v) : std::string();
}

std::string lower_copy(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

bool resolve_env_provider(EnvProviderCfg& out, std::string& err) {
  const std::string want = lower_copy(env_or_empty("HYDRAFORGE_REAL_LLM_PROVIDER"));
  std::string label = want;
  std::string key;
  if (!want.empty()) {
    if (want == "deepseek") {
      key = env_or_empty("DEEPSEEK_API_KEY");
    } else if (want == "minimax" || want == "minimax-cn") {
      key = env_or_empty("MINIMAX_API_KEY");
    } else if (want == "opencode-go") {
      key = env_or_empty("OPENCODE_GO_KEY");
    } else if (want == "qwen") {
      key = env_or_empty("DASHSCOPE_API_KEY");
    } else {
      err = "unknown HYDRAFORGE_REAL_LLM_PROVIDER='" + want +
            "' (valid: deepseek | minimax | minimax-cn | opencode-go | qwen)";
      return false;
    }
    if (key.empty()) {
      err = "HYDRAFORGE_REAL_LLM_PROVIDER=" + want + " requires its API key env var to be set";
      return false;
    }
  } else {
    if (!env_or_empty("DEEPSEEK_API_KEY").empty()) {
      label = "deepseek";
      key = env_or_empty("DEEPSEEK_API_KEY");
    } else if (!env_or_empty("MINIMAX_API_KEY").empty()) {
      label = "minimax";
      key = env_or_empty("MINIMAX_API_KEY");
    } else {
      err = "real LLM env required: set DEEPSEEK_API_KEY or MINIMAX_API_KEY, or set "
            "HYDRAFORGE_REAL_LLM_PROVIDER=minimax-cn|opencode-go|qwen with its key env var";
      return false;
    }
  }

  out.provider_label = label;
  out.api_key = key;
  if (label == "opencode-go") {
    out.backend = "openai";
    out.model = "deepseek-v4.1-flash";
    out.api_url = "https://opencode.ai";
    out.api_endpoint = "/inference/go/openai/v1/chat/completions";
    out.custom_headers = {
        {"x-opencode-session", "hydraforge-turn-loop-" + std::to_string(::getpid())},
        {"User-Agent", "opencode/1.0"},
    };
  } else if (label == "minimax" || label == "minimax-cn") {
    out.backend = "minimax";
    out.model = "MiniMax-M3.1-Flash";
    out.api_url = "https://api.minimaxi.com";
    out.api_endpoint = "/v1/chat/completions";
  } else if (label == "qwen") {
    out.backend = "qwen";
    out.model = "qwen-plus";
    out.api_url = "https://dashscope.aliyuncs.com";
    out.api_endpoint = "/compatible-mode/v1/chat/completions";
  } else {
    out.backend = "deepseek";
    out.model = "deepseek-chat";
    out.api_url = "https://api.deepseek.com";
    out.api_endpoint = "/chat/completions";
  }
  return true;
}

std::unique_ptr<ILLMProvider> create_real_provider(const EnvProviderCfg& p) {
  agenticdsl::LLMConfig llm_cfg;
  llm_cfg.provider = p.backend;
  llm_cfg.model = p.model;
  llm_cfg.api_url = p.api_url;
  llm_cfg.api_endpoint = p.api_endpoint;
  llm_cfg.api_key = p.api_key;
  llm_cfg.custom_headers = p.custom_headers;
  agenticdsl::LLMProviderFactory factory;
  return factory.create(llm_cfg);
}

// ── 真实 LLM 失败分类 ──────────────────────────────────────────────────────
bool blocked_message(const std::string& raw) {
  const std::string m = lower_copy(raw);
  static const char* kBlocked[] = {
      "insufficient balance", "quota exceeded", "billing", "invalid api key",
      "authentication", "unauthorized", "connection failed", "connection reset",
      "timed out", "timeout", "resolve host", "name resolution", "certificate",
      "ssl error", "ssl connect",
  };
  for (const char* needle : kBlocked) {
    if (m.find(needle) != std::string::npos) return true;
  }
  return false;
}

std::string compact(const std::string& s, size_t max_len = 240) {
  if (s.size() <= max_len) return s;
  return s.substr(0, max_len) + "...";
}

struct RealOutcome {
  std::string status;  // PASS | WARN | FAIL | BLOCKED
  std::string detail;
};

RealOutcome classify_real_chat(const pdk::ChatResult& r,
                               const std::vector<GenerationRequest>& history_slice,
                               const std::vector<ToolEnd>& ends,
                               const std::string& expected_tool) {
  if (!r.success) {
    if (blocked_message(r.error_message)) {
      return {"BLOCKED", "provider/env blocked: " + compact(r.error_message)};
    }
    return {"FAIL", "ChatResult failure: " + compact(r.error_message)};
  }

  int ok_count = 0;
  int fail_count = 0;
  for (const auto& e : ends) {
    if (e.tool != expected_tool) continue;
    if (e.ok) ++ok_count;
    else ++fail_count;
  }
  auto env = find_tool_envelope(history_slice, expected_tool);

  if (ok_count > 0 && fail_count == 0) {
    if (!env.has_value()) return {"PASS", "tool " + expected_tool + " ok=true (bus event)"};
    const auto& content = env->content;
    const auto& data = content.value("data", nlohmann::json::object());
    // envelope.ok 是执行回路的结果位；data.ok 仅桥接工具（loop/meta_loop）自带。
    const bool data_ok =
        !data.is_object() || !data.contains("ok") || data.value("ok", false);
    if (content.value("ok", false) && data_ok) {
      return {"PASS", "tool " + expected_tool + " ok=true"};
    }
  }

  if (env.has_value()) {
    const auto& content = env->content;
    const auto& data = content.value("data", nlohmann::json::object());
    const std::string ec = data.is_object() ? data.value("error_code", std::string()) : "";
    const std::string emsg = data.is_object() ? data.value("error", std::string()) : "";
    const auto meta = content.value("meta", nlohmann::json::object());
    const std::string meta_msg =
        meta.is_object() ? meta.value("error_message", std::string()) : std::string();
    if (ec == "ProviderNotConfigured" ||
        emsg.find("parent provider not set") != std::string::npos) {
      return {"WARN", "ADR-0094 D6 known limitation: ProviderNotConfigured"};
    }
    if (blocked_message(emsg) || blocked_message(meta_msg) || blocked_message(content.dump())) {
      return {"BLOCKED", "provider/env blocked: " + compact(emsg.empty() ? meta_msg : emsg)};
    }
    const bool envelope_failed =
        !content.value("ok", false) ||
        (data.is_object() && data.contains("ok") && !data.value("ok", false));
    if (envelope_failed) {
      return {"FAIL", "tool " + expected_tool + " failed: error_code=" + ec + " error=" +
                         compact(emsg) + " meta=" + compact(meta_msg) + " raw=" +
                         compact(content.dump())};
    }
  }
  if (fail_count > 0) {
    return {"FAIL", "tool " + expected_tool + " ok=false (no envelope detail)"};
  }
  return {"WARN", "model-not-followed: no " + expected_tool + " tool event"};
}

RealOutcome run_real_single(const EnvProviderCfg& cfg, const std::string& system_prompt,
                            const std::string& user_input, const std::string& expected_tool) {
  std::unique_ptr<ILLMProvider> provider;
  try {
    provider = create_real_provider(cfg);
  } catch (const std::exception& e) {
    return {"FAIL", std::string("provider create failed: ") + e.what()};
  }
  if (!provider) return {"FAIL", "provider factory returned null"};
  std::string err;
  auto rt = make_runtime(std::move(provider), system_prompt, cfg.provider_label, cfg.model, false, err);
  if (!rt) return {"FAIL", "runtime assembly failed: " + err};

  const size_t topic_mark = rt->capture.topics.size();
  auto r = rt->session->chat(user_input);
  rt->capture.drain();
  auto hist = rt->recorder->history();
  auto ends = tool_ends_since(rt->capture, topic_mark);
  return classify_real_chat(r, hist, ends, expected_tool);
}

// Real prompts（单轮只调一个工具 → 规避同轮并行批次 D6 已知限制）
const char* kRealPromptS1 =
    R"(Call the calculate tool with a="2", b="3", op="+", then answer with the number.)";

const char* kRealPromptS2 =
    R"(Call loop/meta_loop exactly once. Pass prompt = "Emit exactly one AgenticDSL markdown block headed ### AgenticDSL `/dynamic/meta_step` with graph_type: subgraph and nodes: start -> calc (type: tool_call, tool: calculate, arguments: {a: "2", b: "3", op: "+"}, output_keys: ["sum"]) -> done (type: assign, assign: {llm_generated: "yes"}). Put the body in a yaml fence between # --- BEGIN AgenticDSL --- and # --- END AgenticDSL --- lines." After the tool returns, reply done.)";

const char* kRealPromptS3 =
    R"(Call loop/meta_loop exactly once. Pass prompt = "Emit exactly one AgenticDSL markdown block headed ### AgenticDSL `/dynamic/meta_step` with graph_type: subgraph and nodes: start -> done (type: assign, assign: {ctx_ran: "yes"})." and pass context as the JSON string {"task":"ctx-7"}. After the tool returns, reply done.)";

const char* kRealPromptS4 =
    R"(Call loop/meta_loop exactly once. Pass prompt = "Emit exactly one AgenticDSL markdown block headed ### AgenticDSL `/dynamic/meta_step` with graph_type: subgraph and nodes: start -> fork_node (type: fork, branches: [/dynamic/meta_step/left, /dynamic/meta_step/right], next: [/dynamic/meta_step/join_node]); left (type: assign, assign: {x_ran: "yes"}, next: [/dynamic/meta_step/join_node]); right (type: assign, assign: {y_ran: "yes"}, next: [/dynamic/meta_step/join_node]); join_node (type: join, wait_for: [/dynamic/meta_step/left, /dynamic/meta_step/right], join_strategy: "all", next: [/dynamic/meta_step/done]); done (type: assign, assign: {join_ran: "yes"})." After the tool returns, reply done.)";

const char* kRealPromptS6 =
    R"(Call loop/meta_loop exactly once. Pass prompt = "Emit exactly one AgenticDSL markdown block headed ### AgenticDSL `/dynamic/meta_step` with graph_type: subgraph and nodes: start -> llm (type: llm_call, prompt_template: "say hi", output_keys: ["answer"], next: [/dynamic/meta_step/gen2]); gen2 (type: generate_subgraph, prompt_template: "answer={{ answer }}", output_keys: ["next_paths"])." After the tool returns, reply done.)";

const char* kRealPromptS8a =
    R"(Call loop/meta_loop exactly once. Pass prompt = "Emit exactly one AgenticDSL markdown block headed ### AgenticDSL `/dynamic/meta_step` with graph_type: subgraph and nodes: start -> done (type: assign, assign: {first_ran: "yes"})." Then reply first done.)";

const char* kRealPromptS8b =
    R"(Call loop/meta_loop exactly once again. Pass prompt = "Emit exactly one AgenticDSL markdown block headed ### AgenticDSL `/dynamic/meta_step_2` with graph_type: subgraph and nodes: start -> done (type: assign, assign: {second_ran: "yes"})." Then reply second done.)";

RealOutcome real_s1(const EnvProviderCfg& cfg) {
  return run_real_single(cfg, kRealSystemPrompt, kRealPromptS1, "calculate");
}
RealOutcome real_s2(const EnvProviderCfg& cfg) {
  return run_real_single(cfg, kRealSystemPrompt, kRealPromptS2, "loop/meta_loop");
}
RealOutcome real_s3(const EnvProviderCfg& cfg) {
  return run_real_single(cfg, kRealSystemPrompt, kRealPromptS3, "loop/meta_loop");
}
RealOutcome real_s4(const EnvProviderCfg& cfg) {
  return run_real_single(cfg, kRealSystemPrompt, kRealPromptS4, "loop/meta_loop");
}
RealOutcome real_s6(const EnvProviderCfg& cfg) {
  return run_real_single(cfg, kRealSystemPrompt, kRealPromptS6, "loop/meta_loop");
}
RealOutcome real_s8(const EnvProviderCfg& cfg) {
  std::unique_ptr<ILLMProvider> provider;
  try {
    provider = create_real_provider(cfg);
  } catch (const std::exception& e) {
    return {"FAIL", std::string("provider create failed: ") + e.what()};
  }
  if (!provider) return {"FAIL", "provider factory returned null"};
  std::string err;
  auto rt = make_runtime(std::move(provider), kRealSystemPrompt, cfg.provider_label, cfg.model, false, err);
  if (!rt) return {"FAIL", "runtime assembly failed: " + err};

  auto run_chat = [&](const char* input) -> RealOutcome {
    const size_t hist_mark = rt->recorder->history().size();
    const size_t topic_mark = rt->capture.topics.size();
    auto r = rt->session->chat(input);
    rt->capture.drain();
    auto all_hist = rt->recorder->history();
    std::vector<GenerationRequest> slice;
    if (hist_mark < all_hist.size()) {
      slice.assign(all_hist.begin() + static_cast<std::ptrdiff_t>(hist_mark), all_hist.end());
    }
    auto ends = tool_ends_since(rt->capture, topic_mark);
    return classify_real_chat(r, slice, ends, "loop/meta_loop");
  };

  auto o1 = run_chat(kRealPromptS8a);
  if (o1.status == "FAIL" || o1.status == "BLOCKED") return o1;
  auto o2 = run_chat(kRealPromptS8b);
  if (o2.status == "FAIL" || o2.status == "BLOCKED") return o2;
  if (o1.status == "PASS" && o2.status == "PASS") {
    return {"PASS", "two chats loop/meta_loop ok=true"};
  }
  return {"WARN", "chat1=" + o1.status + " chat2=" + o2.status};
}

// ── 场景表 ─────────────────────────────────────────────────────────────────
using MockFn = void (*)();
using RealFn = RealOutcome (*)(const EnvProviderCfg&);

struct ScenarioInfo {
  const char* id;
  const char* title;
  bool mock;
  bool real;
  MockFn mock_fn;
  RealFn real_fn;
};

const std::vector<ScenarioInfo> kScenarios = {
    {"S1", "turn-loop baseline (calculate tool call -> final text)", true, true,
     scenario_s1_mock, real_s1},
    {"S2", "harness -> loop/meta_loop single graph + calculate (prompt injection)", true, true,
     scenario_s2_mock, real_s2},
    {"S3", "context explicit channel + history isolation", true, true, scenario_s3_mock, real_s3},
    {"S4", "fork/join inside generated graph (logical fan-out/join)", true, true,
     scenario_s4_mock, real_s4},
    {"S5", "2-hop self-breeding (unique paths + last_generated) [mock-only]", true, false,
     scenario_s5_mock, nullptr},
    {"S6", "llm_call inside generated graph + writeback", true, true, scenario_s6_mock, real_s6},
    {"S7", "depth budget graceful termination [mock-only]", true, false, scenario_s7_mock, nullptr},
    {"S8", "two chats on one session (per-call reset)", true, true, scenario_s8_mock, real_s8},
    {"S9", "multiple graphs in one generation [mock-only]", true, false, scenario_s9_mock,
     nullptr},
    {"S10", "host tool fs/read -> ToolNotRegistered [mock-only]", true, false,
     scenario_s10_mock, nullptr},
};

const ScenarioInfo* find_scenario(const std::string& id) {
  for (const auto& s : kScenarios) {
    if (id == s.id) return &s;
  }
  return nullptr;
}

}  // namespace

int main(int argc, char** argv) {
  bool want_mock = false;
  bool want_real = false;
  bool list = false;
  std::string scenario_id;

  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--list") {
      list = true;
    } else if (a == "--mock") {
      want_mock = true;
    } else if (a == "--real-llm") {
      want_real = true;
    } else if (a == "--scenario") {
      if (i + 1 >= argc) {
        std::cerr << "[ERROR] --scenario requires a scenario id\n";
        return 2;
      }
      scenario_id = argv[++i];
    } else {
      std::cerr << "[ERROR] unknown argument: " << a << "\n";
      return 2;
    }
  }
  if (want_mock && want_real) {
    std::cerr << "[ERROR] --mock and --real-llm are mutually exclusive\n";
    return 2;
  }
  if (!scenario_id.empty() && find_scenario(scenario_id) == nullptr) {
    std::cerr << "[ERROR] unknown scenario: " << scenario_id << " (use --list)\n";
    return 2;
  }
  if (list) {
    for (const auto& s : kScenarios) {
      std::cout << s.id << "  " << s.title << "\n";
    }
    return 0;
  }

  if (!want_real) {
    bool all_ok = true;
    int total = 0;
    for (const auto& s : kScenarios) {
      if (!scenario_id.empty() && scenario_id != s.id) continue;
      ++total;
      try {
        s.mock_fn();
        std::cout << "[" << s.id << "] PASS\n";
      } catch (const std::exception& e) {
        std::cout << "[" << s.id << "] FAIL " << e.what() << "\n";
        all_ok = false;
      }
    }
    if (all_ok) {
      std::cout << "[SUMMARY] turn_loop PASS mock_scenarios=" << total << "\n";
      return 0;
    }
    std::cout << "[SUMMARY] turn_loop FAIL mock_scenarios=" << total << "\n";
    return 1;
  }

  // --real-llm
  if (!scenario_id.empty()) {
    const ScenarioInfo* s = find_scenario(scenario_id);
    if (s != nullptr && !s->real) {
      std::cerr << "[ERROR] scenario " << s->id
                << " is mock-only (not available with --real-llm)\n";
      return 2;
    }
  }
  EnvProviderCfg cfg;
  std::string resolve_err;
  if (!resolve_env_provider(cfg, resolve_err)) {
    std::cerr << "[ERROR] " << resolve_err << "\n";
    return 1;
  }
  std::cout << "[INFO] turn_loop real_llm provider=" << cfg.provider_label
            << " model=" << cfg.model << "\n";

  int pass = 0;
  int warn = 0;
  int fail = 0;
  int blocked = 0;
  for (const auto& s : kScenarios) {
    if (!s.real) continue;
    if (!scenario_id.empty() && scenario_id != s.id) continue;
    RealOutcome o;
    try {
      o = s.real_fn(cfg);
    } catch (const std::exception& e) {
      o = RealOutcome{"FAIL", std::string("exception: ") + e.what()};
    }
    std::cout << "[" << s.id << "] " << o.status << " " << o.detail << "\n";
    if (o.status == "PASS") {
      ++pass;
    } else if (o.status == "WARN") {
      ++warn;
    } else if (o.status == "BLOCKED") {
      ++blocked;
    } else {
      ++fail;
    }
  }

  std::string overall;
  int rc = 0;
  if (fail > 0) {
    overall = "FAIL";
    rc = 1;
  } else if (warn > 0) {
    overall = "WARN";
    rc = 2;
  } else if (blocked > 0) {
    overall = "BLOCKED";
    rc = 2;
  } else {
    overall = "PASS";
    rc = 0;
  }
  std::cout << "[SUMMARY] turn_loop real_llm " << overall << " pass=" << pass
            << " warn=" << warn << " fail=" << fail << " blocked=" << blocked << "\n";
  return rc;
}
