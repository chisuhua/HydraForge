# 设计 — ToolRegistry 读路径并发安全

> **与既有签批面的关系**：本设计**扩展**（不是反转）归档 change
> `harness-rsi-remove-governance` 的 **design D3**（commit `714764d4`）。
> D3 当时的决定是「写路径加 `std::unique_ptr<std::mutex>` / **读路径不加锁，文档化约束**」
> —— 那是为 G1 单一用例选的**最小并发面**，并在 `registry.h:90-92` 留下
> 「假设写路径单线程或外部同步」这句话。
> 本批把函数工具面纳入并发保证 ⇒ **必须替换那句话**，并在 §六 写清 D3 的哪些部分原样保留。
> ⚠️ 不动 `IToolRegistry` 任何签名（那 17 个 `PDK_CONTRACT_DEPS` 之一）⇒ 不触发「contract 头改动」停下项。

---

## D1. 保证范围：只覆盖函数工具面，明确排除 LLM 工具面

| 容器 | 是否在保證范围 | 原因 |
|------|--------------|------|
| `tools_`（`string → std::function`） | ✅ | 声明集与调用热路径都走它 |
| `tool_metadata_`（`string → ToolMetadata`） | ✅ | `list_metadata()` 每轮被 `build_tool_declarations` 读整张表 |
| `llm_tools_` | ❌ **排除** | `get_llm_params()` 返回 **`const LLMParams&`**（`itool_registry.h:171`）—— 引用会逃逸出任何锁/快照的保护期，在快照式实现下**无法**保证有效；改签名即动 contract 头 ⇒ 属**停下交回项**（见下方编号说明） |
| `cost_callback_` | ❌ 排除 | `engine.cpp` 在 `run()` 启动时设一次，非并发面（保持 D3 现状） |

⇒ 头文件的保证声明 MUST 写成「**函数工具面**具备并发保证」，
MUST NOT 写成「`ToolRegistry` 是线程安全的」——后者会因为 `llm_tools_` 的排除而变成假话。
这是本设计最重要的一条边界，也是最容易被后来人简化成一句错话的地方。

## D2. 机制选型（4 选 1）

| 方案 | 做法 | 结论与理由 |
|------|------|-----------|
| **A** `std::shared_mutex` 全读写覆盖 | 读 `shared_lock`、写 `unique_lock` | ❌ **否**。① 读者要**持共享锁跨整个 `list_metadata()` 遍历**（拷 N 份 ToolMetadata）⇒ 写者在持续读流下**饥饿**，`shared_mutex` 在无写者等待时也不便宜；② 更要命的是 `call_tool`：拿到 `ToolFunc&` 后必须**在释放锁前拷贝整个 `std::function`**（否则并发 `unregister` 析构它 ⇒ 悬垂调用），而 `ToolFunc` 里可能捕获了状态 ⇒ 每次调用一次 function 拷贝，热路径白付钱。 |
| **B** **COW 不可变快照 + 原子发布** | 写者构造新快照后发布；读者在极短临界区拷一个 `shared_ptr<const Snapshot>`，之后**无锁**读 | ✅ **选它**。① 读侧几乎零开销（一次 shared_ptr 拷贝 + 无锁查表）；② **进行中的调用天然安全**：handler 随旧快照一起存活，不需要 A 那种锁内 function 拷贝；③ 写极少（启动期 + 显式 resync），O(N) 重建在 N<100 下可忽略；④ 语义清晰：读者看到的是一个**一致的时间点切片**，不会读到「写了一半」的表。 |
| **C** 维持现状，靠调用方外部串行化 | 谁写谁自己保证没有并发读 | ❌ **否**，且这就是**当前被卡住的状态**：MCP 因此不敢自动 resync（Phase 4.1 遗留 7）、探针 P78 至今不可探。而 `IExtensionRegistry::register_extension_tool`（`iextension_registry.h:298`，公开 ABI）**已经在契约上允许插件运行期写** ⇒ 继续选 C 等于把一个已知 UB 面写在公开接口上却靠"反正没人调"活着。 |
| **D** 分桶锁 / 并发哈希表 | 细粒度锁或三方库 | ❌ **否**。N<100、读远多于写、写极少 ⇒ 细粒度优化的收益是零，复杂度与新增依赖是实打实的（本仓工具表是每轮必经，引入三方并发容器的审计成本不划算）。 |

## D3. COW 的具体形态（为什么不用 `std::atomic<std::shared_ptr>`）

```
struct Snapshot {                       // 构造后**永不修改**
  std::unordered_map<std::string, ToolFunc> tools;
  std::unordered_map<std::string, ToolMetadata> metadata;
};
std::shared_ptr<const Snapshot> snapshot_;   // 发布指针
std::mutex publish_mtx_;                     // 只保护「写者换指针」+「读者拷 shared_ptr」
```

