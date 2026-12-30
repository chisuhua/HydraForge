# ADR-0095 V6 迁移清单（T1 / T2 拆分 · 机读）

> **口径**：`docs/adr/adr-0095-v1-1-amendment-verification-routing-matrix.md` D-A4 / D-A7(b)
> （V6 时点拆分）＋ `.rddf/improvements/loop-default-path-convergence.md` §V6 迁移清单（分类口径）。
> **用途**：Gate 3 条件 4 核验材料 —— ① 本清单已完整建立且覆盖 D-A4 全部类别；② 全部 **T1** 行已按其机判方式处置完毕；
> ③ 全部 **T2** 行写明唯一确定的 T2 处置与机判方式（尚未落地不构成失败）。
> **不变量**：T1 的 C 类行只允许「显式 pin 当前有效值（`false`）」一种处置；依赖新默认值的收尾一律改标 T2。
> **锚点**：符号锚点为准（`file :: symbol` 或 `file :: Lnn（快照）`）；行号为撰写时快照，易漂移，不作验收唯一定位（AC-15）。

## 分类口径（可复跑机扫）

- **A 类（配置与文档面）**：手工清单（下表 A 区）。
- **B 类（已显式 pin）**：`AgentConfig` 构造点后 25 行内已有 `enable_turn_loop =` 赋值 ⇒ 翻转不改其路由 ⇒ 登记即可。
- **C 类（隐式依赖缺省 `false`）**：`tests/` + `examples/` 下引用 `ChatSession` 的 `.cpp` 中，`AgentConfig <name>;` 或 `AgentConfig{`
  构造点且后 25 行无 `enable_turn_loop =` 赋值 ⇒ 翻转后会改路由 ⇒ 默认归 **T1**，唯一处置 = 显式 pin `false`。
- **机扫（可复跑，C 类数 == 0 为过）**：

```python
import re, pathlib
C = 0
for f in list(pathlib.Path('tests').glob('*.cpp')) + list(pathlib.Path('examples').rglob('*.cpp')):
    t = f.read_text()
    if 'ChatSession' not in t: continue
    ls = t.splitlines()
    for i, line in enumerate(ls):
        if line.strip().startswith('//'): continue
        if not re.search(r'(?:hydraforge::pdk::)?AgentConfig\s+(\w+)\s*;|(?:hydraforge::pdk::)?AgentConfig\s*\{', line):
            continue
        if not re.search(r'enable_turn_loop\s*=', '\n'.join(ls[i:i+25])):
            C += 1
            print('C', f, i + 1)
print('C count =', C)   # 期望 0
```

> 实测 2026-12-31：**C count = 0**（T1 处置前为 42 处）。

## D4 类别覆盖映射（ADR-0095 D4「迁移清单必须覆盖」逐类落点）

| D4 要求类别 | 本清单覆盖位置 |
|---|---|
| `examples/pdk_chat_demo/config.json` | §A 第 1 行（T1 显式 pin `false`） |
| 示例 | §B 登记（`examples/turn_loop/turn_loop.cpp` 显式 true 已 pin）；`examples/pdk_chat_demo/tests/*` 的 C 类构造点见 §C 明细（T1 显式 pin `false`） |
| 测试夹具 | §B（28 原 B 登记）+ §C 明细（42 C 类 → T1 显式 pin `false`） |
| 外部默认配置 | §A 第 1 行（仓内含 `enable_turn_loop` 键的外部配置文件仅此一处；`grep -rln enable_turn_loop` 实测） |
| 依赖 `mock_fallback` 的 legacy 测试 | §C 明细：`tests/test_pdk_chat_session.cpp`（legacy loop/run 夹具）、`examples/pdk_chat_demo/tests/test_chat_session_events.cpp`、`test_chat_session_loop_result_ok.cpp`、`test_e2e_mock.cpp`、`test_budget_alert.cpp` 等 → T1 显式 pin `false` 保持旧 legacy 路由 |

## A 类（配置与文档面）

