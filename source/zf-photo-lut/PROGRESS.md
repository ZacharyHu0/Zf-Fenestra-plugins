# PROGRESS — zf-photo-lut

- [x] V8.8.6 r5 核心迁移为 Fenestra v1.0 `native v4` EL1 模块（`--simd-source` 分离 NEON）。
- [x] 状态页迁至 `0x48100A00` / `0x48100C00`，绕开 `30-menus` 与 Fenestra Core `0x40338ee8`。
- [x] `fenestra_native_entry()` 内 Phase-A 同步提交 36/36 条 `camera.nor.redirect/v1` 补丁。
- [x] 简体中文字库全覆盖静态门禁通过（0 缺字）。
- [x] WSL `zf-qemu` 三启动冷/热/禁用兼容性回归通过（`plugin_ready=1`, `0` 异常）。
