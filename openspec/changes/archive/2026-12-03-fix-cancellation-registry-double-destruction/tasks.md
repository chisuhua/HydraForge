# 任务 — 修 `g_cancellation_registry` 的双析构（缺陷 B）

## 0. 取证与复现（先红）

- [x] 0.1 取证机制：STATIC 库 ⇒ .so 自带副本 + 宿主 `--export-dynamic` ⇒ 符号插入
      ⇒ 两个静态析构器指向同一对象（`nm -D` / `nm -C` + TSan 双栈）
- [x] 0.2 **修前必红**：`build-tsan/examples/pdk_chat_demo` 下
      `echo hello | ./pdk_chat_demo --mock --mode json`
      ⇒ `heap-use-after-free`（`__exchange_and_add`）+ `SUMMARY: ... 1 warnings`
      （⚠️ 必须在**构建目录**跑 —— 源码目录的 `config.json` 里 `@CMAKE_BINARY_DIR@`
      未替换 ⇒ 插件加载不到 ⇒ 复现不出来）

## 1. 结构修复

- [x] 1.1 `pdk/chat_session/include/agenticdsl/pdk/cancellation_globals.h`：
      全局类型 → `CancellationRegistry*`（非拥有观察指针）+ 根因注释
- [x] 1.2 `pdk/chat_session/src/cancellation_globals.cpp`：定义同步
- [x] 1.3 `examples/pdk_chat_demo/main.cpp`：宿主用局部 `shared_ptr` 持有 +
      全局只发布 `.get()`；ChatSession ctor 传 `shared_ptr`（共享所有权）
- [x] 1.4 插件侧**零改动**（`pdk/loop_agent/src/pdk_entry.cpp` 只读路径不变）

## 2. 守卫

- [x] 2.1 **编译期守卫**：`test_pdk_chat_demo_null_registry.cpp` 加
      `static_assert(std::is_trivially_destructible_v<decltype(g_cancellation_registry)>)`
- [x] 2.2 既有 3 例适配裸指针语义（保存 / 恢复）
- [x] 2.3 **TSan 端到端**：`--mode json` ⇒ **0 告警**（修复前 1 条 UAF）
- [x] 2.4 **TSan 端到端**：`--mode rpc` ⇒ **0 告警**（修复前 1 条 UAF）

## 3. 门禁与收口

- [x] 3.1 core `ctest -LE must_realllm -j2 -E test_skill_interpreter` ⇒ **303/303 PASS**
- [x] 3.2 examples `ctest -LE must_realllm` ⇒ **42/42 PASS**
- [x] 3.3 `test_pdk_chat_demo_null_registry` 3 例仍绿
- [x] 3.4 `openspec validate --strict` valid
- [x] 3.5 ⚠️ **PDK 双仓同步**（ADR-0021 §7）：本次改了 PDK 公开头 ⇒ 需
      `scripts/sync-pdk.sh`（**push 需用户确认** ⇒ 本次只做本地同步准备，
      push 留待用户批准）

## 4. 遗留（**不是本 change 的任务**，是需另行处置的边界）

> ⚠️ 以下两条**不在**本 change 的任务清单内（故不写成 checkbox），
> 但**必须随变更一起被看见**（AGENTS.md §完成前必须过一遍遗留清扫）：

1. ⚠️ **树外第三方插件**：若自带旧头（`shared_ptr` 布局，16 字节）编译并直接读该全局
   ⇒ 需重编（ABI 面变化已登记在 design.md §4）。
2. ⚠️ **第三方宿主**若在插件存活期释放 registry ⇒ 观察指针悬垂
   （契约：宿主持有、插件只读；树内唯一宿主 demo 满足）。
