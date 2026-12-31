# zf-batt-num v2（2027-01-01）— 功能与使用说明

**卡文件**：`zf-batt-num.wlm`（11,492 B，SHA-256 `2dd1a7c42403c6d889ad8a2999df48da55d90ef26176fdecaf2e24e63c0a2f92`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-batt-num/zf-batt-num.wlm`](../../dist/zf-batt-num/zf-batt-num.wlm) → 复制到卡上 `A:\FENESTRA\zf-batt-num.wlm`（不要改名；模块 id 由文件名派生）  
**模块 id / 相机模块列表名称**：`zf-batt-num`　　**设置页标题（根页面）**：`zf battery percent num`  
**状态**：逻辑与用户 2027-01-01 真机实测通过的 v4 构建（旧文件名 `zf-batnum-v4.wlm`，SHA-256 `d21b6efc…`）相同；本包按用户要求改名重编（新字节），**QEMU（Fenestra v1.0 Zf C3.01 卡启动）复核通过**；**改名后的新包未单独上机**。

## 这是什么

Nikon Zf C3.01 的「电量数字显示」卡上插件（Fenestra v1.0 `--native` v4：单 EL1 常驻模块，无 EL0 异步加载器、无内嵌 companion blob）：

- 在相机原厂电池图标左侧叠加电量百分比数字（1–3 位，`0–100`），使用原厂字体、黑色描边，保留原电池图标颜色；跟随原生 OSD 重绘。
- 自建 1 个 16 KiB 栈的 RTOS 任务，轮询 UI 事件、电池快照与设置保存；直接替换 6 个原厂 OSD 回调槽 `gate_0..gate_5`；首次电池快照无效时每秒重试，有效后按 Refresh 所选间隔读取。
- 设置页（WonderLantern → `zf-batt-num`，根页面标题 `zf battery percent num`）：
  - **Display**：ON / OFF 开关（选中按 OK 直接切换）。Display OFF 只停止绘制，不恢复原厂回调槽；只在本次加载期间有效，重启后恢复 ON。
  - **Refresh**：电量读取间隔五档 `10s` / `30s` / `1min` / `5min` / `10min`；首次无记录默认 `30s`。修改后从确认时刻重新计时；首次加载会尽快读取一次。仅改变读取间隔，屏幕叠绘仍跟随原厂 OSD 绘制。
  - **状态页**：`Battery overlay` — `Hooks n/6; battery p; drawn yes|no`（`drawn` 表示本次加载曾成功绘制的历史记录）。
  - **诊断页**：`v4 native diagnostics` — `CB a/b/c; R x/y/z; VG hhhh`（各显示面回调/原因计数与 VG 错误码）。
- 设置持久化：只写卡内 `FENESTRA/bat-num-pref0.bin` 与 `FENESTRA/bat-num-pref1.bin` 两个插件自有记录文件（轮流写入、带校验，只改选项时写卡；不改固件属性、不改图像）。文件格式与旧版相同，保留即可沿用已保存间隔；更换或格式化卡后回到默认 30s。
- 模块目标 `zf-c301`（module identity `6891edd2…fe08`，`required=0x3f0000`，`entry_abi=2`，resident，`optimize z`）。不刷固件、不写内部 NVM、不写相机属性。

## 启用与设置页（重点）

- **插件本身的启用 / 禁用**：在 `Setup → Fenestra → Modules` 中找到 `zf-batt-num` 启用或禁用。**启用 / 禁用都需要重启相机才生效**（v4 是常驻 EL1 模块，启用后本次开机内不能卸载）。
- **启用并重启后**，可在相机 `Setup → WonderLantern → zf-batt-num` 进入设置页（页面标题 **`zf battery percent num`**），切换：
  - **Display**：是否显示电量百分比数字（ON / OFF，即时生效；Display OFF 只停止绘制，不恢复原厂回调槽；重启后恢复 ON）。
  - **Refresh**：电量刷新时间间隔（`10s` / `30s` / `1min` / `5min` / `10min`，默认 `30s`；持久化到卡内 `bat-num-pref0/1.bin`，重启后保留）。
- 也就是说：**Display / Refresh 在插件设置页切换；插件本身的启用 / 禁用需要在 Modules 中操作，并重启才生效。**

## 改名说明（旧包均已作废）

- 旧 `zf-battery-num` v2（EL0 服务模块 + 6960 B 内嵌 companion blob，卡文件 `zf-battery-num.wlm`，19,532 B，SHA-256 `e5ea03cb6ff69bd52eaa208e4a9fdeedb0e4473368a431a4d3c5fd978b93a904`）已被本包替换；本仓库旧 `dist/doc/source/zf-battery-num` 三个目录已删除。
- 旧 v4 候选 `zf-batnum-v4` v1（卡文件 `zf-batnum-v4.wlm`，11,492 B，SHA-256 `d21b6efce2749ad53881d7cff503eee9e4219be8f6a029d80b555d80065602f5`）是用户 2027-01-01 真机实测通过的构建，逻辑与本包相同；本包按用户要求把模块 id / 卡文件名 / 相机模块列表名称统一为 `zf-batt-num`，并把根页面标题改为 `zf battery percent num` 后重编（新字节，SHA-256 `2dd1a7c4…`）。
- 安装前请从卡内 `A:\FENESTRA\` **移出旧 `zf-battery-num.wlm`、`zf-batnum-v4.wlm`、`show-bat-num-zf.wlm`、`battery-zf.wlm`**，避免多个模块同时加载、同时挂接同一组 6 个渲染回调槽。
- 设置文件 `bat-num-pref0.bin` / `bat-num-pref1.bin` 名称不变，保留即可沿用之前保存的刷新间隔。

## QEMU 验证（2027-01-01，改名重编版）

在 Fenestra v1.0 Zf C3.01 卡启动 QEMU（`nikon-zf`，bios = 带 v1.0 card-loader 的 EG，`FENESTRA/BOOT.BIN` + `PORTS/P_6891ED.BIN` + 启动槽 Enable=On）中全部通过：

- 模块加载成功（`module_base 0xa1728c000`），1 个自有 RTOS 任务运行，设置加载成功（`settings_error=0`）；
- 6/6 原厂 OSD 回调槽被替换为 `gate_0..gate_5`（`installed=63`），渲染回调被调用 172–178 次；
- 电池快照每秒重试后 `valid=1`（25s 窗口 `polls=5`，菜单交互轮 `polls=6`）；
- UI 控件全部发布（`ui_error=0`）：Setup 菜单显示 Fenestra / WonderLantern 行；WonderLantern 列出 `zf-batt-num`；设置页标题完整显示 `zf battery percent num`（未截断），行 Display ON、Refresh 30s、Battery overlay、v4 native diagnostics；
- Display 按 OK 切换 OFF（`enabled=0`，页面文本 OFF / `Battery overlay: off`），再按 OK 恢复 ON；
- Refresh 选择器显示 `10s/30s/1min/5min/10min`；选 10s 后页面显示 10s、`refresh_index=0`、`settings_dirty=0`、`settings_error=0`（保存并回读成功）、倒计时重置；
- 无 fatal / UI / 设置错误。

截图与完整读回数据：[source/zf-batt-num/evidence/](../../source/zf-batt-num/evidence/)（[qemu-verification.json](../../source/zf-batt-num/evidence/qemu-verification.json)）。

**QEMU 限制**：QEMU 的 battery-standin 百分比恒为 0，且原厂电池图标对象不可见（`obj+0x28=0`），overlay 停在电池图标可见性检查（`reason=6`），所以数字字形绘制 / VG 捕获未在 QEMU 中实际执行；该部分绘制代码沿用真机确认可用的 v1/v2 实现。改名后的新包仍需按 [RUNBOOK.md](RUNBOOK.md) 在真机确认实际数字叠加与重启恢复。

## 本文件夹文档

| 文件 | 内容 |
| --- | --- |
| `README.md` | 本文件：功能、机制、启用与设置页、QEMU 结果、边界 |
| [`RUNBOOK.md`](RUNBOOK.md) | 上机步骤、判定标准、需要回填的结果、诊断/错误含义 |
| [`01-port-report.md`](01-port-report.md) | 移植/设计报告：native v4 架构、改名改动、证据链、尺寸、风险 |

## 已知边界

- **改名后的新包未单独上机**：逻辑与用户 2027-01-01 真机确认可用的 v4 构建相同（仅改模块 id / 卡文件名 / 根页面标题），并已通过 QEMU 复核；仍建议按 RUNBOOK 在真机做一次安装 / 设置页 / 电量叠加 / 重启恢复确认。
- **仅适用于 Fenestra v1.0 Zf C3.01**：v0.x（link81）核心不通用；旧 v0.x r10 包也不能在 v1.0 上工作。
- **常驻模块**：v4 EL1 模块一旦启用加载，本次开机内不能卸载；Display OFF 只停止绘制，不会恢复原厂回调槽；要移除请关机取卡删文件或禁用后重启。
- **原生模块共享固件故障域**（Fenestra v1.0 文档说明）：本插件只进行只读快照/绘制调用与卡内设置文件读写，不写固件、不写属性、不写图像。
- 设置持久化的长期写卡耐久、异常断电以及多插件并存影响未单独验证。
- QEMU 数字绘制边界见上节。

## 文件位置

- 成品：[`dist/zf-batt-num/`](../../dist/zf-batt-num/)（`zf-batt-num.wlm`、`VERSION.txt`、`SHA256SUMS.txt`）
- 源码 / 构建脚本 / 证据：[`source/zf-batt-num/`](../../source/zf-batt-num/README.md)
- 本说明与报告：[`doc/zf-batt-num/`](README.md)

## 安全与回滚

- 本插件只读原厂电量快照与绘制回调，不修改相机设置、属性、图像或固件；仅写卡内两个设置文件。
- 回滚：关机 → 取卡 → 删除 `A:\FENESTRA\zf-batt-num.wlm`（如需恢复默认同时删除 `bat-num-pref0.bin` / `bat-num-pref1.bin`）→ 重启；原厂行为恢复。
