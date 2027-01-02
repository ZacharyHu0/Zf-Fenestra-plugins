# zf-focal-length v2（2027-01-02）— Live focal length（实时焦距显示）+ 定焦隐藏

**卡文件**：`zf-focal-length.wlm`（**9,752 B**，SHA-256 `c0152d5e6bc2fef6d7b99b31209b0485ce99d64552d5232fd43fa7b5ff552b2e`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[../../dist/zf-focal-length/zf-focal-length.wlm](../../dist/zf-focal-length/zf-focal-length.wlm) → 复制到卡 `A:\FENESTRA\zf-focal-length.wlm`（不要改名；模块 id `zf-focal-length` 由文件名派生；需 **exFAT** 卡）  
**状态**：**v2 离线校验 37/37 PASS + QEMU 端到端 PASS，真机待测**；v1 基础显示已由用户 2027-01-01 真机确认（变焦、定焦镜头都可用；无触点（非 CPU）镜头显示为设定的焦段）。

> **v1 用户真机回报（2027-01-01）**：「实测通过，变焦定焦都可用，无触点镜头则显示为设定的焦段」。  
> **v2 新增（2027-01-02）**：定焦镜头上默认关闭焦距显示（`Hide on prime lens` 开关默认 On），该选择带记忆（卡上双槽 pref，冷/热重启不丢失）；页面 State 行显示 `Pass-through` / `Active`（隐藏定焦时 `Active (hide on prime)`）。

## 它做什么

- 在**实时取景**（照片/视频待机）的变焦/焦距指示位置（Nikon 给电动变焦镜头显示焦距的同一位置）显示**当前镜头焦距**。
  - 50.0 mm → `50mm`，50.5 mm → `50.5mm`（有十分位时显示十分位）；**≥1000 mm 只显示整毫米**。
  - **无触点（非 CPU）镜头**：不编造焦距——若在相机「非 CPU 镜头数据」里登记过，显示已登记的焦段（与 Nikon 原厂显示一致，State=`Pass-through`）。
  - **Focal length display** 开关默认 On。
- **Hide on prime lens（v2，默认 On）**：定焦镜头（原厂解析 0x2870 镜头数据中「最短焦代码 == 最长焦代码」，与原厂镜头名格式化用的字段 0x1fb / 0x1fc 同源）不显示焦距数字；变焦镜头（min != max）照常显示并随变焦环变化。
  - 无法判定时（非 CPU 镜头、mode!=1、字段为 0）保持原显示行为，不会误隐藏。
  - 开关切 Off 后定焦镜头也显示焦距。

## 使用

- 菜单：`Setup → WonderLantern → zf-focal-length`，页面标题 **`focal length display`**，五行：
  - **Focal length display**（`FX_UI_SWITCH`，Off/On；默认 On）
  - **Hide on prime lens**（`FX_UI_SWITCH`，Off/On；默认 On）
  - **State**：`Pass-through`（主开关 Off / 未取得焦距 / 非 CPU 交回原厂路径）、`Active`（正在控制显示）、`Active (hide on prime)`（正在隐藏定焦；完整 `Active (hide on prime lens)` 28 字符超出 UI 宽度会截断，故后缀用 22 字符版本）；初始化失败仍显示 `E<步>:<码>`
  - **Diag**：`A/B/C/H/X` 调用计数 + 偏好序号 `P<n>` + 镜头类别 `Lp`（定焦）/ `Lz`（变焦）/ `L-`（未知）；偏好出错 `PE<步>:<码>`
  - Back
