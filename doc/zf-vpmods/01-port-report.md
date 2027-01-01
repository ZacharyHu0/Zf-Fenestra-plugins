# zf-vpmods — 移植与验证报告（Draft PR，v2.5，2027-01-01）

## 1. 目标与范围

把 QHXWL/zf-mods v0.5.8-beta2（GPL-3.0）的 Video + Photo 功能（mask03 补丁集）移植到 Fenestra v1.0（tag v1.0.0-zf-c301，commit be60ed0cbd80f2053021be73543f084c648e437e）的 Zf C3.01 环境。

本报告对应 zf-vpmods 迁移主线（Draft PR，迁移进行中）：目标是完成 zf-mods 照片 + 视频功能的完整迁移；Draft 表示迁移未完成（未修项见 §4），不是诊断构建。

- zf-mods 上游是直接刷写 EG（把几千条补丁烧进固件）；Fenestra v1.0 的卡上模块走 Core 的 .wlm/.nor 覆盖机制。本移植做的是把 mask03 补丁集变成：1 个 native v4 常驻模块 zfvpmods.wlm + 3 个 FNOR 覆盖包 zfvpmods-shared/video/photo.nor。
- 选用「路线 A」：不使用 Fenestra FND1 自动覆盖（在该机 Core 上遇到 FX_BOUNDS/FX_INTEGRITY/FX_BUDGET：几千条 FNOR 元数据超过 General 堆实测堆顶约 514 KB），改由模块任务启动后用 camera.card.* 流式读 3 个 .nor，逐条校验原像并自己在内存里应用补丁。
- 应用顺序：verify（Phase V，cave 窗口外逐条原像校验）→ apply-cave → 11 个空白页（页表 shadow）→ apply-main（DDR 直写 + XIP 57→54 页 shadow + LIVE_DATA）→ 3 个现存页（2 hook 页 + 1 补丁页，先拷贝当前活动页再叠补丁）→ wait-route → done。页池 96 页，v2.5 实用 77 页（54 XIP shadow + 11 blank + 3 existing + 9 L3 拆分表）。
- 资产构建（tools/build_assets.py）：从 zf-mods 内嵌库取 banks/base-essentials + photo-shooting + video-log 与 glue/mask_03；每条 span 分块到 ≤256 B（该机 v1.0 Core 的 FNOR 绑定怪癖，详见 source/zf-vpmods/PROGRESS.md 的 QEMU 实证记录）；数据段记录转 LIVE_DATA（只写 XOR mask 非零字节）。
- 已知被裁记录：00-platform 全部 20 条（上游该包实为「Fenestra link81 core and card adapters」，由 Fenestra v1.0 Core 取代）；22-battery 18 条（v2.5 按维护者要求移除电池数显，保留其名下共享代码块 0x40916000 9,896 B——29-focal-length 记录 0x408f5000 在 0x408f50a8 分支进其内部 0x40916078，整块删会悬挂）。28-localization 的 8 条 4 字节记录在 v2.4 恢复（见 §3 bug 3）。

## 2. 产物与哈希（v2.5）

dist/zf-vpmods/：

| 文件 | 大小 | sha256 |
| --- | --- | --- |
| zfvpmods.wlm | 63,692 B | ae8d6e8c96c68d6891e97019de8faf2ea64c054492d96c1d79cbc9d922f8e5cb |
| zfvpmods-shared.nor（627 条） | 151,617 B | 7d5f843dbd70a0f195e8e9b197485d233695c17bad40e872a09db5769410fe09 |
| zfvpmods-video.nor（2004 条） | 288,237 B | 9780111d1ce410cf64e45fa86200e9f037365b6abf5b7db758e8f138eb0726a1 |
| zfvpmods-photo.nor（2818 条） | 385,539 B | b3e4aee6171c88203dc08c2796707d15b76ac55e51a4bad6174b0544bec5c876 |

资产合计 5449 条 FNOR 条目 = 3627 SOLID + 1822 LIVE_DATA，509 个 4K 页，byte 级 protected 重叠 0（verify_assets PASS）。模块：entry_abi=2，resident，image_bytes=536,612 B，host 111 tests PASS（verify_module PASS）。

## 3. 版本与缺陷修复历史（摘要）

