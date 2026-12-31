# 01 — Z8 filmsim-hdf → Fenestra v1.0（Zf C3.01）原生插件适配报告

> 日期：2027-01-01  
> 当前交付件：`dist/zf-filmsim-hdf/zf-filmsim-hdf.wlm`（**v12 预览主图门即生成 + 预览门快照/补齐版**：模块 id/卡文件名/菜单根标题 `zf-filmsim-hdf`；主图门成功处理主图后立刻把处理后的主图 NV16 面积平均缩小写入三预览，预览门用快照/补做 + 细分错误码 63–66；2027-01-01 真机确认可用，已知限制见报告 06 §6）  
> 已上机验证基线：v8 旧卡文件 `filmhdf.wlm`（2027-01-01 真机三张 + 读数通过，见 `02-v8-hardware-test.md`）；v4 为更早的回退基线（均为本地归档，未随仓库分发）  
> 当前卡文件：`zf-filmsim-hdf.wlm`（186,316 B，SHA-256 `bc7741ca41f60a07a7bdf8019a18038060e456ae04531ffbecc1684d876e070c`）  
> 已上机验证卡文件（v8）：`filmhdf.wlm`（180,072 B，SHA-256 `65674672d362a43c7ec1c24862042584caf7c1d54b320873abc6d88e3d55c8aa`）  
> 状态：**v8 已上机验证（2027-01-01，HDF/嵌入预览，见报告 02）**；v9 上机反馈缩略图颗粒仍过强/对比度高（见报告 04），已作废；v10 预览仅 HDF 被用户否决“我要预览图和主图一模一样”（已作废）；v11 上机失败 `pv0 E63`、缩略图无颗粒（见 `../../source/zf-filmsim-hdf/evidence/hardware-test-v11-20270101.json`），已作废；**v12 2027-01-01 真机确认可用（用户回报“实测没有问题”，见报告 06 §6 与 ../../source/zf-filmsim-hdf/evidence/hardware-test-v12-20270101.json；已知限制：拍后额外处理时间期间无法打开图库、快连拍可能漏处理部分图像）**。
>
> 版本历史：
> - v1 = `zf-filmhdf-v1-20261231`（171,928 B，SHA-256 `85dc39be…085`；上机 Hooks/Diagnostics 全 0、无效果，根因为 `PAR_EL1` 物理地址掩码错误；已作废）。
> - v2 = `zf-filmhdf-v2-20261231`（173,492 B，SHA-256 `9ed2aab5…df5`；修正 PAR 掩码 + 增加 `Slot scan`；上机 `Hooks main 20/20 act 51/51`、`Slot scan rd/wr/match 51/51`，用户回传 DSC_2279 并称“v2 看起来对的”；Diagnostics 因 UI 不自动重绘而显示旧 `In 0`；已作废，由 v4 取代其行为基线）。
> - v3 = `zf-filmhdf-v3-20261231`（176,168 B，SHA-256 `98284e81…963`；early boot 无条件安装 + Diagnostics 自动刷新 + 槽缓存 `dc civac`/`vis` + `M` + `notify` 还原；上机读数正常增长 Off `In 7 M 2 App 0 R 0 NEON`、On `In 14 M 4 App 1 R 0 NEON`，但 DSC_2282（Off）与 DSC_2283（On）均出现严重色阶压缩/斑块；**已作废**）。
> - v4 = `zf-filmhdf-v4-20261231`（174,120 B，SHA-256 `07f17710…336`；**回退到 v2 的安装门控与裸 CAS**，仅保留只读观测改动：Diagnostics 计数变化自动刷新、`M` 计数、`In` 移至门函数首条；图像管线与其余 35 个源文件哈希与 v2 相同。**真机**：DSC_2300.JPG（FX L 6048×4032 JPEG Fine，Enable On，HDF Medium Standard，Grain Off）主图 6048×4032、DQT 正常（1–3）、HDF 可见；但 IFD1 160×120 / MPF[1] 640×424 / MPF[2] 1620×1080 嵌入预览均未处理（RMSE 2.41–2.47%，未启用基线 0.37–0.38%），机内不放大回看无效果。保留作可回退基线）。
> - v5 诊断版 = `zf-filmhdf-v5-20270101`（175,508 B，SHA-256 `9f15b40b…fd6ce`；基于 v4 只加只读观测：`g_stat_preview_n/w/h`、`process_image` 校验前预览尺寸描述符计数、Diagnostics 追加 ` P n WxH`、UI 刷新检测这三项；不改验证/原因码/像素路径。**真机**：拍前全 0，拍一张 FX L 6048×4032 JPEG 后 `In 7 M 2 App 1 R 0 P 0 0x0 NEON`；DSC_2301.JPG（6,497,694 B，SHA-256 `c7b51bd2…f24af1`）主图 6048×4032、DQT 正常、HDF 可见；预览仍处理前：MPF[2] RMSE 1.87%、MPF[1] 1.84%、IFD1 3.28%。`P=0` 表明预览尺寸描述符未到 `process_image` 尺寸门。v5 诊断版已作废）。
> - v6 门级诊断版 = `zf-filmhdf-v6-20270101`（177,956 B，SHA-256 `70a721c0…5455d`；基于 v5 只加只读计数：11 个 unique target 命中次数、main 集合门级出口 C/X/K/J/F、process_image 阶段 N/D/V/L/B/W/G；Diagnostics 的 `WxH` 改为最近一次已映射描述符尺寸（不论大小），`P` 仍只计预览尺寸。UI 暂借 Hooks / Maps 行与 Slot scan 行显示这些计数，不改门控/验证/原因码/像素路径。**真机**：拍前全 0，拍一张 FX L 6048×4032 JPEG 后屏幕照读出 `Diagnostics In7 M2 App1 R0 P0 604…`、`Hooks/Maps C0 X0 K1 J0 F0 N1 D0 V…`（两行被相机行宽截断）、`Slot scan t 0 1 1 0 1 1 1 1 0 1 0`；恒等式 `sum(t)=7=In`、`t1+t2=2=M`、`K1+N1=2=M`、`N1=App1` 成立；DSC_2302 主图 6048×4032、DQT 正常，预览仍未处理；v6 诊断已作废）。
> - v7 预览探测版 = `zf-filmhdf-v7-20270101`（179,052 B，SHA-256 `cd833ce7…f0082`；在 v6 基础上：`zf_hook_slots.h` 扩为 58 槽（+7 个 `0x40e74e84` 预览互补槽，来自 date-stamp E4 冻结 EG 初始化），`refresh_hooks` 统计 84 活跃槽；`probe_preview_descriptors()` 每快门在预览目标 gate（conditional 之后）只读记录 `S+0x20/+0x48/+0x70` 的 w/h、f0/f1、pitch、可写性；UI 五行为 Pv 20 / Pv 48 / Pv 70 / Probe / Main，每行 ≤30 字符否则 `ovf`；不改门控/验证/原因码/像素路径。**真机**：拍前 Pv 全 `--`、`84 s7 h0 t--`、Main 全 0；拍后 `Pv20 640x424 1/0 11 640/640`、`Pv48 1620x1080 1/0 11 1664/1664`、`Pv70 160x120 1/0 11 192/192`、`Probe 84 s7 h1 t84`、`Main In8 M2 App1 R0 NEON`；7 个 0x40e74e84 槽全装、命中 1 次，快照来自 `0x40e74e84`（conditional=true 分支）；v7 已作废）。
> - v8 预览处理版 = `zf-filmhdf-v8-20270101`（180,072 B，SHA-256 `65674672…5c8aa`；基于 v4 主图路径 + 58 槽；在通过 conditional 的预览 gate 调 orig 前校验 frame→S 与三描述符（含跨描述符 15 对平面重叠 E61、主图平面最佳努力重叠 E62），全量通过后应用 HDF/Grain + 清 cache，任一校验失败保持原样；同快门重复 gate 由内容指纹守卫跳过；诊断 E 码 0/11/21-23/31-33/41-43/51-53/60/61/62/70/80/90/100；UI 恢复 9 行，Diagnostics 增 `PV`/`E`。**真机 2027-01-01**：拍前 `In0 M0 App0 PV0 E0 NEON`，连拍 3 张后 `In24 M6 App3 PV3 E0 NEON`；DSC_2304/2305/2306 嵌入预览 MPF1/MPF2 RMSE 0.375–0.497%（未启用 0.361/0.380%，v6 未处理 1.853/1.880%），IFD1 2.75–3.17%（v6 5.459%），详见报告 02）。
> - v9 改名+预览档位对齐候选版 = `zf-filmhdf-v9-20270101`（180,148 B，SHA-256 `498cde7b…e361`；模块 id/卡文件名/菜单根标题统一 `zf-filmsim-hdf`；将 v8 包装层写死的 preview 平面 `is_full_res=1` 改为主图 1u、预览/缩略图 0u（reduced-res LUT）；用户上机测试后仍反馈“缩略图颗粒过强、主图偏细、缩略图对比度过强；只开 HDF 正常”；**已作废** `zf-filmhdf-v9-20270101-superseded`）。
> - v10 改名+预览仅 HDF 候选版 = `zf-filmhdf-v10-20270101`（180,160 B，SHA-256 `20566328…7cbf`；预览/缩略图 `is_full_res==0` 时 wrapper 将 config 置为 HDF-only（`film_style=OFF`、`zf_intensity=0` 重新 finalize），只做 HDF；主图 `is_full_res==1` 保持 HDF + full-res Zf Exact Grain；预览 HDF Off+Grain On 返回 `Z8_FS_BYPASS`（PV=0/E=0，不动像素）；主机测试增断言 PASS；**未单独上机**；详见报告 04）。
> - v11 改名+预览从主图缩放候选版 = `zf-filmhdf-v11-20270101`（182,412 B，SHA-256 `2db65d1c…32766`；`process_image` 成功后保存主图描述符快照+8×8 采样指纹；预览门校验当前 `frame+0x600→+0x30` 与快照一致后才用 `filmhdf_resample_nv16` 面积平均缩小写入三预览（IFD1 160×106@y7 中性条）；单一失败码 E63。**真机 2027-01-01**：用户回报 `pv0 E63`、缩略图完全没有颗粒效果；DSC_2315.JPG 主图带强 HDF+颗粒、三预览 stock 平滑 → **上机失败，已作废** `zf-filmhdf-v11-20270101-superseded`，详见报告 05/06 与 `../../source/zf-filmsim-hdf/evidence/hardware-test-v11-20270101.json`）。
> - v12 预览主图门即生成+预览门快照/补齐候选版 = `zf-filmhdf-v12-20270101`（186,316 B，SHA-256 `bc7741ca…070c`；主图门 `process_image` 成功后立即校验 S 三描述符并从存活主图面积平均缩小写入三预览+清 cache+记重复守卫（PV3/E0）；预览门守卫命中则直接返回，否则校验主图快照（字段/spans/CPU alias 可读映射/8×8 指纹）再缩放；快照缺失/过期且 `frame+0x600` 可读、`job+0x18==0` 时在预览门补做一次主图处理，之后主图门按快照字段+指纹跳过重复处理；错误码细分 63=无快照且当前主图不可用、64=快照/字段/映射非法、65=指纹不匹配且无法重取、66=预览门补做主图失败或被拒（主图失败尝试记处理前指纹防重复套用）；预览门失败保留主图门已写的 PV=3 只更新 E（`g_pv_prepped`），`PV0 E#` 才表示未写任何预览字节；2027-01-01 真机确认可用（用户回报“实测没有问题”）；已知限制：拍后额外处理时间期间无法打开图库、快连拍可能漏处理部分图像，见报告 06 §6）。

