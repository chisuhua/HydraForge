# 新会话交接：Pi 对齐 —— 下一批待办单元

> **日期**：2026-12-06 00:08 +0800｜ **来源会话**：builder（Phase 4.1 收口会话的延续）
> **取代** `2026-12-05-pi-alignment-phase4-1-mcp.md`（其任务已 ship 归档，勿再用）
> **本文件刻意写得很薄**：判据、约束、AC 都已在仓库里且被 commit 跟踪。
> 交接里只放**两类东西**——① 指针 ② 跨会话易失、新会话推不出来的事实。
> ⚠️ 不要把 `tasks.md` / improvement 的内容抄进本文件：**那会制造第二套真源并很快漂移**
> （本仓 Pattern #10 已记 8 例，上一份交接就是因漂移作废的）。

---

## 一、起点状态（先跑这三条，再动手）

```bash
cd /workspace/main/HydraForge
git log --oneline -3          # HEAD 应为 2f28b197 或其后续；origin/main..HEAD 应为 0（已全推）
git status --short            # 期望：?? .rddf/state/ledger.jsonl（不要提交）
ls -d openspec/changes/*/ | grep -v archive
                              # 只应有 2026-12-05-tool-registry-read-safety

# 现存构建目录（本会话建的，均已在 .gitignore）：
#   build-test/       Release + tests + examples，日常门禁用
#   build-tsan-mcp/   TSan（AGENTICDSL_ENABLE_TSAN=ON）
#   build-asan-mcp/   ASan（必须用 -DCMAKE_CXX_FLAGS=-fsanitize=address，见 §四.1）

cmake --build build-test -j4
ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 300
ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm
python3 tools/adr_lint.py && python3 tools/docs_drift_audit.py && python3 tools/gen-improvement-index.py --check
bash tests/test_sync_pdk_contract.sh
```

| 基线（2026-12-06 00:08 实测，`uptime` 当时 load≈1） | 值 |
|---|---|
| 根 run（含 examples 聚合）`-LE must_realllm -E test_skill_interpreter` | **323/323** |
| 根 total | **338** |
| examples 树 `-LE must_realllm` | **47/47** |
| evolution 树（不带 `-LE` 会跑到 must_realllm） | 9/10 —— **1 个既有失败**，见 §三.2 |
| `docs_drift` / `adr_lint` / `gen-improvement-index --check` | 0 DRIFT 0 WARNING / ✓ / ✓（**101 份**） |
| contract 头（`PDK_CONTRACT_DEPS`） | **17**（Phase 4.1 全程未动，`git diff -- include/agenticdsl/contract/` 为空） |
| MCP 守卫规模 | **8 binary / 122 cases / 703 断言**（逐 binary 实测，非估算） |
| 覆盖率（as-built §三） | **55 ✅ / 13 🟡 / 11 ❌ / 2 ⚠ = 61.5/81 = 75.9%，O1 55** |

⚠️ `-j2` 在低负载可用；`load average` 高时回退 `-j1`。
⚠️ **`build/` 与 `build/tsan` 是陈旧缓存**（指向已删除的 `/workspace/project/HydraForge`），
   `cmake --preset tsan` 本地跑不了——**我没有删它们**（非本会话创建），要重建请先自行确认。

---

## 二、待办单元（两个，互相独立，建议按此顺序）

### 单元 A：MCP transport 三处缺口（**立刻可做，无门禁**）

**指针**：`.rddf/improvements/mcp-transport-hardening-gaps.md`（8 条 AC 齐全）
**出处**：`docs/research/2026-12-05-pi-test-assets-portability.md` §四.2

三条**已在本仓代码核实存在**的缺陷（对照 Pi 的 `packages/mcp/test/streamable-http.test.ts` 查出）：

| # | 缺口 | 本仓证据（行号已核） |
|---|---|---|
| **D-1** | HTTP/SSE 响应体**无上限**（stdio 有 `kMaxStdioLineBytes`，HTTP 侧 `grep payload_max` 零命中） | `src/common/mcp/mcp_http_transport.cpp` |
| **D-2** | SSE 只认 `\n` / `\r\n`，**不认孤立 `\r`**（CR-only server 会被看成一条巨行 ⇒ 撞上 D-1） | `mcp_http_transport.cpp:275`、`mcp_stdio_transport.cpp:291,298` |
| **D-3** | 长行扫描 **O(n²)**（每轮从头 `find('\n')`，无扫描偏移） | `mcp_stdio_transport.cpp:291` |

⚠️ **D-1 不是"没对齐 Pi"**——它违反的是 Phase 4.1 **自己写下的硬约束 15**
（"stdio 读单行上限，防无界缓冲 OOM"）。该约束我只落实到了 stdio 半边。

