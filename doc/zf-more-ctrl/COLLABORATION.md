# zf-more-ctrl 三合一 WLM 协作说明（2027-01-01）

> 本文件面向协助构建 **zf-more-ctrl 三合一 WLM** 的协作者。当前 PR 保持 **Draft**，`dist/zf-more-ctrl/zf-more-ctrl.wlm` 是 **diag1 诊断构建，不是最终三合一交付件**。
> 相关文档：[README.md](README.md)（已知问题/使用/回滚）、[RUNBOOK.md](RUNBOOK.md)（真机采集与回填）、[01-port-report.md](01-port-report.md)（移植与证据）。

## 1. 目标与当前定位

目标：在 **Nikon Zf C3.01 + Fenestra v1.0.0-zf-c301** 上，把 [QHXWL/zf-mods](https://github.com/QHXWL/zf-mods) `v0.5.8-beta2`（commit `1539d147d7128d2fddb94077b0c26cef35356fd1`）中的三块功能合并为一个 native v4 resident WLM 插件 `zf-more-ctrl.wlm`：

| 上游功能 | 作用 | 当前源码中的定位 |
| --- | --- | --- |
| `36-delete-button` | Delete 按钮相关行为增强 | 补丁表主功能之一 |
| `43-qwerty-keyboard` | 屏幕 QWERTY 键盘 | 补丁表主功能之一 |
| `42-shutter-shield` | 关机/换镜头时快门保护 | 当前仅保留框架与占位，运行时记录已移除 |

> 三块功能的组成来自当前源码头、`source/zf-more-ctrl/PROGRESS.md` 与 `doc/zf-more-ctrl/01-port-report.md`。如果上游功能定义或预期组合与此不同，请直接在 PR 中更正。

**当前分支实际提交的是 diag1 诊断构建**：

- 基于 `v5-minus-42` 隔离构建：303 条 strict 记录 / 33,814 B；`42-shutter-shield` 的 18 条运行时记录已移除（14 个代码站点 + 3 个 LIVE 槽 + `0xa028f0878` 槽覆盖，共 92 B），保留 cave/数据块/事件页/pair 表以避免悬空引用。完整记录见 `source/zf-more-ctrl/evidence/records_minus42_full.json`，移除清单见 `minus42_diff.json`。
- 仅新增 4 行 entry 只读快照（`E skip` / `E port3` / `E word` / `E page`），页面标题改为 `ZF More Ctrl diag1`；**未修改补丁表、apply/precheck 或延后逻辑**。
- 当前构建用于**采集真机 entry 状态、复现 A/B 问题、作为协作基线**；不建议日常启用，不能当作三合一功能已完成。

## 2. 三块功能与当前状态

| 功能 | 当前补丁表中的状态 | 已证 / 已完成 | 未证 / 缺口 |
| --- | --- | --- | --- |
| **Delete button**（36） | `feat:36` 262 条 / 12,983 B；配套 `glue24:30menus` 4 条、`glue24` mask24 cave 变体 1 条等 | 已包含在 303 条表中；离线校验与 QEMU 页面 `303/303 fail 0` 只证明补丁应用 | **未完成 Delete 按钮 UI/行为验收**；本构建未重验；没有完整真机验收记录 |
| **QWERTY keyboard**（43） | `feat:43` 6 条 / 237 B；上游分析为自包含 | 已包含在 303 条表中；离线校验通过 | **本构建未重验**键盘是否出现、切换、输入；需 QEMU + 真机验收 |
| **Shutter Shield**（42） | 保留 `feat:42` 4 条 / 3,928 B（两个 1760 B 事件页 + 数据块）、`glue16:cave` 1 条 / 8,188 B，以及 pair/文本/设置 ID 等框架记录；**移除 18 条运行时记录** | 插件页两个开关可显示并写入设置 cell（`0x06001e52` / `0x06001e53`）；QEMU 页面显示开关 `Off>` | **无快门动作**：运行时钩子已移除；开关只是占位 + 设置 cell 写入；物理关机/换镜头快门保护未验证 |
| **共享菜单框架**（30-menus / 28-localization / 31-settings） | 框架站点、文本表、pair1/pair2、设置 ID、route 记录等包含在 303 条中 | 离线校验 route 4 条 / live 7 条 / cave 48 条；QEMU 显示 `shadow 17 pool 22`、`Stage done` | 与 `zf-vpmods` 或其它 zf-mods 框架插件共享地址，**不能同卡**；长期兼容方案未定 |

## 3. 当前主要问题（需要协作解决）

详细现象与证据见 [README.md](README.md)「已知问题」和 [01-port-report.md](01-port-report.md) §3、§6、§7。这里只列协作视角的摘要：

1. **真机 A/B 两态交替**（v5-minus-42 真机反馈）：A 态约 1 s 出现实时预览，插件页 `ok 1/303 fail 1`、`shadow 0 pool 0`、`Error code 9 detail 3`、`Stage applying`；B 态关机→再开机后读写灯常亮、屏幕 1 s 内亮但**实时预览卡死**、约 10 s 后**快门自动关闭**、按一下快门后恢复，插件页 `ok 303/303 fail 0`、`shadow 17 pool 22`、`Error none`、`Stage done`。再关机→开机回到 A 态。
2. **A 态 `ok 1` 是计数/半状态 bug**：entry 内 `run_apply()` 在索引 3（`0x40396a98`）precheck 失败后仍置 `g_early_applied=1`，延后任务仍应用 `0xa028cd3c0`（pair1 重定向）并 `g_applied++`。`ok 1` 不是“第 1 条成功”。
3. **B 态全量应用后预览卡死 / 约 10 s 快门自动关闭**：原因未定，不能归因到单一功能；需要对补丁表按功能组做单变量拆分验证。
4. **Shutter Shield 运行时失效**：18 条运行时记录已移除，当前开关只写设置 cell，不触发快门动作；需要重新适配/恢复真正的快门保护逻辑。
5. **关机→再开机约 20 s 黑屏**：只在此前 v5（321 条）真机观察；minus42/diag1 未复测；早先归因于 42 运行时钩子的说法已撤回/未获支持。
6. **QWERTY / Delete 未在本构建重验**；Delete 没有完整真机验收。
7. **与 zf-vpmods 等插件同卡冲突**：共享 30-menus / 28-localization / 31-settings / cave 地址，当前要求不能同卡。
8. **diag1 尚未真机验证**：本构建只有 QEMU 页面验证；真机 A/B 只读收据来自 v5-minus-42。

## 4. 需要协助的具体任务

以下任务按优先级排列；每项都请保持“一次只改一个变量”，并把构建哈希、QEMU/真机证据写进 PR 评论或新增收据。

记录链工具已随仓库提供：编辑 `source/zf-more-ctrl/evidence/records_minus42_full.json` → 运行 `source/zf-more-ctrl/tools/gen_module_header.py` 生成 `src/generated/patch_table.h` → `tools/build.py` 构建 → `tools/verify.py` 校验（会逐字节核对 `zfmc_orig`/`zfmc_patch` 与 `zfmc_records` 和记录 JSON 的一致性）。

### T1（优先，代码小修）修复失败后仍应用延后记录

- 位置：`source/zf-more-ctrl/src/fenestra_native.c`
- 现状：`run_apply()` 返回 `void`；`fenestra_native_entry()` 在 `validate_table()` 通过后无条件执行 `g_early_applied = 1u;`，即使 `run_apply()` 已在 `apply_direct()` 的 precheck 失败处提前返回；之后 `zfmc_task_main()` 看到 `g_early_applied` 仍延时 1500 ms 应用 `0xa028cd3c0` 并增加 `g_applied`。
- 建议方向：让 `run_apply()` 返回成功/失败（或保留独立 early 结果状态），只有 early apply 成功时才进入延后路径；失败时不要应用 `0xa028cd3c0`，并明确 `g_stage` / `g_applied` / `g_failed` 的语义。
- 注意：diag1 故意保留原行为用于采集；修复请单独提交/单独构建，不要和诊断快照混为一个变量。

### T2（真机）用 diag1 采集 A/B 两态 entry 快照

- 按 [RUNBOOK.md](RUNBOOK.md) 操作；重点是 A、B 两态各记录完整插件页文本，尤其是：
  - `Patches` / `Pages` / `Error` / `Stage`
  - `E skip` / `E port3` / `E word` / `E page`
  - 从拨电源到亮屏/实时预览的秒数，是否读写灯常亮、预览卡死、约 10 s 自动关快门、按快门恢复
- 目的：判断 B 态 entry 时 `0x40396a98` 是否为 stock `691e40b9`、`E skip` / `E port3` / `E page` 是否与 A 态不同；不要用开机后读到的值替代 entry 快照。

### T3（定位）B 态全量应用后预览卡死 / 约 10 s 快门自动关闭

- 需要按功能组做**单变量**拆分构建（基于 `evidence/records_minus42_full.json` 复制改动，经 `gen_module_header.py` 重新生成表；保持 303 条基线不变，仅去掉/恢复一组）：
  - 只保留 `36-delete-button` 组；
  - 只保留 `43-qwerty-keyboard` 组；
  - 只保留菜单框架（30-menus / 28-localization / 31-settings）记录；
  - 只保留 42 留下的 cave/数据/事件页/pair 表；
  - 对照 minus42 / diag1。
- 结合 diag1 的 A/B entry 快照，区分“全量应用本身导致”与“early apply 时机 / 启动路径 / 42 残留框架导致”。QEMU 观察只能作为定位线索，最终以真机授权测试为准。

### T4（功能）恢复 Shutter Shield 真实快门动作

- 移除的 18 条运行时记录（14 个代码站点 + 3 个 LIVE 槽 `0xa02adab10/28/30` + `0xa028f0878` 槽覆盖）见 `source/zf-more-ctrl/evidence/minus42_diff.json`；恢复/重建记录时可用 `gen_module_header.py` 从记录 JSON 生成表并重新校验。保留的 cave `0x409c9000` 内 `0x409c9010` 的 `BL` 当前指向 stock 默认 `0x405a3d74`。
- 当前插件页开关通过 stock getter/setter（`0x410a1d54` / `0x410a205c`）读写设置 cell `0x06001e52` / `0x06001e53`，但没有 42 的运行时电源/快门路径钩子，所以不产生快门动作。
- 需要调查：重新接入/重写哪些运行时记录；模块加载时机是否晚于 `PowerOnBoot` 等早段事件（早前报告中的推断，未证）；如何避免关机/换镜头时快门物理风险。真机快门动作测试必须先获得明确授权，并严格按回滚方案执行。

### T5（研究）A/B 交替与 stock 页面恢复路径

- diag1 只采集模块 entry 时刻；要区分“低 DDR 保留旧补丁导致 precheck 失败”与其它启动/恢复路径，需要结合启动链证据：
  - `FUN_40d6d75c` / `0x40d6d898`（PKGB1/2/3 回调分派）/ `0x40d6eccc`（写 `0xa035b46b8`）/ `0x40d6ee0c` / `0x41147ce4`（W2 拷贝跳过）；
  - `0x0d15100c` bit6 与 `0xa1b7f7880` 的旧字节条件；
  - `0x41147bb0` 整段复制路径：静态扫描与 QEMU PC 探针均未找到调用者（0 命中），**不是已证恢复路径**。
- 计划见 `01-port-report.md` §6；需要补充能证明启动瞬间决策的证据，而不是只读开机后的 `copy_skip=1`。

### T6（验收）QWERTY / Delete 功能测试

- 需要为 43-qwerty-keyboard 和 36-delete-button 建立 QEMU 与真机验收步骤，明确“预期界面/按键/行为”和判定标准；当前仓库没有完整验收脚本。
- 功能和按键语义以上游 [QHXWL/zf-mods](https://github.com/QHXWL/zf-mods) 的 36/43/42 功能说明为准；若发现当前补丁子集缺少上游依赖，请把差异补进记录并说明证据。

### T7（兼容性）与 zf-vpmods / 其它 zf-mods 插件的关系

- 当前明确：**不能与 `zf-vpmods` 或其它 zf-mods 框架插件同卡**，因为共享 30-menus / 28-localization / 31-settings / cave 地址。
- 需要决定：是保持互斥，还是抽出/去重共享框架实现兼容加载。若做兼容，必须有同卡加载测试与地址冲突审计。

## 5. 架构与文件地图

### 5.1 模块工作流（源码事实）

- `source/zf-more-ctrl/src/fenestra_native.c`：native v4 resident 模块（`entry_abi=2`，`required=0x3f0000`，target identity `6891edd2…fe08`）。
  - `fenestra_native_entry()`：校验 API/target → 解析 `rtos.task.*` → `capture_entry_snapshot()`（采集 E 行）→ 若表有效则 `g_early_phase=1; run_apply(); g_early_applied=1` → 创建 resident 任务（priority 28、32 KiB 栈）。
  - `run_apply()`：等待 Fenestra route 站点就绪 → 遍历 303 条记录：
    - DDR/LIVE 记录：`precheck_direct()` 比对 orig 后原地写（cave 窗口跳过 precheck）；
    - 真 XIP 页：`apply_xip_page()` 把 4 KiB 活页复制到模块池（`g_pool` 64 页）、打补丁、通过 `page_replace()` 替换映射；
    - 两个 route 页 `0x40338000` / `0x403e4000`：等 Fenestra veneer `0x401a0240` / `0x401a0288` 就绪后复制活页、打补丁、替换映射；
    - `0xa028cd3c0`（pair1 重定向，18 B）：在 `g_early_phase` 跳过，由驻留任务延时 1500 ms 应用。
  - `zfmc_task_main()`：若 `g_early_applied` 为真，延时 1500 ms 后应用 `0xa028cd3c0`；否则延时 300 ms 校验并调用 `run_apply()`。随后每 250 ms 刷新 UI/轮询事件。
  - `put_all_controls()` / `poll_ui_events()`：插件页行与两 Shutter 开关。
- `source/zf-more-ctrl/src/generated/patch_table.h`：由记录生成的 303 条 orig/patch 表；不要手改生成表，改记录后重新生成并校验。
- 记录源：`source/zf-more-ctrl/evidence/records_minus42_full.json`（字段 `va`、`len`、`tag`、`note`、`orig`、`patched`）；移除的 18 条见 `minus42_diff.json`。

### 5.2 关键地址速查

| 地址/符号 | 含义 | 证据/说明 |
| --- | --- | --- |
| `0xa035b46b8` | W2 拷贝跳过标志（`E skip`） | 真机 A/B 只读收据；QEMU 中 `flag 0` |
| `0x0d15100c` | port3 值，bit6 参与 `a1b7f7880` 判断（`E port3`） | 真机 A 态读出 `0x00006804`（当次 bit6=0）；QEMU `00002c04` |
| `0x40396a98` | 303 条表中索引 3 的 4 B 记录（`feat:36`，A 态 precheck 失败点） | stock 字节 `691e40b9`；补丁字节 `6aba1894` |
| `0xa028cd3c0` | pair1 重定向（18 B），entry 跳过、驻留任务延时应用 | 真机 A 态 `ok 1` 的来源；QEMU 正常 path |
| `0x40338000` / `0x403e4000` | 两个 Fenestra route 页（菜单文本/页 route） | 等 `0x401a0240` / `0x401a0288` 就绪后 shadow |
| `0x06001e52` / `0x06001e53` | Shutter Shield 两个设置 ID | 当前插件页开关只写这两个 cell |
| `0x408D3EF0`–`0x40C00000` | cave 窗口（cave 记录跳过 precheck） | `verify.py` 中的窗口定义 |
| `0xa028f0878` | 42 运行时函数槽覆盖（已移除） | 见 `minus42_diff.json` |

### 5.3 文件地图

```
doc/zf-more-ctrl/
  README.md             # 状态、已知问题、插件页、使用与回滚
  RUNBOOK.md            # 真机准备/操作/回填/回滚
  01-port-report.md     # 移植历史、真机问题、QEMU、启动链调查
  COLLABORATION.md      # 本文件：协作目标、任务、架构与复现边界
  images/               # QEMU 截图
source/zf-more-ctrl/
  README.md             # 源码/构建/校验入口
  PROGRESS.md           # 总体进度与已知缺口
  src/fenestra_native.c # 模块源码
  src/generated/patch_table.h
  tools/gen_module_header.py # 记录 JSON -> src/generated/patch_table.h（LF）
  tools/build.py        # 调用 Fenestra v1.0 host/build_sdk_module.py
  tools/verify.py       # 离线包/ELF/记录逐字节校验
  evidence/             # 303 条记录、minus42 diff、构建/校验/QEMU/USB Debug 收据
dist/zf-more-ctrl/
  zf-more-ctrl.wlm      # diag1 诊断产物（85,016 B，sha256 82a47fd7…2ba3）
  VERSION.txt / SHA256SUMS.txt
```

## 6. 构建、校验、QEMU 与真机验证边界

### 6.1 离线构建（需要外部 Fenestra 源码树）

仓库**不包含** Fenestra 源码、Nikon 固件或密钥。构建需要：

- Python 3；
- LLVM 工具：`llvm-readelf`、`llvm-nm`、`llvm-objdump`；
- Fenestra v1.0 源码树，tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e`，其中包含 `host/build_sdk_module.py` 与 `host/module_header.py`。

```sh
python source/zf-more-ctrl/tools/build.py \
  --fenestra-src <path-to-fenestra-v1> \
  --output <output-dir> --overwrite
python source/zf-more-ctrl/tools/verify.py \
  --fenestra-src <path-to-fenestra-v1> \
  --module-dir <output-dir> \
  --records source/zf-more-ctrl/evidence/records_minus42_full.json \
  --out <output-dir>/verify_receipt.json
```

预期输出：`zf-more-ctrl.wlm` **85,016 B**，SHA-256 `82a47fd7701e5566e67ed4ed36f1ce8ebde85157f6b828087aafd5d95ee72ba3`；离线校验记录见 `source/zf-more-ctrl/evidence/verify_receipt.json`（303 条 / 33,814 B / route 4 / live 7，PASS）。`build.py` 会调用 `host/build_sdk_module.py --native --id zf-more-ctrl --target zf-c301 --no-werror --optimize s --version 1.0.0`；不同主机/工具链重建后如哈希变化，请把 `build_receipt.json` 与工具链版本一并附上。

修改记录 JSON 后必须先重新生成表，再 build + verify：

```sh
python source/zf-more-ctrl/tools/gen_module_header.py
python source/zf-more-ctrl/tools/build.py --fenestra-src <path-to-fenestra-v1> --output <output-dir> --overwrite
python source/zf-more-ctrl/tools/verify.py --fenestra-src <path-to-fenestra-v1> --module-dir <output-dir> --records <records.json> --out <output-dir>/verify_receipt.json
```

`verify.py` 除包/ELF 检查外，会逐字节比较 ELF 的 `zfmc_orig` / `zfmc_patch` 与记录 JSON，并逐项比较 `zfmc_records` 表项；记录与产物不一致会 FAIL。

### 6.2 QEMU（仓库不含可执行环境与驱动脚本）

本仓库只提供一次 QEMU 运行的收据与截图（`source/zf-more-ctrl/evidence/qemu-entrydiag.json`、`doc/zf-more-ctrl/images/`），**不包含** QEMU 可执行文件、EG/固件镜像、自制 exFAT 虚拟卡构建脚本或 QMP 菜单驱动脚本。当前不能从仓库“一键复跑” QEMU；复跑需要自备 Zf C3.01 Fenestra v1.0 QEMU 环境、exFAT 虚拟卡（含 `BOOT.BIN`、`PORTS/P_6891ED.BIN`、`S_6891ED.0` Enable=On、本 WLM）以及菜单驱动。若你能贡献不含本机路径的复跑脚本/说明，欢迎作为独立协作者提交。

已记录的 QEMU 页面结果（仅对应 diag1 WLM）：

- 标题 `ZF More Ctrl diag1`；`Version zf-more-ctrl 1.0.0`
- `Patches ok 303/303 fail 0`；`Pages shadow 17 pool 22`；`Error none`；`Stage done`
- 两个开关 `Off>`
- `E skip flag 0`；`E port3 00002c04 b6=0`；`E word 691e40b9`；`E page pa a15d96000 eq0`

### 6.3 真机（必须按 RUNBOOK）

本构建未在真机验证；真机数据来自 v5-minus-42。真机测试必须：

- 使用 **exFAT** 卡，模块放在 `A:\FENESTRA\zf-more-ctrl.wlm`，不要改名（模块 id 由文件名派生）；
- 卡上只保留本模块与 Fenestra 基础文件，移除其它 `zf-vpmods*` / zf-mods 框架插件；
- 先备份卡；出现黑屏/预览卡死至少等待 30 s 再判断；超过 30 s 无响应拔电池并移除 wlm 回滚；
- 详细步骤与回填项见 [RUNBOOK.md](RUNBOOK.md)；插件不刷写固件、不改内部 NVM。

## 7. 协作约定

- **只改必要文件**；不要提交完整 Nikon 固件、密钥、凭据或本机绝对路径。
- **一次只改一个变量**：功能/记录/时机拆分实验分开构建、分开记录，避免同一构建混多个猜测。
- **证据要可复算**：WLM SHA-256、构建/校验收据、QEMU 截图或页面文本、真机 A/B 页面文本与操作计时；明确写“QEMU”还是“真机”。
- **保持 Draft / 不合并主线**：本 PR 是协作草案，不要将其合并到 `main`；代码/文档修改请在分支提交，等协作确认后再决定交付节奏。
- **交付格式**：文本文件统一 LF；若改动 `dist/` 下 WLM/VERSION，必须重算并更新 `SHA256SUMS.txt`；若只改文档，不要重算 dist 哈希。
- **真机边界**：不刷固件、不改内部 NVM；快门物理动作、恢复启动等有风险测试需要明确授权与回滚预案；不要用 QEMU 结果代替真机结论。

## 8. 历史结论与撤回项（避免重复踩坑）

- 早期把 v3/v4 关机后无法开机写成“睡死”、把 v5 说成“修复睡死”已撤回：v5 完整等待后能恢复（约 20 s 黑屏）；v3/v4 当时只等约 10 s 就拔电池，未确认是否同样只是慢启动。
- “关机→再开机慢约 20 s 是 42 的 18 条运行时记录导致”未获支持：v5-minus-42 未复测该时间；diag1 也未复测。
- `0x41147bb0` 整段复制路径未找到调用者（静态扫描 + QEMU PC 探针 0 命中），**不是**已证的 B 态恢复 stock 路径。
- A/B 开机后 `0xa035b46b8` 都是 1，不能据此断言启动瞬间决策；A 态 `0x0d15100c` 读出 `0x00006804` 只代表读取当时值。
- QEMU 不能模拟真机关机/恢复启动；`usb-debug-a-state.json` / `usb-debug-b-state.json` 是 v5-minus-42 真机只读收据，不是 diag1 的结果。

## 9. 上游与参考

- QHXWL/zf-mods：`v0.5.8-beta2`，commit `1539d147d7128d2fddb94077b0c26cef35356fd1`。
- Fenestra：tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e`。
- 详细移植分析与证据链：[01-port-report.md](01-port-report.md)。
