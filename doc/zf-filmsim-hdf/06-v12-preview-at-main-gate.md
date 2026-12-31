# 06 — v12 预览改在主图门即从主图缩放 + 预览门快照/补齐（2027-01-01）

> 插件：`zf-filmsim-hdf`；触发：v11 真机读数 `pv0 E63`、缩略图完全没有颗粒效果；样张 `DSC_2315.JPG（用户回传样张）`（15,994,170 B，SHA-256 `efa0beff0df975fedcd8cd76c9860a572e447de0e01fb0088d3a146a2306c6a5`）。  
> 交付件：`dist/zf-filmsim-hdf/zf-filmsim-hdf.wlm`  
> 当前卡文件：`zf-filmsim-hdf.wlm`（186,316 B，SHA-256 `bc7741ca41f60a07a7bdf8019a18038060e456ae04531ffbecc1684d876e070c`）  
> 状态：**2027-01-01 真机确认可用（用户回报“实测没有问题”）**；已知限制：拍后需额外处理时间（期间无法打开图库）、快连拍可能漏处理部分图像（隔若干张才应用效果），见 §6。v11 上机失败已作废（`zf-filmhdf-v11-20270101-superseded`）。  
> 收据：`../../source/zf-filmsim-hdf/evidence/hardware-test-v12-20270101.json`、`../../source/zf-filmsim-hdf/evidence/hardware-test-v11-20270101.json`、`../../source/zf-filmsim-hdf/evidence/offline-verification.json`

## 1. v11 上机事实与样张（事实 / 推断 / 未知）

**事实（用户回报）**：v11 `zf-filmsim-hdf.wlm` 上机后 Diagnostics 显示 `pv0 E63`，缩略图完全没有颗粒效果。v11 的错误码 63=`PV_REASON_MAIN_SOURCE`，表示 `process_preview_bundle` 的主图来源校验未通过，代码在写任何预览字节前返回，stock 原样编码三张预览。

**事实（DSC_2315.JPG 文件分析；脚本为本地临时分析脚本，未随仓库分发）**：
- 主图 6048×4032，ISO 250、1/50s f/2.0，DQT min1–max3，文件 15.99 MB；1:1 与整图查看均可见强 HDF+颗粒，高频残差 `hp_rms_mid=7.973`。
- 嵌入预览：MPF[1] 640×424（`hp_rms_mid=1.109`）、MPF[2] 1620×1080（`0.613`）均平滑无颗粒；对主图下采样的全局 RMSE 为 4.38% / 6.44%（旧 IFD1 指标 4.92%）。与“主图已处理、预览保持 stock 未写”一致。

**推断（来自 EG 反编译，未运行期证实）**：主图动作 `40e734c4`（其包装门 `0x40e73990/0x40e739b4` 即主图门）末尾有一段：
```c
if (frame[0x608] != 0 && frame[0x600] != 0 && mode[0x13f] == 0) {
    FUN_410124fc();
    frame[0x600] = 0;   /* 释放主图对象并清槽 */
}
```
v11 在预览门**重新读取** `frame+0x600→+0x30` 并要求它仍等于主图处理快照；若 stock 主图动作已把该槽清 0（或对象被复用），v11 必然 E63，即使主图已正确完成 HDF+Grain。另一可能是预览门在主图门之前执行（`g_main_done_valid==0`）。v11 无法区分这两者，因为两者都落到同一个 63。

**未知**：v11 的 In/M/App 读数和 DSC_2315 的确切 HDF/Grain 设置未回报；主图/预览门的运行期先后顺序未直接观测。

## 2. v12 设计（主图门即做预览，三重路径 + 细分错误码）

1. **主图门即生成预览（主路径）**：主图 `process_image` 成功后（此时 `frame+0x600` 与主图双平面必然存活、且尚未调用原主图动作），立刻用同一套 v8 校验验证 `S+0x20/+0x48/+0x70` 三预览描述符，并用 `filmhdf_resample_nv16` 把处理后的主图面积平均缩小写入三预览缓冲 + 清 cache；随后记录 v8 重复守卫并把 `PV=3, E=0` 写入 Diagnostics。这样不再依赖“预览门时主图缓冲还在”。
2. **预览门（正常情况）**：`validate_preview_bundle` 校验后，`pv_guard_is_duplicate` 命中（S 指针+六 dma+设置签名+4×4 采样指纹与主图门写入一致）→ 直接返回，保留 `PV3 E0`，原预览动作编码已写好的缓冲。
3. **预览门快照回退**：若守卫未命中（例如主图门时 S 尚未就绪），校验已存主图快照（描述符字段逐项相等、spans、CPU alias 可读映射、8×8 Y/C 采样指纹）通过后，从该快照重新缩放写入三预览并记录守卫/统计。
4. **预览门补做（预览先于主图时）**：若快照缺失/过期，且 `frame+0x600` 可读、`job+0x18==0`（主图动作尚未提交），则在预览门调用一次 `process_image` 处理主图并写预览；之后主图门用“描述符字段 + 指纹与快照相等”识别已处理，**跳过重复处理**（不重复套用 HDF/Grain）。
5. **错误码细分**（替换 v11 的单一 63）：
   - `63`：无主图快照，且当前 `frame+0x600→+0x30` 主图不可用/被拒，无法取得主图源；
   - `64`：主图快照存在但字段/spans/CPU alias 映射校验失败（内部不一致）；
   - `65`：主图快照指纹不匹配（主图缓冲在预览前已被改写/复用），且无法安全重取；
   - `66`：预览门补做路径里 `process_image` 未成功，或主图门先前已尝试该描述符且缓冲已改动而拒绝补做（防重复套用 HDF/Grain）。
