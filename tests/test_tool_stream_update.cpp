// tests/test_tool_stream_update.cpp
// 功能描述：工具执行增量输出通道 + `tool.execution.update` 事件（change
//           2026-12-09-tool-execution-update-streaming）
//
// 覆盖映射：
//   AC-1  接线生效（engine 注入 sink ⇒ 无 WARN + sink 收到 chunk）
//   AC-2  默认不变（未注入 sink ⇒ 旧行为；contextual 工具经旧入口仍可调用）
//   AC-3  真流式判别力（首块早于 tool.execution.end；真实 libShellTools.so）
//   AC-6  payload 字段（tool / chunk / seq）
//   AC-7  并行调用按 tool_call_id 配对（真实 libShellTools.so）
//   AC-8  update 不进 session jsonl 投影
//   AC-9  超时仍发 end + 保留已捕获输出
//
// 说明：AC-4 / AC-5 是**突变体探针**（改坏实现后本文件的对应断言必须变红），
//       在 tasks.md 里手工执行并记录，不是独立 test case。
#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/contract/i_stream_handle.h"
#include "agenticdsl/contract/i_stream_redactor.h"
#include "agenticdsl/contract/itool_registry.h"
#include "agenticdsl/plugin/plugin_loader.h"
#include "agenticdsl/tools/tool_call_executor.h"
#include "common/policy/agent_mode_policy.h"
#include "common/runtime/stream_handle.h"
#include "common/tools/registry.h"
#include "common/tools/tool_coordinator.h"
#include "agenticdsl/types/layered_context.h"
#include "core/engine.h"
#include "core/session_writer.h"
#include "test_helpers/dsl_harness.h"
#include "test_helpers/repo_paths.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

using namespace agenticdsl;

namespace {

using Clock = std::chrono::steady_clock;

// ── 真实 ShellTools 插件 fixture（loader 必须活到工具调用结束：dlclose 在 dtor） ──
class ShellToolsPlugin {
 public:
  bool load() {
    // PluginLoader 的路径白名单要求插件位于 HYDRAFORGE_PLUGIN_PATH（或少数固定目录）下；
    // 与 test_extension_registry_e2e / test_hook_wiring_e2e 同模式。不改回：同进程其它用例
    // 加载插件时也多设置同一变量（值都是 build 目录下的 pdk 路径）。
    const std::string dir = agenticdsl::test::plugin_dir("shell_tools");
    setenv("HYDRAFORGE_PLUGIN_PATH", dir.c_str(), 1);
    const std::string so = dir + "libShellTools.so";
    if (!loader.load_so(so, registry)) {
      WARN("ShellTools .so not found at " << so << " — skipping");
      return false;
    }
    return registry.has_tool("shell/exec");
  }

  ::hydraforge::PluginLoader loader;
  ToolRegistry registry;
};

// ── 事件采集（InMemoryBus 在独立 dispatch 线程回调 ⇒ 需要锁） ──
struct StreamEventLog {
  std::mutex mu;
  std::vector<std::string> topics;
  std::vector<std::string> update_ids;
  std::vector<std::string> update_chunks;
  std::vector<std::uint64_t> update_seqs;
  std::vector<Clock::time_point> update_times;
  std::vector<Clock::time_point> end_times;
  std::vector<nlohmann::json> updates;

  void attach(const std::shared_ptr<InMemoryBus>& bus) {
    bus->subscribe("tool.execution.update", [this](const BusEvent& ev) {
      std::lock_guard<std::mutex> lock(mu);
      topics.push_back(ev.topic);
      updates.push_back(ev.payload.data);
      update_ids.push_back(ev.payload.data.value("tool_call_id", std::string{}));
      update_chunks.push_back(ev.payload.data.value("chunk", std::string{}));
      update_seqs.push_back(ev.payload.data.value("seq", std::uint64_t{0}));
      update_times.push_back(Clock::now());
    });
    bus->subscribe("tool.execution.start", [this](const BusEvent& ev) {
      std::lock_guard<std::mutex> lock(mu);
      topics.push_back(ev.topic);
    });
    bus->subscribe("tool.execution.end", [this](const BusEvent& ev) {
      std::lock_guard<std::mutex> lock(mu);
      topics.push_back(ev.topic);
      end_times.push_back(Clock::now());
    });
  }

