# 任务 — ToolRegistry 读路径并发安全

> **TDD 5 步**：每批 = ① 写失败用例（RED）② 最小实现（GREEN）③ 回归 ④ 守卫补齐（含**负向对照**）⑤ commit。
> 判据：一个 commit 只做一件事且能独立通过门禁（先例：Phase 4.1 的 7 批 = 8 commit）。

## ⓪ 开工口径（落盘即执行，不逐批重新推断）

**目标**：把 `ToolRegistry` 的**函数工具面**（`tools_` / `tool_metadata_`）从
「写加锁、读裸访问」改为 **COW 不可变快照**，使「每轮读声明集」与「运行期增删工具」不再冲突。

**保证范围的边界（design D1，最容易被后来人简化成错话的一条）**：

| 面 | 是否在本批保证范围 |
|---|---|
| `tools_` / `tool_metadata_`（函数工具） | ✅ 有保证 |
| `llm_tools_`（`get_llm_params` 返回 `const LLMParams&`，`itool_registry.h:171`） | ❌ **明确排除**（引用逃逸 ⇒ 需动 contract ⇒ 停下交回项） |
| `cost_callback_` | ❌ 排除（`run()` 启动时设一次，非并发面） |

⇒ 头文件与所有文档 MUST 写「**函数工具面**具备并发保证」，
MUST NOT 写「`ToolRegistry` 是线程安全的」——后者因上表排除项而**是假话**。

**四条硬约束（写错直接编译失败或测试红）**：

1. **不改 `IToolRegistry` 任何签名**（17 个 `PDK_CONTRACT_DEPS` 之一）⇒ 本批
   `git diff --name-only -- include/agenticdsl/contract/` MUST 为空，
   `bash tests/test_sync_pdk_contract.sh` MUST 仍报 **contract 头 = 17 / 0 错误**。
2. **`ToolRegistry` 必须保持可移动**（`registry.h:93` 的既有约束；
   实测依赖 `test_agent_composition.cpp:28`、`test_pdk_chat_session_protocol_labeling.cpp:147/176`）
   ⇒ 新增 mutex 成员 MUST 用 `std::unique_ptr<std::mutex>`，MUST NOT 用裸 `std::mutex`
   或 `std::atomic<shared_ptr>`。
3. **`register_tool_function` 的四项策略校验一条不得松动**（`registry.cpp:100-112`：
   空名 / 重名 / **危险类别 + plan&agent 均免审批 ⇒ 抛** / `min_layer ∉ allowed_layers`），
   且 MUST 仍发生在**写路径**上，不能因为"构建新快照"而被绕过
   （第三项正是 Phase 4.1 MCP 工具能注册成功的前提条件）。
4. **不引入 `std::atomic_load/atomic_store` 自由函数**（C++20 起 deprecated，本仓 C++23 + gcc-14
   ⇒ 新增告警会干扰 LSP/discipline 检查），用「短 `mutex` + 普通 `shared_ptr`」（design D3）。

**负向对照是本 change 的必需品，不是可选项（AC-2）**：
本仓已多次交出**假绿守卫**——P83 反序析构在普通构建下假绿、P69 因判据选错假绿、
TSan 首轮把"二进制不存在"计成 0 warning（全部记录在 `AGENTS.md` §2026-12-05 两条）。
⇒ 出任何 sanitizer 结论前 MUST 先 `nm <binary> | grep -c _tsan`（或 `__asan`）**> 0**；
⇒ 正向守卫交出去的同时，MUST 附一个「改回旧实现就变红」的突变体结果。

**门禁基线（2026-12-05 实测，本 change 的对照组）**：
根 run `-LE must_realllm -E test_skill_interpreter` = **323/323**；examples = **47/47**；
evolution = 10 个中 **1 个既有失败**（`test_l2_real_llm_e2e` Case 1，真 LLM 跑 6-phase 抛异常，
**已用 stash 基线对照证明与本系列改动无关**）；`docs_drift` 0/0；`gen-improvement-index --check` ✓（99 份）；
`test_sync_pdk_contract.sh` 0 错误 / 17 头；`check-httplib-no-follow-location.sh` ✓。
⚠️ 本仓 `build/` 与 `build/tsan` 的 CMake 缓存指向**已不存在的旧 checkout** `/workspace/project/HydraForge`
⇒ `cmake --preset tsan` 本地跑不了；且根 `compile_commands.json` 软链此前指向迁移前的陈旧库
（2026-10-19 生成、29,506 处旧路径）——已于 2026-12-05 重指到 `build-test/`。
⇒ sanitizer 树请建在**仓库根**（`build/` 下只允许 CMakePresets 声明的目录名，否则
`housekeeping_no_nested_configure` 判红）。

---

## Phase 1：并发守卫先行（RED —— 证明问题真实存在）

- [ ] T1.1 新增 `tests/test_tool_registry_concurrency.cpp`：
      ≥4 写线程（register/unregister 交替，固定种子）× ≥4 读线程
      （`list_metadata` / `list_tools` / `has_tool` / `call_tool` 混合），固定迭代数
- [ ] T1.2 断言 ①无崩溃 ②终态工具集合与操作序列可复算一致 ③TSan 0 warning
- [ ] T1.3 **当前实现下必须先失败**（race 报出）⇒ 这是「问题真实存在」的唯一证据；
      若当前实现就 0 warning，说明用例没造出并发 ⇒ 先修用例再往下走，不要开工实现
- [ ] T1.4 建 sanitizer 树并**校验开关真的生效**（`nm | grep -c _tsan` > 0）再取结论
      （⚠️ 本仓**没有** `AGENTICDSL_ENABLE_ASAN` 选项，ASan 走 `-DCMAKE_CXX_FLAGS=-fsanitize=address`）

