# 归档前审稿 — change `2026-12-05-tool-registry-read-safety`

> **判据**：`prompts/build.md` §何时调 critic 条件 2（跨模块契约）+ §审查配对「归档前判定」
> **档位**：`build, archive` ｜ **轮次**：第 1 轮（本 change 无历史 critic 轮次）
> **审查者**：critic `ses_db180a769ffekxsRur6LqomiGL`（只读，未改任何文件）

## 结论

**APPROVE_WITH_CONDITIONS ｜ `mergeable: yes` ｜ 0 BLOCKER ｜ 3 SHOULD_FIX ｜ 3 NITS ｜ `scope_exceeded: false`**

critic 自行核对的契约面（非采信本报告）：spec 三条 Requirement 与实现逐条对应；
`git diff --name-only d211b671..597edc53 -- include/agenticdsl/contract/` **为空**（它实跑）；
`IToolRegistry` 十个虚函数签名零改动；重入/死锁面逐条验过
（`call_tool` 不持锁调 handler ⇒ handler 内注册/注销/递归调用不自死锁；
写者临界区内不执行用户代码；ctor 调虚函数是**改动前既有**形态，COW 未新增派生类风险）；
单锁复用是**延迟**面不是**正确性**失败，且代价已写进头文件与 tasks.md。

## SHOULD_FIX 处置（逐条）

| # | finding | 处置 |
|---|---|---|
| 1 | `design.md` 四处仍在讲代码里**不存在**的 `publish_mtx_`，且 D3「读侧不会变成串行点」在单锁下只半真；D7.5 仍写「MUST 可被 TSan 区分」而该判据在 COW 后已失效 ⇒ 归档会把「设计说 A、实现做 B」冻进 archive | ✅ **已就地订正 4 处**：D3 草图后加「实现偏差」注记块（复用 `mutation_mutex_` 的理由 + 读者会排在写者整表拷贝之后 + 将来高频增删应改回双锁**而不是改判据**）、D3 串行点一句改为「读者自己不会，但单锁下会被挡一次」并附实测数、D4 改为「没有新增锁，可移动性由既有 unique_ptr 维持 + static_assert 锁定」、D7.5 写明 **TSan 判据失效的机制原因**与替代方案（线程归属断言 + M4 确定性红）。改后 `openspec validate --strict` 仍 valid |
| 2 | `registry.h` 排除项粒度不足：只写了 `llm_tools_` + `get_llm_params()`，但 `is_llm_tool()` / `call_llm_tool()` 同样是**无锁读** `llm_tools_`（与引用逃逸无关）⇒ 容易被读成「只有 get_llm_params 不安全」 | ✅ **已补**：排除项改成「LLM 工具面**全部四个方法**」逐条列（含 `register_llm_tool` 同名覆盖时旧 `ILLMTool` **持锁期间析构**这一新暴露面），并显式写「读成只有 get_llm_params 不安全是错的」 |
| 3 | R3 Scenario 1「头文件声明 MUST 已告知」**完全靠人读**（R1/R2 每条 Scenario 都有守卫，唯独这半句没有）⇒ 将来删注释无人发现 | ✅ **已补机械守卫**：`scripts/check-toolregistry-contract-doc.py` 注册为 ctest `housekeeping_toolregistry_contract_doc`。四类判据：正向声明齐全 / 「是线程安全的」必须带否定标记（朴素全文禁词会误伤自己的警告句，故按**行内**判定）/ 不得残留裸容器成员 / `registry.cpp` 必须有 `load_snapshot()`。**注入自检两组实测变红**：A 删掉 moved-from 整块、B 把警告句改成无否定标记的承诺；还原后复绿。⚠️ 自检过程本身抓出一次**假自检**（第一版注入只删了块首行、块内仍有 `moved-from` ⇒ 脚本仍报 OK）⇒ 已改成整块删除 + 判据从"文中出现过该词"收紧为"必须是该条目本身" |

## NIT 处置

| # | finding | 处置 |
|---|---|---|
| 1 | `register_llm_tool` 同名覆盖时旧对象持锁析构，会连带挡住现在也要进锁的函数工具面读者 | ✅ 作为「已知暴露面」并入 `registry.h` 排除项（与 SHOULD_FIX 2 同处）；不额外改代码（本仓无该形态的 `ILLMTool` 析构） |
| 2 | moved-from 的 `ToolRegistry` 现在读路径会解引用空 mutex（改动前是空 map ⇒ 良性返回） | ✅ **选择登记而非兜底**：头文件写明「moved-from 不可调用任何方法」+ 说明生产侧无 moved-from 复用点。不在 `load_snapshot()` 里判空返回空快照 —— 那会把「用错了对象」静默成「表是空的」，比崩溃更难查 |
| 3 | AC-4 ② 只钉住名字集合，未钉住「同名被拒后原条目内容不变」 | ✅ 已补：抛错前后各读一次 `web_search` 的 `description` 并断言相等（+2 断言，46/46 过） |

## 复验（订正后重跑）

- 根 run `-LE must_realllm -E test_skill_interpreter` **326/326**（+1 = 新 housekeeping 项）；examples **47/47**
- TSan：`test_tool_registry_concurrency` **0 race / 817 断言**、`test_mcp_startup_concurrency` **0 race / 95 断言**（`__tsan` 符号 24 > 0 已验）
- ASan：`test_tool_registry_concurrency` **0 报错 / 817 断言**（`__asan` 35 > 0 已验）
- `openspec validate --strict` valid；`adr_lint` ✓；`docs_drift_audit` 0 DRIFT 0 WARNING；
  `gen-improvement-index --check` ✓；`test_sync_pdk_contract.sh` 0 错误；contract 头 diff 为空；
  突变体残留检查 `grep const_cast|MUTANT` = 无
- 四组负向对照（M1/M2/M3/M4）与两处注入自检（A/B）全部**已还原并复绿**

## 仍未决（交作者，不自行拍板）

1. **T6.5**：`IToolRegistry` 的并发语义是否需要 **ADR 归属**（本批只改了 `src/` 内非 contract 头）。
   critic 建议归档前先给一次裁定 —— 归档本身不阻塞，但继续留着会让
   「并发契约仍无 ADR 归属」这条旧债挂在 `docs/active-status.md`。
2. **T6.6 / push**：四个 commit（`9e0cc4eb` / `5b536b87` / `212ae563` / `597edc53` + 本轮收口 commit）
   待作者确认后推送。
3. **归档动作**：`git mv` + `git add -f` **单个目录**（勿 `git add -f openspec/changes/archive`，
   那会把历史上未跟踪的 841 个归档文件一起卷进来，Phase 4.1 实测踩过）。