## 0. 一句话

把 z8-extended 的 `modules/filmsim-hdf` 里可移植的核心图像功能——**3 风格光学 HDF（Standard / Black Mist / White Mist × Weak/Medium/Strong）**与 **Nikon Zf 18 级胶片颗粒（强度 1–6 × 大小 1–3 × Zf Exact/Sharp）**——改写成针对 **Fenestra v1.0 Zf C3.01** 的 **native EL1 v4 `.wlm` 插件**（当前模块 id/卡文件名/菜单标题 `zf-filmsim-hdf`）。Z8 专有的钩子、私有内存池、HDA1 异步队列与 CEVA-XM6 桥接没有直接搬运；插件改用 Fenestra v1.0 native SDK + 已在同固件 Zf C3.01 上取证的静止图钩子槽。

## 1. 输入基线（均为固定提交）

| 项 | 值 | 证据 |
| --- | --- | --- |
| Fenestra 源码 | https://github.com/ZacharyHu0/Fenestra tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e` | GitHub API `git/ref/tags/v1.0.0-zf-c301`；本地快照 `<Fenestra v1.0.0-zf-c301 source>/` |
| Z8 源码 | https://github.com/YCX81/z8-extended，commit `6cd9846e854aca7760653dfca06279d20bd9af1d`，模块 `modules/filmsim-hdf` | GitHub API `commits/main`；本地快照 `<z8-extended source>/` |
| Zf 固件身份 | `zf-c301`：79,144,341 B，SHA-256 `6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08` | `targets/zf-c301.json`；插件入口也二次校验 `api->target` |
| Zf 静止图钩子槽表 | 58 个 RAM 函数指针槽（12 个不同 target，其中 main 集合 20 个槽；51 原表 + 7 个 `0x40e74e84` 预览互补槽） | 前 51 槽取自 `zf-spectral-filmsim 槽表（外部参考，未随本仓库分发）`（SHA-256 `bb443e112f2bb8e2460ec81020c3637146eae7f1afa093690d87f677da167670`，记录自同固件 `aspect-stamp-r71` 已验证构建）；后 7 槽取自 `date-stamp E4r 槽表（外部参考，未随本仓库分发）`（SHA-256 `15d3d3a24d4b4ce7a7562e02cd3bbd34556e52327fe9ab2ea18a936164ad218b`） |
| 上游文件哈希 | 见 `../../source/zf-filmsim-hdf/evidence/upstream-provenance.json` | 按固定提交下载的 14 个 Z8 核心文件逐一 SHA-256 |

