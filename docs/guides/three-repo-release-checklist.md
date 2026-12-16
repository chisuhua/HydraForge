# 三仓发布与对齐清单（HydraForge / hydraforge-pdk / AgentForge）

> **用途**：一次「发布级」变更（SDK/PDK 契约或运行时行为变化）从 HydraForge 到下游 AgentForge
> 的**可复制命令序列** + 对齐 checkpoint。
> **配套**：治理口径见本仓 `AGENTS.md` §NOTES 与 `docs/adr/adr-0021-pdk-design.md` §7（Dual-Repo Policy）；
> AgentForge 侧的对齐记录见其 `docs/ADR-AF-001-design.md` 决策日志。
> **最后更新**：2026-12-16（首次成文；随 `scripts/sync-pdk.sh` / `verify_sdk_package.sh` 演进）

---

## 0. 什么时候要跑这份清单

| 变更级别 | 判据（可点数） | 要跑本清单？ |
|---|---|---|
| **L1 发布面契约** | 动 `PDK_CONTRACT_DEPS` / `PDK_EXTRA_PUBLIC_HEADERS` / `PDK_HEADER_DEPS` 里的文件、`pdk.h`、或 `pdk/*` 的 `install()` 规则 | ✅ 全流程（§1） |
| **L2 SDK 行为面** | 动 `include/agenticdsl/**`、`src/core`、`src/common`、`pdk/chat_session` 等 SDK 归档内代码 | ✅ 跑 §1 的第 3–5 步（不一定要 sync-pdk） |
| **L3 仅 HydraForge 内部 / 治理** | 提案 / ADR / 文档 / `tools/*.py` | ❌（只跑本仓门禁） |
| **L4 仅下游产品面** | AgentForge 自己的 `src/` `docs/` `tests/` | ❌（AgentForge 侧自测） |

> ⚠️ **0.x 阶段的一次 release 内不得再改发布面契约** —— 发布面契约变更必须落在新的 minor 版本
> （见 §3）。

---

## 1. 发布流程（6 步，每步可机判）

### ① HydraForge 版本 bump

四处必须同源（漏一处 ⇒ 下游 `find_package` 版本解析失配）：

```bash
# 1) 根工程版本
#    CMakeLists.txt: project(AgenticDSL VERSION <x.y.z> LANGUAGES CXX)
# 2) PDK 版本宏（sync 的版本来源）
#    include/agenticdsl/pdk/pdk.h: HYDRAFORGE_PDK_VERSION_{MAJOR,MINOR,PATCH} + HYDRAFORGE_PDK_VERSION
# 3) SDK Config 对 PDK 的版本要求
#    cmake/hydraforgeConfig.cmake.in: find_dependency(hydraforge_pdk <x.y>)
# 4) sync 脚本里的 README 示例
#    scripts/sync-pdk.sh: find_package(hydraforge_pdk <x.y> REQUIRED)
```

### ② 独立仓同步（`hydraforge-pdk`）

**先预览**（只生成，不碰独立仓）：

```bash
rm -rf /tmp/opencode/pdk-preview
cp -a ../hydraforge-pdk /tmp/opencode/pdk-preview
PDK_SYNC_WORK_DIR=/tmp/opencode/pdk-preview PDK_SYNC_NO_GIT=1 PDK_SYNC_SKIP_VERIFY=1 \
  bash scripts/sync-pdk.sh
diff -rq --exclude=.git ../hydraforge-pdk /tmp/opencode/pdk-preview   # ← 念给作者确认
```

**真同步**（含 standalone build + tests + examples 验证）：

```bash
PDK_SYNC_WORK_DIR=../hydraforge-pdk PDK_SYNC_NO_GIT=1 bash scripts/sync-pdk.sh
cd ../hydraforge-pdk && git status --short    # 期望：只有 include/ + README + CMakeLists + tests
```

⚠️ 独立仓的**持久目录当只读**（`sync-pdk.sh` 的 `commit_and_push` 用 `git add -A` ⇒ 任何手改都会被发布）。
独立仓自有的 `extra_tests/` 与 `examples/` 不在清理列表内 ⇒ 同步不覆盖它们。

### ③ SDK 包校验（安装面 + 真 consumer）

```bash
bash scripts/verify_sdk_package.sh --surface build-test     # ≈2s
bash scripts/verify_sdk_package.sh --consume build-test     # ≈22s
```

覆盖：Config 列出的每个归档都真的装出 · ODR 宏契约 · `LINK_GROUP:RESCAN` · 关键公共头齐备 ·
**发布面插件装出**（含 `model_router`）· 真 consumer（`PluginLoader` 默认发现 + `ChatSession`
chat/dispose + `set_approval_gate` + `SessionManager` + `IInteractionBus`）。

### ④ 下游重装 + 回归（AgentForge）

