# 任务 — Skills frontmatter 规范化（3.2c）

## 1. 公共解析点

- [x] 1.1 新增 `include/agenticdsl/skill/skill_frontmatter.h`：`SkillFrontmatter` +
      `parse_skill_frontmatter`（四键；`allowed-tools` 两种写法；`has_allowed_tools` 区分
      「未声明 / 空列表」）
- [x] 1.2 `request_assembly.cpp` 改用公共解析并**删除**本地那份（单一实现）

## 2. 可见性

- [x] 2.1 `SkillEntry` 增 `disable_model_invocation`
- [x] 2.2 `render_skills_section` 跳过隐藏技能（模型不可见）

## 3. 能力面

- [x] 3.1 `skill_interpreter.h` 增 `skill_capability_from_frontmatter`（声明则替换、
      未声明则保留基线 ⇒ 不放宽）
- [x] 3.2 `main.cpp` 的 `.skill.md` 执行路径按技能 frontmatter 派生 capability

## 4. 测试与门禁

- [x] 4.1 新增 `examples/pdk_chat_demo/tests/test_skill_frontmatter.cpp`（5 例 / 23 断言）
      + CMake 注册
- [x] 4.2 core `ctest -LE must_realllm -j2 -E test_skill_interpreter` ⇒ **302/302 PASS**
- [x] 4.3 examples `ctest -LE must_realllm` ⇒ **41/41 PASS**