> ⚠️ **实现偏差（2026-12-07，落地后回填；本节为准）**：代码里**没有** `publish_mtx_` ——
> 实现**复用既有的 `mutation_mutex_`**（`registry.h:138`），因为写者本来就需要它做写-写互斥，
> 再加一把锁只多一个锁序面而没有多换来正确性。下方两条推论因此需要按实测修正：
> ① 「写者 `lock(publish_mtx_)`」实际是 `lock(mutation_mutex_)`；
> ② **「读侧不会变成串行点」这句只有一半成立** —— 读者自己的临界区确实只有一次指针拷贝，
>   但**读者会排在写者的「拷 203 项 + 改 + 发布」之后**（实测一次 ≈ 50–90 µs），
>   而这正是独立 publish 锁原本要避免的事。取舍理由与代价已写进 `registry.h` 头注释与
>   `tasks.md` T2.2；本仓写极少（启动期 + 显式 resync），故接受该延迟。
>   ⇒ 若将来出现「运行期高频增删工具」的场景，应改回双锁而不是改判据。

- **读者**：`auto snap = load_snapshot();` —— 临界区里只做一次 `shared_ptr` 拷贝（纳秒级），
  之后查表/遍历**完全不持锁**。
- **写者**：`lock(publish_mtx_)` → 基于当前快照**复制并改一份新的** → `snapshot_ = 新` → 解锁。
- ⚠️ **为什么不用 `std::atomic_load/std::atomic_store` 自由函数**：这两个在 C++20 已被标记
  deprecated，本仓是 C++23（commit `be0600e`）+ gcc-14 ⇒ 会带 deprecated 告警，
  且 `docs_drift`/LSP 纪律检查对新增告警敏感。
- ⚠️ **为什么不用 `std::atomic<std::shared_ptr<T>>`（C++20）**：libstdc++ 14 对它的支持
  存在但历史上实现质量不稳（部分平台退化为内部自旋锁），且它会改变成员的
  **可移动性**——见 D4。**短 mutex + 普通 shared_ptr** 是行为最可预测、最容易证伪的组合。
- **读侧的临界区会不会重新变成串行点？** 读者**自己**不会：临界区里只做一次指针拷贝
  （不含遍历、不含拷贝 N 个 ToolMetadata），这正是 AC-5 要实测的东西（前后对照），
  而不是靠嘴说"应该很快"。
  ⚠️ 但**单锁实现下读者会被写者挡一次**（见上方偏差注记）：实测改前/改后单次
  `list_metadata()` = 76.2 µs vs 78.1 µs 均值（差值在跨轮抖动 1.7× 内），
  同次运行内与同规模裸 map 拷贝对照 = **0.88×** ⇒ 生产热路径无可测回归。

## D4. 可移动性是不能破坏的既有约束

`registry.h:93` 用 `std::unique_ptr<std::mutex>` 而不是裸 `std::mutex`，注释写明理由：
「保持 `ToolRegistry` 可移动」。实测确有依赖：
`test_agent_composition.cpp:28` 的 `return registry;`、
`test_pdk_chat_session_protocol_labeling.cpp:147/176` 的 `ToolRegistry registry = make_registry();`。

⇒ 新增的锁**同样必须**用 `unique_ptr<std::mutex>`（`std::mutex` 不可移动、
`std::atomic<shared_ptr>` 也不可移动）。这条是**硬约束**，写错直接编译失败或测试红。
⚠️ 落地时**没有新增锁**（复用 `mutation_mutex_`，见 D3 偏差注记）⇒ 可移动性由
`registry.h:138` 的既有 `unique_ptr<std::mutex>` 维持，并由
`tests/test_tool_registry_concurrency.cpp` 的 `static_assert` + 按值 move 用例锁住
⇒ 将来若有人换成裸 mutex 或 `atomic<shared_ptr>`，编译期就会红。

## D5. 已知的语义缺口：跨调用不原子（TOCTOU），本批**不修**但必须写出来

`has_tool(name)` 与紧随其后的 `call_tool(name, ...)` 之间可能跨了两个快照
⇒ 前者 true、后者报 `Tool not found`。**现状更糟**（无同步 ⇒ 不只是值不一致，是 UB），
所以这不是退化，但**不能不说**：

- 头文件 MUST 写明「不保证跨调用原子性」。
- 守卫 MUST 显式断言「**以 `call_tool` 的结果为准**」的语义，而不是假装 `has_tool` 是承诺。
- 真要原子（例如 `try_call` 一次完成查+调）需要**新增 API**，属后续项
  （新增 `IToolRegistry` 虚函数 = 动 contract ⇒ 属停下交回项，必须单独走 architect）。

