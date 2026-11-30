# 新会话交接提示词：Pi Agent 能力对齐（Phase 1 收尾）

> **用法**：把本文件「## 一、把你的任务」到「## 九、建议的第一步」整段贴进新会话的第一条消息。
> **生成时间**：2026-11-30；代码基线 `eede763`（`origin/main` 已同步）。
> **开场报告**：若当前是 build agent，按角色矩阵先输出 `【角色: builder | source: ...】我可实施代码修改。`

---

## 一、把你的任务

继续推进 HydraForge 的 **Pi coding-agent 能力对齐**（Phase 1 收尾）。工作目录
`/workspace/main/HydraForge`，分支 `main`。

**先读这三份文档**（按顺序，别凭记忆）：

| 文档 | 作用 |
|------|------|
| `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` | **现状态**：Phase 1 已落地什么、Pi 16 条逐条复评、覆盖率复算、缺口归属、三层权威划分 |
| `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` | **计划态**：Phase 1–4 排期、出口门禁（已按 2026-11-30 裁决 B 调整） |
| `docs/adr/adr-0090-*.md` + `docs/adr/adr-0091-*.md` | **判据权威**：两份已签批 ADR 的 `## 状态` + `§五 Verification` 勾选状态 |

---

## 二、当前真实状态（每条都可用命令复核）

```bash
cd /workspace/main/HydraForge

# 构建 + 全量测试（约 40s + 90s）
cmake --build build-test -j4                                   # 期望：0 error
ctest --test-dir build-test -LE must_realllm -j2 \
      -E test_skill_interpreter --timeout 200                  # 期望：278/278 PASS

# 5 个守卫
python3 scripts/check-known-defects.py                         # OK: 1 known-defect
python3 tools/gen-improvement-index.py --check                 # OK: 96 份提案一致
python3 tools/adr_lint.py                                      # ✓ 所有 ADR 通过
python3 tools/docs_drift_audit.py | grep SUMMARY               # 0 DRIFT
bash scripts/check-httplib-macro.sh                            # OK

# OpenSpec（当前 active = 0，全部已归档）
ls -d openspec/changes/*/ | grep -v archive | wc -l

# 真实 LLM 验收（7 条机判，见 §六）
scripts/acceptance/phase1-coding-agent.sh --mock               # 零成本冒烟
scripts/acceptance/phase1-coding-agent.sh --provider qwen --model qwen-plus   # 真跑
```

**关键数字**（2026-11-30 实测）：

| 项 | 值 |
|---|---|
| ctest | **278/278 PASS**（`ctest -N -LE must_realllm` = 279，其中排除已知 flaky 的 `test_skill_interpreter`；另有 12 个 `must_realllm` 需真实 key） |
| Pi 覆盖率 | **37.1%**（26.0/70；✅ 13 / 🟡 26 / ❌ 27 / ⚠ 4） |
| O1（✅ 累计） | **13**（Phase 1 出口门 **≥18**，见裁决 B） |
| Phase 1 出口 | 覆盖率 ❌（37.1 < 39）· O1 ❌（13 < 18）· **验收任务 ✅ 已跑通** |
| ADR-0090 | 🟡 Partial（未勾选：V5 / V7 / V8） |
| ADR-0091 | 🟡 Partial（未勾选：V5 / V7 / V8） |
| OpenSpec active | 0（7 个 Phase-1 change 已归档到 `openspec/changes/archive/`） |

---

## 三、已完成（不要重做）

1.1 turn/run · 1.2 原生工具协议 · 1.3 用量账本 · 1.4a/b1/b2/b3 暴露度四档 + tool_search + 策略 + 审批缝 ·
1.5 会话持久化统一（JSONL 单写者）· 1.6 输出截断（50KB/2000 行 + 落盘）· 1.6b 工具注解 ·
**1.7 ToolCoordinator 接进 chat 主路径**（schema 校验 + coercion 生效、事件单点发射）。

**最近的关键 commit**（`git log --oneline -12` 可看全）：

| commit | 内容 |
|---|---|
| `eede763` | 裁决 B：#18 移出 Phase 1，O1 门 19 → 18 |
| `49c34b5` | 勾选 ADR-0091 V2/V9 + Pi #34/#35 转 ✅（#35 的 update 判「不适用」） |
| `eda4527` | **#34 接线**：`CoordinatorBackend` + `IToolExecutionBackend` + `ExposureAwarePolicy` |
| `5546434` | 勾选 ADR-0090 V4（真实 LLM 验收） |
| `efd7f89` | **修协议 bug**：assistant 消息必须回填 `tool_calls` |
| `d3dccb1` | **修参数 bug**：工具参数必须展平注入（此前所有参数化工具在真实模型下失效） |

---

## 四、剩余工作（5 条，按建议顺序）

> 每条都对应 Pi 基线的一个条目 + as-built §二 的现状行。**做完必须同步**：as-built 该行 → ✅、
> 覆盖率表、ADR 对应判据勾选（若是 ADR 判据）、以及 `.rddf/improvements/coding-agent-*.md` 的 Status 段。