## 2. 功能范围（事实 / 边界）

### 2.1 已移植进本插件

- **Stage 1 光学 HDF**：复用 Z8 `z8_hdf.c` + `z8_hdf_kernels.c`（`z8_hdf_apply_styled`），支持 Standard / Black Mist / White Mist 三种风格，级别 Off/Weak/Medium/Strong。
- **Stage 2 Nikon Zf 胶片颗粒**：复用 Z8 `z8_zf_grain.c` + `z8_zf_grain_kernels.c`（`z8_zf_grain_apply_group`），18 级（强度 1–6 × 大小 Small/Medium/Large），支持 Zf Exact（0=Zf C3.01 DSP 等价）与 Sharp（delta-only 模糊）两种模式。
- **顺序**：HDF → Zf Grain（与上游 `z8_filmsim_pipeline.c` 一致）。
- **颗粒 maps**：入口时用上游 `z8_zf_grain_synth_default_bin()` 合成 27,588 B clean-room 默认 ZFG1（确定性）；后台任务在开机后尝试读取卡上 `A:\FENESTRA\ZF_GRAIN.BIN`，通过 `z8_zf_grain_validate_bin()`（magic/version/CRC32）才替换为卡上 maps（等价 Z8 的 `load_or_synth`）。
- **作用面**：主静止 JPEG 的 develop 后、编码前 YCbCr 4:2:2 双平面（NV16），加上三个嵌入预览描述符 `S+0x20`（640×424）、`S+0x48`（1620×1080）、`S+0x70`（160×120）指向的 NV16 平面（在 stock 预览编码前处理；v8）。视频/RAW 传感器数据不碰；RAW (.NEF) 传感器数据按设计不处理。预览路径仅在全部描述符/平面/重叠校验通过且配置非休眠时处理。
- **持久化配置**：`A:\FENESTRA\FILMHDF.CFG`（32 B：magic `FHD1`、版本、seq、CRC32、Enable/HDF level/HDF style/Grain intensity/Size/Blur）。默认 Enable = Off；Enable=Off 且从未打开过时不安装钩子、不占槽，也不分配工作区（v4 恢复 v2 行为）。
- **插件菜单**：根页 `zf-filmsim-hdf`，9 行恢复为 Enable / Optical HDF / HDF Style / Film Grain / Grain Size / Grain Blur / Diagnostics / Hooks & Maps / Slot scan（Grain Size/Blur 输入事件恢复）。v8 行文本：Diagnostics = `In# M# App# PV# E# NEON|Scalar`（`PV`=最近一次预览 bundle 成功处理的描述符数 0–3；`E`=最近预览错误码）；Hooks / Maps = `main 20/20 act 58/58 map D|C`（D=Default，C=Card）；Slot scan = `rd 58/58 wr 58/58 mt 58/58`。各行在 128B scratch 构建，超过 30 字符只输出 `ovf`。
- **运行路径**：同时编入标量路径与 NEON 路径；每次拍摄用 `CPACR_EL1[21:20]` 检查 EL1 FP/SIMD 是否允许：允许则调用 NEON 副本，否则自动回退标量。标量代码段经反汇编核查**零向量/FP 指令**（含 v 寄存器指令全部位于 NEON 段 `>= 0x17b5c`，见 `../../source/zf-filmsim-hdf/evidence/offline-verification.json`）。

