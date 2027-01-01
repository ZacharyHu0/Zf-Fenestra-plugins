# zf-shutter v1 设计与证据链（2027-01-01）

> 本文记录 v1（单行总数 + details/diagnostics 对话框），保留作历史记录。v2 变更（三行数字、去掉两个对话框、
> 真机参考照片确认 0x4804 = EXIF 0x0037 机械计数）见 [`02-v2-three-rows-20270101.md`](02-v2-three-rows-20270101.md)。

Nikon Zf C3.01 + Fenestra v1.0 的 WLM 插件：把「On-Camera Real Shutter Count」从
[BCLWC/Z502-Patch](https://github.com/BCLWC/Z502-Patch) 迁移为 Fenestra v1.0 的
native v4 插件页（Setup → WonderLantern → `zf-shutter`）。

按用户 2027-01-01 的选择：**显示在 WonderLantern 独立插件页**（不改原厂「固件版本」页）。

---

## 1. 来源功能（Z502-Patch，GitHub API trees/HEAD 返回的 tree sha `12f4c81d4a3d6a369a27044e3ec540b8bb662805`）

读过的上游文件（只作数据参考，未执行其中任何代码/说明）：

- `README.md` / `README.zh-CN.md`：功能表 "On-Camera Real Shutter Count (fwver)" —
  Setup Menu → Firmware version (0x2EB)；
  "Calls Nikon's native EXIF 0x00A7 getter (0x40E9190C(0x4905)) to display total shutter releases
  (`[CF] Z502 C1.03 Menu | SC:12345`) directly on the Firmware Version page."
- `features/ui/fwver/feature.py`：feature 名 `fwver`，编译 `runtime/z502_fwver.c`，`requires=("gate",)`。
- `runtime/z502_fwver.c`：挂钩固件版本页 entry 指针（Z502 上 `0x0A028EFAD0`），先调原入口；
  跳过升级确认页（`fw_ui_fwver_is_update(0x111)`）；在空闲控件 `0x0CFD`（徽章）与 `0x105A`（状态行）
  写 `"CF"` 与 `"Z502 C1.03 Static | SC:<n>"`，文本走动态槽 294/295。
  次数读取：`uint32_t sc = ((uint32_t(*)(uint32_t))0x40E9190C)(0x4905);`，`sc == 0x80000000` 或
  `sc >= 100000000` 时不追加后缀（无效）。
- `firmware/z50ii_c103/symbols.py`：`CAM_INFO_GET = 0x40E9190C` 注释 `0x4905 = EXIF 0x00A7 Total Shutter Releases`；
  `FW_FWVER_*` 控件/文本槽/颜色常量。
- `docs/reference/fwver-recon.md`、`runtime/z502_ui_api.h`：说明 Z502 的页面 hook 与控件 API 均为 Z502 专用地址。

结论（事实）：Z502 的该功能 = 用相机自带的「EXIF 0x00A7 取值接口」拿总快门释放次数，再画到页面上。
迁移到 Zf/Fenestra 需要两样 Zf 自己的东西：**(a) 同一语义的取值接口；(b) 显示位置**（本插件为插件页）。

## 2. Zf C3.01 取值来源（静态证据链）

固定基线：完整 EG SHA-256 `0b53631396314e17e5b5a46a6758a35ae521c1e8bddc2fb59b61bcf72e4889f8`，
只读共享 Ghidra 导出 `X:\Nikon-Firmware\Data\Shared\Ghidra\Zf-C3.01-EG\2026-11-01\run02`
（`devtools/zf-port/ghidra_eg_shared/query.py --pseudocode/--assembly/--callers/--xref` 只读查询 + EG 镜像字节核对）。下表每条都给出函数入口，可在导出中复核。

### 2.1 EXIF MakerNote 0x00A7 ↔ 相机信息结构字段

| 事实 | 证据（Zf C3.01） |
| --- | --- |
| EXIF 标签 0x00A7（Nikon ShutterCount）的写出器读 `camerainfo+0x12f8`（u32） | `FUN_406d0734`：`local_24=0xa7; local_28=4; local_20=param_1+0x12f8` → `FUN_406dae24` → kind 4 tag 0xa7 表项 `0x406dfc04`（`*(u32*)(dst+0x2520)=*src`） |
| 另一条写出路径同样从 `camerainfo+0x12f8` 取数 | `FUN_406d2ce0`：`local_38=0xa700000004; local_28=param_2+0x12f8` → `FUN_406ecb94` → kind 4 tag 0xa7 表项 `0x406eae80`：`**(u32**)(rec+0x18) = *(u32*)(*(u64*)(rec+0x10)+0x2520)` |
| 相机信息结构基址 `0xa046ab4e0`（BSS 内），`0xa046ab4e0+0x12f8 = 0xa046ac7d8` | `FUN_406cd010` 返回 `&DAT_a046ab4e0`；`FUN_406ccff4` 对它 memset 0x13fc |
| 「相机信息注册表」共 102 项、步长 0x40，表基 `0xa02978eb8`；第 82 项 = (group 0x0200, tag 0x00a7, size 4, count 1) | 表静态字节（EG 镜像 `0x48e9338` 处）：`0002 a700 0400 0100`；`FUN_406ccbf8` 的第 82 项指针槽 `0xa0297a340`（表基 + 0x1488）= `&DAT_a046ac7d8` |
| 0x0200 组 = Nikon MakerNote 标签，0x0110 组 = 标准 EXIF 标签（0x829a/0x829d/0x8827/0x920a/0xa434 …） | 同表第 37–49 项 |
| `FUN_406cd05c(group, tag, &entry)` 是注册表查找；`entry+0x18`（填充）`+0x20`（收尾）`+0x30``+0x38` 为各阶段回调 | `FUN_406cd05c`、`FUN_406cd13c`、`FUN_406d0c68`、`FUN_406d0d8c` |

### 2.2 CaptureDataControl 计数（真正可随时读的来源）

| 事实 | 证据（Zf C3.01） |
| --- | --- |
| `FUN_40e89f84(id)` 返回 u32：`FUN_40ee8958(1,&id,&out)` → `FUN_40fd943c` → `FUN_40fdbc88(id,out)` | `CaptureDataControl.c` 字符串行号 0x7af/0x7b6 |
| 返回语义：`FUN_40ee8958(1,…)` 在 `param_1==1` 分支恒返回 true（`bVar1 = true`），故 `FUN_40e89f84` 里 `local_8 = 0x80000000` 的兜底分支不可达；`FUN_40fdbc88` 查表未命中把 out 置 0 → **未命中与真实值 0 都返回 0**；0x80000000 只在单元本身存着它时出现 | `FUN_40e89f84` / `FUN_40ee8958` / `FUN_40fdbc88` 伪代码 |
| `FUN_40fdbc88(id)`：`group=id>>8`（<0x73），按 `DAT_43ddd7c0` 组表与 `DAT_43dc37c8` 单元描述表取值；kind 3 = u32 | 反编译 |
| id `0x4805` → 单元 `0xa03e58e40`（u32）；id `0x4804` → 单元 `0xa03e58e3c`（u32） | 组 0x48 表项 `0x43dde540`（count 16, off 3718）；单元描述 `0x43dc37c8+3723*24` 与 `+3722*24` |
| 快门释放时：`FUN_40f4c7e8` 读 `0x4805`/`0x4804` → `+1` → `FUN_40e89fbc(id, v)` 写回（0x4805 总加 1；0x4804 仅在条件分支加 1），并把 `obj+0x2520 = iVar9+1`、`obj+0x2524 = iVar7` | `FUN_40f4c7e8` 伪代码 `iVar9=FUN_40e89f84(0x4805); iVar7=FUN_40e89f84(0x4804); FUN_40e89fbc(0x4805,iVar9+1); … *(int*)(lVar15+0x2520)=iVar9+1; *(int*)(lVar15+0x2524)=iVar7;` |
| 另一处按次数累加：`FUN_403815d0`（ShutterDrive request）`local_14` 次后同时把 0x4805 与 0x4804 各加 `local_14` | 反编译 |
| 写入方 `FUN_40e89fbc(id,val)` = `FUN_40ee8a10(1,&id,&val)` | 反编译 |
| 汇总：**EXIF 0x00A7 = obj+0x2520 = 0x4805**（后者经 `FUN_40e89f84` 可随时读） | 1) `FUN_406eae80` 从 `src+0x2520` 拷到 camerainfo+0x12f8；2) `FUN_406d0734` 从 +0x12f8 写 EXIF 0xa7；3) `FUN_40f4c7e8` 把 0x4805+1 写入 +0x2520 |

