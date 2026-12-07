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

**本批守卫的范围边界（critic 2026-12-07 要求登记，别让它被误读）**：
本 change 的守卫只锁**并发读写的内存安全**（AC-1 race / AC-2 负向对照 / AC-3 UAF）
与**写路径策略不松动**（AC-4）。它**不锁、也不能被引用为**下列口径已钉死的证据：
D4 的 exposure 允许集合、`build_mcp_tool_metadata` 的 title/description 取值规则、
MCP 自动 resync 的接线点。⇒ 全绿**不等于** D4 已闭合；那些口径各自需要自己的
ADR / spec delta 与守卫（见 `.rddf/reviews/2026-12-07-pi-alignment-pending-dispositions.md`）。

## Phase 1：并发守卫先行（**已完成 2026-12-05，T1.3 判定达成**）

### 实测证据（立项期取证，**未改任何生产代码**）

`tests/test_tool_registry_concurrency.cpp` 已落地：4 写线程 × 4 读线程 × 200 轮，
读侧覆盖 `list_metadata` / `list_tools` / `has_tool` / `call_tool` 四条**当前无锁**的路径。

| 判据层 | 结果 | 说明 |
|---|---|---|
| **TSan**（`_tsan` 符号 84 已验） | **112 条 data race**，进程 rc=66 | ⇒ **T1.3 达成：当前实现确实有问题** |
| race 对向分布 | `register_tool_function` 225 · `list_metadata` **81** · `unregister` 29 · `list_tools` 18 · `call_tool` 8 · `has_tool` 2 | 四条无锁读路径**全部命中**，`list_metadata` 居首 ⇒ 与 proposal「读是每轮热路径」的论断一致（不是事后编的理由） |
| **ASan**（`__asan` 符号 35 已验），AC-3 用例 | **`heap-use-after-free`**，读点位于 handler `operator()` 内（`test_tool_registry_concurrency.cpp:171`） | ⇒ 并发 `unregister` 会析构**正在执行中的 `std::function`**，实证 design D2 选 COW 而非 shared_mutex 的理由 |
| 普通构建（无 sanitizer，强制开关） | 24 次采样 **7 次非零退出（≈29%）**，均为 SIGSEGV | 数字来自 24 次复算；早先 8/12 是小样本高估，已订正 |
| 普通构建（默认，CI 路径） | **6/6 稳定通过**（压测被门控跳过） | 见下方运行条件 |

### ⚠️ 两条从这次取证里得到的、必须记下来的教训

1. **「ASan 绿」≠「无并发问题」**：同一份 AC-1 压测在 **ASan 下 3/3 全绿无报告**，
   而 TSan 报 109–112 条 race。ASan 只查**被毒化的内存访问**，数据竞争本身它抓不到
   （rehash 引发的越界读可能落在仍合法映射的堆内）。
   ⇒ AC-1/AC-2 的判定权**只能在 TSan**；ASan 只用于 AC-3 的 UAF。已在 design D7 对齐。
2. **不能把随机崩溃的用例交进 `tests/`**：普构 29% SIGSEGV ⇒ 无条件跑等于把不稳定红灯
   交给每一次提交与 CI。⇒ 已按**构建期 sanitizer 宏**门控：
   - 定义了 `__SANITIZE_THREAD__` / `__SANITIZE_ADDRESS__`（gcc 自动）⇒ 真跑
   - 或显式 `HYDRAFORGE_TOOLREG_STRESS=1` ⇒ 本地想复现时真跑
   - 否则 ⇒ `WARN` + `SUCCEED` + `return` 跳过
     （**不用 Catch2 `SKIP()` 宏** —— 本仓 `tests/AGENTS.md` 模式 #3 记录它会打乱 RAII 析构、
     并行下挂死）
   ⇒ 这也意味着本文件在普通 CI 里**不是** AC-1 的证据；证据只在 TSan 门禁层。

### 为什么没用 Phase 0.7 的 `[!shouldfail]` 已知缺陷机制

该机制要求「缺陷存在时**稳定**失败」，否则修好后 unexpected pass 反而随机红。
并发 race 在普构下 29%、TSan 下稳定 ⇒ 不满足"普构稳定失败"。
**判据本就该在 sanitizer 层**，不在标签层。

### 剩余项

- [x] T1.1 新增 `tests/test_tool_registry_concurrency.cpp`（4 写 × 4 读 × 200 轮，四条无锁读路径全覆盖）
- [x] T1.2 断言三层：①无崩溃 ②终态逐项可复算（该留的在、该注销的不复活）③读线程确实跑过
      （`readers_observing == 4`，防"读线程一秒没跑"造成假过）