## D6. 与既有校验逻辑的关系：一条都不能松动

`register_tool_function` 现在做四件**策略**校验（`registry.cpp:100-112`）：
空名抛 / 重名抛 `already registered` / **危险类别（Execute·Network·StateModify）+ plan&agent 都免审批 ⇒ 抛** /
`allowed_layers` 非空但不含 `min_layer` ⇒ 抛。

⇒ 改快照时这些校验 MUST 原样保留**在写路径上**（不能在"构建新快照"时被跳过），
且 AC-4 要求逐条有断言。第三项尤其重要：Phase 4.1 的 MCP 工具正是靠
「category=Network + approval 要求审批」才不被这道校验拒掉——
静默松动会让一个本该 fail-closed 的守卫消失。

## D7. 守卫设计（本 change 的交付核心）

没有 §D7 就没有本 change——D1–D6 都只是自述，判定权在守卫。

1. **正向（AC-1）**：`test_tool_registry_concurrency.cpp` —— ≥4 写线程（register/unregister
   交替）× ≥4 读线程（`list_metadata` / `list_tools` / `has_tool` / `call_tool` 混合），
   跑固定迭代数；断言 ①无崩溃 ②终态集合可复算 ③**TSan 0 warning**。
2. **负向对照（AC-2，不可省）**：把读路径临时改回裸容器访问（一个突变体），
   **同一用例必须报 race**。
   ⚠️ 这条是本仓用血换来的教训：Phase 4.1 里 **P83（反序析构）在普通构建下假绿**、
   **P69（串行 fetch）因判据选错假绿**、**TSan 首轮因 GLOB 缓存过期把"二进制不存在"
   计成 0 warning**（见 `AGENTS.md` §2026-12-05 两条）。
   ⇒ 前置校验固化为：`nm <binary> | grep -c _tsan`（或 `__asan`）**> 0** 才允许引用其结论。
3. **UAF 面（AC-3）**：A 线程调用一个会等待的 handler，B 线程并发 `unregister`
   ⇒ **ASan 下 0 报错**（COW 的关键收益；A 方案做不到）。
4. **回归面（AC-4/AC-5）**：策略校验逐项断言 + `list_metadata()` 前后耗时对照（可复算的数字）。
5. **解锁面（AC-8）**：本批落地后，Phase 4.1 的 **P78 变为可探** —— 在 `McpManager::start()`
   期间并发读注册表，则「worker 线程注册」与「主线程注册」必须可被 TSan 区分。
   补上该守卫，把「主线程注册」从**防御性偏好**升级为**被测不变量**。
   ⚠️ **判据方法更正（2026-12-07，落地后回填）**：上面这句的前提在 COW 之后**消失**了 ——
   函数工具面已是无锁快照读 ⇒ 「worker 侧注册」**不再产生 race** ⇒ TSan 对这个区分**失效**
   （不是"没撞上"，是机制上撞不出来）。落地改用**线程归属断言**：测试侧子类 override
   两个写虚函数记录 `this_thread::get_id()`（⇒ 不改生产 API），断言 `start()` 期间
   每次注册表写都在调用线程 + 期间确有并发读（`polls>0`，防"根本没并发读"造成假过）。
   负向对照 **M4**（把 `claim()` 挪进 worker）实测**确定性变红**，不依赖调度 ⇒ 比原方案的
   TSan 判据更强。详见 `tasks.md` T5.2 与 `tests/test_mcp_startup_concurrency.cpp` 的 `[p78][ac8]`。

## D8. 本批不做、但被本批解锁的事（写清楚免得被当成已交付）

> 编号说明：本文 D1–D8 是**本设计的决策项**；
> 文中出现的「**D8 停下项**」指的是 Phase 4.1 交接文档里那条**约束编号**
> （"改 `PDK_CONTRACT_DEPS` 的 17 个 contract 头 ⇒ 契约变更 + 双仓发布，不得自行改"）。
> 两套编号**无关**，为避免误读，下文统一写作「**contract 头改动 = 停下交回项**」。

- **MCP 自动 resync 接线**：机制（`McpManager::resync` / `take_pending_resync`）
  Phase 4.1 已交付并有守卫；本批只是让"自动调它"在并发上变得安全。
  **接在哪个安全点**仍是独立决定（turn 边界？输入循环前？）⇒ 另立 change。
- **`llm_tools_` 面的并发保证**：需先解决 `get_llm_params` 的引用逃逸，
  而那是 contract 签名变更（停下交回项）⇒ 需 architect 裁定 + PDK 双仓同步。
- **原子 try_call 类 API**：见 D5，同样要动 contract。