### 2.2 没有移植（明确不在本插件内）

| Z8 filmsim-hdf 功能 | 状态/原因 |
| --- | --- |
| CEVA-XM6 Core 0 DSP 硬件加速（HDF/Grain/HIF10 Slot 39/41 等） | 未移植；Zf 侧对应 DSP RPC/ABI 未在本轮取证，插件只用 ARM64 标量/NEON |
| HDA1 异步后台池 / 2-pass DCF 替换 / Playback 优先级 / 自动图像回放（Auto Image Review） | 未移植；需要 Zf 整套 Class 0x24 池、HW JPEG 编解码器与异步任务框架 |
| Live View / EVF Layer 0 WYSIWYG 预览、焦点/图层钩子 | 未移植；仅改主静止 JPEG 平面 |
| RAW (.NEF) 内嵌预览 HDF/Grain、HIF10 10-bit HEIF/HLG 路径 | 未移植；NEF 14-bit 数据按设计完全不动 |
| Per-Picture-Control / NP3 配方表（FLMREC/SC_RECORD）、Fuji 兼容字段 | 未移植；插件只提供全局设置，配置结构保留这些字段为默认 0 |
| Photo Menu Row / 本地化菜单文案 / f2 图标 / HUD 徽标 | 未移植；使用 Fenestra 自带模块页（ASCII 标签） |
| 3D LUT 集成（z8-extended 的独立 lut-3d 模块） | 未移植（不是 filmsim-hdf 核心；本插件不含 LUT） |

## 3. Fenestra v1.0 适配实现