**另外两条 AC-2/AC-3 的 RED 起点**（本会话没做，留给实施）：
本仓 stdio 测试**没有**「一次读含多条消息」与「一条消息切成多块」用例
（已核实 `grep -iE "chunk|split" tests/test_mcp_stdio_transport.cpp` 只有帧错误那条）
⇒ 这两条正是 D-3 的回归守卫，**先写它们再改实现**。

### 单元 B：`tool-registry-read-safety` Phase 2 起（**受 cooling-off 限制**）

**指针**：`openspec/changes/2026-12-05-tool-registry-read-safety/`
（`tasks.md` ⓪ = 4 条硬约束 + 门禁基线；Phase 1 **已完成**并取到证）

**T1 已完成的证据**（`tasks.md` Phase 1 表格，别重做）：
- TSan（`_tsan` 符号 84 已验）⇒ **112 条 data race**，rc=66
- race 对向：`register_tool_function` 225 / **`list_metadata` 81** / `unregister` 29 /
  `list_tools` 18 / `call_tool` 8 / `has_tool` 2
- ASan ⇒ **`heap-use-after-free`**（并发 `unregister` 析构了正在执行的 `std::function`）
- 普通构建 24 次采样 7 次 SIGSEGV（≈29%）

⏳ **cooling-off 时点（实测，别推算）**：立项 commit `9176a1a3` 时间
**2026-12-05 22:21:57 +0800** ⇒ 满 24h = **2026-12-06 22:21**。
本文件写成时（12-06 00:08）**还剩约 22h**，**没有满**。
⇒ 要提前开工需你明确 override（先例：Wave 3 G2、ADR-0089 v1.4），
   并按惯例记进 `builder-handoff` 的 override 审计字段。

---

## 三、跨会话易失事实（新会话推不出来，必须带）

### 1. 等你裁定的 5 点（**均不由实施会话自决**）

| # | 事项 | 背景位置 |
|---|---|---|
| R-1 | **超限 MCP 消息的处置语义**：本仓现为「置死通道」，Pi 为「丢弃该条并继续」。我倾向**按原因分流**（帧解析失败⇒置死；仅超长⇒丢弃+计数），但这会改**已归档 change** 的行为语义 | 改进提案 `mcp-transport-hardening-gaps` 的 Impact 段 |
| R-2 | **是否把「编号回归测试」升级为全局约定**（Pi 有 380 个 issue 号命名的回归；本仓仅 DSL 面有等价物 `tests/DSL_KNOWN_DEFECTS.md`） | `docs/research/2026-12-05-pi-test-assets-portability.md` §二、§六 |
| R-3 | **D4 签批**——仍是 Phase 4 剩余条目的单点阻塞（#60/#61/#64 + MCP 交互式审批门 + #42 经 4.4 转 ✅） | roadmap §六；Phase 4.1 交接 §七.1 |
| R-4 | **design D5 与 D4.4 的 exposure 冲突**：代码只收 `model_only/hidden` 并已补 spec delta，但 **D5 文本未动**（我没自行改设计）。若要放开 `direct/deferred` ⇒ 属 D4.4/D5 决策变更 | 归档 change 的 `tasks.md` ⓪ 8c 行；`.rddf/reviews/2026-12-04-phase4-mcp-client-arch-review.md` S3 |
| R-5 | **design D4.2 的 title 优先**：有 `title` 的 server 不会把长 `description` 下发给模型。我**照设计实现并用测试钉住**，但怀疑该设计（Pi 用的是 description 优先、取第一行）。**未自行改** | 同上报告 S1/遗留 4；`mcp_registry.cpp` 的 `build_mcp_tool_metadata` 注释 |

### 2. 两个既有失败（**别当新回归**）

- `test_skill_interpreter` 7.8c / 7.S29-1：高负载下时序 flake，**AGENTS.md 已记录**
  ⇒ 门禁里长期 `-E` 排除是合法的。
- `test_l2_real_llm_e2e`（evolution 树，`must_realllm`）Case 1：真 LLM 跑 6-phase 抛异常。
  **已做 stash 基线对照**：不带我的改动同样 1 failed / 16 passed ⇒ 既有失败。
  ⚠️ CI 用 `-LE must_realllm` 会排除它，所以平时看不见；只有**不带 `-L/-LE` 全跑**才会撞上。

### 3. 排除项的合法性（本仓纪律，容易踩）

`test_chat_session_cancellation` 的 `elapsed < 100ms`
（`examples/pdk_chat_demo/tests/test_chat_session_cancellation.cpp:41,98`）
**未被 AGENTS.md 记录为 flake** ⇒ **不得**写进长期 `-E` 列表。
红了只能单独重跑确认，并按「本会话观测」记录，不要声称「已记录」。

