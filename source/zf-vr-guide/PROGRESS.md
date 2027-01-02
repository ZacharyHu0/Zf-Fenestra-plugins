# zf-vr-guide — PROGRESS

> 本文件是插件线「Z6III C2.01 手持辅助原型（`z6iii-handheld-guide` / Fenestra `camera.stabilizer.guide`，PR [Z-Firmware-Analysis#12](https://github.com/Make-Z63-Great-Again/Z-Firmware-Analysis/pull/12)）→ Nikon Zf C3.01 Fenestra v1.0 native v4 插件 zf-vr-guide」的唯一进度入口。
> 移植报告：[../../doc/zf-vr-guide/01-port-report.md](../../doc/zf-vr-guide/01-port-report.md)；设置说明：[../../doc/zf-vr-guide/02-settings.md](../../doc/zf-vr-guide/02-settings.md)；上机执行：[../../doc/zf-vr-guide/RUNBOOK.md](../../doc/zf-vr-guide/RUNBOOK.md)。

## 状态

**v1.0.0（2027-01-02）离线构建 + 主机测试 + QEMU 冒烟通过；未上机验证（候选）**。
单文件 native v4 插件 `A:\FENESTRA\zf-vr-guide.wlm`（24,196 B，SHA-256 `6914d6de2f51dbb5816d2163d426cd5357a613c7aa8a09c65fe8ffb6e1a91c3a`），
在 `Fenestra › 外部模块 › VR Guide v1.0` 页提供 6 行（Guide / Steady pixel shift / Sport exposure as Normal / Slow drift filter / Save last burst record / Status）；
动态提交 7 或 9 个代码 span（`camera.nor.redirect/v1`），经 `0x40e7f8b0` 读写防抖芯片运行块，用 `camera.display.scene/v1` 画方框+圆点。

## 当前迭代

- **版本**：v1.0.0（2027-01-02）
- **模块 id / 卡文件名 / 菜单标题**：`zf-vr-guide` / `zf-vr-guide.wlm` / `VR Guide v1.0`（id 11 字符 > 8，卡须 exFAT）
- **目标**：Fenestra v1.0.0-zf-c301（native v4，entry_abi 2，resident，optional 0，simd false）；Nikon Zf C3.01（identity `6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08`）
- **上游**：Make-Z63-Great-Again/z6iii-handheld-guide build 26 + Fenestra `camera.stabilizer.guide` 契约 + PR #12 评估文档
- **成品 / 文档**：[dist/zf-vr-guide/zf-vr-guide.wlm](../../dist/zf-vr-guide/zf-vr-guide.wlm)（24,196 B）；[doc/zf-vr-guide/](../../doc/zf-vr-guide/README.md)
- **源码**：`src/fenestra_native.c`、`src/vrguide_core.c/.h`、`src/vrguide_gates.S`、`src/vrguide_sha256.c/.h`
- **工具**：`tools/build_plugin.py`、`tools/run_host_tests.py` + `tools/host_test.c`、`tools/verify_offline.py`

## 已完成

| 能力 | 证据 |
| --- | --- |
| PR #12 原型能力与负面结论梳理（hold/Sport→Normal 触边更久、slow drift 持续偏差残留更大、实机验收 0/17） | [../../doc/zf-vr-guide/01-port-report.md §0](../../doc/zf-vr-guide/01-port-report.md) |
| Zf C3.01 地址再推导：10 处 VA（9 补丁入口 + 请求函数 16 字）与共享 Ghidra 导出、`EGZF301.BIN` 逐字节核对（SOLID 镜像文件偏移 = VA − 0x40160000） | [../../doc/zf-vr-guide/01-port-report.md §1](../../doc/zf-vr-guide/01-port-report.md) |
| 5 个 gate（ENQ/SMP/BLANK/STOP/BEGIN）+ ACC 两处 cmp + PSL/PSF 两处补丁；短路 gate 以处理函数返回值写 x0（blank 返回 1 同原厂） | `src/vrguide_gates.S`、[../../doc/zf-vr-guide/01-port-report.md §2](../../doc/zf-vr-guide/01-port-report.md) |
| 芯片参数校验（三轴 hold sanity / centre / drift / ID）、`VRPARn.DAT` 备份、写入回读、关闭还原、300 ms keeper 与失败提示（-31/-32/-33/-34/-46 分开） | `src/fenestra_native.c`、主机测试 |
| 配置 `GUIDE.CFG`、记录 `GUIDEn.DAT`、`camera.display.scene/v1` 方框/十字/圆点、长曝光保屏（blank + stop/begin 延迟补做） | `src/fenestra_native.c` |
| 主机测试 30 项断言 ALL PASS（SHA-256、芯片参数、运动累积、场景、记录） | [evidence/host-test-output.txt](evidence/host-test-output.txt) |
| 离线静态验证 PASS（无 FP/SIMD、无未定义符号、5 gate/5 处理函数符号、12 关键地址常量） | [evidence/offline-verification.json](evidence/offline-verification.json) |
| 构建收据（`module.json` / `build_receipt.json`，24,196 B，image 112,104 B，4 段/5 重定位） | [evidence/build_receipt.json](evidence/build_receipt.json)、[evidence/module.json](evidence/module.json) |
| **QEMU 冒烟**（最终构建，`GUIDE.CFG=1111`，90 s）：模块加载、`g_scene_ready=1`/`g_nor_ready=1`/`g_cfg_loaded=1`、9 处原字匹配、9 span 动态补丁提交成功（返回码路径判定）、VR 请求 -31 失败分支调用 `restore_patch_set()`；`g_msg` 为 -31 文本而非 `Code restore failed...` 且 `g_nor_session=0` → 返回码链证明 `RESTORE` 返回 OK；物理快照 9 站点=stock 仅证物理镜像未改写（XIP shadow page 下不能单独证还原）、`g_cfg_on` 回 0、UI 文本可见 | [evidence/qemu-summary.json](evidence/qemu-summary.json)、[evidence/qemu-state-extract.json](evidence/qemu-state-extract.json) |
| 仓库三目录条目（dist/VERSION/SHA256SUMS；doc README/RUNBOOK/报告/设置；source 源码+工具+证据+许可证） | [dist/zf-vr-guide/](../../dist/zf-vr-guide/zf-vr-guide.wlm)、[doc/zf-vr-guide/](../../doc/zf-vr-guide/README.md)、[source/zf-vr-guide/](README.md) |

## 未完成

1. **全部真机行为未验证**：钩子执行、动态补丁实际命中、芯片读写成功路径、scene 叠加显示、长曝光保屏、像素位移命令改写。
2. **像素位移连拍保屏未移植**（Z63 的 monitor-off/on 与事件标志机制）；Steady pixel shift 打开时连拍屏幕可能仍熄灭。
3. **圆点标定继承 Z6III**（120 mm、1/125 s：GK_X=2876、GK_Y=2118、DIV=225e6、10 px/点、框 ±64 点）在 Zf 未校准。
4. **像素位移设置读取** `0x410a1d54(0x06000600)` 返回值/上下文未在 Zf 真机确认。
5. **VR 请求回调成功码**（`0x04290023`、`result[0]==0`）与 op 5/6 载荷未在 Zf 真机确认；`-32/-34` 不释放请求槽，需重启相机。
6. **blank 短路跳过原厂显示限幅分支**（`DAT_a02f84aa0 != 0` 时的 `FUN_402de3f8`/`FUN_402d3f68`/`DAT_a02f84a9c`）。
7. PR #12 负面结论仍在：默认开着 Sport→Normal 与 Slow drift filter，可能带来触边更久/持续偏差残留更大，需按 RUNBOOK 做 A/B。
8. 本仓库根 README 条目已在 Draft PR 中添加；待真机确认后再改为已实测并撤下 Draft。
9. QEMU 无 VR 任务模型，芯片成功路径与钩子本体未在 QEMU 执行。

## 下一步

1. 按 [../../doc/zf-vr-guide/RUNBOOK.md](../../doc/zf-vr-guide/RUNBOOK.md) 上机：只读预检 → Guide On（单变量）→ 取景/长曝光 → 关闭 → 可选 Steady pixel shift。
2. 回填 Status 文本、`r/s/w`、屏幕照片、`VRPARn.DAT`/`GUIDEn.DAT`；按 RUNBOOK §4 判定与回滚。
3. 真机确认可用后更新本文件与仓库 README 状态（撤下 Draft，改为已实测）。
4. 若 v1 真机通过且需要像素位移连拍保屏，再对 Zf monitor-off/on 做静态/模拟闭环后追加。

## 上机状态

**未上机验证（NOT DEVICE TESTED）**。本轮没有相机连接、PTP 或刷写操作；仅有离线构建、主机测试、静态检查与 QEMU 冒烟（QEMU 无 VR 任务，芯片请求走失败分支）。真机验收项全部列在 [../../doc/zf-vr-guide/RUNBOOK.md](../../doc/zf-vr-guide/RUNBOOK.md)。