### ① `#4` turn.end 载荷补 message + toolResults（最便宜，先做）

- 现状：`harness.turn.end` 的 payload 只有 `turn` / `decision`（`pdk/chat_session/src/agent_harness.cpp`
  的 3 处 emit），缺「本轮 assistant 文本 + 工具结果」。
- 做法：给 `harness.turn.end` 的 payload 增 `text`（`resp.text`）与 `tool_results`（本轮
  `batch.tool_messages` 的 `{tool, ok, tool_call_id}` 摘要，**不要塞完整结果**，避免事件膨胀）。
- 注意：ADR-0068 附录 A 已登记该主题，**加字段是允许的**（不新增主题）。
- 目标：Pi #4 转 ✅ ⇒ 覆盖率 37.1% → **37.9%**。

### ② `#5` + `#6` 队列语义（交互正确性，两条一起做）

- 现状：`steering_queue_` / `follow_up_queue_` 存在（`pdk/chat_session/src/chat_session.cpp:242-245`），但
  消费点在**输入循环**（`:964-973`），harness 侧零引用 ⇒
  **#5**「在 turn 边界注入」未实现；**#6**「中止时把排队消息回吐给用户」也未实现（队列保留但无回吐）。
- 做法：给 `AgentHarness` 一个「turn 边界取消息」的回调（`std::function<std::optional<std::string>()>`），
  每轮 turn 结束后调用；中止路径返回队列快照给宿主渲染。
- 注意：**这是 ADR-0090 §五 V5 的判据**（「中止时 steering_queue 的消息仍可被读取」）⇒ 完成后**勾选 V5**。
- 目标：#5/#6 转 ✅ ⇒ 覆盖率 → **39.3%**（**跨过 39% 门**），O1 13 → 16（① +1、本步 +2）。

### ③ `#37` 结果结构（content blocks / details / isError / usage / nestedCalls）

- 现状：`ToolResult{ok, data, meta, error_code, latency_ms, trace_id}`（`src/core/types/tool_result.h`），
  无 content blocks / usage。
- 做法（建议最小）：`ToolResult` **末尾**追加 `std::optional<ToolUsage> usage`（tokens_in/out）与
  `std::optional<nlohmann::json> details`；回填消息保持 `{ok, data, meta}` 形状（**不要**改成
  Anthropic 式 content blocks —— OpenAI/DeepSeek 的 tool 消息只接受字符串，改了会 400）。
- 注意：ADR-0091 §6.1 的 #37 行现在是 🟡（"只覆盖错误语义"），做完要更新该行。

### ④ `#38` 嵌套调用链 ID

- 现状：全仓无 `chain_id`；`pdk/loop_agent` 的子引擎调用不带链 ID。
- 做法：`ToolResult` 加 `chain_id`（沿用 ③ 的末尾追加），子引擎调用时父级把 chain id 传下去，
  usage 向父级累加。
- 目标：#38 转 ✅ ⇒ O1 13 → 18（① +1、② +2、③ +1、④ +1）**达标**；覆盖率约 **40.7%**。

### ⑤ 随时可做（不阻塞 Phase 1）：3 项 ADR 决策章文本待办

已登记在 `.rddf/improvements/coding-agent-adr-0090-0091-text-sync.md`（T1/T2/T3）：
ADR-0090 §二.6 与 §七.2 关于 `session_writer` 白名单**自相矛盾**、§二.11「ADR-0082 搁置」的状态与归属误判、
ADR-0091 §二.5 的载体表述。
**改决策文本 ⇒ 必须切 architect + 作者批准 + 24h cooling-off**（与「勾选判据」不同：勾选属事实登记）。

---

## 五、硬约束（违反会卡在门禁上）

### 构建与测试

- `cmake -S . -B build-test` 之后 `cmake --build build-test -j4`。
- 全量门禁命令：`ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`
  —— **排除 `test_skill_interpreter`** 是因为它在本机高负载下偶发失败（单跑 PASS，AGENTS.md 已记录）。
- **改了配置 / 默认值 / 头文件之后必须跑全量**（本会话曾因为只跑相关目标，把 `test_chat_session` 的失败漏到了下一次）。

### commit 规范

- 每个 commit 带 `[Reverse Indicator]` 5 字段：`+ new_up` / `- old_down`（drop_ratio）/ `failure_traces` /
  `ablation` / `context_ids`。
- **`git commit` 必须单独成一条命令**（`plugins/commit-gate.ts` 会拒绝与 `;` `&&` `|` 拼接的调用）：
  `git add -A` 一次调用 → `git commit -F <msg 文件>` 另一次调用。
- **`git push` 必须等用户确认**（一次确认只覆盖当时那些 commit）。
- **每个 commit 都要能独立构建**：暂存前先看 `git status`，别把「依赖后一个 commit」的测试一起暂存（本会话踩过）。

### ADR 流程

