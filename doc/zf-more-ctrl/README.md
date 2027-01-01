# zf-more-ctrl diag1（2027-01-01）— 三合一 WLM 协作草案 / entry 快照诊断构建

> **协作目标**：把 **Shutter Shield（42-shutter-shield）+ QWERTY keyboard（43-qwerty-keyboard）+ Delete button（36-delete-button）** 合并为一个 Fenestra v1.0 native v4 WLM 插件 `zf-more-ctrl.wlm`。本 PR 当前提交的是 **diag1 诊断构建，不是最终三合一交付件**；欢迎协作者按 [COLLABORATION.md](COLLABORATION.md) 一起定位问题、补功能和验证。

**卡文件**：`zf-more-ctrl.wlm`（85,016 B，SHA-256 `82a47fd7701e5566e67ed4ed36f1ce8ebde85157f6b828087aafd5d95ee72ba3`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）
成品位置：[`../../dist/zf-more-ctrl/zf-more-ctrl.wlm`](../../dist/zf-more-ctrl/zf-more-ctrl.wlm) → 复制到卡 `A:\FENESTRA\zf-more-ctrl.wlm`（不要改名；模块 id `zf-more-ctrl` 由文件名派生；卡必须 **exFAT**）
**状态**：**DIAGNOSTIC DRAFT（三合一 WLM 协作中）— 真机问题未解决，仅用于采集入口快照，不建议日常启用**。本构建只有 QEMU 页面验证；未在本构建上做真机验证。

> 本构建基于 v5-minus-42 隔离构建（303 条 strict 记录，33,814 B；移除了 42-shutter-shield 的 18 条运行时记录），只新增 4 个入口只读快照并显示在插件页；**不改变补丁表与应用逻辑**。插件页标题为 `ZF More Ctrl diag1`（Version 行仍为 `zf-more-ctrl 1.0.0`）。

## 三块功能当前状态（摘要）

| 功能 | 当前状态 |
| --- | --- |
| Delete button（36） | 补丁记录已包含；未完成 UI/行为验收，本构建未重验 |
| QWERTY keyboard（43） | 补丁记录已包含（6 条 / 237 B）；本构建未重验 |
| Shutter Shield（42） | 18 条运行时记录已移除；开关仅写设置 cell，**无快门动作** |
| 共享菜单框架（30-menus / 28-localization / 31-settings） | 已包含；与 zf-vpmods 等不能同卡 |

详细协作任务、代码入口、构建与 QEMU 复跑边界见 [COLLABORATION.md](COLLABORATION.md)。

## 已知问题（先读）

1. **真机 A/B 两态交替（来自 v5-minus-42 真机反馈）**：
   - **A 态**：拨电源开关 ON 后约 1 s 出现实时预览；插件页显示 `ok 1/303 fail 1`、`shadow 0 pool 0`、`Error code 9 detail 3`、`Stage applying`。
   - **B 态**：关机→再开机后读写灯一直亮，屏幕 1 s 内亮起但**实时预览卡死**；约 10 s 后**快门自动关闭**；按一下快门后相机恢复，Fenestra 仍开启；插件页显示 `ok 303/303 fail 0`、`shadow 17 pool 22`、`Error none`、`Stage done`。
   - 再次关机→开机又回到 A 态；数轮开关机如此往复。根因尚未闭合。
