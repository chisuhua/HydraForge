// tests/test_pdk_chat_session_route_matrix.cpp
// 功能描述：ADR-0095 v1.1 amendment D-A2 —— V1 路由兼容矩阵（126 格四态真值表）
//   + DefaultContract（kExpectedDefaultTurnLoop 字面量常量与三处生产缺省源对拍）
//   + V3 `false` 分支弃用信号断言
// 设计依据：docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md（D-A2 / D-A5）
//          docs/adr/adr-0095-default-loop-path-convergence.md（V1 / V3）
//          .rddf/improvements/loop-default-path-convergence.md（AC-1..AC-15）
// 最后修改日期：2026-12-31
#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/pdk/chat_session.h>
#include <common/llm/llm_types.h>
#include <common/tools/registry.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

using hydraforge::pdk::AgentConfig;
using hydraforge::pdk::ChatConfig;
using hydraforge::pdk::ChatResult;
using hydraforge::pdk::ChatSession;
using hydraforge::pdk::SessionConfig;

// V1 · 缺省格期望的**字面量**驱动常量（阶段 B 前 false）。
// ⚠ 严禁由 AgentConfig{} / ChatConfig::from_json 结果初始化（否则期望与实参同源 ⇒ 恒真式）。
constexpr bool kExpectedDefaultTurnLoop = false;

// V3 弃用信号的 topic（按名断言；不得以 `loop.` 开头 —— 不复活 `loop.*` 主题）。
constexpr const char* kDeprecationTopic = "chat.turn_loop.deprecated";

enum class SwitchForm { S1, S2, S3, S4, S5, S6, S7 };
enum class ProviderKind { NoProvider, L1, L3 };
enum class CapKind { CapMissing, CapTrue, CapFalse };
enum class MockKind { Mock, Real };

enum class RouteClass {
  kLegacy,
  kFailFastNoProvider,
  kFailFastCapabilityUnknown,
  kHarnessRun,
  kUnclassified,
};

struct RouteCell {
  const char* id;
  SwitchForm s;
  ProviderKind provider;
  CapKind cap;
  MockKind mock;
  // 期望列（来自 improvement 的 126 格行表；S1–S3 由 kExpectedDefaultTurnLoop 选列）。
  RouteClass expected_const_false;
  RouteClass expected_const_true;
};

