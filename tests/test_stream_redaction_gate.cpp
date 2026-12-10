// tests/test_stream_redaction_gate.cpp
// 功能描述：流式脱敏闸口守卫（change 2026-12-10-stream-redaction-gate）
//
// 覆盖映射（proposal AC）：
//   AC-1  汇聚点覆盖（`ToolRegistry::call_tool_with_context`）：有 redactor ⇒ 逐块过闸
//   AC-2  拒绝语义：redact 返回 false ⇒ 该块**不出现**（不是空串占位）
//   AC-3  fail-closed：敏感 + 无 redactor ⇒ 不产流（且 counters.suppressed 置位，供回放路径门控）
//   AC-3  非敏感 + 无 redactor ⇒ 逐字节不变
//   AC-4  有 redactor 时**所有工具**都过基础扫描（标 non-sensitive 不是绕过捷径）
//   AC-6  计数器 offered / emitted / rejected / suppressed 语义正确（回放门控依赖它们）
//
// ⚠️ 本文件的「非敏感」工具必须显式声明 `sensitive_output = false` ——
//    未表态 ⇒ 按敏感处理（上游 change 的 fail-safe）。
// ⚠️ 回放路径（tool_call 回退 / dsl_call）的断言在 NodeExecutor 集成测试里，
//    本文件只覆盖**汇聚点**这一层（两层的判据必须独立，见 change 的 tasks 5.1）。
#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/contract/i_stream_redactor.h"
#include "agenticdsl/tools/tool_call_executor.h"  // detail::emit_tool_event（摘要的发射层）
#include "agenticdsl/contract/i_stream_handle.h"
#include "common/runtime/stream_handle.h"
#include "modules/executor/node_executor.h"
#include "common/tools/registry.h"

#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

using namespace agenticdsl;

namespace {

// 可编程的假 redactor：要么原样放行、要么整块拒绝、要么替换成固定串
class RecordingRedactor : public IStreamRedactor {
 public:
  bool reject_all = false;
  std::string replace_with = "";  // 非空 ⇒ 命中即替换（模拟「遮蔽」）
  std::vector<std::string> seen;
  bool last_tool_sensitive = false;

  bool redact(std::string& chunk, const RedactionContext& ctx) override {
    seen.push_back(chunk);
    last_tool_sensitive = ctx.tool_sensitive;
    if (reject_all) return false;
    if (!replace_with.empty()) chunk = replace_with;
    return true;
  }
};

ToolMetadata make_meta(const std::string& name, std::optional<bool> sensitive) {
  ToolMetadata m;
  m.name = name;
  m.category = ToolCategory::Execute;   // 默认落 Execute；敏感性由 sensitive_output 显式表态
  m.sensitive_output = sensitive;
  return m;
}

// 注册一个「会产 3 块增量」的工具
void register_emitter(ToolRegistry& reg, const std::string& name, std::optional<bool> sensitive) {
  reg.register_tool_function_contextual(
      name, make_meta(name, sensitive),
      [](const std::unordered_map<std::string, std::string>&,
         const ToolCallContext& ctx) -> nlohmann::json {
        if (ctx.stream_chunk) {
          ctx.stream_chunk("chunk-1");
          ctx.stream_chunk("chunk-2");
          ctx.stream_chunk("chunk-3");
        }
        return nlohmann::json{{"ok", true}};
      });
}

struct Capture {
  std::vector<std::string> chunks;
  ToolCallContext ctx;
  std::shared_ptr<StreamGateCounters> counters = std::make_shared<StreamGateCounters>();
  Capture() {
    ctx.stream_chunk = [this](std::string c) { chunks.push_back(std::move(c)); };
    ctx.stream_counters = counters;
  }
};

}  // namespace

// ── AC-1 / AC-6：有 redactor ⇒ 逐块过闸，计数正确 ───────────────────────────────
TEST_CASE("gate applies redactor to every chunk and counts correctly",
          "[policy][redaction]") {
  ToolRegistry reg;
  register_emitter(reg, "t.sensitive", /*sensitive=*/true);
  RecordingRedactor red;
  red.replace_with = "[MASKED]";

  Capture cap;
  cap.ctx.stream_redactor = &red;
  reg.call_tool_with_context("t.sensitive", {}, cap.ctx);

  REQUIRE(cap.chunks.size() == 3);
  for (const auto& c : cap.chunks) REQUIRE(c == "[MASKED]");
  REQUIRE(red.seen.size() == 3);                       // 每块都经过 redactor
  REQUIRE(red.last_tool_sensitive);                    // 上下文里的「敏感」判定正确
  REQUIRE(cap.counters->offered.load() == 3);
  REQUIRE(cap.counters->emitted.load() == 3);
  REQUIRE(cap.counters->rejected.load() == 0);
  REQUIRE_FALSE(cap.counters->suppressed.load());
}

