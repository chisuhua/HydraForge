# 任务 — 技能作用域（Pi #57 残余）

## Phase 1：harness seam

- [x] T1.1 `SkillScopeResolver` 类型 + `HarnessConfig::skill_scope_resolver`
      （`nullopt` = 无作用域 ⇒ 既有行为不变）
- [x] T1.2 每轮按作用域构造有效 `ToolExposurePolicy`：作用域外的**已注册**工具进 `excludes`
      （复用 1.4 机制 ⇒ `kHidden` 的「不下发 / 不进索引 / 按名拒绝」三处一致性不重复实现）
- [x] T1.3 记录本轮**最后一次**工具调用（name + arguments）供下一轮解析器使用

## Phase 2：技能条目携带 `allowed-tools`

- [x] T2.1 `SkillEntry` 增 `allowed_tools` / `has_allowed_tools`
- [x] T2.2 `scan_skill_root` 从 `parse_skill_frontmatter` 填充（**空列表 ≠ 未声明**）

## Phase 3：会话侧解析作用域

- [x] T3.1 `ChatSession::Impl::resolve_skill_scope(tool_name, arguments)`
      - 文件读判定：元数据优先（`read_only` + `domain ∈ {fs, file}`），名字约定退化
      - 路径参数：`path` / `file` / `filename`；命中技能 `SKILL.md` 的 location（等值或后缀）
      - 命中 ⇒ 作用域 = 该技能 `allowed-tools`；未声明 ⇒ 解除
      - **粘性**：持续生效直到读到另一个技能
      - 跳过 `disable_model_invocation` 的技能（模型看不见 ⇒ 不参与作用域）
- [x] T3.2 技能列表懒发现一次（与 system prompt 同口径：`work_dir` + 追加资源目录）
- [x] T3.3 `HarnessConfig.skill_scope_resolver` 接线

## Phase 4：守卫

- [x] T4.1 `tests/test_pdk_chat_session_skill_scope.cpp`（新增）：
      - harness 级 3 例：作用域收窄 / 空作用域全隐藏 / 无作用域零回归
      - 会话级 E2E 1 例：读入 `SKILL.md` ⇒ **下一轮**声明集只剩 `allowed-tools` 里的工具
- [x] T4.2 **负向探针**（临时把解析器改成恒 `nullopt`）⇒ 会话 E2E 的收窄断言**必失败**
      （证明该断言是承重的，不是恒真）
- [x] T4.3 门禁：core `ctest -LE must_realllm -j2 -E test_skill_interpreter` ⇒ **310/310**；
      examples ⇒ **44/44**；`test_skill_interpreter` 单跑 PASS
- [x] T4.4 `openspec validate --strict` 实跑

## Phase 5：收口

- [x] T5.1 as-built §二.23 + §三 覆盖率复算
- [x] T5.2 improvement AC 更新 + `gen-improvement-index.py`
- [x] T5.3 `adr_lint` ✓ / `docs_drift_audit` 0 DRIFT / `gen-improvement-index --check` ✓

## 遗留（**不在本 change 范围**）

- **技能执行期的工具白名单**（`SkillCapability` 子进程校验）已存在 ⇒ 本 change 只加**模型侧**
  可见性；两者读同一份 frontmatter，**不合并**（软约束 vs 硬约束，见 design D5）。
- 「工具调用是文件读」的判定是**启发式**（元数据优先 + 名字退化）：自定义工具若以别的
  domain 实现「读文件」，不会触发作用域 ⇒ 已知限制（不猜）。
