# zf-filmsim-hdf v12（2027-01-01）— 功能与使用说明

**卡文件**：`zf-filmsim-hdf.wlm`（186,316 B，SHA-256 `bc7741ca41f60a07a7bdf8019a18038060e456ae04531ffbecc1684d876e070c`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[\`../../dist/zf-filmsim-hdf/zf-filmsim-hdf.wlm\`](../../dist/zf-filmsim-hdf/zf-filmsim-hdf.wlm) → 复制到卡上 `A:\FENESTRA\zf-filmsim-hdf.wlm`（**不要改名**；模块 id 由文件名派生）  
**模块 id / 相机模块列表名称 / 菜单根标题**：`zf-filmsim-hdf`（14 字符，≤15）  
**状态**：**2027-01-01 真机确认可用**（用户回报“实测没有问题”：预览与主图颗粒/观感一致；回报 Diagnostics `in80 m20 app7 pv3 e0 ne…`，屏幕末尾截断）。离线 `validate_package` + 主机测试 PASS；详见 [06-v12-preview-at-main-gate.md](06-v12-preview-at-main-gate.md) §6 与 [evidence/hardware-test-v12-20270101.json](../../source/zf-filmsim-hdf/evidence/hardware-test-v12-20270101.json)。

## 已知限制（用户真机回报）

- **拍摄后需要额外时间处理图像，处理期间无法打开图库。** 与 v12 在主图门同步做三次面积平均缩放（约 146M 字节标量读取）并写三预览/清 cache 的设计一致（推断，未插桩计时）。
- **连拍速度较快时可能漏处理部分图像，导致隔若干张才被应用效果。** 与 `g_busy`、每快门单个 `g_pv_pending` 令牌及连续快门覆盖快照等路径一致（推断，未插桩证实）；被跳过的帧保持 stock 未处理，随后帧恢复处理。用户回报的 Diagnostics `in80 m20 app7 pv3 e0 ne…` 按每次快门 M=2 折算约 10 次快门、App=7，与“隔若干张应用一次”吻合（推断）。
- 单张/慢速拍摄正常使用；快连拍前请知情上述限制。

## 这是什么

把 Z8 项目 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/filmsim-hdf` 核心功能适配为 Nikon Zf C3.01 / Fenestra v1.0 原生 EL1 v4 插件：

- **Stage 1 光学 HDF**：Standard / Black Mist / White Mist 三种风格，级别 Off / Weak / Medium / Strong。
- **Stage 2 Nikon Zf 18 级胶片颗粒**：强度 1–6 × 大小 Small / Medium / Large，模糊模式 Zf Exact（0）与 Sharp（1）；顺序固定 HDF → Grain；主图仍按 full-res Zf Exact 权重应用（算法/强度未改）。
- **作用面**：主静止 JPEG 的 develop 后、编码前 NV16（YCbCr 4:2:2）双平面；三张嵌入预览（`S+0x20` 640×424 MPF[1]、`S+0x48` 1620×1080 MPF[2]、`S+0x70` 160×120 IFD1）由**处理后的主图面积平均下采样**生成（v12），不再单独对预览跑 HDF/Grain。视频 / RAW 传感器数据不处理。
- **v12 预览流程**：
  1. 主图门 `process_image`（HDF + full-res Zf Exact Grain）成功后，立即校验三个预览描述符/平面/重叠（v8 全量校验），用纯整数 `filmhdf_resample_nv16` 把处理后的主图 NV16 Y/CbCr 平面面积平均缩小写入 640×424、1620×1080 与 160×120（stock 缩略图布局：内容 160×106 位于 y=7，上下各 7 行 Y=0/CbCr=128 中性条），清 cache 并记重复守卫，写 `PV=3, E=0`。
  2. 预览门校验后：重复守卫命中（S 指针+六 dma+设置签名+每平面 4×4 采样指纹与主图门写入一致）→ 直接返回，由原预览动作编码已写好的缓冲。
  3. 守卫未命中 → 校验主图快照（描述符字段逐项相等、spans、CPU alias 可读映射、8×8 Y/C 采样指纹）后从快照重缩放写入三预览。
  4. 快照缺失/过期且 `frame+0x600→+0x30` 可读、`job+0x18==0`（主图动作尚未提交）时，预览门补做主图一次；之后主图门按“描述符字段+指纹与快照相等”识别已处理并跳过，防重复套用 HDF/Grain。主图门先前失败尝试记录处理前指纹，补做路径发现缓冲已改动时拒绝（E66）。
- **钩子**：58 个 RAM 函数指针槽（51 个既有槽 + 7 个 `0x40e74e84` 预览互补槽），Enable=Off 且未安装时不占槽；Enable=On 后裸 CAS 安装（无槽 cache 维护，`civac`=0）。
- **菜单（9 行）**：Enable / Optical HDF / HDF Style / Film Grain / Grain Size / Grain Blur / Diagnostics / Hooks & Maps / Slot scan。Diagnostics `In# M# App# PV# E# NEON|Scalar`；Hooks `main 20/20 act 58/58 map D|C`；Slot scan `rd 58/58 wr 58/58 mt 58/58`；行 >30 字符显示 `ovf`。
- **诊断组合（v12）**：`PV3 E0` 正常；`PV3 E≠0`=主图门已写入三预览但预览门复核/刷新失败（保留 PV=3，只更新 E）；`PV0 E≠0`=未写任何预览字节（回退 stock）。错误码见 [RUNBOOK.md](RUNBOOK.md) §3.2。
- **配置持久化**：`A:\FENESTRA\FILMHDF.CFG`（32 B，magic `FHD1`，Enable/HDF level/style/Grain intensity/size/blur）；可选颗粒 maps 覆盖 `A:\FENESTRA\ZF_GRAIN.BIN`（27,588 B ZFG1，自带确定性默认 maps）。
- **不刷固件、不写内部 NVM、不写相机属性**；只写卡内 `FILMHDF.CFG`（读可选 `ZF_GRAIN.BIN`）。

## 安装注意

- 安装前**移出卡内旧 `A:\FENESTRA\filmhdf.wlm`**（v8 旧卡文件）；用本仓库 `zf-filmsim-hdf.wlm` 覆盖旧 v9/v10/v11 同名文件，确保卡上只有一份；**不要改名**（模块 id 由文件名派生）。
- 设置文件 `FILMHDF.CFG` 名称未变，旧设置可沿用；`ZF_GRAIN.BIN` 可选覆盖同样沿用。
- 回滚：移出 `zf-filmsim-hdf.wlm` 即可回到 stock；或使用历史 v8 `filmhdf.wlm`（SHA-256 `65674672d362a43c7ec1c24862042584caf7c1d54b320873abc6d88e3d55c8aa`）——注意两者不要同时留在卡上。

## 真机与离线验证摘要

- **v12 真机（2027-01-01）**：用户回报“实测没有问题”；回报 Diagnostics `in80 m20 app7 pv3 e0 ne…`（截断）；已知限制见上。收据 [hardware-test-v12-20270101.json](../../source/zf-filmsim-hdf/evidence/hardware-test-v12-20270101.json)。
- **v11 失败记录（2027-01-01，已作废）**：上机读数 `pv0 E63`、缩略图无颗粒；样张 DSC_2315 主图强 HDF+颗粒而三预览 stock 平滑。收据 [hardware-test-v11-20270101.json](../../source/zf-filmsim-hdf/evidence/hardware-test-v11-20270101.json)、设计/取证 [06-v12-preview-at-main-gate.md](06-v12-preview-at-main-gate.md)。
- **v8 真机（2027-01-01，旧卡文件 `filmhdf.wlm`）**：3 张读数 `In24 M6 App3 PV3 E0 NEON`；DSC_2304–2306 嵌入预览与 HDF 主图一致，见 [02-v8-hardware-test.md](02-v8-hardware-test.md)。
- **Grain 定位**：DSC_2307/2308 文件核对主图已带颗粒（平坦区 Y 标准差约 3.6 vs Grain Off 约 1.0），v9 reduced-res 档位与 v10 预览仅 HDF 均被否决，见 [03-grain-preview-profile-fix.md](03-grain-preview-profile-fix.md)、[04-v10-preview-hdf-only.md](04-v10-preview-hdf-only.md)。
- **v12 离线验证**：`validate_package` PASS（image 286,744 B、4 段、7 重定位、entry_abi=2）；标量段零 FP/向量指令；NEON 起点 `0x18a9c`；`civac`=0；未定义符号 0；主机测试 `ALL HOST TESTS PASSED`（含 NV16 面积平均缩放/letterbox 单元测试）。证据目录：[../../source/zf-filmsim-hdf/evidence/](../../source/zf-filmsim-hdf/evidence/)。

## 本文件夹文档

| 文件 | 内容 |
| --- | --- |
| `README.md` | 本文件：功能、v12 预览流程、真机状态与已知限制、安装、文档索引 |
| [`RUNBOOK.md`](RUNBOOK.md) | 上机步骤、读数/错误码含义、回填项、判读标准、真机确认与已知限制 |
| [`01-port-report.md`](01-port-report.md) | 移植/设计总报告与版本历史（v1→v12） |
| [`02-v8-hardware-test.md`](02-v8-hardware-test.md) | v8 预览处理版上机测试（2027-01-01） |
| [`03-grain-preview-profile-fix.md`](03-grain-preview-profile-fix.md) | Grain 预览档位定位记录（v9 已作废） |
| [`04-v10-preview-hdf-only.md`](04-v10-preview-hdf-only.md) | v9 上机反馈与已否决的 v10 记录 |
| [`05-v11-preview-from-main.md`](05-v11-preview-from-main.md) | v11 预览从主图缩放设计（上机失败已作废） |
| [`06-v12-preview-at-main-gate.md`](06-v12-preview-at-main-gate.md) | v12 设计、v11 E63 取证、离线验证与真机确认 |

## 已知边界

- 仅适用于 Fenestra v1.0 Zf C3.01（`v1.0.0-zf-c301`，module identity `6891edd2…fe08`）；v0.x（link81）不兼容。
- 160×120 缩略图专用布局（160×106@y7 + 中性条）适用于 FX L 6048×4032 实测路径；其它尺寸/画幅按整幅缩放处理，未上机。
- 预览像素格式按 NV16 处理是描述符 ABI 推断；v8 真机 FX L 路径已验证可生成正确 JPEG。
- 主图门同步面积平均三预览带来拍后处理延迟；快连拍漏帧机制未插桩证实，尚无缓存/预计算优化。
- 管线在全部校验通过后若中途失败（E90）可能已写前面描述符不可回滚；E62 主图重叠检查为最佳努力。
- 未移植 CEVA-XM6 DSP、HDA1 异步池、Live View/EVF、Auto Image Review、RAW 预览、HIF10 HEIF、Per-PC 配方、LUT。