- v1（FND1 + Core FNOR 自动覆盖）：真机依次 FX_BOUNDS(9)（旧 Core 卡读上限）→ 换新 Core Zf-P6-io-v1-20270101（BOOT.BIN sha 88bc4d0c…c271）→ FX_INTEGRITY(10)（cave 区运行期 0xFF vs stock 0x00，加 runtime_cave_orig.json）→ FX_BUDGET(4)（Core FNOR 元数据 ~3 MB > General 堆顶 ~514 KB）。转路线 A。
- v2 探针（无 FND1 只读流式校验）：真机通过，确认 camera.card.* 读取、payload/original 校验与 cave 窗口事实。
- v2（自应用）：真机失败（花屏/异常）。QEMU 延迟复现根因：补丁先于空白页安装就被执行（跳入空白页 0 内容）；依赖审计发现 DDRWIN→BLANK/CAVE、LIVE→CAVE 等多处依赖。v2.1 改为 cave→blank→main→hooks 顺序，修复启动；但按 MENU 卡死（被删的 29-focal-length cave 代码悬挂指针）——v2.2/v2.3 恢复 base-essentials 依赖闭包（除 00-platform 外全部保留），审计 dangling=0，v2.3 真机可启动、可进设定菜单。
- v2.3 真机 5 个 bug：① faster H+ 17fps 不生效；② C15/C30 不能选 RAW（灰显 NORMAL）；③ 视频菜单→录制规格页卡死；④ 电池数显开关菜单后只剩左边缘；⑤ 启动插件后关机睡死。
  - **③ 根因（v2.4 修复，真机确认）**：QEMU v23vid 复现 Data abort PC=0x040339008 FAR=0xB100000521 X1=0x751B；反汇编 stock 0x40338f54 证实它用全局计数 DAT_a0282267c 放行高文本 ID 0x751B 后索引字体表（Fenestra 文本 bank）越界。zf-mods 28-localization 的 8 条 4 字节补丁本应把 8 处计数检查改成常量 0xBB6(2998)；v2.3 的 build_assets 误当「语言解锁」删掉。v2.4 恢复（7 条进 shared.nor，0x40338f6c 走 0x40338000 页 shadow_patch）。
  - **构建漂移修复（v2.4）**：v2.3 的 build_plugin.py 使用旧 src/shadow_pages.h（3 条 page patch），漏装 26-shutter-sound 的 0x40d6f01c；v2.4 起强制从 assets 生成的 shadow_pages.h 复制进构建源目录，page patches 共 5 条（0x40338a1c/0x40338aec/0x40338f6c/0x40d6f01c/0x40d6f1ec）。
  - v2.4 真机只读回读：statics + 18 个 VA 样本全匹配；用户实测打开「画面尺寸/帧频」看到列表。
- **v2.5（本次 PR）**：移除 22-battery 电池数显（18 条记录删；保留 0x40916000 共享代码块给 29-focal-length）。移除后：3:2 Open Gate（ProRes 422 3:2 行）从视频拨回照片黑屏→safe mode 的现象不再复现（真机确认）；切换各种设置的视频/照片模式正常。
  - v2.5 真机只读回读（单会话，job phase=0 前后）：模块镜像 0xa1731c000；statics g_stage=3 g_error=0 apply_entries=5449 ddr=3209 cave=2211 xip=418 live=1822 page_errors=0 apply_xip_pages=54 shadow_count=54 pool_used=77 existing=3/3 hooks=2/2 verify_ok=3238 verify_bad=0；19 个 VA 样本全匹配（5 page patch、2 hook、0x403390xx 7 处钳位、0x40918800/0x40942e00、保留块 0x40916000、XIP shadow 0x42a20d28、LIVE 0xa02ae0f36）；22-battery 10 个原落点全部等于 stock。收据见 source/zf-vpmods/evidence/realhw_v25.json。
  - QEMU v25vid（130 s，同序列到录制规格页）：rc=0、serial 无异常、截图显示「画面尺寸/帧频」页正常渲染；statics 同上吻合（见 evidence/qemu_v25vid.json）。

## 4. 已知未修问题与离线分析

