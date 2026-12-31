# zf-filmsim-hdf — Z8 filmsim-hdf → Fenestra v1.0（Zf C3.01）原生插件

## 状态

**v8 已上机验证（2027-01-01）**：FX L 6048×4032 JPEG 连拍 3 张，读数 `In24 M6 App3 PV3 E0 NEON`；三张样张嵌入预览 MPF[1]/MPF[2] 与 HDF 后主图一致（RMSE 0.375–0.497%，未启用基线 0.361/0.380%，v6 未处理 1.853/1.880%），IFD1 方向一致。  
**Grain 预览问题与 v12 版本（2027-01-01 真机确认可用）**：用户明确要求“预览图和主图一模一样”，并提示“可以从主图做尺寸压缩”。v9（预览 reduced-res 档位）与 v10（预览仅 HDF、无颗粒）被否决；v11（预览门从主图缩放、要求重新读取 `frame+0x600→+0x30` 与快照一致）上机失败：读数 `pv0 E63`、缩略图完全没有颗粒效果（样张 DSC_2315 主图带强 HDF+颗粒、三预览保持 stock）。**v12** 改为：主图门 `process_image` 成功后立刻从存活主图面积平均缩小写入三预览并记重复守卫（`PV3 E0`）；预览门守卫命中直接返回，未命中则用主图快照（字段+spans+alias 映射+8×8 指纹）缩放，必要时在预览门补做主图一次（主图门按快照+指纹跳过重复处理）；错误码细分 63/64/65/66。**2027-01-01 真机确认可用**（用户回报“实测没有问题”）；已知限制：拍后需额外处理时间（期间无法打开图库）、快连拍可能漏处理部分图像（隔若干张才应用效果）。

## 当前迭代

- 版本：**v12 预览主图门即生成+预览门快照/补齐版**（2.1.0，2027-01-01 真机确认可用），日期 2027-01-01（v11/v10/v9 已作废；v8 = 1.7.0 真机验证基线；v4 = 1.3.0 回退基线）
- 交付件：`dist/zf-filmsim-hdf/`（历史 v1–v11 为本地归档，未随仓库分发）
- 卡文件：`dist/zf-filmsim-hdf/zf-filmsim-hdf.wlm`（186,316 B，SHA-256 `bc7741ca41f60a07a7bdf8019a18038060e456ae04531ffbecc1684d876e070c`）
- 模块 id / 卡文件名 / 菜单根标题：`zf-filmsim-hdf`（14 字符）；配置文件仍为 `A:\\FENESTRA\\FILMHDF.CFG` 与 `ZF_GRAIN.BIN`
- 已上机验证基线：v8 `filmhdf.wlm`（180,072 B，SHA-256 `65674672d362a43c7ec1c24862042584caf7c1d54b320873abc6d88e3d55c8aa`）
- 目标：Fenestra `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`）；Zf C3.01（`6891edd2…fe08`）

## 已完成

