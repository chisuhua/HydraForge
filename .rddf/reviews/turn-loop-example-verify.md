# turn-loop-example — 验收报告（rdd-verifier）

- **日期**: 2026-12-21
- **角色**: verifier（rdd-verifier v2.0 自包含 LLM 验证协议）
- **变更**: `turn-loop-example`
- **实现分支 tip / codebase_commit**: `261ed63727e85f38bf7cb38d77331be7505f3517`（`openspec/turn-loop-example`）
- **判据来源**: `openspec/changes/turn-loop-example/proposal.md` 的 `## Acceptance`（AC-1..AC-14，共 14 条）
- **verdict cache**: `.rddf/state/verifier/.ac-verdict-turn-loop-example.json`
- **verdict**: 13 pass / 1 partial / 0 fail → `verification_state=passed`，`route=archive-ready`
- **已用轮次**: 1 / 3（`RDDF_VERIFIER_MAX_LOOPS=3`；无失败重试）

## 逐条判定

| AC | 状态 | 置信度 | 证据摘要 | 判定说明 |
|---|---|---|---|---|
| AC-1 | partial | 0.85 | `git diff --name-only e23ace6f..261ed637`（无 src/include/pdk/lib）；`cmake --build build-test --target turn_loop` rc=0 + mock 运行 exit0；默认 OFF 树 configure rc=0、`ctest -N`=323 且 smoke 未注册；运行后 worktree `git status` 空 | 构建/默认树/无运行时改动/无运行污染均满足；allowlist 字面有 discrepancy：diff 还含 AC-14 要求的 `docs/architecture/README.md` 与工作流工件 `openspec/changes/turn-loop-example/**`、`.rddf/plans/turn-loop-example.md`（AC 文本漏列，非运行时越界） |
| AC-2 | pass | 0.98 | 默认 mock exit0 输出 `[SUMMARY] turn_loop PASS mock_scenarios=10`（两次一致）；ctest `examples_turn_loop_smoke` Passed；`tests/CMakeLists.txt:623-631` `if(TARGET turn_loop)` 守卫内注册 | 冒烟与精确汇总行满足 |
| AC-3 | pass | 0.97 | `--scenario S1` PASS；`turn_loop.cpp:423-451` 断言 success/total_steps==2/data.result==5.0/harness.turn.* 各 2/无 `loop.` topic | S1 基线满足 |
| AC-4 | pass | 0.97 | `--scenario S2` PASS；`turn_loop.cpp:453-497` 断言 turns=2、信封 data.ok/dynamic_paths/results.paths、子引擎 prompt 含 input_schema/calculate/subgraph_depth_left | S2 桥接与 prompt 注入满足 |
| AC-5 | pass | 0.96 | `--scenario S3` PASS；`turn_loop.cpp:499-537` 断言 prompt 含 ctx-7、不含 SECRET_HISTORY_XYZ | S3 上下文隔离满足 |
| AC-6 | pass | 0.94 | `--scenario S4` PASS；`turn_loop.cpp:539-569` fork→两 assign 分支→join→done 合并；data.ok/dynamic_paths 断言；无分支内 generate_subgraph | S4 fork/join 满足（逻辑 fan-out，不断言并发） |
| AC-7 | pass | 0.95 | `--scenario S5` PASS；`turn_loop.cpp:571-609` hop1 显式 `{{ last_generated }}`、hop2 `/dynamic/meta_step_2`、2 个生成 prompt、hop2 prompt 含渲染值 | S5 递归分解满足 |
| AC-8 | pass | 0.95 | `--scenario S6` PASS；`turn_loop.cpp:611-652` llm_call 写 answer → `answer={{ answer }}`；prompt 含 `answer=hello-answer`、prompts<=6 | S6 llm_call 写回满足 |
| AC-9 | pass | 0.95 | `--scenario S7` PASS；`turn_loop.cpp:654-698` 3 生成响应+1 收尾；`data.ok==false`/`terminated_by_budget==true`/`error_code=="BudgetExhausted"`；ChatResult.success==true；prompts==3 | S7 深度预算优雅收尾满足 |
| AC-10 | pass | 0.95 | `--scenario S8` PASS；`turn_loop.cpp:700-760` 同 session 两次 chat 均 success、history 保留 first done、第二次子引擎 prompt 不含 first-ctx | S8 多轮与 per-call reset 满足 |
| AC-11 | pass | 0.96 | `--scenario S9` PASS；`turn_loop.cpp:762-797` results.paths/dynamic_paths 均 array size 2 | S9 单次多图满足 |
| AC-12 | pass | 0.96 | `--scenario S10` PASS；`turn_loop.cpp:799-828` data.ok==false、error_code==ToolNotRegistered | S10 宿主工具白名单负向满足 |
| AC-13 | pass | 0.94 | qwen `--real-llm`：S1/S2/S3/S4/S6/S8 全 PASS，`[SUMMARY] turn_loop real_llm PASS pass=6 warn=0 fail=0 blocked=0`（exit 0）；deepseek 默认链 S2 → `BLOCKED`（Insufficient Balance，exit 2）；CLI 负向 S99=2/bogus=2/real_s5=2/nokey=1/badprov=1；源码自实现解析、`max_turns=6`/`budget_limit_usd=0.5`、不 include tests helper | 真实 LLM 结构级断言、四态分类与退出码满足 |
| AC-14 | pass | 0.95 | `meta-loop-architecture-2026-12.md:174/183/230-232` 指针与命令；`docs/architecture/README.md:35` 索引行含 Update-Trigger；`docs/active-status.md:18` Total ctest=401（ctest -N 实测说明）；README 关键字齐（calculate/llama-default/per-invocation/mock-only/宿主工具不转发/meta ⇸ turn/无审批链/ProviderNotConfigured/PASS/WARN/FAIL/BLOCKED/HYDRAFORGE_LOOP_DIR） | 文档与边界说明满足 |

