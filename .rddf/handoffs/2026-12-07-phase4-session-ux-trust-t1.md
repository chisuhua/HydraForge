# 新会话交接：Phase 4.3 信任/权限 —— T1 起

> **日期**：2026-12-07 18:05 +0800｜ **来源会话**：builder（D4 签批 + 4.3 立项会话）
> **取代** `2026-12-06-pi-alignment-next-units.md`（其两个单元已 ship / 立项，勿再用）
> **本文件刻意写得很薄**：判据、约束、AC 都在仓库里且被 commit 跟踪。
> 交接只放**两类东西** —— ① 指针 ② 跨会话易失、新会话推不出来的事实。
> ⚠️ **不要**把 `tasks.md` / proposal 的内容抄进来：那会制造第二套真源并很快漂移
> （本仓 Pattern #10 已记 8 例，上一份交接就是因漂移作废的）。

---

## 一、起点状态（先跑这三条，再动手）

```bash
cd /workspace/main/HydraForge
git log --oneline -3        # HEAD 应为 7c139396 或其后续
git status --short          # 期望：干净（ledger.jsonl 已入 .gitignore）
ls -d openspec/changes/*/ | grep -v archive
                            # 只应有 2026-12-07-phase4-session-ux-trust
```

**门禁基线（2026-12-07 实测，本 change 的对照组）**

| 项 | 值 |
|---|---|
| 根 run `-LE must_realllm -j2 -E test_skill_interpreter` | **330/330** |
| examples 树 `-LE must_realllm` | **48/48** |
| `adr_lint` / `docs_drift_audit` / `gen-improvement-index --check` | ✓ / 0 DRIFT 0 WARNING / ✓（101 份） |
| contract 头（`PDK_CONTRACT_DEPS`） | **17** / 0 错误 |

⚠️ `-j2` 在低负载可用；`load average` 高时回退 `-j1`。

---

## 二、这一轮已完成什么（**别重做**）

| 项 | 状态 |
|---|---|
| **D4 签批**（ADR-0092） | ✅ `docs/adr/adr-0092-external-tool-security-defaults.md` **✅ Approved**；oracle→critic 两轮 REJECT 的全部 BLOCKER/SHOULD_FIX 已闭合（留痕在 `.rddf/reviews/adr-0092-{oracle,critic}-review.md`） |
| **4.3 立项** | ✅ `openspec/changes/2026-12-07-phase4-session-ux-trust/`（5 文件，`validate --strict` valid，commit `33f1bb8f`） |
| **T0 影响面摸底** | ✅ 已落盘进 `tasks.md` 的 T0.1 / T0.2（commit `7c139396`） |
| **#64 凭证告警** | ✅ 已 ship（commit `b87c4bd1`，三落点 + 守卫）；4.3 只需**承接验收**，不重做 |
| **#63 三句声明** | ✅ 已复核为全齐（commit `9c3286be`）；不在 4.3 范围 |
| **`tool-registry-read-safety`** | ✅ 已归档（commit `5a8ea710`） |
| **cooling-off** | ⚠️ **已由作者显式 override**（见 `.rddf/state/builder/2026-12-07-phase4-session-ux-trust.json::cooling_off_override_audit`）⇒ **可直接开工 T1**，不必等 24h |

---

## 三、跨会话易失事实（新会话推不出来，必须带）

### 1. T0 给出的**硬约束**（违反它会让验收面消失）

受影响的 3 个测试文件**都不建 `.git`**：

- `tests/test_pdk_chat_session_skill_scope.cpp:316,320`
- `tests/test_pdk_chat_session_request_assembly.cpp:425,426,452,453,468,492,494,498`
- `examples/pdk_chat_demo/tests/test_resource_roots.cpp:148,152,181,184`

按 design D2「找不到 `.git` ⇒ untrusted」，宿主侧默认改不信任后这些用例**会红**。
⇒ **T1/T2 必须同时给它们补 `.git` 锚点（或显式传 trusted）**；
**不得**为了让门控生效而把断言改成"跳过" —— 那等于删掉真实验收面。

反过来：`./plugins/` 在 `tests/` 与 `examples/` **零依赖** ⇒ T2.3（插件侧接线）风险很低。

### 2. 两条既有 flake（**别当新回归**）

- `test_skill_interpreter` 7.8c / 7.S29-1：高负载时序 flake，**AGENTS.md 已记录** ⇒ 门禁长期 `-E` 排除合法。
- `test_chat_session_cancellation`：`elapsed < 100ms` 硬上界，高负载抖动
  （2026-12-07 首跑 329/330 就它红，单跑 5/5 绿、`load 4.75`）。
  ⚠️ **AGENTS.md 未记录它为 flake** ⇒ **不得**写进长期 `-E`；红了单跑确认，记「本会话观测」。

### 3. 本仓四个会产出**假结论**的环境坑

1. `file(GLOB)` **不增量**：新增 `tests/test_*.cpp` 后**必须**重新 configure，否则新 target 根本没建
   （而 `grep -c` 会把"文件不存在"计成 0 警告）。
