# 04 — v9 上机反馈与 v10 预览仅 HDF 候选（2027-01-01）

> 触发：用户上机测试 v9 后反馈：“v9 仍显得缩略图颗粒过强、主图偏细，而且缩略图对比度过强的感觉。开关 HDF 功能不影响这个问题；只开 HDF 功能没有问题。”  
> 构建：v10 候选 `zf-filmsim-hdf.wlm`（180,160 B，SHA-256 `205663282a6ff39173c87ffa7c29f4b8ec83eed8979ae05ea13652826aa97cbf`），离线构建 + 主机测试 PASS，**未单独上机**。  
> 状态：**用户否决“预览仅 HDF”，明确要求“预览图和主图一模一样 / 可以从主图做尺寸压缩”；本 v10 方向作废，后续改用 v11（预览从处理后的主图面积平均缩小生成，见 `05-v11-preview-from-main.md`）。**

## 1. 反馈解读

- 只开 HDF（Grain Off）观感正常 → 问题只在 Grain 阶段，HDF 无关。
- v9 只把预览颗粒从 full-res 档位换成上游 reduced-res 档位（权重降低、模糊核统一为 3），但预览仍套用同一像素尺度的颗粒核：主图 6048×4032 的 blur 3/5/9 px 在 1620×1080 / 640×424 / 160×120 预览上相对画面放大约 3.7× / 9.4× / 37.8×，缩略图因此显得颗粒粗、对比度高，而主图 full-res 颗粒天然更细。
- 对照图（本地分析产物，不随包分发）：DSC_2308 的 MPF[2] 预览颗粒粗且明显，主图缩到同尺寸后颗粒细且柔和。

## 2. v10 改动（本地候选）

- **预览/缩略图只走 HDF，不再应用 Grain**：`filmhdf_apply_nv16()` 与 `filmhdf_apply_nv16_neon()` 在 `is_full_res == 0` 时，在构建 config 后把 `film_style=Z8_STYLE_OFF`、`zf_intensity=0` 并重新 finalize CRC；pipeline 因此只执行 HDF 阶段。主图 `process_image` 仍传 `is_full_res=1`，**主图 HDF + full-res Zf Exact 颗粒算法与强度完全未改**。
- 预览 bundle `process_preview_bundle()`：移除 grain maps 就绪检查（预览不再需要 ZF_GRAIN.BIN）；`Z8_FS_BYPASS`（HDF Off + Grain On）分支按“无需处理”结束，三个预览保持原样，PV=0、E=0。
- 主机测试更新：① 预览（is_full_res=0，HDF+Grain 设置）返回 OK 且 stages 只含 HDF、不含 GRAIN；② 主图（is_full_res=1）同设置含 HDF+GRAIN 且输出与预览不同；③ HDF Off + Grain On 的预览调用返回 Z8_FS_BYPASS、stages=0、Y/C 逐字节不变；`ALL HOST TESTS PASSED`。
- 离线包：`validate_package` PASS（180,160 B / image 280,456 B / 4 段 / 7 重定位 / entry_abi=2）；标量段零 FP/向量指令；NEON 起点 `0x1725c`；`civac`=0；未定义符号 0；module id/file = `zf-filmsim-hdf` / `zf-filmsim-hdf.wlm`。
- v9 交付目录改名为 `zf-filmhdf-v9-20270101-superseded` 并加 `SUPERSEDED.txt`。

## 3. 诊断语义变化（预览路径）

- HDF 非 Off：预览三个描述符只做 HDF，成功时 PV=3、E=0；颗粒只作用于主图。
- HDF Off 且 Grain On：预览不做任何处理，保持原样，PV=0、E=0（不再把 E=100/90 当失败）。
- E=70（maps 未就绪）仅可能出现在主图路径；预览路径不再检查 maps 也不再产生 E70。

## 4. 边界与复测

- v10 没有改主图颗粒；如果用户希望主图颗粒更明显，应通过 Grain Intensity/Size 设置（或另行讨论缩放策略），不要改 Zf Exact 主图核。
- 如果用户希望缩略图也保留“缩小版细颗粒”，需要实现按分辨率缩放的预览颗粒近似（当前未做）；先验证“预览 HDF-only”是否满足观感。
- （v10 已作废，以下为当时上机说明，保留作历史记录）：移出旧 `filmhdf.wlm`/旧 v9 `zf-filmsim-hdf.wlm`，安装 v10 的 `zf-filmsim-hdf.wlm`；记录 Grain Intensity/Size 与 HDF 设置；拍 2–3 张 FX L JPEG，比较不放大/放大回看与缩略图的颗粒/对比度，并回传原始 JPG 与屏幕照。
- 本轮仅本地构建候选；repo `Zf-Fenestra-plugins` 仍暂存未提交/未推送，待用户复测确认后再发布。
