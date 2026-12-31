# zf-mf-conf v1（2027-01-01，lite）— 功能与使用说明

**卡文件**：`zf-mf-conf.wlm`（14,180 B，SHA-256 `40753807e8118d83fb82688a2233f8825f3c6511dded1aff2cf9685758bef841`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-mf-conf/zf-mf-conf.wlm`](../../dist/zf-mf-conf/zf-mf-conf.wlm) → 复制到卡 `A:\FENESTRA\zf-mf-conf.wlm`（不要改名；模块 id `zf-mf-conf` 由文件名派生）  
**状态**：**已实测可用**（2027-01-01 用户确认；Status 行：AF 镜头 `Pass-through`，MF 镜头 `Active`）；Fenestra v1.0 Zf 全系统 QEMU 验证通过（exFAT 卡路径）。

> **用户确认（2027-01-01）**：测试状态为**已实测可用**；选择启用插件后，在 `Status` 行，**AF 镜头显示 `Pass-through`，MF 镜头显示 `Active`**。
>
> **用户实机反馈（2027-01-01）**：停用再启用 zf-mf-conf，确认无需重启；再次启用仍生效。

## 它做什么

- 面向 **非 CPU（dummy / 无电子触点）镜头的手动对焦确认**：在 WonderLantern 模块页用 `non-CPU MF detect` 开关启用/关闭，页面标题为 **`MF confirm for non-CPU lens`**，包含 `Status` / `Debug`（`G:xxxx T:xxxx M:xxxx`）/ `Inputs`（`L:xx M:xx D:xx A:xx`）行。
- **兼容 photo shooting menu 中原厂自带的 MF subject detection 功能**：该功能可设置为 **all / large / small / off**。两者配合可以**自动抓取对焦目标**，并根据**对焦框颜色**和**左下角的对焦提示**，高效地手动合焦。

## 命名与卡格式（2027-01-01 改名）

- 卡文件名 / 相机 WonderLantern 菜单名 / 模块 id 统一为 **`zf-mf-conf.wlm` / `zf-mf-conf`**；设置菜单页标题为 **`MF confirm for non-CPU lens`**。
- **卡必须为 exFAT。** `zf-mf-conf` 为 10 字符，超过 Fenestra v1.0 的 FAT32 `<= 8` 短名规则（FAT32 会把长名改写成带 `~` 的 SFN，带 `~` 的 `.wlm` 会被跳过）；exFAT 长文件名不受影响。
- **不要与旧 `mf-conf.wlm`（旧 v1.0 克隆版）、`mf-confirm-zf.wlm`（旧 v0.x）或 `mf-lite.wlm`（改名前 lite 包）混装**：它们改同一组 4 个原厂代码站点。

## 实现（v1.0 lite，替代 54,416 B 克隆 companion）

旧 v1.0 适配版 `mf-conf.wlm` 为 66,242 B（含 5 个原厂函数克隆 20,572 B + 161 veneer 2,576 B + 对齐空洞 29,450 B）。本版仅 **14,180 B**（约 1/4.7），**0 个克隆函数**：

- `camera.nor.redirect/v1` 原子批 4 个 4 B 站点（DDR 原地、精确字节）：
  - `0x40e10c8c`: `0x3500032a` → `0x15cfbd9d`（`b 0x48200300`，threshold）
  - `0x40db1da0`: `0x9400fd94` → `0x95d13918`（`bl 0x48200200`，helper）
  - `0x40db1da8`: `0x9400fd92` → `0x95d13916`（`bl 0x48200200`）
  - `0x40db20d0`: `0x9400fcc8` → `0x95d1384c`（`bl 0x48200200`）
- helper 248 B + threshold 64 B 放在自有 `core.memory` 页（8191 B 分配、4 KiB 对齐），经 `rtos.mappings` 映射到空闲 VA `0x48200000`；状态在独立 96 B `core.memory` 缓冲，运行期写入 cave+0x100；不碰 stock 可写零区。
- 生产构建不写卡（trace 关闭）。

## 验证

- 离线校验（29 项全 PASS）：[`source/zf-mf-conf/evidence/rename-20270101/verify-mf-conf.json`](../../source/zf-mf-conf/evidence/rename-20270101/verify-mf-conf.json)。
- QEMU 改名冒烟：[`source/zf-mf-conf/evidence/rename-20270101/qemu-ui-rename-smoke.json`](../../source/zf-mf-conf/evidence/rename-20270101/qemu-ui-rename-smoke.json)（4 站点补丁字正确、状态 enabled=1/error=0、gate_calls=1127；WonderLantern 列表显示 `zf-mf-conf`、页面标题 `MF confirm for non-CPU lens` 完整显示）。
- 更早完整 QEMU 深度验证（断点流 threshold/helper 往返、开关 Off/On 两向、45 s 探针 gate_calls=1504）：[`source/zf-mf-conf/evidence/lite-v1-20270101/`](../../source/zf-mf-conf/evidence/lite-v1-20270101/)。
- 用户真机反馈记录：[`source/zf-mf-conf/evidence/rename-20270101/USER_DEVICE_FEEDBACK.md`](../../source/zf-mf-conf/evidence/rename-20270101/USER_DEVICE_FEEDBACK.md)（含 2027-01-01 实机反馈：停用再启用 zf-mf-conf，确认无需重启；再次启用仍生效）。

![WonderLantern 列表显示 zf-mf-conf](images/ui-wonderlantern-zf-mf-conf.png)
![模块页标题 MF confirm for non-CPU lens](images/ui-page-mf-confirm-for-non-cpu-lens.png)

## 已知边界

- 已实测可用（2027-01-01 用户确认）；QEMU 只验证过 exFAT 路径（卡必须 exFAT）。
- 正常停止模块时 4 个 `camera.nor.redirect` span 的 RESTORE 未在 QEMU 驱动验证（推断平台 detach→restore；重启即恢复原厂字节）。
- 长时间录像/回放/USB 不在此轮收据内。

## 文档与源码

| 文件 | 内容 |
| --- | --- |
| [`RUNBOOK.md`](RUNBOOK.md) | 上机步骤、需回填结果、判定标准、回滚 |
| [`01-port-report.md`](01-port-report.md) | v1.0 lite 重设计报告：证据链、站点表、QEMU 收据、边界 |
| [`../../source/zf-mf-conf/README.md`](../../source/zf-mf-conf/README.md) | 源码目录、构建与校验命令 |
| [`../../source/zf-mf-conf/PROGRESS.md`](../../source/zf-mf-conf/PROGRESS.md) | 进度与状态 |

## 回滚

关机 → 取卡 → 删除或改名 `A:\FENESTRA\zf-mf-conf.wlm`（exFAT 可改名 `zf-mf-conf.wlm.disabled`）→ 重启。本插件只改运行期 RAM，不刷固件、不写 NVM/卡。
