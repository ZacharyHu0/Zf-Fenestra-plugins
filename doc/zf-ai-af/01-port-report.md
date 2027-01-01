# 01 — z8-extended ai-af → Fenestra v1.0（Zf C3.01）适配报告

> 日期：2027-01-01  
> 当前交付件：`dist/zf-ai-af/zf-ai-af.wlm`（**v12**，117,411 B，SHA-256 `4433a2707dd2e6fd2c5892d1cf0764612a890a6d86df12cb28e1dd2b3aab2165`）  
> 目标：Fenestra tag `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`）/ Nikon Zf C3.01（module identity `6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08`）  
> 上游：YCX81/z8-extended `modules/ai-af`（commit `6cd9846e854aca7760653dfca06279d20bd9af1d`，GPL-3.0-only）  
> 状态：**离线/宿主/QEMU 验证 + 2027-01-01 用户真机回报确认**；未验证项与证据边界见 §4–§5。

## 0. 结论摘要

v12 是在 v11 基础上按用户要求**移除 Wave 2 AI Eye 与 Core 2 HD Sub-NPU** 的 Zf C3.01 移植版：

1. UI 删除 **Wave 2 AI Eye**、**Core 2 HD Sub-NPU** 两行、根行 C2 与 Status 的 W2；页面为**根行 + 10 行**（8 可操作/开关 + 2 只读）。
2. 删除 Wave 2 运行期：`zf_bus.c/.h`、`core.services` 端点 `zf.ai-af.wave2`、32 B 眼框消息校验/写 mailbox、`zf_bridge` Wave2 API/诊断字段；diag 升为 **version 5**（43 字段）。ELF 内无 `zf.ai-af.wave2` 字符串与 Wave2/Core2 禁止符号。
3. 不再编译 Core 2 HD 功能栈（Core2 HD、M1 U384 Auto HD 480、Auto HD decoder、HD crop + NEON、FaceNP Core2 runtime + NEON、AI 热加载、Route B loader、All-in-One probe）；不再编入任何 SIMD wrapper，`optional=0`，全部为标量代码。
4. 保留：SubjectPolicy v2 commit 钩子、Hook B1、默认关闭且会话级的 **L4 AF Writeback**、Occlusion Coast 输入（CV 陀螺、L4 对焦锁存、手动让权、SubjectDb 指针）、37×25 PDAF 深度网格，以及编译保留的 CVT1 / face geometry / IPU snapshot probe 便携单元。
5. 兼容旧 64 B `ZAF1` v1 配置：`wave2_on` / `c2_hd_mode` 字段继续被校验接受，但运行期忽略、新保存归零；`follow_subject` 语义未改；`b1_feat_mask` 始终剔除 `Z8_B1_FEAT_WAVE2_MBOX`。
6. 2027-01-01 用户真机回报：L4 Off 路径 `Hooks OK SP+B1` / `P 705 B1 429`（P/B1 增长）；单变量开 L4 后 `Hooks OK SP+B1+L4` / `P 4336 B1 2351 L4 188`（均增长）；同场景 Off vs On 遮挡/摇镜/短暂丢失稳定性明显提高；重启后回 `Hooks OK SP+B1`、页面无 Wave2/Core2 两行。

## 1. 上游溯源与源码边界

