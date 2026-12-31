# **zf-dx-fx v1（2026-12-31）** — C:\Users\Hao\Documents\ChatGPT\nikon firmware\plugin\zf-dx-fx\deliverables\zf-dx-fx-v1-20261231

**卡文件**：`card\dxfx.wlm`（8,387 B，SHA-256 `2930d81b7d3a8e42f76d0654791fbf177b894506e37b08068cb80d3b4cc0ab4f`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
**状态**：离线构建 + 主机单测 + 包校验 PASS；**真机未验证**（`physical_qualified=false`）。默认 **Enable = Off**，不改任何设置/属性，直到在插件页手动打开。

## 这是什么

把 Z8 `z8-extended` 的 `modules/dx-fx` 功能（**FX Area with DX Lens**：装 DX 镜头时仍允许 FX 画幅）移植为 **Fenestra v1.0 Zf C3.01** 的 native v4 `.wlm` 插件：

- 插件页：`FX Area with DX Lens`（`Enable` 开关 + `Status` + `Diagnostics`）
- 机制（详见 `docs/01-port-report.md`）：
  - Zf 原厂属性对 `0x04002b0c`（DX lens attribute）/ `0x04002b13`（FX-area exemption flag），与 Z8 `dx-fx` 依赖的 `0x4002D0C`/`0x4002D13` 同构；
  - Enable=On 且检测到 DX 镜头（attr!=0）时，把 exemption 的 u32 value cell（`0xa03e5cfa8`）从 0 写为 1（getter 回读确认），让原厂 guards 不再按 DX 强制；
  - Enable=Off 时在 DX 镜头仍存在的情况下把 exemption cell 从 1 恢复为 0；
  - 无 DX 镜头（attr=0）时完全不写任何设置/属性；**不写照片/视频画幅设置**（不自动切换画幅）。
- 设置持久化：`A:\FENESTRA\DXFX.CFG`（32 B，magic `DXFX`，version 1，CRC32，自动生成）
- 安全闸：加载时校验 Fenestra target identity、`0x410a1d54` 16 B 原像、属性 descriptor 表项/type/cell 地址；不符则拒绝加载（`FX_INTEGRITY`）。

## 没有包含的功能 / 已知边界

- **不写画幅键**（与上游"保留你的选择"语义一致）：Enable=On 只解除 DX 限制；若相机此前已把画幅强制成 DX，需要用户进相机菜单手动选 FX。与旧 v0.x 插件（持续写 `0x07000500=0`）不同。
- 本版不实现 Z8 的 9 个代码站点 hook；Zf 上是**全局属性标志覆写**：`0x04002b13` 同时被 PTP 能力/数据路径与 CaptureStateControlService 校验读取，置 1 会让这些路径也看到 exempt=1（[推断] 可能带来这些路径的行为变化，未真机验证）。这是与 Z8 定向 hook 的已知偏离。
- 真机是否足够稳定（相机是否回写 cell、是否缓存 guard 结果、菜单是否立即刷新）**未验证**；若失败下一版需改为读取入口 hook / 代码 patch。
- 未验证 FTZ + F 口 DX 镜头、EXIF/取景框 DX 标识、菜单灰显刷新时机。
- 未连接相机、未刷写固件；未跑 QEMU/Unicorn。

## 文件清单

| 文件 | 用途 |
| --- | --- |
| `card/dxfx.wlm` | **唯一必须上卡的文件**，复制为 `A:\FENESTRA\dxfx.wlm` |
| `RUNBOOK.md` | 上机操作、判定标准、需要回填的结果 |
| `VERSION.txt` | 版本、卡文件名、绝对路径、哈希、状态 |
| `SHA256SUMS.txt` | 本包全部文件校验 |
| `docs/01-port-report.md` | 移植报告（证据链、机制、偏离、风险、离线验证） |
| `source/` | 可复跑源码（`src/`、`tools/`）与上游 GPL-3.0 文本 |
| `evidence/` | 构建收据、包校验、Zf EG 证据、主机单测日志 |

## 安全与回滚

- 默认 Enable=Off；Enable=On 只在检测到 DX 镜头时覆写 exemption 属性 cell。
- 回滚：关机 → 取卡 → 删除 `A:\FENESTRA\dxfx.wlm`（可同时删 `DXFX.CFG`）→ 重启；RAM 内被覆写的 cell 随关机复位，原厂行为恢复。
- 本插件不刷固件、不写内部 NVM；仅作为 Fenestra v1.0 卡上插件加载。
