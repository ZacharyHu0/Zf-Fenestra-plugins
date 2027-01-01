# zf-focal-length v1 — 上机 / 复测 RUNBOOK

> 状态：**已实测可用**（用户 2027-01-01 回报：变焦、定焦都可用；无触点镜头显示为设定的焦段）。本文件供安装、复测与故障回填使用。

## 一、需要哪些文件

| 文件 | 来源 | 放哪里 | 为什么 |
| --- | --- | --- | --- |
| `zf-focal-length.wlm`（9,252 B，sha256 `c11b86bf…c93`） | 本仓库 `dist/zf-focal-length/` | 卡 slot 0：`A:\FENESTRA\zf-focal-length.wlm` | 插件本体；模块 id 由文件名派生，**不要改名** |
| （已有）`A:\FENESTRA\BOOT.BIN`、`PORTS\P_6891ED.BIN` | 卡上已有的 Fenestra v1.0 环境 | 不动 | 卡启动环境 |
| （自动生成）`A:\FENESTRA\zf-focal-pref0.bin` / `zf-focal-pref1.bin` | 插件切换开关时写 | 卡上 | 保存 Off/On 选择（双槽） |

- 卡必须 **exFAT**（`zf-focal-length` 15 字符 > FAT32 8 字符短名规则；FAT32 下带 `~` 的名字会被 Fenestra 跳过）。
- 相机：Nikon Zf，固件 C 3.01；Fenestra v1.0（`v1.0.0-zf-c301`）。

## 二、怎么操作（准备 → 拷贝 → 上机）

1. 相机完整关机，取出 slot 0 的卡；备份 `A:\FENESTRA\`。
2. 确认卡为 exFAT；核对 `zf-focal-length.wlm` 大小 9,252 B、SHA-256 `c11b86bf6b68f92d6280cd1327035eab26c1063934dd009dcef1b7684bbd1c93`（可选 `certutil -hashfile zf-focal-length.wlm SHA256`）。
3. 复制到 `A:\FENESTRA\zf-focal-length.wlm`（不要改名；卡上不要留同名旧 wlm）。
4. 插回卡，开机（若出现 Fenestra safe mode，先按屏上提示退出——通常因上次拔卡/拔电池关机）。
5. `Setup → Fenestra → Modules` 确认列表有 `zf-focal-length` 且为启用（未启用则启用并重启）。
6. 进入 `Setup → WonderLantern → zf-focal-length`，页面标题 `focal length display`，应看到四行：
   `Focal length display On>` / `State On <焦距> st6` / `Diag A… B… C… H… X… P…` / `Back`。
7. 退出菜单回到取景：手心图标旁应显示当前焦距数字；转变焦环/换镜头后更新。无触点镜头登记过非 CPU 镜头数据时显示登记焦段。
8. 开关测试：第一行 OK → 选 `Off` → OK；取景数字消失（出厂外观）；再切回 `On` 数字恢复。
9. 持久化：**正常关机**（不要拔电池/拔卡）→ 开机，开关保持上次选择。
10. 回滚：关机 → 取卡 → 删除 `A:\FENESTRA\zf-focal-length.wlm`（可删 `zf-focal-pref0/1.bin`）→ 开机。

## 三、结果回填（复测/新环境）

必填：
1. `State` 行与 `Diag` 行完整文本；
2. 取景是否显示焦距数字、显示值（如 `50mm`）；
3. 变焦/定焦/无触点镜头各自行为（无触点需在「非 CPU 镜头数据」登记时）；
4. 开关 Off/On 行为；
5. 正常关机重启后开关是否保持。

失败时补：`State` 为 `E<步>:<码>` 时的整行（步 1–17 = 初始化步骤，码 = FxResult，见 02 报告 §4）；`Diag` 原文；现象/截图；是否进入 Fenestra safe mode。

判定：
- 1–5 全正常 = 通过；
- 数字不出现但 State 为 `On … st1/2/3` = helper 未通过真机对象链（按 st 号定位）；
- `E<步>:<码>` = 初始化失败（不会破坏原厂代码，按步定位）；
- 花屏/崩溃 = 取卡回滚并回报现象。

## 判定标准 / 已知结论（2027-01-01）

- 用户真机回报：「实测通过，变焦定焦都可用，无触点镜头则显示为设定的焦段」→ 满足 1–4；第 5 项（真机重启持久化）及 ≥1000 mm 截断 / PZ / 录像隐藏等细项待后续确认。