```bash
# 安装 SDK 与 PDK 到**同一个 prefix**（下游只需一个 CMAKE_PREFIX_PATH）
cmake --install build-test --prefix <prefix>
cmake -S ../hydraforge-pdk -B /tmp/opencode/pdk-install-build \
      -DCMAKE_INSTALL_PREFIX=<prefix> -DHYDRAFORGE_PDK_BUILD_TESTS=OFF
cmake --build /tmp/opencode/pdk-install-build -j4 && cmake --install /tmp/opencode/pdk-install-build

# AgentForge 重建 + 测试 + 冒烟
cd ../AgentForge
cmake -S . -B build-tests -DCMAKE_PREFIX_PATH="<prefix>" -DAGENTFORGE_BUILD_TESTS=ON
cmake --build build-tests -j"$(nproc)"
ctest --test-dir build-tests --output-on-failure
./build-tests/agentforge     # 期望：HydraForge runtime: assembled (ChatSession) / probe tool registered: yes
```

### ⑤ 三仓 commit（push 前需作者确认）

- HydraForge：commit message 带 `[Reverse Indicator]` 5 字段（`new_up` / `old_down` / `failure_traces` /
  `ablation` / `context_ids`）；`git commit` **单独成段**（换目录用 shell 的 `workdir`，不要 `cd … &&`）。
- AgentForge：在 `docs/ADR-AF-001-design.md` 决策日志记一行（消费的 SDK 版本 + 新增能力面）。
- hydraforge-pdk：独立仓自己的 commit（由 §1② 的同步产物构成）。

### ⑥ 可选：打 tag

```bash
cd ../hydraforge-pdk
git tag v$(grep HYDRAFORGE_PDK_VERSION include/hydraforge/pdk/pdk.h | grep -oP '"\K[^"]+')
git push --tags
```

---

## 2. 对齐 checkpoint（每 release 后 + 每 2 周）

| # | 检查 | 命令 / 判据 |
|---|---|---|
| 1 | **发布面内容漂移** | `python3 tools/check_pdk_closure.py`（J3：30 个逐字复制文件内容一致）；独立仓缺失 ⇒ exit 2（SKIP，不是通过） |
| 2 | SDK 包面 | `verify_sdk_package.sh --surface/--consume` 全绿 |
| 3 | 下游可消费 | AgentForge 重建 + `agentforge_tests` + 二进制冒烟 |
| 4 | **版本四处一致** | HydraForge `project VERSION` == `pdk.h` 宏 == Config `find_dependency` == 独立仓 `project VERSION` == AgentForge 记录的版本 |
| 5 | 台账一行 | 新建/追加 `.rddf/handoffs/<date>-three-repo-alignment.md`（**必须**在 `tools/check_agents_md_shape.py` 的 `TARGETS` 登记，行数上限取实测值）；记录：`date \| HF HEAD \| SDK/PDK 版本 \| AF HEAD \| checks` |
| 6 | 未决项归位 | 上游 → `.rddf/improvements/`；下游 → ADR-AF-001 决策日志 / GitHub Issue |

---

## 3. 版本与兼容政策

- **0.x 阶段**：破坏性变更（ABI 变化 / 发布面删符号 / 加虚方法）⇒ **minor bump**（0.1 → 0.2）；
  纯新增可选能力（有默认实现）也可 minor；patch 仅修 bug。
- **ABI 判据示例**：`tool_result` 全内联（删 4 个导出符号）、`ITurnProvider` 加虚方法 ⇒ 均 breaking。
- **弃用**：先 `[[deprecated]]` 标 1 个 minor，再删（沿用 ADR-0089 先例）。
- **下游记录**：AgentForge 在 README / ADR-AF-001 记录「消费的 SDK 版本」。

---

## 4. 失败处置

| 症状 | 处置 |
|---|---|
| ② 同步后 standalone verify 失败 | **不提交、不 push**；修 monorepo 或 sync 脚本后重跑 |
| ③ `--consume` 红 | 看 `--consume` 输出点名的那一项（归档缺失 / ODR / 链接顺序 / 插件未装出 / consumer 运行失败） |
| ④ AgentForge 构建失败 | 下游钉回上一版本 SDK（记 ADR-AF-001 决策日志）+ 上游 hotfix |
| ① 漂移变红 | 跑 §1② 真同步（**以 monorepo 为准**；独立仓手改会被覆盖） |
| 版本误 bump | 三仓同批 revert |

---

## 5. 变更级别 × 必做动作（速查）

| 级别 | 版本 | sync-pdk | verify_sdk | 下游重建 | AgentForge 决策日志 |
|---|---|---|---|---|---|
| L1 发布面契约 | ✅ bump | ✅ | ✅ surface+consume | ✅ | ✅ |
| L2 SDK 行为面 | 按需 | 视是否同改契约头 | ✅ consume | ✅ | ✅（若涉决策） |
| L3 内部治理 | ❌ | ❌ | ❌ | ❌ | ❌ |
| L4 下游产品面 | ❌ | ❌ | ❌ | 本仓自测 | ✅（若涉决策） |
