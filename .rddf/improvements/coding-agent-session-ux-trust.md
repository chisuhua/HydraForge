# coding-agent-session-ux-trust

**优先级**: 🟢 P2 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §H + `session-tree-commands` / `session-tree-tui`
**阶段**: pi-alignment P4（4.3） | **分类**: ux + security | **类型**: feature
**主题**: 会话树命令收尾 + 审批接主路径 + 项目信任 + 安全边界声明
**Baseline items**: #60 #61 #63 #64

## Status: ✅ SHIPPED（2026-12-08 归档）—— OpenSpec change `2026-12-07-phase4-session-ux-trust/`
已落地并 `git mv` 至 `openspec/changes/archive/2026-12-07-phase4-session-ux-trust/`（5 文件 R100）。
四条 baseline **全部 ✅**：#60 项目信任门控 / #61 决策顺序 + 持久化（`src/common/trust/`）·
#64 凭证最小化（落点选 **(a)**：只扫已存在的落盘面，**不新造导出面**；只告警不改 payload）·
#63 三句声明经复核已全齐 ⇒ ✅（作者裁定：**不在根 README 重复**）。
覆盖口径见 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §三（唯一权威）：
加权 65.0/81 = **80.2%** / O1 **59**。
⚠️ **本 change 未做**（登记不修，理由在 tasks.md / 审稿报告）：`trust.json` 的 `0600`+`fsync`、
`plugins[]` 的 `type=skill` 门控口径、`--yolo` 的真 turn-loop e2e（`enable_turn_loop` 默认 false）。

## Why

两件事都处于「设施已有、接线没有」的状态：

**会话 UX**
- `/tree` `/fork` `/clone` 命令已注册，但 `session-tree-commands` 仍未 ship；`session-tree-tui` 被标为「blocked by cli-args-cxxopts」，而后者已 ship（依赖失效，见 `.rddf/audits/2026-11-27-rddf-status-review.md` B2）。

**安全**
- `IApprovalHandler` / `PathPolicy` / `ShellGuard` / `SecureToolRegistry` / 三模式策略全部存在，但：
  - chat 主路径 `loop/run` 直连 registry，绕过 `ToolCoordinator`（`chat_session.cpp:502`）；
  - 审批回调恒 `true`（`main.cpp:512-519`）；
  - `SecureToolRegistry` / `PathPolicy` 只在 tests 实例化；
  - 无项目信任概念；无安全边界声明。

## What Changes

1. 会话 UX：`/tree`（树渲染 + 切换 leaf）、`/fork`（从节点建枝）、`/clone`（复制会话）；`--fork <node>` / `--name` 启动 flag 收尾。
2. 审批接主路径：危险工具（write/edit/shell）默认询问；只读工具免批；`--yolo` 显式关闭。
3. 路径与命令防护：`PathPolicy`（仓库根白名单 + 黑名单）与 `ShellGuard` 接入工具执行前检查。
4. 项目信任：`.hydraforge/{extensions,skills,prompts,mcp.json}` 需 trust；决策顺序 CLI → 保存决策 → 默认 ask；拒绝后不加载。
5. **凭证最小化**：会话导出/分享（复制 JSONL、`--mode json` 落盘）前扫描 `sk-`/token/私钥形态串并警告；不自动脱敏（避免破坏回放），只提示。
6. `${repo}/docs/security.md`：显式写「进程隔离 ≠ 沙箱」「context files 不受 trust 门控」「扩展同进程同权限」。

## Acceptance Criteria

