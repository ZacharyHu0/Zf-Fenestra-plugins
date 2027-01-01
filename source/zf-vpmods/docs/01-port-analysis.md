# zf-mods Video + Photo → Fenestra v1.0 Zf C3.01 移植分析（v1）
> 注：本文为 2026-12-31 v1 阶段移植分析（当时方案 5345 条）；v2.5 最终状态（5449 条）与后续更正以 [PROGRESS.md](../PROGRESS.md) 和 [01-port-report.md](../../../doc/zf-vpmods/01-port-report.md) 为准。文中 `tmp/...` 为原工作目录记录，未随本仓库提供。


> 日期：2026-12-31。上游：QHXWL/zf-mods v0.5.8-beta2（commit 1539d147d7128d2fddb94077b0c26cef35356fd1）；
> 目标框架：ZacharyHu0/Fenestra tag v1.0.0-zf-c301（commit be60ed0cbd80f2053021be73543f084c648e437e）；
> 目标固件：Nikon Zf C3.01（EG sha256 6891edd2…fe08，79,144,341 B 无 CRC 镜像）。

## 1. 范围：zf-mods 的 Video 与 Photo 特性

zf-mods README 分类（docs/features-and-menus.md）对应的 feature id（scripts/library/features/）：

- **Video**：10-video-core（共享基座）、11-nraw、12-open-gate、13-prores、14-video-quality、15-log、23-log-nr、21-desqueeze、34-5k4、46-vertical-video。
- **Photo**：16-image-area、17-burst（含 Recall shooting functions）、18-hplus-fps、19-pixel-shift（在 modlib 里归 base-essentials 但文档归 Photo）、27-sub1s-interval、48-date-stamp。

