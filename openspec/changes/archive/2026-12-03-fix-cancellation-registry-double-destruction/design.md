# 设计 — 修 `g_cancellation_registry` 的双析构（缺陷 B）

## 1. 机制复述（已由 TSan 双栈 + 符号表取证）

### 1.1 三段事实

| # | 事实 | 取证 |
|---|------|------|
| 1 | `pdk_chat_session` 是 **STATIC** 库且含 `cancellation_globals.o` ⇒ 同一份对象文件被链进**可执行文件**与**`libLoopAgent.so`** | `pdk/chat_session/CMakeLists.txt`（STATIC + `src/cancellation_globals.cpp`）；`pdk/loop_agent/CMakeLists.txt` PRIVATE 链 `pdk_chat_session` |
| 2 | 宿主导出动态符号 ⇒ **符号插入**让 .so 的引用绑定到**宿主那个对象** | `examples/pdk_chat_demo/CMakeLists.txt:84`（`-Wl,--export-dynamic`）；`nm -D` 显示可执行文件的 `.dynsym` 里有该符号；`nm -C libLoopAgent.so` 显示 .so **也**有一份 BSS 定义 |
| 3 | `shared_ptr` 的析构器**非平凡** ⇒ .so 与宿主**各注册一个**静态析构器，且两者指向**同一个对象** | `std::shared_ptr` 有非平凡析构 ⇒ `__cxa_atexit` 注册；插入后 .so 的静态初始化算出的 `&g_cancellation_registry` 是**宿主**的地址 |

⇒ `dlclose` 时 .so 的析构器析构**宿主那个 shared_ptr**（计数 2→1）
⇒ `~Impl` 成员析构（计数 1→0）**释放控制块**
⇒ 进程退出时宿主的 atexit 析构器**再对已释放的控制块减计数** ⇒ **UAF**。

### 1.2 引用计数演变（本场景）

| 时刻 | 计数 | 动作 |
|------|------|------|
| chat 期间 | 2 | 全局（宿主）+ `Impl::cancellation_registry_` |
| `dlclose`（.so 析构器） | 2 → 1 | 释放**宿主全局**的那一份 |
| `~Impl`（成员析构） | 1 → 0 | **控制块被 free** |
| 进程退出（宿主 atexit） | 对已 free 的 `_M_pi` 再减 1 | 💥 **heap-use-after-free** |

## 2. 候选方案与取舍

| 方案 | 内容 | 结论 |
|------|------|------|
| **L（报告推荐）** | 把 `cancellation_globals.o` 从 `pdk_chat_session` 拆到**仅宿主链接**的独立 lib；.so 侧变成**未定义符号**，运行时从宿主 `.dynsym` 解析 | ❌ **不选**：① 触碰 `pdk/chat_session` + `pdk/loop_agent` + demo + **11 个**带 `--export-dynamic` 的测试 target 的 CMake；② .so 侧变成未定义符号 ⇒ **宿主没导出 ⇒ dlopen 直接失败**（插件加载不到 = 行为回退），必须逐个核对 dlopen 路径；③ 仍保留「全局带 shared_ptr」这个危险形状（只是换了个链接位置） |
| **O（报告兜底）** | demo 在 `dlclose` 前 `reset()` 全局 | ❌ **不选**：只是让第二次析构变 no-op，缺陷本体仍在；**只覆盖 demo**，第三方宿主照旧重演 |
| **M** | 通过 `pdk_plugin_init` 注入 registry | ❌ **不选**：① 改**所有**插件的 init ABI（blast radius 最大）；② loader 在 **core**（`src/modules/plugin/plugin_loader.cpp`），`CancellationRegistry` 在 **PDK** ⇒ core 要 include PDK 头 ⇒ **违反 ADR-0021 §3.5 的分层** |
| **b（本提案）** | 全局改成**非拥有的裸指针** ⇒ **平凡可析构** ⇒ 不注册静态析构器 | ✅ **选它**：① 改 4 个文件、插件侧**零改动**；② **结构消除**（不是打补丁）：平凡可析构 ⇒ 根本没有静态析构器可注册；③ 所有权模型与 ADR-0069 §8.1「registry 由宿主注入/持有」的方向一致；④ 遗留风险可控（见 §3） |

## 3. 选定方案的所有权契约

```
宿主（demo main.cpp）
  auto cancellation_registry = std::make_shared<CancellationRegistry>();  // 唯一所有者
  g_cancellation_registry = cancellation_registry.get();                   // 非拥有观察指针
  ChatSession session(..., cancellation_registry, ...);                    // 共享所有权（成员副本）
    ChatSession::Impl::cancellation_registry_ (shared_ptr)                 // 第二个持有者
插件（libLoopAgent.so）
  g_cancellation_registry->resolve_token(id)                               // 只读
```

**声明顺序**（C++ 局部变量逆序析构）：

| 声明位置 | 对象 | 析构时机 |
|----------|------|----------|
| 657 行 | `cancellation_registry`（shared_ptr） | **最后** |
| 665 行 | `tool_backend` | 次后 |
| 670 行 | `session` | **最先** |

⇒ registry 覆盖 session 与插件的整个使用期；插件在 `unload_all_plugins`（938 行）时
才 `dlclose`，那时 registry 仍存活 ⇒ 观察指针**不会悬垂**。

⚠️ **残余风险（诚实边界）**：若第三方宿主在**插件仍存活**时释放 registry，
观察指针会悬垂。契约由「宿主持有 + 插件只读」承担；树内唯一的宿主（demo）满足。

## 4. ABI 影响（必须登记）

| 面 | 变化 |
|----|------|
| 全局符号的**类型** | `std::shared_ptr<CancellationRegistry>`（16 字节）→ `CancellationRegistry*`（8 字节） |
| **树内** | 全部重编 ⇒ 无影响 |
| **树外第三方插件** | 若自带旧头编译并直接读该全局 ⇒ **必须重编**（读到的将是错误的布局） |

⚠️ ADR-0021 §7 的 **PDK 双仓同步**：本次改了 **PDK 公开头**
（`pdk/chat_session/include/agenticdsl/pdk/cancellation_globals.h`）⇒ 触发
`scripts/sync-pdk.sh` 同步（该脚本会 push 到 standalone 仓 ⇒ **需用户确认**）。

## 5. 守卫设计

| 层 | 守卫 | 抓什么 |
|----|------|--------|
| **编译期** | `static_assert(std::is_trivially_destructible_v<decltype(g_cancellation_registry)>)` | 有人把全局改回 `shared_ptr` ⇒ **编译失败**（而不是 review 时才发现） |
| **端到端（TSan）** | `build-tsan/examples/pdk_chat_demo/pdk_chat_demo --mock --mode json`（管道 stdin）⇒ 0 告警 | 双析构的真实后果（UAF） |

⚠️ TSan **不是**默认门禁 ⇒ 端到端证据以**命令 + 输出**形式登记在
`tasks.md` 与 as-built 文档（可复现），日常门禁靠**编译期守卫**。
