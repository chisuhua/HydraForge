# 审稿报告 — `2026-12-04-phase4-mcp-client`（Phase 4.1 MCP 客户端）**实施增量**

> 产物面：`src/common/mcp/`（7 头 + 6 .cpp）+ demo 装配 + 8 个守卫 binary + openspec 文档。
> 档位：`arch, build`（混合：新增 core 模块 + 与既有治理面的契约交互 = arch；src/tests = build）。
> 本报告由产出角色（builder）从审查者输出誊写；审查者只读，不写盘。

## 轮次与预算

| 轮 | 审查者 | 结论 | 预算占用 |
|---|---|---|---|
| 前置（文档） | metis → critic | 对象是**交接文档**（`docs/handoffs` 生成过程），非实施产物 | 不计入本 change 的实施增量评审 |
| **1** | **critic** | **APPROVE_WITH_CONDITIONS · mergeable: yes · 0 BLOCKER · 5 SHOULD_FIX · 2 NIT · scope_exceeded: true** | 1/2 |

无 BLOCKER ⇒ 按预算规则**不触发**第 2 轮复审；SHOULD_FIX 全部当批处置并留证据（下表）。

---

## 第 1 轮 finding 与逐条处置

### S1（SHOULD_FIX，focus 1）demo 有两条 coordinator 路径、审批语义相反，且「`kModelOnly` 是唯一凭证」措辞过强

**审查者给的证据链**（四处两两冲突）：`tasks.md` ⓪ 表写 demo 是 auto-approve；
`test_mcp_host_e2e.cpp` 头注释同；`tasks.md` T6.1 与 `main.cpp` 启动 NOTE 却写「空审批门 ⇒ 默认拒绝」。
关键代码事实：`coordinator_backend.cpp:106-111` 的 exposure 分支是 **`CoordinatorBackend` 专属**，
裸 `ToolCoordinator`（`tool_coordinator.h:75-77`）只收**一个** `ApprovalCallback`、**无** exposure 分支。

**处置（先实测，再改文案）**：

1. 写了一次性用例把问题变成**事实判定**而不是读码推断：同一份 `exposure=kModelOnly` + `category=Network`
   的工具，
   - 接**裸 `ToolCoordinator` + 放行回调** ⇒ **执行了**（handler 被调 1 次、`result.ok`）
   - 接 **`CoordinatorBackend` 且不给 gate** ⇒ **被拒**（handler 调用数 0）
2. 把它固化成 `tests/test_mcp_tool_registry.cpp` 的 `MCP governance boundary`（两个 SECTION 对照），
   防止将来有人把「设了 kModelOnly」当**跨实现**的通用契约照抄。
3. 文案订正（限定作用范围，不再写成无条件事实）：
   `mcp_registry.h` 的 8b 段、`tasks.md` ⓪ 治理链表的 demo 行、`tasks.md` 8b 行、
   `test_mcp_host_e2e.cpp` 头注释 —— 四处统一改成
   「只在 `CoordinatorBackend` 这条路径上成立；demo 两条路径并存且语义相反」。

**审查者对本 change 的正面判定（保留备查）**：
「治理只在装配后存在」这条边界**被诚实面对**了（按组件的治理链表 + T6.1 + 运行时 NOTE），
没有把「注册即受治」写成无条件事实；#42 记 🟡 不记 ✅、O1 保持 55 ⇒ **不构成过度承诺**。

### S2（SHOULD_FIX，底层问题 scope_exceeded）默认路径上失败原因是「工具未注册」，不是「审批被拒」

`enable_turn_loop` 默认 **false**（`chat_session.h:155`）⇒ 默认走 legacy `loop/run`，
而 `pdk_entry.cpp:706-707/789-791` 的 `act` 节点在 **child engine** 里执行，
child registry 不含宿主工具 ⇒ `mcp__*` 查不到。原 NOTE 把它归因成审批拒绝 ⇒ 会把用户引去查错的地方。