- [x] T1.3 当前实现下**必须失败** ⇒ TSan 112 条 race（已达成，见上表）
- [x] T1.4 sanitizer 开关前置校验固化：`nm | grep -c _tsan` = 84、`grep -c __asan` = 35 均 > 0
      （⚠️ 第一次跑 ASan 时该 target **没被重建**，GLOB 缓存过期 ⇒ `__asan`=0 + rc=127，
      若没做这条校验就会误判"ASan 无报错"。这是本仓第二次踩同一个坑，已在 ⓪ 写明）

## Phase 2：COW 快照实现（GREEN）

- [x] T2.1 `Snapshot`（`tools` + `metadata` 两张 map，构造后不可变）—— `registry.h` private 嵌套
      struct；`tools_`/`tool_metadata_` 两个成员**已删除**，`snapshot_` 是唯一状态源
      （不留第二份真源 ⇒ 不可能出现"改了容器没发快照"的漂移）
- [x] T2.2 读者：`load_snapshot()` 在 `unique_ptr<std::mutex>` 保护的极短临界区内
      拷一个 `shared_ptr<const Snapshot>`；`has_tool` / `list_tools` / `list_metadata` /
      `call_tool` 全部改为**在快照上无锁读**。
      ⚠️ 偏差记录：design D3 草图另起了一把 `publish_mtx_`；实现**复用现有 `mutation_mutex_`**
      （同一把锁 ⇒ 无锁序面，且写者本来就要它做写-写互斥）。代价写进头文件：
      写者持锁期间完成"拷+改+发"（N=203 实测一次 ≈ 50–90 µs）⇒ 写风暴期间读者
      的 `load_snapshot()` 可能等到该量级。写极少（启动期 + 显式 resync）故取此取舍
- [x] T2.3 写者：`register_tool_function` / `unregister_tool_function`
      改为「拷当前快照 → 改 → 发布」；**四项策略校验原样留在写路径开头**（硬约束 3）
- [x] T2.4 `llm_tools_` / `cost_callback_` **不动**，但在头文件注明不在保证范围（D1）
- [x] T2.5 `registry.h:90-92` 那句「读路径不加锁，假设写路径单线程或外部同步」
      **替换**为精确的保证声明 + 排除项 + TOCTOU 声明（D5）。
      ✅ 定性更正（critic 2026-12-07 build 项）：`src/common/tools/registry.h` **不是**
      公开契约头（公开面是 `include/agenticdsl/contract/itool_registry.h`），且实测该
      contract 头**不含任何并发/加锁承诺**（grep 线程|加锁|thread|mutex|mutable = 0 命中）
      ⇒ 本项**不需 ADR、不触 PDK 双仓同步**。措辞按硬约束 1（`tasks.md:20`）执行：
      只写「函数工具面具备并发保证」，MUST NOT 写「`ToolRegistry` 是线程安全的」

## Phase 3：语义与回归锁定

- [x] T3.1 AC-4 逐项守卫：重名抛 / 空名抛 / 危险类别免审批抛 /
      `min_layer ∉ allowed_layers` 抛 / unregister 未知名 no-op /
      **`has_tool`→`call_tool` 跨快照窗口以 call 结果为准**（D5 的 TOCTOU 语义显式断言）
      ⇒ 落点：`tests/test_tool_registry.cpp`（四项校验 + **失败零状态变更** + unregister
      未知名 no-op，含「危险类别但**要求审批** ⇒ 必须注册成功」的正对照 ——
      只有反例没有正例的话，「一律拒绝危险类别」这种更严的错实现也能全绿）；
      TOCTOU 落点：`tests/test_tool_registry_concurrency.cpp` 的 `[toctou]` 用例
      （单线程显式注销模拟"另一个线程赢了"，不靠时序赌）
      ⚠️ 实测教训：本条第一版把「失败零状态变更」的比较基准取错了（漏算中间那次
      **合法**注册）⇒ 跑基线时才暴露 ⇒ 佐证"守卫必须先真跑一遍"
- [x] T3.2 可移动性守卫：`static_assert(std::is_move_constructible_v<ToolRegistry>)`
      + 一个按值返回 registry 的用例（锁住硬约束 2，防将来有人换成裸 mutex 把它改坏）
- [x] T3.3 既有零回归：`test_tool_registry` / `_v2` / `_interface` /
      `test_secure_tool_registry` / `test_tool_coordinator*` / `test_tool_exposure_*` 全绿