// 126 格行表（逐行转写 `.rddf/improvements/loop-default-path-convergence.md` T0 设计稿）。
const RouteCell kCells[] = {
    {"S1/NoProvider/CapMissing/mock", SwitchForm::S1, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S1/NoProvider/CapMissing/real", SwitchForm::S1, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S1/NoProvider/CapTrue/mock", SwitchForm::S1, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S1/NoProvider/CapTrue/real", SwitchForm::S1, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S1/NoProvider/CapFalse/mock", SwitchForm::S1, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S1/NoProvider/CapFalse/real", SwitchForm::S1, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S1/L1/CapMissing/mock", SwitchForm::S1, ProviderKind::L1, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastCapabilityUnknown},
    {"S1/L1/CapMissing/real", SwitchForm::S1, ProviderKind::L1, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastCapabilityUnknown},
    {"S1/L1/CapTrue/mock", SwitchForm::S1, ProviderKind::L1, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S1/L1/CapTrue/real", SwitchForm::S1, ProviderKind::L1, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S1/L1/CapFalse/mock", SwitchForm::S1, ProviderKind::L1, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S1/L1/CapFalse/real", SwitchForm::S1, ProviderKind::L1, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S1/L3/CapMissing/mock", SwitchForm::S1, ProviderKind::L3, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastCapabilityUnknown},
    {"S1/L3/CapMissing/real", SwitchForm::S1, ProviderKind::L3, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastCapabilityUnknown},
    {"S1/L3/CapTrue/mock", SwitchForm::S1, ProviderKind::L3, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S1/L3/CapTrue/real", SwitchForm::S1, ProviderKind::L3, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S1/L3/CapFalse/mock", SwitchForm::S1, ProviderKind::L3, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S1/L3/CapFalse/real", SwitchForm::S1, ProviderKind::L3, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S2/NoProvider/CapMissing/mock", SwitchForm::S2, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S2/NoProvider/CapMissing/real", SwitchForm::S2, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S2/NoProvider/CapTrue/mock", SwitchForm::S2, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S2/NoProvider/CapTrue/real", SwitchForm::S2, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S2/NoProvider/CapFalse/mock", SwitchForm::S2, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S2/NoProvider/CapFalse/real", SwitchForm::S2, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S2/L1/CapMissing/mock", SwitchForm::S2, ProviderKind::L1, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastCapabilityUnknown},
    {"S2/L1/CapMissing/real", SwitchForm::S2, ProviderKind::L1, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastCapabilityUnknown},
    {"S2/L1/CapTrue/mock", SwitchForm::S2, ProviderKind::L1, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S2/L1/CapTrue/real", SwitchForm::S2, ProviderKind::L1, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S2/L1/CapFalse/mock", SwitchForm::S2, ProviderKind::L1, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S2/L1/CapFalse/real", SwitchForm::S2, ProviderKind::L1, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S2/L3/CapMissing/mock", SwitchForm::S2, ProviderKind::L3, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastCapabilityUnknown},
    {"S2/L3/CapMissing/real", SwitchForm::S2, ProviderKind::L3, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastCapabilityUnknown},
    {"S2/L3/CapTrue/mock", SwitchForm::S2, ProviderKind::L3, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S2/L3/CapTrue/real", SwitchForm::S2, ProviderKind::L3, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S2/L3/CapFalse/mock", SwitchForm::S2, ProviderKind::L3, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S2/L3/CapFalse/real", SwitchForm::S2, ProviderKind::L3, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S3/NoProvider/CapMissing/mock", SwitchForm::S3, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S3/NoProvider/CapMissing/real", SwitchForm::S3, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S3/NoProvider/CapTrue/mock", SwitchForm::S3, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S3/NoProvider/CapTrue/real", SwitchForm::S3, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S3/NoProvider/CapFalse/mock", SwitchForm::S3, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S3/NoProvider/CapFalse/real", SwitchForm::S3, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastNoProvider},
    {"S3/L1/CapMissing/mock", SwitchForm::S3, ProviderKind::L1, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastCapabilityUnknown},
    {"S3/L1/CapMissing/real", SwitchForm::S3, ProviderKind::L1, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastCapabilityUnknown},
    {"S3/L1/CapTrue/mock", SwitchForm::S3, ProviderKind::L1, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S3/L1/CapTrue/real", SwitchForm::S3, ProviderKind::L1, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S3/L1/CapFalse/mock", SwitchForm::S3, ProviderKind::L1, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S3/L1/CapFalse/real", SwitchForm::S3, ProviderKind::L1, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S3/L3/CapMissing/mock", SwitchForm::S3, ProviderKind::L3, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kFailFastCapabilityUnknown},
    {"S3/L3/CapMissing/real", SwitchForm::S3, ProviderKind::L3, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kFailFastCapabilityUnknown},
    {"S3/L3/CapTrue/mock", SwitchForm::S3, ProviderKind::L3, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S3/L3/CapTrue/real", SwitchForm::S3, ProviderKind::L3, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S3/L3/CapFalse/mock", SwitchForm::S3, ProviderKind::L3, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S3/L3/CapFalse/real", SwitchForm::S3, ProviderKind::L3, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kHarnessRun},
    {"S4/NoProvider/CapMissing/mock", SwitchForm::S4, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Mock, RouteClass::kFailFastNoProvider, RouteClass::kFailFastNoProvider},
    {"S4/NoProvider/CapMissing/real", SwitchForm::S4, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Real, RouteClass::kFailFastNoProvider, RouteClass::kFailFastNoProvider},
    {"S4/NoProvider/CapTrue/mock", SwitchForm::S4, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Mock, RouteClass::kFailFastNoProvider, RouteClass::kFailFastNoProvider},
    {"S4/NoProvider/CapTrue/real", SwitchForm::S4, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Real, RouteClass::kFailFastNoProvider, RouteClass::kFailFastNoProvider},
    {"S4/NoProvider/CapFalse/mock", SwitchForm::S4, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Mock, RouteClass::kFailFastNoProvider, RouteClass::kFailFastNoProvider},
    {"S4/NoProvider/CapFalse/real", SwitchForm::S4, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Real, RouteClass::kFailFastNoProvider, RouteClass::kFailFastNoProvider},
    {"S4/L1/CapMissing/mock", SwitchForm::S4, ProviderKind::L1, CapKind::CapMissing, MockKind::Mock, RouteClass::kFailFastCapabilityUnknown, RouteClass::kFailFastCapabilityUnknown},
    {"S4/L1/CapMissing/real", SwitchForm::S4, ProviderKind::L1, CapKind::CapMissing, MockKind::Real, RouteClass::kFailFastCapabilityUnknown, RouteClass::kFailFastCapabilityUnknown},
    {"S4/L1/CapTrue/mock", SwitchForm::S4, ProviderKind::L1, CapKind::CapTrue, MockKind::Mock, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S4/L1/CapTrue/real", SwitchForm::S4, ProviderKind::L1, CapKind::CapTrue, MockKind::Real, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S4/L1/CapFalse/mock", SwitchForm::S4, ProviderKind::L1, CapKind::CapFalse, MockKind::Mock, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S4/L1/CapFalse/real", SwitchForm::S4, ProviderKind::L1, CapKind::CapFalse, MockKind::Real, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S4/L3/CapMissing/mock", SwitchForm::S4, ProviderKind::L3, CapKind::CapMissing, MockKind::Mock, RouteClass::kFailFastCapabilityUnknown, RouteClass::kFailFastCapabilityUnknown},
    {"S4/L3/CapMissing/real", SwitchForm::S4, ProviderKind::L3, CapKind::CapMissing, MockKind::Real, RouteClass::kFailFastCapabilityUnknown, RouteClass::kFailFastCapabilityUnknown},
    {"S4/L3/CapTrue/mock", SwitchForm::S4, ProviderKind::L3, CapKind::CapTrue, MockKind::Mock, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S4/L3/CapTrue/real", SwitchForm::S4, ProviderKind::L3, CapKind::CapTrue, MockKind::Real, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S4/L3/CapFalse/mock", SwitchForm::S4, ProviderKind::L3, CapKind::CapFalse, MockKind::Mock, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S4/L3/CapFalse/real", SwitchForm::S4, ProviderKind::L3, CapKind::CapFalse, MockKind::Real, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S5/NoProvider/CapMissing/mock", SwitchForm::S5, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Mock, RouteClass::kFailFastNoProvider, RouteClass::kFailFastNoProvider},
    {"S5/NoProvider/CapMissing/real", SwitchForm::S5, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Real, RouteClass::kFailFastNoProvider, RouteClass::kFailFastNoProvider},
    {"S5/NoProvider/CapTrue/mock", SwitchForm::S5, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Mock, RouteClass::kFailFastNoProvider, RouteClass::kFailFastNoProvider},
    {"S5/NoProvider/CapTrue/real", SwitchForm::S5, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Real, RouteClass::kFailFastNoProvider, RouteClass::kFailFastNoProvider},
    {"S5/NoProvider/CapFalse/mock", SwitchForm::S5, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Mock, RouteClass::kFailFastNoProvider, RouteClass::kFailFastNoProvider},
    {"S5/NoProvider/CapFalse/real", SwitchForm::S5, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Real, RouteClass::kFailFastNoProvider, RouteClass::kFailFastNoProvider},
    {"S5/L1/CapMissing/mock", SwitchForm::S5, ProviderKind::L1, CapKind::CapMissing, MockKind::Mock, RouteClass::kFailFastCapabilityUnknown, RouteClass::kFailFastCapabilityUnknown},
    {"S5/L1/CapMissing/real", SwitchForm::S5, ProviderKind::L1, CapKind::CapMissing, MockKind::Real, RouteClass::kFailFastCapabilityUnknown, RouteClass::kFailFastCapabilityUnknown},
    {"S5/L1/CapTrue/mock", SwitchForm::S5, ProviderKind::L1, CapKind::CapTrue, MockKind::Mock, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S5/L1/CapTrue/real", SwitchForm::S5, ProviderKind::L1, CapKind::CapTrue, MockKind::Real, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S5/L1/CapFalse/mock", SwitchForm::S5, ProviderKind::L1, CapKind::CapFalse, MockKind::Mock, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S5/L1/CapFalse/real", SwitchForm::S5, ProviderKind::L1, CapKind::CapFalse, MockKind::Real, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S5/L3/CapMissing/mock", SwitchForm::S5, ProviderKind::L3, CapKind::CapMissing, MockKind::Mock, RouteClass::kFailFastCapabilityUnknown, RouteClass::kFailFastCapabilityUnknown},
    {"S5/L3/CapMissing/real", SwitchForm::S5, ProviderKind::L3, CapKind::CapMissing, MockKind::Real, RouteClass::kFailFastCapabilityUnknown, RouteClass::kFailFastCapabilityUnknown},
    {"S5/L3/CapTrue/mock", SwitchForm::S5, ProviderKind::L3, CapKind::CapTrue, MockKind::Mock, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S5/L3/CapTrue/real", SwitchForm::S5, ProviderKind::L3, CapKind::CapTrue, MockKind::Real, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S5/L3/CapFalse/mock", SwitchForm::S5, ProviderKind::L3, CapKind::CapFalse, MockKind::Mock, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S5/L3/CapFalse/real", SwitchForm::S5, ProviderKind::L3, CapKind::CapFalse, MockKind::Real, RouteClass::kHarnessRun, RouteClass::kHarnessRun},
    {"S6/NoProvider/CapMissing/mock", SwitchForm::S6, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/NoProvider/CapMissing/real", SwitchForm::S6, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/NoProvider/CapTrue/mock", SwitchForm::S6, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/NoProvider/CapTrue/real", SwitchForm::S6, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/NoProvider/CapFalse/mock", SwitchForm::S6, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/NoProvider/CapFalse/real", SwitchForm::S6, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/L1/CapMissing/mock", SwitchForm::S6, ProviderKind::L1, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/L1/CapMissing/real", SwitchForm::S6, ProviderKind::L1, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/L1/CapTrue/mock", SwitchForm::S6, ProviderKind::L1, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/L1/CapTrue/real", SwitchForm::S6, ProviderKind::L1, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/L1/CapFalse/mock", SwitchForm::S6, ProviderKind::L1, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/L1/CapFalse/real", SwitchForm::S6, ProviderKind::L1, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/L3/CapMissing/mock", SwitchForm::S6, ProviderKind::L3, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/L3/CapMissing/real", SwitchForm::S6, ProviderKind::L3, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/L3/CapTrue/mock", SwitchForm::S6, ProviderKind::L3, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/L3/CapTrue/real", SwitchForm::S6, ProviderKind::L3, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/L3/CapFalse/mock", SwitchForm::S6, ProviderKind::L3, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S6/L3/CapFalse/real", SwitchForm::S6, ProviderKind::L3, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/NoProvider/CapMissing/mock", SwitchForm::S7, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/NoProvider/CapMissing/real", SwitchForm::S7, ProviderKind::NoProvider, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/NoProvider/CapTrue/mock", SwitchForm::S7, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/NoProvider/CapTrue/real", SwitchForm::S7, ProviderKind::NoProvider, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/NoProvider/CapFalse/mock", SwitchForm::S7, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/NoProvider/CapFalse/real", SwitchForm::S7, ProviderKind::NoProvider, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/L1/CapMissing/mock", SwitchForm::S7, ProviderKind::L1, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/L1/CapMissing/real", SwitchForm::S7, ProviderKind::L1, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/L1/CapTrue/mock", SwitchForm::S7, ProviderKind::L1, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/L1/CapTrue/real", SwitchForm::S7, ProviderKind::L1, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/L1/CapFalse/mock", SwitchForm::S7, ProviderKind::L1, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/L1/CapFalse/real", SwitchForm::S7, ProviderKind::L1, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/L3/CapMissing/mock", SwitchForm::S7, ProviderKind::L3, CapKind::CapMissing, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/L3/CapMissing/real", SwitchForm::S7, ProviderKind::L3, CapKind::CapMissing, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/L3/CapTrue/mock", SwitchForm::S7, ProviderKind::L3, CapKind::CapTrue, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/L3/CapTrue/real", SwitchForm::S7, ProviderKind::L3, CapKind::CapTrue, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/L3/CapFalse/mock", SwitchForm::S7, ProviderKind::L3, CapKind::CapFalse, MockKind::Mock, RouteClass::kLegacy, RouteClass::kLegacy},
    {"S7/L3/CapFalse/real", SwitchForm::S7, ProviderKind::L3, CapKind::CapFalse, MockKind::Real, RouteClass::kLegacy, RouteClass::kLegacy},
};

bool default_driven(SwitchForm s) {
  return s == SwitchForm::S1 || s == SwitchForm::S2 || s == SwitchForm::S3;
}

RouteClass expected_route(const RouteCell& c) {
  if (default_driven(c.s)) {
    return kExpectedDefaultTurnLoop ? c.expected_const_true : c.expected_const_false;
  }
  return c.expected_const_false;  // S4–S7 与常量无关（两列相同）
}

/// 记录型 L1 provider（`set_llm_provider` 的入口）：只计 generate 次数。
class RecordingLlmProvider : public agenticdsl::ILLMProvider {
 public:
  std::atomic<int> generate_calls{0};

  std::expected<agenticdsl::GenerationResult, agenticdsl::LLMError> generate(
      const agenticdsl::GenerationRequest&, std::stop_token) override {
    generate_calls.fetch_add(1);
    agenticdsl::GenerationResult r;
    r.text = "route-matrix-response";
    r.finish_reason = "stop";
    return std::expected<agenticdsl::GenerationResult, agenticdsl::LLMError>{
        std::in_place, std::move(r)};
  }
  std::unique_ptr<agenticdsl::IGenerationStream> generate_stream(
      const agenticdsl::GenerationRequest&, std::stop_token) override {
    return nullptr;
  }
  std::vector<agenticdsl::ILLMProvider::ModelInfo> available_models() const override {
    return {};
  }
};

/// 记录型 L3 provider（`set_provider` 的入口）：只计 generate 次数。
class RecordingTurnProvider : public agenticdsl::ITurnProvider {
 public:
  std::atomic<int> generate_calls{0};

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&, std::stop_token) override {
    generate_calls.fetch_add(1);
    agenticdsl::TurnResponse r;
    r.ok = true;
    r.text = "route-matrix-response";
    r.finish_reason = "stop";
    return r;
  }
};

struct RouteObservation {
  int loop_run_calls = 0;
  std::string loop_mock_fallback;
  int harness_run_done = 0;
  int harness_run_error = 0;
  std::string harness_run_error_code;
  int provider_generate_calls = 0;
  bool success = false;
  std::string error_message;
};

/// 四个 JSON 配置文件的临时目录（S2 / S3 / S5 / S7 经 `ChatConfig::from_json` 路径）。
struct TempConfigFiles {
  std::filesystem::path dir;
  std::filesystem::path s2;
  std::filesystem::path s3;
  std::filesystem::path s5;
  std::filesystem::path s7;

  static void write_file(const std::filesystem::path& p, const std::string& content) {
    std::ofstream f(p);
    f << content;
  }

  TempConfigFiles() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    dir = std::filesystem::temp_directory_path() /
          ("hydraforge_route_matrix_" + std::to_string(stamp));
    std::filesystem::create_directories(dir);
    s2 = dir / "s2_no_agent_section.json";
    s3 = dir / "s3_empty_agent_section.json";
    s5 = dir / "s5_json_explicit_true.json";
    s7 = dir / "s7_json_explicit_false.json";
    write_file(s2, R"({"schema_version":"1.0","app_id":"pdk_chat_demo"})");
    write_file(s3, R"({"schema_version":"1.0","app_id":"pdk_chat_demo","agent":{}})");
    write_file(s5,
               R"({"schema_version":"1.0","app_id":"pdk_chat_demo","agent":{"enable_turn_loop":true}})");
    write_file(s7,
               R"({"schema_version":"1.0","app_id":"pdk_chat_demo","agent":{"enable_turn_loop":false}})");
  }
  ~TempConfigFiles() {
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
  }
  TempConfigFiles(const TempConfigFiles&) = delete;
  TempConfigFiles& operator=(const TempConfigFiles&) = delete;
};

AgentConfig agent_config_for(SwitchForm s, const TempConfigFiles& tc) {
  AgentConfig cfg;
  switch (s) {
    case SwitchForm::S1:
      break;  // C++ 缺省 `AgentConfig{}`（chat_session.h:174）
    case SwitchForm::S2:
      cfg = ChatConfig::from_json(tc.s2.string()).agent;  // JSON 无 agent 节
      break;
    case SwitchForm::S3:
      cfg = ChatConfig::from_json(tc.s3.string()).agent;  // JSON 空 agent 节 `{"agent":{}}`
      break;
    case SwitchForm::S4:
      cfg.enable_turn_loop = true;  // C++ 显式 true
      break;
    case SwitchForm::S5:
      cfg = ChatConfig::from_json(tc.s5.string()).agent;  // JSON 显式 true
      break;
    case SwitchForm::S6:
      cfg.enable_turn_loop = false;  // C++ 显式 false
      break;
    case SwitchForm::S7:
      cfg = ChatConfig::from_json(tc.s7.string()).agent;  // JSON 显式 false
      break;
  }
  return cfg;
}

RouteClass classify_cell(const RouteObservation& o, MockKind mock) {
  const std::string want_mock_fallback = (mock == MockKind::Mock) ? "true" : "false";
  if (o.loop_run_calls == 1 && o.loop_mock_fallback == want_mock_fallback &&
      o.harness_run_done == 0) {
    return RouteClass::kLegacy;
  }
  if (o.loop_run_calls == 0 && o.provider_generate_calls == 0 && o.harness_run_done == 0 &&
      !o.success && o.harness_run_error_code == "ProviderNotConfigured" &&
      o.error_message.find("enable_turn_loop") != std::string::npos) {
    return RouteClass::kFailFastNoProvider;
  }
  if (o.loop_run_calls == 0 && o.provider_generate_calls == 0 && o.harness_run_done == 0 &&
      !o.success && o.harness_run_error_code == "CapabilityUnknown") {
    return RouteClass::kFailFastCapabilityUnknown;
  }
  if (o.loop_run_calls == 0 && o.provider_generate_calls >= 1 && o.harness_run_done >= 1 &&
      o.success) {
    return RouteClass::kHarnessRun;
  }
  return RouteClass::kUnclassified;
}

/// 跑一格：每格**新建**隔离 fixture（禁跨格复用 ChatSession）。
RouteObservation run_one_cell(const RouteCell& cell, const TempConfigFiles& tc) {
  RouteObservation obs;
  agenticdsl::ToolRegistry registry;
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();

  {
    agenticdsl::ToolMetadata echo_meta;
    echo_meta.name = "demo/echo";
    echo_meta.description = "route-matrix echo stub";
    echo_meta.domain = "demo";
    registry.register_tool(
        "demo/echo", echo_meta,
        [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
          return nlohmann::json{{"ok", true}, {"echo", "stub"}};
        });
  }
  {
    agenticdsl::ToolMetadata loop_meta;
    loop_meta.name = "loop/run";
    loop_meta.description = "route-matrix recording loop/run stub";
    loop_meta.domain = "test";
    registry.register_tool(
        "loop/run", loop_meta,
        [&obs](const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
          obs.loop_run_calls += 1;
          auto it = args.find("mock_fallback");
          if (it != args.end()) obs.loop_mock_fallback = it->second;
          return nlohmann::json{{"ok", true},
                                {"response", "legacy-stub"},
                                {"steps", 1},
                                {"tokens_used", 0},
                                {"cost_usd", 0.0}};
        });
  }

  std::atomic<int> done{0};
  std::atomic<int> error_events{0};
  std::mutex err_mu;
  std::string err_code;
  bus->subscribe("harness.run.done",
                 [&done](const agenticdsl::BusEvent&) { done.fetch_add(1); });
  bus->subscribe("harness.run.error",
                 [&error_events, &err_mu, &err_code](const agenticdsl::BusEvent& ev) {
                   error_events.fetch_add(1);
                   std::lock_guard<std::mutex> lock(err_mu);
                   err_code = ev.payload.data.value("error_code", std::string{});
                 });

  AgentConfig cfg = agent_config_for(cell.s, tc);
  cfg.provider = (cell.mock == MockKind::Mock) ? "mock" : "deepseek";
  cfg.compaction_enabled = false;
  cfg.load_context_files = false;
  cfg.include_project_scope = false;
  SessionConfig sc;
  sc.persist_dir = "";
  sc.enable_input_thread = false;
  sc.enable_transcript = false;

  RecordingLlmProvider l1;
  auto l3 = std::make_shared<RecordingTurnProvider>();

  ChatSession session(nullptr, bus, &registry, cfg, sc);
  if (cell.provider == ProviderKind::L1) session.set_llm_provider(l1);
  if (cell.provider == ProviderKind::L3) session.set_provider(l3);
  if (cell.cap == CapKind::CapTrue) session.set_model_capabilities(true);
  if (cell.cap == CapKind::CapFalse) session.set_model_capabilities(false);

  const ChatResult res = session.chat("hello");
  bus->wait_for_drain();

  obs.harness_run_done = done.load();
  obs.harness_run_error = error_events.load();
  {
    std::lock_guard<std::mutex> lock(err_mu);
    obs.harness_run_error_code = err_code;
  }
  if (cell.provider == ProviderKind::L1) {
    obs.provider_generate_calls = l1.generate_calls.load();
  } else if (cell.provider == ProviderKind::L3) {
    obs.provider_generate_calls = l3->generate_calls.load();
  }
  obs.success = res.success;
  obs.error_message = res.error_message;
  return obs;
}

}  // namespace

