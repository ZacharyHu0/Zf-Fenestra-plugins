# zf-mf-conf — PROGRESS

## 状态

Fenestra v1.0 Zf C3.01 插件，**v1.0 lite** 实现（无 54,416 B 克隆 companion）；QEMU 通过，功能行为经用户 2027-01-01 真机实测正常（改名前 `mf-lite.wlm` 构建）。已替换 GitHub 仓库原 `zf-mf-confirm`。

## 当前迭代

2027-01-01 · **zf-mf-conf v1（lite + 改名版）** · [`dist/zf-mf-conf/zf-mf-conf.wlm`](../../dist/zf-mf-conf/zf-mf-conf.wlm)（14,180 B，SHA-256 `40753807e8118d83fb82688a2233f8825f3c6511dded1aff2cf9685758bef841`，id `zf-mf-conf`，页面标题 `MF confirm for non-CPU lens`，required `0x3b0000`）。

## 已完成

- 用 Fenestra v1.0 的 `camera.nor.redirect/v1`（4×4 B 站点原子批）+ `rtos.mappings` 自有页映射（cave VA `0x48200000`）替代 54,416 B 克隆 companion；包大小从 66,242 B 降至 14,180 B（约 1/4.7），0 个克隆函数。
- QEMU（v1.0 Zf 全系统）：4 站点字正确、cave 槽/helper/threshold 正确、状态初始化、`gate_calls=1504/45s`；断点流 threshold `0x48200300`→`0x40e10cf0`、helper `0x48200200`→`0x40db20d4`；模块页开关 Off/On 两条 `FX_MEMORY_WRITE` 路径实测。
- 改名：卡文件名/模块 id/相机 WonderLantern 菜单名统一 `zf-mf-conf.wlm` / `zf-mf-conf`；页面标题 `MF confirm for non-CPU lens`；改名版 QEMU 冒烟通过（列表显示 `zf-mf-conf`，标题完整，`gate_calls=1127`）。
- 离线校验 `verify_mf_lite_v1.py` 29 项全 PASS。
- 用户真机反馈（2027-01-01，改名前 `mf-lite.wlm`）：实测一切正常；启用后 `Status` 行 AF 镜头 `Pass-through`、MF 镜头 `Active`。
- 兼容说明（用户提供，写入 README）：兼容 photo shooting menu 原厂 MF subject detection（all / large / small / off）；两者配合可自动抓取对焦目标，并根据对焦框颜色和左下角对焦提示高效手动合焦。
- 仓库替换：删除旧 `dist/doc/source/zf-mf-confirm`（含旧 54,416 B 克隆 blob），新增 `dist/doc/source/zf-mf-conf`；根 README 行与成品详情更新。

## 未完成

- 改名版 `zf-mf-conf.wlm` 尚未单独上机复测（逻辑与真机通过的 `mf-lite.wlm` 相同，只差 id/文件名/页面标题）。
- 正常停止模块时 4 个 span 的 RESTORE 未在 QEMU 驱动验证（推断平台 detach→restore；重启即恢复原厂字节）。
- 长时间录像/回放/USB 稳定性未在此轮收据内。

## 下一步

1. 按 [`doc/zf-mf-conf/RUNBOOK.md`](../../doc/zf-mf-conf/RUNBOOK.md) 在 exFAT 卡复测改名版（注意移出旧 `mf-conf*`/`mf-lite*`）。
2. 确认原厂 MF subject detection 的 all/large/small/off 配合无异常。

## 上机状态

- 功能逻辑：**用户 2027-01-01 真机反馈正常**（对应构建 `mf-lite.wlm`，14,172 B，sha256 `dcbf8e95…`；Status：AF 镜头 `Pass-through`，MF 镜头 `Active`）。
- 当前改名版 `zf-mf-conf.wlm`：仅 QEMU 验证通过，待真机复测。
