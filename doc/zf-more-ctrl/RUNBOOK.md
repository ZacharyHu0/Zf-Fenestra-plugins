# zf-more-ctrl diag1 — 上机 / 回填 RUNBOOK（三合一 WLM 协作草案）

> 状态：**DIAGNOSTIC DRAFT / 协作中**。`dist` 当前是 diag1 诊断构建，不是最终三合一 WLM（Shutter Shield + QWERTY keyboard + Delete button）交付件；本 RUNBOOK 只用于采集入口快照与复现 A/B 状态。只改内存/页表，不刷固件、不改内部 NVM。协作目标与任务见 [COLLABORATION.md](COLLABORATION.md)。

## 一、需要哪些文件

| 文件 | 来源 | 放哪里 | 为什么 |
| --- | --- | --- | --- |
| `zf-more-ctrl.wlm`（85,016 B，sha256 `82a47fd7701e5566e67ed4ed36f1ce8ebde85157f6b828087aafd5d95ee72ba3`） | 本仓库 `dist/zf-more-ctrl/` | 卡 slot 0：`A:\FENESTRA\zf-more-ctrl.wlm` | 诊断插件本体；模块 id 由文件名派生，**不要改名** |
| （已有）`A:\FENESTRA\BOOT.BIN`、`PORTS\P_6891ED.BIN` | 卡上已有的 Fenestra v1.0 Zf C3.01 环境 | 不动 | 卡启动环境 |

前提：
- 卡必须是 **exFAT**（`zf-more-ctrl.wlm` 超过 FAT32 8.3 短名规则，FAT32 下会被跳过）。
- 相机必须为 Nikon Zf C3.01，Fenestra v1.0（`v1.0.0-zf-c301`）。
- **卡上只保留本模块**：先移除/改名旧的 `zf-more-ctrl.wlm`、所有 `zf-vpmods*` 以及其它 zf-mods 框架测试插件（共享地址会冲突）。Fenestra 基础文件不要动。

## 二、怎么操作（准备 → 拷贝 → 上机）

1. 相机完整关机，取出 slot 0 卡；把卡上 `A:\FENESTRA\` 整个目录备份到电脑。
2. 确认卡为 exFAT；核对 `zf-more-ctrl.wlm` 大小 85,016 B、SHA-256 `82a47fd7701e5566e67ed4ed36f1ce8ebde85157f6b828087aafd5d95ee72ba3`（可用 `certutil -hashfile zf-more-ctrl.wlm SHA256` 等）。
3. 把本仓库 `dist/zf-more-ctrl/zf-more-ctrl.wlm` 复制到卡 `A:\FENESTRA\zf-more-ctrl.wlm`（不要改名；移除同名旧版）。
4. 插回卡，开机；必要时在 `Setup → Fenestra → Modules` 确认 `zf-more-ctrl` 已启用（启用/禁用切换后按 Fenestra 要求重启）。
5. 进入 `Setup → WonderLantern → zf-more-ctrl`。页面标题必须是 **`ZF More Ctrl diag1`**（确认加载的是本诊断构建）。先记下页面上半屏所有行，再向下滚动记录四行诊断行，完整字段如下：
   - `Version` / `Patches` / `Pages` / `Error` / `Stage`
   - `Power-off shutter` / `Lens-change shutter`（本构建只是占位，无快门动作）
   - `E skip` / `E port3` / `E word` / `E page`
   - `Back`
6. **观察开关机两态**：按原本复现步骤做「关机 → 等几秒 → 再开机」，但如果出现黑屏或预览卡死，**至少等 30 秒**再判断卡死（此前 10 秒拔电池造成过误判）。记录每次开关机后的现象（秒数、读写灯、预览是否卡死、快门是否自动关闭、按快门是否恢复），并在 A、B 两态各拍一张包含全部行的照片/记录全部文本。
7. 若出现超过 30 秒仍无响应/黑屏：拔电池恢复，取卡把 `zf-more-ctrl.wlm` 改名 `.disabled` 或移出卡，停止测试并回报。

## 三、诊断行怎么读（回填时请照抄原文）

- `E skip`：模块 entry 开头读取 `[0xa035b46b8]`（W2 拷贝跳过标志），显示 `flag <数值>`；常见 `flag 0` / `flag 1`。
- `E port3`：entry 开头读取 `[0x0d15100c]`（8 位十六进制）并显示 `b6=<bit6>`；这是开机后早期快照值。
- `E word`：entry 开头（apply 之前）`0x40396a98` 的 4 字节，按地址顺序显示；stock 为 `691e40b9`，本插件补丁值为 `6aba1894`。
- `E page`：entry 开头 `AT S1E1R` 得到的 `physical_page(0x40396000)` 十六进制值，以及 `eq0/eq1`（PA 页是否等于 VA `0x40396000`）。`eq0` 表示走低 DDR direct 路径；`eq1` 表示 identity/XIP 分支。

## 四、结果需要回填什么

必填（A、B 两态都要；若只出现一态，也请注明）：
1. 本构建页面标题是否确认为 `ZF More Ctrl diag1`；`Version` 行原文。
2. 上半屏各行原文：`Patches` / `Pages` / `Error` / `Stage`（例如 `ok 1/303 fail 1` / `shadow 0 pool 0` / `code 9 detail 3` / `applying`，或 `ok 303/303 fail 0` / `shadow 17 pool 22` / `none` / `done`）。
3. 滚动后的四行原文：`E skip` / `E port3` / `E word` / `E page`。
4. 从拨电源开关到出现实时预览/屏幕亮起的秒数；是否有读写灯常亮、预览卡死、约 10 s 后快门自动关闭、按快门恢复。
5. 开关机具体操作：一次关机→开机（间隔几秒内/较久）、是否拔电池/取卡/重复开关机。
6. 若失败/卡死：等待了多久、是否拔电池恢复、是否出现 Fenestra safe mode、页面截图；`zf-more-ctrl.wlm` 的 SHA-256 比对结果。

判定思路（仅用于整理回填，不代替根因确认）：
- A 态若显示 `E word 6aba1894`（补丁值）且 `E skip flag 1`，支持「入口前低 DDR 已保留补丁」的方向；
- 若 B 态入口快照 `E word` 为 stock `691e40b9`，说明 B 轮 precheck 前该页确为 stock；需结合 `E skip` / `E port3` / `E page` 继续判别恢复路径；
- 若页面标题不是 `ZF More Ctrl diag1`，先确认卡上是本文件（不要用旧 `zf-more-ctrl.wlm`）。
- 任何无法恢复的卡死：立即回滚并回报；不要反复重试。

## 五、回滚

1. 尽可能正常关机；若关机无响应，拔电池恢复。
2. 取卡；删除或改名 `A:\FENESTRA\zf-more-ctrl.wlm`（例如 `.disabled`），保留其它 Fenestra 基础文件。
3. 重新开机；本模块不刷固件、不改内部 NVM，移除后重启即恢复。

> 如果是为了协助三合一构建，请先读 [COLLABORATION.md](COLLABORATION.md) §4 的任务清单；真机数据回填格式以本文件 §4 为准。
