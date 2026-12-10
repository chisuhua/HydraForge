// tests/test_tool_result_value_semantics.cpp
// ToolResult「终态值信封」守卫 —— ADR-0072 v1.1 amendment D1 的**语义层**判据
//
// 背景（2026-12-09）：ADR-0072 §D1 的 as-designed 清单要求 `ToolResult.stream_handle`
// （拉式句柄）。authority 裁决（amendment D1）= `ToolResult` **保持终态值信封**，
// **不承载活跃消费资源**。本文件是该决策的**可执行守卫**，分四层：
//
//   L1（编译期）：可拷贝 + 可赋值 ⇒ 挡住 `std::unique_ptr` 一类成员
//   L2（运行时）：拷贝独立性 ⇒ 挡住「共享状态被复制多份」
//   L3（运行时）：JSON round-trip 等价 ⇒ 守住「终态 / 可序列化」属性
//   L4（编译期）：**成员类型白名单** —— 对 `ToolResult` 的每个现成员 `static_assert(!is_smart_ptr_v<...>)`
//      ⇒ 把「已枚举成员上的 `shared_ptr`」从「只靠词法层」升级为编译期可拦（2026-12-10 加）
//
// ⚠️ **判据强度的诚实边界**（不要过度宣称）：
//   · L1/L2 挡不住「把活跃资源藏进一个可拷贝的包装里」（如 `std::shared_ptr<IStreamHandle>`）——
//     `shared_ptr` **可拷贝**，L1 不会红；L2 只有在用例**经该共享成员改写其指向对象**时才红。
//   · **L4 是枚举式**（C++ 无反射）⇒ 守的是「**已枚举成员的默认 deleter 拼写**」，
//     **覆盖不到新增成员**，也不覆盖 `shared_ptr<T, D>` 自定义 deleter 偏特化（实测：注入
//     `std::shared_ptr<int> 新成员` 时本文件的 3 个用例**全部仍绿**）。
//     ⇒ 这两格由**文本层**守卫兜底（`scripts/check-adr0072-d1-scope.sh` 判据 ①：
//      `tool_result.h` 全文不得出现 `shared_ptr` / `unique_ptr` / `IStreamHandle`）。
//     两层各有职责、缺一不可：文本层覆盖**面**最广，本文件覆盖**方式**最深（编译期语义）。
//   · L2 只覆盖**当前被用例触碰到的字段**；新增共享成员若不被触碰，需靠词法层发现。
//
// 负向对照（突变体）由 `scripts/check-adr0072-d1-scope.sh` 实测：
//   --self-test 突变体 1：注入 `std::unique_ptr` 成员 ⇒ L1 **编译失败**
//   --self-test 突变体 2：注入 `std::shared_ptr` 成员 ⇒ 文本层判据 ① 变红（L4 **不覆盖新增成员**）
//   --self-test-compile 突变体 2：把**已枚举**成员 `metadata` 改成 `shared_ptr` ⇒ L4 **编译失败**
#include "catch_amalgamated.hpp"

#include "core/types/tool_result.h"

#include <memory>
#include <optional>
#include <string>
#include <type_traits>

using agenticdsl::ErrorCode;
using agenticdsl::ToolResult;