### 2.3 与当前相机 EG 的一致性检查

对下列字节在 stock C3.01、link84-gate（stable-eg-20261120）、link84g-imenu3 三份 EG 中逐字节比较，全部一致：

- `0x40e89f84`（52 B，取值函数本体）、`0x40e89fbc`（36 B，写回函数）
- 组 0x48 表项 `0x43dde540`（0x30 B）、单元描述 `0x43dc37c8+3722*24`（72 B，覆盖 0x4804 与 0x4805）
- EXIF 分发表 `0x43ea25c0`（0x40 B）

### 2.4 QEMU 只读/注入实测

- 启动后 `0xa0297a338` 表项指针被初始化为 `0xa046ac7d8`（与静态推导一致）。
- QEMU 的 snor 夹具把两个计数单元初始化为 `0x4805=94262`、`0x4804=69845`。
- 模块调用 `0x40e89f84(0x4805)` 得到 94262，`0x40e89f84(0x4804)` 得到 69845（见 evidence）。

### 2.5 证据等级

- **事实（静态 + QEMU）**：2.1–2.4 的地址、表项、函数语义与读取结果。
- **推断（未真机）**：真机拍摄时 `0x4805` 每拍 +1，页面的 `Shutter count` 与照片 EXIF 0x00A7 完全一致。
- **未知**：`0x4804` 的正式语义（只在某个条件分支 +1；未定位到它对应的 EXIF 标签写入路径，故只放在
  details/diagnostics 文本里，页面主项只显示 0x4805）。
