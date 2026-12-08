# Tasks — Phase 4.4：项目级 MCP 配置

TDD 5 步：**RED（写测试并确认真失败）→ GREEN（最小实现）→ REFACTOR → 验证 → 负向对照**。
每批都要**实测负向对照变红**（把实现改坏 ⇒ 断言必须红），否则守卫可能恒绿。

## T1 core 单元：路径 / 归一 / 合并（RED → GREEN）

- [x] **T1.1 RED**：新建 `tests/test_mcp_project_config.cpp`，先写 4 组断言（此时函数不存在 ⇒ **编译失败**，
      记为 RED 证据）：
      1. `project_mcp_config_path(root)` == `<root>/.hydraforge/mcp.json`；
      2. `load_project_mcp_config_file`：文件不存在 ⇒ `ok=true && file_exists=false`；
         存在 ⇒ 解析成功且**相对路径已按 root 归一**（`command` 含 `/`、相对 `cwd`、缺省 `cwd`、绝对路径不动）；
      3. `merge_mcp_configs`：同名 ⇒ overlay **整条**覆盖（`command` / `exposure` / `timeout` 都取 overlay，
         **不**继承 base 的 `args`）；异名 ⇒ 并集；输出顺序 = 名字典序；
      4. overlay 里 `exposure=direct` ⇒ 加载期就 `ok=false`（沿用 4.1 的 8c 硬约束）。
- [x] **T1.2 GREEN**：在 `src/common/mcp/mcp_config.{h,cpp}` 实现三个函数 +
      内部相对路径归一 helper（**不动 transport**）。
- [x] **T1.3 REFACTOR**：归一 helper 只在项目级加载路径调用（全局路径**不**经过它）⇒ 代码形状上就能区分。
- [x] **T1.4 验证**：`ctest -R test_mcp_project_config` 全绿。
- [x] **T1.5 负向对照**（逐条实测变红）：
      - 把「同名 overlay 覆盖」改成「base 保留」⇒ T1.1(3) 红；
      - 把「`cwd` 缺省 = root」改成「缺省 = 空」⇒ T1.1(2) 红；
      - 把「`command` 相对路径归一」去掉 ⇒ T1.1(2) 红。

## T2 宿主接线：信任 ⇒ 加载（RED → GREEN）

- [x] **T2.1 RED**：新建 `examples/pdk_chat_demo/tests/test_mcp_project_config_e2e.cpp`（**真进程** e2e）：
      1. 造临时项目：`<tmp>/.git/`（目录即可）+ `<tmp>/.hydraforge/mcp.json`
         （server 指向 `<build>/tests/mcp_fake_server`，带 `--log <file>`）；
      2. **隔离 HOME**（`HOME=<tmp_home>`）⇒ `--trust=trusted` 的落盘不进真实 home；
      3. 用例 A（未信任）：不传 `--trust` ⇒ 断言输出含"项目未被信任 / 已忽略"，
         且 **server 侧日志文件不存在或不含 `initialize`** ⇒ 假 server 未被拉起；
      4. 用例 B（已信任）：传 `--trust=trusted` ⇒ 断言输出含"项目级 MCP 配置已加载" +
         "MCP server ready"，且 **server 侧日志含 `initialize`** ⇒ 确实被拉起。
- [x] **T2.2 GREEN**：`examples/pdk_chat_demo/main.cpp`：
      - 信任判定处新增 `bool project_trusted`（D6，与 `include_project_scope` **不**混用）；
      - MCP 装配段：全局配置 →（可信 ? 加载项目级并合并 : 存在但不可信 ⇒ 告警并忽略）→ 启动。
- [x] **T2.3 验证**：T2.1 两个用例全绿。
- [x] **T2.4 负向对照**：
      - 把宿主接线里的「未信任 ⇒ 忽略」改成「未信任也加载」⇒ 用例 A 红；
      - 把「复用同一次决策」改成「重跑一次 `resolve_project_trust`」⇒ 用例 A/B 仍绿但**询问次数变成 2**
        ⇒ 该条另用**代码级断言**（`main.cpp` 内 `resolve_project_trust` 只出现一次）钉住（AC-7）。

## T3 文档

- [x] **T3.1** `docs/security.md` §四：补「项目级 MCP 配置」小节（D7 威胁模型：信任 = 允许以宿主权限运行）。
- [x] **T3.2** `docs/guides/chat-agent-cli.md`：陷阱表补一条（项目级 MCP 配置需信任；未信任时被忽略并告警）。

## T4 门禁