| 能力 | 证据 |
| --- | --- |
| Z8 `modules/filmsim-hdf` 的 HDF + Zf Grain 核心源码按固定提交移植（14 个文件） | `evidence/upstream-provenance.json`、`../../doc/zf-filmsim-hdf/01-port-report.md` §1 |
| Fenestra v1.0 native v4 `.wlm` 构建（`--native --id zf-filmsim-hdf --target zf-c301`，标量 + 可选 NEON 双路径） | `evidence/module.json`、`evidence/build_receipt.json` |
| v12 包合法性 `validate_package` PASS（186,316 B / image 286,744 B，4 段，7 重定位，entry_abi=2；module id/file = zf-filmsim-hdf / zf-filmsim-hdf.wlm） | `evidence/offline-verification.json` |
| 标量段零向量/FP 指令；NEON 段从 `0x18a9c` 开始；`civac` 指令数 = 0；未定义符号 0 | `evidence/offline-verification.json` |
| 上游 HDF 黄金参考 20/20；Zf Grain 参考 4/4 逐字节一致；主机自测 PASS（含 NV16 面积平均缩放/letterbox 单元测试） | `evidence/hdf-reference.txt`、`evidence/grain-reference.txt`、`evidence/host-tests.txt` |
| 真机 v4/v5/v6/v7 定位预览路径与描述符（S+0x20/+0x48/+0x70 = 640×424/1620×1080/160×120） | `evidence/offline-verification.json`、`../../doc/zf-filmsim-hdf/01-port-report.md` §4.3 |
| v8 预览处理 58 槽 + 全量校验（E61/E62/重复守卫等）+ UI 恢复 9 行 | `src/fenestra_native.c`、`src/zf_hook_slots.h`、`evidence/offline-verification.json` |
| **v8 真机上机验证（2027-01-01）**：`In24 M6 App3 PV3 E0 NEON`；DSC_2304/2305/2306 MPF1/MPF2 RMSE 0.408/0.492、0.411/0.497、0.375/0.476%，IFD1 2.750/3.168/2.778% | `evidence/hardware-test-v8-20270101.json`、`../../doc/zf-filmsim-hdf/02-v8-hardware-test.md` |
| Grain 问题取证（2307/2308）：主图 JPG 已带颗粒（平坦区 Y 标准差 3.80/3.63 vs Grain Off 1.10–1.17）；v9 reduced-res 上机仍过强；v10 预览仅 HDF 被用户否决 | `evidence/grain-issue-2307-2308-20270101.json`、`../../doc/zf-filmsim-hdf/03-grain-preview-profile-fix.md`、`../../doc/zf-filmsim-hdf/04-v10-preview-hdf-only.md` |
| **v11 上机失败取证**：`pv0 E63`、缩略图无颗粒；DSC_2315.JPG 主图强 HDF+颗粒（hp_rms 7.97）而三预览 stock 平滑（RMSE 4.38/6.44/4.92%）；EG 反编译显示主图动作 40e734c4 可能清 `frame+0x600`（推断） | `evidence/hardware-test-v11-20270101.json`、`../../doc/zf-filmsim-hdf/05-v11-preview-from-main.md` |
| **v12 预览主图门即生成**：主图门成功后校验 S 三描述符并面积平均缩小写入三预览（IFD1 160×106@y7）+清 cache+重复守卫；预览门快照验证/缩放、缺失过期且 `job+0x18==0` 时可补做主图（主图门按字段+指纹跳过重复）；E63/64/65/66 细分；诊断语义 `PV3 E≠0`=主图门已写三预览但预览门复核失败、`PV0 E≠0`=未写任何预览字节（`g_pv_prepped`）；主图失败尝试记录处理前指纹，补做路径在缓冲被改动时拒绝（防重复套用） | `src/fenestra_native.c`、`src/filmhdf_core.c`、`evidence/host-tests.txt`、`../../doc/zf-filmsim-hdf/06-v12-preview-at-main-gate.md` |
| **v12 真机确认（2027-01-01）**：用户回报“实测没有问题”（预览与主图颗粒/观感一致），批准推送仓库；Diagnostics 回报 `in80 m20 app7 pv3 e0 ne…`（截断）；已知限制：拍后额外处理时间期间无法打开图库、快连拍可能漏处理部分图像 | `evidence/hardware-test-v12-20270101.json`、`../../doc/zf-filmsim-hdf/06-v12-preview-at-main-gate.md` §6 |

## 未完成

- **已知限制（真机确认时用户回报，尚未优化）**：拍后同步面积平均三预览耗时（约 146M 字节标量读取），处理期间无法打开图库；快连拍可能漏处理部分图像，导致隔若干张才应用效果（机制未插桩证实）。
- **主图门时 S 三描述符已就绪为推断**：依据 v6 只处理主图时预览未继承 HDF（说明 stock 预览缩放早于主图门）；若推断不成立会落到预览门快照/补做路径，两条都失败才报 E63–E66。
- **性能**：面积平均三预览约 146M 字节标量读取，主图门同步执行；真机确认有可感知拍后处理时间（期间图库不可开），优化方向未做。
- 预览描述符按 40B ABI + NV16 处理是推断；v8 真机 FX L 路径 E0/PV3 表明 x=y=0 通过；其它格式/尺寸未探。
- 管线在全部校验通过后若中途失败（E90）可能已写前面描述符不可回滚；E70 仅主图路径可能产生；E62 主图重叠检查为最佳努力。
- DSC_2298 异常（3840×2160 + DQT 全 255）未解释，仍为孤立样本。
- 未移植 CEVA-XM6 DSP、HDA1 异步池、Live View/EVF、Auto Image Review、RAW 预览、HIF10 HEIF、Per-PC 配方、LUT。

