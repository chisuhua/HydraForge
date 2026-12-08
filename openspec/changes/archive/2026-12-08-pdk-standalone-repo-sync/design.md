# Design — PDK 独立仓同步

## D1 — 同步目录用持久目录，不用 `/tmp`

**决策**：`PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk`。

**理由**：脚本的默认 `WORK_DIR` 是 `/tmp/hydraforge-pdk-sync`，而 `/tmp` 会被清理
⇒ 每次同步都要重新 `git clone`（且历史事故：它曾把 CMake 产物扫进已发布仓库，
见脚本第 863 行注释）。用持久目录 ⇒ 增量同步 + 可复核历史。

## D2 — 发布前必须确认独立仓干净

**决策**：跑同步**之前**先 `git -C /workspace/main/hydraforge-pdk status --short`。

**理由**：脚本第 879 行是 `git add -A` ⇒ 该目录的**任何**本地改动都会被**发布**出去。
⇒ 「干净」不是洁癖，是发布前的必要前置。

⚠️ 同步脚本自己会先 `git checkout main && git pull origin main`（第 134-135 行），
但 `git pull` **不会**清理本地改动 ⇒ 脏树会让同步以「Failed to update existing workdir」收场，
或者更糟 —— 把脏内容发布出去。

## D3 — 验证用脚本自带的那一套，不自造

**决策**：用脚本自带的验证步骤（standalone 构建 + `ctest` + 逐个跑 examples），
**不**另写验证脚本。

**理由**：`scripts/sync-pdk.sh` 的验证步骤会构建全部目标 → 跑 `ctest` → 逐个执行 `examples/`
⇒ 独立仓的自有内容（`extra_tests/` / `examples/`）不会 bit-rot。
自造一套验证 = 第二套真源。

## D4 — 「发布面一致」怎么判定

**决策**：实测 `diff <发布副本> <主仓源文件>` ⇒ **完全一致**（无输出）。

**理由**：`git log` 说「已同步」不算证据（脚本可能改了映射路径、或某个头被跳过）。
`diff` 是**逐字节**判定，且能直接指出「同步漏了哪个文件」。

⚠️ 用 `diff` 而不是 `cmp`：本仓 AGENTS.md 记过 `std::filesystem::path` 的
`operator<<` 带引号的坑（配置变非法）—— 那是 C++ 侧；shell 侧 `diff` 无此问题，
但**路径要加引号**（目录含 `-` 之类字符时）。

## D5 — 本次实际同步了什么（实测）

| 类别 | 数量 | 内容 |
|---|---|---|
| `PDK_CONTRACT_DEPS` | 17/17 | `ilogger.h` / `iinput_source.h` / `iinteraction_bus.h` / `itool_registry.h` / `resume_token.h` / `timer_service.h` / `illm_turn.h` / `llm_protocol.h` / `tool_exposure_policy.h` / `tool_approval.h` / `ievaluator.h` / `itool_hook_registry.h` / `iagent_hook_registry.h` / `iagent_registry.h` / `i_llm_provider_decorator.h` / `model_catalog.h` / `iextension_registry.h` |
| `PDK_HEADER_DEPS` | 1 变更 | `common/policy/execution_policy.h`（**唯一变更文件**）⇒ 加了 `ToolCategory category = ToolCategory::Execute;` 的 fail-safe 默认 |
| 独立仓自有内容 | **未覆盖** | `extra_tests/` / `examples/`（脚本按存在性保留） |

⇒ `git add -A` **只扫到 1 个变更文件** ⇒ 没有把无关内容发布出去（AC-5 的实测依据）。

## D6 — 影响面

| | 同步前 | 同步后 |
|---|---|---|
| 独立仓 `execution_policy.h` | `ToolCategory category;`（未初始化） | `ToolCategory category = ToolCategory::Execute;`（fail-safe） |
| PDK 插件作者拿到的 `ToolMetadata` 语义 | 与主仓**不一致** | 与主仓**一致** |
| 本仓主仓 | 不变 | 不变（同步是单向的：主仓 → 独立仓） |

⚠️ **单向**：本 change **不会**把独立仓的改动带回主仓。独立仓是**发布面**，不是开发面。