TEST_CASE("V1 route matrix: 126 cells (7 switch forms x 3 providers x 3 capability x 2 mock)",
          "[pdk][chat_session][route-matrix]") {
  TempConfigFiles tc;

  int executed = 0;
  int unclassified = 0;
  int per_switch[7] = {0, 0, 0, 0, 0, 0, 0};
  SwitchForm current_group = kCells[0].s;
  std::map<ProviderKind, int> per_provider;
  std::map<CapKind, int> per_cap;
  std::map<MockKind, int> per_mock;
  std::map<RouteClass, int> per_expected_t1;
  std::set<std::string> ids;

  for (const auto& cell : kCells) {
    // 每组（按 S 形态）末尾断言本组实际执行格数 == 18（AC-2）。
    if (cell.s != current_group) {
      INFO("[AC-2] 每组末尾断言实际执行格数 == 18");
      CHECK(per_switch[static_cast<int>(current_group)] == 18);
      current_group = cell.s;
    }
    const std::string cell_id = cell.id;
    CAPTURE(cell_id);

    ids.insert(cell_id);
    const RouteObservation obs = run_one_cell(cell, tc);
    const RouteClass got = classify_cell(obs, cell.mock);

    if (got == RouteClass::kUnclassified) unclassified += 1;
    INFO("[AC-3] 每格归类且仅归类为 4 态之一");
    CHECK(got != RouteClass::kUnclassified);
    INFO("[AC-3] 观测路由 == 期望（由 kExpectedDefaultTurnLoop 驱动缺省格）");
    CHECK(got == expected_route(cell));

    if (got == RouteClass::kLegacy) {
      INFO("[AC-3] legacy 路径仍可用（success == true）");
      CHECK(obs.success);
      CHECK(obs.harness_run_error == 0);
    } else if (got == RouteClass::kFailFastNoProvider) {
      INFO("[AC-3] fail-fast 错误信息含 enable_turn_loop");
      CHECK(obs.error_message.find("enable_turn_loop") != std::string::npos);
    } else if (got == RouteClass::kFailFastCapabilityUnknown) {
      INFO("[AC-3] capability 未知 fail-fast 带可读信息");
      CHECK_FALSE(obs.error_message.empty());
    } else if (got == RouteClass::kHarnessRun) {
      INFO("[AC-3] harness 路径成功");
      CHECK(obs.success);
    }

    executed += 1;
    per_switch[static_cast<int>(cell.s)] += 1;
    per_provider[cell.provider] += 1;
    per_cap[cell.cap] += 1;
    per_mock[cell.mock] += 1;
    per_expected_t1[cell.expected_const_false] += 1;
  }

  INFO("[AC-3] 未归类计数 == 0");
  CHECK(unclassified == 0);
  INFO("[AC-2] 循环 0 次即失败 / 实际执行格数 == 126");
  CHECK(executed == 126);
  INFO("[AC-2] cell_id 去重后 126");
  CHECK(ids.size() == 126);
  INFO("[AC-2] 按 S 分维计数（S1..S7 各 18）");
  for (int i = 0; i < 7; ++i) CHECK(per_switch[i] == 18);
  INFO("[AC-2] 按 provider 分维计数（各 42）");
  CHECK(per_provider[ProviderKind::NoProvider] == 42);
  CHECK(per_provider[ProviderKind::L1] == 42);
  CHECK(per_provider[ProviderKind::L3] == 42);
  INFO("[AC-2] 按能力位分维计数（各 42）");
  CHECK(per_cap[CapKind::CapMissing] == 42);
  CHECK(per_cap[CapKind::CapTrue] == 42);
  CHECK(per_cap[CapKind::CapFalse] == 42);
  INFO("[AC-2] 按 mock 分维计数（各 63）");
  CHECK(per_mock[MockKind::Mock] == 63);
  CHECK(per_mock[MockKind::Real] == 63);
  INFO("[AC-2] 按 T1 基线期望态分布（legacy 90 / FNP 12 / FCU 8 / HR 16）");
  CHECK(per_expected_t1[RouteClass::kLegacy] == 90);
  CHECK(per_expected_t1[RouteClass::kFailFastNoProvider] == 12);
  CHECK(per_expected_t1[RouteClass::kFailFastCapabilityUnknown] == 8);
  CHECK(per_expected_t1[RouteClass::kHarnessRun] == 16);
}

