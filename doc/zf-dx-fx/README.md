# zf-dx-fx v1（2026-12-31）— 功能与使用说明

**卡文件**：`dxfx.wlm`（8,387 B，SHA-256 `2930d81b7d3a8e42f76d0654791fbf177b894506e37b08068cb80d3b4cc0ab4f`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-dx-fx/dxfx.wlm`](../../dist/zf-dx-fx/dxfx.wlm) → 复制到卡上 `A:\FENESTRA\dxfx.wlm`（不要改名）  
**状态**：离线构建 + 主机单测 + 包校验 PASS；**真机未验证**（`physical_qualified=false`）。默认 **Enable = Off**，不改任何设置/属性，直到在插件页手动打开。

## 这是什么

把 Z8 `z8-extended` 的 `modules/dx-fx` 功能（**FX Area with DX Lens**：装 DX 镜头时仍允许 FX 画幅）移植为 **Fenestra v1.0 Zf C3.01** 的 native v4 `.wlm` 插件：

- 插件页：`FX Area with DX Lens`（`Enable` 开关 + `Status` + `Diagnostics`）
- 机制：
  - Zf 原厂属性对 `0x04002b0c`（DX lens attribute）/ `0x04002b13`（FX-area exemption flag），与 Z8 `dx-fx` 依赖的 `0x4002D0C`/`0x4002D13` 同构；
  - Enable=On 且检测到 DX 镜头（attr!=0）时，把 exemption 的 u32 value cell（`0xa03e5cfa8`）从 0 写为 1（getter 回读确认），让原厂 guards 不再按 DX 强制；
  - Enable=Off 时在 DX 镜头仍存在的情况下把 exemption cell 从 1 恢复为 0；
  - 无 DX 镜头（attr=0）时完全不写任何设置/属性；**不写照片/视频画幅设置**（不自动切换画幅）。
- 设置持久化：`A:\FENESTRA\DXFX.CFG`（32 B，magic `DXFX`，version 1，CRC32，自动生成）
- 安全闸：加载时校验 Fenestra target identity、`0x410a1d54` 16 B 原像、属性 descriptor 表项/type/cell 地址；不符则拒绝加载（`FX_INTEGRITY`）。

## 本文件夹文档

| 文件 | 内容 |
| --- | --- |
| `README.md` | 本文件：功能、机制、边界、文件位置 |
| [`RUNBOOK.md`](RUNBOOK.md) | **上机步骤**、判定标准、需要回填的结果、错误码 |
| [`01-port-report.md`](01-port-report.md) | 移植报告：Z8/Zf 证据链、与上游偏离、残余风险、离线验证收据 |

截图、示意图等图片资料放在 `doc/zf-dx-fx/images/`（如有会在此补充）。

## 已知边界

- **不写画幅键**：Enable=On 只解除 DX 限制；若相机此前已把画幅强制成 DX，需要用户进相机菜单手动选 FX。与旧 v0.x 插件（持续写 `0x07000500=0`）不同。
- 本版不实现 Z8 的 9 个代码站点 hook；Zf 上是**全局属性标志覆写**：`0x04002b13` 同时被 PTP 能力/数据路径与 CaptureStateControlService 校验读取，置 1 会让这些路径也看到 exempt=1（[推断] 可能带来这些路径的行为变化，未真机验证）。这是与 Z8 定向 hook 的已知偏离。
- 真机是否足够稳定（相机是否回写 cell、是否缓存 guard 结果、菜单是否立即刷新）**未验证**；失败模式与后备路线见 `RUNBOOK.md`。
- 未验证 FTZ + F 口 DX 镜头、EXIF/取景框 DX 标识、菜单灰显刷新时机。
- 未连接相机、未刷写固件；未跑 QEMU/Unicorn。

## 文件位置

- 成品：[`dist/zf-dx-fx/`](../../dist/zf-dx-fx/)（`dxfx.wlm`、`VERSION.txt`、`SHA256SUMS.txt`）
- 源码/构建/证据：[`source/zf-dx-fx/`](../../source/zf-dx-fx/README.md)

## 安全与回滚

- 默认 Enable=Off；Enable=On 只在检测到 DX 镜头时覆写 exemption 属性 cell。
- 回滚：关机 → 取卡 → 删除 `A:\FENESTRA\dxfx.wlm`（可同时删 `DXFX.CFG`）→ 重启；RAM 内被覆写的 cell 随关机复位，原厂行为恢复。
- 本插件不刷固件、不写内部 NVM；仅作为 Fenestra v1.0 卡上插件加载。
