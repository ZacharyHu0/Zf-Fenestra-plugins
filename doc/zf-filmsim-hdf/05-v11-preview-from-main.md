# 05 — v11 预览从主图缩放生成候选（2027-01-01）

> 触发：用户明确要求“预览图和主图一模一样”，并提示“可以从主图做尺寸压缩”；此前 v9（预览 reduced-res 档位）与 v10（预览仅 HDF、无颗粒）均不符合要求。  
> 构建：v11 候选 `zf-filmsim-hdf.wlm`（182,412 B，SHA-256 `2db65d1c67db7238130989415073c9366f1d3f6ee7593e9288bd3b455c932766`），离线构建 + 主机测试 PASS。  
> 状态：**2027-01-01 真机反馈 `pv0 E63`、缩略图完全没有颗粒效果 → 上机失败，已作废（`zf-filmhdf-v11-20270101-superseded`），由 v12 取代（见 `06-v12-preview-at-main-gate.md`）**。样张 DSC_2315.JPG 的主图带强 HDF+颗粒、三预览保持 stock；收据 `../../source/zf-filmsim-hdf/evidence/hardware-test-v11-20270101.json`。

## 1. 设计

- 主图仍由 `process_image` 执行 HDF + full-res Zf Exact Grain（算法/强度未改），成功后记录本次主图描述符快照（`zf_image_desc`、spans）与 8×8 网格 Y/C 采样指纹（`main_fp_compute`），置 `g_main_done_valid=1`。
- 预览 bundle 不再对 S+0x20/+0x48/+0x70 单独跑 HDF/Grain，而是**从处理后的主图 NV16 平面按面积平均缩小生成预览**（`filmhdf_resample_nv16`，纯整数实现，无 FP/SIMD），然后清 cache：
  - S+0x20 `640×424`：主图整体面积平均缩到 `640×424`；
  - S+0x48 `1620×1080`：主图整体面积平均缩到 `1620×1080`；
  - S+0x70 `160×120`：按相机实际缩略图布局——内容 `160×106` 位于 `y=7`，上下各 7 行中性条（Y=0，CbCr=128）；该布局由 DSC_2293/2302 的 IFD1 逐行核对（160×106@y7 对 2293 RMSE 0.595%，160×107@y6 为 4.211%）。
  - NV16 CbCr 平面按 Cb/Cr 分量分别对源色度列区域求平均后写回交错字节。
- 预览与主图同源：HDF+Grain 只在主图做一次，预览是同一张处理结果的下采样，因此观感（含颗粒）与主图一致，不再是独立的小分辨率颗粒。
- 预览处理仍保持 v8 的全量校验：三描述符 40B 可读/字段/x=y=0/dma 对齐/span/alias 可写/同描述符与跨描述符重叠（E61）/主图最佳努力重叠（E62）/同快门内容指纹守卫；新增主图来源校验：要求 `g_main_done_valid` 且当前 `frame+0x600→+0x30` 主图描述符与已处理快照一致、主图平面采样指纹与已处理主图一致，否则 **E=63、PV=0、不写任何预览字节**。
- 主路径在调用 `process_image` 前清 `g_main_done_valid=0`；主图处理成功才置 1，失败/休眠保持 0，避免把未处理或上一张主图当来源。
- 预览 bundle 休眠语义（HDF 与 Grain 均 Off）保持 E=100；预览路径不依赖 Grain maps/workspace（E70/60 仅主图路径）。

## 2. 主机验证

- 新增 `test_resample()` 单元测试：8×4→4×4（内容 4×2 @ y=1）验证 Y 面积平均（四舍五入）、Cb/Cr 分量分别平均、上下 letterbox 行 Y=0/C=128，以及越界窗口拒绝；`ALL HOST TESTS PASSED`。
- 原有配置/映射/HDF/Grain/错误路径测试全部保持 PASS。
- 离线包：`validate_package` PASS（182,412 B / image 282,784 B / 4 段 / 7 重定位 / entry_abi=2）；标量段零 FP/向量指令；NEON 段起点 `0x17b5c`；`civac`=0；未定义符号 0；module id/file = `zf-filmsim-hdf` / `zf-filmsim-hdf.wlm`。

## 3. 边界与复测

- **顺序假设**：预览 gate（0x40e74e60/0x40e74e84/0x40e7461c）必须在主图 `process_image` 成功之后运行；若真机出现 E=63/PV=0，说明预览早于主图或主图缓冲在编码阶段被改动，需要按 E 码回填后调整（例如改在预览渲染前挂钩）。
- **主图指纹/快照**：预览读取当前 `frame+0x600` 主图描述符并核对 dma/pitch/w/h 与 8×8 采样指纹；主图编码若在原地改写主图平面可能触发 E=63（需真机确认）。
- **性能**：面积平均对三个预览各遍历一次主图像素（每平面约 24M 字节读取，共约 146M 字节标量操作），可能增加单张处理时间；相机实际耗时待回填。
- v11 未单独上机；v9/v10 已作废。（v11 已作废，以下为当时上机说明，保留作历史记录）：记录 Grain Intensity/Size、HDF 设置、Diagnostics（PV/E，HDF 或 Grain 任一生效时预期 PV3 E0），并回传原始 JPG 与机内不放大/放大回看屏幕照。