- **模块形态**：`host/build_sdk_module.py --native --id zf-filmsim-hdf --target zf-c301`，v4 `entry_abi=2`，resident，`required=0x3f0000`，`optional=0x400000`（FX_SDK_SIMD，仅用于 NEON 副本可选路径），4 段，7 个相对重定位，入口 `fenestra_native_entry`。
- **图像入口**：`fenestra_native_entry` 解析绑定 `core.translation`、`rtos.memory.allocate/release`、`rtos.task.create/resume/delay`、`camera.card.open/read/write/close`；创建 1 个优先级 28 的 UI 任务（32 KiB 模块内栈）；用验证过的 Zf 槽表把 58 个静止图 RAM 函数指针原子 CAS 到 13 个 gate 函数（v8 增 `0x40e74e84` 门）。
- **钩子安装（v4 = v2 门控，v8 扩为 58 槽）**：`refresh_hooks()` 在入口与 UI 任务每 100 ms 调用：始终做只读的映射/前像统计（写入 `Slot scan` 行的 `rd/wr/match`）；**Enable=Off 且从未安装时不对任何槽做 CAS**（`Hooks / Maps` 显示 `main 0/20 act 0/58`，其它 Zf 插件可正常占用）；**Enable=On 后**仅当槽地址可读可写且当前值等于表内 stock 值时才 CAS（`main 20/20 act 58/58`）；若槽已被其它模块占用则原样跳过；槽被固件恢复为 stock 值时下一轮重扫会重新安装。安装后即使再关 Enable，钩子仍驻留但门内直接调用原函数。**不对槽所在内存做任何缓存维护**（裸 CAS，与 v2 相同；反汇编 `civac` 计数 = 0）。
- **v2 修正（沿用）**：`ram_mapped()` 原来用 `(par >> 12) & 0x00000ffffffffff` 取物理地址，把已在 bit 12 起的 PA 又右移了 12 位（数值比实际 PA 小 4096 倍），随后却与未移位的 PA 范围 `>= 0x800000000` 比较，于是每页都判失败——v1 上机表现正是 `Hooks main 0/20`、`In=0`。v2 改为 Fenestra 自带探针与实机验证过的 aspect/desqueeze 载荷使用的 `par & 0x0000fffffffff000`，并新增 `Slot scan` 行（`rd/wr/match`）用于区分未映射、只读、槽值不匹配与已安装。
- **Diagnostics 自动刷新与计数（v4 起；v8 增预览字段）**：UI 任务每次 tick 检测 `g_stat_entered/g_stat_main/g_stat_applied/g_stat_reason` 等变化，变化即置 `g_ui_dirty` 重绘（修复 v2 拍完照回来看到旧快照的问题）。`gate` 第一条语句累加 `g_stat_entered`（`In`），随后立即按 `expected_is_main(orig_addr)` 累加 `g_stat_main`（`M`，Enable=Off 或条件跳过之前也计），`App` 仅在主图 `filmhdf_apply_nv16` 返回 `Z8_FS_OK` 后增加。v8 Diagnostics 格式：`In# M# App# PV# E# NEON|Scalar`（`PV`=最近一次预览 bundle 成功数 0–3，`E`=预览错误码；见 RUNBOOK）。
- **核心算法文件未变**：`z8core/*` 与 `z8core_neon/*` 的 Z8 算法核心与 v2/v4 相同；v11 相对 v4 的源差异集中在 `fenestra_native.c`（预览校验/主图快照指纹/预览从主图缩放）、`zf_hook_slots.h`（58 槽）、`filmhdf_core.{c,h}`（新增 `filmhdf_resample_nv16`）；v9/v10 的 `is_full_res` 参数与预览 HDF-only 覆盖已移除（见 `../../source/zf-filmsim-hdf/evidence/build_receipt.json` 与 v4 源码快照）。
- **v5 诊断改动（仅只读观测）**：`process_image()` 在复制描述符后、字段校验前，若 `16≤w,h≤8192` 且 `(w<2048 || h<1024)`，累加 `g_stat_preview_n`；`g_stat_desc_w/h` 记录最近一次已映射描述符宽高（v6 起覆盖所有尺寸，不再只记预览尺寸）；其它验证、`record_reason(REASON_PREVIEW_SKIP)` 分支、管线与像素写入与 v4 完全一致。该读数只说明 main 门收到的描述符尺寸/预览尺寸次数，**不证明**它就是 MPF/IFD1 的来源，也不证明处理它即可修复机内回放。
- **v6 门级诊断改动（仅只读计数）**：① 11 个 unique target 命中计数（顺序：0 `0x40e734c4`(main)、1 `0x40e73990`(main)、2 `0x40e739b4`(main)、3 `0x40e73e18`、4 `0x40e740bc`、5 `0x40e740e0`、6 `0x40e7432c`、7 `0x40e74350`、8 `0x40e7461c`、9 `0x40e74e60`、10 `0x40e77904`(main)；main 为 0/1/2/10，共 20 槽）；② main 集合门级出口：C=`ctx` 未映射、X=`ctx+4!=0`、K=conditional 跳过、J=`job+0x18!=0`、F=frame/job/image 未映射；③ `process_image` 阶段：N=进入次数（在描述符翻译探针之前）、D=描述符未映射、V=字段校验拒绝（覆盖两处 `REASON_DESC_REJECT` 返回）、L=平面校验失败（三处返回各计一次）、B=busy 跳过、W=config/maps/workspace 前置失败（三处返回各计一次）、G=调用管线次数；④ 恒等式（前提 Enable=On 且未 stopping）：`sum(t)==In`、`t0+t1+t2+t10==M`、`M==C+X+K+J+F+N`、`N==D+V+P+L+B+W+G`（P 与 V 对预览尺寸且字段非法的描述符会重叠，此时需减去重叠次数）。其它门控/验证/原因码/像素路径不变。
- **v7 预览描述符探测改动（仅只读）**：`zf_hook_slots.h` 加 7 个 `0x40e74e84` 槽（地址 `0xa02bdfc08/0xa02be2c38/0xa02be68f0/0xa02bed710/0xa02bf4108/0xa02bf6cd8/0xa02bfdb18`，来自 date-stamp E4 冻结 EG 初始化记录）；`target_index` 增索引 11，conditional 跳过组加入 `0x40e74e84`（`!conditional` 跳过）；`refresh_hooks` 统计 `g_stat_slots_84_active`；gate 在每次 main 入口置 `g_probe_armed=1`，于预览目标（`0x40e74e60/0x40e74e84/0x40e7461c` 经 conditional 跳过之后）每快门只探一次：`frame=ctx+0x18`、`S=frame+0x618`（需 `ram(S,0x98)`），对 `S+0x20/0x48/0x70` 校验映射后读 40B 描述符，记录 w/h/f0/f1/pitch[0]/pitch[1]、`dw=ram(desc,40,1)`、`pw=两平面 dma 经 0x41146ec4 alias 后按 span=(bh-1)*pitch+bw 做 ram(cpu,span,1)`；**不写描述符/像素**。
- **钩子门逻辑**：主图分支逐行沿用同固件 spectral-film 插件 `spectral_pre` 的筛选条件：校验 `ctx`/frame/job/image 指针映射、读 `image+0x30` 的 40 B 描述符、只处理主静止图（`f0=1,f1=0,x=y=0,w>=2048,h>=1024,w%4=0`、pitch 64 B 对齐、两平面地址可写且不重叠），把 NV16 双平面交给 `filmhdf_apply_nv16[_neon]`，成功后按段调用 Zf `0x40d30e58` 清图像平面的 D-cache 并 `dsb sy`，然后无论处理与否均调用原函数。v8 预览分支在通过 conditional 跳过的 `0x40e74e60/0x40e74e84/0x40e7461c` 门调用原函数前运行 `process_preview_bundle(ctx)`；主图分支在 `process_image` 前 arm `g_pv_pending=1`。
- **内存**：默认工作区按需通过 `rtos.memory.allocate` 申请：HDF 启用时 512 KiB，仅 Grain 时 96 KiB；申请失败则记录原因并保持原图不动。默认不使用堆（0 B）直到 Enable=On 且有非 Off 阶段。
- **失败隔离**：所有指针解引用前先做 `core.translation` 探针；描述符/格式/工作区/maps 检查失败都提前返回原图；处理自旋 busy 时跳过（返回原函数）。管线错误写入 Diagnostics 原因码并仍调用原函数。
- **NEON 与标量**：`src/z8core_neon/` 是同一组 Z8 核心文件的 `neon_` 符号前缀副本（`src/neon_rename.h` 90 个全局符号重命名）；入口、UI、钩子门、缓存清理始终是标量代码；仅当 `CPACR_EL1` 允许 EL1 FP/SIMD 时才走 NEON 副本（v3 上机读数行末为 `NEON`，说明真机 EL1 允许 FP/SIMD）。
- **Fenestra 许可/SDK 边界**：模块只包含 Fenestra v1.0 公共头文件与 `src/memory.c` 模块侧库；不改 Fenestra Core/Port，不依赖私有地址表；不写内部 NVM（配置只写卡文件）。

## 4. 证据链

### 4.1 事实（离线可复跑）

