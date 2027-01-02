# zf-focal-length v2 — 上机 / 复测 RUNBOOK

> 状态：**v2 离线校验 36/36 PASS + QEMU PASS，真机待测**；v1 基础显示已由用户 2027-01-01 真机确认。本文件供安装、复测与故障回填使用。

## 一、需要哪些文件

| 文件 | 来源 | 放哪里 | 为什么 |
| --- | --- | --- | --- |
| `zf-focal-length.wlm`（**9,952 B**，sha256 `8c1c8b7edd4123fdcdfbf207710e3fc3b3348108dc7d512db27071e4f132834a`） | 本仓库 `dist/zf-focal-length/` | 卡 slot 0：`A:\FENESTRA\zf-focal-length.wlm` | 插件本体；模块 id 由文件名派生，**不要改名** |
| （已有）`A:\FENESTRA\BOOT.BIN`、`PORTS\P_6891ED.BIN` | 卡上已有的 Fenestra v1.0 环境 | 不动 | 卡启动环境 |
| （自动生成）`A:\FENESTRA\zf-focal-pref0.bin` / `zf-focal-pref1.bin` | 插件切换开关时写 | 卡上 | 保存两个开关选择（v2 记录 20 B：`flags bit0=Focal length display, bit1=Hide on prime lens`，双槽轮流写+回读校验） |

- 卡必须 **exFAT**（`zf-focal-length` 15 字符 > FAT32 8 字符短名规则；FAT32 下带 `~` 的名字会被 Fenestra 跳过）。
- 相机：Nikon Zf，固件 C 3.01；Fenestra v1.0（`v1.0.0-zf-c301`）。
- 从 v1 升级：直接替换 wlm 即可；卡上旧 pref 记录自动迁移（保留原开关，`Hide on prime lens` 取默认 On）；删掉 pref0/1 可重置默认（两个开关都 On）。

## 二、怎么操作（准备 → 拷贝 → 上机）

1. 相机完整关机，取出 slot 0 的卡；备份 `A:\FENESTRA\`。
2. 确认卡为 exFAT；核对 `zf-focal-length.wlm` 大小 9,952 B、SHA-256 `8c1c8b7edd4123fdcdfbf207710e3fc3b3348108dc7d512db27071e4f132834a`（可选 `certutil -hashfile zf-focal-length.wlm SHA256`）。
3. 复制到 `A:\FENESTRA\zf-focal-length.wlm`（覆盖同名旧文件；不要改名；卡上不要留同名旧 wlm）。
4. 插回卡，开机（若出现 Fenestra safe mode，先按屏上提示退出——通常因上次拔卡/拔电池关机）。
5. `Setup → Fenestra → Modules` 确认列表有 `zf-focal-length` 且为启用（未启用则启用并重启）。
6. 进入 `Setup → WonderLantern → zf-focal-length`，页面标题 `focal length display`，应看到五行：
   `Focal length display On>` / `Hide on prime lens On>` / `State On prime hidden`（定焦）或 `On <焦距> st6`（变焦） / `Diag A… B… C… H… X… P… L…` / `Back`。
7. **定焦镜头**：退出菜单（按 2 次 MENU 回到取景）。默认 `Hide on prime lens` = On 时，手掌图标旁**不应**有焦距数字。
   进页面第 2 行 OK → 选 `Off` → OK：State 变为 `On <焦距> st6`；退出菜单后数字出现（如 `50mm`）。再切回 `On` → 数字消失。
8. **变焦镜头**：`Hide on prime lens` 保持 On，退出菜单：应显示当前焦距数字，转变焦环数字跟着变。
9. **记忆**：把 `Hide on prime lens` 设为 Off（或 On）→ **正常关机**（不要拔电池/拔卡）→ 开机：页面开关值与取景行为应保持上次选择；
   再用同样方式做一次重启（冷/热重启）复核仍保持。
10. **无触点镜头**（可选）：登记过「非 CPU 镜头数据」时显示登记焦段（保持原行为）。
11. 回滚：关机 → 取卡 → 删除 `A:\FENESTRA\zf-focal-length.wlm`（可删 `zf-focal-pref0/1.bin`）→ 开机。若打不开机：取卡删 wlm 后再开机。

## 三、结果回填（复测/新环境）

必填：
1. 插件页两开关值 + `State` 行 + `Diag` 行完整文本/截图；
2. 定焦镜头：默认（Hide On）取景是否无数字；切 Off 是否显示焦距及显示值；切回 On 是否消失；
3. 变焦镜头：Hide On 时取景是否仍显示当前焦距、转环数字是否跟着变（大概范围）；
4. 冷重启与热重启后，`Hide on prime lens` 开关值是否保持、取景行为是否一致；
5. 无触点（非 CPU）镜头如测试：是否仍显示已登记焦段。

失败时补：
- `State` 为 `E<步>:<码>` 时的整行（步 1–17 = 初始化步骤，码 = FxResult，见 02 报告 §4）；
- `Diag` 原文（含 Lp/Lz/L- 类别与 min/max 代码若有）；
- 镜头型号（定焦/变焦/无触点）、现象/截图、是否进入 Fenestra safe mode。

判定：
- 1–5 全正常 = 真机通过；
- 定焦仍显示数字：看 State 的 st 号（st7=已判为定焦并隐藏；st6=未判为定焦/隐藏未生效），把 State/Diag 原文发来；
- 变焦被误隐藏（State=prime hidden）：说明该镜头上报的最短/最长焦代码相同，请告知镜头型号与 Diag 的 L 段；
- 重启丢设置：把重启前后 Diag 的 P/PE 值与 `A:\FENESTRA\` 目录列表发来；
- 数字不出现但 State 为 `On … st1/2/3` = helper 未通过真机对象链（按 st 号定位）；
- 花屏/崩溃 = 取卡回滚并回报现象。

## 判定标准 / 已知结论

- **v1（2027-01-01 用户真机回报）**：「实测通过，变焦定焦都可用，无触点镜头则显示为设定的焦段」。
- **v2 QEMU**：默认定焦隐藏；Hide 切 Off → `On 50.0mm st6`、显示 50mm；重启恢复 hide_prime=0；切回 On 隐藏；再重启恢复 hide_prime=1；变焦分支经 GDB 断点注入 24/183 显示 50mm（QEMU nikon-zf 模型强制 0x2870 最短=最长=80/80，自然带不出变焦）。详见 `source/zf-focal-length/evidence/qemu/hide-prime-verification.json` 与 [02 设计/验证报告](02-design-and-verification.md) §9。
- v2 待真机确认项：定焦默认隐藏、Hide 开关、冷/热重启记忆、真实变焦镜头行为；v1 遗留细项：≥1000 mm 截断 / PZ / 录像隐藏。
