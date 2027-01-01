# v12 生产构建 QEMU 证据（默认 L4 Off，最终构建）

- 生产构建：tmp/zf-ai-af-build-20270101/v12/zf-ai-af.wlm，117,411 B，SHA-256 4433a2707dd2e6fd2c5892d1cf0764612a890a6d86df12cb28e1dd2b3aab2165。
- 卡内容仅 zf-ai-af.wlm（无 Wave2 测试模块）；AFOPT0.CFG 仍含旧配置格式字段 master_on=1/preset=1/wave2_on=1（测试旧配置兼容读取），运行期忽略并清 WAVE2_MBOX。
- 结果：diag v5 installed=1/enabled=1；b1_gate_calls=1689，depth_grid_b1_ok=1689，last_slot=2；policy_calls=0；gyro=0 l4_focus=0 manual_yield=0 coast_refresh=0；subject_db_valid=1 manual_override_mirror=0；b1_feature_mask=0x0000000f wave2_bit=0；l4_requested=0 installed=0 active=0 last_error=-1 gate_calls=0 hook_calls=0 sync_hits=0 eye_floor_hits=0；serial exception=0/abort=0，qemu fault=0；L4 头快照 frame_id=4359 pri_valid=0 sec_valid=0。
- 说明：Off 下 L4 不安装、不写回；默认路径与 v10/v11 一致（不含 Wave2/Core2）；QEMU 仅证明安装/计数/无 fault，不等同真机行为。
