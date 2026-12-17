// tests/test_pdk_chat_session_trust_cli.cpp
// 功能描述：`--trust` 三态 + `--yolo` 默认关 + 未信任提示可读性（Pi 4.3 / AC-4 / AC-5 / AC-6）
//
// 判据来源：proposal 的 AC-4（决策顺序可测）/ AC-5（落点用户级）/ AC-6（`--yolo` 默认关）。
// AC-4 的**决策顺序**已由 `tests/test_project_trust.cpp` 覆盖（纯判定层）；
// 本文件覆盖的是**CLI 解析 → AgentConfig → 发现层**这条链路的接线正确性。
//
// 作者：HydraForge Pi 对齐 Phase 4.3
// 最后修改日期：2026-12-07

#include "catch_amalgamated.hpp"

#include <string>
#include <vector>

#include "cli_args_parser.h"

#include <agenticdsl/pdk/chat_session.h>

using pdk_chat_demo::parse_cli_args;

namespace {

/// 用一组参数调用解析器（argv[0] 固定为程序名）。
struct Parsed {
  bool ok = false;
  pdk_chat_demo::CliOptions options;
};

Parsed parse(std::vector<std::string> args) {
  std::vector<std::string> all{"pdk_chat_demo"};
  all.insert(all.end(), args.begin(), args.end());
  std::vector<char*> argv;
  argv.reserve(all.size());
  for (auto& a : all) argv.push_back(a.data());
  const auto result = parse_cli_args(static_cast<int>(argv.size()), argv.data());
  return Parsed{result.ok, result.options};
}

}  // namespace

// ==================== AC-6：`--yolo` 默认关 ====================

TEST_CASE("AC-6: --yolo defaults to off and is only on when passed", "[trust][ac6][cli]") {
  SECTION("不给 --yolo ⇒ false（危险工具走审批）") {
    const auto parsed = parse({"--mock"});
    REQUIRE(parsed.ok);
    REQUIRE_FALSE(parsed.options.yolo);
  }

  SECTION("给 --yolo ⇒ true（显式逃生口）") {
    const auto parsed = parse({"--mock", "--yolo"});
    REQUIRE(parsed.ok);
    REQUIRE(parsed.options.yolo);
  }
}

// ==================== AC-4：`--trust` 三态 ====================

TEST_CASE("AC-4: --trust carries the CLI decision through parsing", "[trust][ac4][cli]") {
  SECTION("不给 --trust ⇒ 空串（= 没给，走已存决策/询问）") {
    const auto parsed = parse({"--mock"});
    REQUIRE(parsed.ok);
    REQUIRE(parsed.options.trust.empty());
  }

  SECTION("--trust trusted ⇒ 字面量保留") {
    const auto parsed = parse({"--mock", "--trust", "trusted"});
    REQUIRE(parsed.ok);
    REQUIRE(parsed.options.trust == "trusted");
  }

  SECTION("--trust untrusted ⇒ 字面量保留") {
    const auto parsed = parse({"--mock", "--trust", "untrusted"});
    REQUIRE(parsed.ok);
    REQUIRE(parsed.options.trust == "untrusted");
  }

  SECTION("非法值：**解析期放行、main 侧 fail-fast**（不静默当成'没给'）") {
    // 解析器只搬字面量；值域校验在 main 的信任判定段做 —— 那里对未知字面量
    // **报错并以退出码 1 结束**（`[main] Error: --trust '...' is not one of trusted|untrusted`）。
    // ⚠️ 为什么不静默忽略：会让用户以为 `--trust yes` 生效了，实际走默认不信任 ——
    //    "以为生效"与"实际没生效"不一致，与本仓策略文件加载同口径（fail-fast）。
    const auto parsed = parse({"--mock", "--trust", "maybe"});
    REQUIRE(parsed.ok);                        // 解析层不拦
    REQUIRE(parsed.options.trust == "maybe");  // 原样交给 main 去拒绝
  }
}

// ==================== 参数表位置稳定性（表尾追加，既有下标不漂移） ====================

TEST_CASE("cli table: trust and yolo are appended at the tail", "[trust][cli]") {
  const auto& table = pdk_chat_demo::cli_flag_declarations();
  REQUIRE(table.size() == 17);
  REQUIRE(table[14].long_name == "trust");
  REQUIRE(table[14].value_kind == pdk_chat_demo::CliValueKind::string);
  REQUIRE(table[14].value_name == "trusted|untrusted");
  REQUIRE(table[15].long_name == "yolo");
  REQUIRE(table[15].value_kind == pdk_chat_demo::CliValueKind::flag);
  REQUIRE(table[16].long_name == "enable-streaming");
  REQUIRE(table[16].value_kind == pdk_chat_demo::CliValueKind::flag);
}

// ==================== AC-5 的配置通道（不是信任来源） ====================

TEST_CASE("AC-5: config.json can only DISABLE project scope, never grant trust",
          "[trust][ac5]") {
  // 判据是**设计事实**：`include_project_scope` 在 AgentConfig 上默认 true；
  // config.json 的 `agent.include_project_scope`（库侧解析，`chat_session.cpp:157`）
  // 只提供「宿主显式关闭项目级发现」的通道，**不是信任来源** ——
  // 项目内文件是被审对象，不能自带通行证。
  // ⚠️ 生产入口（demo）用信任判定**无条件覆写**该值 ⇒ demo 里这个键完全无效。
  //
  // 这里断言默认值（接线契约），信任判定链路由 test_project_trust.cpp 覆盖。
  hydraforge::pdk::AgentConfig cfg;
  REQUIRE(cfg.include_project_scope);  // 默认 true = 既有行为
}