6. **诊断语义修正（`g_pv_prepped`）**：主图门写三预览成功后置 `g_pv_prepped=1`。预览门任何失败路径经 `pv_gate_fail()`：若 `prepped` 为真则**保留 PV=3、只更新 E 码**（`preview_fail_after_prep`），不再把 PV 清零；否则（主图门未写）才 `preview_fail()` 置 PV=0。于是 `PV3 E0`=正常；`PV3 E≠0`=主图门已写三预览但预览门复核/刷新失败；`PV0 E≠0`=确实一字节未写（回退 stock）。
7. **防重复套用守卫（`g_main_attempt_*`）**：主图门在调用 `process_image` 前记录本次描述符与处理前 8×8 指纹；若处理失败（可能已部分写入）且 stock 未把 `job+0x18` 置 1，预览门补做路径会比较当前描述符字段与处理前指纹：字段相同但缓冲已变→拒绝补做并报 E66（若报不出则按原快照状态），避免对已部分处理的像素再次套用 HDF/Grain。
8. 其余 v8 校验与休眠语义保持：描述符/平面/重叠 E11–E62、休眠（HDF 与 Grain 均 Off）E100；主图门尚未写预览时校验失败不写任何预览字节。主图 HDF+Grain 算法/强度未改。

## 3. 离线验证

- 构建：`build_plugin.py --fenestra-src … --output <build dir> --overwrite` → `zf-filmsim-hdf.wlm` 186,316 B，SHA-256 `bc7741ca41f60a07a7bdf8019a18038060e456ae04531ffbecc1684d876e070c`。
- `validate_package` PASS（image 286,744 B、4 段、7 重定位、entry_abi=2）；标量段零 FP/向量指令；NEON 起点 `0x18a9c`；`civac`=0；未定义符号 0；module id/file = `zf-filmsim-hdf` / `zf-filmsim-hdf.wlm`。
- 主机测试：`../../source/zf-filmsim-hdf/evidence/host-tests.txt`（含 NV16 面积平均缩放 / 160×106@y7 letterbox 单元测试）`ALL HOST TESTS PASSED`。新增门状态机不在主机测试范围内（需真机验证）。

## 4. 真机复测步骤与判读（2027-01-01 已按此实测通过，见 §6）

按 [RUNBOOK.md](RUNBOOK.md)：
1. 移出旧 `A:\FENESTRA\filmhdf.wlm`，用 v12 `zf-filmsim-hdf.wlm` 覆盖旧 v11 同名文件（186,316 B，SHA-256 `bc7741ca…070c`），确认只有一份。
2. Enable On、HDF 非 Off 或 Grain 开启（记下 level/style/intensity/size/blur）；拍 2–3 张 FX L 6048×4032 JPEG。
3. 期望读数：HDF 或 Grain 生效时 `App` 每张 +1，`PV3 E0`；若见 `PV3 E≠0` 表示主图门已写三预览但预览门复核失败，若见 `PV0` 表示未写任何预览字节——两种情况都请原样回报 `E`（63/64/65/66 指向 §2.5）与完整 Diagnostics 行、屏幕照和原始 JPG。
4. 期望文件：主图仍为 HDF+Grain；MPF1/MPF2/IFD1 为处理后主图的下采样，颗粒密度/对比随主图缩放后一致（不再出现预览平滑无颗粒或颗粒比主图粗）。性能：主图门同步面积平均三预览，单张处理时间可能上升，若快门延迟异常请回填。

## 5. 边界

- 主图门时 S 三描述符是否已就绪：推断“预览像素缩放早于主图门”（依据 v6 只处理主图时预览未继承 HDF），未直接运行期观测；若推断不成立，v12 会走预览门快照/补做路径，两条都失败才报 E63–E66。
- 160×120 缩略图专用布局（160×106@y7 + 中性条）适用于 FX L 实测路径；其它尺寸/画幅按整幅缩放处理，未上机。
- 预览 NV16 格式为描述符 ABI 推断；v8 真机 FX L 路径已验证该格式能生成正确 JPEG。
- 面积平均约 146M 字节标量读取，耗时待真机回填。

## 6. 真机确认（2027-01-01）

**事实（用户回报）**：v12 `zf-filmsim-hdf.wlm`（186,316 B，SHA-256 `bc7741ca…070c`）实测**没有问题**（预览与主图颗粒/观感一致）；用户批准推送到 `ZacharyHu0/Zf-Fenestra-plugins`。用户回报的 Diagnostics 行为 `in80 m20 app7 pv3 e0 ne…`（屏幕末尾截断）；按 v6/v8 每次快门 M=2 折算约 10 次快门、App=7 处理、PV3 E0（末次预览 bundle 成功），与“快连拍隔若干张应用一次”一致（推断）。未回传样张 JPG、HDF/Grain 设置与逐帧计数。

**已知限制（用户原文）**：
- 拍摄后需要额外时间处理图像，处理期间无法打开图库。
- 连拍速度较快时可能漏处理部分图像，导致隔若干张才被应用效果的情况。

**机制推断（未插桩证实）**：主图门在 `process_image` 成功后同步做三次面积平均缩放（约 146M 字节标量读取）并写三预览/清 cache，延长了单张处理时间，期间图库/回看可能被阻塞；快连拍时 `g_busy`、每快门单个 `g_pv_pending` 令牌及快照覆盖等路径可能使部分快门跳过处理（保持 stock），下一张再恢复，因而呈隔若干张应用效果。

**收据**：`../../source/zf-filmsim-hdf/evidence/hardware-test-v12-20270101.json`。当前卡文件 SHA-256 未变：`bc7741ca41f60a07a7bdf8019a18038060e456ae04531ffbecc1684d876e070c`。
