# zf-focal-length v1（2027-01-01）— Live focal length（实时焦距显示）

**卡文件**：`zf-focal-length.wlm`（9,252 B，SHA-256 `c11b86bf6b68f92d6280cd1327035eab26c1063934dd009dcef1b7684bbd1c93`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-focal-length/zf-focal-length.wlm`](../../dist/zf-focal-length/zf-focal-length.wlm) → 复制到卡 `A:\FENESTRA\zf-focal-length.wlm`（不要改名；模块 id `zf-focal-length` 由文件名派生；需 **exFAT** 卡）  
**状态**：**已实测可用**（用户 2027-01-01 回报：变焦、定焦镜头都可用；无触点（非 CPU）镜头显示为设定的焦段）；离线校验 33/33 PASS + QEMU 端到端 PASS。

> **用户真机回报（2027-01-01）**：「实测通过，变焦定焦都可用，无触点镜头则显示为设定的焦段」。

## 它做什么

- 在**实时取景**（照片/视频待机）的变焦/焦距指示位置（Nikon 给电动变焦镜头显示焦距的同一位置）显示**当前镜头焦距**。
  - 50.0 mm → `50mm`，50.5 mm → `50.5mm`（有十分位时显示十分位）；**≥1000 mm 只显示整毫米**（避开 8 字节文本缓冲溢出）。
  - 焦距变化时自动重绘；不改动 Nikon 共享镜头信息与 PZ 计时器。
  - **无触点（非 CPU）镜头**：不编造焦距——若在相机「非 CPU 镜头数据」里登记过，显示已登记的焦段（与 Nikon 原厂显示一致）。
  - **默认开启**；可随时在插件页开关。

## 使用

- 菜单：`Setup → WonderLantern → zf-focal-length`，页面标题 **`focal length display`**，四行：
  - **Focal length display**（`FX_UI_SWITCH`，Off/On；默认 On）
  - **State**（`On`/`Off` + 当前焦距如 `50.0mm` / `non-CPU` / `-` + `st<helper stage>`；初始化失败显示 `E<步>:<码>`）
  - **Diag**（`A/B/C/H/X` 调用计数 + 偏好序号 `P<n>`；偏好出错为 `PE<步>:<码>`）
  - Back
- 插件本身的启用/禁用仍在 `Setup → Fenestra → Modules`（Fenestra 通用流程）。开关 Off 只改变显示行为（回到出厂外观），不卸载补丁；移动/删除 wlm 后下次开机恢复原厂代码。
- 选择保存**在卡上**：`A:\FENESTRA\zf-focal-pref0.bin` / `zf-focal-pref1.bin`（双槽 20 B 记录：`FLPF` magic + version + sequence + index + FNV-1a 校验；切换时写另一槽并回读校验）。
  **注意**：Nikon 的「重设所有设定」不会清这两个卡上文件（上游 zf-mods 版会回 On；本插件不会）。

## 实现要点（Fenestra v1.0）

单文件 **native v4** 模块（EL1 常驻，`entry_abi=2`，`--required 0x3f0000`，`--optimize z`，9,252 B）。

- **3 个 4 B 代码站点**经 `camera.nor.redirect/v1` **一次原子批**打补丁（原像/替换 SHA-256 钉死）：
  - `0x40428af4`：`ldrb w9,[x8,#0x31a]` → `b 0x48300000`（绘制路径 A 蹦床）
  - `0x4044335c`：`b.ne 0x404433dc` → `b 0x4830006c`（状态/变更检测 B 蹦床）
  - `0x4044342c`：`tbz w23,#1,0x40443450` → `b 0x483000e8`（显示判定 C 蹦床）
- **洞穴页**：`core.memory` 分配 8,191 B → 4K 对齐 → `rtos.mappings` 映射到固定 VA **0x48300000**（属性 `0xE` = RWX；`rtos.mappings` 的低两位是权限：2=RWX、3=RX），内含 A/B/C 蹦床 + 焦距 helper（`src/v1.0/cave.S`）。
  映射前后用 `core.machine` 做 cache/I-cache 维护，用 `core.translation` AT 探测确认映射成功后才打补丁。
- **State** 与洞穴同页（`0x48300800`）：`enabled / last / a_calls / b_calls / c_calls / b_changes / stage / h_calls / err_stage / err_rc / progress / diag_attrs / diag_pa_lo / diag_pa_hi`。
- **helper 链**（照上游 `0x408f51d4`）：校验视图对象 `[0xa033749d0]`（+0x54==3、+0xd0==1）与数据对象 `[0xa03401c20]` 的数组项（`[S]==0x061d0005` 等）；
  `[0xa046e6d1c]` 偶数且 ≤4（非 CPU 镜头协议）→ 返回 `-1`（交回 stock 显示已登记焦段）；否则读 `[0xa0297ba84]`（0.1 mm，上限 99990）。
- **关闭语义**：`enabled=0` 时 B 蹦床仍会把 `last` 归 0 并触发一次「变化分支」，让 stock OSD 项状态机复位（不残留可见项/不显示 `0mm`）；A/C 直接走 stock 路径。
- 不写 stock 全局、不写 Nikon NVM、不安装 hook 槽；不与 zf-mf-conf（洞穴 VA 0x48200000）/zf-batt-num/zf-shutter-count 共享地址。

## 与上游（QHXWL/zf-mods 29-focal-length）的差异

- 上游是 EG 二进制补丁集（3 站点 + 904 B 洞穴 + 1760 B 菜单数据块）并把开关注入原厂设定菜单「电池信息」上方（走 zf-mods 菜单框架，在 Fenestra v1.0 下不显示，见 zf-more-ctrl 报告）。本插件不复刻菜单框架，开关放 Fenestra 插件页 `WonderLantern → zf-focal-length`。
- 上游开关槽 `0x06000e20` / cell `0xa03e4e120` 不再使用；`enabled` 存于 State 并持久化到卡上偏好文件。
- 「Reset all settings 回 On」不成立（见上）。
- 核心显示逻辑（A/B/C 站点行为、≥1000 mm 截断、非 CPU 镜头返回 -1）与上游一致。

## 验证

- **真机（用户回报 2027-01-01）**：变焦、定焦镜头均可用；无触点镜头显示为设定的焦段。
- **离线校验**（33 项全 PASS）：`source/zf-focal-length/evidence/verify_receipt.json`
  （包校验、entry_abi=2、identity、分支编码/可达、原像/替换 SHA-256、模板在包内、55 段 Fenestra 保护区间无重叠、无未定义符号、无 FP/NEON、id 唯一）。
- **QEMU（Fenestra v1.0 卡启动，`evidence/qemu/qemu-verification.json`）**：
  - 无模块对照：取景只有 (hand) 图标、无数字；装模块：**50mm**（`zf-lens-settings=50:100`）；`85:100` → **85mm**。
  - 菜单：WonderLantern 列出 `zf-focal-length` → 页面 `focal length display`（`State: On 50.0mm st6`、`Diag: A1 B9 C1 H10 X1 P0`）。
  - 切 Off：`enabled=0 last=0 b_changes=2`、写 `ZF-FOCAL-PREF0.BIN`(seq1 index0)、退出菜单取景恢复出厂外观。
  - 同一卡重启（清异常关机标志 `B_6891ED.FLG` 后）：`enabled=0` 从 pref0 读回、取景无数字；再切回 On：`enabled=1 last=500`、写 `ZF-FOCAL-PREF1.BIN`(seq2 index1)、取景恢复 **50mm**。
- 截图（QEMU）：见下方 images/ 与 [02 报告](02-design-and-verification.md)。

| 图 | 说明 |
| --- | --- |
| ![WonderLantern 列表](images/ui-wonderlantern-zf-focal-length.png) | `Setup → WonderLantern` 列表出现 `zf-focal-length` |
| ![插件页](images/ui-page-focal-length-display.png) | 插件页：Focal length display / State / Diag / Back |
| ![开关 Off 后](images/ui-switch-off.png) | 开关切 Off（State Off，Diag P1） |
| ![取景 50mm](images/liveview-50mm.png) | 取景：手掌图标旁显示 `50mm`（对照见下） |
| ![无模块对照](images/liveview-control-no-number.png) | 无模块对照：只有手掌图标、无数字 |
| ![取景 85mm](images/liveview-85mm.png) | 镜头模型 85 mm → `85mm` |
| ![Off 后取景](images/liveview-off-stock-appearance.png) | 关掉开关后取景恢复出厂外观 |
| ![持久化重启](images/liveview-persist-off-reboot.png) | 同一卡重启：`enabled=0`（pref0 读回），取景无数字 |
| ![重新开启](images/liveview-reenabled-50mm.png) | 再切回 On：`enabled=1`，取景恢复 `50mm` |

### 未在真机单独确认的细项

- ≥1000 mm 整毫米截断；Power Zoom 镜头优先；电影录制中隐藏 / clean DISP 页隐藏；真机正常关机后的开关持久化（QEMU 已测）。

## 回滚

关机 → 取卡 → 删除 `A:\FENESTRA\zf-focal-length.wlm`（可同时删 `zf-focal-pref0/1.bin`）→ 开机。插件不改固件，移走即恢复原样。

## 源码与收据

- 源码/构建/校验：[`source/zf-focal-length/`](../../source/zf-focal-length/README.md)（`src/v1.0/{cave.S, zf_focal.c, focal_patch.h}`；`tools/{gen_cave.py, build.py, verify.py, analyze_upstream.py, qemu_run.py}`）
- 上游解码收据：[`source/zf-focal-length/evidence/upstream_decode.json`](../../source/zf-focal-length/evidence/upstream_decode.json)
- 移植/设计报告：[01-port-report.md](01-port-report.md)、[02-design-and-verification.md](02-design-and-verification.md)