// ── AC-2：拒绝 ⇒ 该块不出现（不是空串） ───────────────────────────────────────
TEST_CASE("rejected chunks do not appear at all", "[policy][redaction]") {
  ToolRegistry reg;
  register_emitter(reg, "t.sensitive", /*sensitive=*/true);
  RecordingRedactor red;
  red.reject_all = true;

  Capture cap;
  cap.ctx.stream_redactor = &red;
  reg.call_tool_with_context("t.sensitive", {}, cap.ctx);

  REQUIRE(cap.chunks.empty());                          // 一块都没到下游
  REQUIRE(cap.counters->offered.load() == 3);
  REQUIRE(cap.counters->emitted.load() == 0);
  REQUIRE(cap.counters->rejected.load() == 3);
}

// ── AC-3：敏感 + 无 redactor ⇒ 不产流（fail-closed） ──────────────────────────
TEST_CASE("sensitive tool without redactor produces no chunk (fail-closed)",
          "[policy][redaction]") {
  ToolRegistry reg;
  register_emitter(reg, "t.sensitive", /*sensitive=*/true);

  Capture cap;  // 不设 stream_redactor
  auto result = reg.call_tool_with_context("t.sensitive", {}, cap.ctx);

  REQUIRE(cap.chunks.empty());
  // 关键：suppressed 必须置位 —— 回放路径靠它拒绝「改从终态回放泄漏」
  REQUIRE(cap.counters->suppressed.load());
  REQUIRE(cap.counters->offered.load() == 0);
  // 工具功能不受影响
  REQUIRE(result.value("ok", false));
}

// ── AC-3（反向）：非敏感 + 无 redactor ⇒ 逐字节不变 ──────────────────────────
TEST_CASE("non-sensitive tool without redactor behaves exactly as before",
          "[policy][redaction]") {
  ToolRegistry reg;
  register_emitter(reg, "t.public", /*sensitive=*/false);  // 显式声明非敏感（唯一放行通道）

  Capture cap;
  reg.call_tool_with_context("t.public", {}, cap.ctx);

  REQUIRE(cap.chunks == std::vector<std::string>{"chunk-1", "chunk-2", "chunk-3"});
  REQUIRE_FALSE(cap.counters->suppressed.load());
  REQUIRE(cap.counters->emitted.load() == 0);   // 无闸口 ⇒ 不计数（计数只反映闸口活动）
}

// ── AC-4：标 non-sensitive 不是绕过扫描的捷径 ────────────────────────────────
TEST_CASE("redactor runs for non-sensitive tools too", "[policy][redaction]") {
  ToolRegistry reg;
  register_emitter(reg, "t.public", /*sensitive=*/false);
  RecordingRedactor red;

  Capture cap;
  cap.ctx.stream_redactor = &red;
  reg.call_tool_with_context("t.public", {}, cap.ctx);

  REQUIRE(red.seen.size() == 3);               // 非敏感也要过闸（否则标注即可绕过）
  REQUIRE_FALSE(red.last_tool_sensitive);      // 但上下文如实报告「非敏感」
}

// ── 未表态 ⇒ 按敏感处理（与上游 classify_tool_sensitivity 同口径） ────────────
TEST_CASE("undeclared sensitivity is treated as sensitive", "[policy][redaction]") {
  ToolRegistry reg;
  register_emitter(reg, "t.undeclared", /*sensitive=*/std::nullopt);

  Capture cap;  // 无 redactor
  reg.call_tool_with_context("t.undeclared", {}, cap.ctx);

  REQUIRE(cap.chunks.empty());
  REQUIRE(cap.counters->suppressed.load());
}

