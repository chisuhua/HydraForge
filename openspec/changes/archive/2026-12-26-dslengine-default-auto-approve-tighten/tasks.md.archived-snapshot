## Tasks

- [x] ### Task 1: 唯一显式 opt-in API（阶段 ①，行为不变） — `DSLEngine::set_approval_callback` + 组合规则测试 PASS
- [x] ### Task 2: `set_execution_policy` 保留显式 callback（阶段 ①，行为不变） — preserve/覆盖/空重置测试 PASS
- [x] ### Task 3: 迁移受影响调用点 + 可机判迁移清单（阶段 ②） — manifest 189 站点三类分栏；pkm_temporal_demo/test_dangerous_command_guard 适配
- [x] ### Task 4: 结构化 outcome 类型与接口改签名（阶段 ③ · D2 前半） — ApprovalOutcome + process_request 签名 + 8 桩适配
- [x] ### Task 5: `ApprovalHandler` 四步判定映射为 outcome（阶段 ③ · D2 中段） — no_transport/denied_by_approval/denied_by_policy/approved
- [x] ### Task 6: 执行器消费 outcome + 宿主路径 typed 拒绝信封（阶段 ③ · D2 后半） — node_executor typed ToolCallDeniedError；ToolCoordinator meta.error_code
- [x] ### Task 7: 切默认（两处置空）+ D6 过期文本同步（阶段 ③ · D1） — 构造器/set_execution_policy 默认空 callback；D6 四处文本同步
- [x] ### Task 8: 静态守卫（阶段 ④ 前置） — `scripts/check-no-auto-approve.sh` rc=0 + 测试内嵌守卫 PASS
- [x] ### Task 9: 全量回归 + examples + 真 LLM 面登记 + 回滚演练（阶段 ④） — ctest 398/398 PASS；examples 登记；realllm 4/14 pass 10/14 environment_blocked；ablation/rollback drill 证据落盘
