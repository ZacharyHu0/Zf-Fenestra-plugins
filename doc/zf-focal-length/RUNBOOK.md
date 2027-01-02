# zf-focal-length v3 — 上机 / 复测 RUNBOOK

> 状态：**已实测可用（DEVICE CONFIRMED，2027-01-02 用户回报「实现了，成功」）**；离线校验 37/37 PASS + QEMU PASS；v1 基础显示 2027-01-01 已确认。本文件供安装、复测与故障回填使用。

## 一、需要哪些文件

| 文件 | 来源 | 放哪里 | 为什么 |
| --- | --- | --- | --- |
| `zf-focal-length.wlm`（**9,736 B**，sha256 `1794deaac7b0bab3911e3b178d56cde3483d74841529633abdd10b10f475cb0a`） | 本仓库 `dist/zf-focal-length/` | 卡 slot 0：`A:\FENESTRA\zf-focal-length.wlm` | 插件本体；模块 id 由文件名派生，**不要改名** |
| （已有）`A:\FENESTRA\BOOT.BIN`、`PORTS\P_6891ED.BIN` | 卡上已有的 Fenestra v1.0 环境 | 不动 | 卡启动环境 |
| （自动生成）`A:\FENESTRA\zf-focal-pref0.bin` / `zf-focal-pref1.bin` | 插件切换开关时写 | 卡上 | 保存两个开关选择（20 B：`flags bit0=Focal length display, bit1=Hide on prime lens`，双槽轮流写+回读校验） |

- 卡必须 **exFAT**（`zf-focal-length` 15 字符 > FAT32 8 字符短名规则）。
- 相机：Nikon Zf，固件 C 3.01；Fenestra v1.0（`v1.0.0-zf-c301`）。
- 从 v1/v2 升级：直接替换 wlm 即可；卡上旧 pref 记录兼容（v1 自动迁移，新开关取默认 On）；删掉 pref0/1 可重置默认（两个开关都 On）。

## 二、怎么操作（准备 → 拷贝 → 上机）

1. 相机完整关机，取出 slot 0 的卡；备份 `A:\FENESTRA\`。
2. 确认卡为 exFAT；核对 `zf-focal-length.wlm` 大小 9,736 B、SHA-256 `1794deaac7b0bab3911e3b178d56cde3483d74841529633abdd10b10f475cb0a`。
3. 复制到 `A:\FENESTRA\zf-focal-length.wlm`（覆盖同名旧文件；不要改名）。
4. 插回卡开机（若出现 Fenestra safe mode，先按屏上提示退出）。
5. `Setup → Fenestra → Modules` 确认 `zf-focal-length` 启用（未启用则启用并重启）。
6. 进入 `Setup → WonderLantern → zf-focal-length`，页面五行：`Focal length display` / `Hide on prime lens` / `State` / `Diag` / `Back`。
   选择器打开时高亮当前值；不移动光标直接按 OK 只确认当前值，不会翻转。**请截图此页（两开关值 + State + Diag）用于项目文档。**
7. **定焦镜头**：默认 Hide On 时 `State Active (hide on prime)`、`Diag … Lp`，退出菜单（2 次 MENU）后取景无数字。切 Off → `State Active`，退出后显示焦距（如 50mm）；再切回 On → 隐藏。
8. **变焦镜头**：状态应 `State Active`、`Diag … Lz`，取景显示当前焦距并随变焦环变化。
9. **记忆**：把 Hide 设为 Off（或 On）→ 正常关机（不要拔电池/拔卡）→ 开机：页面/取景行为保持；再做一次重启复核。
10. **无触点镜头**（可选）：状态 `Pass-through`，显示已登记焦段。
11. 回滚：关机 → 取卡 → 删除 `A:\FENESTRA\zf-focal-length.wlm`（可删 pref0/1）→ 开机。

## 三、结果回填（复测/新环境）

必填：
1. 插件页两开关值 + State 行 + Diag 行完整文本/**截图**；
2. 定焦镜头：默认是否 `Active (hide on prime)`/`Lp` 且无数字；切 Off 是否显示焦距；切回 On 是否恢复隐藏；
3. 变焦镜头：是否 `Active`/`Lz` 且显示焦距、转焦环是否更新；
4. 冷重启与热重启后开关值、State 与取景行为是否保持；
5. 如测试无触点镜头：是否 `Pass-through` 且显示已登记焦段。

失败时补：`State` 为 `E<步>:<码>` 的整行；`Diag` 原文；镜头型号（定焦/变焦/无触点）；截图/现象；是否 Fenestra safe mode。

判定：
- 全正常 = 通过；
- 定焦仍显示：Diag 为 `L-` = 焦段缓存全局（0xa0297ba90/94）未取到；为 `Lz` = 两值不等（请告知镜头型号）；为 `Lp` 但仍显示请截图；
- 变焦被隐藏：State `Active (hide on prime)` 且 Diag `Lp` → 该镜头 lo==hi，请告知镜头型号；
- 重启丢设置：提供重启前后 Diag P/PE 与 `A:\FENESTRA\` 目录列表；
- 花屏/崩溃 = 取卡回滚并回报。

## 判定标准 / 已知结论

- **v3 真机实测通过（2027-01-02 用户回报「实现了，成功」）**：定焦默认隐藏、变焦显示、重启记忆均已确认。
- 真机只读确认：定焦 NIKKOR Z 40mm f/2：mode=2、lo=hi=400（40.0mm）；变焦镜头：mode=2、lo=240（24.0mm）、hi=1200（120.0mm，lo≠hi）。
- v3 QEMU（最终构建 1794deaa）：默认 `Active (hide on prime)`/P0 Lp；切 Off → `Active`/P1 显示 50mm；重启 Off→切回 On 隐藏；重启 On（`Active (hide on prime)`/P2 Lp）仍隐藏；变焦分支断点注入 lo=240/hi=700 → class1 显示 50mm；主开关 Off → `Pass-through`。详见 `source/zf-focal-length/evidence/qemu/v3-verification.json` 与 [02 设计/验证报告](02-design-and-verification.md) §10。
- v1 遗留细项：≥1000 mm 截断 / PZ / 录像隐藏。
