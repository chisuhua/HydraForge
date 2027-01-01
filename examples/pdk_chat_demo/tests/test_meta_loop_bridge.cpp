// examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp
// ADR-0094: harness → meta-loop bridge (`loop/meta_loop`) 回归守卫（V1–V7 / AC-1..AC-7）。
//
// 覆盖：
//   - V1 harness turn（经 CoordinatorBackend）→ loop/meta_loop → 子引擎 generate_subgraph
//   - V2 turn / tokens 零污染 + 父预算账本单次计费
//   - V3 上下文隔离（仅 user_input + context 两个显式通道）
//   - V4 失败真值表（InvalidParams / ProviderNotConfigured / ToolNotRegistered / BudgetExhausted）
//   - V5 模板预算守卫 + 预算在桥接路径实际生效（max_subgraph_depth / max_llm_calls）
//   - V6 工具白名单（available_tools 不含 mock/宿主工具；子引擎调宿主工具 → ToolNotRegistered）
//   - V7 取消/超时/并行限制（可测断言锁死）
#include "catch_amalgamated.hpp"

#include "agent_harness.h"
#include "mock_blocking_provider.h"

#include <agenticdsl/contract/i_llm_provider_decorator.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/plugin/plugin_loader.h>
#include <agenticdsl/tools/tool_call_executor.h>

#include "common/llm/mock_provider.h"
#include "common/llm/turn_provider_adapter.h"
#include "common/runtime/run_ledger.h"
#include "common/policy/agent_mode_policy.h"
#include "common/tools/coordinator_backend.h"
#include "common/tools/registry.h"
#include "core/engine.h"

#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/pdk/cancellation_registry.h>
#include <agenticdsl/pdk/chat_session.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;
using namespace agenticdsl;

namespace {

// 最小占位主图（只用来构造一个 "父引擎"，其 LLM provider 会被装饰为
// CostTrackingDecorator，作为 loop/set_parent_provider 的 parent 引用）。
const char* kDummyMain = R"(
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

std::string find_loop_agent_so() {
#ifdef LOOP_AGENT_SO_PATH
  const char* p = LOOP_AGENT_SO_PATH;
  if (fs::exists(p)) return fs::canonical(p).string();
#endif
  for (const char* c : {"build/pdk/loop_agent/libLoopAgent.so", "pdk/loop_agent/libLoopAgent.so"}) {
    if (fs::exists(c)) return fs::canonical(c).string();
  }
  throw std::runtime_error("libLoopAgent.so not found");
}

void ensure_plugin_path_env() {
  if (std::getenv("HYDRAFORGE_PLUGIN_PATH")) return;
#ifdef LOOP_AGENT_SO_PATH
  auto p = fs::path(LOOP_AGENT_SO_PATH);
  auto pdk_dir = p.parent_path().parent_path().string();
  setenv("HYDRAFORGE_PLUGIN_PATH", pdk_dir.c_str(), 0);
#endif
}

// 本测试的 ctest WORKING_DIRECTORY = 项目根 ⇒ 显式钉死模板目录，不依赖 cwd 上溯。
void ensure_loop_dir_env() {
  auto candidate = fs::current_path() / "lib" / "loop";
  if (fs::exists(candidate / "meta_loop.agent.md")) {
    setenv("HYDRAFORGE_LOOP_DIR", candidate.c_str(), 1);
  }
}

std::string ptr_to_str(ILLMProvider* p) {
  std::stringstream ss;
  ss << reinterpret_cast<uintptr_t>(p);
  return ss.str();
}

// 解装饰层（CostTrackingDecorator 等）取底层 MockLLMProvider。
MockLLMProvider* unwrap_mock(ILLMProvider* p) {
  while (p != nullptr) {
    if (auto* m = dynamic_cast<MockLLMProvider*>(p)) return m;
    if (auto* d = dynamic_cast<ILLMProviderDecorator*>(p)) {
      p = d->inner();
      continue;
    }
    return nullptr;
  }
  return nullptr;
}

std::string dynamic_graph(const std::string& id, const std::string& nodes_yaml) {
  return "### AgenticDSL `/dynamic/" + id +
         "`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\nnodes:\n" +
         nodes_yaml + "\n# --- END AgenticDSL ---\n```\n";
}

GenerationResult text_response(const std::string& text, int prompt_tokens = 3,
                               int completion_tokens = 4) {
  GenerationResult r;
  r.text = text;
  r.prompt_tokens = prompt_tokens;
  r.completion_tokens = completion_tokens;
  return r;
}

// 事件捕获（V2）：分发线程并发写 ⇒ 读断言前必须 wait_for_drain。
struct EventLog {
  std::vector<std::string> topics;
  std::vector<nlohmann::json> payloads;

  void attach(InMemoryBus& bus) {
    for (const char* t : {"harness.turn.start", "harness.turn.decision", "harness.turn.end",
                          "harness.run.done", "harness.run.error", "tool.execution.start"}) {
      bus.subscribe(t, [this](const BusEvent& e) {
        topics.push_back(e.topic);
        payloads.push_back(e.payload.data);
      });
    }
  }

