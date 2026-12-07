# 提案 — ToolRegistry 读路径并发安全（COW 快照）

## Why

`ToolRegistry` 当前**只有写路径加锁**（`registry.cpp:99/120/126` 的 `mutation_mutex_`），
而**读路径全部裸访问**同一批容器：

| 方法 | 位置 | 是否加锁 | 访问的容器 |
|------|------|---------|-----------|
| `register_tool_function` / `unregister_tool_function` / `register_llm_tool` | `:99/:120/:126` | ✅ | `tools_` / `tool_metadata_` / `llm_tools_` |
| `list_metadata` | `:185-191` | ❌ | 遍历 `tool_metadata_` |
| `list_tools` | `:86-97` | ❌ | 遍历 `tools_` + `llm_tools_` |
| `has_tool` / `call_tool` | `:69/:73` | ❌ | 查 `tools_` |
| `is_llm_tool` / `get_llm_params` / `call_llm_tool` | `:130/:134/:142` | ❌ | 查 `llm_tools_` |
| `set_cost_callback` | `registry.h:77` | ❌ | 写 `cost_callback_` |

`registry.h:90-92` 把这个取舍**写成了注释**：

> 读路径（has_tool/list_tools/call_tool/is_llm_tool/get_llm_params）不加锁，
> **假设写路径单线程或外部同步**。

这不是疏漏，而是归档 change **`harness-rsi-remove-governance` 的 design D3**（commit `714764d4`）
当时的显式决定：「mutation 写路径加锁 / 读路径不加锁，**文档化约束**」——
那是为 G1 那一个用例选的**最小并发面**，不是「本类永远只被单线程写」的长期承诺。

### 为什么现在必须动它

1. **`list_metadata()` 在每轮都被读，且读的是整张表**：
   `build_tool_declarations()` → `registry.list_metadata()`（`tool_declarations.h:69`）
   被 harness **每轮重算声明集**调用（`agent_harness.cpp:315/420`）。
   一旦任何线程在此刻写表，`unordered_map` 的 rehash 会让遍历**当场 UB**——不是"读到旧数据"，
   是迭代器失效。而 1.4a 之后这条路径是**每轮必经**。
2. **契约上已经允许运行期写**：`IExtensionRegistry::register_extension_tool`
   （`iextension_registry.h:298`，PDK 公开 ABI）转发到**宿主同一个** `IToolRegistry`
   （`extension_registry.cpp:232` 的注释明写「写的是同一份存储」）。
   ⇒ 插件在**任何时刻**调它都合法，而宿主读到一半就 UB。今天没炸只因为
   **生产代码里该函数零调用方**（实测 `grep -rn register_extension_tool src/ pdk/ examples/`
   只有声明与接口，无调用者）——这是**运气**，不是设计。
3. **它正卡着 Phase 4.1 留下的两个已登记缺口**（critic S4/S5 + 探针 P78）：
   - MCP 的 `resync()` 机制与守卫都在，但**装配层不敢自动调**：自动重注册 = 在工作线程写
     这张读路径无锁的表 ⇒ data race ⇒ demo 只能持**陈旧工具集**。
   - 探针 **P78**（「把注册挪到 worker 线程」与「主线程注册」应可区分）至今**不可探**，
     根因同样是「测试与 TSan 都不在 `start()` 期间读注册表」⇒ 并发形态只是防御性选择，
     不是被测不变量。
   - `AGENTS.md` 的 #63 与 `.rddf/reviews/2026-12-04-phase4-mcp-client-arch-review.md`
     遗留 7 都点名了这条（"若要运行中热增删 MCP 工具必须先给它加读同步"）。

### 定级诚实性（不夸大）

⚠️ **今天没有并发写在跑**（上面第 2 点的零调用方事实 + MCP 注册在主线程）
⇒ 本 change **不是修一个在跑的 bug**，而是
**消除核心类的潜在 UB + 兑现契约上已允许的并发语义 + 解锁两项已登记的阻塞缺口**。
故定级 🟠 P1，不是 P0。

## What Changes