| 项 | 值 / 证据 |
| --- | --- |
| 上游仓库与提交 | [YCX81/z8-extended](https://github.com/YCX81/z8-extended) `6cd9846e854aca7760653dfca06279d20bd9af1d`，`modules/ai-af`，GPL-3.0-only |
| 宿主基线 | Fenestra tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e` |
| vendored 上游文件 | 45 个（15 个 C 源 + 30 个头文件），位于 `src/z8core/` 与 `src/core/include/`；`vendor_upstream.py --check` PASS（`evidence/vendor-check.txt`、[`evidence/upstream-provenance.json`](../../source/zf-ai-af/evidence/upstream-provenance.json)） |
| 插件自有源码 | `fenestra_native.c`、`aiaf_core.c/.h`、`aiaf_core_link.c`、`aiaf_compat.c`、`aiaf_port_config.h`、`zf_bridge.c/.h`、`zf_mmu_shadow.c`、`zf_commit_trampoline.S`、`zf_l4_trampoline.S`、`units/scalar_*.c`（5 个保留 wrapper）、`compat/string.h` |
| Fenestra SDK | **未随仓库分发**。`src/` 不含 `fenestra.h` / `fenestra_native_sdk.h` / `fenestra_platform.h` / `fenestra_sdk.h` / `fenestra_mmu_context.h`；构建时通过 `--fenestra-src` 指向用户本地 Fenestra v1.0.0-zf-c301 源码树 |
| 公开源码快照 | LF 归一化后共 62 个 `src/` 文件；已从该快照重建，产物与 `dist/zf-ai-af/zf-ai-af.wlm` 逐字节一致（[`evidence/public-rebuild-check.json`](../../source/zf-ai-af/evidence/public-rebuild-check.json)） |
| 构建收据 | 本地原始收据 SHA-256 `292bd0ffa3aeb65927a963d0c79ebd921f8bba19eb0e4a2a67a6f1c8da0e773e`；公开版 `evidence/build_receipt.json` 为**路径归一化副本**（删去本机绝对路径、按 LF 快照重算源码哈希），在 `public_copy` 字段说明来源与原始哈希 |

**vendored 与编译边界**：v12 保留 45 个 vendored 上游文件的逐字节 provenance（vendor 检查 PASS），但其中为已放弃功能准备的 10 个 wrapper 不再编译；仅 5 个 portable wrapper（SubjectPolicy v2、Hook B1/L4、CVT1、face geometry v2、IPU snapshot probe）与插件自有桥接源码参与构建。

## 2. v12 相对 v11 的删除范围

### 2.1 UI 与菜单动作

- 删除 `AIAF_ACT_WAVE2`、`AIAF_ACT_C2` 及 UI 动作处理；删除 `CTL_WAVE2`、`CTL_C2` 与对应标签/循环辅助函数。
- 根行由 `Master | 预设 | C2 … | hooks` 改为 `Master | 预设 | hooks`；Status 由 `P n B1 n W2 n [L4 n]` 改为 `P n B1 n [L4 n]`。
- 页面保留根行 + 10 行：AI AF Enhancement、Scene Preset、AF Style、Anti-Decoy Lock、Occlusion Coast、Part Stability、AF Depth Shrink、L4 AF Writeback、Status、Firmware bridge。
- 预设锁定行由 5 行减为 4 行：Anti-Decoy Lock / Occlusion Coast / Part Stability / AF Depth Shrink（非 Custom 时只读）；AF Style 与 L4 AF Writeback 始终可编辑。

### 2.2 Wave 2 运行时

- 删除 `src/zf_bus.c`、`src/zf_bus.h`；删除 `fenestra_native.c` 中对 `zf_bus_begin` / `zf_bus_step` 的调用与 include。
- 删除 `zf_bridge.h/.c` 中 `ZF_WAVE2_*` 消息结构/宏、`zf_bridge_wave2_accept` / `rx_count` / `hits` / `note_wave2_bus`、`g_wave2_*` 状态与 diag 的 5 个 Wave2 字段。
- 诊断块版本升为 **5**（43 字段；v11 的 v4 为 48 字段）；QEMU 解析器已同步到 v5。
- `zf_bridge_apply_cfg` 与 `aiaf_effective_b1` / `aiaf_preset_params` / `aiaf_set_preset` / `aiaf_set_style` / `aiaf_apply_action` 全部清除 `Z8_B1_FEAT_WAVE2_MBOX` 位。
- 离线检查增加 `forbidden_wave2_core2_symbols_absent`、`no_wave2_endpoint_string`、`optional==0`：v12 ELF 中无 `zf_bridge_wave2_accept` / `zf_bus_step` / `z8_fc2z_b1_apply` / `z8_c2_hd` 栈符号，无 `zf.ai-af.wave2` 字符串。

### 2.3 Core 2 HD 编译单元

从 `tools/build_plugin.py` 的构建列表移除，并删除对应 plugin-owned wrapper：

- `scalar_c2_hd.c`（Core 2 HD）
- `scalar_m1_u384_arm64.c`（M1 U384 Auto HD 480）
- `scalar_auto_hd_decode.c`（Auto HD decoder）
- `scalar_hd_crop.c` + `simd_hd_crop_neon.c`（Core 2 AF HD cropper 标量/NEON）
- `scalar_facenp_runtime.c` + `simd_facenp_neon.c`（Core 2 Slot35 FaceNP runtime 标量/NEON）
- `scalar_ai_async_loader.c`（AI 模型热加载）
- `scalar_route_b_loader.c`（Route B Core 2 Slot29 加载）
- `scalar_allinone_probe.c`（All-in-One / AI Hub 探针）

保留的 5 个 portable wrapper：

- `scalar_subject_policy_v2.c` — SubjectPolicy v2
- `scalar_hook_b1_af_roi.c` — Hook B1 / L4
- `scalar_cv_thresh.c` — CVT1 阈值
- `scalar_face_geom_v2.c` — face geometry / gallery（不含 Core2 槽位/模型加载）
- `scalar_ipu_oneshot_snap.c` — IPU snapshot 探针（依赖 CRC 兼容垫片）

其他调整：

- `aiaf_core_link.c` 清理被删单元的 extern/链接锚。
- `aiaf_compat.c` 保留 bird-af 空桩（`z8_bird_af_*` 返回 0，语义与上游 stub 一致），并新增 `z8_ai_crc32_buf() -> aiaf_crc32()` 供保留的 face geometry / IPU snapshot 单元使用。
- 不再有 SIMD wrapper；`optional` capability 从 `0x400000` 改为 `0`；离线检查要求全模块零 FP/向量指令。
- 被放弃功能的 vendored 源文件（`z8_c2_hd.c`、`z8_m1_u384_arm64.c`、`z8_auto_hd_decode.c`、`z8_hd_crop.c`、`z8_facenp_runtime.c` 等）仍在 `src/z8core` 中且逐字节未改，但**不参与 v12 编译**。

### 2.4 配置兼容

- 64 B `ExtAfOptCfg`（`AFOPT0/1.CFG`，magic `ZAF1`，version 1，双槽 seq + CRC32）布局冻结不变。
- 结构内 `wave2_on` (+0x12)、`c2_hd_mode` (+0x1D)、`follow_subject` (+0x1C) 字段保留以兼容旧文件：
  - `aiaf_cfg_valid` 仍接受旧 `wave2_on <= 1`、`c2_hd_mode < COUNT`；
  - `aiaf_cfg_default` / `aiaf_cfg_finalize` 将 `wave2_on=0`、`c2_hd_mode=Z8_AF_C2_OFF`，并清 `WAVE2_MBOX`；
  - `follow_subject` 保持原逻辑（本 UI 未暴露，恒 0）；
  - UI 不再提供修改 Wave2/Core2 字段的入口；旧值运行期忽略，下次保存自动归一。
- L4 AF Writeback 为会话级 UI 开关，不写入 `reserved` 或配置字段；重启模块回到 Off。

## 3. 运行时架构与钩子

### 3.1 SubjectPolicy commit 钩子（RAM 影子页）

- 目标：Zf C3.01 的 `commitSubjectSelection` 对应函数 `FUN_40fbe668`（`0x40FBE668`），入口 4 条 prologue 指令可重定位；本插件影子映射 ROM 页 `0x40FBE000` 到模块内 RAM 副本，在偏移 `0x668` 写入 16 B 绝对跳转 stub（`movz/movk x16` + `br x16`）到 `zf_commit_gate`，由 gate 调 `zf_bridge_commit(ctx)` 执行 SubjectPolicy v2，再重放被替换的 4 条 prologue 并返回 `0x40FBE678`。
- 预像校验：先验证 stock 页 prologue 的 4 个指令字；不匹配则失败，不安装。
- 启用条件：`master_on && installed && pol_feat_mask != 0`；否则 policy 旁路，但钩子仍安装、计数仍增长。

### 3.2 Hook B1（AF targets 包）

- 目标：FUN_410b7910 用 FUN_410c3034 打包 `0x1D28` B AF targets 数据包，经 RAM 函数指针槽 `0x0A04A06D50`（stock 值 `0x40FF79EC`）以消息 `0x04140002` 派发。
- 插件用 CAS 将槽替换为 `zf_ss_msg_gate`，运行 `z8_hook_b1_on_af_packet(payload)` 后再链回 stock；包体布局按上游 `z8_af_subject_packet_t`。
- 已接入的只读/环境输入：
  - SS AF-area 字段：`0x0A04A06CF8` 上的 mode (+0x1B44)、Q12 rect (+0x1BC0)、grid x/y (+0x8830)；
  - Zf 37×25 PDAF 深度环：`0x0A04A175A8` 基址、10 槽环（每槽 stride `0x1D34`）、槽选择索引 `0x1391C`；写者在填写前先递增索引，故 resolver 取上一个完成槽 `(idx+8)%10`；
  - Occlusion Coast 输入：CV 陀螺状态（`0x0A03CDD928` 对象内）、L4 对焦锁存（`0x0A0392C790`）、手动让权/原因/切换命令/frame rect，以及 SubjectDb 指针全局 `0x0A03CDCE98`；
  - 手动让权租约 `ZF_MANUAL_LATCH_LEASE_US = 6,000,000`（6 s）。
- B1 一处细节修正（自 v10 延续）：SS 槽发布使用单次 CAS；`g_b1_state` 中 feature mask 始终清 `WAVE2_MBOX`。

### 3.3 可选 L4 AF Writeback（默认 OFF，会话级）

- 第二张影子页：页 `0x40E00000`，hook 位置 `0x40E00D2C`（在 L4 copy 函数 `FUN_40e00cc0` 内，Z8 `0x40DFF928` 对应）。预像校验 `0x40E00D24..0x40E00D3C` 七个指令字；gate 重放原厂 4 条指令（`mov w2,#0x54` / `mov x0,x22` / `mov x1,x20` / `bl memcpy`）后调用 `z8_l4_post_copy_sync()`，返回 `0x40E00D3C`。
- 页面 `L4 AF Writeback` 行：默认 Off；On 时请求安装，只尝试一次；失败后 fail-closed，不再重试；关闭即停止写回并清 mailbox。
- **L4 网格矩形未知**：v10 曾怀疑 `0x0A03929D38` 是 `u16[4]` 网格矩形，后经字节级复核撤回（实为 `0x0A03929D34/38/3C/40` 四个 int8 字段，用 `ldrsb`/clamp 读取；见 [`evidence/l4-layout-recheck-v11.json`](../../source/zf-ai-af/evidence/l4-layout-recheck-v11.json)）。当前 `z8_af_b1_set_host_l4_buffers()` 的 grid 指针传 `NULL`，使用坐标失配 / DX 回退。
- `l4_sync_hits` 语义：在 `z8_l4_post_copy_sync()` 进入同步写回、实际更新 L4 记录（或 B1 veto 主记录）时递增；真机 `L4 188` 即此计数，不等同于每帧几何正确。
- 错误码：UI 显示内部负码的绝对值——`2` 预像不符、`3` 无页/页池耗尽、`4` MMU 映射或发布失败、`5` 安装后验证失败；失败时不启用 L4，Bridge 仍显示 `Hooks OK SP+B1`。

### 3.4 影子页 MMU 机制与失败策略（自 v11 延续）

- 16 页常驻影子页池，位于模块静态 RAM（4 KiB 对齐）；`g_zf_shadow_used` 从不清零，避免两次安装复用已映射到活动页表的页。
- 通过 Fenestra 提供的 Zf MMU walk/TLB flush 路径发布影子页叶子 PTE，每个更新周期使用 CAS 与 `TLBI VMALLE1IS`。**该发布是单次 CAS，不是严格 BBM**（残余风险，QEMU 不模拟 TLB）。
- commit 安装：预像校验 → 分配/构造影子页 → 映射/验证。**若已分配影子页后安装失败，则永久 fail-closed**（`zf_bridge_commit_failure_is_permanent`），防止后续重试导致页池泄漏或重复映射；仅分配前失败可重试。
- 所有钩子只改 RAM/影子页，**不写 NOR/NVM，不刷固件**，不进行 USB/PTP 交互。

## 4. 验证数据与证据

### 4.1 离线与宿主（事实）

| 项 | 结果 | 证据 |
| --- | --- | --- |
| 构建 | **117,411 B**，SHA-256 `4433a2707dd2e6fd2c5892d1cf0764612a890a6d86df12cb28e1dd2b3aab2165`；本地两次构建 v12/v12-repro 逐字节一致；公开 LF 源码快照重建同样逐字节一致 | [`evidence/public-rebuild-check.json`](../../source/zf-ai-af/evidence/public-rebuild-check.json)、[`evidence/reproducibility.json`](../../source/zf-ai-af/evidence/reproducibility.json)、[`evidence/build_receipt.json`](../../source/zf-ai-af/evidence/build_receipt.json) |
| 宿主机测试 | **518 断言，0 失败**（保留配置兼容、预设/锁定、B1、L4、手动让权、SubjectDb 指针、commit 重试判定；移除 Wave2/被删便携单元测试） | [`evidence/host-tests.txt`](../../source/zf-ai-af/evidence/host-tests.txt) |
| 离线扫描 | **13 项全 PASS**：包校验、无 W+X 段、无未定义符号、required symbols 齐全、禁止 Wave2/Core2 符号 0、无 `zf.ai-af.wave2` 字符串、无 FP/SIMD、system 指令仅在桥接/计时函数、commit/L4 gate 序列匹配、无 Z8 固定地址立即数、allocated section 扫描干净、预处理源码无 Z8 字面量 | [`evidence/offline-verification.json`](../../source/zf-ai-af/evidence/offline-verification.json) |
| 二进制摘要 | 28,401 指令 / 269 个带尺寸符号（176 个 text 符号）；4 段、36 个重定位、entry_abi=2、`optional=0`、resident；image 234,076 B | [`evidence/module.json`](../../source/zf-ai-af/evidence/module.json)、离线扫描 |
| vendor 检查 | **PASS**：45 个 vendored 文件（15 源 + 30 头）与上游 `6cd9846e854a` 逐字节一致 | [`evidence/vendor-check.txt`](../../source/zf-ai-af/evidence/vendor-check.txt)、[`evidence/upstream-provenance.json`](../../source/zf-ai-af/evidence/upstream-provenance.json) |
| 钩子定位 | commit 页/prologue、L4 拷贝七字、B1 槽与 Fenestra core hooks 不冲突；stock EG sha `0b536313…89f8`（应用前 79,144,341 B 哈希 `6891edd2…fe08`） | [`evidence/hook-localization.json`](../../source/zf-ai-af/evidence/hook-localization.json)、[`evidence/l4-layout-recheck-v11.json`](../../source/zf-ai-af/evidence/l4-layout-recheck-v11.json) |

### 4.2 QEMU 仿真（事实，不等同真机）

| 运行 | 产物 | 结果摘要 | 证据 |
| --- | --- | --- | --- |
| v12 生产默认关（240 s，仅卡上 `zf-ai-af.wlm`；另有旧格式 `AFOPT0.CFG` 兼容读取测试，无测试模块） | 交付构建 117,411 B / `4433a270…2165` | diag v5；installed=1/enabled=1；`b1_gate_calls=1689`、`depth_grid_b1_ok=1689`、`last_slot=2`；`policy_calls=0`；`b1_feature_mask=0x0000000f`、wave2_bit=0；`l4_requested=0 installed=0 active=0 last_error=-1`；`l4_gate_calls=0 hook_calls=0 sync_hits=0`；`subject_db_valid=1 manual_override_mirror=0`；serial exception=0/abort=0，qemu fault=0；L4 头快照 `frame_id=4359 pri_valid=0 sec_valid=0` | [`evidence/qemu-v12-prod-default-off/diag.json`](../../source/zf-ai-af/evidence/qemu-v12-prod-default-off/diag.json)、同目录 `README.md` |
| v12 test-on（240 s，测试构建仅 UI tick 50 强制 `zf_bridge_set_l4_writeback(1)`，无测试模块） | 测试构建 117,443 B / `927319c2f09031a5de022e5857524ad2c48c22dfed95f9aa12438b46e6586be3`（**不随仓库分发**） | diag v5；installed=1/enabled=1；`b1_gate_calls=1595`、`depth_grid_b1_ok=1595`、`last_slot=3`；`b1_feature_mask=0x0000000f`、wave2_bit=0；`l4_requested=1 installed=1 active=1 last_error=0`；`l4_gate_calls=890`、`hook_calls=890`、`sync_hits=0`；`subject_db_valid=1 manual_override_mirror=0`；serial exception=0/abort=0，qemu fault=0；L4 头快照 `frame_id=4377 pri_valid=1 sec_valid=1` | [`evidence/qemu-v12-teston-l4/diag.json`](../../source/zf-ai-af/evidence/qemu-v12-teston-l4/diag.json)、同目录 `README.md` |

**QEMU 边界**：生产默认关与 test-on 都证明钩子可安装、B1 gate 进入计数且无 fault；test-on 的 `l4_gate_calls == l4_hook_calls = 890` 证明 L4 gate 每次进入同步入口且不崩溃。但 QEMU 中 `policy_calls=0`、`l4_sync_hits=0`（没有满足帧号/标志条件的 B1 同步事件），所以 **QEMU 不证明 SubjectPolicy 判定、L4 写回几何语义或真机稳定性**。

### 4.3 真机历史与 v12 用户回报

历史（仅作背景，旧版本不随本仓库分发）：

- **v7（2027-01-01）**：首次真机钩子计数通过（Status `P 3399 B1 2163 W2 0`）。
- **v10（2027-01-01）**：`Hooks OK SP+B1`，`P 232 B1 155 W2 0`；锁定、二级选择页、取景计数正常。v10 仍含 Wave2 端点与 C2/Core2 入口。
- **v11**：加入默认关闭 L4 回写、第二影子页、commit 重试防泄漏；**未上机**。Wave2 跨 owner 测试与 Core2 取证保留为历史，v12 删除相关功能。

**v12 真机（2027-01-01，用户回报）**：

| 项 | 用户观察 |
| --- | --- |
| 默认路径（L4 Off） | 打开取景 3–5 秒，Bridge `Hooks OK SP+B1`；Status `P 705 B1 429`，P/B1 均增长 |
| 单变量 L4 On | Bridge `Hooks OK SP+B1+L4`；Status `P 4336 B1 2351 L4 188`，P/B1/L4 均增长 |
| 同场景 Off vs On | 遮挡/摇镜/短暂丢失时稳定性明显提高 |
| 重启后 | Bridge 回 `Hooks OK SP+B1`；页面无 Wave2/Core2 两行（L4 回 Off） |

原始语句、观察值与解释见 [`evidence/camera-test-20270101-v12.json`](../../source/zf-ai-af/evidence/camera-test-20270101-v12.json)。这是用户报告，不是代理相机测量。

### 4.4 证据边界（必须保留）

- **`L4 188` 的强度有限**：它只证明真机 L4 同步路径命中了 188 次（`l4_sync_hits` 递增），**不证明逐帧 AF 几何正确**，也不证明所有主体类型/对焦框大小都正确。L4 网格矩形未知（传 NULL 回退）使这一不确定性更大。
- **稳定性提高是单场景定性观察**：没有盲测、没有对照统计、没有量化指标；不能外推到其他场景、光照、镜头或长时间运行。
- **页面无两行来自用户确认**：没有页面截图收据；v12 UI 删除另有源码和离线符号级证据（无 Wave2/Core2 行/动作/端点字符串）。
- **QEMU 与宿主测试不等于真机行为**：QEMU 仅证明安装/进入同步/无 fault；宿主测试验证纯函数与状态机；静态离线验证证明包结构与指令扫描。
- **配置兼容仅在宿主测试与离线结构层验证**：旧 `wave2_on/c2_hd_mode` 值被接受并归一化；未做旧卡配置专属真机矩阵。

## 5. 已知限制、风险与未完成项

1. **L4 几何与长时稳定性未验证**：需要专门测试（多距离/主体/画幅/DX-FX/长时）才能下结论；当前只确认运行计数与单场景定性改善。
2. **L4 网格矩形未知**：v10 候选作废；当前 `NULL` + 坐标失配/DX 回退。若未来定位真实 Zf 网格矩形，可重新评估。
3. **影子页发布是单次 CAS，不是严格 BBM**；commit 影子页路径栈约 3.3 KiB；16 页影子池不复位。真机目前未观察到故障，但风险未消除。
4. **未接入/未验证**：L5 eye mailbox、`photo_af_area_mode` SettingDB、CVT1 真机等价点；CVT1、face geometry、IPU snapshot probe 仅编译/宿主测试，未独立真机验证。
5. **已放弃功能不可在 v12 使用**：Wave 2 AI Eye 与 Core 2 HD Sub-NPU 不再有 UI、总线端点、模型加载或编译单元；vendored 源文件中的相关代码仅为 provenance 保留。若未来恢复，需重新移植模型/槽位契约并另立版本。
6. **平台限制**：仅 Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01；不兼容 v0.x，不保证其他机型/固件版本。
7. **版本分发**：本仓库只分发 v12；v1–v11 仅保留在本地归档，不作为公开下载。v12 卡文件改名/修改将破坏模块 id 与加载，需保持 `zf-ai-af.wlm`。

## 6. 版本历史（简）

| 版本 | 概要 |
| --- | --- |
| v1 | 配置层（64 B ZAF1 v1、preset/style），保留本地 |
| v3–v6 | commit 影子页、B1 槽、SS AF-area、PDAF 深度网格；v6 深度环槽选择缺陷已作废 |
| v7 | 首次真机钩子计数（P/B1）通过（2027-01-01） |
| v8 | 原生 UI 页面与状态行 |
| v9 | 计时器/Coast 基础 |
| v10 | Occlusion Coast 输入（陀螺/L4 对焦/手动让权/SubjectDb）+ 锁定/二级选择页；真机确认 UI 与 SP+B1 计数；含 Wave2/Core2 占位（后放弃） |
| v11 | 默认关闭 L4 回写（第二影子页、fail-closed、commit 重试防泄漏）；L4 网格候选撤回；Wave2 测试模块与 Core2 取证；未上机 |
| **v12** | **移除 Wave2 AI Eye 与 Core2 HD Sub-NPU 两行/运行时/编译单元**；配置兼容与 diag v5；真机确认 L4 Off/On、重启回 SP+B1、页面无两行、同场景稳定性提高；当前公开交付 |

## 7. 许可

- 上游 z8-extended 及本插件源码：**GPL-3.0-only**；见仓库根 `LICENSE` 及 [`source/zf-ai-af/LICENSE-z8-extended-GPL-3.0.txt`](../../source/zf-ai-af/LICENSE-z8-extended-GPL-3.0.txt)。
- 构建依赖 Fenestra v1.0 SDK，但仓库不含其源码；Fenestra 遵循上游许可（PolyForm Noncommercial 1.0.0 及 EXCEPTIONS.md）。
- 仓库不包含 Nikon 固件、密钥、相机序列号、受保护归档或 QEMU 镜像。
