# zf-more-ctrl diag1 — 移植与诊断报告（2027-01-01）

> 本报告记录 zf-more-ctrl 三合一 WLM（Shutter Shield + QWERTY keyboard + Delete button）插件线的移植背景、当前诊断构建、已观察到的真机问题和离线时序调查。
> **当前结论：不是稳定功能包；已知问题未解决，仅供诊断采集与协作排查。** 详细边界见 [README.md](README.md)、[RUNBOOK.md](RUNBOOK.md) 与 [COLLABORATION.md](COLLABORATION.md)。

## 1. 目标与来源

- 目标：Nikon Zf C3.01（模块 identity `6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08`）+ Fenestra v1.0（tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e`）。
- 上游：[QHXWL/zf-mods](https://github.com/QHXWL/zf-mods) `v0.5.8-beta2`（commit `1539d147d7128d2fddb94077b0c26cef35356fd1`）。
- 上游功能为 stock-relative 二进制补丁集；本插件将其严格子集移植为 Fenestra v1.0 native v4 resident WLM（`zf-more-ctrl`，入口 ABI 2，`required=0x3f0000`）：
  - 36-delete-button（262 条记录）；
  - 43-qwerty-keyboard（6 条）；
  - 30-menus / 28-localization / 31-settings 框架所需记录（文本表、pair1/pair2 表、item/ID 表、route 链等）；
  - 42-shutter-shield 保留 cave/数据块/事件页/pair 表，但 **移除 18 条运行时记录**（14 个代码站点 + 3 个 LIVE 槽 + `0xa028f0878` 槽覆盖，共 92 B）。
- 当前补丁表：**303 条 / 33,814 B**，按 VA 排序。执行方式：
  - 低/高 DDR 与 LIVE 记录：preimage 比对后原地写；cave 窗口跳过预检；
  - 真 XIP 记录（15 页）：复制 4 KiB 页到模块池、打补丁、替换页表映射；
  - 路由页 2 页（`0x40338000` / `0x403e4000`）：等 Fenestra route 就绪后复制运行页并打补丁、替换映射；
  - `0xa028cd3c0`（pair1 重定向，18 B）在 entry 跳过，由驻留任务延时 1500 ms 应用。

## 2. 构建迭代与当前包

| 构建 | 关键变化 | 结果/状态 |
| --- | --- | --- |
| v1 | strict 318 条 / 33,726 B | QEMU 页面 ok；设定菜单无 Shutter 行（负结果） |
| v2 | 321 条（恢复 30-menus 页 route 链） | 设定菜单仍无 Shutter 行 |
| v3 | 新增 Fenestra 插件页两个 Shutter 开关（id 7/8） | QEMU 页面与开关写 cell 验证 |
| v4 | 尝试注入 Fenestra `FxPortState` Setup 菜单两行 | QEMU 原型；随后真机出现关机异常/慢启动，路线暂停 |
| v5 | entry 内同步 apply，`0xa028cd3c0` 延后 1500 ms | 真机首次开机 1–3 s；关机→再开机约 2 s 读卡灯 + 约 20 s 纯黑后恢复（321 条） |
| v5-minus-42 | 仅移除 42 的 18 条运行时记录；303 条 / 33,814 B | 真机出现 A/B 两态交替（见 §3）；QEMU 页面 ok |
| **diag1（本仓库 dist）** | 基于 v5-minus-42，仅新增 entry 快照 4 行 | **本构建 QEMU 验证通过（§5）；真机未验证** |

历史说明：早期把「v3/v4 关机后无法开机需拔电池」写成「睡死」已撤回——v5 完整等待后能恢复（约 20 s 黑屏）；v3/v4 当时只等了约 10 s 就拔电池，因此未确认是否同样只是慢启动。把慢开机归因于 42 的 18 条运行时记录的说法也已降级/未获支持（v5-minus-42 未复测该时间）。

## 3. 已知真机问题（v5-minus-42 反馈）

在 v5-minus-42 真机测试中，OFF→ON 循环出现两种状态交替：

**状态 A**
- 拨电源开关 ON 后约 1 s 出现实时预览；
- 插件页：`Version zf-more-ctrl 1.0.0`、`Patches ok 1/303 fail 1`、`Pages shadow 0 pool 0`、`Error code 9 detail 3`、`Stage applying`。
- USB Debug 只读（A 态，单会话；收据 `source/zf-more-ctrl/evidence/usb-debug-a-state.json`）：
  - `0xa035b46b8 = 0x00000001`
  - `0x0d15100c = 0x00006804`（当时读到 bit6=0）
  - `0x40396a98 = 6a ba 18 94`（即补丁值，`bl 0x409c5440`；stock 原值为 `69 1e 40 b9`）

**状态 B**
- 关机→再开机后：读写灯一直亮，屏幕 1 s 内亮起但**实时预览卡死**；
- 约 10 s 后**快门自动关闭**，按一下快门后相机恢复，Fenestra 仍开启；
- 插件页：`Patches ok 303/303 fail 0`、`Pages shadow 17 pool 22`、`Error none`、`Stage done`（用户回报并确认）。
- USB Debug 只读（B 态，仅读 skip 标志；收据 `source/zf-more-ctrl/evidence/usb-debug-b-state.json`）：`0xa035b46b8 = 0x00000001`。

**关键计数解释（已由源码与反汇编确认）**
- 303 条表前 3 条是 route 页记录（`flags=1`），主循环跳过；索引 3 是 `0x40396a98`（4 B，feat:36 delete-button）。
- `Error code 9` = PRECHECK，`detail 3` = 记录索引 3。`shadow 0 pool 0` 说明在分配页池前就失败；`Stage applying` 是因为失败返回未改状态。
- 报告中的 `fail 1` 对应低 DDR 页上 `apply_direct` 单条 precheck 失败（若走 XIP 页分组路径，同页 13 条记录会让 `g_failed += 13`）。
- `ok 1` 是 bug：entry 不管 `run_apply()` 是否失败都置 `g_early_applied=1`，随后驻留任务仍应用延后记录 `0xa028cd3c0`（pair1 重定向）并 `g_applied++`。所以 A 态的 `ok 1` 不是“第 1 条成功”，且失败后仍留下半套状态。

## 4. 诊断构建 diag1 改了什么

仅用于采集 **模块 entry 开头、validate/apply 之前** 的内存快照，显示在插件页；不改补丁表、不改 apply/precheck/延后逻辑：

- `E skip`：u32 `[0xa035b46b8]`（显示 `flag <值>`）
- `E port3`：u32 `[0x0d15100c]`（8 位十六进制 + `b6=<bit6>`）
- `E word`：u32 `0x40396a98` 的 4 字节（按内存顺序显示；stock `691e40b9`，补丁 `6aba1894`）
- `E page`：`AT S1E1R` 得到的 `physical_page(0x40396000)` 十六进制 + `eq0/eq1`（PA 页是否等于 VA `0x40396000`）
- 页面标题改为 `ZF More Ctrl diag1`，便于确认加载的是本诊断构建。
- 其余行保持原样：Version / Patches / Pages / Error / Stage / Power-off shutter / Lens-change shutter / Back。

## 5. 本构建 QEMU 验证

- 卡：exFAT 虚拟卡（`BOOT.BIN`、`S_6891ED.0`、`zf-more-ctrl.wlm` 85,016 B，sha256 `82a47fd7701e5566e67ed4ed36f1ce8ebde85157f6b828087aafd5d95ee72ba3`）+ Fenestra Port。
- QEMU 运行：150 s，进程退出码 0；菜单驱动进入 `Setup → WonderLantern → zf-more-ctrl` 并截图。
- 页面实测：
  - 标题 `ZF More Ctrl diag1`；
  - `Version zf-more-ctrl 1.0.0`；
  - `Patches ok 303/303 fail 0`；
  - `Pages shadow 17 pool 22`；
  - `Error none`；
  - `Stage done`；
  - `Power-off shutter Off>` / `Lens-change shutter Off>`；
  - `E skip flag 0`；
  - `E port3 00002c04 b6=0`；
  - `E word 691e40b9`；
  - `E page pa a15d96000 eq0`。
- 截图：`doc/zf-more-ctrl/images/ui-entrydiag-page-top.png`、`doc/zf-more-ctrl/images/ui-entrydiag-diagnostics.png`；结构化收据：`source/zf-more-ctrl/evidence/qemu-entrydiag.json`。
- **边界**：只证明本 QEMU 页面的显示与计数；未在本构建重验 QWERTY 键盘、Delete 按钮、Shutter Shield 动作；QEMU 不能模拟真机关机/恢复启动，也不代表真机行为。

## 6. 离线启动链调查（只列证据等级）

以下用于解释为什么 diag1 要采集 entry 快照，**不是 B 态根因的已证结论**：

**事实（静态反汇编 + 既有项目报告）**
- 任务 `FUN_40d6d524` 调用 `FUN_40d6d75c`，后者创建并启动 PKGB1/2/3（ID 10092/10093/10094），共用入口 `0x40d6d898`，启动参数为 0/1/2。
- `0x40d6d898` 按参数选择表基址 `0x43d6e778 + (arg & 0xffffffff) << 8`，走 7 轮、每轮跨度 `0x308`、每轮最多 32 个回调（NULL 终止）并以该参数调用。参数 2 的第 2 轮位于 `0x43d6ef88`，包含 `0x40d6de88`。
- `0x40d6de88 → FUN_40d6eccc(DAT_a035b4600)`；`FUN_40d6eccc` 第一条写入 `0xa035b46b8 = 参数`（唯一写点 `0x40d6ecf0`），随后才注册包含 `0x40d6ee0c` 的任务并启动。`0x40d6ee0c` 读取 `0xa035b46b8` 作为 `w1` 调用 `0x41147ce4`；该函数在 `0x41147d78/0x41147dac` 对 `w20 != 0` 跳过两段实际拷贝（仍建立映射）。
- `DAT_a035b4600` 的唯一写入来自 `0x40d6d75c`；其计算为 `uVar1 = DAT_a1b7f7880(旧字节) & ((*0x0d15100c & 0x40) >> 6)`，同时把 `a1b7f7880` 写 1。`a1b7f7880` 只有这一处读/写；`0x0d15100c` 只有 `0x40d6d564` 与 `0x41601140` 读。
- 另有一个整段复制路径 `FUN_41147bb0(param)`：param==0 时经 `0x41146ec4(0xa15c00000)` / `0x40cac328` 复制约 20.9 MB 从 VA `0x40200000` 到 DDR，随后调用 `0x41147c48` 建立映射；param!=0 时只映射。静态扫描（EG 与 QEMU 实际 `loader.bin` 的直接分支、MOVZ/MOVK、u32/u64 指针等已扫描形式）未找到其调用者。
- QEMU 只读 PC 观测（`zf-pc-probe`，一次 120 s 运行，rc=0）中：`0x40d6d898` 命中 3 次（参数 0/1/2），随后 `0x40d6de88 → 0x40d6eccc → 0x40d6ee0c → 0x41147ce4` 有命中（`0x41147ce4` 2 次）；`0x41147bb0` 与 `0x41148048` 均 **0 次**。该次运行的卡为 v5-minus-42 卡；记录为首次命中顺序，不含时间戳，不能当作跨核严格 happens-before 证明。
- 真机 USB Debug A 态读数见 §3；A 态 `0x40396a98` 是补丁值，说明 entry 时该页内容不等于 stock，precheck 被自身旧补丁值拦住的方向有实机支持。

**推断 / 未知**
- 若某轮为 resume 且跳过 W2 重拷，低 DDR 保留上一轮直接写入的补丁，可使下一轮在 `0x40396a98` precheck 失败；但 A、B 两态开机后读到的 `0xa035b46b8` 都是 1，不能仅凭开机后该值断言启动瞬间决策。
- B 态为什么能在 303/303 中通过 `0x40396a98` 的 precheck（即入口时该页为 stock），以及严格 A/B 交替的具体恢复/时序路径，**仍未闭合**；`0x41147bb0` 不是已证路径，也不能排除存在未观察到的硬件/启动路径。
- `0x0d15100c` 是开机后读到的当前值；bit6 当前为 0 不等于启动瞬间为 0。

## 7. 未解决项清单

1. 真机 A/B 两态交替及 B 态 stock 页面恢复路径。
2. B 态全量应用后实时预览卡死、约 10 s 后快门自动关闭、按快门恢复的原因。
3. A 态 `ok 1` 计数与失败后仍应用延后记录 `0xa028cd3c0` 的半状态 bug（本包未修）。
4. Shutter Shield 功能未工作（本包移除运行时钩子，仅占位开关）。
5. 关机→再开机约 20 s 黑屏现象未在 minus42/diag1 复测，归因未定。
6. QWERTY / Delete 在本构建未重验；Delete 功能无完整真机验收。
7. 与其它 zf-mods 框架插件/zf-vpmods 的冲突未解决（当前明确要求不能同卡）。
8. 本诊断构建尚未真机验证。

> 对应的协作任务、代码入口与构建/QEMU 复跑边界见 [COLLABORATION.md](COLLABORATION.md) §4、§6。

## 8. 证据索引

- 真机 USB Debug 只读：`source/zf-more-ctrl/evidence/usb-debug-a-state.json`（A 态三值）、`usb-debug-b-state.json`（B 态 skip 标志）。
- 303 条记录与差异：`source/zf-more-ctrl/evidence/records_minus42_full.json`、`minus42_diff.json`。
- 本构建构建/校验收据：`source/zf-more-ctrl/evidence/build_receipt.json`、`verify_receipt.json`。
- QEMU 本构建证据：`source/zf-more-ctrl/evidence/qemu-entrydiag.json`、`doc/zf-more-ctrl/images/`。
