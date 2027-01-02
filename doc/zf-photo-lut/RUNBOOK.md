# zf-photo-lut (`zflut.wlm`) 上机验证 RUNBOOK

## 前置条件

1. 纯原厂 Nikon Zf **C3.01** + Fenestra v1.0 (`v1.0.0-zf-c301`)，卡格式 **exFAT**。
2. 确认**未启用** `zf-filmsim-hdf.wlm`（改名为 `.disabled` 或移除）。
3. 复制 `dist/zf-photo-lut/zflut.wlm` 至 `A:\FENESTRA\zflut.wlm`，并在 `A:\LUT\` 放入至少 1 个测试 `.cube` 文件。

## 检查项

1. **冷启动 & 状态页**：进入 `Setup → WonderLantern → 3D LUT 色彩模拟`，核对版本 `V8.8.6-r6 (FEN)`、连接状态 `正常 36/36`、菜单入口 `照片拍摄菜单 + i 菜单`。
2. **照片拍摄菜单 & 选择器**：菜单顶部出现 4 行 ZFLUT 项，可切换 LUT 与调整强度。
3. **Mode 0 / Mode 1 拍摄验证**：各拍 1 张检查 JPEG 色彩、柔光/颗粒/漏光叠加与即时回放。
4. **互锁验证**：真 3D 模式下柔光/HDF 与颗粒互斥、包围曝光灰锁、连拍受 6 档护栏限速/锁单拍；视频/黑白模式自动旁路解锁优化校准。
5. **回滚验证**：重命名 `zflut.wlm` → `zflut.wlm.disabled` 重启，相机恢复纯原厂行为。