- 选择器：打开时高亮**当前值**（On/Off）；不移动光标直接按 OK 只确认当前值、不翻转、不写 pref。
- 插件本身的启用/禁用仍在 `Setup → Fenestra → Modules`。开关 Off 只改变显示行为（回到出厂外观），不卸载补丁；移动/删除 wlm 后下次开机恢复原厂代码。
- 选择保存**在卡上**：`A:\FENESTRA\zf-focal-pref0.bin` / `zf-focal-pref1.bin`。
  - v2 记录 20 B：`FLPF` magic + version(2) + sequence + flags + FNV-1a 校验；`flags bit0=Focal length display, bit1=Hide on prime lens`。
  - 切换任一开关时写另一槽（seq+1）、close 后立即回读比对；重启后从卡恢复。
  - 从 v1 升级：旧 v1 记录（flags<=1）自动迁移，保留原开关、新开关取默认 On；删掉两个 pref 文件可重置回默认（两个开关都 On）。
  - **注意**：Nikon 的「重设所有设定」不会清这两个卡上文件（上游 zf-mods 版会回 On；本插件不会）。

## 实现要点（Fenestra v1.0）

单文件 **native v4** 模块（EL1 常驻，`entry_abi=2`，`--required 0x3f0000`，`--optimize z`，9,752 B；模板 992 B）。

- **3 个 4 B 代码站点**经 `camera.nor.redirect/v1` **一次原子批**打补丁（原像/替换 SHA-256 钉死）：
  - `0x40428af4`：`ldrb w9,[x8,#0x31a]` → `b 0x48300000`（绘制路径 A 蹦床）
  - `0x4044335c`：`b.ne 0x404433dc` → `b 0x4830006c`（状态/变更检测 B 蹦床）
  - `0x4044342c`：`tbz w23,#1,0x40443450` → `b 0x483000e8`（显示判定 C 蹦床）
- **洞穴页**：`core.memory` 分配 8,191 B → 4K 对齐 → `rtos.mappings` 映射到固定 VA **0x48300000**（属性 `0xE` = RWX）；映射前后用 `core.machine` 做 cache/I-cache 维护，用 `core.translation` AT 探测确认映射成功后才打补丁。
- **State** 与洞穴同页（`0x48300800`）：`enabled / last / a_calls / b_calls / c_calls / b_changes / stage / h_calls / err_stage / err_rc / progress / diag_attrs / diag_pa_lo / diag_pa_hi / hide_prime(0x3c) / lens_class(0x40) / min_code(0x44) / max_code(0x48)`。
- **helper 链**（照上游 `0x408f51d4`）：校验视图对象 `[0xa033749d0]`（+0x54==3、+0xd0==1）与数据对象 `[0xa03401c20]` 的数组项（`[S]==0x061d0005` 等）；
  `[0xa046e6d1c]` 偶数且 ≤4（非 CPU 镜头协议）→ 返回 `-1`（交回 stock 显示已登记焦段）；否则读 `[0xa0297ba84]`（0.1 mm，上限 99990）。
- **镜头类别判定（v2，直接读原厂已解析的 0x2870 镜头缓冲区，无 BL/无栈帧）**：
  - 原厂依据：镜头名格式化 `FUN_4103b2b4` 从数据块 `0xa02b2b8f0`（8 个字段 id：`0x1e5,0x1fb,0x1fc,0x1e3,0x1e7,0x1e6,0x1f9,0x1ff`）取 `0x1fb` / `0x1fc`，查焦距表比较后选 `%gmm` 或 `%g-%gmm`；
    字段 getter `0x41067d10(id)` → `0x410687e0`：表 `0xa02b2e248 + id*0x28`，ids `0x1f7/0x1fb/0x1fc` 映射 buffer 4 偏移 `0x10/0x14/0x15`（`0x410689ec` 单字节读），要求 `mode [0xa04706b44]==1`；buffer 4 基址 = `0xa046fc540 + 0x3f74 + ([0xa046f8500]&1)*0x104` = `0xa047004b4 + flag*0x104`。
  - cave 直接读：`mode==1` 时 `min=buf[0x14]`、`max=buf[0x15]`；两者非 0 才分类（`min!=max` → 1 变焦；`min==max` → 2 定焦），否则 class 0 未知。
  - `class==2 && hide_prime!=0` → helper 返回 0（stage 7，State `Active (hide on prime)`）；否则返回焦距（stage 6，State `Active`）。
