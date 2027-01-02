# zf-focal-length v3（2027-01-02）— Live focal length（实时焦距显示）+ 定焦隐藏

**卡文件**：`zf-focal-length.wlm`（**9,736 B**，SHA-256 `1794deaac7b0bab3911e3b178d56cde3483d74841529633abdd10b10f475cb0a`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[../../dist/zf-focal-length/zf-focal-length.wlm](../../dist/zf-focal-length/zf-focal-length.wlm) → 复制到卡 `A:\FENESTRA\zf-focal-length.wlm`（不要改名；模块 id `zf-focal-length` 由文件名派生；需 **exFAT** 卡）  
**状态**：**已实测可用（DEVICE CONFIRMED，2027-01-02 用户回报「实现了，成功」）**；离线校验 37/37 PASS + QEMU 端到端 PASS；v1 基础显示已由用户 2027-01-01 确认。

> **v1 用户真机回报（2027-01-01）**：「实测通过，变焦定焦都可用，无触点镜头则显示为设定的焦段」。  
> **v2 真机失败（2027-01-02）**：定焦仍显示、Diag `L-`（lens_class=0）；根因是真机镜头数据 mode=2，而 v2 读的字段 0x1fb/0x1fc 只在 mode 1 有效。  
> **v3 修复（2027-01-02）**：改读原厂焦段缓存全局 `0xa0297ba90` / `0xa0297ba94`（与 mode 无关）；真机只读确认定焦 40mm 为 400/400（等值）、变焦为 240/1200（不等）；**用户真机实测通过（「实现了，成功」）**。

## 它做什么

- 在**实时取景**（照片/视频待机）的变焦/焦距指示位置显示**当前镜头焦距**：50.0 mm → `50mm`，50.5 mm → `50.5mm`，**≥1000 mm 只显示整毫米**；**Focal length display** 开关默认 On。
- **Hide on prime lens（默认 On）**：定焦镜头不显示焦距数字；变焦镜头照常显示并随变焦环变化。
  - 判定：读原厂焦段缓存全局 `0xa0297ba90`（最短焦，0.1 mm）与 `0xa0297ba94`（最长焦，0.1 mm）；`lo==hi>0` → 定焦；`lo!=hi` → 变焦；任一为 0/超界 → 未知（不隐藏）。
  - 无触点（非 CPU）镜头保持原厂行为：显示已登记焦段（State `Pass-through`）。

## 使用

- 菜单：`Setup → WonderLantern → zf-focal-length`，页面标题 **`focal length display`**，五行：
  - **Focal length display**（`FX_UI_SWITCH`，Off/On；默认 On）
  - **Hide on prime lens**（`FX_UI_SWITCH`，Off/On；默认 On）
  - **State**：`Pass-through`（主开关 Off / 未取得焦距 / 非 CPU）、`Active`（正在控制显示）、`Active (hide on prime)`（正在隐藏定焦；完整 `Active (hide on prime lens)` 28 字符超出 UI 宽度会被截断，故后缀用 22 字符版本）；初始化失败仍显示 `E<步>:<码>`
  - **Diag**：`A/B/C/H/X` 调用计数 + 偏好序号 `P<n>` + 镜头类别 `Lp`（定焦）/ `Lz`（变焦）/ `L-`（未知）；偏好出错 `PE<步>:<码>`
  - Back
- 选择器：打开时高亮**当前值**（On/Off）；不移动光标直接按 OK 只确认当前值、不翻转、不写 pref。
- 插件启用/禁用仍在 `Setup → Fenestra → Modules`；开关 Off 只改显示行为，不卸载补丁；移走 wlm 后下次开机恢复原厂代码。
- 选择保存在卡上 `A:\FENESTRA\zf-focal-pref0.bin` / `zf-focal-pref1.bin`（20 B：`FLPF` magic + version(2) + sequence + flags + FNV-1a 校验；`flags bit0=Focal length display, bit1=Hide on prime lens`；双槽轮流写并回读校验；重启后恢复；v1 旧记录自动迁移（新开关取默认 On），删掉两个文件回到默认）。Nikon「重设所有设定」不会清这两个文件。

## 实现要点（Fenestra v1.0）

单文件 **native v4** 模块（EL1 常驻，`entry_abi=2`，`--required 0x3f0000`，`--optimize z`，9,736 B；模板 976 B）。