2. 出任何 sanitizer 结论前，先 `nm <binary> | grep -c __tsan`（或 `__asan`）**确认 > 0**。
3. 本仓**没有** `AGENTICDSL_ENABLE_ASAN` 选项；ASan 必须 `-DCMAKE_CXX_FLAGS=-fsanitize=address`。
   ⇒ 用 `-DAGENTICDSL_ENABLE_ASAN=ON` 配出来的树**全程不报错但 `__asan` 符号为 0**（纯假绿）。
4. `build/` 与 `build/tsan` 是**陈旧缓存**（指向已删除的 `/workspace/project/HydraForge`）⇒ 用 `build-test/`。
   另：`git add` 与 `git commit` **必须分两次调用**（commit-gate 拒绝 `&&` / `;` 拼接）。

### 4. 三条硬约束（写错直接测试红或行为破坏）

1. **`AGENTS.md` 族 MUST NOT 被信任门控挡住** —— `docs/security.md` §二 已把它写成既定事实
   （项目规则是基本输入；挡住它未信任项目就完全不可用）。AC-3 专门有断言。
2. **信任决策 MUST NOT 从项目内文件读取** —— 项目内文件是**被审对象自带通行证**
   （clone 一个仓库就得到"请信任我"）。落点只能是用户级 `~/.hydraforge/trust.json` + CLI。
3. **`#64` 凭证扫描不可回退** —— 三落点的「落盘内容逐字节不变」判据必须仍绿。

### 5. spec delta 的形态（写死，别自由发挥）

`openspec/specs/` 下**没有** `phase4-mcp-client` 基线
（`git ls-files openspec/specs | grep -ci mcp` = **0**）⇒ 对归档 spec 的降级 MUST 写成
**`## ADDED Requirements`**；**MUST NOT** 用 `## MODIFIED`（基线不存在 ⇒ 归档失败）。

---

## 四、指针（判据都在这里，别再抄一遍）

| 内容 | 位置 |
|---|---|
| 本 change 的 AC / 设计 / 任务 | `openspec/changes/2026-12-07-phase4-session-ux-trust/`（proposal 的 `## Acceptance` 是 AC 来源） |
| 决策依据（D1–D8 + 取代清单） | `docs/adr/adr-0092-external-tool-security-defaults.md` |
| 安全事实的单一真源 | `docs/security.md`（§一 无内置沙箱 / §二 上下文文件 / §三 凭证） |
| 提案 5 段 + 已落地记录 | `.rddf/improvements/coding-agent-session-ux-trust.md` |
| builder 状态（含 override 审计） | `.rddf/state/builder/2026-12-07-phase4-session-ux-trust.json` |

---

## 五、下一步（按 tasks.md 的顺序，**不要跳**）

**T1 → T2 → T3 → T4 → T5 → T6**，理由：T1（判定核心）没有它 T2 无从接线；
T2 会触碰 3 个既有测试（必须先按 §三.1 补 `.git`），做完才敢动 T3 的 CLI 默认值。

⚠️ **T1 的第一件事是写 RED 用例**（`tests/test_project_trust.cpp`），不是写实现：
- `find_project_root` 用 `.git` 锚点（与 `docs/security.md` §二 **同口径**，不新造第二个定义）
- 决策顺序 `CLI > 已存 > 询问`；**非交互 + 无已存 ⇒ untrusted**（不挂起）
- 持久化往返；**文件损坏 ⇒ 当作"无已存决策"**（不静默信任）
- **hermetic HOME**（本仓有 `setup_hermetic_home()` 先例）——否则会写真实 `$HOME`

⚠️ **T4 的两个坑**（design D5 写了理由，这里是提醒）：
- 审批**不得裸读 stdin**：`StdinInputSource` 已 `poll([STDIN_FILENO, pipe_read_fd_])`；
  demo 侧用 `/dev/tty` 独立打开（改动面最小）。
- 无交互通道要**立即**失败，不是等 300s；判据用 **wall-clock 上界**（< 2s）并记录实测值。

---

## 六、启动提示词（复制即可）

```
读 /workspace/main/HydraForge/.rddf/handoffs/2026-12-07-phase4-session-ux-trust-t1.md，
按 §一 复核起点状态（与表核对，不一致先查清再动手），然后推进 §五 的 T1。

要求：
- cooling-off 已由作者显式 override（审计在 builder state 的 cooling_off_override_audit），
  不必再等 24h；但**只在**本 change 范围内有效。
- TDD：T1.1 先写 RED（tests/test_project_trust.cpp），确认**真失败**再写实现（T1.2）。
- T1.3 的负向对照必须实测变红（把"非交互 ⇒ 不信任"改成"⇒ 信任"，用例必须红）。
- 测试必须用 hermetic HOME，不得写真实 $HOME。
- 判据看 proposal 的 `## Acceptance` 与本文件 §三 的硬约束；不要重做 §二 已完成项。
- §三.3 的四个环境坑按判据规避；git add 与 git commit 分两次调用。
- commit 带 [Reverse Indicator] 五字段；push 前先问。
```
