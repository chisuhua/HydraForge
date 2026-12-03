# 提案 — Pi 对齐验收债收口（Phase 3 两个守卫缺口）

## Why

Phase 3 的 verifier 验收（`.rddf/reviews/pi-alignment-verify.md`，2026-12-03）判定
「通过（有条件）」，但列出 **2 个「承诺 > 证据」的守卫缺口** —— 实现已在，**回归守卫缺失**：

- **GAP-1**：OpenSpec `2026-12-03-interfaces-rpc-commands` 的 Requirement
  「后台路径 MUST NOT 让异常逃逸」承诺「排队与带外两条路径 MUST 捕获异常并转成错误响应；
  未捕获异常导致进程终止是禁止的」。
  实现确实在（`examples/pdk_chat_demo/rpc_handler.cpp` 的 worker 线程与读线程两处 `try/catch`
  ⇒ `ok:false` + `error.code="command_failed"`），
  **但全仓 grep `command_failed` 零断言** ⇒ 该承诺无回归守卫
  ⇒ 一次「无害的重构」（例如把 `try/catch` 挪进某个 helper）就能让 RPC 进程被
  `std::terminate` 杀掉，而 CI 全绿。

- **GAP-2**：`examples/pdk_chat_demo/tests/test_skill_frontmatter.cpp` 的**头注释**声称覆盖
  「越权工具在子进程侧被拒（"tool not allowed"）」，
  但它的 5 个用例只测到 **capability 派生**（frontmatter ⇒ `SkillCapability`）。
  被声称的拒绝逻辑是**既有代码**（`src/modules/skill_interpreter/skill_interpreter.cpp`
  的 `dispatch_call_tool`）⇒ **派生 ≠ 拒绝** ⇒ 注释承诺 > 实际证据。

两个缺口的共同性质：**都不是行为缺陷，是验收债**（不影响已实现行为的正确性），
但会让「已承诺」与「可回归」脱节。

## What Changes

1. **GAP-1 守卫（新增）**：`examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_error_containment.cpp`
   —— 用**真实产品路径**制造异常（`SessionManager` 未 `open()` ⇒ `flush_append` 抛
   「no session opened」，这是既有夹具注释里写明的真实误配），
   断言排队路径把它转成 `ok:false` + `error.code="command_failed"`、
   错误信息可读、**进程继续存活**（后续命令照常被响应）。
2. **GAP-1 覆盖面收敛（诚实边界）**：**带外路径当前没有可达的抛异常命令**
   （`handle_out_of_band` 的 8 条命令调用的都是不落盘、不抛异常的会话面）
   ⇒ 那侧 `try/catch` 是**防御性代码**，本 change 用**代码审阅结论**记录，
   **不假装有断言**；待 3.2b 的 command 面 ABI 把扩展命令接进 RPC 后才有可达触发点
   ⇒ 那时补一条带外用例（登记在本 change 的 spec 与 improvement 里）。
3. **GAP-2 守卫（新增）**：`tests/test_skill_interpreter.cpp` 的用例 **7.4b** ——
   **frontmatter → capability 派生 → 子进程侧拒绝**整条链接上，
   断言两件**可观测事实**：越权工具**未被执行**（父进程 registry 里没有这次调用）
   + 拒绝原因**可见**（stderr 含 "tool not allowed"）。
4. **GAP-2 注释订正**：`test_skill_frontmatter.cpp` 头注释改为与证据一致 ——
   本文件覆盖到**能力面派生**为止，执行侧拒绝的守卫在 `test_skill_interpreter.cpp` 的 7.4b。

## Acceptance

- [x] GAP-1：排队路径的异常 ⇒ `ok:false` + `error.code="command_failed"` + 错误信息可读
      + **进程存活**（后续命令仍被响应）。
- [x] GAP-1：**失败后队列不被毒死**（失败命令之后的命令仍能拿到响应）。
- [x] GAP-1 的带外路径边界已**书面收敛**（无可达触发点 ⇒ 防御性代码，登记待补）。
- [x] GAP-2：frontmatter 声明的白名单 ⇒ 越权工具**未执行** + 拒绝原因可见。
- [x] GAP-2：`test_skill_frontmatter.cpp` 头注释与证据一致。
- [x] **翻转验证**（守卫必须能红）：移除 `dispatch_call_tool` 的白名单检查 ⇒ 7.4b 红；
      移除 worker 的 `try/catch` ⇒ RPC 守卫红（SIGABRT）。
- [x] 门禁 core **303/303** + examples **42/42**。

## Capabilities

- agent-extensions：扩展面（RPC / skills）的**承诺**都有可回归的守卫；
  「注释声称 > 实际证据」的债被清掉。

## Impact

- 受影响文件：
  `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_error_containment.cpp`（新增）、
  `examples/pdk_chat_demo/tests/CMakeLists.txt`（注册）、
  `tests/test_skill_interpreter.cpp`（新增用例 7.4b）、
  `examples/pdk_chat_demo/tests/test_skill_frontmatter.cpp`（头注释订正）。
- **零生产代码改动**（只加守卫 + 订正注释）⇒ drop_ratio 不变。
- 关联：`.rddf/reviews/pi-alignment-verify.md` 的 GAP-1 / GAP-2；
  `.rddf/improvements/coding-agent-extension-surface.md`；
  `openspec/changes/archive/2026-12-03-interfaces-rpc-commands/`（GAP-1 的承诺来源）。