- ADR `Status` / 决策条款的修改 ⇒ 切 `architect` + 作者批准 + 24h cooling-off。
- **判据勾选（`- [ ]` → `- [x]`）+ 写证据**属**事实登记**，可在 builder 角色做，但要在「实现现状」表补证据。
- 改 ADR 之后必须跑 `python3 tools/adr_relationships.py` 重生成 `docs/adr-management/relationships.md`。

### OpenSpec

每个实施批次建 `openspec/changes/<date>-<name>/`（5 文件：`.openspec.yaml` / `proposal.md` / `design.md` /
`tasks.md` / `specs/<name>/spec.md`），`openspec validate <name> --strict` 必须 valid；完成后 `git mv` 到
`openspec/changes/archive/`（并同步 `docs/active-status.md` 的 active 计数与文档里的引用路径）。

---

## 六、真实 LLM 验收（本项目的「mock 之外」的唯一出口）

```bash
# 现状：DeepSeek 余额 -0.02（不可用）；DashScope qwen-plus 有余额
curl -s https://api.deepseek.com/user/balance -H "Authorization: Bearer $DEEPSEEK_API_KEY"
# → {"is_available":false,"total_balance":"-0.02"}

scripts/acceptance/phase1-coding-agent.sh --provider qwen --model qwen-plus --keep
# → 期望 7/7：turns≥3且settled / ≥3次工具调用 / tokens>0 / 无 run.error /
#             DONE.txt 含 FIXED / 测试文件 sha256 不变 / 验收侧 ctest 通过
```

**为什么必须保留这条**：本会话两次真跑抓到 mock 永远测不到的阻断缺陷 ——
① 工具参数从未展平（`args["input"]` vs `args["path"]`）⇒ 所有参数化工具失效；
② `assistant.tool_calls` 从未回填 ⇒ 请求里 tool 消息引用不存在的调用，模型反复重做直到 `max_turns`。
**每次改动工具执行链路后，都跑一次 `--mock` 冒烟；涉及协议/工具参数时再跑一次真跑。**

---

## 七、已踩过的坑（照抄结论，别重新踩）

1. **`IToolRegistry::list_metadata()` 按值返回整表** —— 对它取元素地址（`&meta`）会悬垂；
   要拿元数据就**每批次拷一份**快照（`tool_call_executor.h` 的 `meta_by_name`）。
2. **demo 的 stdin 按行读**（`getline`）—— 多行 prompt 会被拆成**多条用户消息**；验收脚本必须单行。
3. **`deepseek-v4-flash` 会触发 reasoning mode**（`content` 永远为空）⇒ 用 `deepseek-chat` 别名；
   demo 出厂配置已改（`349ac8a`），README 也写了警告。
4. **事件单点发射**：`ToolCoordinator` 进主路径后由它发 `tool.execution.*`，执行回路**只在本地拒绝
   （hidden / 审批 / 未注册）时**才发 —— 否则同一次调用会有两份事件。
5. **C++ 成员初始化顺序**：`bus_(std::move(bus))` 之后再 `std::move(bus)` 传给成员对象会拿到空指针
   （本会话让 Coordinator 收到空 bus、一个事件都不发）⇒ 用已经初始化好的成员（`bus_`）。
6. **`bc` 未安装** —— 脚本里别用 `| bc` 求和，用 `python3 -c 'sum(...)'`。
7. **测试 tag 不能用 `[#34]`**（Catch2 保留以非字母数字开头的 tag）⇒ 用 `[pi-34]`。
8. **`test_skill_interpreter` 是已知 flaky**（高负载下偶发）⇒ 全量门禁里显式 `-E` 排除，但**不要**删它。

---

## 八、权威分层（别在三处重复登记同一个缺口）

| 层 | 权威文件 | 回答什么问题 |
|----|----------|--------------|
| 判据层 | ADR `## 状态` + `§五 Verification` 勾选 | 这份决策的验收判据兑现了没有 |
| 条目映射层 | `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二 / §四 | Pi 的哪条机制没到位、归谁 |
| 排期层 | `.rddf/improvements/coding-agent-*.md` 的 `## Status` | 什么时候做、还剩什么 |

---

## 九、建议的第一步

1. 跑 §二 的三条复核命令（构建 / 全量 ctest / 5 守卫），确认基线仍是 **278/278 全绿**。
2. 跑一次 `scripts/acceptance/phase1-coding-agent.sh --mock`（零成本）确认验收管线可用。
3. 做 **`#4`（turn.end 载荷）** —— 最便宜（约 0.5 天），做完覆盖率到 37.9%，并把 as-built / Pi 表同步。
4. 接着做 **`#5` + `#6`（队列语义）** —— 它会跨过 39% 的覆盖率门，并勾选 ADR-0090 V5。
5. 再从 **`#37` → `#38`** 收尾 O1（≥18）。
6. 每个批次：建 OpenSpec change → 实施 + 测试 → as-built/ADR 同步 → 5 守卫 → commit（带
   `[Reverse Indicator]`）→ 用户确认后 push。

**遇到以下情况先停下来问**：改 ADR 决策条款、改出口门禁、改 OpenSpec 之外的计划、要动
`~/.config/opencode/**`（治理面）、或者真实 LLM 验收连续失败 3 轮。