---

## 四、四条环境坑（都会产出**假结论**，不是普通不便）

1. **本仓没有 `AGENTICDSL_ENABLE_ASAN` 选项**。根 `CMakeLists.txt` 只有 `AGENTICDSL_ENABLE_TSAN`；
   ASan 走 `CMakePresets.json` 的 `asan` 预设 = 直接设 `CMAKE_CXX_FLAGS=-fsanitize=address`。
   ⇒ 用 `-DAGENTICDSL_ENABLE_ASAN=ON` 配出来的树**配置/编译/链接全程不报错**，
   但二进制里 `__asan` 符号数为 **0** ⇒ 「ASan 干净」是纯假结论（本会话实测踩过）。
2. **`file(GLOB)` 不增量**：新增 `tests/test_*.cpp` 后**必须重新 configure** 才注册 target。
   ⇒ `cmake --build <dir> --target A B C` 在第一个缺失目标就中止，
   后续目标**根本没建**；而 `grep -c` 会把「文件不存在」计成 **0 警告** ⇒ 假绿（实测踩过）。
3. **出任何 sanitizer 结论前**，先 `nm <binary> | grep -c _tsan`（或 `__asan`）**确认 > 0**。
4. **ASan 抓不到数据竞争**。同一份并发压测在 ASan 下 3/3 全绿、TSan 报 112 条 race。
   ⇒ 竞态判据只能在 TSan；ASan 只用于 UAF 类断言。

另有两条与本仓工具链相关：

5. **`check-lsp-discipline.sh:224-232` 只数 pdk entry（≥4），不校验路径是否存在**，
   且硬编码读 `build/compile_commands.json`（陈旧、29,506 处旧路径）
   ⇒ 它一直在对死路径报「✓ 全部通过」。根软链我已于 12-05 重指到 `build-test/`，
   **脚本本身没改**（它是 pre-commit 门禁，改动影响每次提交，等你点头）。
6. **`git add` 与 `git commit` 必须分两次调用**（commit-gate 拒绝 `&&` / `;` 拼接）。
   本会话踩了两次。

---

## 五、已完成，**不要重做**

| 项 | 状态 |
|---|---|
| Phase 4.1 MCP 客户端（#42 全局部分） | ✅ ship + 归档 `archive/2026-12-05-phase4-mcp-client/`；critic 0 BLOCKER / 5 SHOULD_FIX 全处置；#42 记 **🟡**（不是 ✅） |
| Phase 4.2 模型元数据与路由（#13 #45 #46 #47 #48 #50） | ✅ 已 ship 归档（上一轮） |
| `coding-agent-tool-discovery-tiering` 验真 | ✅ **Pattern #10 第 8 例**：该 P1 提案**早已 ship**（1.4a/b1/b2/b3），此前误标 OPEN；已订正为 SHIPPED 并补掉唯一真实缺口（`tools_activated` 计数，commit `c926949f`） |
| #63 第三句「扩展同进程同权限」 | ✅ 已补进 `docs/security.md`（commit `a19aedf1`）；**状态保守留 🟡**，残留「声明应在根 README」待你定 |
| `tool-registry-read-safety` Phase 1 | ✅ 守卫 + 取证完成（commit `ec23a450`）；Phase 2 受 cooling-off 限制（§二.单元 B） |
| PDK 双仓同步 | 无需：Phase 4.1 与本批**未触碰那 17 个 contract 头**（`test_sync_pdk_contract.sh` 0 错误可复验） |

---

## 六、启动提示词（复制即可）

```
读 /workspace/main/HydraForge/.rddf/handoffs/2026-12-06-pi-alignment-next-units.md，
按其中 §一 复核起点状态，然后推进 §二 的「单元 A：MCP transport 三处缺口」
（判据在 .rddf/improvements/mcp-transport-hardening-gaps.md）。

要求：
- 先跑门禁取基线，与 §一 的表核对；不一致先查清再动手。
- TDD：D-2/D-3 的两条 RED 起点（一次读含多条消息 / 一条消息切成多块）先写、先确认真失败，
  再改实现。
- 每条修复配负向对照；出任何 sanitizer 结论前按 §四.3 校验开关真的生效。
- §三.1 的 R-1（超限消息处置语义）我尚未裁定 —— 遇实现路径分叉先停下问我，不要自行选边。
- §四 的六个坑按 §四 的判据规避；`git add` 与 `git commit` 分两次调用。
- commit 带 [Reverse Indicator] 五字段；push 前先问我。
```

⚠️ 单元 B（`tool-registry-read-safety` Phase 2）在 **12-06 22:21** 之后、或你明确 override 时才开工。