- [x] T3.4 AC-5 热路径耗时对照：`list_metadata()` 改前/改后各测一组（给可复算的数字，
      不写"应该差不多"）
      | 测量 | 改前（裸容器） | 改后（COW） |
      |---|---|---|
      | 单次 `list_metadata()`，203 项，3 轮各自 best-of-5 | 54.4 / 82.9 / 91.2 µs（均值 **76.2**） | 74.7 / 81.4 / 78.1 µs（均值 **78.1**） |
      | 3000 次整表读总耗时 | 233.6 / 344.5 / 292.9 ms（均值 **290.3**） | 241.8 / 255.9 / 287.6 ms（均值 **261.8**） |
      ⇒ 两组的**均值差在运行抖动之内**（跨轮抖动最大到 1.7×），不构成可测回归。
      ⇒ 另加一条**同一次运行内**的比值判据（不依赖"改前那个二进制"的重编时序）：
      拿一个同规模裸 map 做整表拷贝对照，断言 COW 读 < 裸 map 读的 2×
      （实测 77.6 µs vs 88.0 µs ⇒ **0.88×**，即新增的「锁 + 引用计数」低于测量分辨率）。
      ⚠️ 计时判据**只在普通构建断言**：TSan 把单次耗时从 ~78 µs 放大到 ~4.5 ms（约 50×），
      在 sanitizer 下用绝对阈值或比值判"生产热路径有没有变慢"是**错误的判据来源**
      ⇒ 该用例在 sanitizer 下只报数、不断言（`timing_gate_applies()`）

## Phase 4：AC-3（COW 的关键收益）与负向对照

- [x] T4.1 UAF 守卫：A 线程调用一个会等待的 handler，B 线程并发 `unregister_tool_function`
      ⇒ **ASan 下 0 报错** + 调用正常返回（这是 A 方案 `shared_mutex` 做不到的点，
      必须在文档里写明「选 COW 而不是 shared_mutex」的实测依据）
      ⇒ 实测：ASan（`__asan` 符号 35 > 0 已验）**0 报错 / 817 断言全过**；
      而 Phase 1 在同一用例上实测 `heap-use-after-free`（读点 handler `operator()` 内）。
      ⇒ 「选 COW 而非 `shared_mutex`」的实测依据 = 突变体 **M3**：只把
      `call_tool` 改成「取到 handler 地址后**先释放快照引用**再调用」（= 旧实现的裸引用语义），
      ASan 立刻报 `heap-use-after-free` ⇒ 证明「持有快照引用跨整个调用」是**承重**的，
      而不是"反正也没崩"。这正是 `shared_mutex` 方案做不到的点（它要么锁内拷
      整个 `std::function`、要么持裸引用）
- [x] T4.2 **AC-2 负向对照**：把读路径改回裸容器访问的突变体 ⇒ 同一用例 MUST 报 race；
      结果写进 commit message
      ⚠️ COW 之后「裸容器」已不存在（`tools_`/`tool_metadata_` 成员被删）⇒ 用三个
      **等价**突变体覆盖同一意图，且都实测变红：
      | 突变体 | 做法 | 结果 |
      |---|---|---|
      | **M1** | `load_snapshot()` 不持锁（= 裸访问发布指针） | TSan **391 条 race**（栈顶含 `swap<Snapshot const*>` 与 `_Hashtable::size()`） |
      | **M2** | 写者 `const_cast` 就地改已发布快照（不 COW） | TSan **64 条 race**（栈顶 `_Hashtable` 插入 vs 读者遍历） |
      | **M3** | `call_tool` 先释放快照引用再调 handler | ASan **heap-use-after-free** |
      ⇒ M1 证「极短临界区」承重；M2 证「COW 而非就地改」承重；M3 证 AC-3 的守卫非空断言
- [x] T4.3 若 T4.2 报不出 race ⇒ **判定用例无效**，回到 T1 重造并发场景，
      不得用"实现已经对了"来解释假绿
      ⇒ 未触发：三个突变体都报得出（M1=391 / M2=64 / M3=UAF），现实现 0 race

## Phase 5：解锁 Phase 4.1 的遗留（AC-8）

- [x] T5.1 订正 `src/common/mcp/mcp_manager.h` 里「`ToolRegistry::list_tools()` 读路径无锁」
      的表述 ⇒ 改为引用新保证，并说明「本批之后 worker 侧注册在并发上已安全」
      ⇒ 实际订正**四处**（不止头文件那一处）：`mcp_manager.h` 的并发形态说明段、
      `take_pending_resync()` 的注释、`resync()` 的「安全点」注释、
      `mcp_manager.cpp` 里 `claim()` 内的同款说法。
      ⚠️ 语义澄清（别改反）：`resync()` 建议的「装配期 / 会话边界」现在是一条
      **语义**要求（不要让工具集在半轮里变化），**不再是**内存安全要求。
      主线程串行注册的**理由也换了**：旧理由是"否则与声明集读竞争"（已不成立），
      新理由是硬约束 12（`start()` 返回时声明集必须已完整）+ 简单 ⇒ 见 T5.2