// ── 工具没有输出回调时，闸口不做任何事（零行为变化） ────────────────────────
TEST_CASE("no stream_chunk means gate is a no-op", "[policy][redaction]") {
  ToolRegistry reg;
  register_emitter(reg, "t.sensitive", /*sensitive=*/true);
  RecordingRedactor red;

  ToolCallContext ctx;      // 既无 stream_chunk 也无 counters
  ctx.stream_redactor = &red;
  auto result = reg.call_tool_with_context("t.sensitive", {}, ctx);

  REQUIRE(result.value("ok", false));
  REQUIRE(red.seen.empty());  // 没有内容外发 ⇒ 不需要脱敏
}

// ═══════════════════════════════════════════════════════════════════════════
// 第三层：NodeExecutor 的 **V1 回放** 路径（④′ / ④″）
//
// 为什么必须单独测：回放**绕过** `stream_chunk`（走 `utf8_chunks` 直接 push sink）
// ⇒ 汇聚点的闸口覆盖不到它。而回放若不受门控，「敏感工具被抑制」会退化成
// 「改从终态回放泄漏」—— 这正是本 change 最危险的失败模式。
// ═══════════════════════════════════════════════════════════════════════════
namespace {

ToolMetadata replay_meta(const std::string& name, std::optional<bool> sensitive) {
  ToolMetadata m;
  m.name = name;
  m.description = "replay test tool";
  m.domain = "test";
  m.category = ToolCategory::ReadOnly;
  m.min_layer = LayerProfile::Workflow;
  m.allowed_layers = {LayerProfile::Workflow};
  m.sensitive_output = sensitive;
  return m;
}

std::string drain(BufferedStreamHandle& sink) {
  sink.close(std::nullopt);
  std::string out;
  while (auto c = sink.next(std::stop_token{})) out += *c;
  return out;
}

}  // namespace

TEST_CASE("V1 replay goes through the gate (tool produces no increment)",
          "[policy][redaction][replay]") {
  ToolRegistry registry;
  // 普通（非 contextual）工具 ⇒ 永不产增量 ⇒ 必然走回放
  registry.register_tool("plain", replay_meta("plain", false),
      [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
        return nlohmann::json("replay-secret-body");
      });

  NodeExecutor executor(registry, nullptr);
  BufferedStreamHandle sink;
  executor.set_stream_sink(&sink);
  RecordingRedactor red;
  red.replace_with = "[GATED]";
  executor.set_stream_redactor(&red);

  ToolCallNode node("/main/t", "plain", {}, {"result"});
  node.metadata["stream"] = true;
  Context ctx;
  executor.execute_node(&node, ctx);

  const std::string received = drain(sink);
  REQUIRE_FALSE(received.empty());                 // 回放确实发生了
  REQUIRE(received.find("replay-secret-body") == std::string::npos);  // 但内容已过闸
  REQUIRE(received.find("[GATED]") != std::string::npos);
}

TEST_CASE("suppressed tool does NOT fall back to replay (no terminal leak)",
          "[policy][redaction][replay]") {
  ToolRegistry registry;
  // 敏感 + contextual：会产流，但**无 redactor** ⇒ 闸口置 suppressed
  registry.register_tool_function_contextual("sec", replay_meta("sec", true),
      [](const std::unordered_map<std::string, std::string>&, const ToolCallContext& ctx) {
        if (ctx.stream_chunk) ctx.stream_chunk("live-secret");
        return nlohmann::json("terminal-secret");
      });

  NodeExecutor executor(registry, nullptr);
  BufferedStreamHandle sink;
  executor.set_stream_sink(&sink);   // 有 sink，但**不注入** redactor

  ToolCallNode node("/main/t", "sec", {}, {"result"});
  node.metadata["stream"] = true;
  Context ctx;
  executor.execute_node(&node, ctx);

  const std::string received = drain(sink);
  // 关键断言：既没有增量，也**没有**回放终态 —— 否则闸口等于制造泄漏
  REQUIRE(received.empty());
}

TEST_CASE("all-chunks-rejected does NOT trigger replay", "[policy][redaction][replay]") {
  ToolRegistry registry;
  registry.register_tool_function_contextual("sec2", replay_meta("sec2", true),
      [](const std::unordered_map<std::string, std::string>&, const ToolCallContext& ctx) {
        if (ctx.stream_chunk) ctx.stream_chunk("live-secret");
        return nlohmann::json("terminal-secret");
      });

  NodeExecutor executor(registry, nullptr);
  BufferedStreamHandle sink;
  executor.set_stream_sink(&sink);
  RecordingRedactor red;
  red.reject_all = true;          // 有 redactor，但拒绝所有块
  executor.set_stream_redactor(&red);

  ToolCallNode node("/main/t", "sec2", {}, {"result"});
  node.metadata["stream"] = true;
  Context ctx;
  executor.execute_node(&node, ctx);

  // offered > 0 ⇒ 不得回放（否则终态原文绕过「全部被拒」这个决定）
  REQUIRE(drain(sink).empty());
}