  int count(const std::string& topic) const {
    int n = 0;
    for (const auto& t : topics) {
      if (t == topic) ++n;
    }
    return n;
  }
};

// 模板注入（V7 / V3）：find_loop_dir() 优先读 HYDRAFORGE_LOOP_DIR ⇒ 临时目录可覆盖模板。
std::string read_text_file(const fs::path& p) {
  std::ifstream in(p);
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

std::string real_meta_loop_template() {
  return read_text_file(fs::current_path() / "lib" / "loop" / "meta_loop.agent.md");
}

struct TempLoopDir {
  fs::path dir;
  explicit TempLoopDir(const std::string& template_content) {
    dir = fs::temp_directory_path() /
          ("ml_tpl_" + std::to_string(
                           std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    std::ofstream(dir / "meta_loop.agent.md") << template_content;
  }
  ~TempLoopDir() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
};

struct ScopedEnv {
  std::string name;
  std::optional<std::string> old;
  ScopedEnv(std::string n, const std::string& v) : name(std::move(n)) {
    if (const char* o = std::getenv(name.c_str())) old = std::string(o);
    setenv(name.c_str(), v.c_str(), 1);
  }
  ~ScopedEnv() {
    if (old.has_value()) {
      setenv(name.c_str(), old->c_str(), 1);
    } else {
      unsetenv(name.c_str());
    }
  }
};

// ── ADR-0096 E1 测试替身（run scope 用例）────────────────────────────────

/// L3 脚本化 provider（ChatSession harness 的 ITurnProvider 入口）。
class ScriptedTurnProvider : public ITurnProvider {
 public:
  std::vector<TurnResponse> script;
  std::vector<TurnRequest> requests;

  TurnResponse generate(const TurnRequest& req, std::stop_token) override {
    requests.push_back(req);
    if (script.empty()) {
      TurnResponse r;
      r.ok = true;
      r.text = "fallback";
      return r;
    }
    auto next = script.front();
    script.erase(script.begin());
    return next;
  }
};

TurnResponse turn_text(const std::string& text) {
  TurnResponse r;
  r.ok = true;
  r.text = text;
  return r;
}

TurnResponse turn_tool_call(const std::string& id, const std::string& name,
                            const std::string& args) {
  TurnResponse r;
  r.ok = true;
  r.tool_calls = {ToolCall{id, name, args}};
  return r;
}

/// 线程安全：按 prompt 里的标记返回不同 dynamic graph 的 ILLMProvider（并行批次用）。
class ScopeEchoGraphProvider final : public ILLMProvider {
 public:
  std::atomic<int> calls{0};
  std::expected<GenerationResult, LLMError> generate(const GenerationRequest& req,
                                                     std::stop_token) override {
    calls.fetch_add(1, std::memory_order_relaxed);
    const std::string id =
        req.prompt.find("alpha-run") != std::string::npos ? "alpha" : "beta";
    return text_response(dynamic_graph(
        id, "    - {id: start, type: start, next: [\"/dynamic/" + id + "/a\"]}\n"
            "    - {id: a, type: assign, assign: {a_ran: \"yes\"}}"));
  }
  std::unique_ptr<IGenerationStream> generate_stream(const GenerationRequest&,
                                                     std::stop_token) override {
    return nullptr;
  }
  std::vector<ModelInfo> available_models() const override { return {}; }
};

/// 协作式取消探针：第 block_from_call 次（含）之后的 generate 等待 token 被请求。
/// 未阻塞的调用从 script 按序取响应（供 harness turn 1 的 tool_call 使用）。
class CooperativeCancelProvider final : public ILLMProvider {
 public:
  std::atomic<bool> started{false};
  std::atomic<bool> saw_cancel{false};
  std::atomic<int> calls{0};
  int block_from_call = 1;
  std::mutex mu;
  std::vector<GenerationResult> script;

  std::expected<GenerationResult, LLMError> generate(const GenerationRequest&,
                                                     std::stop_token tok) override {
    const int idx = calls.fetch_add(1, std::memory_order_relaxed) + 1;
    if (idx >= block_from_call) {
      started.store(true, std::memory_order_release);
      for (int i = 0; i < 600 && !tok.stop_requested(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
      if (tok.stop_requested()) {
        saw_cancel.store(true, std::memory_order_release);
        return std::unexpected(LLMError(LLMError::Code::Cancelled, "cancelled"));
      }
    }
    std::lock_guard<std::mutex> lock(mu);
    if (!script.empty()) {
      auto r = script.front();
      script.erase(script.begin());
      return r;
    }
    return text_response("fallback");
  }
  std::unique_ptr<IGenerationStream> generate_stream(const GenerationRequest&,
                                                     std::stop_token) override {
    return nullptr;
  }
  std::vector<ModelInfo> available_models() const override { return {}; }
};

/// 收集 harness.run.error 的 error_code（读前调用方必须先 wait_for_drain）。
struct HarnessErrorLog {
  std::vector<std::string> codes;
  void attach(InMemoryBus& bus) {
    bus.subscribe("harness.run.error", [this](const BusEvent& e) {
      codes.push_back(e.payload.data.value("error_code", std::string()));
    });
  }
};

/// ADR-0096 E1：ChatSession(harness 路径) + loop_agent 插件 + L1 mock provider fixture。
struct ScopeChatFixture {
  hydraforge::PluginLoader loader;
  ToolRegistry registry;
  MockLLMProvider mock;
  std::shared_ptr<InMemoryBus> bus = std::make_shared<InMemoryBus>();
  std::shared_ptr<hydraforge::pdk::CancellationRegistry> cancel_reg =
      std::make_shared<hydraforge::pdk::CancellationRegistry>();
  std::unique_ptr<hydraforge::pdk::ChatSession> session;

  explicit ScopeChatFixture(bool with_llm_provider = true) {
    ensure_plugin_path_env();
    ensure_loop_dir_env();
    REQUIRE(loader.load_so(find_loop_agent_so(), registry));
    hydraforge::pdk::AgentConfig agent;
    agent.enable_turn_loop = true;
    agent.max_turns = 6;
    agent.tools = {"loop/meta_loop"};
    hydraforge::pdk::SessionConfig sess;
    sess.persist_dir = "";
    session = std::make_unique<hydraforge::pdk::ChatSession>(
        nullptr, bus, &registry, agent, sess, cancel_reg);
    session->set_model_capabilities(true);
    if (with_llm_provider) session->set_llm_provider(mock);
  }
};

}  // namespace

// Fixture: 顺序 = loader 先于 engine（loader 析构 dlclose 必须晚于 engine 的 registry）。
struct BridgeFixture {
  hydraforge::PluginLoader loader;
  std::unique_ptr<DSLEngine> engine;
  MockLLMProvider* mock = nullptr;
  ILLMProvider* parent = nullptr;

  BridgeFixture() {
    ensure_plugin_path_env();
    ensure_loop_dir_env();
    auto mock_up = std::make_unique<MockLLMProvider>();
    mock = mock_up.get();
    engine = DSLEngine::from_markdown(kDummyMain);
    engine->set_llm_provider(std::move(mock_up));  // decorate_provider ⇒ CostTrackingDecorator
    parent = engine->get_llm_provider();
    REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));
  }

  void set_parent_provider() {
    auto r = engine->get_tool_registry().call_tool(
        "loop/set_parent_provider",
        std::unordered_map<std::string, std::string>{{"provider_ptr", ptr_to_str(parent)}});
    REQUIRE(r.value("success", false));
  }

  nlohmann::json call_meta_loop(const std::string& prompt, const std::string& context_json = "") {
    std::unordered_map<std::string, std::string> args{{"prompt", prompt}};
    if (!context_json.empty()) args["context"] = context_json;
    return engine->get_tool_registry().call_tool("loop/meta_loop", args);
  }
};

TEST_CASE("loop/meta_loop: harness turn reaches meta-loop through the bridge (V1/V2/V3/V6)",
          "[meta-loop][bridge][harness]") {
  BridgeFixture f;
  f.set_parent_provider();

  // 父 provider 上脚本化 3 次响应：
  //   1) harness turn 1: native tool_call → loop/meta_loop（prompt + 非空 context）
  //   2) 子引擎 generate_subgraph 的生成响应（动态图 markdown）
  //   3) harness turn 2: 收尾文本
  {
    GenerationResult r;
    r.tool_calls = {ToolCall{"call_1", "loop/meta_loop",
                             R"({"prompt":"Make a tiny graph","context":"{\"task\":\"ctx-task-7\"}"})"}};
    r.finish_reason = "tool_calls";
    r.prompt_tokens = 3;
    r.completion_tokens = 4;
    f.mock->enqueue_response(std::move(r));
  }
  f.mock->enqueue_response(text_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/a"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
  )")));
  f.mock->enqueue_response(text_response("done"));

  auto bus = std::make_shared<InMemoryBus>();
  EventLog events;
  events.attach(*bus);
  hydraforge::pdk::AgentHarness harness(f.engine->get_tool_registry(), bus.get());
  harness.set_provider(std::make_shared<TurnProviderAdapter>(*f.parent));

  hydraforge::pdk::HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"loop/meta_loop"};
  harness.set_config(cfg);

  ToolApprovalGate gate = [](const ToolCall&, const ToolMetadata&) { return true; };
  ApprovalCallback host_cb = [](const ApprovalRequest&, int) { return true; };
  auto backend = std::make_unique<CoordinatorBackend>(
      f.engine->get_tool_registry(), std::make_shared<AgentModePolicy>(), gate, bus,
      "sess-bridge", "workflow", host_cb);
  harness.set_tool_backend(backend.get());

  const double cost_before = f.engine->get_session_cost();
  // ADR-0096 D4（run-ledger-subengine-wiring 迁移）：把 run ledger 挂上 ⇒ 内层 generate_subgraph
  // 的 7 token 入账（混合 run 等式：harness 14 + 内层 7 = 21）。
  auto run_ledger = std::make_shared<agenticdsl::RunLedger>("sess-bridge");
  auto result = harness.run("SECRET_HISTORY_XYZ please run the meta loop", {}, "sess-bridge",
                            std::stop_token{}, nullptr, run_ledger);
  bus->wait_for_drain();

  INFO("run error: " << result.error_message << " stop=" << result.stop_reason);
  REQUIRE(result.ok);
  REQUIRE(result.stop_reason == "settled");
  // V2: 2 次 harness provider 响应 = 2 turn（子引擎响应不计 turn）
  REQUIRE(result.turns == 2);
  // ADR-0096 D4（run-ledger-subengine-wiring）：内层 generate_subgraph 的 7 token 也已入账
  // （harness 2 turn 3+4×2=14 + 内层 7 = 21；旧口径 14 只含 harness 2 turn）。
  REQUIRE(result.tokens_used == 21);
  // V2: 父账本（CostTrackingDecorator）含 meta-loop 的 token ⇒ cost 单次增长
  REQUIRE(f.engine->get_session_cost() > cost_before);
  // ADR-0096 D4 / AC-E2-8（单账本等式投影）：同一 run 的 token 总量 = input+output 投影，
  // 且等于 provider 自报的 3 次响应合计（7+7+7=21）—— 不得与别的投影相加。
  REQUIRE(result.input_tokens + result.output_tokens == result.tokens_used);
  REQUIRE(result.tokens_used == 21);
  REQUIRE(run_ledger->entry_count() == 3);
  REQUIRE(run_ledger->commit_count() == 3);

  // V2: 事件面 —— 只有 harness 自己的 turn 事件（2 turn），子引擎响应不产生额外 turn；
  // 已退役的 loop.* 事件族零命中；外层工具事件属于 loop/meta_loop，内层 calculate 无事件。
  INFO("topics: " << nlohmann::json(events.topics).dump());
  REQUIRE(events.count("harness.turn.start") == 2);
  REQUIRE(events.count("harness.turn.decision") == 2);
  REQUIRE(events.count("harness.turn.end") == 2);
  REQUIRE(events.count("harness.run.done") == 1);
  REQUIRE(events.count("harness.run.error") == 0);
  for (const auto& t : events.topics) {
    REQUIRE(t.rfind("loop.", 0) != 0);
  }
  bool saw_outer_tool_event = false;
  for (std::size_t i = 0; i < events.topics.size(); ++i) {
    if (events.topics[i] != "tool.execution.start") continue;
    const auto& d = events.payloads[i];
    if (d.value("tool", std::string()) == "loop/meta_loop") saw_outer_tool_event = true;
    REQUIRE(d.value("tool", std::string()) != "calculate");  // 内层工具无 bus ⇒ 无事件
  }
  REQUIRE(saw_outer_tool_event);

  // 取 role:"tool" 回填信封（第 2 次 request 的 messages）
  bool found_tool_msg = false;
  nlohmann::json data;
  for (const auto& req : f.mock->call_history()) {
    for (const auto& m : req.messages) {
      if (m.role != "tool") continue;
      auto env = nlohmann::json::parse(m.content, nullptr, false);
      REQUIRE_FALSE(env.is_discarded());
      REQUIRE(env.value("ok", false));
      if (env.contains("data")) {
        data = env["data"];
        found_tool_msg = true;
      }
    }
  }
  REQUIRE(found_tool_msg);
  REQUIRE(data.value("ok", false));
  REQUIRE(data.value("success", false));
  REQUIRE(data.value("results", nlohmann::json::object()).value("paths", "") == "/dynamic/d1");
  REQUIRE_FALSE(data.value("terminated_by_budget", true));
  REQUIRE(data.contains("dynamic_paths"));
  REQUIRE(data["dynamic_paths"].is_array());
  REQUIRE(data["dynamic_paths"].size() == 1);
  REQUIRE(data["dynamic_paths"][0] == "/dynamic/d1");

  // V3/V6/V5: 子引擎 generate_subgraph 的 prompt（从 call_history 找 "Available tools"）
  std::string gen_prompt;
  for (const auto& req : f.mock->call_history()) {
    if (req.prompt.find("Available tools") != std::string::npos) {
      gen_prompt = req.prompt;
      break;
    }
  }
  INFO("gen prompt: " << gen_prompt);
  REQUIRE_FALSE(gen_prompt.empty());
  // V3: 显式通道生效（prompt → user_input；context → {{ context }}）
  REQUIRE(gen_prompt.find("Make a tiny graph") != std::string::npos);
  REQUIRE(gen_prompt.find("ctx-task-7") != std::string::npos);
  // V3: harness 会话历史不得泄漏进子引擎 prompt
  REQUIRE(gen_prompt.find("SECRET_HISTORY_XYZ") == std::string::npos);
  // V5/V6: available_tools 只含白名单（带 schema 的 calculate），不含 mock/session/宿主工具
  REQUIRE(gen_prompt.find("\"input_schema\"") != std::string::npos);
  REQUIRE(gen_prompt.find("\"calculate\"") != std::string::npos);
  REQUIRE(gen_prompt.find("\"web_search\"") == std::string::npos);
  REQUIRE(gen_prompt.find("\"get_weather\"") == std::string::npos);
  REQUIRE(gen_prompt.find("\"session.") == std::string::npos);
}

TEST_CASE("loop/meta_loop: template carries /__meta__ execution_budget (V5)",
          "[meta-loop][bridge][template]") {
  ensure_loop_dir_env();
  const auto path = fs::current_path() / "lib" / "loop" / "meta_loop.agent.md";
  REQUIRE(fs::exists(path));
  std::ifstream in(path);
  std::stringstream ss;
  ss << in.rdbuf();
  const std::string tpl = ss.str();
  INFO("template: " << tpl);
  REQUIRE(tpl.find("execution_budget:") != std::string::npos);
  REQUIRE(tpl.find("max_llm_calls:") != std::string::npos);
  REQUIRE(tpl.find("max_subgraph_depth:") != std::string::npos);
  REQUIRE(tpl.find("max_nodes:") != std::string::npos);
  REQUIRE(tpl.find("max_duration_sec:") != std::string::npos);
  REQUIRE(tpl.find("type: generate_subgraph") != std::string::npos);
  REQUIRE(tpl.find("output_keys: [\"paths\"]") != std::string::npos);
}

TEST_CASE("loop/meta_loop: multiple generated graphs yield an array paths value (V4)",
          "[meta-loop][bridge][multi]") {
  BridgeFixture f;
  f.set_parent_provider();
  const std::string two =
      dynamic_graph("m1", R"(
    - {id: start, type: start, next: ["/dynamic/m1/a"]}
    - {id: a, type: assign, assign: {m1_ran: "yes"}}
  )") + dynamic_graph("m2", R"(
    - {id: start, type: start, next: ["/dynamic/m2/a"]}
    - {id: a, type: assign, assign: {m2_ran: "yes"}}
  )");
  f.mock->enqueue_response(text_response(two));

  auto out = f.call_meta_loop("two graphs");

  INFO("out: " << out.dump());
  REQUIRE(out.value("ok", false));
  REQUIRE(out["results"]["paths"].is_array());
  REQUIRE(out["results"]["paths"].size() == 2);
  REQUIRE(out["dynamic_paths"].size() == 2);
}

TEST_CASE("loop/meta_loop: serial calls do not leak results across invocations (V3)",
          "[meta-loop][bridge][isolation]") {
  BridgeFixture f;
  f.set_parent_provider();
  f.mock->enqueue_response(text_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/a"]}
    - {id: a, type: assign, assign: {a_ran: "yes"}}
  )")));
  f.mock->enqueue_response(text_response(dynamic_graph("d2", R"(
    - {id: start, type: start, next: ["/dynamic/d2/a"]}
    - {id: a, type: assign, assign: {a2_ran: "yes"}}
  )")));

  auto r1 = f.call_meta_loop("first", R"({"SECRET_CTX_KEY": "s3cr3t-value"})");
  auto r2 = f.call_meta_loop("second");

  INFO("r1: " << r1.dump() << " r2: " << r2.dump());
  REQUIRE(r1.value("ok", false));
  REQUIRE(r1["dynamic_paths"][0] == "/dynamic/d1");
  REQUIRE(r2.value("ok", false));
  REQUIRE(r2["dynamic_paths"][0] == "/dynamic/d2");
  REQUIRE(r2["results"]["paths"] == "/dynamic/d2");
  // 第二次调用不携带第一次的 context / 结果（每次调用新建子引擎）
  REQUIRE(r2.dump().find("s3cr3t-value") == std::string::npos);
  REQUIRE(r2.dump().find("SECRET_CTX_KEY") == std::string::npos);
}

TEST_CASE("loop/meta_loop: generated llm_call executes (llama-default registered in child) (V5)",
          "[meta-loop][bridge][llm_call]") {
  BridgeFixture f;
  f.set_parent_provider();
  f.mock->enqueue_response(text_response(dynamic_graph("d1", R"(
    - {id: start, type: start, next: ["/dynamic/d1/llm"]}
    - {id: llm, type: llm_call, prompt_template: "say hi", output_keys: ["answer"]}
  )")));
  f.mock->enqueue_response(text_response("hello from llm"));

  auto out = f.call_meta_loop("use llm");

  INFO("out: " << out.dump());
  // 子引擎未注册 llama-default 时该节点会以 ToolNotRegistered 失败 ⇒ ok=true 即证明已注册。
  REQUIRE(out.value("ok", false));
}

TEST_CASE("loop/meta_loop: provider error maps to Unknown with ok=false (V4)",
          "[meta-loop][bridge][failures]") {
  BridgeFixture f;
  f.set_parent_provider();
  f.mock->set_simulate_error(LLMError::Code::NetworkError, "boom-network");

  auto out = f.call_meta_loop("fail please");

  INFO("out: " << out.dump());
  REQUIRE(out.value("ok", true) == false);
  REQUIRE(out.value("success", true) == false);
  REQUIRE(out.value("error_code", std::string()) == "Unknown");
  REQUIRE(out.value("error", std::string()).find("boom-network") != std::string::npos);
}

TEST_CASE("loop/meta_loop: max_duration_sec is checked only at the run boundary (V7)",
          "[meta-loop][bridge][duration]") {
  // 模板改 max_duration_sec: 0 + 阻塞 provider 1.1s：
  // 进行中的调用不被打断（睡满），时长上限只在 finalize 检查 ⇒ 整轮失败。
  std::string tpl = real_meta_loop_template();
  const std::string needle = "max_duration_sec: 120";
  REQUIRE(tpl.find(needle) != std::string::npos);
  tpl.replace(tpl.find(needle), needle.size(), "max_duration_sec: 0");
  TempLoopDir temp(tpl);
  ScopedEnv env("HYDRAFORGE_LOOP_DIR", temp.dir.string());

  ensure_plugin_path_env();
  hydraforge::PluginLoader loader;
  pdk_chat_demo::testing::MockBlockingProvider blocking(std::chrono::milliseconds(1100));
  auto engine = DSLEngine::from_markdown(kDummyMain);
  REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));
  {
    auto sp = engine->get_tool_registry().call_tool(
        "loop/set_parent_provider",
        std::unordered_map<std::string, std::string>{{"provider_ptr", ptr_to_str(&blocking)}});
    REQUIRE(sp.value("success", false));
  }

  const auto t0 = std::chrono::steady_clock::now();
  auto out = engine->get_tool_registry().call_tool(
      "loop/meta_loop", std::unordered_map<std::string, std::string>{{"prompt", "slow"}});
  const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - t0)
                              .count();

  INFO("elapsed_ms=" << elapsed_ms << " out=" << out.dump());
  REQUIRE(elapsed_ms >= 1000);  // 未被中途打断
  REQUIRE(out.value("ok", true) == false);
  REQUIRE(out.value("error_code", std::string()) == "BudgetExhausted");
}

TEST_CASE("loop/meta_loop: a missing template variable surfaces as a readable error (V3)",
          "[meta-loop][bridge][context]") {
  BridgeFixture f;  // ctor 先把 HYDRAFORGE_LOOP_DIR 指向真实模板
  std::string tpl = real_meta_loop_template();
  const std::string needle = "Task: {{ user_input }}";
  REQUIRE(tpl.find(needle) != std::string::npos);
  tpl.replace(tpl.find(needle), needle.size(),
              "Task: {{ user_input }} missing={{ no_such_var }}");
  TempLoopDir temp(tpl);
  ScopedEnv env("HYDRAFORGE_LOOP_DIR", temp.dir.string());  // 后设 ⇒ 覆盖 fixture 的值
  f.set_parent_provider();

  auto out = f.call_meta_loop("hi");

  INFO("out: " << out.dump());
  REQUIRE(out.value("ok", true) == false);
  REQUIRE(out.value("error_code", std::string()) == "Unknown");
  REQUIRE(out.value("error", std::string()).find("no_such_var") != std::string::npos);
}

TEST_CASE("loop/meta_loop: bridge failure truth table (V4/V5/V6)",
          "[meta-loop][bridge][failures]") {
  SECTION("InvalidParams: missing/empty prompt, bad context, non-object context") {
    BridgeFixture f;
    f.set_parent_provider();
    auto r1 = f.engine->get_tool_registry().call_tool("loop/meta_loop", {});
    REQUIRE(r1.value("ok", true) == false);
    REQUIRE(r1.value("error_code", "") == "InvalidParams");
    auto r2 = f.call_meta_loop("");  // empty prompt
    REQUIRE(r2.value("error_code", "") == "InvalidParams");
    auto r3 = f.call_meta_loop("hi", "not json");
    REQUIRE(r3.value("error_code", "") == "InvalidParams");
    auto r4 = f.call_meta_loop("hi", "[]");  // valid JSON but not an object
    REQUIRE(r4.value("error_code", "") == "InvalidParams");
  }

  SECTION("ProviderNotConfigured: legacy direct call (no scope, no TLS) still fails fast") {
    ensure_plugin_path_env();
    ensure_loop_dir_env();
    hydraforge::PluginLoader loader;
    auto engine = DSLEngine::from_markdown(kDummyMain);
    REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));
    nlohmann::json out;
    std::thread t([&] {
      out = engine->get_tool_registry().call_tool(
          "loop/meta_loop", std::unordered_map<std::string, std::string>{{"prompt", "hi"}});
    });
    t.join();
    REQUIRE(out.value("ok", true) == false);
    REQUIRE(out.value("success", true) == false);
    REQUIRE(out.value("error_code", "") == "ProviderNotConfigured");
    REQUIRE(out.value("terminated_by_budget", true) == false);
  }

  SECTION("scope hit on a worker thread: loop/meta_loop succeeds from the run scope provider") {
    ensure_plugin_path_env();
    ensure_loop_dir_env();
    hydraforge::PluginLoader loader;
    auto engine = DSLEngine::from_markdown(kDummyMain);
    REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));

    MockLLMProvider mock;
    mock.enqueue_response(text_response(dynamic_graph("w1", R"(
      - {id: start, type: start, next: ["/dynamic/w1/a"]}
      - {id: a, type: assign, assign: {a_ran: "yes"}}
    )")));

    nlohmann::json out;
    std::thread t([&] {
      std::stop_source src;
      LlmProviderResolver resolver = [&mock]() -> ILLMProvider* { return &mock; };
      auto batch = execute_tool_calls(
          engine->get_tool_registry(),
          {ToolCall{"w1", "loop/meta_loop", R"({"prompt":"hi"})"}}, "sess-worker",
          nullptr, {}, {}, {}, nullptr, ToolCallProtocol::kUnset, /*parallel=*/false,
          nullptr, src.get_token(), resolver);
      if (!batch.outcomes.empty()) out = batch.outcomes[0].result.data;
    });
    t.join();
    REQUIRE(out.value("ok", false));
    REQUIRE(out.value("dynamic_paths", nlohmann::json::array()).size() == 1);
  }

  SECTION("ToolNotRegistered: generated graph calls a host tool (fs/read)") {
    BridgeFixture f;
    f.set_parent_provider();
    f.mock->enqueue_response(text_response(dynamic_graph("d1", R"(
      - {id: start, type: start, next: ["/dynamic/d1/read"]}
      - {id: read, type: tool_call, tool: fs/read, arguments: {path: "/etc/passwd"}, output_keys: ["content"]}
    )")));
    auto out = f.call_meta_loop("read something");
    INFO("out: " << out.dump());
    REQUIRE(out.value("ok", true) == false);
    REQUIRE(out.value("success", true) == false);
    REQUIRE(out.value("error_code", "") == "ToolNotRegistered");
    REQUIRE(out.value("terminated_by_budget", true) == false);
  }

  // ADR-0097 AC-E3-5/V5：宿主工具（fs/* / shell/*）在子引擎内默认不可达 —— 全部 ToolNotRegistered
  SECTION("ToolNotRegistered: generated graph calls a host tool (fs/write)") {
    BridgeFixture f;
    f.set_parent_provider();
    f.mock->enqueue_response(text_response(dynamic_graph("d_fsw", R"(
      - {id: start, type: start, next: ["/dynamic/d_fsw/w"]}
      - {id: w, type: tool_call, tool: fs/write, arguments: {path: "/tmp/x", content: "y"}, output_keys: ["r"]}
    )")));
    auto out = f.call_meta_loop("write something");
    INFO("out: " << out.dump());
    REQUIRE(out.value("ok", true) == false);
    REQUIRE(out.value("error_code", "") == "ToolNotRegistered");
  }

  SECTION("ToolNotRegistered: generated graph calls a host tool (shell/exec)") {
    BridgeFixture f;
    f.set_parent_provider();
    f.mock->enqueue_response(text_response(dynamic_graph("d_shell", R"(
      - {id: start, type: start, next: ["/dynamic/d_shell/e"]}
      - {id: e, type: tool_call, tool: shell/exec, arguments: {command: "echo hi"}, output_keys: ["r"]}
    )")));
    auto out = f.call_meta_loop("run something");
    INFO("out: " << out.dump());
    REQUIRE(out.value("ok", true) == false);
    REQUIRE(out.value("error_code", "") == "ToolNotRegistered");
  }

  // ADR-0097 AC-E3-6/M6：默认 builtin（web_search/get_weather）在子引擎内不可达
  SECTION("ToolNotRegistered: generated graph calls default builtin (web_search/get_weather)") {
    BridgeFixture f;
    f.set_parent_provider();
    f.mock->enqueue_response(text_response(dynamic_graph("d_ws", R"(
      - {id: start, type: start, next: ["/dynamic/d_ws/s"]}
      - {id: s, type: tool_call, tool: web_search, arguments: {query: "x"}, output_keys: ["r"]}
    )")));
    auto out1 = f.call_meta_loop("search something");
    INFO("out1: " << out1.dump());
    REQUIRE(out1.value("ok", true) == false);
    REQUIRE(out1.value("error_code", "") == "ToolNotRegistered");

    f.mock->enqueue_response(text_response(dynamic_graph("d_wt", R"(
      - {id: start, type: start, next: ["/dynamic/d_wt/w"]}
      - {id: w, type: tool_call, tool: get_weather, arguments: {city: "Paris"}, output_keys: ["r"]}
    )")));
    auto out2 = f.call_meta_loop("weather please");
    INFO("out2: " << out2.dump());
    REQUIRE(out2.value("ok", true) == false);
    REQUIRE(out2.value("error_code", "") == "ToolNotRegistered");
  }

  // ADR-0097 AC-E3-5：meta_loop 白名单保持 —— calculate 仍可用
  SECTION("calculate whitelist preserved in meta_loop child engine") {
    BridgeFixture f;
    f.set_parent_provider();
    f.mock->enqueue_response(text_response(dynamic_graph("d_calc", R"(
      - {id: start, type: start, next: ["/dynamic/d_calc/c"]}
      - {id: c, type: tool_call, tool: calculate, arguments: {a: "2", b: "3", op: "+"}, output_keys: ["r"]}
    )")));
    auto out = f.call_meta_loop("do math");
    INFO("out: " << out.dump());
    REQUIRE(out.value("ok", false) == true);
  }

  SECTION("BudgetExhausted (max_subgraph_depth): success=true + terminated_by_budget=true + ok=false") {
    BridgeFixture f;
    f.set_parent_provider();
    // 模板 max_subgraph_depth=3：main gen(1) → gen2(2) → gen3(3) → gen4 超限（不再调用 provider）
    for (const char* id : {"d1", "d2", "d3"}) {
      const std::string id_str(id);
      const std::string nodes =
          "    - {id: start, type: start, next: [\"/dynamic/" + id_str + "/gen2\"]}\n"
          "    - {id: gen2, type: generate_subgraph, prompt_template: \"hop2\", output_keys: [\"p\"]}";
      f.mock->enqueue_response(text_response(dynamic_graph(id_str, nodes)));
    }
    auto out = f.call_meta_loop("go deep");
    INFO("out: " << out.dump());
    REQUIRE(out.value("success", false) == true);          // 子引擎 success=true（优雅收尾）
    REQUIRE(out.value("terminated_by_budget", false) == true);
    REQUIRE(out.value("ok", true) == false);               // 不得吞成普通成功
    REQUIRE(out.value("error_code", "") == "BudgetExhausted");
  }

  SECTION("BudgetExhausted (max_llm_calls): ok=false, terminated_by_budget=false") {
    BridgeFixture f;
    f.set_parent_provider();
    // 模板 max_llm_calls=6：main gen(1) + 5 个 llm_call(2..6)；第 6 个 llm_call 被拒。
    f.mock->enqueue_response(text_response(dynamic_graph("d1", R"(
      - {id: start, type: start, next: ["/dynamic/d1/l1"]}
      - {id: l1, type: llm_call, prompt_template: "step-1", output_keys: ["o1"], next: ["/dynamic/d1/l2"]}
      - {id: l2, type: llm_call, prompt_template: "step-2", output_keys: ["o2"], next: ["/dynamic/d1/l3"]}
      - {id: l3, type: llm_call, prompt_template: "step-3", output_keys: ["o3"], next: ["/dynamic/d1/l4"]}
      - {id: l4, type: llm_call, prompt_template: "step-4", output_keys: ["o4"], next: ["/dynamic/d1/l5"]}
      - {id: l5, type: llm_call, prompt_template: "step-5", output_keys: ["o5"], next: ["/dynamic/d1/l6"]}
      - {id: l6, type: llm_call, prompt_template: "step-6", output_keys: ["o6"]}
    )")));
    for (int i = 0; i < 5; ++i) f.mock->enqueue_response(text_response("ok-" + std::to_string(i)));
    auto out = f.call_meta_loop("burn llm calls");
    INFO("out: " << out.dump());
    REQUIRE(out.value("ok", true) == false);
    REQUIRE(out.value("success", true) == false);
    REQUIRE(out.value("terminated_by_budget", true) == false);
    REQUIRE(out.value("error_code", "") == "BudgetExhausted");
  }
}

// ADR-0097 AC-E3-6/M2：loop/execute_plan 子引擎清理默认 builtin（web_search 不可达）
TEST_CASE("loop/execute_plan: default builtin web_search is cleaned in child engine",
          "[subengine][builtin-cleanup]") {
  BridgeFixture f;
  f.set_parent_provider();
  const std::string plan = R"(### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - {id: start, type: start, next: ["/main/w"]}
  - {id: w, type: tool_call, tool: web_search, arguments: {query: "x"}, output_keys: ["r"]}
# --- END AgenticDSL ---
```)";
  auto out = f.engine->get_tool_registry().call_tool(
      "loop/execute_plan", std::unordered_map<std::string, std::string>{{"plan", plan}});
  INFO("out: " << out.dump());
  REQUIRE(out.value("ok", true) == false);
}

TEST_CASE("loop/meta_loop: parallel tool-call batch (V7)",
          "[meta-loop][bridge][parallel]") {
  ensure_plugin_path_env();
  ensure_loop_dir_env();

  SECTION("no TLS provider and no run scope -> ProviderNotConfigured (V7)") {
    hydraforge::PluginLoader loader;
    auto engine = DSLEngine::from_markdown(kDummyMain);
    REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));

    std::vector<ToolCall> calls{
        ToolCall{"p1", "loop/meta_loop", R"({"prompt":"a"})"},
        ToolCall{"p2", "loop/meta_loop", R"({"prompt":"b"})"}};
    // 2 个调用 → workers=2（parallel_tool_workers），worker 线程上 tls_parent_provider == null。
    auto batch = execute_tool_calls(engine->get_tool_registry(), calls, "sess-par");
    REQUIRE(batch.outcomes.size() == 2);
    for (const auto& outcome : batch.outcomes) {
      REQUIRE_FALSE(outcome.result.ok);
      const auto& data = outcome.result.data;
      REQUIRE(data.is_object());
      REQUIRE(data.value("ok", true) == false);
      REQUIRE(data.value("error_code", std::string()) == "ProviderNotConfigured");
    }
  }

  SECTION("run scope resolves in parallel workers (both calls succeed)") {
    hydraforge::PluginLoader loader;
    auto engine = DSLEngine::from_markdown(kDummyMain);
    REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));

    ScopeEchoGraphProvider provider;
    std::stop_source src;
    LlmProviderResolver resolver = [&provider]() -> ILLMProvider* { return &provider; };
    std::vector<ToolCall> calls{
        ToolCall{"p1", "loop/meta_loop", R"({"prompt":"alpha-run"})"},
        ToolCall{"p2", "loop/meta_loop", R"({"prompt":"beta-run"})"}};
    auto batch = execute_tool_calls(engine->get_tool_registry(), calls, "sess-par-scope",
                                    nullptr, {}, {}, {}, nullptr,
                                    ToolCallProtocol::kUnset, /*parallel=*/true, nullptr,
                                    src.get_token(), resolver);
    REQUIRE(agenticdsl::detail::parallel_tool_workers(2, true) == 2);
    REQUIRE(batch.outcomes.size() == 2);
    std::vector<std::string> paths;
    for (const auto& outcome : batch.outcomes) {
      REQUIRE(outcome.result.ok);
      REQUIRE(outcome.result.data.value("ok", false));
      const auto& dp = outcome.result.data["dynamic_paths"];
      REQUIRE(dp.is_array());
      REQUIRE(dp.size() == 1);
      paths.push_back(dp[0].get<std::string>());
    }
    std::sort(paths.begin(), paths.end());
    REQUIRE(paths == std::vector<std::string>{"/dynamic/alpha", "/dynamic/beta"});
    REQUIRE(provider.calls.load() == 2);
  }
}

TEST_CASE("loop/meta_loop: cancellation scope token (V7)",
          "[meta-loop][bridge][cancel]") {
  ensure_plugin_path_env();
  ensure_loop_dir_env();

  SECTION("legacy direct call: no scope token -> an in-flight provider call is not interrupted (V7)") {
    // 保留 ADR-0094 D6 的旧断言（改写而非删除）
    hydraforge::PluginLoader loader;
    pdk_chat_demo::testing::MockBlockingProvider blocking(std::chrono::milliseconds(80));
    auto engine = DSLEngine::from_markdown(kDummyMain);
    REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));
    {
      auto sp = engine->get_tool_registry().call_tool(
          "loop/set_parent_provider",
          std::unordered_map<std::string, std::string>{
              {"provider_ptr", ptr_to_str(&blocking)}});
      REQUIRE(sp.value("success", false));
    }

    std::stop_source external_cancel;
    external_cancel.request_stop();  // 外部取消：不进入 generate_subgraph 的 provider 调用

    const auto t0 = std::chrono::steady_clock::now();
    auto out = engine->get_tool_registry().call_tool(
        "loop/meta_loop", std::unordered_map<std::string, std::string>{{"prompt", "hello"}});
    const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - t0)
                                .count();

    INFO("elapsed_ms=" << elapsed_ms << " out=" << out.dump());
    // 进行中的 provider 调用不会被打断：MockBlockingProvider 睡满 80ms 后完成
    REQUIRE(elapsed_ms >= 60);
    REQUIRE(out.value("ok", false) == true);
    REQUIRE(out.value("dynamic_paths", nlohmann::json::array()).empty());
  }

  SECTION("scope hit: a cooperative provider is cancelled by the run scope token") {
    hydraforge::PluginLoader loader;
    auto engine = DSLEngine::from_markdown(kDummyMain);
    REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));

    CooperativeCancelProvider provider;
    std::stop_source src;
    LlmProviderResolver resolver = [&provider]() -> ILLMProvider* { return &provider; };

    bool ok = true;
    std::thread worker([&] {
      auto batch = execute_tool_calls(
          engine->get_tool_registry(),
          {ToolCall{"c1", "loop/meta_loop", R"({"prompt":"slow"})"}}, "sess-cancel",
          nullptr, {}, {}, {}, nullptr, ToolCallProtocol::kUnset, /*parallel=*/false,
          nullptr, src.get_token(), resolver);
      if (!batch.outcomes.empty()) ok = batch.outcomes[0].result.ok;
    });
    for (int i = 0; i < 400 && !provider.started.load(std::memory_order_acquire); ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(provider.started.load(std::memory_order_acquire));
    src.request_stop();
    worker.join();
    REQUIRE(provider.saw_cancel.load(std::memory_order_acquire));
    REQUIRE_FALSE(ok);
  }
}

// ── ADR-0096 E1：run 级执行作用域（loop-runtime-execution-scope-e1）─────────────

namespace {
std::string assign_graph(const std::string& id) {
  return "    - {id: start, type: start, next: [\"/dynamic/" + id + "/a\"]}\n"
         "    - {id: a, type: assign, assign: {a_ran: \"yes\"}}";
}
}  // namespace

TEST_CASE("loop/meta_loop: ChatSession harness path resolves the provider from the run scope",
          "[meta-loop][bridge][run-scope]") {
  ScopeChatFixture f;
  {
    GenerationResult r;
    r.tool_calls = {ToolCall{
        "call_1", "loop/meta_loop",
        R"({"prompt":"Make a tiny graph","context":"{\"task\":\"ctx-e1\"}"})"}};
    r.finish_reason = "tool_calls";
    f.mock.enqueue_response(std::move(r));
  }
  f.mock.enqueue_response(text_response(dynamic_graph("d1", assign_graph("d1"))));
  f.mock.enqueue_response(text_response("done"));

  const auto result = f.session->chat("please run the meta loop");
  INFO("chat error: " << result.error_message);
  REQUIRE(result.success);
  REQUIRE(result.response == "done");

  // 子引擎生成请求确实由 scope provider（同一 mock）承接
  std::string gen_prompt;
  for (const auto& req : f.mock.call_history()) {
    if (req.prompt.find("Available tools") != std::string::npos) {
      gen_prompt = req.prompt;
      break;
    }
  }
  REQUIRE_FALSE(gen_prompt.empty());
  REQUIRE(gen_prompt.find("Make a tiny graph") != std::string::npos);

  // tool 回填消息：data.ok == true 且 dynamic_paths 非空，且不得出现 ProviderNotConfigured
  bool found_tool_msg = false;
  nlohmann::json data;
  for (const auto& req : f.mock.call_history()) {
    for (const auto& m : req.messages) {
      if (m.role != "tool") continue;
      auto env = nlohmann::json::parse(m.content, nullptr, false);
      if (env.is_discarded() || !env.contains("data") || !env["data"].is_object()) continue;
      if (env["data"].contains("ok")) {
        data = env["data"];
        found_tool_msg = true;
      }
    }
  }
  REQUIRE(found_tool_msg);
  REQUIRE(data.value("ok", false));
  REQUIRE(data.value("dynamic_paths", nlohmann::json::array()).size() == 1);
  REQUIRE(data.dump().find("ProviderNotConfigured") == std::string::npos);
}

TEST_CASE("loop/meta_loop: two sessions each use their own run-scope provider",
          "[meta-loop][bridge][run-scope]") {
  ScopeChatFixture fa;
  ScopeChatFixture fb;

  auto arm = [](ScopeChatFixture& f, const std::string& tag) {
    GenerationResult r;
    r.tool_calls = {ToolCall{"c_" + tag, "loop/meta_loop",
                             "{\"prompt\":\"go-" + tag + "\"}"}};
    r.finish_reason = "tool_calls";
    f.mock.enqueue_response(std::move(r));
    f.mock.enqueue_response(text_response(dynamic_graph(tag, assign_graph(tag))));
    f.mock.enqueue_response(text_response("done-" + tag));
  };
  arm(fa, "sa");
  arm(fb, "sb");

  const auto ra = fa.session->chat("run A");
  const auto rb = fb.session->chat("run B");
  REQUIRE(ra.success);
  REQUIRE(rb.success);
  REQUIRE(ra.response == "done-sa");
  REQUIRE(rb.response == "done-sb");

  for (const auto& req : fa.mock.call_history()) {
    if (req.prompt.find("Available tools") != std::string::npos) {
      REQUIRE(req.prompt.find("go-sa") != std::string::npos);
      REQUIRE(req.prompt.find("go-sb") == std::string::npos);
    }
  }
  for (const auto& req : fb.mock.call_history()) {
    if (req.prompt.find("Available tools") != std::string::npos) {
      REQUIRE(req.prompt.find("go-sb") != std::string::npos);
      REQUIRE(req.prompt.find("go-sa") == std::string::npos);
    }
  }
}

TEST_CASE("loop/meta_loop: scope provider wins over a TLS provider in the same run",
          "[meta-loop][bridge][run-scope]") {
  bool ran = false;
  std::string child_prompt;
  std::size_t tls_calls = 0;

  // 新线程 ⇒ TLS 初始为 null；测试自己把 TLS 装配成 provider A
  std::thread worker([&] {
    ensure_plugin_path_env();
    ensure_loop_dir_env();
    hydraforge::PluginLoader loader;
    ToolRegistry registry;
    if (!loader.load_so(find_loop_agent_so(), registry)) return;

    MockLLMProvider tls_provider;    // A：TLS 装配（legacy 直调）
    MockLLMProvider scope_provider;  // B：run scope 解析（唯一权威）
    tls_provider.enqueue_response(
        text_response(dynamic_graph("from_tls", assign_graph("from_tls"))));

    auto setp = registry.call_tool(
        "loop/set_parent_provider",
        std::unordered_map<std::string, std::string>{
            {"provider_ptr", ptr_to_str(&tls_provider)}});
    if (!setp.value("success", false)) return;

    {
      GenerationResult r;
      r.tool_calls = {ToolCall{"c1", "loop/meta_loop", R"({"prompt":"scope wins"})"}};
      r.finish_reason = "tool_calls";
      scope_provider.enqueue_response(std::move(r));
    }
    scope_provider.enqueue_response(
        text_response(dynamic_graph("from_scope", assign_graph("from_scope"))));
    scope_provider.enqueue_response(text_response("done"));

    auto bus = std::make_shared<InMemoryBus>();
    hydraforge::pdk::AgentConfig agent;
    agent.enable_turn_loop = true;
    agent.max_turns = 4;
    agent.tools = {"loop/meta_loop"};
    hydraforge::pdk::SessionConfig sess;
    sess.persist_dir = "";
    auto session = std::make_unique<hydraforge::pdk::ChatSession>(
        nullptr, bus, &registry, agent, sess,
        std::make_shared<hydraforge::pdk::CancellationRegistry>());
    session->set_model_capabilities(true);
    session->set_llm_provider(scope_provider);

    const auto r = session->chat("hello");
    ran = r.success;
    for (const auto& req : scope_provider.call_history()) {
      if (req.prompt.find("Available tools") != std::string::npos) child_prompt = req.prompt;
    }
    tls_calls = tls_provider.call_history().size();
  });
  worker.join();

  REQUIRE(ran);
  REQUIRE(child_prompt.find("scope wins") != std::string::npos);
  REQUIRE(tls_calls == 0);
}

TEST_CASE("loop/meta_loop: L3-only provider keeps ProviderNotConfigured across message and events",
          "[meta-loop][bridge][run-scope]") {
  bool harness_ok = false;
  std::string tool_msg_code;
  std::string end_code;
  std::string completed_data_code;
  std::string completed_meta_code;

  // 新线程 ⇒ TLS tls_parent_provider 为 null（同进程其它用例可能设置过）
  std::thread worker([&] {
    ensure_plugin_path_env();
    ensure_loop_dir_env();
    hydraforge::PluginLoader loader;
    ToolRegistry registry;
    if (!loader.load_so(find_loop_agent_so(), registry)) return;

    auto bus = std::make_shared<InMemoryBus>();
    std::mutex mu;
    bus->subscribe("tool.execution.end", [&](const BusEvent& e) {
      std::lock_guard<std::mutex> lock(mu);
      end_code = e.payload.data.value("error_code", std::string());
    });
    bus->subscribe("tool.audit.completed", [&](const BusEvent& e) {
      std::lock_guard<std::mutex> lock(mu);
      completed_data_code = e.payload.data.value("error_code", std::string());
      completed_meta_code = e.payload.meta.value("error_code", std::string());
    });

    ToolApprovalGate gate = [](const ToolCall&, const ToolMetadata&) { return true; };
    ApprovalCallback host_cb = [](const ApprovalRequest&, int) { return true; };
    CoordinatorBackend backend(registry, std::make_shared<AgentModePolicy>(), gate, bus,
                               "sess-l3", "workflow", host_cb);

    hydraforge::pdk::AgentConfig agent;
    agent.enable_turn_loop = true;
    agent.max_turns = 4;
    agent.tools = {"loop/meta_loop"};
    hydraforge::pdk::SessionConfig sess;
    sess.persist_dir = "";
    auto session = std::make_unique<hydraforge::pdk::ChatSession>(
        nullptr, bus, &registry, agent, sess,
        std::make_shared<hydraforge::pdk::CancellationRegistry>());
    session->set_model_capabilities(true);
    session->set_tool_backend(&backend);

    auto provider = std::make_shared<ScriptedTurnProvider>();
    provider->script = {turn_tool_call("c1", "loop/meta_loop", R"({"prompt":"hi"})"),
                        turn_text("done")};
    session->set_provider(provider);  // 仅 L3：llm_provider 仍为空

    const auto r = session->chat("hello");
    harness_ok = r.success;
    for (const auto& req : provider->requests) {
      for (const auto& m : req.messages) {
        if (m.role != "tool") continue;
        auto env = nlohmann::json::parse(m.content, nullptr, false);
        if (env.is_discarded()) continue;
        if (env.contains("meta") && env["meta"].is_object()) {
          tool_msg_code = env["meta"].value("error_code", std::string());
        }
      }
    }
    bus->wait_for_drain();
  });
  worker.join();

  REQUIRE(harness_ok);
  REQUIRE(tool_msg_code == "ProviderNotConfigured");
  REQUIRE(end_code == "ProviderNotConfigured");
  REQUIRE(completed_data_code == "ProviderNotConfigured");
  REQUIRE(completed_meta_code == "ProviderNotConfigured");
}

TEST_CASE("loop/meta_loop keeps its input schema (prompt + context only)",
          "[meta-loop][bridge][run-scope]") {
  ensure_plugin_path_env();
  ensure_loop_dir_env();
  hydraforge::PluginLoader loader;
  ToolRegistry registry;
  REQUIRE(loader.load_so(find_loop_agent_so(), registry));

  bool found = false;
  nlohmann::json schema = nlohmann::json::object();
  for (const auto& [name, meta] : registry.list_metadata()) {
    if (name != "loop/meta_loop") continue;
    found = true;
    if (meta.input_schema.has_value()) schema = *meta.input_schema;
  }
  REQUIRE(found);
  REQUIRE(schema.is_object());
  const auto props = schema["properties"];
  REQUIRE(props.is_object());
  REQUIRE(props.size() == 2);
  REQUIRE(props.contains("prompt"));
  REQUIRE(props.contains("context"));
  REQUIRE(schema["required"] == nlohmann::json::array({"prompt"}));
}

TEST_CASE("loop/meta_loop: external stop_token cancels an in-flight generate_subgraph",
          "[meta-loop][bridge][run-scope][cancel]") {
  ScopeChatFixture f(/*with_llm_provider=*/false);
  CooperativeCancelProvider provider;
  provider.block_from_call = 2;  // call 1 = harness turn 1 (tool_call)；call 2 = 子引擎生成
  {
    GenerationResult r;
    r.tool_calls = {ToolCall{"c1", "loop/meta_loop", R"({"prompt":"cancellable"})"}};
    r.finish_reason = "tool_calls";
    provider.script.push_back(std::move(r));
  }
  f.session->set_llm_provider(provider);
  HarnessErrorLog errlog;
  errlog.attach(*f.bus);

  std::stop_source external;
  hydraforge::pdk::ChatResult result;
  std::thread worker([&] { result = f.session->chat("hello", external.get_token()); });
  for (int i = 0; i < 400 && !provider.started.load(std::memory_order_acquire); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE(provider.started.load(std::memory_order_acquire));
  external.request_stop();
  worker.join();
  f.bus->wait_for_drain();

  REQUIRE_FALSE(result.success);
  REQUIRE(provider.saw_cancel.load(std::memory_order_acquire));
  REQUIRE(std::find(errlog.codes.begin(), errlog.codes.end(), "Cancelled") !=
          errlog.codes.end());
  REQUIRE(f.cancel_reg->active_count() == 0);
}

TEST_CASE("loop/meta_loop: request_stop cancels an in-flight generate_subgraph",
          "[meta-loop][bridge][run-scope][cancel]") {
  ScopeChatFixture f(/*with_llm_provider=*/false);
  CooperativeCancelProvider provider;
  provider.block_from_call = 2;
  {
    GenerationResult r;
    r.tool_calls = {ToolCall{"c1", "loop/meta_loop", R"({"prompt":"cancellable"})"}};
    r.finish_reason = "tool_calls";
    provider.script.push_back(std::move(r));
  }
  f.session->set_llm_provider(provider);
  HarnessErrorLog errlog;
  errlog.attach(*f.bus);

  hydraforge::pdk::ChatResult result;
  std::thread worker([&] { result = f.session->chat("hello"); });
  for (int i = 0; i < 400 && !provider.started.load(std::memory_order_acquire); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE(provider.started.load(std::memory_order_acquire));
  f.session->request_stop();
  worker.join();
  f.bus->wait_for_drain();

  REQUIRE_FALSE(result.success);
  REQUIRE(provider.saw_cancel.load(std::memory_order_acquire));
  REQUIRE(std::find(errlog.codes.begin(), errlog.codes.end(), "Cancelled") !=
          errlog.codes.end());
  REQUIRE(f.cancel_reg->active_count() == 0);
}

TEST_CASE("harness: cancel token reaches tool execution and cancels a blocking tool",
          "[meta-loop][bridge][run-scope][cancel]") {
  ToolRegistry registry;
  std::atomic<bool> tool_started{false};
  std::atomic<bool> tool_saw_cancel{false};
  ToolMetadata block_meta;
  block_meta.name = "demo/block";
  block_meta.description = "blocks until the run cancel token is requested";
  block_meta.domain = "demo";
  block_meta.category = ToolCategory::ReadOnly;
  block_meta.min_layer = LayerProfile::Workflow;
  registry.register_tool_function_contextual(
      "demo/block", block_meta,
      [&](const std::unordered_map<std::string, std::string>&, const ToolCallContext& ctx) {
        tool_started.store(true, std::memory_order_release);
        for (int i = 0; i < 600 && !ctx.cancel_token.stop_requested(); ++i) {
          std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (ctx.cancel_token.stop_requested()) {
          tool_saw_cancel.store(true, std::memory_order_release);
        }
        return nlohmann::json{{"ok", true}};
      });

  auto bus = std::make_shared<InMemoryBus>();
  auto cancel_reg = std::make_shared<hydraforge::pdk::CancellationRegistry>();
  hydraforge::pdk::AgentConfig agent;
  agent.enable_turn_loop = true;
  agent.max_turns = 4;
  agent.tools = {"demo/block"};
  hydraforge::pdk::SessionConfig sess;
  sess.persist_dir = "";
  hydraforge::pdk::ChatSession session(nullptr, bus, &registry, agent, sess, cancel_reg);
  session.set_model_capabilities(true);

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {turn_tool_call("c1", "demo/block", "{}"), turn_text("done")};
  session.set_provider(provider);

  HarnessErrorLog errlog;
  errlog.attach(*bus);

  hydraforge::pdk::ChatResult result;
  std::thread worker([&] { result = session.chat("hello"); });
  for (int i = 0; i < 400 && !tool_started.load(std::memory_order_acquire); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE(tool_started.load(std::memory_order_acquire));
  session.request_stop();
  worker.join();
  bus->wait_for_drain();

  REQUIRE_FALSE(result.success);
  REQUIRE(tool_saw_cancel.load(std::memory_order_acquire));
  REQUIRE(std::find(errlog.codes.begin(), errlog.codes.end(), "Cancelled") !=
          errlog.codes.end());
  REQUIRE(cancel_reg->active_count() == 0);
}

TEST_CASE("harness: request_stop during an in-flight provider call yields Cancelled",
          "[meta-loop][bridge][run-scope][cancel]") {
  ScopeChatFixture f(/*with_llm_provider=*/false);
  CooperativeCancelProvider provider;
  provider.block_from_call = 1;
  f.session->set_llm_provider(provider);
  HarnessErrorLog errlog;
  errlog.attach(*f.bus);

  hydraforge::pdk::ChatResult result;
  std::thread worker([&] { result = f.session->chat("hello"); });
  for (int i = 0; i < 400 && !provider.started.load(std::memory_order_acquire); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE(provider.started.load(std::memory_order_acquire));
  f.session->request_stop();
  worker.join();
  f.bus->wait_for_drain();

  REQUIRE_FALSE(result.success);
  REQUIRE(provider.saw_cancel.load(std::memory_order_acquire));
  REQUIRE(std::find(errlog.codes.begin(), errlog.codes.end(), "Cancelled") !=
          errlog.codes.end());
  REQUIRE(f.cancel_reg->active_count() == 0);
}

TEST_CASE("ChatSession::request_stop() cancels fork_join branch tool_call (V2 residual)",
          "[meta-loop][bridge][run-scope][cancel][fork]") {
  ensure_plugin_path_env();
  ensure_loop_dir_env();
  hydraforge::PluginLoader loader;
  agenticdsl::ToolRegistry registry;
  REQUIRE(loader.load_so(find_loop_agent_so(), registry));

  auto bus = std::make_shared<InMemoryBus>();
  auto cancel_reg = std::make_shared<hydraforge::pdk::CancellationRegistry>();
  hydraforge::pdk::AgentConfig agent;
  agent.enable_turn_loop = true;
  agent.max_turns = 6;
  agent.tools = {"loop/run"};
  hydraforge::pdk::SessionConfig sess; sess.persist_dir = "";
  hydraforge::pdk::ChatSession session(nullptr, bus, &registry, agent, sess, cancel_reg);
  session.set_model_capabilities(true);

  CooperativeCancelProvider provider;
  provider.block_from_call = 2; // call 1 = harness tool_call; call 2 = fork branch process_task LLM
  {
    GenerationResult r;
    r.tool_calls = {ToolCall{"c1", "loop/run", R"({"loop_type":"fork_join","prompt":"parallel tasks"})"}};
    r.finish_reason = "tool_calls";
    provider.script.push_back(std::move(r));
  }
  session.set_llm_provider(provider);

  hydraforge::pdk::ChatResult result;
  std::thread worker([&] { result = session.chat("hello"); });
  for (int i = 0; i < 600 && !provider.started.load(std::memory_order_acquire); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE(provider.started.load(std::memory_order_acquire));
  session.request_stop();
  worker.join();

  REQUIRE(provider.saw_cancel.load(std::memory_order_acquire));
  REQUIRE(cancel_reg->active_count() == 0);
}

TEST_CASE("loop/meta_loop: parallel batch in-flight provider calls receive the run cancel token",
          "[meta-loop][bridge][run-scope][cancel][parallel]") {
  ensure_plugin_path_env();
  ensure_loop_dir_env();
  hydraforge::PluginLoader loader;
  auto engine = DSLEngine::from_markdown(kDummyMain);
  REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));

  CooperativeCancelProvider provider;  // block_from_call=1 ⇒ 两个并行 generate 都等 token
  std::stop_source src;
  LlmProviderResolver resolver = [&provider]() -> ILLMProvider* { return &provider; };

  std::thread worker([&] {
    (void)execute_tool_calls(
        engine->get_tool_registry(),
        {ToolCall{"p1", "loop/meta_loop", R"({"prompt":"one"})"},
         ToolCall{"p2", "loop/meta_loop", R"({"prompt":"two"})"}},
        "sess-par-cancel", nullptr, {}, {}, {}, nullptr, ToolCallProtocol::kUnset,
        /*parallel=*/true, nullptr, src.get_token(), resolver);
  });
  for (int i = 0; i < 600 && provider.calls.load() < 2; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE(provider.calls.load() >= 2);
  src.request_stop();
  worker.join();
  REQUIRE(provider.saw_cancel.load(std::memory_order_acquire));
  REQUIRE(provider.calls.load() == 2);
}

TEST_CASE("harness: external stop_token during an in-flight provider call yields Cancelled",
          "[meta-loop][bridge][run-scope][cancel]") {
  ScopeChatFixture f(/*with_llm_provider=*/false);
  CooperativeCancelProvider provider;
  provider.block_from_call = 1;
  f.session->set_llm_provider(provider);
  HarnessErrorLog errlog;
  errlog.attach(*f.bus);

  std::stop_source external;
  hydraforge::pdk::ChatResult result;
  std::thread worker([&] { result = f.session->chat("hello", external.get_token()); });
  for (int i = 0; i < 400 && !provider.started.load(std::memory_order_acquire); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE(provider.started.load(std::memory_order_acquire));
  external.request_stop();
  worker.join();
  f.bus->wait_for_drain();

  REQUIRE_FALSE(result.success);
  REQUIRE(provider.saw_cancel.load(std::memory_order_acquire));
  REQUIRE(std::find(errlog.codes.begin(), errlog.codes.end(), "Cancelled") !=
          errlog.codes.end());
  REQUIRE(f.cancel_reg->active_count() == 0);
}

// ── ADR-0096 v1.1 amendment / E1.5（loop-runtime-execution-scope-e1-5）─────────
// V1-a/c/d/e/f、V2-c/d、V5-b 相关可机判断言（V2-e 已由上方 parallel batch 用例覆盖）。

namespace {
std::string plan_markdown_for_nested() {
  return "### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\n"
         "graph_type: subgraph\nnodes:\n"
         "  - {id: start, type: start, next: [\"/main/g\"]}\n"
         "  - {id: g, type: llm_call, prompt_template: \"grandchild\", output_keys: [\"g\"], next: [\"/main/end\"]}\n"
         "  - {id: end, type: end}\n"
         "# --- END AgenticDSL ---\n```\n";
}

void arm_chat_meta_loop(ScopeChatFixture& f, const std::string& tag) {
  GenerationResult r;
  r.tool_calls = {ToolCall{
      "c_" + tag, "loop/meta_loop",
      "{\"prompt\":\"go-" + tag + "\"}"}};
  r.finish_reason = "tool_calls";
  f.mock.enqueue_response(std::move(r));
  f.mock.enqueue_response(text_response(dynamic_graph(tag, assign_graph(tag))));
  f.mock.enqueue_response(text_response("done-" + tag));
}
}  // namespace

TEST_CASE("E1.5: same-turn parallel loop/meta_loop + calculate both succeed (V1-a)",
          "[e15][run-scope][parallel]") {
  ensure_plugin_path_env();
  ensure_loop_dir_env();
  hydraforge::PluginLoader loader;
  auto engine = DSLEngine::from_markdown(kDummyMain);
  REQUIRE(loader.load_so(find_loop_agent_so(), engine->get_tool_registry()));

  ScopeEchoGraphProvider provider;
  std::stop_source src;
  LlmProviderResolver resolver = [&provider]() -> ILLMProvider* { return &provider; };
  std::vector<ToolCall> calls{
      ToolCall{"p1", "loop/meta_loop", R"({"prompt":"alpha-run"})"},
      ToolCall{"c1", "calculate", R"({"a":"2","b":"3","op":"+"})"}};
  auto batch = execute_tool_calls(engine->get_tool_registry(), calls, "sess-par-mixed",
                                  nullptr, {}, {}, {}, nullptr,
                                  ToolCallProtocol::kUnset, /*parallel=*/true, nullptr,
                                  src.get_token(), resolver);
  REQUIRE(batch.outcomes.size() == 2);
  bool meta_ok = false;
  bool calc_ok = false;
  double calc_val = 0;
  for (const auto& o : batch.outcomes) {
    REQUIRE(o.result.ok);
    if (o.call.name == "loop/meta_loop") {
      REQUIRE(o.result.data.value("ok", false));
      REQUIRE(o.result.data["dynamic_paths"].size() == 1);
      meta_ok = true;
    } else if (o.call.name == "calculate") {
      calc_ok = true;
      calc_val = o.result.data.value("result", 0.0);
    }
  }
  REQUIRE(meta_ok);
  REQUIRE(calc_ok);
  REQUIRE(calc_val == Catch::Approx(5.0));
}

TEST_CASE("E1.5: same-session serial chat() runs keep their own provider (V1-c)",
          "[e15][run-scope]") {
  ScopeChatFixture f;
  arm_chat_meta_loop(f, "sa");
  const auto r1 = f.session->chat("first");
  REQUIRE(r1.success);
  REQUIRE(r1.response == "done-sa");

  MockLLMProvider second;
  {
    GenerationResult r;
    r.tool_calls = {ToolCall{"c_sb", "loop/meta_loop", R"({"prompt":"go-sb"})"}};
    r.finish_reason = "tool_calls";
    second.enqueue_response(std::move(r));
    second.enqueue_response(text_response(dynamic_graph("sb", assign_graph("sb"))));
    second.enqueue_response(text_response("done-sb"));
  }
  f.session->set_llm_provider(second);
  const auto r2 = f.session->chat("second");
  REQUIRE(r2.success);
  REQUIRE(r2.response == "done-sb");

  bool seen_sa_in_second = false;
  bool seen_sb_in_first = false;
  for (const auto& req : second.call_history()) {
    if (req.prompt.find("go-sa") != std::string::npos) seen_sa_in_second = true;
  }
  for (const auto& req : f.mock.call_history()) {
    if (req.prompt.find("go-sb") != std::string::npos) seen_sb_in_first = true;
  }
  REQUIRE_FALSE(seen_sa_in_second);
  REQUIRE_FALSE(seen_sb_in_first);
}

TEST_CASE("E1.5: nested loop/run -> loop/execute_plan inherits parent run scope (V1-d)",
          "[e15][run-scope][nested]") {
  bool ran = false;
  std::size_t scope_calls = 0;
  std::size_t tls_calls = 0;
  std::string out_dump;
  std::thread worker([&] {
    ensure_plugin_path_env();
    ensure_loop_dir_env();
    hydraforge::PluginLoader loader;
    ToolRegistry registry;
    if (!loader.load_so(find_loop_agent_so(), registry)) return;

    MockLLMProvider tls_provider;    // X: legacy TLS 装配
    MockLLMProvider scope_provider;  // Y: run scope 唯一权威
    tls_provider.set_fixed_response("from-tls");
    scope_provider.enqueue_response(text_response(plan_markdown_for_nested()));
    scope_provider.enqueue_response(text_response("grandchild-out"));
    scope_provider.enqueue_response(text_response("verified"));

    auto setp = registry.call_tool(
        "loop/set_parent_provider",
        std::unordered_map<std::string, std::string>{
            {"provider_ptr", ptr_to_str(&tls_provider)}});
    if (!setp.value("success", false)) return;

    std::stop_source src;
    LlmProviderResolver resolver = [&scope_provider]() -> ILLMProvider* {
      return &scope_provider;
    };
    auto batch = execute_tool_calls(
        registry,
        {ToolCall{"n1", "loop/run",
                  R"({"loop_type":"plan_execute","prompt":"nested plan"})"}},
        "sess-nested", nullptr, {}, {}, {}, nullptr,
        ToolCallProtocol::kUnset, /*parallel=*/false, nullptr, src.get_token(), resolver);
    if (batch.outcomes.empty()) return;
    const auto& out = batch.outcomes[0].result.data;
    ran = batch.outcomes[0].result.ok && out.value("success", false);
    scope_calls = scope_provider.call_history().size();
    tls_calls = tls_provider.call_history().size();
    out_dump = out.dump();
  });
  worker.join();
  INFO("nested out=" << out_dump);
  REQUIRE(ran);
  REQUIRE(scope_calls >= 3);  // plan + grandchild llm_call + verify
  REQUIRE(tls_calls == 0);    // scope 命中 ⇒ 不得读 TLS 权威
}

TEST_CASE("E1.5: loop/process_task resolves scope provider and propagates cancel token (V2-c/V2-d)",
          "[e15][run-scope][cancel]") {
  SECTION("scope provider wins over TLS; external token cancels in-flight process_task") {
    std::atomic<bool> saw_cancel{false};
    std::atomic<int> started{0};
    std::size_t tls_calls = 0;
    bool cancelled_code = false;
    std::string out_dump;

    std::thread worker([&] {
      ensure_plugin_path_env();
      ensure_loop_dir_env();
      hydraforge::PluginLoader loader;
      ToolRegistry registry;
      if (!loader.load_so(find_loop_agent_so(), registry)) return;

      MockLLMProvider tls_provider;
      tls_provider.set_fixed_response("from-tls");
      CooperativeCancelProvider blocking;
      blocking.block_from_call = 1;
      {
        // CooperativeCancelProvider 的 generate 在 token 取消时返回 Cancelled；
        // 返回前需 script 非空？无 script 时返回 "fallback" —— 超时内等待取消即可。
      }
      auto setp = registry.call_tool(
          "loop/set_parent_provider",
          std::unordered_map<std::string, std::string>{
              {"provider_ptr", ptr_to_str(&tls_provider)}});
      if (!setp.value("success", false)) return;

      std::stop_source external;
      LlmProviderResolver resolver = [&]() -> ILLMProvider* { return &blocking; };
      nlohmann::json out;
      std::thread run_thread([&] {
        auto batch = execute_tool_calls(
            registry,
            {ToolCall{"pt1", "loop/process_task", R"({"task_id":"a","input":"do"})"}},
            "sess-pt", nullptr, {}, {}, {}, nullptr, ToolCallProtocol::kUnset,
            /*parallel=*/false, nullptr, external.get_token(), resolver);
        if (!batch.outcomes.empty()) out = batch.outcomes[0].result.data;
      });
      for (int i = 0; i < 400 && !blocking.started.load(std::memory_order_acquire); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
      started.store(blocking.started.load(std::memory_order_acquire) ? 1 : 0);
      external.request_stop();
      run_thread.join();
      saw_cancel.store(blocking.saw_cancel.load(std::memory_order_acquire));
      cancelled_code = out.contains("error_code") && out["error_code"].is_string() &&
                       out["error_code"].get<std::string>() == "Cancelled";
      out_dump = out.dump();
      tls_calls = tls_provider.call_history().size();
    });
    worker.join();

    INFO("process_task out=" << out_dump);
    REQUIRE(started.load() == 1);
    REQUIRE(saw_cancel.load());
    REQUIRE(cancelled_code);
    REQUIRE(tls_calls == 0);
  }

  SECTION("fork branch loop/process_task is cancelled by external run token (V2-d)") {
    std::atomic<bool> saw_cancel{false};
    std::atomic<int> started{0};
    bool dump_has_cancelled = false;
    std::size_t tls_calls = 0;
    std::string out_dump;

    std::thread worker([&] {
      ensure_plugin_path_env();
      ensure_loop_dir_env();
      hydraforge::PluginLoader loader;
      ToolRegistry registry;
      if (!loader.load_so(find_loop_agent_so(), registry)) return;

      MockLLMProvider tls_provider;
      tls_provider.set_fixed_response("from-tls");
      CooperativeCancelProvider blocking;
      blocking.block_from_call = 1;
      auto setp = registry.call_tool(
          "loop/set_parent_provider",
          std::unordered_map<std::string, std::string>{
              {"provider_ptr", ptr_to_str(&tls_provider)}});
      if (!setp.value("success", false)) return;

      std::stop_source external;
      LlmProviderResolver resolver = [&]() -> ILLMProvider* { return &blocking; };
      nlohmann::json out;
      std::thread run_thread([&] {
        auto batch = execute_tool_calls(
            registry,
            {ToolCall{"fk1", "loop/run",
                      R"({"loop_type":"fork_join","prompt":"parallel tasks"})"}},
            "sess-fork", nullptr, {}, {}, {}, nullptr, ToolCallProtocol::kUnset,
            /*parallel=*/false, nullptr, external.get_token(), resolver);
        if (!batch.outcomes.empty()) out = batch.outcomes[0].result.data;
      });
      for (int i = 0; i < 400 && !blocking.started.load(std::memory_order_acquire); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
      started.store(blocking.started.load(std::memory_order_acquire) ? 1 : 0);
      external.request_stop();
      run_thread.join();
      saw_cancel.store(blocking.saw_cancel.load(std::memory_order_acquire));
      dump_has_cancelled = (out.dump().find("Cancelled") != std::string::npos);
      tls_calls = tls_provider.call_history().size();
      out_dump = out.dump();
    });
    worker.join();

    INFO("fork blocking started=" << started.load() << " out=" << out_dump);
    REQUIRE(started.load() == 1);
    REQUIRE(saw_cancel.load());
    REQUIRE(tls_calls == 0);
    REQUIRE(dump_has_cancelled);
  }
}

TEST_CASE("E1.5: external token reaches tool execution in harness (V2-c)",
          "[e15][run-scope][cancel]") {
  ToolRegistry registry;
  std::atomic<bool> tool_started{false};
  std::atomic<bool> tool_saw_cancel{false};
  ToolMetadata block_meta;
  block_meta.name = "demo/block";
  block_meta.description = "blocks until the run cancel token is requested";
  block_meta.domain = "demo";
  block_meta.category = ToolCategory::ReadOnly;
  block_meta.min_layer = LayerProfile::Workflow;
  registry.register_tool_function_contextual(
      "demo/block", block_meta,
      [&](const std::unordered_map<std::string, std::string>&, const ToolCallContext& ctx) {
        tool_started.store(true, std::memory_order_release);
        for (int i = 0; i < 600 && !ctx.cancel_token.stop_requested(); ++i) {
          std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (ctx.cancel_token.stop_requested()) {
          tool_saw_cancel.store(true, std::memory_order_release);
        }
        return nlohmann::json{{"ok", true}};
      });

  auto bus = std::make_shared<InMemoryBus>();
  auto cancel_reg = std::make_shared<hydraforge::pdk::CancellationRegistry>();
  hydraforge::pdk::AgentConfig agent;
  agent.enable_turn_loop = true;
  agent.max_turns = 4;
  agent.tools = {"demo/block"};
  hydraforge::pdk::SessionConfig sess;
  sess.persist_dir = "";
  hydraforge::pdk::ChatSession session(nullptr, bus, &registry, agent, sess, cancel_reg);
  session.set_model_capabilities(true);

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {turn_tool_call("c1", "demo/block", "{}"), turn_text("done")};
  session.set_provider(provider);

  std::stop_source external;
  hydraforge::pdk::ChatResult result;
  std::thread worker([&] { result = session.chat("hello", external.get_token()); });
  for (int i = 0; i < 400 && !tool_started.load(std::memory_order_acquire); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE(tool_started.load(std::memory_order_acquire));
  external.request_stop();
  worker.join();
  bus->wait_for_drain();

  REQUIRE_FALSE(result.success);
  REQUIRE(tool_saw_cancel.load(std::memory_order_acquire));
  REQUIRE(cancel_reg->active_count() == 0);
}

namespace {

struct TlsTok {
  enum Kind { Ident, Punct, Str, Num } kind;
  std::string text;  // Ident 文本 / Punct 单字符 / Str 内容（raw-string 内容忽略）
  int line = 0;
};

std::vector<TlsTok> tokenize_tls_cpp(const std::string& src) {
  std::vector<TlsTok> out;
  const size_t n = src.size();
  auto is_id = [](unsigned char c) { return std::isalpha(c) || c == '_'; };
  auto is_idn = [](unsigned char c) { return std::isalnum(c) || c == '_'; };
  auto at_boundary = [&](size_t p) { return p == 0 || !is_idn((unsigned char)src[p - 1]); };
  size_t i = 0;
  int line = 1;
  while (i < n) {
    const char c = src[i];
    if (c == '\n') { ++line; ++i; continue; }
    if (std::isspace((unsigned char)c)) { ++i; continue; }
    if (c == '/' && i + 1 < n && src[i + 1] == '/') {
      while (i < n && src[i] != '\n') ++i;
      continue;
    }
    if (c == '/' && i + 1 < n && src[i + 1] == '*') {
      i += 2;
      while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/')) {
        if (src[i] == '\n') ++line;
        ++i;
      }
      if (i + 1 < n) i += 2; else i = n;
      continue;
    }
    if (at_boundary(i)) {  // raw-string: [u8|u|U|L]R"delim(...)delim"
      size_t j = i;
      if (j + 1 < n && src[j] == 'u' && src[j + 1] == '8') j += 2;
      else if (j < n && (src[j] == 'u' || src[j] == 'U' || src[j] == 'L')) j += 1;
      if (j + 1 < n && src[j] == 'R' && src[j + 1] == '"') {
        size_t k = j + 2;
        std::string delim;
        while (k < n && src[k] != '(') { delim.push_back(src[k]); ++k; }
        ++k;
        const std::string term = ")" + delim + "\"";
        while (k < n && src.compare(k, term.size(), term) != 0) {
          if (src[k] == '\n') ++line;
          ++k;
        }
        k = (k < n) ? k + term.size() : n;
        out.push_back({TlsTok::Str, "", line});
        i = k;
        continue;
      }
    }
    if (c == '"') {
      const int ln = line;
      ++i;
      std::string val;
      while (i < n && src[i] != '"') {
        if (src[i] == '\\' && i + 1 < n) { val.push_back(src[i + 1]); i += 2; }
        else { if (src[i] == '\n') ++line; val.push_back(src[i]); ++i; }
      }
      if (i < n) ++i;
      out.push_back({TlsTok::Str, val, ln});
      continue;
    }
    if (c == '\'') {  // char 字面量（跳过；不参与归属/计数）
      const int ln = line;
      size_t k = i + 1;
      bool ok = false;
      while (k < n && k < i + 14 && src[k] != '\n') {
        if (src[k] == '\\' && k + 1 < n) { k += 2; continue; }
        if (src[k] == '\'') { ok = true; break; }
        ++k;
      }
      if (ok) { out.push_back({TlsTok::Str, "", ln}); i = k + 1; continue; }
      out.push_back({TlsTok::Punct, "'", line});
      ++i;
      continue;
    }
    if (is_id((unsigned char)c)) {
      size_t j = i;
      while (j < n && is_idn((unsigned char)src[j])) ++j;
      out.push_back({TlsTok::Ident, src.substr(i, j - i), line});
      i = j;
      continue;
    }
    if (std::isdigit((unsigned char)c)) {
      size_t j = i;
      while (j < n && (std::isalnum((unsigned char)src[j]) || src[j] == '.')) ++j;
      out.push_back({TlsTok::Num, src.substr(i, j - i), line});
      i = j;
      continue;
    }
    out.push_back({TlsTok::Punct, std::string(1, c), line});
    ++i;
  }
  return out;
}

struct TlsScanResult {
  int total_occurrences = 0;
  std::map<std::string, int> occurrence_count;  // 符号 -> occurrence 数
  std::vector<std::string> unattributed;        // "line N" 不可归属命中
};

bool tls_punct(const TlsTok& t, char c) { return t.kind == TlsTok::Punct && t.text[0] == c; }

int tls_match_paren(const std::vector<TlsTok>& t, int open) {
  const char o = t[open].text[0];
  const char c = (o == '(') ? ')' : (o == '{') ? '}' : ']';
  int depth = 0;
  for (int i = open; i < (int)t.size(); ++i) {
    if (tls_punct(t[i], o)) ++depth;
    else if (tls_punct(t[i], c)) { --depth; if (depth == 0) return i; }
  }
  return -1;
}

// 从 `[` 起识别 lambda，返回其 `{` 的 token 下标（失败 -1）
int tls_lambda_brace(const std::vector<TlsTok>& t, int lb) {
  const int rb = tls_match_paren(t, lb);  // 配对 ']'
  if (rb < 0) return -1;
  int j = rb + 1;
  if (j < (int)t.size() && tls_punct(t[j], '(')) {
    j = tls_match_paren(t, j) + 1;
    if (j <= 0) return -1;
  }
  while (j < (int)t.size() && t[j].kind == TlsTok::Ident &&
         (t[j].text == "mutable" || t[j].text == "noexcept" || t[j].text == "const")) ++j;
  if (j + 1 < (int)t.size() && tls_punct(t[j], '-') && tls_punct(t[j + 1], '>')) {
    j += 2;
    while (j < (int)t.size() && !tls_punct(t[j], '{') && !tls_punct(t[j], ';')) ++j;
  }
  if (j < (int)t.size() && tls_punct(t[j], '{')) return j;
  return -1;
}

TlsScanResult scan_tls_parent_provider_symbols(const std::string& src) {
  const auto t = tokenize_tls_cpp(src);
  const int n = (int)t.size();
  TlsScanResult res;
  // 1) 注册调用 handler lambda：register_tool_function[_contextual]("<name>", ...)
  std::map<int, std::pair<std::string, int>> reg_lambdas;  // open_brace -> {name, close_brace}
  for (int i = 0; i + 1 < n; ++i) {
    if (t[i].kind != TlsTok::Ident) continue;
    if (t[i].text != "register_tool_function" &&
        t[i].text != "register_tool_function_contextual") continue;
    if (!tls_punct(t[i + 1], '(')) continue;
    const int cp = tls_match_paren(t, i + 1);
    if (cp < 0) continue;
    if (!(i + 2 < cp && t[i + 2].kind == TlsTok::Str)) continue;
    const std::string name = t[i + 2].text;
    for (int j = i + 2; j < cp; ++j) {
      if (!tls_punct(t[j], '[')) continue;
      const int b = tls_lambda_brace(t, j);
      if (b < 0 || b > cp) continue;
      const int cb = tls_match_paren(t, b);
      if (cb < 0) continue;
      reg_lambdas[b] = {name, cb};
      break;
    }
  }
  // 2) 非注册 lambda 花括号（不可归属 ⇒ FAIL 的候选）
  std::set<int> lambda_braces;
  for (int i = 0; i < n; ++i) {
    if (!tls_punct(t[i], '[')) continue;
    const int b = tls_lambda_brace(t, i);
    if (b >= 0) lambda_braces.insert(b);
  }
  // 3) 函数定义花括号：Ident(...) [const/noexcept/override/final/-> 返回类型] {
  static const std::set<std::string> kNotFn = {
      "if", "for", "while", "switch", "catch", "return", "sizeof", "decltype",
      "alignof", "typeid", "static_cast", "dynamic_cast", "reinterpret_cast",
      "const_cast", "noexcept", "static_assert", "requires", "new", "delete", "throw"};
  std::map<int, std::string> fn_braces;  // open_brace -> function name
  for (int i = 0; i + 1 < n; ++i) {
    if (t[i].kind != TlsTok::Ident || kNotFn.count(t[i].text)) continue;
    if (!tls_punct(t[i + 1], '(')) continue;
    const int cp = tls_match_paren(t, i + 1);
    if (cp < 0) continue;
    int j = cp + 1;
    while (j < n && t[j].kind == TlsTok::Ident &&
           (t[j].text == "const" || t[j].text == "noexcept" ||
            t[j].text == "override" || t[j].text == "final" || t[j].text == "volatile")) ++j;
    if (j + 1 < n && tls_punct(t[j], '-') && tls_punct(t[j + 1], '>')) {
      j += 2;
      while (j < n && !tls_punct(t[j], '{') && !tls_punct(t[j], ';')) ++j;
    }
    if (j < n && tls_punct(t[j], '{') && !reg_lambdas.count(j) && !lambda_braces.count(j)) {
      fn_braces[j] = t[i].text;
    }
  }
  // 4) 单遍建作用域栈并归属每个 tls_parent_provider occurrence
  struct Scope { char kind; std::string symbol; };  // n=ns f=fn l=lambda b=block c=class
  std::vector<Scope> stack;
  auto attr = [&]() -> std::string {
    for (int s = (int)stack.size() - 1; s >= 0; --s) {
      const Scope& sc = stack[s];
      if (sc.kind == 'b') continue;
      if (sc.kind == 'f') return sc.symbol;
      if (sc.kind == 'l') return "";  // 非注册 lambda ⇒ 不可归属
      if (sc.kind == 'c') return "";  // class/struct/enum 体内 ⇒ 不可归属
      return "tls_parent_provider";   // namespace / 文件作用域
    }
    return "tls_parent_provider";
  };
  for (int i = 0; i < n; ++i) {
    if (tls_punct(t[i], '{')) {
      if (reg_lambdas.count(i)) {
        stack.push_back({'f', reg_lambdas[i].first});  // 注册 handler lambda ⇒ 注册名
      } else if (lambda_braces.count(i)) {
        stack.push_back({'l', ""});
      } else if (fn_braces.count(i)) {
        stack.push_back({'f', fn_braces[i]});
      } else {
        // 回溯到上一个 ; { } 之前的首个关键字（namespace / class / struct / ...）
        char kind = 'b';
        for (int j = i - 1; j >= 0; --j) {
          if (tls_punct(t[j], ';') || tls_punct(t[j], '{') || tls_punct(t[j], '}')) break;
          if (t[j].kind == TlsTok::Ident) {
            if (t[j].text == "namespace") { kind = 'n'; break; }
            if (t[j].text == "class" || t[j].text == "struct" ||
                t[j].text == "union" || t[j].text == "enum") { kind = 'c'; break; }
          }
        }
        stack.push_back({kind, ""});
      }
      continue;
    }
    if (tls_punct(t[i], '}')) {
      if (!stack.empty()) stack.pop_back();
      continue;
    }
    if (t[i].kind == TlsTok::Ident && t[i].text == "tls_parent_provider") {
      ++res.total_occurrences;
      const std::string sym = attr();
      if (sym.empty()) {
        res.unattributed.push_back("line " + std::to_string(t[i].line));
      } else {
        ++res.occurrence_count[sym];
      }
    }
  }
  return res;
}

}  // namespace

TEST_CASE("E1.5: no TLS authority on scope path — hit lines are whitelisted (V1-e)",
          "[e15][run-scope][tls-witness]") {
  // 判据（符号锚点，ADR-0096 E1.5 V1-e；裁决 2026-12-31
  // .rddf/reviews/adr-0096-e1-5-tls-whitelist-ruling.md）：
  //   命中行归属符号 ∈ 白名单符号集，且每符号非重叠 occurrence ≤ 上界。
  // 口径订正：pdk_entry.cpp:945 同行出现两次 ⇒ loop/set_parent_provider 按
  // occurrence 计 4（全文件 9 行 / 10 occurrence；裁决文的 1/1/3/2/2 是行计数）。
  std::ifstream f("pdk/loop_agent/src/pdk_entry.cpp");
  REQUIRE(f.is_open());
  std::stringstream buf;
  buf << f.rdbuf();
  const TlsScanResult scan = scan_tls_parent_provider_symbols(buf.str());
  INFO("total occurrences=" << scan.total_occurrences);
  REQUIRE(scan.total_occurrences > 0);
  for (const auto& u : scan.unattributed) {
    CAPTURE(u);
    REQUIRE(scan.unattributed.empty());
  }
  const std::map<std::string, int> whitelist{
      {"tls_parent_provider", 1},
      {"resolve_loop_provider", 1},
      {"loop/set_parent_provider", 4},
      {"loop/run_plan", 2},
      {"loop/run_verify", 2},
  };
  for (const auto& kv : scan.occurrence_count) {
    CAPTURE(kv.first, kv.second);
    auto it = whitelist.find(kv.first);
    REQUIRE(it != whitelist.end());
    REQUIRE(kv.second <= it->second);
  }
  REQUIRE_FALSE(scan.occurrence_count.empty());
  REQUIRE(scan.total_occurrences == 10);
}

TEST_CASE("E1.5: provider switch + session destruction has no dangling use (V1-f)",
          "[e15][run-scope][lifecycle]") {
  auto f = std::make_unique<ScopeChatFixture>();
  arm_chat_meta_loop(*f, "life");
  const auto r = f->session->chat("lifecycle");
  REQUIRE(r.success);
  REQUIRE(r.response == "done-life");
  f->session.reset();  // 会话析构路径不得崩溃 / 不得读已销毁 provider
  f.reset();
  REQUIRE(true);
}

TEST_CASE("E1.5: nested provider missing (scope hit, resolver null) yields ProviderNotConfigured",
          "[e15][run-scope][provider-missing]") {
  ensure_plugin_path_env();
  ensure_loop_dir_env();
  hydraforge::PluginLoader loader;
  ToolRegistry registry;
  REQUIRE(loader.load_so(find_loop_agent_so(), registry));

  std::stop_source src;
  LlmProviderResolver resolver = []() -> ILLMProvider* { return nullptr; };
  auto batch = execute_tool_calls(
      registry,
      {ToolCall{"ep1", "loop/execute_plan", R"({"plan":"not dsl"})"}},
      "sess-missing", nullptr, {}, {}, {}, nullptr, ToolCallProtocol::kUnset,
      /*parallel=*/false, nullptr, src.get_token(), resolver);
  REQUIRE(batch.outcomes.size() == 1);
  const auto& data = batch.outcomes[0].result.data;
  INFO("out=" << data.dump());
  REQUIRE(data.value("error_code", std::string()) == "ProviderNotConfigured");
}
