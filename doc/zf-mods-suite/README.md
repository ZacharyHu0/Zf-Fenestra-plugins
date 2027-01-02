# zf-mods-suite (Draft) — Nikon Zf C3.01 模块化 `zf-mods` 迁移套装

> **维护者裁量提示（Draft）**：本 PR 包含 7 个 `.zfp`（`ZFP1` 差分补丁包）与 1 个 `zfm_afm.bin`（`AFM2` 扇区对齐对焦模型载荷，约 `8.19 MiB`），由 `QHXWL/zf-mods` 补丁规则针对 Nikon Zf C3.01 转换生成（结构与 PR #4 `zf-vpmods` 的 `.nor` 类似）。**是否接受这些载荷入仓、或仅合入源码与工具，请维护者裁定。**
> **不包含**任何 Fenestra 核心运行时文件（无 `BOOT.BIN` / `BOOTPKG.BIN` / `P_6891ED.BIN`）、无原始尼康固件镜像（无 `eg*.bin`）、无密钥。

## 模块清单（与本仓库既有插件 0 重复、0 冲突）

| 加载序 | 模块 / 载荷 | 功能概要 | 蹦床 VA |
| :---: | :--- | :--- | :---: |
| 1 | `zfbridge.wlm` + `.zfp` | 原生菜单 / 本地化 / 设置协调桥（动态 Fenestra 优先链式 Hook） | `0x48140000` |
| 2 | `zfm_ctl.wlm` + `.zfp` | 操控包（删除钮/自动解锁/PicCtrl/隐藏创意优化/全键盘/i 菜单第 2 页） | — |
| 3 | `zfm_af.wlm` + `.zfp` | 对焦包（焦点框颜色/伪装/单点主体侦测/人脸优先） | — |
| 4 | `zfm_sht.wlm` + `.zfp` | 快门包（连拍/H+/像素位移/短间隔/<1s/洁净 NEF 颗粒/日期戳） | — |
| 5 | `zfm_snd.wlm` + `.zfp` | 快门声包（电子快门音/静音提示音 + 长度表幂等补填） | — |
| 6 | `zfm_vid.wlm` + `.zfp` | 专业视频与画幅包（11 项功能，35 条 `<0x40200000` 洞穴无损重定位） | — |
| 7 | `zfm_aiaf.wlm` + `.zfp` | `51-ai-af` 双引擎协同版（`CVT1` + 原厂 `CSM a` 集成） | — |
| 8 | `zf-ai-af.wlm` | `zf-ai-af v13` 双引擎免重启热切换版（共享 L4 影子页 `0x40E00000`） | 影子页 |
| 9 | `zfm_afm.wlm` + `.bin` | `33-afmodels` `AFM2` 扇区对齐单句柄 `64 KiB` 滑动 DMA 覆写（7 槽 / 39 条记录） | `0x48180000` |

已直接复用本仓库现有插件：`dxfx.wlm`、`zf-batt-num.wlm`、`zf-focal-length.wlm`、`zf-mf-conf.wlm`、`zf-shutter-count.wlm`（未重复打包）。