- **关闭语义**：`enabled=0` 时 B 蹦床仍会把 `last` 归 0 并触发一次「变化分支」，让 stock OSD 项状态机复位（不残留可见项/不显示 `0mm`）；A/C 直接走 stock 路径。
- 不写 stock 全局、不写 Nikon NVM、不安装 hook 槽；不与 zf-mf-conf（洞穴 VA 0x48200000）/zf-batt-num/zf-shutter-count 共享地址。

## 与上游（QHXWL/zf-mods 29-focal-length）的差异

- 上游是 EG 二进制补丁集（3 站点 + 904 B 洞穴 + 1760 B 菜单数据块）并把开关注入原厂设定菜单「电池信息」上方（走 zf-mods 菜单框架，在 Fenestra v1.0 下不显示）。本插件不复刻菜单框架，开关放 Fenestra 插件页 `WonderLantern → zf-focal-length`。
- 上游开关槽 `0x06000e20` / cell `0xa03e4e120` 不再使用；`enabled` / `hide_prime` 存于 State 并持久化到卡上偏好文件。
- v2 新增的 **Hide on prime lens**（定焦隐藏）、State/Diag 状态文案与直接读镜头缓冲区的判定为本仓库扩展，上游没有。
- 「Reset all settings 回 On」不成立（见上）。
- 核心显示逻辑（A/B/C 站点行为、≥1000 mm 截断、非 CPU 镜头返回 -1）与上游一致。

## 验证

- **离线校验**（37 项全 PASS）：`source/zf-focal-length/evidence/verify_receipt.json`
  （包校验、entry_abi=2、identity、分支编码/可达、原像/替换 SHA-256、模板在包内、55 段 Fenestra 保护区间无重叠、无 BL、直读镜头缓冲区常量、State/Diag 文案、无未定义符号、无 FP/NEON、id 唯一）。
- **v2 最终构建 QEMU（`evidence/qemu/hide-prime-verification.json`）**：
  - 全新卡默认：页面两开关 On、`State Active (hide on prime)`（完整显示）、`Diag … P0 Lp`；两个选择器打开都高亮当前值 On，直接按 OK 不翻转、不写 pref；取景无数字。
  - `Hide on prime lens` 切 Off（up+OK）：`State Active`、`Diag … P1 Lp`；退出菜单取景显示 **50mm**。
  - 同卡重启：`pref0 seq1 flags=1` 恢复 `hide_prime=0`，State Active / P1 Lp；切回 On → P2；退出菜单取景隐藏。
  - 再重启：`pref1 seq2 flags=3` 恢复 `hide_prime=1`，`State Active (hide on prime)` / P2 Lp，取景隐藏。
  - 主开关 `Focal length display` 切 Off：页面 Hide 仍 On、`State Pass-through`、`Diag … P1 Lp`；退出菜单取景恢复原厂外观（无数字）；`pref0 seq1 flags=2`（enabled=0, hide_prime=1）。
  - **变焦分支**：QEMU 的 nikon-zf 模型强制 `zf_profile={true,50,100}` 且 `zf_lens_profile_reply` 把 0x2870 的 payload[20]/[24]/[25] 都写为 `code(focal)`（80/80），自然带不出 min!=max；用 GDB 断点在 helper 读字节处注入 24/183（模型声明的 10–1000 mm 默认变焦代码）→ `class=1, stage=6, last=500`，即使 `hide_prime=1` 取景仍显示 **50mm**。
  - 负结果：直接内存补丁会被原厂周期性 0x2870 轮询写回（`run-hp4/hp5`），留档于收据。
- **v1 真机（用户回报 2027-01-01）**：变焦、定焦镜头均可用；无触点镜头显示为设定的焦段。
- **v1 QEMU**（`evidence/qemu/qemu-verification.json`）：无模块对照只有 (hand) 图标；装模块 50mm / 85mm；开关 Off 回出厂外观；pref0/pref1 双槽持久化。
- **界面与取景截图（QEMU，最终构建）**：