- **3 个 4 B 代码站点**经 `camera.nor.redirect/v1` 一次原子批打补丁（原像/替换 SHA-256 钉死）：`0x40428af4` / `0x4044335c` / `0x4044342c` → 跳 `0x48300000` / `0x4830006c` / `0x483000e8`（A/B/C 蹦床）。
- **洞穴页**：`core.memory` 分配 8,191 B → 4K 对齐 → `rtos.mappings` 映射固定 VA **0x48300000**（属性 `0xE`=RWX）；`core.machine` 清 cache/I-cache，`core.translation` AT 探测确认映射成功后才打补丁。
- **State** @ `0x48300800`：magic/enabled/last/a_calls/b_calls/c_calls/b_changes/stage/h_calls/err_stage/err_rc/progress/diag_attrs/diag_pa_lo/diag_pa_hi/hide_prime(0x3c)/lens_class(0x40)/min_code(0x44)/max_code(0x48，v3 起为 0.1mm 焦段值)。
- **helper**：校验视图对象 `[0xa033749d0]`、数据对象 `[0xa03401c20]` 数组项；`[0xa046e6d1c]` 偶数且 ≤4（非 CPU）→ 返回 -1（stock 显示已登记焦段）；否则读 focal `[0xa0297ba84]`（0.1mm，上限 99990）。
- **定焦/变焦判定（v3）**：直接读 `[0xa0297ba90]`(lo) / `[0xa0297ba94]`(hi)（原厂 `0x4103c3cc` 维护：默认分支用字段 0x1fb/0x1fc；case 1 分支用字段 0x95/0x94 与 0x93/0x92——选择子 `[x29]` 与 mode 的直接关系未追溯属推断，但该分支字段均为 tag=1/仅 mode!=1 有效，真机 mode=2 读值 40/0 与全局 400/400 吻合）。`class==2 && hide_prime` → 返回 0（stage 7，State `Active (hide on prime)`）。
- **关闭语义**：`enabled=0` 时 B 蹦床把 `last` 归 0 并走一次变化分支，让 stock OSD 状态机复位；A/C 走 stock 路径。
- 不写 stock 全局、不写 Nikon NVM、不装 hook 槽；不与 zf-mf-conf（VA 0x48200000）/zf-batt-num/zf-shutter-count 共享地址。

## 与上游（QHXWL/zf-mods 29-focal-length）的差异

- 开关放 Fenestra 插件页 `WonderLantern → zf-focal-length`（上游注入原厂菜单，在 Fenestra v1.0 下不显示）；上游开关槽 `0x06000e20`/`0xa03e4e120` 不再使用，改存 State 并持久化到卡上 pref。
- v2 新增的 **Hide on prime lens**、State/Diag 文案与 v3 的焦段缓存全局判定为本仓库扩展。
- 「Reset all settings 回 On」不成立；核心显示逻辑（站点行为、≥1000 mm 截断、非 CPU 返回 -1）与上游一致。

## 验证

- **真机实测通过（2027-01-02 用户回报「实现了，成功」）**：v3 定焦默认隐藏、变焦照常显示、重启记忆均已确认。
- **真机只读联机检查（Fenestra USB Debug，只读，writes=0/native_calls=0）**：NIKKOR Z 40mm f/2：mode=2、lo=hi=400（40.0mm，定焦）；变焦镜头：mode=2、lo=240（24.0mm）、hi=1200（120.0mm，不等 → 变焦）。证据在 `source/zf-focal-length/evidence/device/`。
- **离线校验**（37 项全 PASS）：`source/zf-focal-length/evidence/verify_receipt.json`（包校验、entry_abi=2、identity、分支/原像/替换 SHA-256、模板在包内、55 段保护区间无重叠、无 BL、焦段全局常量、State/Diag 文案、无未定义符号、无 FP/NEON、id 唯一）。
- **v3 QEMU（`evidence/qemu/v3-verification.json`）**：
  - 全新卡：`focal_lo=focal_hi=500`，页面两开关 On、`State Active (hide on prime)`、`Diag P0 Lp`，取景无数字；
  - `Hide on prime lens` 切 Off：`State Active`、`Diag P1 Lp`，取景显示 **50mm**；
  - 同卡重启恢复 Off → 切回 On（P2）→ 隐藏；再重启恢复 On（`State Active (hide on prime)`/`Diag P2 Lp`）仍隐藏；
  - 变焦分支：GDB 断点在 `0x483002f8` 注入 lo=240/hi=700 → class=1、stage=6、last=500，取景显示 **50mm**（hide_prime=1）；
  - 主开关 `Focal length display` 切 Off：`State Pass-through`、Hide 仍 On、取景恢复原厂外观。