- [x] T5.2 **P78 转可探**：在 `McpManager::start()` 执行期间并发读注册表，
      则「worker 线程注册」与「主线程注册」两种实现 MUST 可被 TSan 区分
      ⇒ 补进 `tests/test_mcp_startup_concurrency.cpp`
      ⚠️ **判据方法已更正（必须记录，不能算按原文交付）**：原文假设"worker 侧注册"会
      因并发读写产生 race 从而可被 TSan 区分 —— 但**本 change 落地之后那个前提消失**
      （函数工具面已是 COW 无锁读，worker 侧注册**不再产生 race**）⇒ TSan 对这个区分失效。
      改为**确定性**判据：测试侧用一个记录线程归属的 `ToolRegistry` 子类（只 override
      写路径两个虚函数并转调基类 ⇒ **不改生产 API**），断言
      ① `start()` 期间**每一次**注册表写都发生在调用 `start()` 的那个线程；
      ② 期间确有另一线程在读注册表（`polls > 0`，防"根本没并发读"造成假过）；
      ③ 并发读之后终态工具数仍等于 `report.tools_registered`（读者不会看到"写了一半"）。
      ⇒ 这比"赌一次 race 撞上"更强：负向对照 **M4**（把 `claim()` 挪进 worker、主线程不再注册）
      实测**确定性变红**（2 条线程归属断言失败），且不依赖调度时序。
      附带收益：该用例在 TSan 下同时跑真实 MCP 启动写 + 并发读 ⇒ 是 COW 在**生产路径**上的现场验证
- [x] T5.3 把 `.rddf/reviews/2026-12-04-phase4-mcp-client-arch-review.md` 的
      「遗留 7：`ToolRegistry` 读路径无锁」标为**已解除**，并在
      `AGENTS.md` Phase 4.1 条目的遗留段回填一句（不新开条目，避免历史断言被改写）

## Phase 6：收口

- [x] T6.1 门禁全跑（§⓪ 基线表逐项，含 evolution 的既有失败需再次基线对照说明）
      | 判据 | 基线（2026-12-05 记录） | 本轮实测（2026-12-07） |
      |---|---|---|
      | 根 run `-LE must_realllm -E test_skill_interpreter` | 323/323 | **325/325**（分母 +2 = 本批新增 `test_mcp_line_framer` 与既有项增量；本会话内单元 A 前的同口径是 324，与交接表的 323 差 1，已在交接里标注） |
      | examples `-LE must_realllm` | 47/47 | **47/47** |
      | T3.3 点名集（tool_registry ×4 / secure / coordinator* / exposure*） | — | **10/10** |
      | evolution `-LE must_realllm` | 9/9 | **9/9** |
      | evolution 不带 `-LE` | 9/10（1 既有失败） | **9/10**，同一条 `test_l2_real_llm_e2e` :86 ⇒ **本轮重做基线对照**：`git checkout d211b671 -- src/common/tools/registry.{h,cpp}` 重建后**同样在 :86 失败、`response` 全为 null、4 passed/1 failed** ⇒ 与本批无关，结论成立 |
      | `adr_lint` / `docs_drift_audit` / `gen-improvement-index --check` | ✓ / 0 DRIFT / ✓ | ✓ / **0 DRIFT 0 WARNING** / ✓（101 份） |
      | TSan（`__tsan` 24–27 > 0） | 112 race | **0 race**（test_tool_registry_concurrency 817 断言 + MCP/tools 8 binary） |
      | ASan（`__asan` 35 > 0） | heap-use-after-free | **0 报错**（817 断言） |
- [x] T6.2 **contract 头必须仍 17**：`git diff --name-only -- include/agenticdsl/contract/` 为空
      + `test_sync_pdk_contract.sh` 0 错误 ⇒ 未触发停下交回项，**无需 PDK 双仓同步**
      ⇒ 实测：`git diff --name-only -- include/agenticdsl/contract/` **为空**；
      `bash tests/test_sync_pdk_contract.sh` **0 错误 / 17 头 / 0 漂移**。
      ⚠️ 顺带核实：`itool_registry.h` 本身**不含任何并发/加锁承诺**
      （grep `线程|加锁|thread|concurren|mutex|mutable|假设` = 0 命中）
      ⇒ 头文件措辞全部落在 `src/common/tools/registry.h`，不属 contract 面