1. **函数工具面（`tools_` / `tool_metadata_`）改为 COW 快照**：
   写者构造**新的不可变快照**后发布；读者只取一次快照（极短临界区内拷贝一个 `shared_ptr`），
   之后**无锁**在快照上查/遍历。⇒ 读路径 wait-free 化，且写者永不阻塞读者的遍历。
2. **顺带消除一个 A 类方案解决不了的问题**：`call_tool` 查到 handler 后调用它，
   期间若并发 `unregister_tool_function`，handler（`std::function`）会被析构 ⇒ 悬垂调用。
   COW 下**旧快照连同 handler 一起活着**，进行中的调用天然安全，
   不需要「在锁内把 std::function 拷出来」这种每调用一次的额外拷贝。
3. **契约文本落地**：在 `src/common/tools/registry.h` 写清**哪些方法**具备并发保证、
   哪些**不具备**（见 Non-goals），替换现在那句笼统的「假设写路径单线程或外部同步」。
4. **守卫**（本 change 的主要交付物，没有它第 1 条只是自述）：
   新增并发用例：N 个写线程（register/unregister）× M 个读线程
   （`list_metadata` / `list_tools` / `has_tool` / `call_tool`）压同一张表，
   **TSan 0 warning** 且终态可断言；
   ⚠️ 并配 **负向对照**：把读路径的快照获取改回裸容器访问后，同一用例**必须报 race**
   —— 否则这条守卫和 P78 一样只是装饰（本仓已多次踩「假绿守卫」，见 AGENTS.md 模式 #7/#10）。
5. **解锁后续（本批不做，只解除阻塞）**：MCP `McpManager` 的自动 resync 接线
   （Phase 4.1 遗留 7）与探针 P78 的可探性。

## Non-goals

1. **不改 `get_llm_params()` / `call_llm_tool()` / `llm_tools_` 的并发语义**。
   `get_llm_params` 返回 **`const LLMParams&`**（`itool_registry.h:171`，
   而它是那 **17 个 `PDK_CONTRACT_DEPS`** 之一）：引用会逃逸出任何锁/快照的保护期，
   在 COW 下**无法**保证安全；**改成返回值 = 动 contract 头 ⇒ 契约变更 + 双仓发布**（即 Phase 4.1 交接里那条标为「D8」的**停下交回项**，与本文编号无关）
   ⇒ 本 change 明确**不做**，并在头文件把「LLM 工具面不在保证范围内」写死。
   ⚠️ 这是**故意留的口子**，不是遗漏：动它要单独走 architect + PDK sync。
2. **不改 `IToolRegistry` 接口的任何签名**（同上；改即触发「contract 头改动」停下交回项）。
3. **不做 `SecureToolRegistry` 的独立加锁**：它是委托式（`secure_tool_registry.cpp:268-280`），
   底层保证成立即成立；只补断言不重造。
4. **不引入并发哈希 / 分桶锁**（表规模 <100、写极少，属过度工程）。
5. **不接线 MCP 自动 resync**：本批只解除阻塞；接在哪个安全点是另一个决定。
6. **不动 `set_cost_callback` 的时序**（`engine.cpp` 在 `run()` 启动时设一次，非并发面）。

## Acceptance Criteria

- [ ] **AC-1** 并发压测：≥4 写线程 × ≥4 读线程对同一 `ToolRegistry` 持续 register/unregister
      与 `list_metadata`/`list_tools`/`has_tool`/`call_tool`，**TSan 0 warning**、无崩溃，
      终态工具集合与操作序列可复算一致。
- [ ] **AC-2 负向对照**：把读路径临时改回裸容器访问后，**同一用例必须报 race**
      （探针有效性的唯一证明；不得只交正向结果）。
- [ ] **AC-3** 进行中的 `call_tool` 不被并发 `unregister_tool_function` 打死：
      线程 A 调用一个会等待的工具 handler，线程 B 并发注销它 ⇒ 调用正常返回、无 UAF
      （ASan 下复跑，`nm | grep -c __asan` > 0 为前置）。