1. **faster H+ 17fps 不生效**：菜单选 17 fps 能保存并回显，实际连拍仍 ~12fps、快门声不均匀。18-hplus-fps 补丁在资产中齐全（DSID 0x06001E36 出现在 shared 0x409d1da0 表与 photo 0x408d77f0/0x408edb58），判定为「设置值 → 运行时调度」未生效，疑似落回默认（14-bit，~11.5–12fps）。
2. **C15/C30 RAW 灰显 NORMAL 不可选；改速度对不生效**（例如显示 C20 图标但实际仍是 C15 的 15fps）。与 1 类似：菜单值/图标生效但拍摄端仍跑默认档位；17-burst 补丁记录全部在资产中。疑似与设置变更通知/初始化路径（上游 00-platform 曾提供的 0x407f39b8 通知、0x407f5000 查询等）或开机读取时机有关。
3. **关机再开机挂起 + 设置不持久**：启用插件后关机→再开机，读写灯亮 1–2 s 后屏幕始终不亮、按键无反应，需拔电池；拔电池后 H+ fps/C15-C30/release-mode 回默认。关闭插件（wlm 改名 .disabled）即正常。强线索：zf-mods 文档 pixelshift.md「Shutter click and power-off」与 shutter-sound.md 记载原厂固件存在「saved data 里快门声长度列表为空 → 休眠/关机冻结直到拔电池」「C15/C30 连拍声忽大忽小」问题，该构建在开机时把列表在内存补回（refills that list in memory at start-up），并在作者 Zf 上用相同代码验证。推测我们的路线 A 在启动数秒后才施加补丁（3 遍读卡+校验），可能错过只在开机早期执行一次的补表初始化；或其触发依赖被裁掉的 00-platform（link81 core）回调。下一步需定位 19-pixel-shift（PSZF 57,312 B blob，入口 0x40900014/0x40900000；外部指针在 30-menus 0x40942930/0x40943a00、10-video-core 0x4095a960/0x40981490/0x40988320、glue 表 0x40918878）与 26-shutter-sound（9 个 hook，含 system_dispatch 0x40d64f34、音效查找 0x40e2cd00/0x40e2ce00/0x40e2d240、0x40f63d88/0x40f63e20/0x40f645fc/0x40f64620；0x4092a900 blob）的实际启动调用点，然后选择：
   - 若为启动初始化错过：模块完成全部补丁后显式调用一次该补表入口（或提前施加关键补丁）；
   - 若依赖 00-platform 回调：补最小钩子或模块侧显式触发；
   - 若证实 26-shutter-sound 在真机触发该问题：先做「移除 26-shutter-sound」A/B 变体。
4. **00-platform 被裁的影响**：被裁的 00-platform 在 5 个 UI/任务主循环函数（FUN_404092f0/4040c504/405114b4/40623734/40625c14）里插过周期回调（bl 0x401d3830/0x401d3940），还钩了 menu_navigate(0x403b8024)、system_dispatch(0x40d64e7c) 等 15 个站点；目前只有 0x403b8024、0x40d64e7c 由 Fenestra v1.0 的 route 接管。被保留资产对 00-platform 5 段 blob 无直接引用（启发式扫描，非完备证明），但不能排除运行期回调依赖。
5. **非缺陷**：回放图库打不开是 USB 联机（PTP）状态下相机不提供回放；22-battery 已按要求移除；3:2 Open Gate 崩溃随 22-battery 移除消失。

## 5. 风险与许可

- 上游 zf-mods 为 GPL-3.0；本移植源码 GPL-3.0-only。本仓库根 README 声明不包含 Nikon 固件/密钥；但 dist/zf-vpmods/ 的 3 个 .nor 是包含固件派生字节的 FNOR 覆盖包（约 825 KB），本 Draft PR 按维护者决定包含它们；是否合入/分发由维护者确认。
- 迁移进行中（修完前）：启用后可能出现关机挂起、快门不拍照/模式卡死等；恢复方法见 RUNBOOK §5。模块不刷闪存，不改写 BOOT.BIN。
- 拆分备选：zf-mods 库按 bank + glue mask 划分，可另做 photo-only（base-essentials + photo-shooting + glue/mask_01）与 video-only（base-essentials + video-log + glue/mask_02）两个变体（两者共用 base 补丁地址，不能同时启用）。
