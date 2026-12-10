// tests/test_tool_sensitivity.cpp
// 功能描述：工具「输出敏感性」判定（change 2026-12-10-stream-sensitive-tool-classification）
//
// 覆盖映射（proposal AC）：
//   AC-2  判定是唯一入口且**返回依据**（不是裸 bool）
//   AC-3  **未声明 ⇒ 按敏感处理**（fail-safe）；唯一的放行通道是显式声明 false
//   AC-4  真实工具标注：shell/exec（真流式生产者）、shell/env（read_only 但输出即环境变量）、
//         shell/which（对照组：显式声明非敏感）
//   AC-6  零行为变更（本文件不触碰流式路径；由既有 test_tool_stream_update / test_stream_runtime 钉住）
//
// ⚠️ 本文件**不**断言「不敏感 = 安全」：显式 false 只表示「作者确认过」，不是内容审计。
// ⚠️ 本文件**不**按 category 推断敏感性 —— 那正是 design D2 否决过的错误（`fs/read` / `shell/env`
//    都是 ReadOnly 却最可能读出秘密）。
#include "catch_amalgamated.hpp"

#include "agenticdsl/plugin/plugin_loader.h"
#include "common/policy/execution_policy.h"
#include "common/tools/registry.h"
#include "test_helpers/repo_paths.h"

#include <string>
#include <utility>
#include <vector>

using namespace agenticdsl;

namespace {

ToolMetadata base_meta(std::string name, ToolCategory cat) {
  ToolMetadata m;
  m.name = std::move(name);
  m.category = cat;
  return m;  // sensitive_output 保持 nullopt（未声明）
}

// ── 真实 ShellTools 插件 fixture（loader 必须活到取完 metadata：dlclose 在 dtor） ──
class ShellToolsPlugin {
 public:
  bool load() {
    const std::string dir = agenticdsl::test::plugin_dir("shell_tools");
    setenv("HYDRAFORGE_PLUGIN_PATH", dir.c_str(), 1);
    const std::string so = dir + "libShellTools.so";
    if (!loader.load_so(so, registry)) {
      WARN("ShellTools .so not found at " << so << " — skipping real-metadata assertions");
      return false;
    }
    return registry.has_tool("shell/exec");
  }

  // list_metadata() 返回副本 ⇒ 缓存到成员再返回指针（避免悬垂）
  const ToolMetadata* find(const std::string& name) {
    for (const auto& kv : registry.list_metadata()) {
      if (kv.first == name) {
        cached_ = kv.second;
        return &cached_;
      }
    }
    return nullptr;
  }

  ::hydraforge::PluginLoader loader;
  ToolRegistry registry;

 private:
  ToolMetadata cached_;
};

}  // namespace

// ── AC-2 / AC-3：显式声明双向 + 未声明按敏感 ─────────────────────────────────────────────
TEST_CASE("explicit sensitive_output decides both directions", "[policy][sensitivity]") {
  SECTION("explicit true on a ReadOnly tool ⇒ sensitive(kExplicitTrue)") {
    auto m = base_meta("t.read.secret", ToolCategory::ReadOnly);
    m.sensitive_output = true;
    const auto r = classify_tool_sensitivity(m);
    REQUIRE(r.sensitive);
    REQUIRE(r.basis == SensitivityBasis::kExplicitTrue);
  }

  SECTION("explicit false on an Execute tool ⇒ NOT sensitive(kExplicitFalse)") {
    auto m = base_meta("t.exec.audited", ToolCategory::Execute);
    m.sensitive_output = false;
    // ⚠️ 若实现按 category 兜底（Execute ⇒ 敏感），本用例会得到 true ⇒ 变红。
    //    「显式 false 是唯一放行通道」就是靠这一格钉住的。
    const auto r = classify_tool_sensitivity(m);
    REQUIRE_FALSE(r.sensitive);
    REQUIRE(r.basis == SensitivityBasis::kExplicitFalse);
  }
}

TEST_CASE("undeclared tools default to sensitive (fail-safe, not category-based)",
          "[policy][sensitivity]") {
  SECTION("ReadOnly + undeclared ⇒ sensitive(kUndeclared)") {
    // 反例锚点：fs/read 与 shell/env 都是 ReadOnly。若按 category 推断「只读 ⇒ 安全」，
    // 这里会得到 false —— 那正是最可能读出秘密的一类工具被静默放行。
    const auto m = base_meta("t.read.undeclared", ToolCategory::ReadOnly);
    const auto r = classify_tool_sensitivity(m);
    REQUIRE(r.sensitive);
    REQUIRE(r.basis == SensitivityBasis::kUndeclared);
  }

  SECTION("every category is sensitive when undeclared") {
    for (auto cat : {ToolCategory::ReadOnly, ToolCategory::WriteFile, ToolCategory::Execute,
                     ToolCategory::Network, ToolCategory::StateModify}) {
      const auto m = base_meta("t.any", cat);
      const auto r = classify_tool_sensitivity(m);
      REQUIRE(r.sensitive);
      REQUIRE(r.basis == SensitivityBasis::kUndeclared);
    }
  }

  SECTION("open_world does not create a non-sensitive path") {
    auto m = base_meta("t.net", ToolCategory::Network);
    m.open_world = true;
    const auto r = classify_tool_sensitivity(m);
    REQUIRE(r.sensitive);  // 仍是 kUndeclared —— 没有任何「按注解推断放行」的分支
    REQUIRE(r.basis == SensitivityBasis::kUndeclared);
  }
}

// ── AC-4：真实注册元数据（不是手搓结构体 —— 防止测试与生产注册值脱节） ─────────────────────
TEST_CASE("real shell_tools metadata is classified as expected", "[policy][sensitivity]") {
  ShellToolsPlugin plugin;
  if (!plugin.load()) {
    WARN("ShellTools plugin unavailable — real-metadata assertions skipped");
    SUCCEED("ShellTools plugin unavailable (see WARN above)");
    return;
  }

  SECTION("shell/exec ⇒ sensitive (真流式生产者 + 输出不可控)") {
    const auto* m = plugin.find("shell/exec");
    REQUIRE(m != nullptr);
    const auto r = classify_tool_sensitivity(*m);
    REQUIRE(r.sensitive);
    REQUIRE(r.basis == SensitivityBasis::kExplicitTrue);
  }

  SECTION("shell/env ⇒ sensitive (read_only, but its output IS the environment)") {
    const auto* m = plugin.find("shell/env");
    REQUIRE(m != nullptr);
    REQUIRE(m->read_only);      // 反例锚点：read_only 不能推出「安全」
    REQUIRE_FALSE(m->open_world);
    const auto r = classify_tool_sensitivity(*m);
    REQUIRE(r.sensitive);
    REQUIRE(r.basis == SensitivityBasis::kExplicitTrue);
  }

  SECTION("shell/which ⇒ NOT sensitive (control case, explicit false)") {
    const auto* m = plugin.find("shell/which");
    REQUIRE(m != nullptr);
    const auto r = classify_tool_sensitivity(*m);
    // 对照组：证明「显式 false」这条放行通道真实可用，且三个 basis 都被覆盖到。
    REQUIRE_FALSE(r.sensitive);
    REQUIRE(r.basis == SensitivityBasis::kExplicitFalse);
  }
}
