# zf-shutter-count — 移植 / 设计报告（2027-01-01）

Nikon Zf C3.01 + Fenestra v1.0 的卡上 WLM 插件：把 **On-Camera Real Shutter Count** 从
[BCLWC/Z502-Patch](https://github.com/BCLWC/Z502-Patch)（GPL-3.0；仅功能与思路参照，本仓库为 Zf 独立实现）
迁移为 Fenestra v1.0 native v4 插件页 `Setup → WonderLantern → zf-shutter-count`。

## 1. 来源功能（Z502-Patch）

- 上游文件（只读参考）：`features/ui/fwver/feature.py`、`runtime/z502_fwver.c/.h`、`runtime/z502_ui_api.h`、
  `firmware/z50ii_c103/symbols.py`、`docs/reference/fwver-recon.md`（GitHub API trees/HEAD tree sha `12f4c81d…`）。
- 上游做法：挂钩原厂「设定 → 固件版本」页（Z502 页号 0x2EB）的入口指针，在空闲控件写
  `[CF] Z502 C1.03 Menu | SC:<n>`；次数取 `CAM_INFO_GET = 0x40E9190C` 的 ID `0x4905`
  （注释为 EXIF 0x00A7 Total Shutter Releases；`0x80000000` 或 `>=100000000` 视为无效）。
- 本插件迁移的是「机内显示总快门数」这一功能；按用户 2027-01-01 的选择，显示位置改为 Fenestra 的
  WonderLantern 插件页（不改原厂「固件版本」页）。

## 2. Zf C3.01 取值来源（静态证据链）

固定基线：完整 EG SHA-256 `0b53631396314e17e5b5a46a6758a35ae521c1e8bddc2fb59b61bcf72e4889f8`，
只读 Ghidra 导出 `Zf-C3.01-EG/2026-11-01/run02`（`query.py --pseudocode/--assembly/--callers/--xref`）。

| 事实 | 证据（Zf C3.01） |
| --- | --- |
| EXIF MakerNote 0x00A7（ShutterCount）的写出器读 `camerainfo+0x12f8`（u32） | `FUN_406d0734`（`local_24=0xa7, local_20=param_1+0x12f8` → `FUN_406dae24` → kind4 tag0xa7 `0x406dfc04`）；`FUN_406d2ce0`（→ `FUN_406ecb94` → `0x406eae80`：`**(u32**)(rec+0x18) = *(u32*)(*(u64*)(rec+0x10)+0x2520)`） |
| 相机信息结构基址 `0xa046ab4e0`；`+0x12f8 = 0xa046ac7d8`；注册表第 82 项 = (group 0x0200, tag 0x00a7, size 4, count 1)，指针槽 `0xa0297a340` 由 `FUN_406ccbf8` 指向 `0xa046ac7d8` | `FUN_406cd010` / `FUN_406ccff4` / `FUN_406ccbf8`；表项静态字节 `0002 a700 0400 0100`（EG 镜像 `0x48e9338`） |
| CaptureData 读接口 `FUN_40e89f84(id)`：`FUN_40ee8958(1,&id,&out)` → `FUN_40fd943c` → `FUN_40fdbc88(id,out)`；`group=id>>8`，group 0x48 表项 `0x43dde540`，单元描述表 `0x43dc37c8` | `CaptureDataControl.c` 字符串行号 0x7af / 0x7b6；反编译 |
| id `0x4805` → 单元 `0xa03e58e40`（u32）；id `0x4804` → 单元 `0xa03e58e3c`（u32） | 单元描述 `0x43dc37c8+3723*24` / `+3722*24` |
| 快门释放：`FUN_40f4c7e8` 读 `0x4805`/`0x4804` → `+1` → `FUN_40e89fbc` 写回（0x4805 总 +1；0x4804 仅条件分支 +1），并把 `obj+0x2520 = 0x4805+1`、`obj+0x2524 = 0x4804` | 反编译 `40f4c7e8`；另一处 `FUN_403815d0` 按 ShutterDrive 次数同时累加两个 id |
| 汇总（推断，经真机数值佐证）：**EXIF 0x00A7 = obj+0x2520 = 0x4805**；`0x4804` 对应第二个释放计数（机械） | 上述三点链路 |
| 返回语义：`FUN_40ee8958(1,…)` 在 mode-1 分支恒返回 true，`0x80000000` 兜底分支不可达；查表未命中返回 0（与真 0 不可区分）；`0x80000000` 只在单元本身是它时出现 | `FUN_40e89f84` / `FUN_40ee8958` / `FUN_40fdbc88` |

**三份 EG 字节一致性**：stock C3.01、link84-gate、link84g-imenu3 三份 EG 中
`0x40e89f84`（52 B）、`0x40e89fbc`（36 B）、组 0x48 表项 `0x43dde540`（0x30 B）、单元描述 `0x43dc37c8+3722*24`（72 B）、
EXIF 分发表 `0x43ea25c0`（0x40 B）逐字节一致。

## 3. 参考照片（用户 2027-01-01 回传）

`DSC_2372.JPG`（6,203,255 B）本地只读解析（ExifIFD 0x8769 → MakerNote 0x927C，Nikon Type-3 + 内嵌 TIFF）：

- **MakerNote 0x00A7 ShutterCount = 95422**
- **MakerNote 0x0037 MechanicalShutterCount = 70532**
- 旁证：同一 IFD 里 0xA8 = 170 B UNDEFINED、0xAB = 16 B ASCII（ExifTool Nikon.pm 0x00AB = VariProgram），解析正确。
- 用户给出的两个数字（总 95422 / 机械 70532）与照片一致；期望页面三行：**Total 95422 / Mechanical 70532 / Electronic 24890**。
- 说明：记录无法区分用户这两个数字来自插件页面还是照片 EXIF；`0x4804 ↔ EXIF 0x0037` 目前只有数值吻合的旁证
  （静态 kind-4 EXIF 表 `0x43ea2348` / `0x43ea0650` 中没有 0x37 项，未定位 0x0037 写入器），以真机三行回填闭环。

## 4. 插件实现（`src/zf_shutter.c`）

- Fenestra v1.0 native v4：`--native --id zf-shutter-count --target zf-c301 --required 0x3f0000 --optimize z`。
- `fenestra_native_entry`：校验 `api->abi == FX_RESIDENT_ABI`、`api->bytes`、`api->target == zf-c301 identity`；
  解析 `rtos.task.create/resume/delay`、`rtos.memory.allocate/release`；分配 16 KiB 栈；创建一个 RTOS 任务
  （优先级 28、processor 1、affinity UINT32_MAX）；`exports.purpose = FX_MODULE_SERVICE`。
- 任务（10 ms 节拍）：每 100 tick（≈1 s）调用 `0x40e89f84(0x4805)`、`0x40e89f84(0x4804)`；有效条件
  `!= 0x80000000 && < 100000000`（0 视为有效）；无效时保留上次有效值、该行显示 `n/a`；仅当
  (total, mech, ok flags) 变化时重发 UI 控件。
- UI（`FxUiControl` 672 B / ABI 2；root PAGE + 3 个 ACTION）：
  - id 1 PAGE root label `zf shutter count`
  - id 2 ACTION `Total`（0x4805）
  - id 3 ACTION `Mechanical`（0x4804）
  - id 4 ACTION `Electronic`（Total − Mechanical；任一侧无效或 Mechanical > Total → `n/a`）
  - 三行按 OK 都触发立即重读（`FX_INPUT_ACTIVATE`）；无 DIALOG / 无诊断行。
- 不写固件/属性/卡文件；不安装原厂回调钩子。
- 产物：`zf-shutter-count.wlm`，**3,368 B**，sha256 `b4d11dbc2cbe864601f5fbbe16b45a5ecaf6ad50577411372609a3b6020efe0e`。

## 5. 版本演进

| 版本 | 日期 | 变化 | 字节 |
| --- | --- | --- | --- |
| v1 | 2027-01-01 | 首版：单行 `Shutter count` + `Shutter count details` / `v4 native diagnostics` 两个对话框；id `zf-shutter` | 4,027 B，sha `c77e5f2d…e9248238` |
| v2 | 2027-01-01 | 按用户要求改三行（Total / Mechanical / Electronic），去掉两个对话框；**真机实测可用（用户 2027-01-01 回报）** | 3,368 B，sha `b4d11dbc…020efe0e` |
| v3 | 2027-01-01 | 按用户要求把插件文件名 / 模块 id / 菜单条目显示名称改为 `zf-shutter-count`；**字节与 v2 完全相同**（sha 不变） | 3,368 B，sha `b4d11dbc…020efe0e` |

（Fenestra v1.0 的模块 id 由卡文件名派生：`module_manager.c filename()` 去掉 `.wlm`，限长 31 字符；
`zf-shutter-count` 16 字符合法；`.wlm` 内容不嵌入 id，故改名后字节不变。）

## 6. 验证（QEMU，2027-01-01）

工具：Fenestra v1.0 Zf C3.01 卡启动 QEMU（nikon-zf；bios = 带 v1.0 card-loader 的 EG；BOOT.BIN + `P_6891ED.BIN`；
启动槽 Enable=On）+ QMP 按键序列 + GDB 内存读取/注入。证据见 `source/zf-shutter-count/evidence/`。

**v2 三行版（字节同 v3）**

| 步骤 | 结果 |
| --- | --- |
| 加载/页面 | `module_base 0xa1728c000`，`ui_error=0`；页面标题 `zf shutter count`，仅三行 Total/Mechanical/Electronic + Back |
| 夹具初始值 | Total 94262 / Mechanical 69845 / Electronic 24417 |
| GDB 改 0x4805 94262→95000 | Total 95000 / Mechanical 69845 / Electronic 25155 |
| GDB 改 0x4804 69845→70000 | Total 95000 / Mechanical 70000 / Electronic 25000 |
| GDB 改 0x4805 = 0x80000000 | Total n/a / Mechanical 70000 / Electronic n/a |
| 恢复 | Total 94262 / Mechanical 69845 / Electronic 24417；total_ok=1 mech_ok=1 ui_pending=0 ui_error=0 |

**v3 改名版**：`zf-shutter-count.wlm` 加载成功；WonderLantern 列表显示 **`zf-shutter-count`**；页面三行不变（94262 / 69845 / 24417）；`ui_error=0`。

**QEMU 限制**：夹具计数为注入值；真实拍摄的自增路径（`0x40f4c7e8`）未在 QEMU 执行（已由真机实测覆盖）。

## 7. 风险与限制

- 真机状态：v2 三行版 **实测可用（用户 2027-01-01 回报）**；v3 与 v2 同字节，仅卡文件名/id/列表名改变
  （QEMU 已复核列表名 `zf-shutter-count`）；改名后的真机列表名可按 RUNBOOK 顺手确认。
- `Electronic` 为插件内计算的差值，不是相机独立计数器。
- 不支持旧固件 / 其他机型（地址仅对 Zf C3.01，已在三份 C3.01 EG 变体上核对字节一致）。
- `0x4804 ↔ EXIF 0x0037` 映射以数值吻合为旁证，最终以真机三行数值回填闭环。
