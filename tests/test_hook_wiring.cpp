// tests/test_hook_wiring.cpp
// ADR-0069 §8.1「可观测性」：hook 装配自检。
//
// 覆盖两个**不同**的治理倒置（只查第一个会漏掉第二个）：
//   ① 插件导出 pdk_register_hooks，但宿主没注入 registry（插件治理意图静默作废）；
//   ② registry 已注入，但 chat / command 某条执行路径没有 coordinator
//      （该路径的 hook 静默不触发）。
#include "catch_amalgamated.hpp"

#include "common/tools/hook_wiring.h"

#include <algorithm>
#include <string>
#include <vector>

using agenticdsl::HookWiringState;
using agenticdsl::check_hook_wiring;

namespace {

bool has_warning_containing(const std::vector<std::string>& warnings,
                            const std::string& needle) {
  return std::any_of(warnings.begin(), warnings.end(),
                     [&needle](const std::string& w) {
                       return w.find(needle) != std::string::npos;
                     });
}

HookWiringState complete_wiring() {
  HookWiringState s;
  s.has_host_registry = true;
  s.loaded_plugin_exports_hooks = true;
  s.chat_path_has_tool_backend = true;
  s.command_path_has_coordinator = true;
  return s;
}

}  // namespace

TEST_CASE("hook wiring: complete assembly produces no warnings", "[hook-wiring]") {
  REQUIRE(check_hook_wiring(complete_wiring()).empty());
}

TEST_CASE("hook wiring: no hooks anywhere is not a wiring problem", "[hook-wiring]") {
  // 完全没有 hook：宿主不构造 registry、插件也不导出 hook 符号 ⇒ 这是合法的「零 hook」配置。
  HookWiringState s;
  s.has_host_registry = false;
  s.loaded_plugin_exports_hooks = false;
  s.chat_path_has_tool_backend = false;
  s.command_path_has_coordinator = false;
  REQUIRE(check_hook_wiring(s).empty());
}

TEST_CASE("hook wiring: plugin exports hooks but registry not injected warns", "[hook-wiring]") {
  HookWiringState s = complete_wiring();
  s.has_host_registry = false;
  const auto warnings = check_hook_wiring(s);
  REQUIRE(warnings.size() == 1);
  REQUIRE(has_warning_containing(warnings, "no IToolHookRegistry"));
}

TEST_CASE("hook wiring: registry injected but chat path lacks backend warns", "[hook-wiring]") {
  // 第二种治理倒置：只查「registry 未注入」的自检发现不了这一种。
  HookWiringState s = complete_wiring();
  s.chat_path_has_tool_backend = false;
  const auto warnings = check_hook_wiring(s);
  REQUIRE(warnings.size() == 1);
  REQUIRE(has_warning_containing(warnings, "chat path has no tool backend"));
}

TEST_CASE("hook wiring: registry injected but command path lacks coordinator warns",
          "[hook-wiring]") {
  HookWiringState s = complete_wiring();
  s.command_path_has_coordinator = false;
  const auto warnings = check_hook_wiring(s);
  REQUIRE(warnings.size() == 1);
  REQUIRE(has_warning_containing(warnings, "command/DSL path has no"));
}

TEST_CASE("hook wiring: both missing execution paths produce two warnings", "[hook-wiring]") {
  HookWiringState s = complete_wiring();
  s.chat_path_has_tool_backend = false;
  s.command_path_has_coordinator = false;
  const auto warnings = check_hook_wiring(s);
  REQUIRE(warnings.size() == 2);
  REQUIRE(has_warning_containing(warnings, "chat path"));
  REQUIRE(has_warning_containing(warnings, "command/DSL path"));
}