**处置**：`main.cpp` 启动输出补一条明确归因。
**底层 legacy 路径结构问题 = `scope_exceeded`**（宿主工具在该路径上同样如此，非本 change 引入）⇒ 只披露，不改。

### S3（SHOULD_FIX）代码只收两档，但 `design.md` D5 写四档、`spec.md` 对允许集合一字未提 ⇒ 归档会冻进矛盾

**处置**：按交接为 `[新增]` 实施决策**指定的路径**补 **spec delta** ——
`specs/phase4-mcp-client/spec.md` 新增 1 条 Requirement
（「MCP server 的暴露度取值 MUST 限于会过审批门的那一档」）+ 2 个 Scenario
（加载期可读拒绝 / 绕过加载器时注册层收紧）⇒ `openspec validate --strict` **exit 0**。

⚠️ **没有**动 `design.md` D5：放开 `direct`/`deferred` 属**作者裁定**事项（§七.2）。
critic 对 focus 2 的判定行：**「属实现选择，且是交接显式指定的默认，不构成必须交回作者的 D4.4/D5 决策变更」**
（依据：交接 §七.2 明文把「只允许 model_only/hidden + 其余可读拒绝」定为默认；
`tasks.md` 把 8c 标为 [冲突待裁] 并列入停下交回项 ⇒ 没有把未决写成已决）。

### S4（SHOULD_FIX）「registry 必须比 manager 活得久」只在注释里、无守卫

**处置（结构消除，不是补注释）**：

- handler 改持 **`shared_ptr<McpClient>`**（原为裸 `McpClient*`）；
- **`~McpManager` 不再碰注册表**（只做 join + 关闭自己的 client 引用）
  ⇒ 原先「析构必须注销工具」这条要求本身就是顺序契约的来源，现在**契约从 API 上消失**：
  顺序错了最多得到「channel closed」类**可读失败**，不是悬垂访问。
- 补反序析构守卫用例：`test_mcp_startup_concurrency` §`manager destroyed BEFORE the registry`。

⚠️ **本条的自我纠正（重要）**：该守卫在**普通构建下证明不了没有 UAF** ——
把 handler 改回裸指针的突变体（P83）跑普通构建**仍然全绿**，
因为释放后的内存未被毒化、调用只是返回可读失败。
⇒ 必须用 **ASan** 才能区分（现实现应干净、P83 应报 heap-use-after-free）。ASan 结果见文末。

### S5（SHOULD_FIX）两个未设防的生命周期缺口

- **S5a 二次 `start()` 留陈旧工具** ⇒ 已修：`start()` 在同一 registry 上先摘旧工具再起新的；
  补守卫 `§start() twice on the same registry`（断言第二轮 `tools_registered==1`、
  表里只有一份、调用得通、`shutdown` 后摘净）。
- **S5b demo 从不调 `resync()`** ⇒ 作为**已知边界**在启动输出里明说。
  **故意不自动做**：自动重注册 = 在工作线程里改**读路径无锁**的注册表 = data race。
  陈旧工具集的后果是「调已消失的工具得到可读协议级错误」，不崩 ⇒ 行为确定。

### NIT-1 `resync()` 注释语义不通（编辑残留） ⇒ 重写为可判读版本，
并说清代价边界：工具 handler **不经** `servers_mutex_`（持 shared_ptr 直接调 client）
⇒ 常规工具调用不会被 `resync()` 串行化；只有宿主同时调 `McpManager::request()` 才会等锁。
（critic 对 focus 3b 的判定：**「锁内做 I/O」不会把 manager 变成工具调用的串行化点**。）

### NIT-2 P78「把注册挪到 worker 线程」不可探的诚实标注 ⇒ **保留**
（critic：「这个诚实标注是对的」）。

---

## 处置后的验证状态

