# zf-vr-guide v1.0 移植报告（2027-01-02）

> 路径说明：文中 `dist/...`、`doc/...`、`source/...` 均相对本仓库根目录（`A:\FENESTRA\...` 为相机卡上路径）。

对象：Z6III C2.01 手持辅助原型（`Make-Z63-Great-Again/z6iii-handheld-guide``guide.wlm` / Fenestra `camera.stabilizer.guide` 服务，对应 PR [Z-Firmware-Analysis#12](https://github.com/Make-Z63-Great-Again/Z-Firmware-Analysis/pull/12) 所评估的调参原型）→ **Nikon Zf C3.01 Fenestra v1.0 native v4 插件 `zf-vr-guide`**。

**状态口径**：全部结论来自离线静态比对、主机测试与构建检查。**未在 Zf 真机上运行过任何钩子、补丁、防抖芯片写入或屏幕叠加**；真机验收项见 `RUNBOOK.md`。本插件不刷写 EG 闪存、不刷写防抖芯片闪存；改动的代码页由 Fenestra `camera.nor.redirect/v1` 运行时覆盖并在关闭/卸载时还原，芯片只写运行 RAM。

## 0. 原型是什么、PR 查到了什么

- 原型的三项能力：① 实时取景上画方框 + 圆点（方框表示距首张 640 照片像素的漂移预算，点表示估计漂移）；② 长曝光 / 像素位移期间保持屏幕不黑；③ 稳定像素位移：曝光期间把防抖芯片运行参数里的回中三项清零（K→0）、清中心标志 `0xAF0`，并把 Sport/像素位移曝光命令当作 Normal 下发、补 `0x0F0F` 步长字。
- PR #12 在主机双向回放 Z6III C2.01 EG+RX 后给出的关键结论（本插件照搬其参数但**不**把它宣传成已证实的提升）：
  - 只清保持参数（`guide_params`）：Normal 的 K 31→0；窄行程下目标正峰 25→26；静态持续偏差终点从 85→626（**漂移恶化**）。
  - 只把 Sport 曝光改为 Normal（`guide_mode`）：输入增益不再衰减，正峰 25→80，但在窄行程上限停留 961/1007 拍，有**长时间触边**代价。
  - 两者叠加（`guide`）：正峰 80、结束 −12，上限停留 1007 拍。
  - 再加慢漂移参数（`guide_slow`）：窄行程结果同上；标称 5 秒固定偏差下终点 626→579（仍远差于原厂 0）。
  - PR 的实机验收清单仍为 **0/17**；不能由合成回放主张实机防抖提升。
- 因此本插件把三项影响拆成可分别开关的行：`Sport exposure as Normal`（默认 On，照搬原型）、`Slow drift filter`（默认 On，照搬原型但可单独关闭做 A/B）、`Steady pixel shift`（默认 Off）。

## 1. 地址再推导（Z6III C2.01 → Zf C3.01）

Zf 侧输入为官方 C3.01 EG（`EGZF301.BIN`，SHA-256 `0b536313…89f8`）与 Zf C3.01 EG 共享 Ghidra 导出（`Zf-C3.01-EG` 2026-11-01 run02）。Z6III 侧用完整 C2.00 EG（`Z6III-C2.00/EG.plaintext.bin`）与 PR 文档的 C2.01/C2.00 地址表（防抖服务段 C2.00 = C2.01 − 0x28）。

| 用途 | Z6III (C2.01 / C2.00) | Zf C3.01 | 证据等级与依据 |
|---|---|---|---|
| VR 命令入队（w0 cmd, w1 len, x2 data, x3 done） | `0x40e9eef0` / `0x40e9eec8` | `0x40e82d64` | **A**：反汇编指令序列/参数/队列槽布局/可见 bitmap 完全相同；Zf 槽基址 `0xa03ca0440`、计数 `0xa03ca0c40/44` |
| VR 报告处理（x0=152 B 应答记录） | `0x40e9dc04` / `0x40e9dbdc` | `0x40e81c44` | **A**：同为读取 `+0x14/16/18/1a/1c, +0x2c…, +0x44…` 的 3×5 s16 历史写入函数；被 `0x40e860d0` 操作 3 分支调用 |
| 长曝光黑屏/显示请求处理（x0=request） | `0x402dc1f4` | `0x402dcfc0` | **A**：伪代码逐分支对应（word0==0 空白→清/恢复输出限制；非零→显示） |
| 显示驱动停 planes（x0=unit,w1=mask） | `0x402b0928` | `0x402b2be0` | **A**：同样把 mask bit0/1/2 写 `+0x100/+0x2100/+0x3100=2`，bit12 写控制字后 delay |
| 显示驱动启 planes | `0x402b0814` | `0x402b2ab0` | **A**：同 bit 映射写 1，并带 `+0x1200/+0x1280` 与传入标志位 |
| 队列状态 4 拦截（两处 cmp） | `0x40e9f134` / `0x40e9f194` | `0x40e82fa0` / `0x40e83000` | **A**：两处原字均为 `0x71000b5f`（`cmp w26,#2`），改 `#3` 后 state 4 走 state 2/3 路径（Zf 伪代码 0x40e82f4c 对应） |
| 曝光包清步长分支 | `0x40ea1954` (C2.00 `0x40ea192c`) | `0x40e85aa4` | **A**：Zf D3 组包 case5 中 `FUN_40e8226c()==1` 时清零字节 `+8..+0xe`；原字 `0x54000121`→`0x14000009`（跳过清零） |
| 像素位移 D7 包标志字节（+4） | `0x40ea3558` (C2.00 `0x40ea3530`) | `0x40e8733c` | **A/B**：Zf worker 0x40e86944 case 10 构造 D7 数据（byte0=0x20，后续 0x14/0x1e00），由 packer case 0xa 写入包 +4；`mov w10,#0x20`→`mov w10,#0xa0` 设置 bit7 |
| 芯片运行内存读/写请求函数 | `0x40e9b990` (C2.00 `0x40e9b968`) | `0x40e7f8b0` | **A**：伪代码/地址表同样把 `F040→op5`、`F041→op6` 后调用 dispatcher；0x40e82f4c 伪代码确认 5/6 为服务命令 |
| VR 任务状态 / 队列计数 | `0xa03d51f78` / `0xa03d51f48,4c` | `0xa03ca0c70` / `0xa03ca0c40,44` | **A**：Zf dispatcher 0x40e82f4c 读 `DAT_a03ca0c70` 判 state 2/3/4；queue 计数在 0x40e82d64 硬编码 |
| 像素位移设置值 | Z63 item `0xa03f0ac50` | 经 Zf 设置 getter `0x410a1d54(0x06000600)` | **B**：getter 调用约定来自项目 EI 文档；DSID 同族（Z6III 文档 `0x06000600`）；**尚未在 Zf 真机确认返回值**，本插件只接受 0..64 并缓存 |
| 芯片参数块 | `0xB00`，轴 stride `0x180`，hold `0x12E+22`，drift `0x46+36`，centre `0xAF0+2`，ID `0xAF8+8` | 同左；Zf 默认块 ID 为 `20 22 10 07 45 4d 44 4d` | **A**：Zf 默认参数块 `conditional-default-parameters.bin` 在上述偏移与 Z63 默认块逐字段相同（hold 51/93/72/13、centre 0x100、drift 1400/100/100/−350/400）；Zf RX 代码也读 `0xaf1` |
| 屏幕/显示单元基址 | `0x15484000` | `0x15484000` | **A**（Zf 项目文档：unit1 照片平面）；但**禁止插件直接读写该设备块**（desqueeze 报告：QEMU 里插件读写设备块会致 guest 关机），故 v1 只比较对象 +8 的数值、不读寄存器 |

补充：Zf RE 证据显示此前已有 Zf D2/D3/采样等 RX 侧 C 还原，确认 Zf 与 Z63 的 NikonBVR 同族；但本插件不修改 RX 固件，只经 EG 原厂请求接口读写芯片运行 RAM。

离线复核映射：`EGZF301.BIN` 的 SOLID 镜像文件偏移 = VA − `0x40160000`（`0x40000000`–`0x40160000` 为启动头/loader）。上表 10 处 VA（9 个补丁入口 + 请求函数 16 字）按该映射在 `EGZF301.BIN` 逐字节命中，并与共享 Ghidra 导出（`query.py --assembly`）一致。插件提交 `camera.nor.redirect` 时用 `source_offset = VA − 0x40000000`、`original_pointer = VA`；Fenestra v1.0 的 `fxi_nor_original_matches()` 按端口几何（`original_pointer == mapped + (source_offset − offset)`）与原像 SHA-256 校验，QEMU 实测 9 span 全部通过真实 Port 校验并提交（见 §3）。

## 2. 实现方式（Fenestra v1.0 约束下的取舍）

- **代码修补**：Z63 原型用 Port 的 `z63.code.patch` 往固件空闲洞写 11 条 4 字节跳转。Zf Fenestra v1.0 没有该 Port 接口，改用公开的 **`camera.nor.redirect/v1` 动态 CODE 会话**：
  - 每个 hook 入口替换前 16 字节为 `ldr x16,#8; br x16; .quad <gate>` 绝对跳板（模块加载地址不在 EG ±128 MiB 内，无法用 4 字节 `b` 直达）。
  - 所有 span 用 `BEGIN_BATCH → ADD_SPAN → FEED → VERIFY → COMMIT_BATCH` 一次原子提交；`original_sha256` 与 `replacement_sha256` 由插件内置 SHA-256 现场计算；提交前另外逐字核对入口原字与请求函数 16 字。
  - 关闭/卸载时 `RESTORE → CANCEL`；失败则 fail-closed 不启用任何改动。
- **跳板行为**：5 个 gate（`vrguide_gates.S`）保存 x0–x18/x29/x30/NZCV 后调 C 处理函数，恢复（含写入修改后的 x2/w1/x0）后重放被替换的原指令并跳回 entry+16；处理函数返回非 0 时 gate 短路并把返回值写入 x0（blank 短路返回 1，与原厂 `FUN_402dcfc0` 的 `return 1` 一致）；返回 0 时重放被替换指令并跳回 entry+16。stop/start 入口前 4 条是 `tbnz` 判别梯，gate 内改为等价的绝对目标判别；`vrg_stock_stop` 提供绕过 hook 的原函数调用给 begin 处理函数补做推迟的停 plane。**未验证项**：blank 短路跳过原厂在 `DAT_a02f84aa0 != 0` 时对 `FUN_402de3f8(1/0)`、`FUN_402d3f68(1/2,0)`、`DAT_a02f84a9c` 的更新（Z63 原型同样跳过）；Zf 这段是不同代码，影响未验证。
- **叠加层**：Z63 原型在每帧缓冲区直接画 YUV 4:2:2+alpha（依赖 Z63 显示单元寄存器布局）。Zf 改用 v1.0 自带 **`camera.display.scene/v1` 全局取景叠加**（`FX_SCENE_GLOBAL_PAGE`），每 50 ms 任务按最新 `dot_x/dot_y` 生成透明清屏+方框+中心十字+圆点 RECT，仅在最近 0.5 s 有报告时显示，菜单/无报告时自动隐藏。不读写显示设备寄存器。
- **芯片参数**：完全照搬 Z63 参数块布局与数值（hold 三字清零、centre 0x0100→0x0000、drift 五字 1150/60/86/−345/400）；每次读写经 `0x40e7f8b0`（0x30 字节请求：u16 id、+4 地址、+8 长度、+0x18 源指针/+0x20 目标指针），单次 ≤0x80 字节，写后回读校验。每次开启尝试读到完整 0xB00 块后先存到 `A:\\FENESTRA\\VRPARn.DAT`（n 0–99 不覆盖），随后校验：block ID、三轴 hold 片各三字（任一轴全 0 → `Stabiliser already changed`；出现 0/越界混合或越界值 → `Unexpected stabiliser hold words`）、centre 字（0x0100 或 0）、两轴 drift 五字（原厂或本插件值）；任一不符则拒绝写入并提示拔电池 5 秒。每 300 ms keeper 读轴 0 hold 片，若芯片重新载入自身默认则重写；遇到未知值停止写入并提示。
- **曝光命令改写**：enqueue hook 在 0x0b（40 B）命令上执行：记录 burst/长曝光状态；`w[2]==2` 且 Sport→Normal 开→复制 10 字改 `w[2]=1`，`w[7]==0` 时补最近一次非像素位移 Normal 步长字或 `0x0F0F`；像素位移帧（`w[2]==0`）仅在 `Steady pixel shift` 开且设置项缓存非零时改写。
- **长曝光保屏**：blank 处理函数在最近 1 s 有曝光命令时直接应答请求（置结果字节 + 调回调）并短路原函数；随后显示驱动停 plane 时清掉 mask bit0–2 并记录，start 入口先补调原停 plane 再继续。**未直接读显示寄存器**。
- **未移植项**：像素位移连拍期间的 monitor-off/on 保屏（Z63 的 `c_foff/c_fon/c_seta/c_start` 与事件标志 `0xa02fa2d0c` 机制）。Zf 的显示器消息处理结构不同（0x402db300 合并了 off/on 且使用事件对象 `a02f82954`），在未做静态/模拟闭环前不植入，以免半改状态导致黑屏或卡死。因此 **Steady pixel shift 打开时防抖保持/命令改写会生效，但像素位移连拍的屏幕可能仍会灭屏**；长曝光的保屏已实现但同样未上机。

## 3. 主机验证与构建检查

- `tools/host_test.c`（`python source/zf-vr-guide/tools/run_host_tests.py --output <test-out-dir>`）：30 项断言全过——SHA-256 空/abc 向量、芯片 ID/hold 片校验与清零、drift/centre 校验与设置、运动累积与 dot 夹限、场景命令生成、记录序列化。
- 构建：`dist/zf-vr-guide/zf-vr-guide.wlm`，**24,196 B**，SHA-256 `6914d6de2f51dbb5816d2163d426cd5357a613c7aa8a09c65fe8ffb6e1a91c3a`；`module.json`：id `zf-vr-guide`、target `zf-c301`、entry_abi 2、resident、optional 0、simd false、4 段/5 重定位、image 112,104 B。
- 离线静态检查（`tools/verify_offline.py` → `source/zf-vr-guide/evidence/offline-verification.json`）：PASS；模块反汇编无 FP/SIMD 指令与 v 寄存器、无未定义符号、5 个 gate 与 5 个 C 处理器符号齐全、12 个关键地址常量存在。
- **QEMU 冒烟（2027-01-02，最终构建 6914d6de…，`GUIDE.CFG=1111`，运行 90 s，`source/zf-vr-guide/evidence/qemu-summary.json` + `source/zf-vr-guide/evidence/qemu-state-extract.json`）**：
  - rc=0，`manifest.status=executed_not_gui_qualified`，无 panic/异常；`camera_operations=0`，`network_uploads=0`。
  - 模块加载于 `heap2m`（`0xa17200000`）偏移 `0x8c000`（以 `k_target_sha256` 出现位置核对，符号取自 `module.elf`）；状态：`g_nor_ready=1`、`g_scene_ready=1`、`g_cfg_loaded=1`、`g_cfg_ps=1`、`g_cfg_sport=1`、`g_cfg_slow=1`、`g_active=0`、`g_patches_on=0`、`g_nor_session=0`、`g_have_orig=0`、`g_cfg_on=0`、`g_vr_answers=0`、`g_vr_status=0xffffffff`、`g_msg="Stabiliser not ready - try again"`。
  - 过程判定：该 `g_msg` 只能由 `guide_apply_on → chip_hold_apply → chip_read_block → vr_req(-31)` 写入；因此此前 `preimages_ok(7+2)` 与 `apply_patch_set(9 spans)` 均返回成功（否则会是 `Firmware differs...`/`Code patch failed`），9 span 的 `camera.nor.redirect/v1` 原子批（ADD_SPAN/FEED/VERIFY/COMMIT）通过了真实 Port 的几何与原像 SHA-256 校验。随后 QEMU 无 VR 任务，`0x40e7f8b0` 持续返回 0（1 s 重试后 `-31`）→ 失败分支调用 `restore_patch_set()`；最终 `g_msg` 仍是 `-31` 文本而非 `Code restore failed - restart camera`，且 `g_nor_session=0`，说明 `restore_patch_set()` 返回 0（`FX_NOR_REDIRECT_RESTORE` 返回 `FX_OK`）、`g_cfg_on` 回 0（本轮修复的行为）。
  - 物理内存快照（QMP `pmemsave`，运行结束时取）：p0enq/p1smp/p2blank/p3stop/p4begin/p5acca/p6accb/p7psl/p8psf 九个站点全部等于 stock 原字，`reqfn` 64 B 全等于原 16 字（逐字节见 `source/zf-vr-guide/evidence/qemu-summary.json` 的 `patch_site_snapshots`）。**注意**：`pmemsave` 读的是 guest 物理内存，而 `FX_NOR_REDIRECT_CODE` 的 XIP span 由 Fenestra 通过 MMU 4 KiB shadow page 覆盖（本次 `image-in-dram=off`），补丁字节在 shadow 页而非底层物理窗口；因此“物理快照等于 stock”只证明**底层物理镜像未被改写**，**不能单独证明 overlay 已还原**。还原由上一段的返回码链证明（`g_msg` 非 `Code restore failed...` 且 `g_nor_session=0`）。
  - UI 文本（heap 拷贝）：`VR Guide v1.0` / `Guide (box+dot+VR hold): Off` / `Steady pixel shift: On` / `Sport exposure as Normal: On` / `Slow drift filter: On` / `Save last burst record` / `Stabiliser not ready - try again`（Status 文本）。
  - **QEMU 证不到**：钩子本体执行（需 VR 报告流/曝光命令/黑屏请求，QEMU 无 VR 任务模型）、芯片读写成功路径、芯片参数写入/回读、回调成功码、scene 叠加实际绘制、长曝光/像素位移保屏，以及 shadow 页映射解除的直接虚拟地址观测（只能由返回码判定）；均须真机验收。

## 4. 已知缺口与风险（交付时必须原样告知用户）

1. **全部真机行为未验证**：钩子、动态 NOR 补丁、芯片参数写入/还原、scene 叠加、保屏均未在 Zf 真机上执行过。
2. **PR #12 的负面结论**：保持参数 + Sport→Normal 会使传感器在行程上限停留更久（合成回放 1007 拍 vs 原厂 0）；慢漂移参数在持续固定偏差下残留更大（576 vs 0）；本插件按原型默认启用二者，并提供开关供 A/B；不要把它当作“已提升防抖级数”。
3. **像素位移保屏未移植**：见 §2；像素位移连拍时屏幕可能黑掉（Steady pixel shift 的芯片保持仍生效）。
4. **点标定继承 Z6III**（120 mm、1/125 s 标定：GK_X=2876、GK_Y=2118、GK_DIV=225e6、10 px/点、框 ±64 点=±640 照片像素）；Zf 焦距/传感器/报告速率不同，点的比例与框含义未经校准（“未知”）。
5. **像素位移设置读取**：`0x410a1d54(0x06000600)` 的返回值范围与是否需 GUI 上下文未在真机确认；若读取失败缓存保持旧值 0，则像素位移帧不会被改写（Sport→Normal 与回中保持仍工作）。状态行可观察 `w` 计数是否增长。
6. **回调成功码与超时**：按 Z63 与 Zf service8 模型假定 `w0=0x04290023`、`result[0]==0` 为成功；op 5/6 的实际回调载荷未单独在 Zf 验证。请求被拒（`-31`）在 1 s 内每 10 ms 重试；入队后 2 s 无回调（`-32`）或已有未决请求（`-34`）时**不释放请求槽**（避免迟到回调误完成下一个请求），Status 提示重启相机，此后插件不再发新请求；不符时回滚并保持关闭。
7. **`RESTORE`/`CANCEL` 会话重入**：PS 开关切换会先恢复再重提交动态补丁；若设备旁有其它插件同时改同一页/段，Fenestra 会以 `FX_BUSY`/完整性失败拒绝（fail-closed）。
8. **协议假设**：`F040/F041` 单次 0x80 字节上限、0x30 字节结构布局来自 Zf worker 0x40e86944 伪代码与 Z63 真机历史；Zf 上读写 22/36/128 字节的实机回执未取。
9. **blank 短路跳过原厂显示限幅分支**：见 §2 未验证项（`DAT_a02f84aa0 != 0` 的 `FUN_402de3f8`/`FUN_402d3f68`/`DAT_a02f84a9c` 更新未执行）。