TEST_CASE("V1 DefaultContract: literal constant vs three production default sources",
          "[pdk][chat_session][route-matrix][default-contract]") {
  TempConfigFiles tc;
  const ChatConfig s2 = ChatConfig::from_json(tc.s2.string());
  const ChatConfig s3 = ChatConfig::from_json(tc.s3.string());

  // 四处相等（任一漂移即 FAIL）：常量 == S1 == S2 == S3；3 条断言全执行。
  CHECK(kExpectedDefaultTurnLoop == AgentConfig{}.enable_turn_loop);
  CHECK(kExpectedDefaultTurnLoop == s2.agent.enable_turn_loop);
  CHECK(kExpectedDefaultTurnLoop == s3.agent.enable_turn_loop);
}

TEST_CASE("V3: enable_turn_loop=false emits a deprecation signal; true does not",
          "[pdk][chat_session][route-matrix][v3]") {
  struct SignalOut {
    int signals = 0;
    bool payload_flag = true;
    int loop_prefix_events = 0;
    bool success = false;
    std::string error_code;
  };

  auto run_case = [](bool enable_turn_loop) -> SignalOut {
    SignalOut out;
    agenticdsl::ToolRegistry registry;
    auto bus = std::make_shared<agenticdsl::InMemoryBus>();

    agenticdsl::ToolMetadata loop_meta;
    loop_meta.name = "loop/run";
    loop_meta.description = "v3 signal stub";
    loop_meta.domain = "test";
    registry.register_tool(
        "loop/run", loop_meta,
        [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
          return nlohmann::json{{"ok", true}, {"response", "stub"}, {"steps", 1},
                                {"tokens_used", 0}, {"cost_usd", 0.0}};
        });

    std::atomic<int> signals{0};
    std::atomic<bool> payload_flag{true};
    std::atomic<int> loop_prefix{0};
    bus->subscribe(kDeprecationTopic, [&signals, &payload_flag](const agenticdsl::BusEvent& ev) {
      signals.fetch_add(1);
      payload_flag.store(ev.payload.data.value("enable_turn_loop", true));
    });
    // `loop.*` 主题不得复活（ADR-0090 §2.6 已退役）。
    bus->subscribe("loop.*", [&loop_prefix](const agenticdsl::BusEvent&) {
      loop_prefix.fetch_add(1);
    });

    AgentConfig cfg;
    cfg.enable_turn_loop = enable_turn_loop;
    cfg.compaction_enabled = false;
    cfg.load_context_files = false;
    cfg.include_project_scope = false;
    SessionConfig sc;
    sc.persist_dir = "";
    sc.enable_input_thread = false;
    sc.enable_transcript = false;

    auto prov = std::make_shared<RecordingTurnProvider>();
    ChatSession session(nullptr, bus, &registry, cfg, sc);
    if (enable_turn_loop) {
      session.set_provider(prov);
      session.set_model_capabilities(true);
    }

    const ChatResult res = session.chat("hello");
    bus->wait_for_drain();

    out.signals = signals.load();
    out.payload_flag = payload_flag.load();
    out.loop_prefix_events = loop_prefix.load();
    out.success = res.success;
    out.error_code = res.error_code;
    return out;
  };

  // 有效值 false ⇒ 发 1 次信号，legacy 路径仍可用，success / error_code 不被改动。
  const SignalOut off = run_case(false);
  CHECK(off.signals == 1);
  CHECK(off.payload_flag == false);
  CHECK(off.loop_prefix_events == 0);
  CHECK(off.success);
  CHECK(off.error_code.empty());

  // 有效值 true ⇒ 不发信号。
  const SignalOut on = run_case(true);
  CHECK(on.signals == 0);
  CHECK(on.loop_prefix_events == 0);
  CHECK(on.success);
  CHECK(on.error_code.empty());

  // 信号 topic 不得是 `loop.*` 族（不复活）
  CHECK(std::string(kDeprecationTopic).rfind("loop.", 0) != 0);
}