| 项 | 结果 | 收据 |
| --- | --- | --- |
| Fenestra 包合法性（v11） | `validate_package` PASS：182,412 B / image 282,784 B / 4 段 / 7 重定位 / entry_abi=2 / header 144 B / required 0x3f0000 / optional 0x400000；module id/file = `zf-filmsim-hdf` / `zf-filmsim-hdf.wlm` | `../../source/zf-filmsim-hdf/evidence/offline-verification.json`、`../../source/zf-filmsim-hdf/evidence/module.json` |
| 未定义符号 | 0（`llvm-nm -u` 空） | `../../source/zf-filmsim-hdf/evidence/offline-verification.json` |
| 标量路径 FP/NEON 隔离（v11） | 地址 `< 0x17b5c` 的函数含 v 寄存器/FP 指令数 = 0；NEON 段起于 `0x17b5c`，含 v 指令函数 67 个 | `../../source/zf-filmsim-hdf/evidence/offline-verification.json` |
| 无槽缓存维护指令 | `llvm-objdump` 全模块 `civac` 指令数 = 0（仅图像平面路径保留 v2 的 `0x40d30e58` clean 调用） | `../../source/zf-filmsim-hdf/evidence/offline-verification.json` |
| 源文件与 v4 差异（v11） | Z8 核心算法文件不变；差异为 `fenestra_native.c`、`zf_hook_slots.h`（+7 个 `0x40e74e84` 槽）、`filmhdf_core.{c,h}`（`filmhdf_resample_nv16`） | `../../source/zf-filmsim-hdf/evidence/build_receipt.json`、v4 源码快照 |
| 上游 HDF 黄金参考 | 20/20 still HDF XM6 参考哈希与 ARM kernels 一致（`test_hdf_reference.c`，标量构建） | `../../source/zf-filmsim-hdf/evidence/hdf-reference.txt` |
| 上游 Zf Grain 参考 | 4/4（强度 3/6 × ZfExact/Sharp）与独立 XM6 参考 `zf_grain_xm6_ref.c` 逐字节 0-diff | `../../source/zf-filmsim-hdf/evidence/grain-reference.txt` |
| 插件核心自测 | config CRC/范围/损坏拒绝、ZFG1 合成/校验、HDF only/Grain only/both、错误路径不改图全部 PASS | `../../source/zf-filmsim-hdf/evidence/host-tests.txt` |
| 主机性能（x86，仅参考） | 2048×1024：HDF Strong 0.100 s（47.7 ns/px），Grain 6 Large Sharp 0.062 s（29.6 ns/px）；按主机估算 24 MP 约 1.9 s 标量 | `../../source/zf-filmsim-hdf/evidence/host-benchmark.txt` |
| 钩子槽来源 | 58 槽 / 12 种目标 / 20 个 main 槽（51 原表 + 7 个 `0x40e74e84` 预览互补槽）；两份源文件 SHA-256 记录在案 | `../../source/zf-filmsim-hdf/evidence/offline-verification.json`、`../../source/zf-filmsim-hdf/evidence/upstream-provenance.json` |

### 4.2 推断（有依据但未经真机确认）