- [ ] 越界写（`../outside.txt`）被拒，错误可读。
- [ ] 危险命令（`rm -rf`）触发审批；拒绝后工具不执行。
- [ ] 拒绝项目信任后，项目内扩展/技能不加载；`AGENTS.md` 仍加载（与 Pi 一致）。
- [ ] `/tree` 切换后下一轮上下文来自新分支。
- [ ] `session-tree-tui` 的 blocked-by 依赖修正为单依赖。
- [x] 安全文档三句否定式声明存在（grep）。
      > **✅ 2026-12-07 复核：三句全齐**（作者裁定：不在根 README 重复 ⇒ 一处真源 + 指针）
      > - `docs/security.md:11`「HydraForge **不提供内置沙箱**」
      > - `:30`「扩展与插件：**同进程、同权限**（无隔离）」
      > - `:62`「**想要真正的隔离**：当前实现**不提供**」+ 子进程化（seccomp 白名单，无 namespace/cgroup）
      >   或容器/VM 整宿主（ADR-0075）
      > ⇒ baseline **#63 🟡→✅**；as-built §三 复算 **56 ✅ / 12 🟡 = 62.0/81 = 76.5%，O1 56**。
      > ⚠️ 此前的「仍缺第二句第三句」是**记录过期**（2026-12-03 已补进该文件，只是没回写本提案）。
      > **🟡 部分达成（2026-12-03 gap 复审）**：第一句已有 —— `docs/security.md:9-11`
      > 「## 一、无内置沙箱 / HydraForge **不提供内置沙箱**」+ 设施清单表（`:13-20`）；
      > **仍缺**：第二句「扩展与主进程同权限」与第三句「如何获得真正隔离（容器/microVM）」未写
      > （基线 #63 因此维持 🟡，但**理由已过期** —— 此前记「README 无此声明」不成立）。
      > ⚠️ **同批事实订正**：`docs/security.md` 原写「`SkillInterpreter` 没有 seccomp」——**与实现相反**
      > （`skill_child_main.cpp:329-418` 有 syscall 级 seccomp BPF 白名单 + 默认 KILL，`:654-658` 无条件加载），
      > 已改为「有 syscall 级 seccomp 白名单，但无 namespace/cgroup ⇒ 非完整沙箱」。
- [x] 导出含 `sk-` 形态串的会话时给出警告（导出内容不被修改）。
      > **✅ 2026-12-07 落地（作者裁定落点 = (a)：只扫已存在的落盘面，不新造导出面）**
      > - 扫描器：`src/common/utils/credential_scan.{h,cpp}`（纯函数，**不修改输入**）；
      >   覆盖 `sk-`(含 `sk-ant-`) / `ghp_`族 / `github_pat_` / `AKIA`+16 / `xox?-` / PEM 私钥块头。
      > - 接线两处：`SessionManager::flush_append`（会话 JSONL）+ `JsonEventHandler::write`
      >   （`--mode json` 协议行）+ `export_branch_from`（`/fork` `/clone` 的导出面，重新告警）。
      > - **协议面与落盘面逐字节不变**；告警只走 stderr，且**不回显凭证本体**（只报种类+偏移+位置）。
      > - 守卫：`tests/test_credential_scan.cpp`（5 例 / 31 断言）、
      >   `tests/test_session_manager_credential_warning.cpp`（2 例 / 7 断言）、
      >   `examples/.../test_json_credential_warning.cpp`（2 例 / 12 断言）。
      > - **负向对照实测变红**：摘掉 `flush_append` 的扫描 ⇒ 会话用例 2/2 失败；
      >   摘掉 `JsonEventHandler` 的扫描 ⇒ 协议用例 1/2 失败。还原后复绿。
      > - ⚠️ **覆盖不到**「用户手动 `cp` 会话文件」这类导出；也不阻断写入（命中不改 exit code）。

## Capabilities

- 会话可分叉探索（coding agent 的核心工作流）。
- 危险动作可控；项目资源可信。
- 边界可声明（避免误以为有沙箱）。

## Impact

- **改动面**：`examples/pdk_chat_demo/commands/*`、`main.cpp`（信任/审批）、`src/common/policy/*`、`src/common/tools/registry.cpp`。
- **兼容性**：默认从「全自动」改为「危险工具询问」是行为变更；需 `--yolo` 逃生口 + 发布说明。
- **估时**：6 天。
- **依赖**：`coding-agent-tool-protocol`（tool_call 门控）、`coding-agent-extension-surface`（事件）。
