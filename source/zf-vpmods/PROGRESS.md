# zf-vpmods — PROGRESS

> 本文件是插件线「QHXWL/zf-mods Video + Photo（mask03）→ Fenestra v1.0 Zf C3.01」的唯一进度入口。
> 状态：**Draft PR / 迁移进行中**（v2.5，2027-01-01）。使用说明：[../../doc/zf-vpmods/README.md](../../doc/zf-vpmods/README.md)、上机步骤：[../../doc/zf-vpmods/RUNBOOK.md](../../doc/zf-vpmods/RUNBOOK.md)、移植与验证报告：[../../doc/zf-vpmods/01-port-report.md](../../doc/zf-vpmods/01-port-report.md)、早期分析：[docs/01-port-analysis.md](docs/01-port-analysis.md)。

## 状态

**v2.5（2027-01-01）— Draft PR（迁移进行中）。目标：完成 QHXWL/zf-mods 照片（photo-shooting）与视频（video-log）功能到 Fenestra v1.0 Zf C3.01 的完整迁移。** 离线校验与 QEMU 通过，真机只读回读已确认补丁字节按预期落地；「视频菜单 → 画面尺寸/帧频」卡死（bug 3）已修复并经真机确认；但仍有 **3 项已复现未修缺陷 + 1 项结构风险**：faster H+ 17fps 不生效、C15/C30 RAW 与速度对不生效、关机再开机挂起（需拔电池）且设置不持久、00-platform 被裁的潜在运行期影响。启用该插件后相机可能关机挂起、快门不拍照/模式卡死；关闭插件（wlm 改名 .disabled）即恢复正常，无持久损坏。模块只改内存/页表，不刷写闪存。

## 当前迭代

