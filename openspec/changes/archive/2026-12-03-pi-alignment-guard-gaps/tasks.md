# 任务 — Pi 对齐验收债收口（守卫缺口）

## 1. GAP-1：RPC 异常兜底的守卫

- [x] 1.1 新增 `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_error_containment.cpp`
      （2 例 / 10 断言）：排队路径异常 ⇒ `command_failed` + 进程存活 + 队列不被毒死
- [x] 1.2 `examples/pdk_chat_demo/tests/CMakeLists.txt` 注册
      （`add_executable` + `add_test` 两处都要）
- [x] 1.3 **翻转验证**：删掉 `worker_loop` 的 `try/catch` ⇒ 守卫红（SIGABRT）
- [x] 1.4 带外路径边界**书面收敛**（design.md §1.4：8 条命令逐条列出为何不抛）
      + 待办落点（3.2b command 面 ABI 后补带外用例）

## 2. GAP-2：frontmatter ⇒ capability ⇒ 子进程拒绝

- [x] 2.1 `tests/test_skill_interpreter.cpp` 新增用例 **7.4b**
      （4 断言：派生正确 + 越权工具未执行 + 拒绝原因可见）
- [x] 2.2 **翻转验证**：删掉 `dispatch_call_tool` 的白名单检查 ⇒ 7.4b 红
- [x] 2.3 `examples/pdk_chat_demo/tests/test_skill_frontmatter.cpp` 头注释订正
      （「覆盖到派生为止」+ 指向 7.4b）

## 3. 门禁与收口

- [x] 3.1 `cmake -S . -B build-test`（新增测试文件 ⇒ 必须重新 configure）
- [x] 3.2 core `ctest -LE must_realllm -j2 -E test_skill_interpreter` ⇒ **303/303 PASS**
- [x] 3.3 examples `ctest -LE must_realllm` ⇒ **42/42 PASS**
- [x] 3.4 零生产代码改动（`git diff --stat -- src/ include/ pdk/` 为空）