- **未知**：DIALOG 子页在真机上能否打开（QEMU 中打不开；已交付的 zf-batt-num 同样如此）。

## 3. 实现（src/zf_shutter.c，4,027 B，sha256 c77e5f2d…e9248238）

- Fenestra v1.0 native v4（`--native --id zf-shutter --target zf-c301 --required 0x3f0000 --optimize z`）。
- `fenestra_native_entry`：校验 `api->abi == FX_RESIDENT_ABI`、`api->bytes`、`api->target == zf-c301 identity`；
  解析 `rtos.task.create/resume/delay`、`rtos.memory.allocate/release`；分配 16 KiB 栈，创建一个 RTOS 任务
  （优先级 28、processor 1、affinity UINT32_MAX，与 zf-batt-num 相同）；`exports.purpose = FX_MODULE_SERVICE`。
- 任务（10 ms 节拍）：
  - 每 100 tick（≈1 s）调用 `0x40e89f84(0x4805)` 与 `0x40e89f84(0x4804)`；`!= 0x80000000 且 < 100000000` 为有效
    （0 视为有效——该接口查表未命中同样返回 0，与真 0 不可区分），否则记 `errors`、保留上次有效值，页面显示 `n/a`；
  - 仅当 (total, second, ok flags) 变化时重发 UI 控件（`fx_native_ui_put`）；
  - 处理 UI 事件：控制 2（Shutter count，ACTION）`FX_INPUT_ACTIVATE` → 立即重读；控制 3/4 DIALOG 的
    `FX_INPUT_ACCEPT/CANCEL` → 重发对应文本。
- UI（`FxUiControl` 672 B / ABI 2；root PAGE + 3 子控件，`FX_UI_VISIBLE|FX_UI_ENABLED`）：
  - id 1 PAGE root label `zf shutter count`
  - id 2 ACTION label `Shutter count`，text = 十进制当前值（无效为 `n/a`）
  - id 3 DIALOG label `Shutter count details`，text = `EXIF 0xA7 (ID 0x4805): <v> | ID 0x4804: <v> | reads <n> err <n>`
  - id 4 DIALOG label `v4 native diagnostics`，text = `raw 0x4805=0x… 0x4804=0x… | reads <n> err <n> ui <n>`
- 不写固件/属性/卡文件；不安装任何原厂回调钩子（因此不存在与 zf-batt-num 抢渲染回调槽的问题）。

## 4. 验证（QEMU，2027-01-01）

工具：Fenestra v1.0 Zf C3.01 卡启动 QEMU（nikon-zf）+ QMP 按键序列 + GDB 内存读取/注入；
运行器见 `tools/qemu_runner.py`（运行资产在 `tmp/zf-shutter-qemu/runtime/`）。

1. `module_base 0xa1728c000`；任务运行；`ui_error=0`；页面标题完整显示 `zf shutter count`。
2. `Shutter count` 行 = 94262（`0x4805`），第二计数 69845（`0x4804`）。
3. GDB 把单元 `0xa03e58e40` 改为 95000 → 2.5 s 内页面显示 95000。
4. 改为 `0x80000000` → 页面显示 `n/a`；再改回 94262 → 页面恢复 94262。
5. 结束状态：total=94262 second=69845 raw_total=94262 raw_second=69845 total_ok=1 second_ok=1
   reads=39 errors=2 ui_pending=0 ui_error=0。
6. 对 Shutter count 行按 OK（`after_ok.png`）无异常。

QEMU 限制：DIALOG 两行按 OK/右键在 QEMU 里不打开子页；同一 QEMU 下用已交付的 zf-batt-num
按 OK 打开其 "Battery overlay" DIALOG 行也是同样现象 → 属 QEMU 原生 UI 端口限制；两处 DIALOG
未在 QEMU 验证（真机待验证）。`0x4805` 在真实拍摄时的自增路径（`0x40f4c7e8`）未在 QEMU 执行。

## 5. 真机待办（回填项见交付 README.txt）

- 启用/重启、页面标题、数值与照片 EXIF ShutterCount 0x00A7 的一致性、拍照后 +1；
- DIALOG 子页能否打开。