| 路径 | 当前来源 | 处置 | 阶段 | 机判方式 |
|---|---|---|---|---|
| `examples/pdk_chat_demo/config.json`（`agent` 节） | 无 `enable_turn_loop` 键 ⇒ 靠 C++ 缺省 `false` 隐式兜底 | 显式 pin `"enable_turn_loop": false` | **T1** | `python3 -c "import json;d=json.load(open('examples/pdk_chat_demo/config.json'));assert d['agent']['enable_turn_loop'] is False"` |
| `include/agenticdsl/pdk/chat_session.h` :: `AgentConfig::enable_turn_loop` 默认值 | `bool enable_turn_loop = false;` | 翻 `true`（与 `chat_session.cpp:167` + 测试常量**同 commit**） | **T2** | DefaultContract 用例（S1）+ 126 格矩阵 |
| `pdk/chat_session/src/chat_session.cpp` :: `ChatConfig::from_json` 的 `a.value("enable_turn_loop", false)` | 字面量 `false` | 翻 `true`（同 commit） | **T2** | DefaultContract 用例（S3）+ EXP-2/EXP-3 |
| `include/agenticdsl/pdk/chat_session.h` :: `enable_turn_loop` 上方注释 | 描述「默认 `false`」 | 随翻转 commit 更新 | **T2** | 注释不再声称默认 `false` |
| `examples/pdk_chat_demo/main.cpp` :: 启动 NOTE 打印「默认 `enable_turn_loop=false`」 | 文案 | 随翻转 commit 更新文案 | **T2** | 文案与代码一致 |
| `docs/architecture/loop-architecture-2026-12.md`（多处「默认 `false`」陈述） | 事实基线文档 | 随翻转 commit 更新 | **T2** | 文档陈述与代码一致 |
| `docs/architecture/loop-cleanup-plan-2026-12.md` :: 阶段 B 目标描述 | 待办条目 | 随翻转 commit 标记已实施 | **T2** | — |
| `docs/README.md` :: ADR-0095 索引行 | 「默认翻转按阶段 A/B 条件门」 | 翻转后更新状态描述 | **T2** | — |

## B 类（已显式 pin；登记即可，T1 不改）

原扫描口径下的 B 类（构造点后 25 行内已有 `enable_turn_loop =` 赋值）**登记不改**（28 处）。
T1 处置后同一机扫口径命中 B 类 **63 处** = 28 原 B + 29 命名变量显式 pin（`// V6 T1 pin`）+ 2 `legacy_agent()` 帮助函数内构造 + 4 新矩阵用例内构造
（另有 13 处内联 `AgentConfig{}` 已改经 `legacy_agent()`，不再匹配构造点正则）。逐点见物理位置（`grep -rn "enable_turn_loop" tests/ examples/`）。
代表登记点（AC-7 至少覆盖）：

| 路径 | 当前来源 | 处置 | 阶段 | 机判方式 |
|---|---|---|---|---|
| `tests/test_pdk_chat_session_compaction.cpp` :: `Fixture(bool with_provider, bool enable_turn_loop)` | 形参 `enable_turn_loop = true`，构造点内显式 `agent.enable_turn_loop = enable_turn_loop;` | 已显式 ⇒ **已 pin，无需改**（登记） | T1（登记） | `grep -n "agent.enable_turn_loop = enable_turn_loop" tests/test_pdk_chat_session_compaction.cpp` |
| `tests/test_pdk_chat_session_transcript.cpp` :: `Fixture` 构造点 | 原为注释「默认 false」⇒ 机扫判 C 类（非赋值） | **T1 已显式 pin** `agent_cfg.enable_turn_loop = false`（见 §C 明细） | T1 | `grep -n "V6 T1 pin" tests/test_pdk_chat_session_transcript.cpp` |
| `scripts/acceptance/phase1-coding-agent.sh` / `phase2-compaction.sh` / `check-mode-equivalence.sh` | 显式 `enable_turn_loop = True` | 已显式 ⇒ 登记 | T1（登记） | `grep -rn "enable_turn_loop" scripts/acceptance/` |
| `scripts/verify_sdk_package.sh` | 显式 `agent.enable_turn_loop = true;` | 已显式 ⇒ 登记 | T1（登记） | `grep -n "enable_turn_loop" scripts/verify_sdk_package.sh` |
| `examples/turn_loop/turn_loop.cpp` | 显式 `ac.enable_turn_loop = true;` | 已显式 ⇒ 登记 | T1（登记） | `grep -n "enable_turn_loop" examples/turn_loop/turn_loop.cpp` |

## C 类明细（42 构造点 · 全部 T1 · 处置 = 显式 pin `false`）

> 处置形态二选一：① 命名变量处加 `xxx.enable_turn_loop = false;  // V6 T1 pin ...`；
> ② 内联 `AgentConfig{}` 处改经同文件局部 helper `legacy_agent()`（内部 `a.enable_turn_loop = false`）。
> 机判方式（全行统一）：`grep -n "V6 T1 pin" <path>` 命中 / 或重跑 §分类口径 机扫 `C count == 0`。

