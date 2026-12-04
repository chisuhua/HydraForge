// src/common/llm/provider_wrapper.h
// 功能描述：engine 装饰链「最外再包一层」的接缝类型（Phase 4.2 / #47）。
//          独立成头是为了**不让 engine.h 依赖 PDK 头**（PDK 只出现在
//          `routing_provider.h` 的实现侧 ⇒ engine 仍是零 PDK 依赖）。
//
// 为什么是**两段式**（validate → wrap）：
//   包装会**转移所有权**（`unique_ptr`）⇒ 若在包装**内部**校验失败并抛异常，
//   被转移进去的链会随栈展开被销毁 ⇒ engine 变成「无 provider」
//   ⇒ 调用方 catch 后继续即空指针解引用。
//   ⇒ 校验改成**非拥有探针**（`ILLMProvider&`）：**先校验（不动所有权）**，
//     通过后才转移 ⇒ 失败时 engine 的链**原封不动**。
//
// 作者：HydraForge pi-alignment Phase 4.2
// 最后修改日期：2026-12-04

#pragma once

#include "common/llm/llm_types.h"

#include <functional>
#include <memory>
#include <string>

namespace agenticdsl {

struct ProviderWrapper {
  /// 非拥有探针：返回**空串** = 可装配；返回非空 = 可读错误（**不得抛异常**）。
  std::function<std::string(ILLMProvider&)> validate;
  /// 真正的包装（**校验通过后**调用；**不得抛异常**）。
  std::function<std::unique_ptr<ILLMProvider>(std::unique_ptr<ILLMProvider>)> wrap;
};

}  // namespace agenticdsl
