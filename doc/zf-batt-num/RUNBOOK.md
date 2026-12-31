# zf-batt-num v2（2027-01-01）RUNBOOK

> 文档目录：[`doc/zf-batt-num/`](README.md) · 功能说明：[`README.md`](README.md) · **图示操作流程（QEMU 截图）**：[README.md 的「使用流程图示」](README.md) · 移植/设计报告：[`01-port-report.md`](01-port-report.md)
> 状态：逻辑与用户 2027-01-01 真机实测通过的 v4 构建（`zf-batnum-v4.wlm`，SHA-256 `d21b6efc…`）相同；本包改名重编（`zf-batt-num.wlm`，SHA-256 `2dd1a7c4…`）已在 QEMU 复核通过，**改名后的新包未单独上机**。
> 插件行为一句话：在 `Setup → WonderLantern → zf-batt-num`（设置页标题 `zf battery percent num`）可切换 Display（是否显示）和 Refresh（电量刷新间隔）；**插件本身的启用/禁用需在 Setup → Fenestra → Modules 操作，且需要重启相机才生效**。

## 1. 需要哪些文件（精确到来源与落点）

| 文件 | 从哪来 | 放到哪 | 为什么 |
| --- | --- | --- | --- |
| `zf-batt-num.wlm` | 本仓库 `dist/zf-batt-num/zf-batt-num.wlm`（11,492 B，SHA-256 `2dd1a7c42403c6d889ad8a2999df48da55d90ef26176fdecaf2e24e63c0a2f92`） | 卡（slot 0）`A:\FENESTRA\zf-batt-num.wlm` | 插件本体。**不要改名**（模块 id `zf-batt-num` 由文件名派生；11 字符 ≤15） |
| Fenestra v1.0 Zf C3.01 卡启动环境 | 你已有的 Fenestra v1.0（`v1.0.0-zf-c301`）安装 | 卡 0 的 `FENESTRA/BOOT.BIN`、`FENESTRA/PORTS/P_6891ED.BIN` 等 | 运行时宿主；本仓库不含 Fenestra Core/Port，也不刷固件 |
| 旧插件文件（需移除） | 之前安装的 `A:\FENESTRA\zf-battery-num.wlm`、`zf-batnum-v4.wlm`、`show-bat-num-zf.wlm`（以及更早的 `battery-zf.wlm`） | **从 `A:\FENESTRA\` 移到电脑备份** | 避免多个模块同时加载、同时挂接同一组 6 个渲染回调 |
| `bat-num-pref0.bin` / `bat-num-pref1.bin`（**插件自动生成/维护，勿手工编辑**） | 插件在改 Refresh 时轮流写入 | 卡 `A:\FENESTRA\bat-num-pref0.bin`、`bat-num-pref1.bin` | 记住 Refresh 选择；缺失/损坏时回到默认 30s。保留旧文件即可沿用旧设置；不需要迁移 |
| 文档 / 源码 / 证据 | 本仓库 `doc/zf-batt-num/`、`source/zf-batt-num/` | 不需要放卡 | 复核、回滚、复跑用 |

卡上 `A:\FENESTRA\` 下不要同时保留多个电池插件 `.wlm`（旧 `zf-battery-num.wlm`、`zf-batnum-v4.wlm`、`show-bat-num-zf.wlm`、`battery-zf.wlm` 或新 `zf-batt-num.wlm`）。本仓库不改动 Fenestra Core 或其他插件文件。

## 2. 怎么操作（编号步骤）

1. **备份卡**：完整关闭相机，取出 slot 0 卡，在电脑上备份卡内 `A:\FENESTRA\` 目录（至少备份 `bat-num-pref0.bin`、`bat-num-pref1.bin`）。
2. **移除旧文件**：把 `A:\FENESTRA\zf-battery-num.wlm`、`zf-batnum-v4.wlm`、`show-bat-num-zf.wlm`（以及更早的 `battery-zf.wlm`）移出 `FENESTRA` 到备份目录。确认 `A:\FENESTRA\` 下不再有旧电池插件 `.wlm`。
3. **复制新包**：把仓库 `dist/zf-batt-num/zf-batt-num.wlm` 复制到卡上 `A:\FENESTRA\zf-batt-num.wlm`。在电脑上确认大小 11,492 B；可选计算 SHA-256 应等于 `2dd1a7c42403c6d889ad8a2999df48da55d90ef26176fdecaf2e24e63c0a2f92`。
4. **放回卡并开机**：把卡插回相机，开机并等待启动完成。进入 `Setup → Fenestra → Modules`，确认列表中出现 `zf-batt-num`（不是旧名）；启用它并按提示**重启相机**（插件启用/禁用需重启才生效）。
5. **确认设置页名称**：重启后打开 `Setup → WonderLantern → zf-batt-num`。确认根页面标题为 **`zf battery percent num`**，能看到四个条目：`Display`、`Refresh`、状态页（`Battery overlay`）与诊断页（`v4 native diagnostics`）；记下各条目当前文本。**这里就是切换是否显示（Display）与电量刷新间隔（Refresh）的插件设置页**；插件本身的启用/禁用不在这里，而是在 `Setup → Fenestra → Modules` 且需重启才生效。
6. **状态/诊断基线**：记下状态页完整文本（预期形如 `Hooks 6/6; battery NN; drawn yes`）与诊断页完整文本（形如 `CB 172/0/0; R 6/0/0; VG 0000`）。若显示 `Battery overlay: error` 或 `Settings: error`，原样记录并做第 10 步。
7. **电量叠加**：回到取景/预览界面，确认原电池图标左侧出现百分比数字（字体/描边正常、不遮住原图标、取景器/LCD 均可）。到电池菜单或关机重启对照，确认数字与实际电量变化一致（按所选 Refresh 间隔更新）。
8. **Display 开关**：在 `Setup → WonderLantern → zf-batt-num` 设置页进入 `Display` 按 OK 切换 ON/OFF：OFF 时数字消失、原图标仍在；ON 时恢复。注意：Display OFF 只停止绘制，不恢复原厂回调槽；该开关只在本次加载有效，重启后恢复 ON；OFF 期间电量仍按间隔读取。
9. **Refresh 五档**：在设置页进入 `Refresh`，确认选项为 `10s`、`30s`、`1min`、`5min`、`10min`（默认 `30s`）。选一档（例如 `10s`）并确认：从确认时刻重新计时；状态页不应出现 `Settings: error`。
10. **重启恢复设置**：选好非默认档位（如 `1min`）后完整关机、重启相机，进入设置页确认 `Refresh` 仍显示上次选择、`Display` 恢复 ON；卡上 `A:\FENESTRA\bat-num-pref0.bin` / `bat-num-pref1.bin` 至少有一个存在（另一个可能保存上一版记录）。如果显示 `Settings: error`：记录出现时机（开机即出现 / 改档后），再改选一次 Refresh 观察是否保存成功、错误是否消失。
11. **插件启用/禁用重启验证（可选）**：在 `Setup → Fenestra → Modules` 禁用 `zf-batt-num` 并按提示重启，确认插件不再加载（数字消失、WonderLantern 不显示该项）；重新启用并重启恢复。
12. **回滚/收尾**：关机 → 取卡 → 删除 `A:\FENESTRA\zf-batt-num.wlm`（如需恢复默认同时删除 `bat-num-pref0.bin` / `bat-num-pref1.bin`）→ 重启，确认相机恢复原厂行为。

## 3. 结果需要回填什么

### 必填项（正常路径）

1. **加载/模块列表**：`Setup → Fenestra → Modules` 是否出现 `zf-batt-num`？旧 `zf-battery-num` / `zf-batnum-v4` / `show-bat-num-zf` 是否已移出？启用后重启是否生效？
2. **设置页**：`Setup → WonderLantern → zf-batt-num` 根页面标题是否为 `zf battery percent num`？四个条目是否可进入？
3. **状态/诊断原文**：状态页完整文本（`Hooks n/6; battery p; drawn yes|no`）与诊断页完整文本（`CB a/b/c; R x/y/z; VG hhhh`）。
4. **电量显示**：数字是否出现在原电池图标左侧？取景器与 LCD 是否都正常？显示范围是否是 0–100。
5. **Display**：ON/OFF 是否即时生效？重启后是否恢复 ON？
6. **Refresh**：五档选项文字是否完整？选中后是否显示 `Settings: error`？
7. **重启恢复**：重启后 Refresh 是否恢复上次选择？恢复的值是哪一个？Display 是否恢复 ON？

### 失败时还要补（出现异常才填）

- 失败现象 + 发生时机（开机 / 进插件页 / 切 Display / 改 Refresh / 重启后）。
- 状态页/诊断页**完整原文**；若显示错误行格式 `Sxx Exxxxxxxx Rxxxxxxxxxxxxxxxx` 请完整抄录。
- `battery p` 字段值（`---` 表示无效/未读取）、`Hooks n/6`、`drawn` 取值。
- 是否仍残留旧 `zf-battery-num.wlm` / `zf-batnum-v4.wlm` / `show-bat-num-zf.wlm` / `battery-zf.wlm`，卡上 `FENESTRA` 目录文件清单（文件名）。
- 是否出现重启/黑屏/卡死；出现后保留卡内 `bat-num-pref0.bin` / `bat-num-pref1.bin` 供分析。
- 复现步骤与镜头/电池状态（是否使用假电池/外接供电）。

## 4. 判定标准与下一步

| 结果 | 判定 | 下一步 |
| --- | --- | --- |
| 步骤 4–11 符合预期（含模块启用重启、设置页标题、数字绘制、Display、Refresh 五档、重启恢复） | **PASS**：改名后的新包在真机可用 | 记录回填；后续在此仓库继续维护 |
| 插件页出现，但数字不显示；状态 `drawn no` 且 `Hooks 6/6; battery 100;` 正常 | 绘制条件未满足（可能非预览界面/显示面不匹配） | 记录当前界面（取景/回放/菜单）、诊断行与 `battery`；回填后分析 |
| 状态 `battery ---` 或 `Hooks <6/6` | 电量快照无效或钩子未挂全 | 记录状态/诊断原文；等下一次 Refresh 或重启后复查 |
| 状态显示 `Settings: error` | 设置文件 I/O 失败或卡文件异常 | 记录出现时机；改选一次 Refresh 看是否恢复；若仍失败，记录 `Sxx/Exxxxxxxx` 错误行 |
| 模块列表看不到 `zf-batt-num` | 文件名/核心版本/旧文件冲突 | 核对卡上是 `zf-batt-num.wlm`、核心为 Fenestra v1.0 Zf C3.01、已移出旧 wlm |
| 启用/禁用后行为未变 | 尚未重启（启用/禁用需重启才生效） | 按提示重启相机后再确认；仍异常则记录现象与卡内文件清单 |
| 崩溃/重启/异常显示 | 停止继续尝试 | 删除 `zf-batt-num.wlm` 回滚，回填完整现象、状态/诊断原文与卡内文件清单 |
