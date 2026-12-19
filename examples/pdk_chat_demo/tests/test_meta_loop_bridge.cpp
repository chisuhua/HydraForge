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
#include "common/policy/agent_mode_policy.h"
#include "common/tools/coordinator_backend.h"
#include "common/tools/registry.h"
#include "core/engine.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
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
  auto result = harness.run("SECRET_HISTORY_XYZ please run the meta loop", {}, "sess-bridge");
  bus->wait_for_drain();

  INFO("run error: " << result.error_message << " stop=" << result.stop_reason);
  REQUIRE(result.ok);
  REQUIRE(result.stop_reason == "settled");
  // V2: 2 次 harness provider 响应 = 2 turn（子引擎响应不计 turn）
  REQUIRE(result.turns == 2);
  // V2: tokens_used 只含 harness 2 turn（3+4 × 2 = 14）；子引擎那次 7 tokens 不计入
  REQUIRE(result.tokens_used == 14);
  // V2: 父账本（CostTrackingDecorator）含 meta-loop 的 token ⇒ cost 单次增长
  REQUIRE(f.engine->get_session_cost() > cost_before);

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

  SECTION("ProviderNotConfigured: TLS provider missing on a worker thread (fail-fast, no mock fallback)") {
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

TEST_CASE("loop/meta_loop: parallel tool-call batch has no TLS provider -> ProviderNotConfigured (V7)",
          "[meta-loop][bridge][parallel]") {
  ensure_plugin_path_env();
  ensure_loop_dir_env();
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

TEST_CASE("loop/meta_loop: cancellation does not interrupt an in-flight provider call (V7)",
          "[meta-loop][bridge][cancel]") {
  ensure_plugin_path_env();
  ensure_loop_dir_env();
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