2. **B 态全量应用后的预览卡死/约 10 s 快门自动关闭**：全量 303 条应用后出现；目前不能判定是 delete-button、QWERTY、30-menus/28-localization/31-settings 框架、early apply 时机还是其他启动路径所致。
3. **A 态 `ok 1` 是计数 bug**：entry 内 `run_apply()` 在第 3 条记录 precheck 失败后，代码仍置 `g_early_applied=1`，延后任务仍单独应用 `0xa028cd3c0`（pair1 重定向）并把 `g_applied` 加到 1。`ok 1` 不是“第 1 条成功”，且失败后仍留下不完整状态；本诊断构建保留此行为未修，以便观察原状。
4. **Shutter Shield 在本构建无效**：42-shutter-shield 的 18 条运行时记录（14 个代码站点 + 3 个 LIVE 槽 + `0xa028f0878` 槽覆盖）已移除；cave、数据块、事件页和 pair 表仍保留以避免悬空引用。插件页的 `Power-off shutter` / `Lens-change shutter` 两个开关仍显示并可写设置 cell（ID `0x06001e52` / `0x06001e53`），但**不会触发任何快门动作**。不要用本构建测试快门帘功能。
5. **关机→再开机慢约 20 s 黑屏**：此前 v5（321 条记录）真机看到 2 s 读卡灯 + 约 20 s 纯黑后恢复；早先把它归因于 42 运行时钩子的说法**已撤回/未获支持**。v5-minus-42 与 diag1 均未复测此时间。
6. **QWERTY / Delete 未在本构建重验**：本构建 QEMU 只验证了插件页与 303/303 状态；QWERTY 键盘、Delete 按钮的 UI/功能需另行真机确认（此前早期构建有 QWERTY QEMU 记录，见 01 报告）。
7. **不能与 zf-vpmods 或其他 zf-mods 框架插件同卡**：共享 30-menus / 28-localization / 31-settings / cave 地址，会重叠冲突；测试时卡上只保留本模块与 Fenestra 基础文件。
8. **仅 QEMU 验证**：本构建 QEMU 显示 `303/303 fail 0 / shadow 17 pool 22 / none / done`，以及诊断行 `E skip flag 0`、`E port3 00002c04 b6=0`、`E word 691e40b9`、`E page pa a15d96000 eq0`；QEMU 不代表真机（尤其不能模拟关机/恢复启动）。

## 插件页与诊断行

菜单：`Setup → WonderLantern → zf-more-ctrl`，标题 `ZF More Ctrl diag1`。上半屏仍是原有行：

- `Version`：`zf-more-ctrl 1.0.0`
- `Patches`：已应用/总数 与 fail 数
- `Pages`：shadow 池页数 / pool 已用
- `Error` / `Stage`：状态
- `Power-off shutter` / `Lens-change shutter`：占位开关（本构建无快门动作）

向下滚动后新增 4 行（在 `fenestra_native_entry` 开头、apply 之前读取，只读快照）：

| 行 | 含义 |
| --- | --- |
| `E skip` | 入口时 `[0xa035b46b8]`（W2 拷贝跳过标志，见报告；显示 `flag 0/1`） |
| `E port3` | 入口时 `[0x0d15100c]` 的 8 位十六进制值 + `b6=0/1`（bit 6） |
| `E word` | 入口时 `0x40396a98` 的 4 字节（按内存字节顺序显示：stock `691e40b9`，补丁值 `6aba1894`） |
| `E page` | `physical_page(0x40396000)` 的十六进制值 + `eq0/eq1`（是否等于 VA；eq0=direct 路径，eq1=identity/XIP 分支） |

## 使用与回填

按 [RUNBOOK.md](RUNBOOK.md) 操作：必须备份卡、确认 exFAT、确认卡上无其它 zf-mods 框架插件；出现卡死/超过 30 s 不恢复时拔电池并移除 wlm 回滚。请回填 A/B 两态的完整页面（含滚动后的 E 行）、开关机现象与耗时。协作任务与排查入口见 [COLLABORATION.md](COLLABORATION.md)。

## 实现与证据

- native v4 resident 模块（`entry_abi=2`，`required=0x3f0000`）；entry 内同步 apply，应用 303 条 strict 记录（33,814 B），`0xa028cd3c0` 记录延后 1500 ms。
- 诊断改动只增加 4 个 `volatile` 入口快照变量与 4 个 UI 行，不改 apply 逻辑。源码见 [`source/zf-more-ctrl/`](../../source/zf-more-ctrl/README.md)。
- QEMU 证据与截图：[01-port-report.md](01-port-report.md)、[`source/zf-more-ctrl/evidence/qemu-entrydiag.json`](../../source/zf-more-ctrl/evidence/qemu-entrydiag.json)。
- 截图：

| 图 | 说明 |
| --- | --- |
| ![插件页顶部](images/ui-entrydiag-page-top.png) | QEMU：标题 `ZF More Ctrl diag1`、`303/303 fail 0`、`shadow 17 pool 22`、`none`、`done` |
| ![诊断行](images/ui-entrydiag-diagnostics.png) | QEMU：滚动后 E skip / E port3 / E word / E page 行 |

## 回滚

关机 → 取卡 → 删除或改名卡上 `A:\FENESTRA\zf-more-ctrl.wlm`（例如 `.disabled`）→ 重新开机；若关机卡住，先拔电池恢复，再取卡移除/改名 wlm。插件不刷写固件、不改内部 NVM，移除 wlm 后重启即恢复原厂内存状态。
