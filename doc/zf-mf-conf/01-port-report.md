# zf-mf-conf v1（2027-01-01，lite）— 重设计报告

- 成品：[`dist/zf-mf-conf/zf-mf-conf.wlm`](../../dist/zf-mf-conf/zf-mf-conf.wlm)（id `zf-mf-conf`，14,180 B，SHA-256 `40753807e8118d83fb82688a2233f8825f3c6511dded1aff2cf9685758bef841`）
- 状态：**已实测可用**（2027-01-01 用户确认；Status：AF 镜头 `Pass-through`、MF 镜头 `Active`）；Fenestra v1.0 Zf 全系统 QEMU 验证通过（exFAT 路径）。

## 1. 背景与替换关系

本插件替代仓库原 `zf-mf-confirm`（旧 v1.0 适配版 `mf-conf.wlm`，66,242 B）。旧包内含 54,416 B 原生 companion：5 个原厂函数克隆 20,572 B + 161 veneer 2,576 B + 对齐空洞 29,450 B（54%）。新实现利用 Fenestra v1.0 的 `camera.nor.redirect/v1` 与 `rtos.mappings`，包大小降至 14,180 B（约 1/4.7），**0 个克隆函数**。原 `zf-mf-confirm` 的 dist/doc/source 已在 2027-01-01 从仓库移除。

## 2. 设计（事实）

**4 个 stock 代码站点（`camera.nor.redirect/v1` 原子批；DDR 原地精确字节）**

| 站点 VA | stock 字 | 新字 | 指令 | 目标 |
| --- | --- | --- | --- | --- |
| 0x40e10c8c | 0x3500032a | 0x15cfbd9d | b | 0x48200300 |
| 0x40db1da0 | 0x9400fd94 | 0x95d13918 | bl | 0x48200200 |
| 0x40db1da8 | 0x9400fd92 | 0x95d13916 | bl | 0x48200200 |
| 0x40db20d0 | 0x9400fcc8 | 0x95d1384c | bl | 0x48200200 |

- Zf NOR 窗口映射：`mapped=0x40000000, offset=0, bytes=0x8000000` → `source_offset = VA - 0x40000000`；4 个站点均在 SOLID DDR-backed 区，`CODE_INFO` flags=7（IN_PLACE_DDR|LIVE_DATA|BATCH），走原地写。
- cave：`core.memory` 分配 8191 B → 4 KiB 对齐页，写入 0x340 B 模板（`cave+0x100` 状态指针运行期由 `FX_MEMORY_WRITE` 写；`cave+0x118=cave+0x100`；`cave+0x200` 放旧 helper 248 B；`cave+0x300` 放旧 threshold 64 B，仅末尾两条 B 改为 `0x40e10cf0`/`0x40e10c90`）。
- 映射：`rtos.mappings` 先 `FX_MAPPING_TRANSLATE` 取 cave 物理地址/属性并确认 `0x48200000` 未映射（ALIAS 返回 `FX_IO`），再 `FX_MAPPING_MAP_ROOT` 覆盖 3 个 private roots；`core.machine FX_MACHINE_INSTRUCTIONS` 清缓冲/刷 I-cache；`core.translation` 探测 bit0=0。
- 状态：`core.memory` 96 B 导出缓冲（`state_native`）；`module.c` 保持旧 UI 逻辑（`FxUiControl` v1.0 ABI、`non-CPU MF detect` 开关、Status/Debug/Inputs）；`fm_native_request` 通过 `FX_MEMORY_WRITE` 写 state+24；`fm_native_snapshot` 通过 `FX_MEMORY_TO_MODULE` 读回；`fm_native_menu_refresh` 为异步 4 B 读占位。
- 生产构建 `LITE_TRACE_ENABLED 0`：不写卡；产物不含 `MFLITE0*`/`card.files` 字符串。
- 早期尝试过 5-span BSS cave 方案（cave 在 `0x40b00000`，QEMU 亦可跑通），因该区属于 stock 运行期 BSS 窗口（`0x408d3ef0..0x40c00000`）有覆写风险，最终改为上述自有映射页方案。