// ═══════════════════════════════════════════════════════════════════════════
// 第四层：`tool.execution.end` 的**流状态摘要**（design D8.1）
//
// ⚠️ 摘要与 `ok` / `error_code` **分开**表达 —— 后两个只描述**工具结果**，不得为流语义篡改。
// ⚠️ 省略条件（可判式）：无闸口活动 ⇒ **不加键** ⇒ 既有载荷逐字节不变。
// ═══════════════════════════════════════════════════════════════════════════
TEST_CASE("end payload carries stream summary only when the gate was active",
          "[policy][redaction][summary]") {
  auto bus = std::make_shared<InMemoryBus>();
  std::vector<nlohmann::json> ends;
  std::mutex mu;
  bus->subscribe("tool.execution.end", [&ends, &mu](const BusEvent& ev) {
    std::lock_guard<std::mutex> lock(mu);
    ends.push_back(ev.payload.data);
  });

  auto counters = std::make_shared<StreamGateCounters>();

  // A：无闸口活动（offered == 0 且未抑制）⇒ **不得**出现 stream 键（既有载荷不变）
  agenticdsl::detail::emit_tool_event(bus.get(), "tool.execution.end", "sess", "tool", "tc",
                                      true, 1, std::nullopt, nullptr, counters.get());
  // B：有闸口活动 ⇒ 必须出现 stream 键，且字段完整
  counters->offered.store(3);
  counters->emitted.store(2);
  counters->rejected.store(1);
  agenticdsl::detail::emit_tool_event(bus.get(), "tool.execution.end", "sess", "tool", "tc",
                                      true, 2, std::nullopt, nullptr, counters.get());
  bus->wait_for_drain();

  std::lock_guard<std::mutex> lock(mu);
  REQUIRE(ends.size() == 2);

  // A：无活动 ⇒ 无 stream 键（载荷逐字节不变的保证）
  REQUIRE_FALSE(ends[0].contains("stream"));
  REQUIRE(ends[0].contains("ok"));
  REQUIRE(ends[0].at("ok").get<bool>());

  // B：有活动 ⇒ 摘要四要素齐全
  REQUIRE(ends[1].contains("stream"));
  const auto& st = ends[1].at("stream");
  REQUIRE(st.at("emitted").get<std::uint64_t>() == 2);
  REQUIRE(st.at("rejected").get<std::uint64_t>() == 1);
  REQUIRE(st.at("suppressed").get<bool>() == false);
  REQUIRE(st.at("ruleset").get<std::string>() == "minimal-credential/v1");
  // ⚠️ 摘要**不**改动工具结果字段
  REQUIRE(ends[1].at("ok").get<bool>());
  REQUIRE_FALSE(ends[1].contains("error_code"));
}

// ── fail-closed 的**可读反馈**：不得静默 ──────────────────────────────────────
//
// 场景：用户写了 `stream: true` 却看不到增量 —— 必须知道原因（敏感 + 没注入闸口）。
// ⚠️ 若无这条，fail-closed 就只是「静默丢数据」，用户无从排查。
TEST_CASE("fail-closed emits a readable warning (not silent)", "[policy][redaction]") {
  ToolRegistry reg;
  register_emitter(reg, "t.warned", /*sensitive=*/true);

  std::ostringstream captured;
  auto* old_buf = std::cerr.rdbuf(captured.rdbuf());
  {
    Capture cap;  // 不注入 redactor ⇒ 触发抑制
    reg.call_tool_with_context("t.warned", {}, cap.ctx);
  }
  std::cerr.rdbuf(old_buf);  // 还原（必须还原，否则后续用例的输出被吞）

  const std::string text = captured.str();
  REQUIRE(text.find("t.warned") != std::string::npos);
  REQUIRE(text.find("sensitive") != std::string::npos);
  REQUIRE(text.find("fail-closed") != std::string::npos);
}