## 下一步

1. 按 [RUNBOOK.md](../../doc/zf-filmsim-hdf/RUNBOOK.md)：关机取卡，移出旧 `filmhdf.wlm`；把 v12 `zf-filmsim-hdf.wlm` 放到 `A:\\FENESTRA\\zf-filmsim-hdf.wlm`（覆盖旧 v9/v10/v11 同名文件，勿改名）。
2. 开机确认菜单根标题 `zf-filmsim-hdf`，Enable On、HDF 非 Off（或 Grain 开启）、Grain Zf Exact（记下 Intensity/Size）；拍 2–3 张 FX L JPEG，记录 Diagnostics（重点 `PV`/`E`），检查机内不放大/缩略图与放大主图的颗粒/对比是否一致，并回传原始 JPG。
3. 若 `PV3 E0` 且观感一致 → 确认 v12；若 `PV0` 且 E=63/64/65/66 → 回填 E 码、完整 Diagnostics 与屏幕照（分别指向无主图源/快照非法/指纹不匹配/补做失败）；若性能异常也请回填；回退基线 v8 `filmhdf.wlm`（`65674672…5c8aa`）或 v4 `filmhdf.wlm`（`07f17710…336`）。

## 上机状态

**v1–v3**：作废。  
**v4**：主图正常带 HDF；嵌入预览未处理；保留可回退。  
**v5**：`In 7 M 2 App 1 R 0 P 0 0x0 NEON`；预览未处理。  
**v6**：`In7 M2 App1 R0 P0 604…`；预览未处理。  
**v7**：探针 `Pv20 640x424 1/0 11 640/640`、`Pv48 1620x1080 1/0 11 1664/1664`、`Pv70 160x120 1/0 11 192/192`、`84 s7 h1 t84`。  
**v8**：**已上机验证（2027-01-01）**；`In24 M6 App3 PV3 E0 NEON`；DSC_2304–2306 嵌入预览与 HDF 主图一致（报告 02）。  
**v9**：改名+预览 reduced-res 档位候选，上机后用户反馈仍缩略图颗粒过强/对比度高、主图偏细，已作废。  
**v10**：改为预览仅 HDF（无颗粒），用户否决“我要预览图和主图一模一样”，已作废（未上机）。  
**v11**：预览门从主图缩放；上机 **失败**：`pv0 E63`、缩略图无颗粒（DSC_2315）；已作废（`-superseded`）。  
**v12**：预览改在主图门即生成+预览门快照/补齐+细分错误码；**2027-01-01 真机确认可用**（用户回报“实测没有问题”；回报 Diagnostics `in80 m20 app7 pv3 e0 ne…`）；已知限制：拍后额外处理时间期间无法打开图库、快连拍可能漏处理部分图像（隔若干张才应用效果）。当前版本并已推送插件仓库。

## 文档索引

- `../../doc/zf-filmsim-hdf/01-port-report.md`、`../../doc/zf-filmsim-hdf/02-v8-hardware-test.md`、`../../doc/zf-filmsim-hdf/03-grain-preview-profile-fix.md`、`../../doc/zf-filmsim-hdf/04-v10-preview-hdf-only.md`、`../../doc/zf-filmsim-hdf/05-v11-preview-from-main.md`、`../../doc/zf-filmsim-hdf/06-v12-preview-at-main-gate.md`
- 当前交付文档 `../../doc/zf-filmsim-hdf/README.md` / `../../doc/zf-filmsim-hdf/RUNBOOK.md`
- 历史版本：v9/v10/v11 已作废，v8/v4 为已上机基线与回退基线（均本地归档，未随仓库分发）
- 证据：`evidence/offline-verification.json`、`evidence/hardware-test-v12-20270101.json`、`evidence/hardware-test-v8-20270101.json`、`evidence/hardware-test-v11-20270101.json`、`evidence/grain-issue-2307-2308-20270101.json`、`evidence/upstream-provenance.json`