| 项 | 结果 |
|---|---|
| 根 run `-LE must_realllm -E test_skill_interpreter` | **323/323** |
| examples 树 `-LE must_realllm` | **47/47** |
| `ctest -R test_mcp_` | **8/8** |
| `adr_lint` / `docs_drift_audit` / `gen-improvement-index --check` | ✓ / 0 DRIFT 0 WARNING / ✓（99 份） |
| `test_sync_pdk_contract.sh` | 0 错误，**contract 头仍 17**（D8 未触发：`git diff --name-only -- include/agenticdsl/contract/` 为空） |
| `check-httplib-no-follow-location.sh` | 通过 |
| `openspec validate --strict`（含 S3 新增 Requirement） | exit 0 |
| TSan 定向（8 个 MCP binary） | **0 warning**（逐个校验二进制存在且用例全过；见 §T7.1b 的假绿纠正） |
| ASan 定向（S4 反序析构 × {现实现, P83 突变体}） | **现实现 0 报错 / 88 断言全过**；**P83 突变体（handler 改回裸 `McpClient*`）报 `heap-use-after-free`**，栈顶 = `mcp_client.cpp:201 McpClient::request` ← `mcp_manager.cpp:156` handler ⇒ 证明 ① S4 的修法消除的是**真** UAF，② 该守卫**只在 ASan 下有判别力**（普通构建下 P83 假绿，已在 §T7.1c 记录）。ASan 树须用 `CMAKE_CXX_FLAGS=-fsanitize=address`（`AGENTICDSL_ENABLE_ASAN` 这个选项**不存在**）+ `nm` 校验 `__asan` 符号 > 0 |

## 遗留 / 交回作者的事项（不静默省略）

1. **§七.2 exposure 允许集合**：代码 + spec delta 已收两档；**若要放开 `direct`/`deferred`
   ⇒ 属 design D4.4/D5 决策变更**，需作者裁定并同步 `design.md`。
2. **design D4.2 的 title 优先**：有 `title` 的 server 不会把长 `description` 下发给模型。
   本批**照设计实现并用测试钉住**，登记为待裁决的可疑点，未自行改设计。
3. **demo 默认路径（turn loop 关）上 MCP 工具够不到**：legacy child-engine registry 限制
   （既有结构，`scope_exceeded`）。
4. **交互式审批门未接**：属 **D4 未签批**，本 change 不改审批门策略/默认档位。
5. **#42 只到 🟡**：项目级 `.hydraforge/mcp.json` 属 4.4（依赖 4.3 的 #60/#61，被 D4 门禁挡住）。
6. `ToolRegistry` 读路径无锁 ⇒ 若要「运行中热增删 MCP 工具」必须先加读同步（**未做**）。
   ✅ **已解除（2026-12-07，change `2026-12-05-tool-registry-read-safety`）**：函数工具面
   改为 **COW 不可变快照**（读者在极短临界区拷一个 `shared_ptr<const Snapshot>` 后无锁读；
   写者拷快照→改→发布）。TSan 从 **112 条 race → 0**、ASan 的 `heap-use-after-free → 0`；
   三组负向对照（M1 读侧不持锁 / M2 写者就地改 / M3 调用前释放快照引用）实测**全部变红**
   ⇒ 守卫非空断言。
   ⚠️ 仍然**不在保证范围**（`registry.h` 已写明，别过度解读）：`llm_tools_`
   （`get_llm_params()` 返回引用会逃逸保护期 ⇒ 需动 contract）、`cost_callback_`、
   以及 `has_tool`→`call_tool` 的**跨调用原子性**（D5 的 TOCTOU，以 `call_tool` 结果为准）。
   ⚠️ Phase 4.1 的 P78 也从「不可探」转为**可测**，但判据换了：COW 之后 worker 侧注册
   不再产生 race ⇒ TSan 无法区分两种实现 ⇒ 改用**线程归属断言**（确定性更强）。
7. HTTP 响应按整块读取 ⇒ server 长期挂 SSE 流会走 read timeout（真·增量 SSE 属后续项）。
8. 既有 `build/tsan` 缓存指向已不存在的旧 checkout ⇒ **不可用且未删**，建议作者清理。