## 失败项与路由建议

- **无 `fail`**；无需要路由回 builder/planner 的失败项。
- **AC-1 `partial` caveat（非阻断）**：improvement/proposal 的 AC-1 allowlist 未列 `docs/architecture/README.md` 与标准工作流工件（`openspec/changes/turn-loop-example/**`、`.rddf/plans/turn-loop-example.md`）；前者是 AC-14 明确要求，后者是任何 change 的系统产物。核心约束「不触及 `src/**`/`include/**`/`pdk/**`/`lib/**`」已满足。后续可在 planner 文本中补全 allowlist（无需重开本 change）。

## 遗留清扫复核

- `examples/turn_loop/` 无 `TODO` / `FIXME` / `TBD` / skipped 测试 / 残留调试日志（`grep -rnE "TODO|FIXME|TBD|intentionally skipped|DISABLED_|std::cerr << \"\[DEBUG"` → `NO_LEFTOVER`）。
- worktree `git status --porcelain` 为空；`tasks.md` 23/23 已勾、无未勾项。
- 无被 skip 的测试；真实 LLM 验证按设计为人工运行（qwen PASS / deepseek BLOCKED 记入 `tasks.md` 备注），未注册 `must_realllm` ctest。

## 命令记录（关键）

```bash
# mock 冒烟
./build-test/examples/turn_loop/turn_loop
ctest --test-dir build-test -LE must_realllm -R examples_turn_loop_smoke --output-on-failure
# 真实 LLM（qwen）
HYDRAFORGE_REAL_LLM_PROVIDER=qwen ./build-test/examples/turn_loop/turn_loop --real-llm
# deepseek 默认链（环境阻断记录）
./build-test/examples/turn_loop/turn_loop --real-llm --scenario S2
# 默认 OFF 树
cmake -S . -B /tmp/opencode/turn-loop-off-build \
  -DAGENTICDSL_BUILD_EXAMPLES=OFF -DAGENTICDSL_BUILD_TESTS=ON -DAGENTICDSL_INSTALL_SDK=ON
ctest --test-dir /tmp/opencode/turn-loop-off-build -N
```