## 3. QEMU 与离线证据（`source/zf-mf-conf/evidence/`）

环境：本机 WSL QEMU（build-evf）全系统模型；Fenestra v1.0 Core/Port + card-loader 生成的 cardloader EG + stock Zf C3.01 EG。

- [`lite-v1-20270101/qemu-probe-lite5.json`](../../source/zf-mf-conf/evidence/lite-v1-20270101/qemu-probe-lite5.json)：45 s 后 4 站点新字、cave 槽/helper/threshold 尾字、状态初始化、`gate_calls=1504`。
- [`lite-v1-20270101/qemu-breakpoint-flow.json`](../../source/zf-mf-conf/evidence/lite-v1-20270101/qemu-breakpoint-flow.json)：threshold `0x48200300`→`0x40e10cf0`；helper `0x48200200`→`0x40db20d4`。
- [`lite-v1-20270101/qemu-ui-toggle-off.json`](../../source/zf-mf-conf/evidence/lite-v1-20270101/qemu-ui-toggle-off.json) / [`qemu-ui-toggle-off-on.json`](../../source/zf-mf-conf/evidence/lite-v1-20270101/qemu-ui-toggle-off-on.json)：模块页出现，开关 Off（enabled=0/Status Off）→On（enabled=1/Status Pass-through）。
- [`rename-20270101/qemu-ui-rename-smoke.json`](../../source/zf-mf-conf/evidence/rename-20270101/qemu-ui-rename-smoke.json)：改名版 `zf-mf-conf.wlm` 在 exFAT 卡上 WonderLantern 显示 `zf-mf-conf`；页面标题 `MF confirm for non-CPU lens`；`gate_calls=1127`。
- [`rename-20270101/verify-mf-conf.json`](../../source/zf-mf-conf/evidence/rename-20270101/verify-mf-conf.json)：离线校验 29 项全 PASS（`validate_package`、分支/哈希/模板、旧克隆 blob 不在包内、无 trace 写卡字符串、页面标题与文件名检查、18 段保护范围无重叠）。

## 4. 改名（2027-01-01）

- 页面标题：`MF confirm for non-CPU lens`（原 `MF confirm Zf (v1 lite)`）。
- 模块 id / 卡文件名 / WonderLantern 菜单名：`zf-mf-conf` / `zf-mf-conf.wlm`。
- **exFAT 要求**：Fenestra v1.0 `docs/getting-started.md` 与 `host/module_manifest.py`（`FAT32_LONG_STEM`）说明 `.wlm` stem ≤8 是 FAT32 要求，FAT32 上被 SFN 改写带 `~` 的名字会被跳过；`zf-mf-conf` 为 10 字符 → 必须 exFAT 卡。
- **用户确认（2027-01-01）**：测试状态为**已实测可用**；启用后 Status 行 AF 镜头显示 `Pass-through`，MF 镜头显示 `Active`（[`USER_DEVICE_FEEDBACK.md`](../../source/zf-mf-conf/evidence/rename-20270101/USER_DEVICE_FEEDBACK.md)）。
- **用户实机反馈（2027-01-01）**：停用再启用 zf-mf-conf，确认无需重启；再次启用仍生效。
- **兼容说明（用户提供）**：兼容 photo shooting menu 中原厂自带的 MF subject detection 功能，可设置为 all / large / small / off；两者配合可以自动抓取对焦目标，并根据对焦框颜色和左下角的对焦提示，高效地手动合焦。

## 5. 未验证 / 边界

- 已实测可用（2027-01-01 用户确认）；QEMU 只验证过 exFAT 路径（卡必须 exFAT）。
- 正常停止模块时 4 个 span 的 RESTORE 未在 QEMU 驱动验证（推断平台 detach→restore；重启即恢复原厂字节）。
- 长时间录像/回放/USB 不在此轮收据内。
