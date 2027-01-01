# v12 test-on QEMU 证据（最终构建，移除 Wave2/Core2 后）

- 测试构建：tmp/zf-ai-af-build-20270101/v12-l4on/zf-ai-af.wlm，117,443 B，SHA-256 927319c2f09031a5de022e5857524ad2c48c22dfed95f9aa12438b46e6586be3。
- 测试补丁 l4on-testforce.patch：仅在 UI 任务 tick==50 调用 zf_bridge_set_l4_writeback(1)（与点击 L4 行同一函数）；其余代码与交付生产构建一致；不进入交付件；卡上无 Wave2 测试模块。
- 结果：diag v5 installed=1/enabled=1；b1_gate_calls=1595，depth_grid_b1_ok=1595，last_slot=3；policy_calls=0；gyro=0 l4_focus=0 manual_yield=0 coast_refresh=0；subject_db_valid=1 manual_override_mirror=0；b1_feature_mask=0x0000000f wave2_bit=0；l4_requested=1 installed=1 active=1 last_error=0 gate_calls=890 hook_calls=890 sync_hits=0 eye_floor_hits=0；serial exception=0/abort=0，qemu fault=0；L4 头快照 frame_id=4377 pri_valid=1 sec_valid=1。
- 边界：本测试运行 L4 头快照 pri_valid/sec_valid=1，但 l4_sync_hits=0（没有满足帧号/标志条件的 B1 同步 mbox 写入）；l4_gate_calls == l4_hook_calls 证明 gate 每次进入同步入口且无 fault。QEMU 不等于真机 AF 语义。