- Zf 同固件（`6891edd2…`）的钩子槽地址与偏移来自 `zf-spectral-filmsim（外部同固件插件）` 的 r71 静态/源码级取证（其 `docs/12` 与 `native_payload.c`）。本轮没有重新做 Ghidra 取证，只复用同一固件的已验证表。
- 描述符 `image+0x30`、frame+0x600/+0x620、job+0x18 解释沿用同固件 spectral-film 插件的静态结论。
- 从条目描述符解出的是 YCbCr 4:2:2 双平面（NV16），pitch 64 B 对齐；插件按 `y_stride=pitch[0], c_stride=pitch[1], height=h` 交给 HDF/Grain 管线。
- 卡上 `FILMHDF.CFG` 与 `ZF_GRAIN.BIN` 路径使用 `A:\FENESTRA\`（slot 0 独占卡），与 Fenestra v1.0 文档一致。
- **v3 回归归因**：v3 相对 v2 的两次行为性改动——(a) entry 即无条件 CAS 安装 51 槽，(b) 新 CAS 槽所在 cache line 做一次 `dc civac`+`dsb sy`——是 v3 Off/On 都损坏图像的最可能来源（槽间距 0x18 共享 64 B 行，清洗写回可能覆盖同一行相邻固件字段；早期拦截也可能影响启动期调用）。两者已在 v4 全部移除，但**未做单变量隔离**，不能断言具体是 (a) 还是 (b)。
- **v2 的 `In 0` 解释**：v2 Diagnostics 从不因计数变化自动重绘，读数只是 Enable 切换时的旧快照；v3 上机已证明钩子确实会被静止链调用（In/M/App 均增长），因此 v2 的“stock 启动期缓存槽指针”旧推断作废。

### 4.3 未知 / 未验证（必须如实上报）

1. **上机状态**：v1 加载/菜单正常但全 0 无效果（PAR 掩码缺陷，作废）；v2 槽安装成功（`Hooks main 20/20 act 51/51`、`Slot scan rd/wr/match 51/51`），用户回传 DSC_2279（v2，昨晚版本）并称“v2 看起来对的”；v3 读数正常增长（Off `In 7 M 2 App 0 R 0 NEON`，On `In 14 M 4 App 1 R 0 NEON`）但 DSC_2282（Off）/DSC_2283（On）均严重色阶损坏（作废）；v4 上机（DSC_2300.JPG）主图 6048×4032、DQT 正常、HDF 可见，但嵌入预览未处理（见第 8 条）；v5 上机（DSC_2301.JPG）主图同样正常，读数 `In 7 M 2 App 1 R 0 P 0 0x0 NEON`；v6 上机（DSC_2302.JPG）读数 `In7 M2 App1 R0 P0 604…` / `C0 X0 K1 J0 F0 N1 D0 V…` / `t 0 1 1 0 1 1 1 1 0 1 0`（屏幕照，两行被相机截断），证明第二条 main 入口为 conditional 跳过、预览不走 main 的 `process_image`；v7 上机（IMG_3306/3307 屏幕照）：`Pv20 640x424 1/0 11 640/640`、`Pv48 1620x1080 1/0 11 1664/1664`、`Pv70 160x120 1/0 11 192/192`、`84 s7 h1 t84`、`In8 M2 App1 R0 NEON`；v4 保留为回退基线。**v8 已上机验证（2027-01-01）**：拍前 `In0 M0 App0 PV0 E0 NEON`，连拍 3 张后 `In24 M6 App3 PV3 E0 NEON`；DSC_2304/2305/2306 的 MPF1/MPF2 预览与 HDF 主图偏差 0.375–0.497%、IFD1 2.75–3.17%（报告 02）；随后 2307/2308（Grain Zf Exact）确认主图 JPG 已带颗粒（平坦区 Y 标准差约 3.6，Grain Off 约 1.0），但发现预览档位误用 full-res（报告 03）；v9 上机反馈缩略图颗粒仍过强/对比度高（已作废）；v10 预览仅 HDF 被否决（已作废）；**v11 预览从主图缩放候选未单独上机**（`physical_qualified=false` for v11）。
2. **v3 回归根因未隔离**：v4 同时回退 (a) 早装与 (b) 槽 cache 清洗到 v2 行为；若将来重试其中之一，必须单变量上机验证。
3. **CPACR_EL1.FPEN**：真机已由 v3 读数行末 `NEON` 证实允许 EL1 FP/SIMD；若其它环境显示 `Scalar`，会自动回退标量（正确性不受影响，但单张处理可能秒级）。
4. **时间窗**：处理是同步跑在静止 JPEG 关键路径上的；主机外推 24 MP 标量约 1.9 s、NEON 预计更快但相机上未测（等待用户回填快门延迟）。若快门延迟/超时/写卡异常，按 RUNBOOK 报告。
5. **v8 预览处理代码**：`process_preview_bundle()` 在通过 conditional 的预览 gate 运行；先全量校验三描述符后再写像素，任一校验失败不改任何字节（E 码回填）；校验含**跨描述符 15 对平面重叠**（E61）与**对主图描述符平面的最佳努力重叠检查**（`frame+0x600→+0x30` 仅在指针映射可读 0x58 且 f0/f1 合法时比较，不可读/非法跳过、不阻塞；存在重叠则 E62）；同快门重复 gate 由守卫（S+六 dma+设置签名+每平面 4×4 采样内容指纹）识别为已处理字节并跳过（PV/E 保持不变），新快门即使复用同一组缓冲也会因新渲染内容而正常处理；`g_pv_pending` 每快门最多消费一次；x/y 未在其它机型路径探过；v8 真机 FX L 6048×4032 路径 PV3 E0 表明 x=y=0 校验通过；若 x/y 非零会以 E41/E42/E43 拒绝全部三描述符（保持原样）；v11 起预览 bundle 不再单独跑 HDF/Grain：要求 `g_main_done_valid` 且当前 `frame+0x600→+0x30` 主图描述符与已处理快照一致、8×8 采样指纹一致（否则 E63、PV=0、不写任何预览字节），再用 `filmhdf_resample_nv16` 将处理后的主图 NV16 面积平均缩到 640×424/1620×1080/160×106@y7+中性条；像素格式 NV16 是从同一 40B 描述符 ABI/`f0/f1=1/0`/pitch 对齐得到的**推断**；主机标量 canary 已在 640×424 p640/640、1620×1080 p1664/1664、160×120 p192/192 上 HDF Medium 通过（rc=0, stage=1, guard OK），NEON 路径待真机。相机行宽约 30 字符，各行在 128B scratch 构建后若 >30 字符只显示 `ovf`。
6. **与其它 Zf 插件共存**：若另一个插件已占用同一槽（当前值既非 stock 也非我们的 gate），本插件不抢占并跳过该槽；v4 在 Enable=Off 时不安装钩子（不占槽），Enable=On 时才 CAS；实际冲突场景未测。
7. **失败码**：Diagnostics 的 `PV`/`E` 值含义见交付件 `RUNBOOK.md` §3.2（E=0/11/2x/3x/4x/5x/60/61/62/63/70/80/90/100）；真机 v8 仅验证 E=0 路径，其余 E 码未在真机触发；v11 起预览路径不检查 Grain maps（E70 仅主图路径可能产生）；预览来源主图未就绪/描述符或指纹不匹配返回 E63（PV=0，不写预览）；预览校验失败时保持原样并仍链到 stock 编码（设计如此，真机未逐一验证）。
8. **嵌入预览处理（v8 已上机验证；v11 改名+预览从主图缩放候选未单独上机）**：2027-01-01 v8 真机三张 DSC_2304–2306 的 MPF1/MPF2 RMSE 0.375–0.497%、偏差由 −1.9 变为 +0.1/+0.27，三张均低（非仅最后一张）；IFD1 仅方向性（2.75–3.17% vs 未启用 4.21%、v6 5.459%）；用户机内不放大/放大回看观察为 HDF 可见（文件不能证明回看使用哪份缓冲）。颗粒问题见报告 03（v9 已作废）与报告 04（v10 预览仅 HDF 候选）。早期：2300/2301/2302（v4/v5/v6）主图正常（6048×4032、DQT 1–3）但嵌入预览未处理（2302：MPF[2] RMSE 1.88%、MPF[1] 1.85%、IFD1 5.46%；未启用 2293 基线 0.37–0.38%）；2298 的 160×120 IFD1 与 NEF IFD0 缩略图逐字节相同（`ffca8a58…14e48`）。v6 上机：`In7 M2 App1 R0 P0 604…`、`C0 X0 K1 J0 F0 N1 D0 V…`、`t 0 1 1 0 1 1 1 1 0 1 0` → 第二条 main 入口是 conditional 跳过（K1），仅一条 main 路径进入 `process_image`（N1，App1）；非 main 命中为 t4/t5（A 跳板 `0x40e740bc/0x40e740e0`→`0x40e73e18`）、t6/t7（B 跳板 `0x40e7432c/0x40e74350`→`0x40e74104`）、t9（预览跳板 `0x40e74e60`→`0x40e7461c`）；t8（直接 `0x40e7461c` 槽）为 0。离线 Ghidra 反编译（本地 run02 副本）确认：
  - `0x40e74e60`（conditional=false）与互补的 `0x40e74e84`（conditional=true）是预览编码跳板，都调 `0x40e7461c`（paired_preview_encode）；后者原来的 51 槽表里缺失，v7 补 7 槽。
  - 预览描述符读取位置：`0x40e6ffc4` 读 `R[600]+0x30` 并复制 `S+0x48`/`S+0x20` 进渲染请求；`0x40e6fdb8` 读 `S+0x48/+0x20/+0x70`（含 S+0x70 几何 +0x78/+0x7a/+0x86/+0x90）；`0x40e7461c` 分别以 `S+0x48`（大预览→Y+c0/140/990）和 `S+0x20`（小预览→Y+a0/120/970）为源，末尾调 `0x40e74c68` 用 `S+0x70` 编码微缩略图（→Y+e0）。
  - 既有 date-stamp E2/E4 线用同一组 19 个预览槽（7×`0x40e74e60` + 5×`0x40e7461c` + 7×`0x40e74e84`）处理 `S+0x20/+0x48/+0x70` 并报告 E3 实机“普通回看已有戳”，但 E4 的 38 hooks 实机发生 Fenestra panic（E4R 改共享绑定，仍无实机验收）；具体记录见 `reports/cross-shared/date-stamp-zf-extras-e2/e4/e4r-20261104.md`。
  - v7 只读探针（IMG_3306/3307 屏幕照）已记录 `S+0x20` = 640×424、`S+0x48` = 1620×1080、`S+0x70` = 160×120，均 f0/f1=1/0、pitch 640/640、1664/1664、192/192，dw/pw=11；7 个 `0x40e74e84` 槽全装（`84 s7 h1 t84`），命中来源为 `0x40e74e84`（conditional=true 分支），作为 v8 预览像素处理设计的依据。
- **v8 预览处理改动（v11 改为预览从处理后的主图缩放生成）**：在通过 conditional 跳过的预览 gate（`0x40e74e60`/`0x40e74e84`/`0x40e7461c`）调用原函数前执行 `process_preview_bundle(ctx)`；main 路径到达 `process_image(image+0x30)` 前才置 `g_pv_pending=1`，预览 bundle `atomic_exchange` 每快门最多消费一次（覆盖预览先于/晚于 main 两种顺序）。先做全量校验（不写任何字节）：`frame=ctx+0x18`、`S=frame+0x618`（`ram(S,0x98)`）；三描述符 40B 可读（不要求描述符可写）、`f0==1,f1==0,w>=16,h>=16,w<=bw,h<=bh,bw/bh<=8192,pitch>=bw,pitch%64==0,w%4==0,h%2==0`、`x==0,y==0`、`dma!=0/16 对齐/dma 可读 span=(bh-1)*pitch+bw<=0x40000000`、`dma→0x41146ec4 alias` 可写、两平面不重叠；再检查六个预览平面两两不重叠（15 对，含跨描述符 Y-vs-C；重叠→E61），并对主图描述符 `frame+0x600→+0x30` 做最佳努力重叠检查（仅当指针映射可读 0x58 且 f0/f1 合法才比较，不可读/非法直接跳过、不阻塞；重叠→E62）。任一失败置 `E=reason*10+idx`（21–23 描述符未映射、31–33 字段非法、41–43 x/y 非零、51–53 平面非法）或 bundle 码 11/60/61/62/70/80/90/100，`PV=0` 且立即返回、不改任何预览像素。全部通过后 `load_settings`，用同快门重复守卫（S+六 dma+设置签名+每平面 4×4 采样指纹；命中即已处理过同一组字节，直接返回不动 PV/E）；未命中则查 settings/config（休眠=100）、maps（70）、workspace（60）、g_busy（80），再逐个调用 `filmhdf_apply_nv16(_neon)` 并 `mark_workspace_dirty` 清 cache（管线失败分支也清一次，与主图路径一致）；`PV` 记本次成功数 0–3、`E=0`；全部通过校验后若管线中途失败（90）可能已写前面描述符（不回滚，文档写明）。
9. **颗粒观感（v9/v10 未过；v11→v12 改由处理后的主图缩放生成预览）**：2307/2308（Grain Zf Exact）文件核对显示主图 JPG 已带颗粒（平坦区 Y 标准差 3.80/3.63 vs Grain Off 1.10–1.17），预览 MPF[2] 也约 3.7–4.0；v9（预览 reduced-res 档位）上机后用户仍反馈缩略图颗粒过强/对比度高、主图偏细；v10 预览仅 HDF 被用户否决“我要预览图和主图一模一样”，并提示“可以从主图做尺寸压缩”。v11 据此在主图处理完后把处理后的主图 NV16 面积平均缩小写入三预览（160×120 用 160×106@y7 + 中性条），预览含与主图相同的 HDF+Grain；v11 在真机上因 `pv0 E63` 未写预览而作废；v12 改为在主图门即写三预览并保留预览门快照/补做路径，2027-01-01 真机确认可用（见报告 06 §6）。
10. **DSC_2298 异常未解释**：JPG 3840×2160（EXIF 同）、DQT 全 255（质量 1、主图严重色块），NEF 满幅 6064×4040 正常；同一 CFG 下 2300 正常；当时卡上另启用 zfvpmods.wlm 等真机未验证模块。v4/v5 只改像素平面，不写 JPEG 头/尺寸/DQT；离线标量 3840×2160 HDF Medium 哨兵测试通过（guards OK），真因未定。

## 5. 复现

```bash
# 在项目根目录；需 Python 3.11+ 与 LLVM clang/ld.lld
python source/zf-filmsim-hdf/tools/build_plugin.py \
  --fenestra-src <Fenestra v1.0.0-zf-c301 source> \
  --output <build dir>
```

对应交付件源码快照：`source/zf-filmsim-hdf/`。