namespace {

// ── L1：编译期可拷贝 + 可赋值（终态值信封的最低要求）────────────────────
static_assert(std::is_copy_constructible_v<ToolResult>,
              "ToolResult MUST stay copy-constructible — 它是终态值信封，不是活跃会话"
              "（ADR-0072 v1.1 amendment D1）");
static_assert(std::is_copy_assignable_v<ToolResult>,
              "ToolResult MUST stay copy-assignable — 同上");
static_assert(std::is_move_constructible_v<ToolResult>,
              "ToolResult MUST stay move-constructible");

// ── 成员类型白名单：任何成员都不得是**智能指针**（shared_ptr / unique_ptr）────────────
// ⚠️ 为什么要这一层：`std::shared_ptr` **是可拷贝的** ⇒ 它**不会**让上面的 L1
// （is_copy_constructible）变红，也不会让 L2（拷贝独立性）变红（今日没有可触碰的共享对象）
// ⇒ 若只靠 L1 + 词法层，`shared_ptr` 成员会**静默通过**。这一层把「成员不得携带
// 活跃消费资源」变成**编译期**判据。
// ⚠️ 覆盖边界：白名单是**枚举式**的 —— 新增成员若未被枚举，仍需人工补一条断言
// （这是「枚举式守卫」的固有代价，已在 amendment A2/A4 如实标注）。
template <class T>
struct is_smart_ptr : std::false_type {};
template <class T>
struct is_smart_ptr<std::shared_ptr<T>> : std::true_type {};
template <class T, class D>
struct is_smart_ptr<std::unique_ptr<T, D>> : std::true_type {};

// 自定义类模板**不会**自动生成 _v 变量模板（不像 std::is_same_v）⇒ 需显式定义。
template <class T>
inline constexpr bool is_smart_ptr_v = is_smart_ptr<T>::value;

#define ADR0072_ASSERT_NOT_SMART_PTR(member)                                            \
  static_assert(!is_smart_ptr_v<decltype(std::declval<const ToolResult&>().member)>,     \
                "ToolResult 成员 '" #member "' 不得是智能指针（shared_ptr/unique_ptr）——  \
ToolResult 是**终态值信封**，不承载活跃消费资源（ADR-0072 v1.1 amendment D1）");

ADR0072_ASSERT_NOT_SMART_PTR(ok);
ADR0072_ASSERT_NOT_SMART_PTR(data);
ADR0072_ASSERT_NOT_SMART_PTR(meta);
ADR0072_ASSERT_NOT_SMART_PTR(error_code);
ADR0072_ASSERT_NOT_SMART_PTR(latency_ms);
ADR0072_ASSERT_NOT_SMART_PTR(trace_id);
ADR0072_ASSERT_NOT_SMART_PTR(parent_trace);
ADR0072_ASSERT_NOT_SMART_PTR(metadata);
ADR0072_ASSERT_NOT_SMART_PTR(usage);
ADR0072_ASSERT_NOT_SMART_PTR(details);
ADR0072_ASSERT_NOT_SMART_PTR(chain_id);

#undef ADR0072_ASSERT_NOT_SMART_PTR

// ── 辅助：当前成员均非裸指针 ─────────────────────────────────────────────
// ⚠️ 这条只覆盖**已枚举**的成员；新增成员不会被自动覆盖（由词法层 + 白名单层兜底）。
static_assert(!std::is_pointer_v<decltype(std::declval<const ToolResult&>().ok)>);
static_assert(!std::is_pointer_v<decltype(std::declval<const ToolResult&>().data)>);
static_assert(!std::is_pointer_v<decltype(std::declval<const ToolResult&>().meta)>);
static_assert(!std::is_pointer_v<decltype(std::declval<const ToolResult&>().error_code)>);
static_assert(!std::is_pointer_v<decltype(std::declval<const ToolResult&>().latency_ms)>);
static_assert(!std::is_pointer_v<decltype(std::declval<const ToolResult&>().trace_id)>);
static_assert(!std::is_pointer_v<decltype(std::declval<const ToolResult&>().parent_trace)>);
static_assert(!std::is_pointer_v<decltype(std::declval<const ToolResult&>().metadata)>);
static_assert(!std::is_pointer_v<decltype(std::declval<const ToolResult&>().usage)>);
static_assert(!std::is_pointer_v<decltype(std::declval<const ToolResult&>().details)>);
static_assert(!std::is_pointer_v<decltype(std::declval<const ToolResult&>().chain_id)>);

ToolResult make_sample() {
  ToolResult r = ToolResult::success(nlohmann::json{{"out", "hello"}},
                                      nlohmann::json{{"k", "v"}});
  r.latency_ms = 42;
  r.trace_id = "trace-1";
  r.parent_trace = "trace-0";
  r.metadata = nlohmann::json{{"m", 1}};
  r.usage = agenticdsl::ToolUsage{7, 9};
  r.details = nlohmann::json{{"d", true}};
  r.chain_id = "sess:tc-1";
  return r;
}

}  // namespace

// ===========================================================================
// L2：拷贝独立性 —— 改副本不影响原对象（值语义而非共享状态）
// ===========================================================================
TEST_CASE("ToolResult copy is independent — mutating the copy does not affect the original",
          "[tool_result][value_semantics][adr0072_d1]") {
  ToolResult original = make_sample();

  ToolResult copy = original;  // 值拷贝

  // 逐个改动副本的**值字段**
  copy.ok = !original.ok;
  copy.data["out"] = "MUTATED";
  copy.data["extra"] = 1;
  copy.meta["k"] = "MUTATED";
  copy.trace_id = "MUTATED";
  copy.parent_trace = "MUTATED";
  copy.chain_id = "MUTATED";
  copy.metadata = nlohmann::json{{"m", 999}};
  copy.details = nlohmann::json{{"d", false}};
  copy.usage = agenticdsl::ToolUsage{0, 0};
  copy.latency_ms = 999;
  copy.error_code = ErrorCode::Timeout;

  // 原对象必须**完全不受影响**
  REQUIRE(original.ok == true);
  REQUIRE(original.data.at("out").get<std::string>() == "hello");
  REQUIRE_FALSE(original.data.contains("extra"));
  REQUIRE(original.meta.at("k").get<std::string>() == "v");
  REQUIRE(original.trace_id.has_value());
  REQUIRE(original.trace_id.value() == "trace-1");
  REQUIRE(original.parent_trace.value() == "trace-0");
  REQUIRE(original.chain_id.value() == "sess:tc-1");
  REQUIRE(original.metadata.has_value());
  REQUIRE(original.metadata.value().at("m").get<int>() == 1);
  REQUIRE(original.details.value().at("d").get<bool>() == true);
  REQUIRE(original.usage.has_value());
  REQUIRE(original.usage.value().tokens_in == 7);
  REQUIRE(original.usage.value().tokens_out == 9);
  REQUIRE(original.latency_ms.value() == 42);
  REQUIRE_FALSE(original.error_code.has_value());
}

// ===========================================================================
// L3：JSON round-trip 等价（终态 / 可序列化属性）
// ===========================================================================
TEST_CASE("ToolResult JSON round-trip preserves the envelope", "[tool_result][value_semantics][adr0072_d1]") {
  ToolResult original = make_sample();

  const nlohmann::json j = original.to_json();
  ToolResult restored = ToolResult::from_json(j);

  REQUIRE(restored.ok == original.ok);
  REQUIRE(restored.data == original.data);
  REQUIRE(restored.meta == original.meta);
  REQUIRE(restored.latency_ms == original.latency_ms);
  REQUIRE(restored.trace_id == original.trace_id);
  REQUIRE(restored.parent_trace == original.parent_trace);
  REQUIRE(restored.metadata == original.metadata);
  REQUIRE(restored.details == original.details);
  REQUIRE(restored.chain_id == original.chain_id);
  REQUIRE(restored.usage.has_value());
  REQUIRE(restored.usage.value().tokens_in == original.usage.value().tokens_in);
  REQUIRE(restored.usage.value().tokens_out == original.usage.value().tokens_out);

  // 二次 round-trip 稳定（幂等）
  REQUIRE(ToolResult::from_json(restored.to_json()).data == original.data);
}

// ===========================================================================
// 终态性：错误结果同样可拷贝、可 round-trip（失败路径不得退化成「活动对象」）
// ===========================================================================
TEST_CASE("ToolResult error envelope is copyable and round-trippable too",
          "[tool_result][value_semantics][adr0072_d1]") {
  ToolResult err = ToolResult::error(ErrorCode::PermissionDenied, "denied");

  ToolResult copy = err;
  copy.ok = true;
  copy.error_code = ErrorCode::Timeout;

  REQUIRE(err.ok == false);
  REQUIRE(err.error_code.has_value());
  REQUIRE(err.error_code.value() == ErrorCode::PermissionDenied);

  ToolResult restored = ToolResult::from_json(err.to_json());
  REQUIRE(restored.ok == false);
  REQUIRE(restored.error_code.has_value());
  REQUIRE(restored.error_code.value() == ErrorCode::PermissionDenied);
}