- **版本**：v2.5（2027-01-01）
- **成品**：`dist/zf-vpmods/` 4 个文件一起放 `A:\FENESTRA\`（exFAT 卡）：
  - `zfvpmods.wlm`（native v4，UI 2.5.0，63,692 B，sha256 `ae8d6e8c96c68d6891e97019de8faf2ea64c054492d96c1d79cbc9d922f8e5cb`）
  - `zfvpmods-shared.nor`（627 条，151,617 B，sha256 `7d5f843dbd70a0f195e8e9b197485d233695c17bad40e872a09db5769410fe09`）
  - `zfvpmods-video.nor`（2004 条，288,237 B，sha256 `9780111d1ce410cf64e45fa86200e9f037365b6abf5b7db758e8f138eb0726a1`）
  - `zfvpmods-photo.nor`（2818 条，385,539 B，sha256 `b3e4aee6171c88203dc08c2796707d15b76ac55e51a4bad6174b0544bec5c876`）
- **资产合计**：5449 条 FNOR 条目 = 3627 SOLID + 1822 LIVE_DATA，509 个 4K 页，byte 级 protected 重叠 0。
- **目标**：Fenestra v1.0.0-zf-c301（commit be60ed0cbd80f2053021be73543f084c648e437e）；Nikon Zf C3.01（stock EG sha256 6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08）。
- **上游**：QHXWL/zf-mods v0.5.8-beta2（GPL-3.0，main commit 1539d147…），mask03 = base-essentials + photo-shooting + video-log；已裁 00-platform（20 条，由 Fenestra v1.0 Core 取代）与 22-battery（18 条，v2.5 按要求移除电池数显；保留其名下共享代码块 0x40916000 9,896 B 给 29-focal-length 的分支 0x408f50a8→0x40916078）。
- **路线**：路线 A — native v4 常驻模块启动后流式读 3 个 FNOR 覆盖包，Phase V 校验原像后自己在内存/页表应用（cave → 11 空白页 → main DDR/XIP/LIVE_DATA → 3 现存页 → wait-route → done）。

## 已完成

| 能力 | 证据 |
| --- | --- |
| 路线 A 自应用实现：Phase V 校验 + cave/blank/main/existing 页安装 + 96 页池（实用 77 页）+ 2 hook 页 + 5 条 page patch + LIVE_DATA | `src/fenestra_native.c`、`src/zfvp_policy.c`、`tools/build_assets.py`、`tools/verify_module.py`（111 host tests） |
| v2.5 资产构建（移除 22-battery；删 18 条、保留共享代码块 0x40916000；dangling=0；verify_assets PASS） | `evidence/assets_build_receipt.json`、`tools/verify_assets.py` |
| v2.5 模块校验（package/ELF/rodata 5 page patches + 5 stock 原字 + 11 空白页哈希 + host tests 111 PASS） | `evidence/module_build_receipt.json`、`evidence/verify_receipt.json` |
| v2.5 真机只读回读（单会话 diagnostics + heap 7 MB + 19 个 VA 样本全匹配；22-battery 10 个原落点全部等于 stock） | `evidence/realhw_v25.json` |
| v2.5 QEMU v25vid（130 s 按键到录制规格页，rc=0、serial 无异常、截图确认渲染） | `evidence/qemu_v25vid.json`、`doc/zf-vpmods/images/v25vid-recording-spec-screen.jpg` |
| bug 3「视频菜单→画面尺寸/帧频卡死」根因定位与修复：v2.3 误删 28-localization 8 条 4 字节文本计数钳位补丁（`0x40338f54` 等，改读文本计数为常量 `0xBB6`），导致高文本 ID `0x751B` 越界访问 Fenestra 文本 bank（QEMU v23vid Data abort）。v2.4 恢复 8 条并在 QEMU v24vid 复测通过；真机 v2.4/v2.5 确认录制规格页正常打开 | `evidence/verify_receipt.json`、报告 §3、真机回报 |
| 构建漂移修复：`build_plugin.py` 强制从 `assets_dir/shadow_pages.h` 复制构建，防再出现 v2.3 漏 `0x40d6f01c`（26-shutter-sound 页补丁）的问题 | `tools/build_plugin.py`、`tools/verify_module.py`（5 条 page patch 校验） |
| v2.5 移除 22-battery 后，3:2 Open Gate（ProRes 422 3:2 行）视频→照片不再黑屏/进 safe mode（**推断**与 22-battery 相关；真机回报，未单独做 A/B） | 用户 2027-01-01 真机回报；报告 §3/§4 |
| 上游补丁集转换工具（zf-mods 内嵌库 → 3 个 FNOR v2 + shadow_pages.h + 收据；支持 `--drop-feature`） | `tools/build_assets.py` |
| 公开仓库快照的 LF 归一化哈希映射与 LF 快照重建校验 | `evidence/source-hashes-lf.json`、`evidence/public-rebuild-check.json` |

## 未完成（已知问题，必须读）

1. **faster H+ 17fps 不生效**（已复现，未修）：照片拍摄菜单 H+ fps 选 17 fps 能保存并回显，但 H+ 释放模式 + ≥1/500 s 快门实测连拍仍约 12 fps、快门声不均匀。18-hplus-fps 补丁记录在资产中齐全（DSID `0x06001E36` 出现在 shared `0x409d1da0` 表与 photo `0x408d77f0/0x408edb58`）→ 判定为「设置值 → 运行时调度」未生效（推断：疑似设置读路径/时序问题）。
2. **C15/C30 RAW 不可选 + 改速度对不生效**（已复现，未修）：SDR 下照片拍摄菜单与 i 菜单「图像品质」仍灰显 NORMAL 不可选（17-burst 的 RAW 解锁未生效）；改速度对（例如 20/30，i 菜单图标显示 C20）实际连拍仍为 C15 的 15 fps。v2.4 时还出现过 release-mode 图标卡 L、按快门不拍照、切视频模式无反应（v2.5 用户回报视频/照片模式切换已正常）。
3. **关机再开机挂起（「睡死」）+ 设置不持久**（已复现，未修）：启用插件后正常关机再开机，读写灯亮 1–2 s 后屏幕始终不亮、按键无反应，需拔电池；拔电池后 H+ fps / C15/C30 / release-mode 回默认；禁用插件（wlm 改名 .disabled）即正常。**强线索（上游文档记载，推断未坐实）**：zf-mods `docs/features/pixelshift.md`「Shutter click and power-off」与 `shutter-sound.md` 记载原厂固件「saved data 里快门声长度列表为空 → 休眠/关机冻结直到拔电池」「C15/C30 连拍声忽大忽小」，上游构建在开机启动时把该表补回内存并验证；推测我们的路线 A 在启动数秒后才施加补丁（3 遍读卡+校验）错过开机早期一次性初始化，或依赖被裁掉的 00-platform 回调。下一步需定位 19-pixel-shift（PSZF 57,312 B blob 等 13 条记录）与 26-shutter-sound（23 条、9 个 hook，含 system_dispatch `0x40d64f34`、`0x40e2cd00/0x40e2ce00/0x40e2d240`、`0x40f63d88/0x40f63e20/0x40f645fc/0x40f64620`）的启动调用点。
4. **00-platform 被裁的结构风险**（未证实相关）：上游 00-platform 实为 Fenestra link81 core + card adapters（旧加载器/卡适配），由 Fenestra v1.0 Core 取代；但它曾在 5 个 UI/任务主循环函数里插周期回调（`bl 0x401d3830/0x401d3940`）并钩了 15 个站点（`menu_navigate 0x403b8024`、`system_dispatch 0x40d64e7c` 等，其中两处由 Fenestra v1.0 route 接管）。对 00-platform 5 段 blob 的静态扫描未见保留资产直接引用（启发式，非完备证明），不能排除运行期回调依赖，疑似与第 1–3 项有关。

**已撤回 / 已更正（避免误读）**：
- 「回放图库打不开」不是插件缺陷：用户确认是相机处于 USB 联机（PTP）状态时相机不提供回放；拔线后正常。
- 「3:2 Open Gate 视频→照片崩溃是上游 Issue 17 未修」已按新证据更新：v2.5 移除 22-battery 后不再复现（真机回报）；此前推断作废。
- 「只改内存所以重启即恢复」只适用于禁用插件后；挂起时仍需拔电池。关闭插件后相机无持久损坏。
- 「设置能保存」≠「功能已生效」：H+ 17fps / C15/C30 的菜单值能保存但运行时行为未跟随，仍算未修。
- 26-shutter-sound 页补丁 `0x40d6f01c` 自 v2.4 起真正生效（字节层已验证；快门声行为未单独验证）。

## 下一步

1. 定位崩溃/初始化时序：离线查 19-pixel-shift、26-shutter-sound 的启动期调用点，判别「启动初始化被晚施加错过」还是「依赖被裁 00-platform 回调」。
2. 候选修法（按证据选择，先离线/QEMU 再单变量上机）：
   - 若为启动初始化错过 → 模块完成全部补丁后显式调用该补表入口，或提前施加关键补丁；
   - 若依赖 00-platform 回调 → 补最小钩子或模块侧显式触发；
   - 若证实 26-shutter-sound 在真机触发该问题 → 先做「移除 26-shutter-sound」A/B 变体；
   - 设置路径：复核 18-hplus-fps / 17-burst 的设置变更通知与运行期查表路径（00-platform 曾提供的 `0x407f39b8` 通知 / `0x407f5000` 查询）。
3. 修后按 [RUNBOOK.md §4](../../doc/zf-vpmods/RUNBOOK.md) 的完整验收/回归步骤执行（模块页 → H+ 17fps → C15/C30 速度对与 RAW → 关机/开机 3 次且设置保持 → 3:2 Open Gate 防回归 → 拔 USB 测回放）。
4. 可选拆分排查变体：photo-only（mask_01）与 video-only（mask_02）共用 base-essentials 补丁地址，不能同时启用。

## 上机状态

| 项目 | 状态 | 证据 |
| --- | --- | --- |
| v2.5 补丁字节落地 | **只读回读已验证**（statics + 19 VA 样本全匹配，22-battery 10 落点=stock） | `evidence/realhw_v25.json` |
| 模块页 / 录制规格页（bug 3 修复） | **真机确认**（v2.4 确认，v2.5 复测正常） | 用户回报、QEMU 截图 |
| 视频/照片模式切换、3:2 Open Gate 不再崩 | **真机确认**（v2.5） | 用户回报 |
| faster H+ 17fps / C15/C30 RAW+速度对 / 关机再开机挂起+设置不持久 | **真机确认未修**（v2.5，2027-01-01） | 用户回报 |
| 26-shutter-sound 的快门声行为 | 未单独验证（仅补丁字节已验证） | — |
| QEMU 二启复现真机挂起 | 未复现成功（QEMU 无正常关机/清 FLG 流程，实验不充分） | 报告 §4 |

所有结论的证据等级：真机只读回读与真机回报为实测；开关机挂起根因与 00-platform 影响为推断，未坐实；QEMU/静态分析不表述为真机行为。