| 图 | 说明 |
| --- | --- |
| ![WonderLantern 列表](images/ui-wonderlantern-zf-focal-length.png) | `Setup → WonderLantern` 列表出现 `zf-focal-length` |
| ![v2 插件页](images/ui-page-v2-default-on.png) | v2 插件页默认：两开关 On、`State Active (hide on prime)`、`Diag P0 Lp` |
| ![定焦选择器](images/ui-hide-picker.png) | `Hide on prime lens` 选择器：打开时高亮当前值 On |
| ![Hide Off 页面](images/ui-page-hide-off-50mm.png) | 切 Off：`State Active`、`Diag P1 Lp` |
| ![Off 后取景](images/liveview-hide-off-prime-50mm.png) | 切 Off 后定焦显示 `50mm` |
| ![重启保持 Off](images/ui-page-reboot-off.png) | 重启后保持 Off：`State Active`、`Diag P1 Lp` |
| ![重启 Off 取景](images/liveview-reboot-off-50mm.png) | 重启后 Off 持久化显示 `50mm`（v2 先前构建，行为同） |
| ![主开关 Off Pass-through](images/ui-page-pass-through.png) | 主开关 Off：`State Pass-through`、`Diag P1 Lp`；取景恢复原厂外观 |
| ![重启保持 On](images/ui-page-reboot-on.png) | 重启后保持 On：`State Active (hide on prime)`、`Diag P2 Lp` |
| ![定焦隐藏](images/liveview-prime-hidden.png) | 定焦隐藏（默认/重启 On）：只有手掌图标、无数字 |
| ![变焦分支显示](images/liveview-zoom-class-show-50mm.png) | 变焦分支（断点注入 24/183）：显示 `50mm` |
| ![v1 插件页](images/ui-page-focal-length-display.png) | v1 插件页（历史） |
| ![开关 Off 后](images/ui-switch-off.png) | v1 开关切 Off |
| ![取景 50mm](images/liveview-50mm.png) | v1 取景 50mm（历史） |
| ![无模块对照](images/liveview-control-no-number.png) | 无模块对照：只有手掌图标、无数字 |
| ![取景 85mm](images/liveview-85mm.png) | 镜头模型 85 mm → `85mm` |
| ![Off 后取景](images/liveview-off-stock-appearance.png) | 关掉开关后取景恢复出厂外观 |
| ![持久化重启](images/liveview-persist-off-reboot.png) | v1 同一卡重启：`enabled=0` 读回 |
| ![重新开启](images/liveview-reenabled-50mm.png) | v1 再切回 On：重新显示 50mm |

### 未在真机单独确认的细项

- **v2**：真机定焦默认隐藏、State/Diag 文案、Hide 开关 Off/On、冷/热重启记忆（QEMU 已测整机重启循环；真机 card.files 落盘、冷/热重启与真实镜头 min/max 上报仍需实测）；变焦镜头在 QEMU 只能靠断点注入验证，真机变焦行为待测。
- v1 遗留：≥1000 mm 整毫米截断；Power Zoom 镜头优先；电影录制中隐藏 / clean DISP 页隐藏。

## 回滚

关机 → 取卡 → 删除 `A:\FENESTRA\zf-focal-length.wlm`（可同时删 `zf-focal-pref0/1.bin`）→ 开机。插件不改固件，移走即恢复原样。

## 源码与收据

- 源码/构建/校验：[source/zf-focal-length/](../../source/zf-focal-length/README.md)（`src/v1.0/{cave.S, zf_focal.c, focal_patch.h}`；`tools/{gen_cave.py, build.py, verify.py, analyze_upstream.py, qemu_run.py}`）
- 上游解码收据：[source/zf-focal-length/evidence/upstream_decode.json](../../source/zf-focal-length/evidence/upstream_decode.json)
- 移植/设计报告：[01-port-report.md](01-port-report.md)、[02-design-and-verification.md](02-design-and-verification.md)（v2 见 §9）