- **v1 真机（2027-01-01 用户回报）**：变焦/定焦可用，无触点镜头显示设定焦段。
- **界面与取景截图（v3 最终构建）**：

| 图 | 说明 |
| --- | --- |
| ![WonderLantern 列表](images/ui-wonderlantern-zf-focal-length.png) | `Setup → WonderLantern` 列表出现 `zf-focal-length` |
| ![v3 插件页默认](images/ui-page-v3-default.png) | v3 插件页默认：两开关 On、`State Active (hide on prime)`、`Diag P0 Lp` |
| ![定焦选择器](images/ui-hide-picker.png) | `Hide on prime lens` 选择器：打开高亮当前值 On |
| ![Hide Off 页面](images/ui-page-hide-off-50mm.png) | 切 Off：`State Active`、`Diag P1 Lp` |
| ![Hide Off 取景](images/liveview-hide-off-prime-50mm.png) | 切 Off 后定焦显示 `50mm` |
| ![重启保持 Off](images/ui-page-reboot-off.png) | 重启后保持 Off：`State Active`、`Diag P1 Lp` |
| ![重启保持 On](images/ui-page-reboot-on.png) | 重启后保持 On：`State Active (hide on prime)`、`Diag P2 Lp` |
| ![定焦隐藏](images/liveview-prime-hidden.png) | 定焦隐藏（默认/重启 On）：只有手掌图标、无数字 |
| ![变焦分支显示](images/liveview-zoom-class-show-50mm.png) | 变焦分支（断点注入 lo=240/hi=700）：显示 `50mm` |
| ![主开关 Off Pass-through](images/ui-page-pass-through.png) | 主开关 Off：`State Pass-through`、`Diag P3 Lp`；取景恢复原厂外观 |
| ![重启 Off 取景（v2 构建）](images/liveview-reboot-off-50mm.png) | 重启后 Off 持久化显示 `50mm`（v2 先前构建，行为同） |
| ![v1 插件页](images/ui-page-focal-length-display.png) | v1 插件页（历史） |
| ![v1 开关 Off](images/ui-switch-off.png) | v1 开关切 Off（历史） |
| ![v1 取景 50mm](images/liveview-50mm.png) | v1 取景 50mm（历史） |
| ![无模块对照](images/liveview-control-no-number.png) | 无模块对照：只有手掌图标、无数字 |
| ![取景 85mm](images/liveview-85mm.png) | 镜头模型 85 mm → `85mm` |
| ![Off 后取景](images/liveview-off-stock-appearance.png) | 关掉开关后取景出厂外观 |
| ![持久化重启](images/liveview-persist-off-reboot.png) | v1 同卡重启：`enabled=0` 读回 |
| ![重新开启](images/liveview-reenabled-50mm.png) | v1 再切回 On：恢复 50mm |

### 未在真机单独确认的细项

- v1 遗留：≥1000 mm 整毫米截断；Power Zoom 镜头优先；电影录制中隐藏 / clean DISP 页隐藏。

## 回滚

关机 → 取卡 → 删除 `A:\FENESTRA\zf-focal-length.wlm`（可同时删 `zf-focal-pref0/1.bin`）→ 开机。插件不改固件，移走即恢复原样。

## 源码与收据

- 源码/构建/校验：[source/zf-focal-length/](../../source/zf-focal-length/README.md)（`src/v1.0/{cave.S, zf_focal.c, focal_patch.h}`；`tools/{gen_cave.py, build.py, verify.py, analyze_upstream.py, qemu_run.py}`）
- 上游解码收据：[source/zf-focal-length/evidence/upstream_decode.json](../../source/zf-focal-length/evidence/upstream_decode.json)
- 移植/设计报告：[01-port-report.md](01-port-report.md)、[02-design-and-verification.md](02-design-and-verification.md)（v3 见 §10）
