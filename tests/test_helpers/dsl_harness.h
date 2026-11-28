// tests/test_helpers/dsl_harness.h
// DSL 运行时测试脚手架：构造 DSL、创建引擎、脚本化 mock provider、语义断言、已知缺陷翻转。
// 设计依据: .rddf/improvements/dsl-test-first-harness.md（Phase 0.7 测试先行）
// 约束: 只做 helper，不修改生产代码；断言失败时给出路径/上下文便于定位。
#pragma once

#include "catch_amalgamated.hpp"
#include "core/engine.h"
#include "common/llm/mock_provider.h"
#include "agenticdsl/contract/i_llm_provider_decorator.h"

#include <algorithm>
#include <filesystem>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace dsl {

// 已知缺陷标记：测试"必须失败"。缺陷修好后 Catch2 会报 unexpected pass → 强制更新
// tests/DSL_KNOWN_DEFECTS.md 并移除标记。
// 用法: TEST_CASE("...", "[dsl-runtime]" KNOWN_DEFECT("<id>"))
#define KNOWN_DEFECT(id) "[!shouldfail][known-defect:" id "]"

// ── DSL 构造 ────────────────────────────────────────────────────────────────
// 生成一个 /main 子图。nodes 为 YAML 节点列表（保持调用方缩进），meta 为 /__meta__ 内容。
inline std::string graph(const std::string& nodes, const std::string& meta = "") {
  std::string s;
  if (!meta.empty()) {
    s += "### AgenticDSL `/__meta__`\n```yaml\n# --- BEGIN AgenticDSL ---\n" +
         meta + "\n# --- END AgenticDSL ---\n```\n\n";
  }
  s += "### AgenticDSL `/main`\n```yaml\n# --- BEGIN AgenticDSL ---\n"
       "graph_type: subgraph\nnodes:\n" + nodes +
       "\n# --- END AgenticDSL ---\n```\n";
  return s;
}

// 生成一个动态子图块（/dynamic/<id>），用于 generate_subgraph 的 mock 响应。
inline std::string dynamic_graph(const std::string& id, const std::string& nodes) {
  return "### AgenticDSL `/dynamic/" + id +
         "`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\nnodes:\n" +
         nodes + "\n# --- END AgenticDSL ---\n```\n";
}

// 生成多图 DSL：graph_name → 节点列表（第一个通常是 "/main"）。
inline std::string graph_multi(
    const std::vector<std::pair<std::string, std::string>>& graphs) {
  std::string s;
  for (const auto& [name, nodes] : graphs) {
    s += "### AgenticDSL `" + name +
         "`\n```yaml\n# --- BEGIN AgenticDSL ---\ngraph_type: subgraph\nnodes:\n" +
         nodes + "\n# --- END AgenticDSL ---\n```\n\n";
  }
  return s;
}

// 生成"多节点块但缺 graph_type"的响应（用于解析器的已知缺陷用例）。
inline std::string dynamic_graph_without_type(const std::string& id, const std::string& nodes) {
  return "### AgenticDSL `/dynamic/" + id +
         "`\n```yaml\n# --- BEGIN AgenticDSL ---\nnodes:\n" + nodes +
         "\n# --- END AgenticDSL ---\n```\n";
}

// ── 引擎 + mock provider 封装 ───────────────────────────────────────────────
class Harness {
 public:
  explicit Harness(const std::string& markdown, agenticdsl::Context ctx = {})
      : ctx_(std::move(ctx)) {
    engine_ = agenticdsl::DSLEngine::from_markdown(markdown);
    REQUIRE(engine_ != nullptr);
  }

  // 取出内部 MockLLMProvider（自动解 CostTrackingDecorator 等装饰层）。
  agenticdsl::MockLLMProvider& mock() {
    auto* p = engine_->get_llm_provider();
    REQUIRE(p != nullptr);
    if (auto* m = dynamic_cast<agenticdsl::MockLLMProvider*>(p)) {
      return *m;
    }
    if (auto* d = dynamic_cast<agenticdsl::ILLMProviderDecorator*>(p)) {
      auto* inner = dynamic_cast<agenticdsl::MockLLMProvider*>(d->inner());
      REQUIRE(inner != nullptr);
      return *inner;
    }
    FAIL("provider is neither MockLLMProvider nor a decorator wrapping one");
    // 不可达；仅用于满足返回类型
    static agenticdsl::MockLLMProvider fallback;
    return fallback;
  }

  // 执行一次 run；traces 同步刷新。
  agenticdsl::ExecutionResult run() {
    auto result = engine_->run(ctx_);
    traces_ = engine_->get_last_traces();
    return result;
  }

  agenticdsl::DSLEngine& engine() { return *engine_; }
  agenticdsl::Context& ctx() { return ctx_; }

  const std::vector<agenticdsl::TraceRecord>& traces() const { return traces_; }

  std::vector<std::string> trace_paths() const {
    std::vector<std::string> out;
    for (const auto& t : traces_) out.push_back(t.node_path);
    return out;
  }

  int trace_count(const std::string& path) const {
    return static_cast<int>(std::count_if(
        traces_.begin(), traces_.end(),
        [&](const agenticdsl::TraceRecord& t) { return t.node_path == path; }));
  }

  bool has_trace(const std::string& path) const { return trace_count(path) > 0; }

 private:
  std::unique_ptr<agenticdsl::DSLEngine> engine_;
  agenticdsl::Context ctx_;
  std::vector<agenticdsl::TraceRecord> traces_;
};

// ── 语义断言 ────────────────────────────────────────────────────────────────
inline std::string join_paths(const std::vector<std::string>& paths) {
  std::string s;
  for (const auto& p : paths) { if (!s.empty()) s += ","; s += p; }
  return s;
}

inline void expect_trace_has(const Harness& h, const std::string& path) {
  INFO("trace paths: " << join_paths(h.trace_paths()));
  REQUIRE(h.has_trace(path));
}

inline void expect_trace_missing(const Harness& h, const std::string& path) {
  INFO("trace paths: " << join_paths(h.trace_paths()));
  REQUIRE_FALSE(h.has_trace(path));
}

inline void expect_trace_count(const Harness& h, const std::string& path, int n) {
  INFO("trace paths: " << join_paths(h.trace_paths()));
  REQUIRE(h.trace_count(path) == n);
}

// 成功断言（带 message 诊断）
inline void require_ok(const agenticdsl::ExecutionResult& r) {
  INFO("message: " << r.message);
  REQUIRE(r.success);
}

inline void expect_failed_with(const agenticdsl::ExecutionResult& r,
                               const std::string& needle) {
  INFO("message: " << r.message);
  REQUIRE_FALSE(r.success);
  REQUIRE(r.message.find(needle) != std::string::npos);
}

// 断言 message 的未执行集合包含指定路径（结构性断言，不依赖文案顺序）。
inline void expect_unexecuted(const agenticdsl::ExecutionResult& r,
                              const std::vector<std::string>& paths) {
  INFO("message: " << r.message);
  REQUIRE(r.message.find("Unexecuted") != std::string::npos);
  for (const auto& p : paths) {
    REQUIRE(r.message.find("\"" + p + "\"") != std::string::npos);
  }
}

// ── 临时目录 ────────────────────────────────────────────────────────────────
class TempDir {
 public:
  TempDir() {
    std::random_device rd;
    auto base = std::filesystem::temp_directory_path() /
                ("hydraforge-dsl-test-" + std::to_string(rd()));
    std::filesystem::create_directories(base);
    path_ = base;
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }
  const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
};

}  // namespace dsl
