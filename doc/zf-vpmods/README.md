# zf-vpmods — zf-mods Video + Photo 到 Fenestra v1.0（Zf C3.01）

> **状态：Draft PR — 迁移进行中（v2.5，2027-01-01）。本插件目标是把 QHXWL/zf-mods 的照片（photo-shooting）与视频（video-log）功能完整迁移到 Fenestra v1.0 Zf C3.01；当前尚未修完，存在 3 项已复现未修缺陷 + 1 项结构风险（00-platform 被裁），可能导致关机挂起、快门不拍照/模式卡死等，修完前请仅作验证使用并先读「已知问题」。**

把 [QHXWL/zf-mods](https://github.com/QHXWL/zf-mods) v0.5.8-beta2 的 Video + Photo（mask03 补丁集：base-essentials + photo-shooting + video-log）移植为 Fenestra v1.0（tag v1.0.0-zf-c301 / commit be60ed0c）Zf C3.01 原生集成模块。

**目标**：完成 zf-mods 的照片（photo-shooting）与视频（video-log）功能迁移。Draft 表示迁移进行中（剩余未修项见「已知问题」），不是诊断构建。

- 成品：[dist/zf-vpmods/](../../dist/zf-vpmods/)（1 个 .wlm + 3 个 .nor，4 个文件一起放 A:\FENESTRA\）
- 上机步骤与验收：[RUNBOOK.md](RUNBOOK.md)
- 移植与验证报告：[01-port-report.md](01-port-report.md)
- 源码/工具/证据：[source/zf-vpmods/](../../source/zf-vpmods/README.md)

## 文件与放置位置（4 个都要，缺一不可）

| 文件 | 大小 | sha256 |
| --- | --- | --- |
| zfvpmods.wlm（UI 2.5.0） | 63,692 B | ae8d6e8c96c68d6891e97019de8faf2ea64c054492d96c1d79cbc9d922f8e5cb |
| zfvpmods-shared.nor（627 条） | 151,617 B | 7d5f843dbd70a0f195e8e9b197485d233695c17bad40e872a09db5769410fe09 |
| zfvpmods-video.nor（2004 条） | 288,237 B | 9780111d1ce410cf64e45fa86200e9f037365b6abf5b7db758e8f138eb0726a1 |
| zfvpmods-photo.nor（2818 条） | 385,539 B | b3e4aee6171c88203dc08c2796707d15b76ac55e51a4bad6174b0544bec5c876 |

放到卡上 **A:\FENESTRA\**（与 BOOT.BIN 同级）。旧 shared.nor（650/643/537/523 条版）绝不能混用；FENESTRA\BOOT.BIN 不动；其它模块除你确认不冲突的电池插件外全部 .disabled。

## 当前状态（2027-01-01）

- **真机只读回读已验证补丁字节（v2.5）**：单会话 diagnostics + heap 7 MB + 19 个 VA 样本全部匹配 v2.5 资产；statics：g_stage=3 g_error=0 apply_entries=5449 ddr=3209 cave=2211 xip=418 live=1822 page_errors=0 apply_xip_pages=54 shadow_count=54 pool_used=77 existing=3/3 hooks=2/2 verify_ok=3238 verify_bad=0。收据：source/zf-vpmods/evidence/realhw_v25.json。
- **真机界面确认（用户回报）**：模块页 Error none / Stage done / Hooks ok；「视频菜单→画面尺寸/帧频」正常打开不卡死（bug 3 修复，已确认）；ProRes 422 3:2 行从视频拨回照片不再黑屏/进 safe mode；切换各种设置的视频/照片模式正常。
- **离线/QEMU**：verify_assets PASS（5449 条 = 3627 SOLID + 1822 LIVE_DATA，509 页，byte protected 0）；verify_module PASS（111 host tests）；QEMU v25vid（130 s 按键到录制规格页）rc=0、无异常、截图确认页面正常渲染（[QEMU 录制规格页截图](images/v25vid-recording-spec-screen.jpg)）。

## 已知问题（必须读）

1. **faster H+ 17fps 不生效**：照片拍摄菜单 H+ fps 选 17 fps 后能保存并回显 17 fps，但 H+ 释放模式 + ≥1/500 s 实测连拍仍约 12 fps，快门声不均匀 → 18-hplus-fps 未真正生效。
2. **C15/C30**：SDR 下照片拍摄菜单与 i 菜单的「图像品质」仍灰显 NORMAL 不可选（17-burst 的 RAW 解锁未生效）；改速度对（例如 20/30，i 菜单图标显示 C20）实际连拍仍是 C15 的 15fps；v2.4 时还出现过 release-mode 图标卡 L、按快门不拍照（RAW/JPG 都不拍）、切视频模式无反应（用户 v2.5 回报视频/照片模式切换已正常，但上述问题仍在）。
3. **关机再开机挂起（“睡死”）+ 设置不持久**：启用插件后正常关机再开机，读写灯亮 1–2 s 后屏幕始终不亮、按键无反应，需拔电池才能再开；拔电池后 H+ fps / C15/C30 / release-mode 设置回默认。推测与 zf-mods 文档（pixelshift.md / shutter-sound.md）记载的「saved data 里快门声长度列表为空 → 休眠/关机冻结直到拔电池、C15/C30 连拍声忽大忽小」为同一问题：上游修复在开机启动时把该表补回内存，可能因我们的路线 A 晚施加（启动数秒后才打补丁）或缺少 00-platform 钩子而未生效（假设，未最终坐实）。关闭插件（wlm 改名 .disabled）即恢复正常，无持久损坏。
4. **00-platform 被裁**：上游 00-platform 实为 Fenestra link81 core + card adapters（旧加载器/卡适配），本移植改由 Fenestra v1.0 Core 取代；依赖其运行期服务/钩子的行为可能与上游不同，疑似与第 1–3 项有关。
5. **非缺陷说明**：
   - 回放图库打不开 = 相机 USB 联机（PTP）状态下不提供回放；拔掉 USB 线即正常。
   - 22-battery（电池百分比数显）已在 v2.5 按要求移除（维护者已有独立电池插件）；保留 22-battery 名下共享代码块 0x40916000（9,896 B）供 29-focal-length 的分支 0x408f50a8→0x40916078 使用。
   - 之前「ProRes 422 3:2 行从视频拨回照片黑屏→safe mode」在 v2.5（移除 22-battery 后）不再复现（真机确认）。
   - 26-shutter-sound 页补丁 0x40d6f01c 自 v2.4 起真正生效（仅字节生效已验证；快门声行为未单独验证）。
6. **使用限制与恢复**：迁移进行中、有未修缺陷，修完前仅作验证用，不建议日常启用。出现屏幕不亮/无反应时拔电池、取卡把 zfvpmods.wlm 改名 .disabled；若进 Fenestra safe mode，在菜单里把 Enable 切一次确认（不要手删 B_6891ED.FLG），再正常关机。模块只改内存/页表，不刷闪存。

## 包含/不包含

- 包含特性：
  - base-essentials（除 00-platform 与 22-battery）：01-language、19-pixel-shift、26-shutter-sound、28-localization、29-focal-length、30-menus、31-settings、32-runtime；
  - photo-shooting：16-image-area、17-burst、18-hplus-fps、27-sub1s-interval、48-date-stamp；
  - video-log：10-video-core、11-nraw、12-open-gate、13-prores、14-video-quality、15-log、21-desqueeze、23-log-nr、34-5k4、46-vertical-video。
- **固件派生数据提示**：dist/zf-vpmods/ 的 3 个 .nor 是 FNOR 覆盖包，payload 含从 Nikon Zf C3.01 EG 派生/拷贝得到的字节（共约 825 KB）。根目录 README 原有「不包含 Nikon 固件」声明；本 Draft PR 按维护者决定包含这些 .nor 文件，仅供评审，是否合入主线及后续分发由维护者决定。

## 许可与溯源

- 上游功能来源：QHXWL/zf-mods v0.5.8-beta2（GPL-3.0，main commit 1539d147…）。
- 目标框架：Fenestra v1.0.0-zf-c301（tag v1.0.0-zf-c301，commit be60ed0cbd80f2053021be73543f084c648e437e）。
- 插件源码 GPL-3.0-only；不含任何密钥。