## Phase 2：COW 快照实现（GREEN）

- [ ] T2.1 `Snapshot`（`tools` + `metadata` 两张 map，构造后不可变）
- [ ] T2.2 读者：`load_snapshot()` 在 `unique_ptr<std::mutex>` 保护的极短临界区内
      拷一个 `shared_ptr<const Snapshot>`；`has_tool` / `list_tools` / `list_metadata` /
      `call_tool` 全部改为**在快照上无锁读**
- [ ] T2.3 写者：`register_tool_function` / `unregister_tool_function`
      改为「拷当前快照 → 改 → 发布」；**四项策略校验原样留在写路径开头**（硬约束 3）
- [ ] T2.4 `llm_tools_` / `cost_callback_` **不动**，但在头文件注明不在保证范围（D1）
- [ ] T2.5 `registry.h:90-92` 那句「读路径不加锁，假设写路径单线程或外部同步」
      **替换**为精确的保证声明 + 排除项 + TOCTOU 声明（D5）

## Phase 3：语义与回归锁定

- [ ] T3.1 AC-4 逐项守卫：重名抛 / 空名抛 / 危险类别免审批抛 /
      `min_layer ∉ allowed_layers` 抛 / unregister 未知名 no-op /
      **`has_tool`→`call_tool` 跨快照窗口以 call 结果为准**（D5 的 TOCTOU 语义显式断言）
- [ ] T3.2 可移动性守卫：`static_assert(std::is_move_constructible_v<ToolRegistry>)`
      + 一个按值返回 registry 的用例（锁住硬约束 2，防将来有人换成裸 mutex 把它改坏）
- [ ] T3.3 既有零回归：`test_tool_registry` / `_v2` / `_interface` /
      `test_secure_tool_registry` / `test_tool_coordinator*` / `test_tool_exposure_*` 全绿
- [ ] T3.4 AC-5 热路径耗时对照：`list_metadata()` 改前/改后各测一组（给可复算的数字，
      不写"应该差不多"）

## Phase 4：AC-3（COW 的关键收益）与负向对照

- [ ] T4.1 UAF 守卫：A 线程调用一个会等待的 handler，B 线程并发 `unregister_tool_function`
      ⇒ **ASan 下 0 报错** + 调用正常返回（这是 A 方案 `shared_mutex` 做不到的点，
      必须在文档里写明「选 COW 而不是 shared_mutex」的实测依据）
- [ ] T4.2 **AC-2 负向对照**：把读路径改回裸容器访问的突变体 ⇒ 同一用例 MUST 报 race；
      结果写进 commit message
- [ ] T4.3 若 T4.2 报不出 race ⇒ **判定用例无效**，回到 T1 重造并发场景，
      不得用"实现已经对了"来解释假绿

## Phase 5：解锁 Phase 4.1 的遗留（AC-8）

- [ ] T5.1 订正 `src/common/mcp/mcp_manager.h` 里「`ToolRegistry::list_tools()` 读路径无锁」
      的表述 ⇒ 改为引用新保证，并说明「本批之后 worker 侧注册在并发上已安全」
- [ ] T5.2 **P78 转可探**：在 `McpManager::start()` 执行期间并发读注册表，
      则「worker 线程注册」与「主线程注册」两种实现 MUST 可被 TSan 区分
      ⇒ 补进 `tests/test_mcp_startup_concurrency.cpp`
- [ ] T5.3 把 `.rddf/reviews/2026-12-04-phase4-mcp-client-arch-review.md` 的
      「遗留 7：`ToolRegistry` 读路径无锁」标为**已解除**，并在
      `AGENTS.md` Phase 4.1 条目的遗留段回填一句（不新开条目，避免历史断言被改写）

## Phase 6：收口

- [ ] T6.1 门禁全跑（§⓪ 基线表逐项，含 evolution 的既有失败需再次基线对照说明）
- [ ] T6.2 **contract 头必须仍 17**：`git diff --name-only -- include/agenticdsl/contract/` 为空
      + `test_sync_pdk_contract.sh` 0 错误 ⇒ 未触发停下交回项，**无需 PDK 双仓同步**
- [ ] T6.3 `openspec validate 2026-12-05-tool-registry-read-safety --strict` **实跑** ⇒ 归档
      （`git mv` + `git add -f` **单个目录**，⚠️ 不要 `git add -f openspec/changes/archive`
      —— 那会把历史上未跟踪的 841 个归档文件一起扫进 commit，Phase 4.1 实测踩过）
- [ ] T6.4 `docs/active-status.md` 的 OpenSpec active 数改回**命令取值**（不手写数字）
- [ ] T6.5 并发契约的文档归属：`AGENTS.md` 工程模式区补一条（本仓「并发契约仍无 ADR 归属」
      是有记录的旧债，见 `docs/active-status.md` 的 3.2b 条目残余说明）
      ⇒ 判断是否需要 ADR 级记录：**先问作者**，不自造 ADR
- [ ] T6.6 commit 带 `[Reverse Indicator]` 五字段 ⇒ **push 等作者确认**

## 遗留（**明确不在本 change 范围**）

- **`llm_tools_` 面的并发保证** ⇒ 需先解决 `get_llm_params()` 的引用逃逸，
  而那是 `IToolRegistry`（contract）签名变更 ⇒ 停下交回项，需 architect + PDK 双仓同步。
- **`has_tool`→`call_tool` 的原子性** ⇒ 需要新增 API（如 `try_call`），同样动 contract。
- **MCP 自动 resync 的实际接线**（接在哪个安全点）⇒ 本批只解除阻塞，另立 change。
- **`std::atomic<std::shared_ptr>` 迁移** ⇒ 待 libstdc++ 对该支持稳定后另行评估。
