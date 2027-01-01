# Zf-Fenestra-plugins

Nikon **Zf (C3.01)** 的 [Fenestra v1.0](https://github.com/ZacharyHu0/Fenestra/tree/v1.0.0-zf-c301)（tag `v1.0.0-zf-c301`，commit `be60ed0c`）卡上插件集合。

仓库分三个部分，每个插件在三边都有独立同名文件夹，按用途直接取用：

- **dist/** — 成品插件：拿起来就能上卡（`dxfx.wlm` 等）
- **doc/** — 功能与使用说明文档、移植报告、图片等
- **source/** — 源码、构建/验证脚本、证据

本仓库只放插件本体、源码、文档、构建/验证脚本与证据；**不包含** Nikon 固件、密钥或任何受保护归档。所有插件都是卡上加载的 `.wlm`，不刷写固件。

> **例外说明（Draft PR 评审中，2027-01-01）**：`zf-vpmods` 的 3 个 `.nor` 是 FNOR 覆盖包，payload 含从 Nikon Zf C3.01 EG 派生/拷贝得到的字节（合计约 825 KB），与本段「不包含 Nikon 固件」的声明构成例外。该插件以 Draft PR 形式提交，是否合入主线及后续如何分发由维护者定夺。

> **卡格式提示**：卡必须是 **exFAT**——QEMU 只验证过 exFAT 路径；许多插件名称超过 Fenestra v1.0 的 FAT32 ≤8 字符短名规则（如 `zf-mf-conf.wlm`、`zf-batt-num.wlm` 等，FAT32 下长名会被 SFN 改写成带 `~` 的名字并被跳过）。

## 插件列表

| 插件 | 版本 | 功能 | 成品（dist） | 文档（doc） | 源码（source） | 状态 |
| --- | --- | --- | --- | --- | --- | --- |
| `zf-demo` | v1.0 upstream | 字符雨 / `wonderlantern` 动画演示（WonderLantern demo 页；卡文件 `zf-demo.wlm`） | [`zf-demo.wlm`](dist/zf-demo/zf-demo.wlm) | [README](doc/zf-demo/README.md) | [upstream](source/zf-demo/README.md) |  **真机确认可用（2026-12-30 用户回报）** |
| `zf-batt-num` | v2（2027-01-01；native v4 改名版） | 电量数字显示（原电池图标旁叠加百分比数字；设置页标题 `zf battery percent num`，Display 开关 / Refresh 五档并持久化；启用后在 `Setup → WonderLantern → zf-batt-num` 切换，插件启用/禁用需重启才生效） | [`zf-batt-num.wlm`](dist/zf-batt-num/zf-batt-num.wlm) | [README](doc/zf-batt-num/README.md) · [RUNBOOK](doc/zf-batt-num/RUNBOOK.md) · [报告](doc/zf-batt-num/01-port-report.md) | [source](source/zf-batt-num/README.md) | **2026-12-31 用户真机确认** |
| `zf-dx-fx` | v1（2026-12-31） | FX Area with DX Lens（装 DX 镜头时允许 FX 画幅） | [`dxfx.wlm`](dist/zf-dx-fx/dxfx.wlm) | [README](doc/zf-dx-fx/README.md) · [RUNBOOK](doc/zf-dx-fx/RUNBOOK.md) · [报告](doc/zf-dx-fx/01-port-report.md) | [source](source/zf-dx-fx/README.md) | **真机确认可用；因缺乏DX镜头，仅在QEMU确认功能有效性** |
| `zf-mf-conf` | v1（2027-01-01，lite） | MF confirmation for non-CPU lenses（页面 `MF confirm for non-CPU lens`，卡文件 `zf-mf-conf.wlm`，需 exFAT 卡；兼容 photo shooting menu 原厂 MF subject detection：all/large/small/off，两者配合可自动抓取对焦目标并根据对焦框颜色与左下角对焦提示高效手动合焦） | [`zf-mf-conf.wlm`](dist/zf-mf-conf/zf-mf-conf.wlm) | [README](doc/zf-mf-conf/README.md) · [RUNBOOK](doc/zf-mf-conf/RUNBOOK.md) · [报告](doc/zf-mf-conf/01-port-report.md) | [source](source/zf-mf-conf/README.md) | **已实测可用**（2027-01-01 用户确认；AF 镜头 Status=Pass-through、MF 镜头 Status=Active） |
| `zf-filmsim-hdf` | v12（2027-01-01；native v4） | FilmSim HDF / Nikon Zf 胶片颗粒（3 风格光学 HDF Weak/Medium/Strong × Standard/Black Mist/White Mist；Grain 强度 1–6 × Size Small/Medium/Large × Zf Exact/Sharp；处理主图与嵌入预览，三预览由处理后主图面积平均下采样生成；菜单根标题 `zf-filmsim-hdf`，配置 `FILMHDF.CFG`/`ZF_GRAIN.BIN`） | [`zf-filmsim-hdf.wlm`](dist/zf-filmsim-hdf/zf-filmsim-hdf.wlm) | [README](doc/zf-filmsim-hdf/README.md) · [RUNBOOK](doc/zf-filmsim-hdf/RUNBOOK.md) · [报告](doc/zf-filmsim-hdf/01-port-report.md) · [v12 报告](doc/zf-filmsim-hdf/06-v12-preview-at-main-gate.md) | [source](source/zf-filmsim-hdf/README.md) | **真机确认可用（2027-01-01 用户回报：预览与主图颗粒/观感一致）；已知限制：拍后处理期间无法打开图库、快连拍可能漏处理部分图像** |
| `zf-ai-af` | v13（2027-01-01；native v4） | AI AF Strategy v1（SubjectPolicy commit + Hook B1；`Sync AI AF to AF Box` 持久化开关默认 Off、重启保留） | [`zf-ai-af.wlm`](dist/zf-ai-af/zf-ai-af.wlm) | [README](doc/zf-ai-af/README.md) · [RUNBOOK](doc/zf-ai-af/RUNBOOK.md) · [报告](doc/zf-ai-af/01-port-report.md) | [source](source/zf-ai-af/README.md) | **2027-01-01 用户真机确认 v13** |
| `zf-shutter-count` | v3（2027-01-01；native v4） | 机内实时快门次数显示（WonderLantern 插件页标题 `zf shutter count`：Total 总快门数 / Mechanical 机械快门数 / Electronic = Total − Mechanical；数据取相机 CaptureData 0x4805/0x4804，与照片 EXIF 0x00A7/0x0037 同源；卡文件 `zf-shutter-count.wlm`，列表条目 `zf-shutter-count`） | [`zf-shutter-count.wlm`](dist/zf-shutter-count/zf-shutter-count.wlm) | [README](doc/zf-shutter-count/README.md) · [RUNBOOK](doc/zf-shutter-count/RUNBOOK.md) · [报告](doc/zf-shutter-count/01-port-report.md) | [source](source/zf-shutter-count/README.md) | **真机实测可用（2027-01-01 用户回报）** |
| `zf-focal-length` | v1（2027-01-01；native v4） | Live focal length 实时焦距显示（取景变焦/焦距指示位置显示当前焦距；`>=1000 mm` 取整毫米；无触点镜头显示已登记焦段；WonderLantern 插件页标题 `focal length display`，**Focal length display** 开关默认 On、State/Diag 诊断行；选择存卡上 `zf-focal-pref0/1.bin`；需 exFAT 卡） | [`zf-focal-length.wlm`](dist/zf-focal-length/zf-focal-length.wlm) | [README](doc/zf-focal-length/README.md) · [RUNBOOK](doc/zf-focal-length/RUNBOOK.md) · [报告](doc/zf-focal-length/01-port-report.md) · [设计/验证](doc/zf-focal-length/02-design-and-verification.md) | [source](source/zf-focal-length/README.md) | **已实测可用**（2027-01-01 用户回报：变焦、定焦都可用；无触点镜头显示为设定的焦段） |
| `zf-vpmods` | v2.5（2027-01-01；Draft PR / 迁移进行中） | QHXWL/zf-mods Video + Photo（mask03）迁移：1 个 native v4 模块 + 3 个 FNOR 覆盖包（4 个文件同放 `A:\FENESTRA\`）；**迁移进行中：3 项已复现未修缺陷 + 1 项结构风险待修，修完前仅验证用，详见文档** | [`zfvpmods.wlm`](dist/zf-vpmods/zfvpmods.wlm) + 3 个 `.nor`（见 [dist/zf-vpmods/](dist/zf-vpmods/)） | [README](doc/zf-vpmods/README.md) · [RUNBOOK](doc/zf-vpmods/RUNBOOK.md) · [报告](doc/zf-vpmods/01-port-report.md) | [source](source/zf-vpmods/README.md) | **Draft PR / 迁移进行中（未合入；已知缺陷未修）** |

**成品文件详情**（大小、SHA-256 也记录在各 `dist/<plugin>/VERSION.txt` 与 `SHA256SUMS.txt`）：
- `zf-focal-length`：`dist/zf-focal-length/zf-focal-length.wlm`（9,252 B，SHA-256 `c11b86bf6b68f92d6280cd1327035eab26c1063934dd009dcef1b7684bbd1c93`；native v4；3 站点经 `camera.nor.redirect/v1` 原子批改跳映射页 0x48300000；已实测可用 2027-01-01）
- `zf-vpmods`（Draft PR / 迁移进行中）：`dist/zf-vpmods/` 4 个文件一起用 — `zfvpmods.wlm`（63,692 B，SHA-256 `ae8d6e8c96c68d6891e97019de8faf2ea64c054492d96c1d79cbc9d922f8e5cb`；native v4，UI 2.5.0）+ 3 个 FNOR 覆盖包 `zfvpmods-shared.nor`（627 条，151,617 B，SHA-256 `7d5f843dbd70a0f195e8e9b197485d233695c17bad40e872a09db5769410fe09`）、`zfvpmods-video.nor`（2004 条，288,237 B，SHA-256 `9780111d1ce410cf64e45fa86200e9f037365b6abf5b7db758e8f138eb0726a1`）、`zfvpmods-photo.nor`（2818 条，385,539 B，SHA-256 `b3e4aee6171c88203dc08c2796707d15b76ac55e51a4bad6174b0544bec5c876`；3 个 `.nor` 含 Nikon EG 派生字节，见上方例外说明）

- `zf-demo`：`dist/zf-demo/zf-demo.wlm`（10,759 B，SHA-256 `003f4fc81de24a63558ba0453c5bda58afe4e646236b0334a59e7e7f83307dc3`；取自 Fenestra tag `v1.0.0-zf-c301` 的 `modules/demo/zf-demo.wlm`）
- `zf-batt-num`：`dist/zf-batt-num/zf-batt-num.wlm`（11,492 B，SHA-256 `2dd1a7c42403c6d889ad8a2999df48da55d90ef26176fdecaf2e24e63c0a2f92`；native v4 单模块精简版，替代旧 19,532 B EL0+blob 版）
- `zf-dx-fx`：`dist/zf-dx-fx/dxfx.wlm`（8,387 B，SHA-256 `2930d81b7d3a8e42f76d0654791fbf177b894506e37b08068cb80d3b4cc0ab4f`）
- `zf-mf-conf`：`dist/zf-mf-conf/zf-mf-conf.wlm`（14,180 B，SHA-256 `40753807e8118d83fb82688a2233f8825f3c6511dded1aff2cf9685758bef841`；lite 重做版，替代旧 66,242 B clone 版）
- `zf-filmsim-hdf`：`dist/zf-filmsim-hdf/zf-filmsim-hdf.wlm`（186,316 B，SHA-256 `bc7741ca41f60a07a7bdf8019a18038060e456ae04531ffbecc1684d876e070c`；native v4；主图 HDF + full-res Zf Exact Grain，真机确认可用，已知限制见 `doc/zf-filmsim-hdf/README.md`）
- `zf-ai-af`：`dist/zf-ai-af/zf-ai-af.wlm`（118,475 B，SHA-256 `38b0d36ac0be0f123085c0f9970a3d7de7559cd3bf7ab1fa7f2740e77bbde81f`；native v4，`optional=0` 纯标量；SubjectPolicy commit + Hook B1 + `Sync AI AF to AF Box`（独立 `AIAF_L4.CFG` 持久化）；2027-01-01 用户真机确认 v13 无问题，已知限制见 `doc/zf-ai-af/README.md`）
- `zf-shutter-count`：`dist/zf-shutter-count/zf-shutter-count.wlm`（3,368 B，SHA-256 `b4d11dbc2cbe864601f5fbbe16b45a5ecaf6ad50577411372609a3b6020efe0e`；native v4；三行 Total / Mechanical / Electronic； 2027-01-01 用户真机实测确认）

## 目录结构

```
Zf-Fenestra-plugins/
├─ dist/                      # 成品：拿起来就能上卡
│  └─ <plugin>/
│     ├─ <id>.wlm            # 复制到卡 A:\FENESTRA\<id>.wlm
│     ├─ VERSION.txt         # 版本/目标/SHA-256
│     └─ SHA256SUMS.txt
├─ doc/                       # 文档：功能、用法、报告、图片
│  └─ <plugin>/
│     ├─ README.md           # 功能与使用说明
│     ├─ RUNBOOK.md          # 上机步骤、判定标准、回填项
│     ├─ 01-port-report.md   # 移植/设计报告（证据链、风险）
│     └─ images/             # 截图、示意图等（如有）
└─ source/                    # 源码：构建、测试、证据
   └─ <plugin>/
      ├─ README.md
      ├─ PROGRESS.md
      ├─ src/                # 模块源码
      ├─ tools/              # 构建 / 主机测试 / 校验脚本
      └─ evidence/           # 构建收据、包校验、静态证据
```

## 安装（通用）

1. 确认相机与卡上的 Fenestra v1.0 Zf C3.01 环境可正常启动。
2. 从 `dist/<plugin>/` 取 `<id>.wlm`，复制到卡 slot 0 的 `A:\FENESTRA/<id>.wlm`（不要改文件名，模块 id 由文件名派生）。
3. 按 Fenestra 常规方式启用模块，在 WonderLantern 模块列表进入插件页。
4. 按 `doc/<plugin>/RUNBOOK.md` 操作并回填结果。

回滚：关机 → 取卡 → 删除对应 `.wlm`（必要时删除配套 `.CFG`）→ 重启。

> `zf-vpmods` 例外：需把 `dist/zf-vpmods/` 的 1 个 `.wlm` + 3 个 `.nor` 共 4 个文件一起放到 `A:\FENESTRA\`，步骤与恢复见 [`doc/zf-vpmods/RUNBOOK.md`](doc/zf-vpmods/RUNBOOK.md)。

## 上游与溯源

- `zf-focal-length` 的功能参考 [QHXWL/zf-mods](https://github.com/QHXWL/zf-mods) 的 `docs/features/focal-length.md`（`29-focal-length`，main commit `1539d147…`）；Zf 模块为本仓库独立实现（本仓库不含上游固件补丁数据）。
- `zf-vpmods` 的功能与补丁集参考 [QHXWL/zf-mods](https://github.com/QHXWL/zf-mods) v0.5.8-beta2（GPL-3.0，main commit `1539d147…`）的 Video + Photo（mask03：base-essentials + photo-shooting + video-log）；由 native v4 模块 `zfvpmods.wlm` 启动后流式读取 3 个 FNOR 覆盖包并在内存/页表应用（不改写闪存、不刷写固件）；3 个 `.nor` 的 payload 含 Nikon EG 派生字节（见上方例外说明）。
- Fenestra v1.0 Zf 基线：tag `v1.0.0-zf-c301`。
- `zf-dx-fx` 的功能语义参考 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/dx-fx`（main commit `6cd9846e…`，GPL-3.0-only）。
- `zf-filmsim-hdf` 的功能内核参考 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/filmsim-hdf`（main commit `6cd9846e…`，GPL-3.0-only）。
- `zf-filmsim-hdf` 的功能内核参考 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/filmsim-hdf`（main commit `6cd9846e…`，GPL-3.0-only）。
- `zf-ai-af` 的功能内核参考 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/ai-af`（main commit `6cd9846e854aca7760653dfca06279d20bd9af1d`，GPL-3.0-only）。
- `zf-shutter-count` 的功能参考 [BCLWC/Z502-Patch](https://github.com/BCLWC/Z502-Patch) 的 *On-Camera Real Shutter Count (fwver)*（GPL-3.0；仅功能与思路参照，Zf 模块为本仓库独立实现）。


## 许可

插件源码默认 GPL-3.0-only（各插件源码目录内附许可证/声明；见根目录 `LICENSE`）。