  std::string chunks_for(const std::string& id) {
    std::lock_guard<std::mutex> lock(mu);
    std::string out;
    for (size_t i = 0; i < update_ids.size(); ++i) {
      if (update_ids[i] == id) out += update_chunks[i];
    }
    return out;
  }
};

// 放行一切的 redactor：这些用例测的是**通道接线**（增量能否到达），不是脱敏规则。
// ⚠️ 必须注入 —— `shell/exec` 是敏感工具，无 redactor 时会被 fail-closed 抑制
//    （见 change 2026-12-10-stream-redaction-gate 的 design D4）。
class PassthroughRedactor : public IStreamRedactor {
 public:
  bool redact(std::string& /*chunk*/, const RedactionContext& /*ctx*/) override { return true; }
};

ToolMetadata readonly_meta(const std::string& name) {
  ToolMetadata meta{};
  meta.name = name;
  meta.description = "test tool";
  meta.domain = "test";
  meta.category = ToolCategory::ReadOnly;
  meta.min_layer = LayerProfile::Workflow;
  meta.allowed_layers = {LayerProfile::Workflow};
  // 输出敏感性：这些是**测试用**工具，输出固定文本、不含秘密 ⇒ 显式声明非敏感。
  // ⚠️ 不写会落「未表态 ⇒ 按敏感处理」（上游 change 的 fail-safe）⇒ 无 redactor 时被抑制，
  //    本文件会整批失败。这不是放宽断言，是补上「工具必须表态」这条契约要求。
  meta.sensitive_output = false;
  return meta;
}

}  // namespace

