# 设计 — Pi 对齐验收债收口（两个守卫缺口）

## 1. GAP-1：RPC「后台路径异常不逃逸」的守卫

### 1.1 承诺的原文（归档 change）

`openspec/changes/archive/2026-12-03-interfaces-rpc-commands/specs/interfaces-rpc-commands/spec.md`：

> ### Requirement: 后台路径 MUST NOT 让异常逃逸
>
> 排队与带外两条路径 MUST 捕获异常并转成错误响应；**未捕获异常导致进程终止**是禁止的。
>
> #### Scenario: 命令执行抛异常仍回错误响应
> - GIVEN 一条会抛异常的命令
> - WHEN 提交该命令
> - THEN 进程 MUST 继续存活
> - AND 响应 MUST 为 `ok:false` 且错误信息可读

### 1.2 实现位置（取证）

`examples/pdk_chat_demo/rpc_handler.cpp`：

| 路径 | 位置 | 兜底 |
|------|------|------|
| 排队（worker 线程） | `Impl::worker_loop` 的 `try { handle_queued(cmd); } catch (...)` | `write_err(id, "command_failed", ...)` |
| 带外（读线程） | `RpcHandler::submit_line` 的 `try { handle_out_of_band(...); } catch (...)` | 同上 |

### 1.3 异常从哪来（**真实产品路径，不是人造 seam**）

`SessionManager` **未 `open()`** ⇒ `SessionManager::flush_append` 抛
「no session opened (call open() first)」（`src/core/session_manager.cpp:269`）。

调用链（**生产代码**）：

```
RPC set_model（排队命令）
  → RpcHandler::Impl::handle_queued
    → ChatSession::set_model(model)
      → SessionManager::append_model_change_entry
        → SessionManager::append_typed_entry
          → SessionManager::flush_append   ⇒ throw std::runtime_error
```

同一误配在既有夹具的注释里已被写明（`test_pdk_chat_demo_rpc_commands.cpp:156-158`：
「SessionManager 必须**先打开**会话，否则 ChatSession 的逐轮持久化（flush_append）
会抛「no session opened」」）⇒ 本守卫复现的是**已知的真实误配**。

⇒ 守卫断言的是**可观测事实**（响应形态 + 进程存活），不是内部状态。

### 1.4 覆盖面收敛（带外路径）

`handle_out_of_band` 的 8 条命令与其调用面：

| 命令 | 调用 | 能否抛 |
|------|------|--------|
| `abort` | `session.request_stop()` | 否 |
| `shutdown` | 写响应 + 置标志 | 否 |
| `get_state` | `session_id()` / `queue_size()` / `session_file_path()`（**内部自带 try/catch**） | 否 |
| `steer` / `follow_up` | `push_steering()` / `push_follow_up()`（纯内存队列） | 否 |
| `clear_queue` | `drain_queue()`（纯内存队列） | 否 |
| `get_available_models` | 模型目录快照 | 否 |
| `get_commands` | `g_command_registry->list_commands()` | 否 |

⇒ **带外路径当前没有可达的抛异常点** ⇒ 那侧 `try/catch` 是**防御性代码**。
本 change **不假装它有断言**（避免「再写一条假绿」）；待 3.2b 的 command 面 ABI
把扩展命令（插件命令）接进 RPC 后，插件命令抛异常即是可达触发点 ⇒ 那时补带外用例。

### 1.5 翻转验证（守卫必须能红）

| 变异 | 期望 | 实测 |
|------|------|------|
| 删掉 `dispatch_call_tool` 的白名单检查 | 7.4b 红 | ✅ 红（`"shell/exec" != "shell/exec"`） |
| 删掉 `worker_loop` 的 `try/catch` | RPC 守卫红（进程被 `std::terminate` 杀） | ✅ 红（SIGABRT） |

## 2. GAP-2：frontmatter ⇒ capability ⇒ 子进程拒绝的端到端守卫

### 2.1 三段链路与各自证据

```
frontmatter (allowed-tools)      ← examples/pdk_chat_demo/tests/test_skill_frontmatter.cpp
  → skill_capability_from_frontmatter()   ← 同上（**派生**）
    → SkillCapability.allowed_tools
      → dispatch_call_tool 的白名单检查    ← src/modules/skill_interpreter/skill_interpreter.cpp
        → IPCResponse{false, "tool not allowed"}
          → 子进程 catch ⇒ stderr "[skill] call_tool(X) failed: IPC: tool not allowed"
```

**缺口在第三段**：前两段有断言，第三段（真正的拒绝）**没有端到端断言**
⇒ 本 change 在 `tests/test_skill_interpreter.cpp` 补 **7.4b**，把三段**串成一条**。

### 2.2 断言选「可观测事实」而非内部状态

| 断言 | 观测点 | 为什么可靠 |
|------|--------|------------|
| 越权工具**未执行** | 父进程 `MockToolRegistry::calls` 里**没有** `shell/exec` | 工具真被执行 ⇒ 必有调用记录 |
| 拒绝原因**可见** | `SkillResult::stderr_content` 含 `"tool not allowed"` | 子进程把 IPC 错误写 stderr（`skill_child_main.cpp:490`） |

### 2.3 为什么放在 core 树而不是 examples 树

- `SkillInterpreter::run()` 走 **posix_spawn 自身**（`/proc/self/exe --skill-child`）
  ⇒ 测试二进制需要一个**支持 `--skill-child` 早期分支的 main**
  ⇒ core 树的 `test_skill_interpreter` 已带该自定义 main
  （`tests/main_skill_test_runner.cpp` + `tests/CMakeLists.txt` 的特判）
  ⇒ 复用既有 harness（`MockToolRegistry` / `MockBus` / `create_temp_skill`），不新建脚手架。

## 3. 零生产代码改动

本 change **只加守卫 + 订正注释**：

- 不改 RPC handler、不改 skill interpreter、不改 frontmatter 解析
  ⇒ 既有行为**逐字节不变** ⇒ drop_ratio = 0%。
- 注释订正只动 `test_skill_frontmatter.cpp` 的**头注释**（把「覆盖拒绝」改成
  「覆盖到派生为止；拒绝的守卫在 7.4b」）⇒ 让**承诺与证据对齐**。