| 路径 | 当前来源 | 处置 | 阶段 | 机判方式 |
|---|---|---|---|---|
| `examples/pdk_chat_demo/tests/test_budget_alert.cpp` :: `agent`（L114） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L114，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_budget_alert.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_budget_alert.cpp` :: `agent`（L166） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L166，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_budget_alert.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_budget_alert.cpp` :: `agent`（L195） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L195，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_budget_alert.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_budget_alert.cpp` :: `agent`（L252） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L252，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_budget_alert.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_chat_session_events.cpp` :: `agent_cfg`（L96） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L96，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_chat_session_events.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_chat_session_events.cpp` :: `agent_cfg`（L128） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L128，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_chat_session_events.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_chat_session_events.cpp` :: `agent_cfg`（L151） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L151，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_chat_session_events.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_chat_session_events.cpp` :: `agent_cfg`（L182） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L182，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_chat_session_events.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_chat_session_events.cpp` :: `agent_cfg`（L212） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L212，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_chat_session_events.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_chat_session_events.cpp` :: `agent_cfg`（L253） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L253，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_chat_session_events.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_chat_session_loop_result_ok.cpp` :: `agent_cfg`（L58） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L58，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_chat_session_loop_result_ok.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_chat_session_loop_result_ok.cpp` :: `agent_cfg`（L79） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L79，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_chat_session_loop_result_ok.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_command_compact.cpp` :: `agent`（L99） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L99，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_command_compact.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_command_compact.cpp` :: `agent`（L124） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L124，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_command_compact.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_e2e_mock.cpp` :: `agent`（L247） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L247，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_e2e_mock.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_e2e_real_llm.cpp` :: `agent_cfg`（L193） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L193，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_e2e_real_llm.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp` :: `agent`（L64） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L64，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_session_persistence.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp` :: `agent`（L95） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L95，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_session_persistence.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp` :: `agent`（L115） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L115，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_session_persistence.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp` :: `agent`（L153） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L153，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_session_persistence.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp` :: `agent`（L182） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L182，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_session_persistence.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp` :: `agent`（L261） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L261，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_session_persistence.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp` :: `agent`（L286） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L286，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_session_persistence.cpp` 命中 |
| `examples/pdk_chat_demo/tests/test_session_persistence.cpp` :: `agent`（L323） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent.enable_turn_loop = false`（L323，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" examples/pdk_chat_demo/tests/test_session_persistence.cpp` 命中 |
| `tests/test_pdk_chat_session_dtor.cpp` :: `agent_cfg`（L23） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L23，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" tests/test_pdk_chat_session_dtor.cpp` 命中 |
| `tests/test_pdk_chat_session_dtor.cpp` :: `agent_cfg`（L58） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L58，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" tests/test_pdk_chat_session_dtor.cpp` 命中 |
| `tests/test_pdk_chat_session_request_assembly.cpp` :: `cfg`（L264） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `cfg.enable_turn_loop = false`（L264，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" tests/test_pdk_chat_session_request_assembly.cpp` 命中 |
| `tests/test_pdk_chat_session_transcript.cpp` :: `agent_cfg`（L84） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L84，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" tests/test_pdk_chat_session_transcript.cpp` 命中 |
| `tests/test_pdk_chat_session_transcript.cpp` :: `agent_cfg`（L181） | `AgentConfig` 缺省构造（无邻近显式赋值） | 显式 pin `agent_cfg.enable_turn_loop = false`（L181，注释 `V6 T1 pin`） | **T1** | `grep -n "V6 T1 pin" tests/test_pdk_chat_session_transcript.cpp` 命中 |
| `tests/test_pdk_chat_session.cpp` :: L116 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session.cpp` 命中 + 机扫 C==0 |
| `tests/test_pdk_chat_session.cpp` :: L129 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session.cpp` 命中 + 机扫 C==0 |
| `tests/test_pdk_chat_session.cpp` :: L142 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session.cpp` 命中 + 机扫 C==0 |
| `tests/test_pdk_chat_session.cpp` :: L161 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session.cpp` 命中 + 机扫 C==0 |
| `tests/test_pdk_chat_session.cpp` :: L172 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session.cpp` 命中 + 机扫 C==0 |
| `tests/test_pdk_chat_session.cpp` :: L187 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session.cpp` 命中 + 机扫 C==0 |
| `tests/test_pdk_chat_session.cpp` :: L199 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session.cpp` 命中 + 机扫 C==0 |
| `tests/test_pdk_chat_session.cpp` :: L252 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session.cpp` 命中 + 机扫 C==0 |
| `tests/test_pdk_chat_session.cpp` :: L299 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session.cpp` 命中 + 机扫 C==0 |
| `tests/test_pdk_chat_session.cpp` :: L316 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session.cpp` 命中 + 机扫 C==0 |
| `tests/test_pdk_chat_session_recovery.cpp` :: L100 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session_recovery.cpp` 命中 + 机扫 C==0 |
| `tests/test_pdk_chat_session_recovery.cpp` :: L125 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session_recovery.cpp` 命中 + 机扫 C==0 |
| `tests/test_pdk_chat_session_recovery.cpp` :: L289 `ChatSession` 构造实参 | 内联 `AgentConfig{}` 缺省 | 改经 `legacy_agent()`（该文件匿名 namespace，`enable_turn_loop = false`） | **T1** | `grep -n "legacy_agent()" tests/test_pdk_chat_session_recovery.cpp` 命中 + 机扫 C==0 |

> 合计 C 类 = 29（命名变量 pin）+ 13（内联 `legacy_agent()`）= **42**（与 T0 设计稿机扫数一致）。