- [x] **T4.1** `cmake --build build-test -j4` 零 error。
- [x] **T4.2** 根 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter` **全绿**。
- [x] **T4.3** examples `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm` **全绿**。
- [x] **T4.4** `openspec validate 2026-12-08-phase4-mcp-project-config --strict` rc=0。
- [x] **T4.5** `python3 tools/adr_lint.py` ✓；`python3 tools/docs_drift_audit.py` ⇒ 0 DRIFT / 0 WARNING；
      `python3 tools/gen-improvement-index.py --check` ✓。

## T5 审稿（归档前）

- [x] **T5.1** 组装 critic 上下文（7 字段；`review_profile: plan, build`）⇒ 审**本 change 的增量**。
- [x] **T5.2** BLOCKER 全处置；SHOULD_FIX 记 notes 或当批处置。
- [x] **T5.3** 审稿结论落 `.rddf/reviews/2026-12-08-phase4-mcp-project-config-arch-review.md`。

## T6 收口与归档

- [x] **T6.1** 覆盖率登录（**as-built 是唯一权威**）：#42 🟡→✅ ⇒ **O1 60 / 65.5/81 = 80.9%**
      ⇒ Phase 4 出口两门（≥80% / O1 ≥60）同时达线；同步 roadmap §六/§十 + `docs/active-status.md`。
- [x] **T6.2** improvement `coding-agent-mcp-client` 🟡 PARTIAL → ✅ SHIPPED（索引重生成）。
- [x] **T6.3** 归档：`git mv` 到 `openspec/changes/archive/2026-12-08-phase4-mcp-project-config/`
      + `git add -f` **单目录**（不 `git add -f openspec/changes/archive` ⇒ 会卷入历史未跟踪文件）。
- [x] **T6.4** commit（含 `[Reverse Indicator]` 五字段）；**push 前问用户**。
  ⇒ 归档路径：`openspec/changes/archive/2026-12-08-phase4-mcp-project-config/`（5 文件 R100）。

## 执行记录（2026-12-08）

### T1 RED → GREEN

- **RED 证据**：三个新函数不存在 ⇒ 编译失败
  （`error: 'merge_mcp_configs' is not a member of 'agenticdsl::mcp'` 等 3 处）。
- **GREEN**：`test_mcp_project_config` **7 cases / 40 断言**全绿。
- **负向对照（逐条实测变红）**：
  | 突变 | 实测 |
  |---|---|
  | 同名不覆盖（base 保留） | 4 断言红 |
  | `cwd` 缺省 ≠ 项目根 | 1 断言红 |
  | `command` 相对路径不归一 | 2 断言红 |

### T2 RED → GREEN

- **RED 证据**：`project MCP config` / `IGNORED` / `project MCP config loaded` 三处断言红
  （先因缺 `config.json` 早退 ⇒ 补最小可校验配置后**按正确原因**红）。
- **GREEN**：`test_mcp_project_config_e2e` **3 cases / 14 断言**全绿
  （未信任 ⇒ 假 server **未被拉起**，server 侧原始字节日志文件不存在；
  已信任 ⇒ 日志含 `initialize` ⇒ 真被拉起并握手）。
- **负向对照**：把门控改成「未信任也加载」⇒ 未信任用例 **3 断言红**。
- **AC-7 源码级守卫**：`trust::resolve_project_trust(` 的**调用点必须恰好 1 处**
  （行为断言在非交互环境恒无判别力 ⇒ 源码级计数才有判别力）。

### T5 critic 第 1 轮（APPROVE_WITH_CONDITIONS / mergeable: yes / **0 BLOCKER**）

- **4 项 SHOULD_FIX + 3 项 NITS 当批全处置**（逐条处置见
  `.rddf/reviews/2026-12-08-phase4-mcp-project-config-arch-review.md`）：
  S1 覆盖**可见**（合并出参 + 宿主诊断 + spec Requirement + 2 条新守卫）·
  S2 `command`/`cwd` 基准差异（**先做 glibc 顺序探针复核** ⇒ critic 机制描述成立 ⇒ 文档化）·
  S3 AC-6 补 e2e · S4 凭证面写入 §四 · N1 spec 措辞收窄 · N2 真源同源注释 · N3 失败契约写进头文件。
- **无 BLOCKER ⇒ 不触发复审**（评审预算规则）。
- 处置过程中**真抓到 1 个 bug**：`std::filesystem::path` 的 `operator<<` 带引号
  （`std::quoted`）⇒ 把 path 直接塞进 JSON ⇒ 配置非法 ⇒ **由新写的 e2e 抓红**（已修 + 加注释）。

### T4 门禁（实测）

| 门 | 结果 |
|---|---|
| `cmake --build build-test -j4` | 零 error |
| 根 `ctest -LE must_realllm -j2 -E test_skill_interpreter` | **336/336 PASS**（基线 334 ⇒ +2） |
| examples `ctest -LE must_realllm` | **50/50 PASS**（基线 49 ⇒ +1） |
| `openspec validate --strict` | valid |
| `tools/adr_lint.py` | ✓ |
| `tools/docs_drift_audit.py` | 0 DRIFT / 0 WARNING |
| `tools/gen-improvement-index.py --check` | ✓（101 份） |

## 登记不修（本 change 明确不做）

| 项 | 理由 |
|---|---|
| `trust.json` 的 `0600` + `fsync` | 4.3 已登记（同族安全卫生项）⇒ 另立项 |
| `plugins[]` 的 `type=skill` 门控口径 | 4.3 已登记 ⇒ 另立项 |
| `--yolo` 的真 turn-loop e2e（`enable_turn_loop` 默认 false） | 4.3 已登记 ⇒ 另立项 |
| ADR-0092 组 B 的 **B1/B2**（注册元数据传递 + 无 coordinator 直调 fail-closed） | 4.3 显式划到范围外 ⇒ **另立项**（安全类，独立 change） |
| `mcp_config.h` 头注释里 `"command": "npx"` 的示例与实际行为不符（`posix_spawn` 不查 PATH） | 4.1 的文档债 ⇒ 本 change 不夹带；**登记待修** |
| `/mcp` 斜杠命令 | K 组 #72，未排期 |
