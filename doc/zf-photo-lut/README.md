# zf-photo-lut (`zflut.wlm`) — Nikon Zf C3.01 机内 3D LUT + 柔光/HDF + 颗粒 + 流光

将 **ZFLUT V8.8.6** 完整移植为 **Fenestra v1.0 (`native v4`, EL1 常驻)** 纯 SD 卡插件 `zflut.wlm`（`0` 字节刷写 NOR，`0` 固件补丁载荷）。

## 核心功能

- **机内 3D LUT（最多 32 个槽位）**：自动扫描 SD 卡 `LUT/` 下 `.cube` / `.cub` / `.z8c` LUT，支持 `0%–100%` 强度、长按 `Fn` 原图 A/B 对比、OSD 状态浮条与 `READONLY=1` 只读保护。
- **4 种渲染模式（`LV_MODE`）**：`Mode 0`（双硬件直出）/ `Mode 1`（真 3D 实时取景 + 真 3D 成片，NEON 加速）/ `Mode 2`（仅成片真 3D）/ `Mode 3`（硬件取景 + 真 3D 成片）。
- **胶片光学与影调管线**：10 档柔光/HDF、7 档仿真胶片颗粒、9 档随机漏光（真 3D 下 5 档）、内置底图预设（Standard / Neutral / Flat）+ 影调微调 + 全模式统一 `POST_GAMMA`（`0.75..1.25`）。
- **原生菜单与互锁**：保留照片拍摄菜单顶部 4 行与 `i` 菜单重定向；激活彩色 3D LUT 时自动锁定原厂优化校准（含云创）；真 3D 下柔光/颗粒互斥、包围曝光变灰锁定，内置**自适应 6 档连拍快门护栏**（Release-Control SW2 抑制）。
- **Phase-A 同步挂钩**：在 `fenestra_native_entry()` 内完成 4 KiB RWX 蹦床页 `0x48100000` 映射与全部 `36/36` 条 4 B `camera.nor.redirect/v1` 原子补丁（与 Fenestra Core 零冲突，绕开 `0x40338ee8`）。

## 互斥提示（重要）

- **禁止**与 `zf-filmsim-hdf.wlm` 同时启用（双方均处理静止图管线，共存会造成双重处理）。
- 需要 **exFAT** SD 卡。

## 安装与回滚

1. 复制 `dist/zf-photo-lut/zflut.wlm` 到卡上 `A:\FENESTRA\zflut.wlm`（文件名决定模块 ID，请勿改名）。
2. 准备 `A:\LUT\` 下的 `.cube` / `.cub` / `.z8c` 文件。
3. 开机在 `Setup → WonderLantern → 3D LUT 色彩模拟` 查看状态（正常显示 `正常 36/36`）。
4. 回滚：关机 → 重命名为 `zflut.wlm.disabled` → 重启即 100% 恢复原厂。
