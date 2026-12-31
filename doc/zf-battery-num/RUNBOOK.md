# zf-battery-num v2（2026-12-31）RUNBOOK

> 文档目录：[`doc/zf-battery-num/`](README.md) · 功能说明：[`README.md`](README.md) · 移植报告：[`01-port-report.md`](01-port-report.md)
> 状态：离线构建 + 5 项主机测试 + 包校验 + 159 项 EG 校验通过；**v1 逻辑已由用户真机确认可用（2026-12-31，用户回报）**；v2 是改名重编版，**v2 未单独上机**。
> 插件行为一句话：在原厂电池图标旁叠加百分比数字；Display 开关只在本次加载有效；Refresh 五档持久化到卡内 `FENESTRA/bat-num-pref0/1.bin`。

## 1. 需要哪些文件（精确到来源与落点）

| 文件 | 从哪来 | 放到哪 | 为什么 |
| --- | --- | --- | --- |
| `zf-battery-num.wlm` | 本仓库 `dist/zf-battery-num/zf-battery-num.wlm`（19,532 B，SHA-256 `e5ea03cb6ff69bd52eaa208e4a9fdeedb0e4473368a431a4d3c5fd978b93a904`） | 卡（slot 0）`A:\FENESTRA\zf-battery-num.wlm` | 插件本体。**不要改名**（模块 id `zf-battery-num` 由文件名派生；≤15 字符） |
| Fenestra v1.0 Zf C3.01 卡启动环境 | 你已有的 Fenestra v1.0（`v1.0.0-zf-c301`）安装 | 卡 0 的 `FENESTRA/BOOT.BIN`、`FENESTRA/PORTS/P_6891ED.BIN` 等 | 运行时宿主；本仓库不含 Fenestra Core/Port，也不刷固件 |
| 旧插件文件（需移除） | 之前安装的 `A:\FENESTRA\show-bat-num-zf.wlm`（v1 旧名）和更早的 `battery-zf.wlm` | **从 `A:\FENESTRA\` 移到电脑备份** | 避免两个模块同时加载、同时挂接同一组 6 个渲染回调 |
| `bat-num-pref0.bin` / `bat-num-pref1.bin`（**插件自动生成/维护，勿手工编辑**） | 插件在改 Refresh 时轮流写入 | 卡 `A:\FENESTRA\bat-num-pref0.bin`、`bat-num-pref1.bin` | 记住 Refresh 选择；缺失/损坏时回到默认 30s。保留旧文件即可沿用旧设置；不需要迁移 |
| 文档 / 源码 / 证据 | 本仓库 `doc/zf-battery-num/`、`source/zf-battery-num/` | 不需要放卡 | 复核、回滚、复跑用 |

卡上 `A:\FENESTRA\` 下不要同时保留多个 `zf-battery-num*.wlm` 或旧 `show-bat-num-zf.wlm`。本仓库不改动 Fenestra Core 或其他插件文件。

## 2. 怎么操作（编号步骤）

1. **备份卡**：完整关闭相机，取出 slot 0 卡，在电脑上备份卡内 `A:\FENESTRA\` 目录（至少备份 `bat-num-pref0.bin`、`bat-num-pref1.bin`）。
2. **移除旧名文件**：把 `A:\FENESTRA\show-bat-num-zf.wlm`（以及更早的 `battery-zf.wlm`）移出 `FENESTRA` 到备份目录。确认 `A:\FENESTRA\` 下不再有旧名 `.wlm`。
3. **复制 v2**：把仓库 `dist/zf-battery-num/zf-battery-num.wlm` 复制到卡上 `A:\FENESTRA\zf-battery-num.wlm`。在电脑上确认大小 19,532 B；可选计算 SHA-256 应等于 `e5ea03cb6ff69bd52eaa208e4a9fdeedb0e4473368a431a4d3c5fd978b93a904`。
4. **放回卡并开机**：把卡插回相机，开机并等待启动完成。按 Fenestra v1.0 常规方式进入 Setup → Fenestra → Modules，确认列表中出现 `zf-battery-num`（不是旧的 `show-bat-num-zf`）；启用它并按提示重启相机（Enable 生效需重启）。
5. **确认插件页**：重启后打开 WonderLantern → `zf-battery-num`。确认根页面标题为 `zf-battery-num`，能看到并进入四个条目：`Display`、`Refresh`、状态页（`Battery overlay`）与诊断页（`r10 Preview diagnostics`）；记下各条目当前文本。
6. **状态/诊断基线**：记下状态页完整文本（预期形如 `Hooks 6/6; battery NN; drawn yes`）与诊断页完整文本（形如 `CB 10/0/0; R 13/0/0; VG 0000`）。若显示 `Battery overlay: error` 或 `Settings: error`，原样记录并做第 10 步。
7. **电量叠加**：回到取景/预览界面，确认原电池图标左侧出现百分比数字（字体/描边正常、不遮住原图标、取景器/LCD 均可）。到电池菜单或关机重启对照，确认数字与实际电量变化一致（按所选 Refresh 间隔更新）。
8. **Display 开关**：进入插件页 `Display` 按 OK 切换 ON/OFF：OFF 时数字消失、原图标仍在；ON 时恢复。注意：OFF 只在本次加载有效，重启后恢复 ON；OFF 期间电量继续按间隔读取，但不会重新开启显示。
9. **Refresh 五档**：进入 `Refresh`，确认选项为 `10s`、`30s`、`1min`、`5min`、`10min`（默认 `30s`）。选一档（例如 `10s`）并确认：从确认时刻重新计时；状态页不应出现 `Settings: error`。
10. **重启恢复设置**：选好非默认档位（如 `1min`）后完整关机、重启相机，进入插件页确认 `Refresh` 仍显示上次选择；卡上 `A:\FENESTRA\bat-num-pref0.bin` / `bat-num-pref1.bin` 至少有一个存在（另一个可能保存上一版记录）。如果显示 `Settings: error`：记录出现时机（开机即出现 / 改档后），再改选一次 Refresh 观察是否保存成功、错误是否消失。
11. **回滚/收尾**：关机 → 取卡 → 删除 `A:\FENESTRA\zf-battery-num.wlm`（如需恢复默认同时删除 `bat-num-pref0.bin` / `bat-num-pref1.bin`）→ 重启，确认相机恢复原厂行为。

## 3. 结果需要回填什么

### 必填项（正常路径）

1. **加载/模块列表**：Setup → Fenestra → Modules 是否出现 `zf-battery-num`？旧 `show-bat-num-zf` 是否已移出？
2. **插件页**：WonderLantern → `zf-battery-num` 根页面标题是否为 `zf-battery-num`？四个条目是否可进入？
3. **状态/诊断原文**：状态页完整文本（`Hooks n/6; battery p; drawn yes|no`）与诊断页完整文本（`CB a/b/c; R x/y/z; VG hhhh`）。
4. **电量显示**：数字是否出现在原电池图标左侧？取景器与 LCD 是否都正常？显示范围是否是 0–100。
5. **Display**：ON/OFF 是否即时生效？重启后是否恢复 ON？
6. **Refresh**：五档选项文字是否完整？选中后是否显示 `Settings: error`？
7. **重启恢复**：重启后 Refresh 是否恢复上次选择？恢复的值是哪一个？

### 失败时还要补（出现异常才填）

- 失败现象 + 发生时机（开机 / 进插件页 / 切 Display / 改 Refresh / 重启后）。
- 状态页/诊断页**完整原文**；若显示错误行格式 `Sxx Exxxxxxxx Rxxxxxxxxxxxxxxxx` 请完整抄录。
- `battery p` 字段值（`---` 表示无效/未读取）、`Hooks n/6`、`drawn` 取值。
- 是否仍残留旧 `show-bat-num-zf.wlm` / `battery-zf.wlm`，卡上 FENESTRA 目录文件清单（文件名）。
- 是否出现重启/黑屏/卡死；出现后保留卡内 `bat-num-pref0.bin` / `bat-num-pref1.bin` 供分析。
- 复现步骤与镜头/电池状态（是否使用假电池/外接供电）。

## 4. 判定标准与下一步

| 结果 | 判定 | 下一步 |
| --- | --- | --- |
| 步骤 5–10 全部符合预期（含数字绘制、Display、Refresh 五档、重启恢复） | **PASS**：v2 在真机可用 | 记录回填；后续可在此仓库继续维护 |
| 插件页出现，但数字不显示；状态 `drawn no` 且 `Hooks 6/6; battery 100; ` 正常 | 绘制条件未满足（可能非预览界面/显示面不匹配） | 记录当前界面（取景/回放/菜单）、诊断行与 `battery`；回填后分析 |
| 状态 `battery ---` 或 `Hooks <6/6` | 电量快照无效或钩子未挂全 | 记录状态/诊断原文；等下一次 Refresh 或重启后复查 |
| 状态显示 `Settings: error` | 设置文件 I/O 失败（v1.0 Phase A 早期时序或卡文件异常） | 记录出现时机；改选一次 Refresh 看是否恢复；若仍失败，记录 `Sxx/Exxxxxxxx` 错误行 |
| 模块列表看不到 `zf-battery-num` | 文件名/核心版本/旧文件冲突 | 核对卡上是 `zf-battery-num.wlm`、核心为 Fenestra v1.0 Zf C3.01、已移出旧 wlm |
| 崩溃/重启/异常显示 | 停止继续尝试 | 删除 `zf-battery-num.wlm` 回滚，回填完整现象、状态/诊断原文与卡内文件清单 |
