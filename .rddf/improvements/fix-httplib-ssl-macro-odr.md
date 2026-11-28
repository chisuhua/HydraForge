# fix-httplib-ssl-macro-odr

**优先级**: 🟠 P1 | **来源**: 2026-11-28 写 `test_llm_tool_protocol` 时实测（ADR-0091 §二.1 落地过程）
**阶段**: 非路线图（构建正确性修复） | **分类**: build-correctness | **类型**: bugfix
**主题**: `CPPHTTPLIB_OPENSSL_SUPPORT` 只在单个 TU 内定义 ⇒ httplib inline 符号 ODR 违例（含 SIGSEGV 复现）

## Status: ✅ SHIPPED (2026-11-28：宏改为全局编译定义 + 守卫脚本 + 云 adapter 回归用例)

## Why

`src/common/llm/cloud_adapter.cpp:12-13` 在 **TU 内**写：

```cpp
#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
#define CPPHTTPLIB_OPENSSL_SUPPORT
#endif
#include <httplib.h>
```

而 `http_adapter.cpp` / 测试 TU / `docker_backend.cpp` 等**不定义**该宏。httplib 是 header-only：
宏会改变 `Client`/`SSLClient` 的类布局与大量 `inline` 函数体。链接器对同名 inline 符号只保留一份
⇒ 不同 TU 对同一对象的内存布局认知不一致。

**实测（2026-11-28）**：新测试 `tests/test_llm_tool_protocol.cpp` 包含 `httplib.h`（HttpMockServer）
并链接 `agenticdsl_common`（含 `cloud_adapter.cpp`），调用 `CloudLLMAdapter::generate` 在
`httplib::ClientImpl::~ClientImpl()` 里 **SIGSEGV**（gdb: `__libc_free(0xffffffff)`，
栈为 `create_client_socket` lambda → `std::string::_M_assign` 抛异常 → 析构崩溃）。

**影响面**：任何「测试 TU include httplib.h + 链接 cloud_adapter」的组合都会踩。现有测试恰好没有
这个组合（`test_docker_backend` 只 include httplib 不链 cloud_adapter；`test_cloud_llm` 不连真服务），
所以长期未暴露。CDN/代理/SSL 行为也可能因「哪份 inline 被保留」而不同 —— 属于静默不确定性。

## What Changes

把宏从 TU 内移到**全局编译定义**（单一来源），二选一：

1. `CMakeLists.txt` 给 `agenticdsl_common`（及所有 include httplib 的目标）加
   `target_compile_definitions(... PUBLIC CPPHTTPLIB_OPENSSL_SUPPORT)`；或
2. 用 vendored 头 + 统一配置头（`external/cpp-httplib/config.h`）在 include 前定义，所有 TU 一致。

同时删掉 `cloud_adapter.cpp` 里的 `#define` 块，并在 CI 加一个守卫（编译含 httplib 的两个 TU 并链接）。

## Acceptance Criteria

- [ ] `CPPHTTPLIB_OPENSSL_SUPPORT` 只有**一个**定义来源（`grep -rn "define CPPHTTPLIB_OPENSSL_SUPPORT" src include tests pdk CMakeLists.txt` 命中 0 处 TU 内定义）。
- [ ] 新增回归测试：测试 TU 同时 include `httplib.h` + 链接 `cloud_adapter`，调用 `CloudLLMAdapter::generate` 打本地 mock server **不崩溃**（可直接复用 `tests/test_llm_tool_protocol.cpp` 的三个用例，把 provider 换回 `CloudLLMAdapter`）。
- [ ] 全量 `ctest -LE must_realllm` 零回归。
- [ ] 文档：`AGENTS.md` 记录「httplib 宏必须全局定义，禁止 TU 内 define」。

## Capabilities

- 消除一个静默的内存布局不一致（潜在崩溃/行为漂移）。
- 让后续「provider 适配器」类测试可以安全地 include httplib。

## Impact

- **改动面**：`CMakeLists.txt`（或 `src/common/llm/CMake` 等价处 1 行）、`src/common/llm/cloud_adapter.cpp`（删 3 行）、`tests/test_llm_tool_protocol.cpp`（把 1 处 adapter 换回 CloudLLMAdapter 作为回归守卫）。
- **风险**：低（编译定义，不改运行逻辑）；需确认 OpenSSL 在所有构建配置下可用（`CMakePresets.json` 已有 asan/tsan/release）。
- **估时**：0.5 天（含全量回归）。
- **依赖**：无。


---

## 实施记录（2026-11-28）

**修复**：
- `CMakeLists.txt`（`find_package(OpenSSL)` 之后）新增 `add_compile_definitions(CPPHTTPLIB_OPENSSL_SUPPORT)`
  —— 全项目单一来源，所有 TU（含 tests / examples / pdk）一致。
- `src/common/llm/cloud_adapter.cpp` 删除 TU 内的 `#ifndef/#define` 块，改为指向全局定义的注释。
- 新增守卫 `scripts/check-httplib-macro.sh`（注册为 ctest `housekeeping_httplib_macro`）：
  ① 源码/测试/示例内出现 `#define CPPHTTPLIB_OPENSSL_SUPPORT` ⇒ exit 1；
  ② `CMakeLists.txt` 缺少该全局定义 ⇒ exit 1。

**回归守卫**：`tests/test_llm_tool_protocol.cpp` 新增用例
"cloud adapter works when the test TU also includes httplib.h (ODR guard)" —— 精确复现原崩溃组合
（测试 TU include `httplib.h` + 链接 `cloud_adapter` + 调 `CloudLLMAdapter::generate` 打本地 mock server），
修复前 SIGSEGV，修复后通过（同时断言 messages/tools 真的进了请求体）。

**代价（一次性）**：宏进全局编译定义 ⇒ 首次全量重建（~280 test binaries 全部重编）。之后增量正常。

**验证**：`bash scripts/check-httplib-macro.sh` OK；`test_llm_tool_protocol` 4 cases / 36 assertions PASS；
全量构建 + `ctest -LE must_realllm`（结果见下条 commit message）。