- [x] T6.3 `openspec validate 2026-12-05-tool-registry-read-safety --strict` **实跑** ⇒ 归档
      ⇒ 实跑结果：`Change '2026-12-05-tool-registry-read-safety' is valid`（exit 0）。
      ✅ **归档已执行（2026-12-07，作者放行）**：`git mv openspec/changes/2026-12-05-tool-registry-read-safety
      openspec/changes/archive/` + `git add -f` **单个目录**（未用 `git add -f openspec/changes/archive`）。
      **5 文件完整性已核**：`.openspec.yaml` / `proposal.md` / `design.md` / `tasks.md` /
      `specs/tool-registry-concurrency/spec.md`（Day-5 4-file 教训的口径 = 5 文件）。
      ✅ **归档前 critic 增量审已跑**：第 1 轮 = **APPROVE_WITH_CONDITIONS / mergeable: yes /
      0 BLOCKER / 3 SHOULD_FIX + 3 NITS**，留痕
      `.rddf/reviews/2026-12-05-tool-registry-read-safety-arch-review.md`。
      三条 SHOULD_FIX **全部当批处置**（不只记录）：① design.md 四处同步实现偏差（原本只在
      tasks.md 记了 ⇒ 归档会把"设计说 A、实现做 B"冻进 archive）；② `registry.h` 排除项粒度
      （原来只点名 `get_llm_params`，实际 LLM 工具面**四个方法**全无保证）；
      ③ 新增机械守卫 `scripts/check-toolregistry-contract-doc.py` → ctest
      `housekeeping_toolregistry_contract_doc`（spec R3「声明 MUST 已告知」原本完全靠人读注释）。
      ⇒ 复验：根 run **326/326**、examples **47/47**、TSan 0 race、ASan 0 报错、
      注入自检两组（删排除项 / 改成无否定标记的承诺）实测变红后还原
      （`git mv` + `git add -f` **单个目录**，⚠️ 不要 `git add -f openspec/changes/archive`
      —— 那会把历史上未跟踪的 841 个归档文件一起扫进 commit，Phase 4.1 实测踩过）
- [x] T6.4 `docs/active-status.md` 的 OpenSpec active 数改回**命令取值**（不手写数字）
      ⇒ 该行原先手写 `**0**` 已订正为命令取值（实测 = **1**：本 change）；
      顺带修掉同一格内自相矛盾的一处（同一段既写"phase4-mcp-client 已归档"又写
      "OpenSpec active（未实施）：`2026-12-04-phase4-mcp-client`" ⇒ 改为"当时 active 而后已落地归档"，
      不改写历史内容本身）
- [x] T6.5 并发契约的文档归属：`AGENTS.md` 工程模式区补一条（本仓「并发契约仍无 ADR 归属」
      是有记录的旧债，见 `docs/active-status.md` 的 3.2b 条目残余说明）
      ⇒ `AGENTS.md` §ENGINEERING PATTERNS 治理层已补 **Pattern #15**
      （COW 不可变快照 = 读多写少共享表的默认解法：6 步 + 保证边界写法 + 5 条反模式 +
      本轮 case study 与三个突变体）。编号取 #15 是因为 **#13/#14 已被挂号为候选**
      （signal handler / env_vars redaction），避免占坑冲突。
      ⛔ **是否需要 ADR 级记录：未决，等作者裁定**（原文即要求先问，不自造 ADR）——
      本轮只改了 `src/common/tools/registry.h`（非 contract 面），若作者认为
      「IToolRegistry 的并发语义」应有 ADR 归属，需另开 architect 会话
- [ ] T6.6 commit 带 `[Reverse Indicator]` 五字段 ⇒ **push 等作者确认**
      ✅ 五字段已写进 `212ae563` / `597edc53` / `65ea8e92` 与归档 commit；
      ⛔ **push 仍未执行**（待作者确认；`origin/main` 当前已被**非本会话**推进到 `5b536b87`）。

## 遗留（**明确不在本 change 范围**）

- **`llm_tools_` 面的并发保证** ⇒ 需先解决 `get_llm_params()` 的引用逃逸，
  而那是 `IToolRegistry`（contract）签名变更 ⇒ 停下交回项，需 architect + PDK 双仓同步。
- **`has_tool`→`call_tool` 的原子性** ⇒ 需要新增 API（如 `try_call`），同样动 contract。
- **MCP 自动 resync 的实际接线**（接在哪个安全点）⇒ 本批只解除阻塞，另立 change。
- **`std::atomic<std::shared_ptr>` 迁移** ⇒ 待 libstdc++ 对该支持稳定后另行评估。