- [ ] **AC-4** 单线程语义**逐项不变**：重名仍抛 `already registered`、空名仍抛
      `name must not be empty`、`unregister` 未知名仍是 no-op、
      危险类别 + 免审批仍被拒（`registry.cpp:100-112` 的四处校验（空名 / 重名 / 危险类别免审批 / `min_layer ∉ allowed_layers`）不得松动）。
      ⇒ 既有 `test_tool_registry*` / `test_tool_coordinator*` / `test_secure_tool_registry`
      全部零回归。
- [ ] **AC-5** 声明集热路径不劣化：`list_metadata()` 的每轮开销不得因加锁而变成串行点
      （给一个可复算的前后对照，不是"应该差不多"）。
- [ ] **AC-6** 头文件契约文本明确区分「有保证 / 无保证」两组方法，
      且 `get_llm_params` 的**排除**与其理由（contract 签名变更属停下交回项，本批不动）写在注释里，不留歧义。
- [ ] **AC-7** 既有全量门禁零回归：根 run ≥323、examples ≥47、evolution 10/10
      （除既有 must_realllm 失败需基线对照说明）、`adr_lint` / `docs_drift` /
      `gen-improvement-index --check` / `test_sync_pdk_contract.sh`（**contract 头必须仍 17**）全绿。
- [ ] **AC-8** 本 change 落地后，Phase 4.1 的 P78 变为**可探**（在 `start()` 期间并发读注册表，
      「worker 注册」与「主线程注册」应能被 TSan 或行为断言区分），并在其守卫里补上。

## Capabilities

- 核心工具表具备**运行期可安全增删**的能力，且**每轮声明集构建**不再与之冲突。
- 解锁：MCP 运行中 resync（陈旧工具集问题）、插件运行期注册工具、后续热重载类需求。
- 把一个**只存在于注释里的假设**变成**被测不变量**（正向守卫 + 负向对照都在）。

## Impact

- **改动面**：`src/common/tools/registry.{h,cpp}`（函数工具面改 COW 快照）
  + 新 `tests/test_tool_registry_concurrency.cpp`
  + 既有 `test_tool_registry*.cpp` 补断言（AC-4 逐项）
  + Phase 4.1 侧：`mcp_manager.h` 注释订正 + P78 守卫（AC-8）
  + 文档：`docs/architecture/capability-application-map-2026-08.md` 或 as-built 的并发契约处
    补一句；`.rddf/reviews/2026-12-04-phase4-mcp-client-arch-review.md` 遗留 7 标解除。
- **不碰**：`include/agenticdsl/contract/**`（17 头不变 ⇒ 无需 PDK 双仓同步）。
- **风险**：
  1. COW 下 `has_tool` 与紧随其后的 `call_tool` 之间可能看到不同快照（TOCTOU）。
     ⇒ 现状同样有此窗口且**更危险**（无同步）；本批需在守卫里显式断言「以 call 结果为准」
     的语义，并在头文件写明**不保证跨调用原子性**（要原子需新 API，属后续）。
  2. 写放大：每次写重建整张快照。O(N) with N<100，且写极少 ⇒ 可接受；AC-5 兜住读侧。
  3. `unique_ptr<std::mutex>` 的存在是为保持 `ToolRegistry` **可移动**（`registry.h:93` 注释）
     ⇒ 新成员同样不得破坏可移动性（实测确有依赖：`test_agent_composition.cpp:28` 的 `return registry;`、
     `test_pdk_chat_session_protocol_labeling.cpp:147/176` 的 `ToolRegistry registry = make_registry();`）。
- **估时**：1.5 天（含并发守卫 + 负向对照 + ASan/TSan 双跑）。
- **依赖**：无（不依赖 D4 签批，不依赖 4.3/4.4）。
- **与既有签批面的关系**：**扩展**（非反转）`harness-rsi-remove-governance` design D3 ——
  D3 当时只承诺「写-写互斥 + 读路径文档化约束」，本批把读路径纳入保证并**替换那句注释**；
  须在 design.md 里显式写 supersede 关系，不得静默违反。