// ===========================================================================
// AC-1 / AC-2b：engine 级接线 + 未注入时的旧行为
// ===========================================================================
TEST_CASE("AC-1 engine-injected sink makes stream:true tool stream and silences the warning",
          "[tool-stream][ac-1]") {
  auto md = dsl::graph(R"(
    - {id: start, type: start, next: ["/main/run"]}
    - {id: run, type: tool_call, tool: "test/stream", arguments: {text: "hi"}, output_keys: ["out"], stream: true, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  auto engine = DSLEngine::from_markdown(md);
  REQUIRE(engine != nullptr);

  auto& registry = engine->get_tool_registry();
  registry.register_tool_function_contextual(
      "test/stream", readonly_meta("test/stream"),
      [](const std::unordered_map<std::string, std::string>& args, const ToolCallContext& ctx) {
        if (ctx.stream_chunk) {
          ctx.stream_chunk(args.count("text") ? args.at("text") : "");
          ctx.stream_chunk("-chunk2");
        }
        return nlohmann::json{{"ok", true}, {"text", args.count("text") ? args.at("text") : ""}};
      });

  BufferedStreamHandle sink;
  engine->set_stream_sink(&sink);

  std::ostringstream captured;
  auto* old_buf = std::cerr.rdbuf(captured.rdbuf());
  agenticdsl::LayeredContext lctx;
  auto result = engine->run(lctx);
  std::cerr.rdbuf(old_buf);
  engine->set_stream_sink(nullptr);

  REQUIRE(result.success);
  REQUIRE(captured.str().find("stream:true ignored") == std::string::npos);

  std::string received;
  while (auto chunk = sink.next(std::stop_token{})) received += *chunk;
  // 真流式：拿到的就是工具推送的两块（不是 tool_result.dump() 的回放）
  REQUIRE(received == "hi-chunk2");
}

TEST_CASE("AC-2b without an injected sink the node warns and still runs (old behaviour)",
          "[tool-stream][ac-2]") {
  auto md = dsl::graph(R"(
    - {id: start, type: start, next: ["/main/run"]}
    - {id: run, type: tool_call, tool: "test/plain", arguments: {text: "hi"}, output_keys: ["out"], stream: true, next: ["/main/end"]}
    - {id: end, type: end}
  )");
  auto engine = DSLEngine::from_markdown(md);
  REQUIRE(engine != nullptr);
  engine->get_tool_registry().register_tool_function(
      "test/plain", readonly_meta("test/plain"),
      [](const std::unordered_map<std::string, std::string>& args) {
        return nlohmann::json{{"ok", true}, {"text", args.count("text") ? args.at("text") : ""}};
      });

  std::ostringstream captured;
  auto* old_buf = std::cerr.rdbuf(captured.rdbuf());
  agenticdsl::LayeredContext lctx;
  auto result = engine->run(lctx);
  std::cerr.rdbuf(old_buf);

  REQUIRE(result.success);
  REQUIRE(captured.str().find("stream:true ignored") != std::string::npos);
}

// ===========================================================================
// AC-10 降级：contextual 工具经旧入口（不带 context）仍可调用
// ===========================================================================
TEST_CASE("AC-10 contextual tool is still callable through the legacy call_tool entry",
          "[tool-stream][ac-10]") {
  ShellToolsPlugin plugin;
  if (!plugin.load()) return;

  auto raw = plugin.registry.call_tool("shell/exec", {{"command", "echo legacy-ok"}});
  REQUIRE(raw.contains("output"));
  REQUIRE(raw["output"].get<std::string>().find("legacy-ok") != std::string::npos);
}

// ===========================================================================
// AC-3 / AC-6：真实 shell 的增量必须早于 end，且 payload 完整
// ===========================================================================
TEST_CASE("AC-3 first update arrives before the command ends (real shell plugin)",
          "[tool-stream][ac-3][ac-6]") {
  ShellToolsPlugin plugin;
  if (!plugin.load()) return;

  auto bus = std::make_shared<InMemoryBus>();
  StreamEventLog log;
  log.attach(bus);

  const std::string cmd = R"({"command":"sh -c 'echo first; sleep 0.5; echo second'","timeout_ms":5000})";
  const auto t0 = Clock::now();
  PassthroughRedactor pass;
  auto batch = execute_tool_calls(plugin.registry, {ToolCall{"c1", "shell/exec", cmd}},
                                  "sess-stream", bus.get(), {}, {}, {}, nullptr,
                                  ToolCallProtocol::kUnset, true, &pass);
  bus->wait_for_drain();
  const auto t1 = Clock::now();

  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE(batch.outcomes[0].ok());
  const auto& out = batch.outcomes[0].result.data;
  REQUIRE(out.at("timed_out").get<bool>() == false);
  REQUIRE(out.at("output").get<std::string>().find("second") != std::string::npos);

  std::lock_guard<std::mutex> lock(log.mu);
  REQUIRE(log.update_times.size() >= 2);          // 两次 echo 各自成块到达
  REQUIRE(!log.end_times.empty());
  // AC-6：payload 字段
  REQUIRE(log.updates[0].contains("tool"));
  REQUIRE(log.updates[0].at("tool").get<std::string>() == "shell/exec");
  REQUIRE(log.updates[0].contains("chunk"));
  REQUIRE(log.updates[0].contains("seq"));
  REQUIRE(log.update_seqs[0] == 0);
  REQUIRE(log.update_seqs.back() >= 1);
  // AC-3：首块必须显著早于「整次调用结束」
  const auto total = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0);
  const auto first = std::chrono::duration_cast<std::chrono::milliseconds>(
      log.update_times.front() - t0);
  INFO("total=" << total.count() << "ms first_update=" << first.count() << "ms");
  REQUIRE(total.count() >= 300);   // 前提：命令确实持续了一段时间
  REQUIRE(first.count() * 2 < total.count());
  // 更新顺序早于 end（同一 dispatch 队列 ⇒ 顺序即发射顺序）
  REQUIRE(log.update_times.back() <= log.end_times.front());
}

// ===========================================================================
// AC-7：并行 2 个调用 ⇒ update 按 tool_call_id 配对，互不串台
// ===========================================================================
TEST_CASE("AC-7 parallel shell calls are paired by tool_call_id", "[tool-stream][ac-7]") {
  ShellToolsPlugin plugin;
  if (!plugin.load()) return;

  auto bus = std::make_shared<InMemoryBus>();
  StreamEventLog log;
  log.attach(bus);

  const std::vector<ToolCall> calls = {
      ToolCall{"id-a", "shell/exec",
               R"({"command":"sh -c 'echo A1; sleep 0.2; echo A2'","timeout_ms":5000})"},
      ToolCall{"id-b", "shell/exec",
               R"({"command":"sh -c 'echo B1; sleep 0.2; echo B2'","timeout_ms":5000})"},
  };
  PassthroughRedactor pass;
  auto batch = execute_tool_calls(plugin.registry, calls, "sess-par", bus.get(), {}, {}, {}, nullptr,
                                  ToolCallProtocol::kUnset, true, &pass);
  bus->wait_for_drain();

  REQUIRE(batch.outcomes.size() == 2);
  REQUIRE(batch.all_ok());

  const std::string a = log.chunks_for("id-a");
  const std::string b = log.chunks_for("id-b");
  REQUIRE(a.find("A1") != std::string::npos);
  REQUIRE(a.find("A2") != std::string::npos);
  REQUIRE(b.find("B1") != std::string::npos);
  REQUIRE(b.find("B2") != std::string::npos);
  REQUIRE(a.find('B') == std::string::npos);   // 不串台
  REQUIRE(b.find('A') == std::string::npos);

  // 每条 update 都必须带配对键，且与 start/end 同值（事件面总览）
  std::lock_guard<std::mutex> lock(log.mu);
  for (const auto& id : log.update_ids) {
    REQUIRE((id == "id-a" || id == "id-b"));
  }
}

// ===========================================================================
// AC-9：超时 ⇒ update 停止、end 照发、已捕获输出仍在结果里
// ===========================================================================
TEST_CASE("AC-9 timeout keeps partial output and still emits end", "[tool-stream][ac-9]") {
  ShellToolsPlugin plugin;
  if (!plugin.load()) return;

  auto bus = std::make_shared<InMemoryBus>();
  StreamEventLog log;
  log.attach(bus);

  const std::string cmd = R"({"command":"sh -c 'echo early; sleep 3'","timeout_ms":300})";
  PassthroughRedactor pass;
  auto batch = execute_tool_calls(plugin.registry, {ToolCall{"c-timeout", "shell/exec", cmd}},
                                  "sess-timeout", bus.get(), {}, {}, {}, nullptr,
                                  ToolCallProtocol::kUnset, true, &pass);
  bus->wait_for_drain();

  REQUIRE(batch.outcomes.size() == 1);
  REQUIRE(batch.outcomes[0].ok());
  const auto& out = batch.outcomes[0].result.data;
  REQUIRE(out.at("timed_out").get<bool>() == true);
  REQUIRE(out.at("output").get<std::string>().find("early") != std::string::npos);

  std::lock_guard<std::mutex> lock(log.mu);
  REQUIRE(!log.end_times.empty());              // end 仍发（每条必有 end）
  REQUIRE(log.update_times.back() <= log.end_times.front());
  bool saw_early = false;
  for (const auto& chunk : log.update_chunks) {
    if (chunk.find("early") != std::string::npos) saw_early = true;
  }
  REQUIRE(saw_early);
}

// ===========================================================================
// AC-8：`tool.execution.update` 不进会话投影
// ===========================================================================
TEST_CASE("AC-8 update topic is not projected into session jsonl", "[tool-stream][ac-8]") {
  const auto& topics = SessionWriter::whitelisted_topics();
  REQUIRE(topics.count("tool.execution.update") == 0);
  REQUIRE(SessionWriter::topic_to_type("tool.execution.update").empty());
  // 对照：start/end 仍在白名单（说明「不在」不是整体失效）
  REQUIRE(topics.count("tool.execution.start") == 1);
  REQUIRE(topics.count("tool.execution.end") == 1);
}