zf-mods 不是“模块”，而是 **stock-relative 二进制补丁集**（XOR mask + 从用户自己固件拷贝字节），
通过 USB/SD 改包刷写；它的可执行补丁以 Python 数据（scripts/library/features/*.json）与应用内嵌
ZFMLIB02 容器（app/embedded/zf-mods-library.zfm）两种形态发布。应用按 bank 组合构建：
`base-essentials`（恒选）+ 8 个可选 bank + `glue/mask_<glue_mask>`（按所选 bank 变体化的共享补丁）
+ 动态 W2 端点补丁。

本次迁移选定的范围等同于 zf-mods 的 **mask03 组合**：
`base-essentials` + `photo-shooting`(bit0) + `video-log`(bit1) + `glue/mask_03` + W2 补丁。

## 2. 数据与证据

- 容器解析：`tmp/v1mig/zfm_extract.py`（可用；已把 header/banks/glue 解到 `tmp/v1mig/zfm/`）。
- mask03 记录统计（`plugin/zf-vpmods/tools/build_assets.py` 的 `build_receipt.json`）：
  - bank base-essentials 98 条、photo-shooting 1265 条、video-log 1287 条、glue/mask_03 152 条；
    加 W2 补丁 1 条 → 共 2803 条。
  - 其中 37 条 video-log 记录落在 `VA < 0x40200000`（32-runtime 2 条 + 15-log/23-log-nr/11-nraw/13-prores 代码洞 35 条）。
  - base-essentials 中非 Video/Photo 类别特性：00-platform（Fenestra link81，19 条 + glue 里 1 条 273,260 B core）、
    01-language 2 条、22-battery 19 条、26-shutter-sound 23 条、29-focal-length 5 条、28-localization 9 条
    （1 条 menu_text hook + 8 条 29 语言解锁 patch）。
- W2 端点（modlib.rs `W2_SITE_VA=0x41147D80`、`W2_STOCK_END=0x408D3EF0`、`glue_w2_max[3]=0x409F9FB0`）：
  - 0x41147d80 处 stock 指令 `movz/movk x8, 0x408D3EF0`（08de87d2a811a8f2），mask03 需改为 `0x409F9FB0`
    （08f693d2e813a8f2）。它扩展 boot 复制区间 `[0x40200000, W2_end)` 以覆盖 zf-mods 在 ≥0x408d3ef0 的代码洞。

## 3. Fenestra v1.0 Zf 的硬约束（源码/工具实测）

1. **NOR 覆盖（FNOR）**：`targets/zf-c301.json` 的 NOR 布局（`nor_layout_offset=0x4b2dc20`）给出
   LOADER `[0x40000000,0x40160000)`、SOLID `[0x40160000,0x45980000)`、SNOR_USER `[0x45980000,0x48000000)`；
   窗口 VA = `0x40000000 + nor_offset`，EG 镜像文件 offset 0 对应 `nor_offset=0x160000`（VA 0x40160000）。
2. **`code_begin=0x40200000`**：`fxi_nor_check_span_target()` 拒绝任何 `va < 0x40200000` 的 CODE 条目
   （`src/nor_redirect_spans.c`）。
3. **protected_ranges（57 段）**：含整段 `[0x40160000,0x40200000)`、37 个 Core hook 路由站点、15 个 Port 路线站点
   （NOR getter/copy_submit/callback/MMU gate、card fmt、nvm guard）以及资源函数体范围。
   ★ XIP 页的覆盖按 **4 KiB 整页**检查 protected（`native_nor_cpu.c: target() → check_protected_and_self(round=!ddr)`）；
   DDR-backed 页按字节粒度检查（`range_is_ddr_backed` → `fx_translation_probe` 判 PA 是否落在 DDR [0xa00000000,0xa40000000)）。
4. **两个 boot 复制窗口（0x41147ce4 mode0/mode1，均在 0x40d6eefx/0x40d6f018 被调用）**：
   - mode0：`[0x40C00000, 0x412667a4)`；mode1：`[0x40200000, W2_end)`（stock 0x408D3EF0，zf-mods 延到 0x409F9FB0）。
   - 它们与数据段复制（`0x40d6eee0 bl 0x40cac328(x1=0xa02bc9000, x2=0x44c98000, len)`）都在同一个 boot 初始化函数里，
     经 `0x40cac328` → `0x40cac220 copy_submit`（Fenestra 路由站点）。
   - 窗口内页在复制后被映射为 DDR backing（`0x41147e3c` → `rtos.mmu.map` 等）。
   - 结论（推断）：Fenestra 覆盖若在复制之后应用，窗口内调用 `fx_native_mmu_patch_ddr_in_place`（字节级）；
     窗口外（>W2_end 且不在 mode0 窗口，例如 0x40966980 date-stamp 洞）走 XIP shadow 页。时序由 QEMU 实证。
5. **Fenestra v1.0 自己的占用**：veneer 岛 1,248 B @ 0x401a0000（52 条 route × 24 B）；
   Frozen Card Loader @ 0x401fd000..0x401ff000；control page 0x401ff000..0x40200000；
   Core/Port 为 FNB3+FPI1 PIE DDR 载荷（不占 0x401a0000 线性空间）。loader zplugin 只改镜像偏移
   ≥0x9d000（VA≥0x401fd000）与 `0x40d64e7c` 所在 flash 单元。
6. **菜单/文本 hook 站点同址**：Fenestra v1.0 的 4 个 base hook 之一 `camera.menu.page.get = 0x403e42b4`（route 索引 27，
   veneer = 0x401a0288）、`camera.menu.text.get = 0x40338ee8`（route 索引 24，veneer = 0x401a0240）
   与 zf-mods `30-menus`、`28-localization` 的 hook 站点完全重合。

## 4. 冲突与适配设计

### 4.1 丢弃旧运行时（由 Fenestra v1.0 取代）

- `00-platform`（Fenestra link81 core 273,260 B @0x401a0000 + 19,424 B @0x401e2b70..0x401e7798 + 16 hook 站点）
  全删（glue 1 条 + base-essentials 19 条）。
- ~~非 Video/Photo 的 base-essentials 特性（01-language、22-battery、26-shutter-sound、29-focal-length）全删（49 条）。~~ **（2027-01-01 已作废：** v2.1 真机按 MENU 崩溃 + QEMU 复现 + 依赖审计发现 30-menus→29-focal-length、29-focal-length→22-battery 等悬挂引用；v2.3 起改为**除 00-platform 外保留全部 base-essentials**（恢复 01-language/22-battery/26-shutter-sound/29-focal-length），审计 dangling=0；28-localization 的 8 条语言解锁仍删。详见 `deliverables/zf-vpmods-v2.3-20270101/README.md`。）**
- 28-localization：保留 menu_text hook 语义（由模块安装）+ glue03 的 `0x40918800`(120 B)/`0x40918878`(6806 B)
  文本分发与多语言文本表；删 8 条 29 语言解锁 patch（非 Video/Photo 范围）。
- 00-platform 的 15 个 hook 站点（ui wait/poll ×10、ptp ×3、menu_navigate 0x403b8024、system_dispatch 0x40d64e7c）不安装。

### 4.2 保留但 <0x40200000 的内容 → 由 native v4 模块用页表 shadow 安装（11 页）

| 页 VA | 内容 | 来源 |
| --- | --- | --- |
| 0x4018e000 | 32-runtime warm start（84 B） | video-log |
| 0x4018f000、0x40190000 | 32-runtime RAW geometry 副本（0x4018f000..0x40190950） | video-log |
| 0x40198000、0x40199000、0x4019a000、0x4019b000 | 15-log 洞（0x40198000..0x4019bd90）+ 23-log-nr（0x4019be00..0x4019bf00） | video-log |
| 0x401e8000、0x401e9000 | 11-nraw 洞（0x401e8000..0x401e9fe8） | video-log |
| 0x401ee000、0x401ef000 | 13-prores 洞（0x401ee540..0x401ef060） | video-log |

stock EG 中这 11 页全为 0（已核：0x4018e000-0x40191000、0x40198000-0x4019c000、0x401e8000-0x401ea000、
0x401ee000-0x401ef000 非零字节 = 0）。历史页面表证据：`[0x40196000, 0x40200000)` 恒等映射 VA=PA 可执行
（`devtools/zf-qemu/notes/zf-zero-region-all-versions-20261029.md` 更正段）。
模块采用 `plugin/zf-c64-slots/src/zf_slots_payload.c` 已验证的 PTE 原地改写技术（AT S1E1R 取 PA、
walker `0x40172608`、TLB invalidate `0x4016f1d0`、MMU context `0xa04d53580`）。

### 4.3 两个 hook 站点的链式恢复（2 页 shadow）

zf-mods 原链（依赖 link81）：site → zf-mods 处理器 → tail-call link81 `fx_zf_menu_page`/`fx_zf_menu_text`。
Fenestra v1.0 链：site → Fenestra route（veneer）→ Core `fx_port_menu_page`/`fx_port_menu_text`。
适配后链：site → zf-mods 处理器（overlay 里，fallback 分支改指 Fenestra veneer）→ Fenestra Core。

- 模块 shadow 0x40338000 / 0x403e4000 页（**必须在 Fenestra route 安装之后 copy 当前页**，保留 route 页其余
  overlay 补丁），把站点 4 B 改为 `b 0x40918800` / `b 0x40942e00`；
- 页级 protected 冲突的 3 个字（见 §4.4）也由模块在 copy 后写入：0x40338000 页的 0x40338a1c / 0x40338aec，
  以及 0x40d6f000 页的 0x40d6f1ec（该页新增为模块 shadow 页）→ 模块共 shadow 11 + 3 = 14 页；
- overlay 内：`0x40942e9c: b 0x401de4b0 → b 0x401a0288`（menu_page），`0x409d822c: b 0x401de680 → b 0x401a0240`（menu_text）。
- 依据：`scan_refs.py` 全量扫描 mask03 记录，除这两处外无任何记录引用 link81 区或 32-runtime（除内部自引用）。
- 28-localization 处理器 0x40918800 对 `w1≥0x6000` 查 0x40918878 文本表（141 项 ×14 B），否则 `b 0x409d8200`
  （17-burst 文本表处理器），后者查 87 项 ×0x76 表 @0x409e0000，未命中 fallback 到 Fenestra menu_text veneer。

### 4.4 FNOR 覆盖文件（5345 条；3532 SOLID + 1813 LIVE_DATA 段；全部 ≤256 B 分块）

`tools/build_assets.py` 生成 3 个 **FNOR v2** 文件（依据 QEMU 实证，见 §4.6）。记录级来源共 3838 个逻辑段
（2025 SOLID + 1813 LIVE_DATA）；**每个 span 再按 ≤256 B 连续分块**（`MAX_ENTRY_BYTES = 256`，每块保留原 flags、
各自的原像子片 SHA-256 与 payload 子片；QEMU 发现未经分块的多 span 批在 bind 的 original 校验/DDR 快照阶段
会触发 FX_INTEGRITY，见 §4.6 与 `QEMU_FINDINGS.md` §9），分块后共 5345 条：
- `zfvpmods-shared.nor`：glue/mask_03（除 0x401a0000 旧 core）+ base-essentials 保留部分（30-menus、31-settings、
  19-pixel-shift、16-image-area 1 条）→ 逻辑 178 条（含 16 LIVE_DATA），分块后 **523 条**，127,485 B
- `zfvpmods-video.nor`：video-log bank 中 ≥0x40200000 的记录（含 fallback 重定向）→ 逻辑 1533 条（含 535 LIVE_DATA），
  分块后 **2004 条**，288,237 B
- `zfvpmods-photo.nor`：photo-shooting bank 全部（≥0x40200000）→ 逻辑 2127 条（含 1262 LIVE_DATA），
  分块后 **2818 条**，385,539 B

- SOLID 条目（2025 条，flags=1 带原像）只覆盖窗口 VA `< 0x448D7000`（§4.6：data-image 的 flash 侧窗口 VA ≥ 0x448D7000
  会让自动应用返回 FX_STATE 并拖垮整批/模块 bind）。
- DATA 记录（运行时 VA ≥ 0xa0000000，658 条记录）改为 **FNOR v2 LIVE_DATA 条目**（flags=2，`nor_offset`=运行时 VA，
  原像=stock 数据段字节），并按 **非零 XOR mask 连续段**拆分（mask==0 的字节不写、不进 span）：QEMU 实测
  0xa028290a0（16-image-area，128 B）的 offset 28/60/92/108 在 bind 时已被运行期从 0x00 改为 0x01，
  若把这些 mask=0 字节纳入原像校验会令整批返回 FX_INTEGRITY；拆成非零段后仅写真正要改的字节。
  658 条记录拆成 1813 个 LIVE_DATA span（每 span 再按 ≤256 B 分块，见上）。
- W2 端点记录（0x41147d80）**不再写入**：QEMU 证明 W2 拷贝发生在模块 bind 之前，目标页已被映射为 DDR-backed
  同址可写窗口（0x40942e00 直接原地写成功），无需扩展拷贝终点。
- 页级 protected 检查：0x40338000（站 0x40338ee8）与 0x40d6f000（资源 getter protected 0x40d6f4c4..59c）上另有 3 个
  overlay 字（0x40338a1c、0x40338aec、0x40d6f1ec），已改由模块 shadow 页写入（见 §4.2/4.3），故 FNOR 的
  page-level protected 冲突为 **0**。
分块前后覆盖的 SOLID 逻辑段不变（452 个原有 SOLID 页；分块后 verify_assets 统计 495 个 4-KiB 页含 LIVE 落页，
仍 < L3 池 4096 上限）；SOLID 条目 = 窗口 VA 在 [0x40200000, 0x448D7000) 的 code/rodata 记录。

### 4.5 参考补丁比对（`build_receipt.json: verification`）

把我们的输出（overlay + shadow 页字节 + 模块运行时写的 hook 分支 + W2）与“原始 mask03 参考构建”逐字节比较：
32,798 个差异区段 / 252,123 字节，**全部**可归因：
drop_link81_core 28,389 段、drop_excluded_feature 4,399 段、drop_localization_unlock 8 段、retarget 2 段；
unexplained = 0。


## 4.6 QEMU 仿真实证（详见 `tmp/v1mig/QEMU_FINDINGS.md` 与 ``plugin/zf-vpmods/evidence/QEMU_FINDINGS.md``）

测试台：zf-qemu（WSL，build-evf）、Fenestra v1.0 card-boot 候选 EG `zf-v1-loader.eg.bin`（sha `f3e4f793…6980`）、
自制 exFAT 卡（BOOT.BIN + P_6891ED.BIN + `S_6891ED.0`（FXCONF1 identity 60301 gen1 desired3, Enable=On）+ 探针/真模块 + .nor）。

| 实测 | 结果 |
| --- | --- |
| W2 拷贝完成后 DDR 窗口映射 | 低窗口 [0x40200000, 0x40c00000) → PA 0xa15c00000；高窗口 [0x40c00000, 0x412667a4) → PA 0xa16600000；stock 只拷贝 `[0x40200000,0x408d3ef0)`，其上的低窗口页（0x40942e00 等）映射为 DDR 零页 |
| Fenestra 路由/veneer（运行时 VA 读） | 0x403e42b4 = `b 0x401a0288`（0x17f6eff5）；0x40338ee8 = `b 0x401a0240`（0x17f99cd6）；两 veneer 为 24 B 标准结构（a9bf47f0 58000070 d61f0200 d503201f + 64-bit Core 目标） |
| FNOR 自动应用 单条 SOLID（DDR-backed，0x402d9ec0 / 0x40942e00） | **成功**：模块 entry 被调用，DDR 映射处读出替换字节；cave1（0x40942e00 零页）成功 |
| FNOR 自动应用 单条 LIVE_DATA（0xa028ce800） | **成功**：bind 时原像校验通过，数据 VA 读出替换值 |
| FNOR 自动应用 单条 data-image flash SOLID（窗口 VA 0x4499d800） | **失败**：模块 bind 返回 FX_STATE(2)，entry 未执行（这就是 mixed 4-entry 批失败的原因） |
| 动态 `camera.nor.redirect/v1`（任务内） | 成功：LIVE_DATA 与 CODE（0x40942e00，DDR-backed 原地写，shadow_pages=0）均可提交 |

据此的产物调整：DATA 记录改 **LIVE_DATA** 条目；去掉 W2 端点记录；保留 R1/R2 SOLID 条目 + 模块 14 页 shadow。

**批量 bind 的 FX_INTEGRITY 适配（2026-12-31）**：真实插件 3 个 .nor（未分块 3838 条）在 bind 返回 FX_INTEGRITY
（`FxResident.ctrl = 0x0000000a00000755`：FAULT/error=10/detail=0，entry 未执行）。QEMU 二分（`tmp/v1mig/QEMU_FINDINGS.md` §9）：
shared 全 178 FAIL、video 全 1533 FAIL、shared LIVE-only PASS、shared SOLID-only(162) FAIL、shared low(<0x40c00000) 73 FAIL、
high 79 PASS；最小复现为 2 条配对 `0x40918878`(6806 B, mask03 glue) + `0x40962500`(2576 B, mask03 glue)：分别单条 PASS，合一起 FAIL；
把第二条截到 ≤512 B 或只保留前 256 B 真 payload → PASS，2576 B 但 payload 全零 → PASS，payload 改 0xFF/递增序列仍 FAIL；
把第二条切成 256 B 块 + 第一条整条 → PASS，反向（切第一条、第二条整条）→ FAIL。按 **≤256 B 全量分块** 后：
shared 523 条 PASS、video 2004 条 PASS、shared+video+photo 5345 条（801,069 B 合并单 .nor）bind+entry PASS。
根因未在 Fenestra 源码中定位（推断：长 span 在多 span 批的同步原像校验/DDR 快照路径上被拒，属加载器侧行为）。

**最终整模块端到端（`vpmods5`，QEMU 90 s，2026-12-31）**：
- 模块 `zfvpmods.wlm`（sha `b731aea7…e999`，53888 B）+ 分块后 3 个 .nor 上卡：bind 成功，`FxResident.ctrl = 0x2`（RUNNING, error=0）；
- `g_api=0xa17287268`（非零）、`g_stage=3`（done）、`g_error=0`、`g_error_detail=0`、`g_blank_installed=11`、
  `g_existing_installed=3`、`g_existing_total=3`、`g_hook_installed=2`、`g_hook_state=0x100000001`、`g_pool_used=14`、池非零页 14；
- 池内已含 11 空白 shadow 页内容 + hook 页（page 11 off 0x2b4=`0x14157ad3` = b 0x40942e00；page 12 off 0xee8=`0x14177e46` = b 0x40918800；
  off 0xa1c=`0x1416ba79`；off 0xaec=`0x1416ba85`）+ page-patch 页（page 13 off 0x1ec=`0x52800020`）；
- 覆盖生效（DDR/数据快照）：`0x40942e00` 前 64 B 与 shared payload 完全一致（match）、`0x409587b0` 24 B 与 video R1 payload 一致、
  LIVE_DATA `0xa028f0878` 与 `0xa028b3b40` 前 16 B 与分块 payload 逐字节一致；`0xa028290a0` 表的 7 个值时隙
  （0x10/0x20/0x30/0x40/0x50/0x60/0x70：03/01/05/08/04/02/06）与 payload 一致，运行期自有字段（0x0c/0x2c/0x4c/0x7c=0x01 等）未被触碰；
- 证据：`tmp/v1mig/qemu/runs/vpmods5/`（`heap2m.bin`、`data290a0.bin`、`ddrlowcave.bin`、`ddrlowr1.bin`、`datashared.bin`、`datavideo.bin`、
  `vpmods5_analysis.json`），并已拷入 `plugin/zf-vpmods/evidence/qemu-vpmods5-analysis.json` 等。

**运行期 VA 回读（`vpmods6`，同一卡 + `v2read.wlm` 探针，QEMU 90 s；直接证明 shadow 页表映射生效）**：
在 vpmods5 同卡上追加一个只读采样模块 `v2read.wlm`（id `v2read`，无 .nor），其任务周期性用普通 VA 读回地址并把读数写入静态采样区（heap2m）：
- 空白 shadow 页：`0x4018e000` 读回 `34000280 a9bf7be0 d2800000 f2a2c660`（= shadow 表前 4 字，stock 为全零）；
  `0x4018f000`→`0d680000 17ac0002`、`0x40198000`→`58003f50 39400200`、`0x401e8000`→`b9436261 b9437268`（均与 `shadow_pages.h` 一致，stock 全零）；
- hook/补丁页：`0x403e42b4`（menu_page 站点）= `0x14157ad3`（b 0x40942e00）、`0x40338ee8`（menu_text 站点）= `0x14177e46`（b 0x40918800）、
  `0x40338a1c`=`0x1416ba79`、`0x40338aec`=`0x1416ba85`、`0x40d6f1ec`=`0x52800020`；
- FNOR 覆盖：`0x40942e00`=`0x5100100b 0x7100057f`（shared payload 首 8 B）、`0xa028f0878`=`0x408f5120`、`0xa028b3b40`=`0x43810338`；
- 同轮 zfvpmods 状态仍为 `g_stage=3(done)`、`g_error=0`、11 空白 + 3 现存页 + 2 hook、`g_pool_used=14`；采样 seq 6/7/8（安装完成后）读数稳定一致。
- 证据：`plugin/zf-vpmods/evidence/qemu-vpmods6-readback.json`（含完整 VA 读数与期望值对照），源快照 `tmp/v1mig/qemu/runs/vpmods6/boot/heap2m.bin`。

## 5. 待证事项（QEMU/真机）

1. ~~Fenestra 覆盖提交的实际时点与 boot 数据/W2 复制先后~~ → 已在 QEMU 证实（见 §4.6：W2 拷贝先于 bind；DATA 走 LIVE_DATA；不需 W2 补丁）。
2. ~~插件在 QEMU（Fenestra v1.0 card-boot）中加载~~ → 已在 QEMU 证实（vpmods5：14 页 shadow、2 hook、覆盖字节逐项核对，见 §4.6）。
3. 真机行为（不验证；`physical_qualified=false`）。
4. 加载器 FX_INTEGRITY 的根因（为何未分块的长 span 批被拒）未在源码中定位；已用 ≤256 B 分块规避并在 QEMU 验证。

## 6. 更正与 v2.4 修复（2027-01-01）

- **更正（v2.3 及以前的「28-localization 8 条语言解锁」说法作废）**：该 8 条 4 字节记录不是语言解锁，而是把 stock 文本属性 getter（0x40338f54 / 0x40339010 等 8 处）的计数边界从读 `DAT_a0282267c` 改成常量 `0xBB6`(2998)，使 zf-mods 高文本 ID（≥0x6000，如 0x751B）被钳为 0。v2.3 删除它们后在视频菜单→录制规格页触发 Data abort（QEMU v23vid：PC 0x040339008，FAR 0xB100000521，X1=0x751B，X9=Fenestra 文本 bank fonts）。v2.4 起恢复这 8 条（0x40338f6c 走 0x40338000 页 shadow_patch，其余 7 条进 shared.nor），QEMU v24vid 同序列复测通过（录制规格页正常渲染）；详见 `PROGRESS.md` 与 `build/v2_4/evidence/qemu_v24vid.json`。
- **构建漂移修复**：v2.3 的 `build_plugin.py` 拷贝的是 `src/shadow_pages.h`（只有 3 条 page patch，缺 26-shutter-sound 的 0x40d6f01c），与 assets 生成的 4 条不一致；v2.4 起 build_plugin 强制把 `assets_dir/shadow_pages.h` 复制进构建源目录，verify_module 校验 5 条 page patch 与 5 条 stock 原字。
