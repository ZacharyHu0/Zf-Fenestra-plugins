# 03 — Grain 预览档位偏差与 v9 候选调整（2027-01-01）

> 触发：用户报告“grain 只对缩略图生效，放大后没有 grain 效果”，随后澄清“缩略图和主图明显颗粒情况不一样”，使用 Grain 的 Zf Exact 模式；样张 `DSC_2307.JPG`、`DSC_2308.JPG`。  
> 收据：`../../source/zf-filmsim-hdf/evidence/grain-issue-2307-2308-20270101.json`  
> 候选构建：v9 改名版 `zf-filmsim-hdf.wlm`（180,148 B，SHA-256 `498cde7b2f80c4dc8f05fbfd3d3736af6148db6d8deee16cd1289309adf7e361`）——**已作废**：用户上机测试 v9 后仍反馈“缩略图颗粒过强、主图偏细、缩略图对比度过强；只开 HDF 正常”，后续改用 v10 预览仅 HDF（见 `04-v10-preview-hdf-only.md`）；本报告保留为 v8→v9 定位记录。

## 1. 现象核对（文件级）

用户读数：`In8 M2 App1 PV3 E0 NEON`（单张），主图路径返回成功（App=1）且预览 bundle 成功（PV3 E0）。

| 文件 | 大小 | SHA-256 | EXIF 时间 | 主图 |
| --- | --- | --- | --- | --- |
| DSC_2307.JPG | 9,024,044 B | `d8f4617c1b7469776a92994915c3ba5776279fbb491b8d1e207197cd33a249a4` | 2027:01:01 04:11:45，ISO100，1/80s，f/1.4 | 6048×4032，DQT min1–max3（sum 116/169） |
| DSC_2308.JPG | 9,400,400 B | `e7038796fc989d8688c795b0b43a6e8fd9e4c5c738f0b34f97d06ff69acf4718` | 2027:01:01 04:13:30，ISO220，1/40s，f/1.4 | 6048×4032，DQT min1–max3（sum 116/169） |

两张文件体积比 Grain Off 的 2304–2306（5.97–6.13 MB）大约 50%。平面颗粒统计（YCbCr Y 平面，16×16 块，低梯度平区均值/中位数）：

| 样本 | 主图 6048×4032 | MPF[2] 1620×1080 | 备注 |
| --- | --- | --- | --- |
| 2304–2306（Grain Off 参考） | 1.10–1.17 / 0.92–0.96 | 1.50–1.70 / 1.08–1.27 | 平坦区基线 |
| 2307 | 3.80 / 3.57 | 5.20 / 3.79 | 1:1 主图裁切可见颗粒 |
| 2308 | 3.63 / 3.57 | 4.04 / 3.73 | 1:1 主图裁切清晰可见颗粒 |

- **主图 JPG 实际已带颗粒**：平坦区亮度标准差约 3.6（Grain Off 约 1.0），与主机标量 canary 的 `Intensity 2 / Medium / Zf Exact` 量级（平坦 128 灰度 rms 3.575）同量级（实际强度仅推断，未从文件唯一反推）。因此文件层面不存在“主图完全无 grain”。
- 预览 MPF[2] 与主图的每像素颗粒幅度同量级（2307：1.381 vs 1.379 hp RMS；2308：1.367 vs 1.381），但预览为小分辨率（1620/640/160）画面，颗粒相对画面明显更粗、更显眼。

## 2. 发现的移植偏差（预览档位）

v8 的 `filmhdf_apply_nv16()` 与 `filmhdf_apply_nv16_neon()` 在构造 job 时**无条件写死 `job.planes[0].is_full_res = 1u`**，主图与预览/缩略图都走了 full-res 档位。

上游 Z8 的对应语义（固定快照 `modules/filmsim-hdf`）：

- `src/photo/z8_native_filmsim_photo.c:1110`：`p->job.planes[j].is_full_res = (j == main_idx) ? 1u : 0u;`
- `src/photo/z8_native_filmsim_photo.c:1197` / `:1594` / `:1766`：`reduced_res = (j == main_idx) ? 0u : 1u`
- `src/photo/z8_hdf_async.c:2642`：`uint8_t reduced_res = (p == 0u) ? 0u : 1u;`
- `src/pipeline/z8_filmsim_pipeline.h:59`：`is_full_res` 1 = 主静帧平面；0 = 预览、缩略图与 Live（选择 Nikon Zf reduced-res 颗粒 LUT）。

结果：v8 把 full-res 档位的权重/模糊核（`k_full_weights_q4={2,3,7,11,16,16}`、`k_full_blur_sizes={3,5,9}`）直接套在 640×424 / 1620×1080 / 160×120 预览平面上，而应使用 reduced-res 档位（`k_small_weights_q4={2,2,3,4,6,9}`、`k_small_blur_sizes={3,3,3}`）。这是明确的上游语义偏差，且与主机 canary 对主图/预览的平坦区输出相同（均为 full-res 8.25 rms）一致；**但它是推断的观感差异来源，不是用户“放大后主图无颗粒”观察的已证实根因**——主图文件本身已有颗粒，且 v9 未改主图路径/参数。

## 3. v9 候选调整内容（预览档位对齐上游）

- `filmhdf_apply_nv16` 与 `filmhdf_apply_nv16_neon` 增加参数 `uint32_t is_full_res`，写入 `job.planes[0].is_full_res = is_full_res ? 1u : 0u`。
- 主图 `process_image` 两处调用传 `1u`；预览 bundle `process_preview_bundle` 对 `S+0x20/+0x48/+0x70` 三处调用传 `0u`。
- `tools/host_test.c` 更新全部调用参数并新增断言：同一 shot 下 full-res 与 reduced-res 颗粒输出不同；`tools/bench_host.c` 同步更新。
- 主机测试：`ALL HOST TESTS PASSED`（含新增 reduced-res 断言）。
- 主机 canary（平坦 128 灰度，HDF Medium Standard，gi=3 gs=2 exact）：full-res 640/1620/6048 rms = 8.221/8.247/8.254；reduced-res 1620/6048 rms = 4.612/4.613（证明档位确实切换）。
- 同版已完成改名：模块 id / 卡文件名 / 菜单根标题统一为 `zf-filmsim-hdf`（14 字符，≤15）；`validate_package` PASS，image 280,456 B，NEON 起点 `0x17274`，标量段零 FP/向量指令，`civac`=0，未定义符号 0。

## 4. 边界与复测

- 本次只调整**预览/缩略图的颗粒档位**，主图仍用 full-res 档位（与上游一致），主图颗粒算法与强度未改；文件证据表明 2307/2308 主图已含正常颗粒。因此**不能宣称已修复用户所报“缩略图和主图颗粒明显不一样 / 放大后无颗粒”现象**，该观察尚未闭合。
- v9 未单独上机，仅作为本地候选等待复测。（v9 已作废，以下为当时复测要求，保留作历史记录）：使用 Zf Exact 模式拍 2–3 张，拍后检查机内不放大/放大回看与原始 JPG 的 MPF[1]/MPF[2]/IFD1；请同时回填 Grain Intensity / Size、是在机内回看还是电脑查看、是否放大到最大/100%，并回传原始 JPG 与屏幕照。若 “放大后看不到颗粒” 仍出现，说明还需继续定位（显示缩放/回看缓冲或颗粒参数），而不是预览档位偏差。
