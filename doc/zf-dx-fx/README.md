# zf-dx-fx v2（2027-01-02）— 功能与使用说明

**卡文件**：`dxfx.wlm`（10,391 B，SHA-256 `3ca54e1f81ed3395b370a0abed05fa876d43151e88508e3cc580c74a43502410`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-dx-fx/dxfx.wlm`](../../dist/zf-dx-fx/dxfx.wlm) → 复制到卡上 `A:\FENESTRA\dxfx.wlm`（不要改名）  
**状态**：**v2 候选，真机未验证**。离线构建、主机单测、包校验 PASS。  
**v1 真机反馈（2026-12-31 → 2027-01-02 用户报告）**：装真 DX 镜头并启用 v1 后，菜单可选择 FX、菜单和实时预览图标都显示 FX，但**实时预览实际仍是 DX 范围**。v1 结论（只改豁免属性 `0x04002b13` 即可）因此作废；v1 成品已被本 v2 替换。

## 这是什么

把 Z8 `z8-extended` 的 `modules/dx-fx` 功能（**FX Area with DX Lens**：装 DX 镜头时仍允许 FX 画幅）移植为 **Fenestra v1.0 Zf C3.01** 的 native v4 `.wlm` 插件。

## v1 → v2 改了什么

v1 只把 DX 豁免属性 `0x04002b13` 的 cell 写成 1；真机上这层只影响菜单/图标/PTP/部分校验，**没有改变实际取景/有效区域**。v2 增加：

1. **豁免预置**：Enable=On 时无条件持续保持 `0x04002b13` cell = 1（不再等 `attr!=0` 才写，避免镜头插上瞬间相机先按豁免=0 缓存 DX 状态）；关闭时若仍装 DX 镜头则恢复 0。
2. **有效成像区域 `0x1f24` 覆写**：Zf 的有效区域属性 `0x1f24`（descriptor cell `0xa03e5c248`）由模式键 `0x1f8c`（0=照片，1=视频）与几何表 `0x4102c31c` 定义：
   - 照片：0 = FX 3:2（6048×4032），1 = DX 3:2（3984×2656）
   - 视频：4 = FX 16:9（6048×3400），5 = DX 16:9（3984×2240）
   Enable=On 且 `attr!=0`（DX 镜头）时，若 `0x1f24` 仍是当前模式的 DX 值（照片 1 / 视频 5），先尝试原厂 setter `0x410a205c` 写入 FX 值（0 / 4）并回读，失败则直接写 descriptor cell；关闭时恢复到 DX 值（照片 1 / 视频 5）。
3. **诊断行扩展**：`Status` 现在显示 `attr= ex= m= a= p= v=`（`m` = 模式 `0x1f8c`，`a` = 有效区域 `0x1f24`）；`Diagnostics` 显示 `fix= afix= rs= err=0x....`（`afix` = 有效区域修正计数）。

## 已知边界（重要）

- 本版**仍不是** Z8 的 9 站点代码 hook；v2 的假设是：`0x1f24` 是实时预览/显示几何读取的有效区域，覆写它并触发原厂 setter 通知即可让预览回到 FX。**该假设未真机验证**。
- 若真机上 Enable On 后 `Status` 的 `a=` 变成 FX 值（照片 0 / 视频 4）但预览仍 DX，说明强制点在更下游（传感器读出/前端路径）或需要 Z8 式站点 hook，需要下一版再做代码 patch/hook。
- 不写照片/视频菜单选择键 `0x07000500` / `0x07000f00`；用户仍需在相机影像区域菜单里选 FX。
- `0x04002b13` 是全局属性标志，PTP 能力/数据路径与 CaptureStateControlService 校验也会读到；仍存在 v1 已披露的全局标志偏离（置 1 可能影响这些路径）。
- 未连接相机、未刷写固件；v2 未跑 QEMU/Unicorn，也未真机验证。

## 本文件夹文档

| 文件 | 内容 |
| --- | --- |
| `README.md` | 本文件：功能、v1→v2 改动、边界 |
| [`RUNBOOK.md`](RUNBOOK.md) | 上机步骤（含 v2 的 `m=`/`a=`/`afix=` 回填）、判定标准、错误码 |
| [`01-port-report.md`](01-port-report.md) | 移植报告：v1 静态证据链 + §7 v2 真机反馈与修正 |

## 文件位置

- 成品：[`dist/zf-dx-fx/`](../../dist/zf-dx-fx/)（`dxfx.wlm`、`VERSION.txt`、`SHA256SUMS.txt`）
- 源码/构建/证据：[`source/zf-dx-fx/`](../../source/zf-dx-fx/README.md)

## 安全与回滚

- 默认 Enable=Off；Enable=On 时持续写入豁免 cell 与有效区域 cell（仅在 DX 镜头 + 仍为 DX 值时）。
- 回滚：关机 → 取卡 → 删除 `A:\FENESTRA\dxfx.wlm`（可同时删 `DXFX.CFG`）→ 重启；RAM 内被覆写的 cell 随关机复位，原厂行为恢复。
- 本插件不刷固件、不写内部 NVM；仅作为 Fenestra v1.0 卡上插件加载。
