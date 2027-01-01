# zf-ai-af v12（2027-01-01）— Nikon Zf C3.01 / Fenestra v1.0 AI AF Strategy 插件

**卡文件**：`zf-ai-af.wlm`（117,411 B，SHA-256 `4433a2707dd2e6fd2c5892d1cf0764612a890a6d86df12cb28e1dd2b3aab2165`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-ai-af/zf-ai-af.wlm`](../../dist/zf-ai-af/zf-ai-af.wlm) → 复制到卡上 `A:\FENESTRA\zf-ai-af.wlm`（**不要改名**）  
**模块 id / 卡文件名**：`zf-ai-af`；**插件页根标题**：`AI AF Strategy v1`  
**状态**：**2027-01-01 用户真机回报确认**；离线 `validate_package`、518 条宿主断言、13 项离线扫描、vendor 校验与 QEMU v12 检查通过。

> 真机结果来自用户在 Nikon Zf C3.01 上的回报（2027-01-01），不是代理直接操作相机测得。原始用户语句、观察值与边界见 [`source/zf-ai-af/evidence/camera-test-20270101-v12.json`](../../source/zf-ai-af/evidence/camera-test-20270101-v12.json)。

## 这是什么

把 [YCX81/z8-extended](https://github.com/YCX81/z8-extended)（commit `6cd9846e854aca7760653dfca06279d20bd9af1d`，GPL-3.0-only）的 `modules/ai-af` 中可移植的 AI AF Strategy 核心，适配为 Nikon Zf C3.01 / Fenestra v1.0 原生常驻插件（native EL1 v4，`target zf-c301`，纯标量，`optional=0`）：

- **SubjectPolicy v2 commit 钩子**：通过 RAM 影子页挂到 Zf 的 `commitSubjectSelection` 对应函数（`0x40FBE668`），在选区提交前运行 SubjectPolicy。
- **Hook B1**：通过 RAM 函数指针槽（`0x0A04A06D50`）挂 AF targets 数据包优化，读取 37×25 PDAF 深度环、AF area 只读字段、CV 陀螺/对焦/手动让权等输入。
- **可选 L4 AF Writeback**：会话级开关（默认 **Off**）；On 时安装第二张影子页与 L4 post-copy gate，把 B1 修正同步到 L4 跟踪记录。不持久化，重启回到 Off。
- **编译保留的便携单元**：SubjectPolicy v2、Hook B1/L4、CVT1 阈值、face geometry、IPU snapshot probe；其中 commit / B1 / L4 已有真机运行计数，其余单元真机等价行为未单独验证。
- **不改固件**：所有钩子只改 RAM/影子页，不写 NOR/NVM，不刷固件；失败 fail-closed。

**v12 放弃的功能（按用户要求移除）**：**Wave 2 AI Eye** 与 **Core 2 HD Sub-NPU** 两行及对应功能已从 UI、菜单动作、模块总线端点、接收路径、诊断字段和编译单元中删除；vendored 上游源文件仍逐字节保留以满足 provenance（不编译、不运行）。

## 2027-01-01 真机反馈（用户回报）

| 场景 | 观察 |
| --- | --- |
| 默认路径（L4 Off） | 打开取景 3–5 秒，回插件页：Bridge（Firmware bridge 行）为 `Hooks OK SP+B1`；Status 为 `P 705 B1 429`，P 与 B1 均增长 |
| 单变量打开 L4 AF Writeback | Bridge 变为 `Hooks OK SP+B1+L4`；Status 为 `P 4336 B1 2351 L4 188`，P / B1 / L4 均增长 |
| 同一场景 Off vs On | 遮挡、摇镜、短暂丢失时的稳定性**明显提高**（单场景定性观察，未盲测、未量化） |
| 重启后 | Bridge 回到 `Hooks OK SP+B1`；页面无 **Wave 2 AI Eye** / **Core 2 HD Sub-NPU** 两行（L4 回 Off） |

**证据边界（务必区分）**：

- 以上均属**用户回报**；L4 计数是随操作时间/场景变化的累计快照，**不是速率**，也不要求复现 `705/429/4336/2351/188` 这些具体数字，只需观察对应计数随取景/跟踪增长。
- `L4 188` 表示 `l4_sync_hits`（在 `z8_l4_post_copy_sync` 中判定并执行 L4 记录同步/veto 时递增）达到 188，只证明真机进入了 L4 同步写回路径并命中事件；**不证明每一帧的 AF 几何框都正确**。
- 稳定性提高是同场景单次 A/B 的定性感受，**不是盲测或统计结论**；逐帧几何正确性、长时间稳定性、其他场景/光照条件均未验证。
- 离线/宿主/QEMU 结果只证明包结构与仿真路径，不等于真机 AF 行为。

## 页面与设置（v12）

页面为 **根行 + 10 行**（8 个可操作/开关 + 2 个只读）。根行显示：

`Master Off|On | <Scene Preset> | hooks OK / hooks OK (bypass) / hook pending / hook ERR n / SP OK; B1 ...`

> 默认（新配置）`AI AF Enhancement = Off`、`Scene Preset = Wildlife`、`L4 AF Writeback = Off`。Master Off 时钩子仍安装并计数，但策略/B1 旁路（根行显示 `hooks OK (bypass)`）；要验证实际接管，先把 **AI AF Enhancement** 置 On。

| 行 | 取值 / 显示 | 说明 |
| --- | --- | --- |
| **AI AF Enhancement** | On / Off（默认 Off） | 总开关（`master_on`）。Off 时 SubjectPolicy/B1 旁路但仍安装钩子；On 后策略与 B1 生效（`b1_enabled` 还要求 B1 掩码非空）。 |
| **Scene Preset** | Wildlife / Portrait & Event / Sports & Action / Motorsport & Air / Custom CFG | 二级选择；非 Custom 时写入该预设的 SubjectPolicy profile / 特征掩码 / B1 掩码，并锁定下方 4 行；Custom CFG 解锁手动编辑。预设不写 Wave2 字段。 |
| **AF Style** | Standard / Panasonic style / Sony style / Hybrid | 二级选择；设置 B1 掩码中的策略风格位；始终可编辑。 |
| **Anti-Decoy Lock** | On / Off | SubjectPolicy `STICKY` 策略位；非 Custom 预设时只读。未单独在真机量化效果。 |
| **Occlusion Coast** | On / Off | SubjectPolicy `COAST_REACQ` + B1 `COAST_REFRESH`；使用已接入的陀螺状态、L4 对焦锁存、手动让权与 SubjectDb 指针；非 Custom 时只读。是否写回 L4 由下一行单独控制。 |
| **Part Stability** | On / Off | SubjectPolicy `PART_STAB` + B1 `BIAS_CANCEL`；非 Custom 时只读。 |
| **AF Depth Shrink** | On / Off | B1 `PART_TIGHTEN` + `DEPTH_SHRINK` 对（并清 `DEPTH_VETO`），使用 37×25 PDAF 深度网格；非 Custom 时只读。真机净效果未单独量化。 |
| **L4 AF Writeback** | Off / On (pending) / On / ERR n（默认 Off） | **会话级**，不写入配置，重启/关闭后回 Off。On 时安装第二影子页（`0x40E00000`，gate `0x40E00D2C`）并同步 L4；只尝试一次，失败 fail-closed；需 Master On 才可能产生同步命中。 |
| **Status** | `P <n> B1 <n>`，L4 请求后追加 `L4 <n>` | 只读；模块加载以来的累计计数。P = SubjectPolicy 钩子调用数；B1 = B1 packet gate 调用数；L4 = L4 同步命中数。 |
| **Firmware bridge** | `Hooks OK SP+B1` / `Hooks OK SP+B1+L4` / `SP OK B1 pend` / `SP OK B1 ERR n` / `Hook pending` / `Hook ERR n` | 只读；显示 commit+B1(+L4) 安装/启用状态。L4 失败或 Off 时保持 `Hooks OK SP+B1`。 |

**错误码 `ERR n`**（UI 打印的是内部负错误码的绝对值）：

- `2` = 预像校验失败（页面代码字节与预期不符）；`3` = 无可用影子页 / 页分配失败；`4` = MMU 映射/发布失败；`5` = 安装后验证失败。
- L4 失败一次即 fail-closed：不写 L4，Bridge 保持 `Hooks OK SP+B1`；不会反复重试。遇到 ERR 请记录 `n` 与完整页面原文，不要反复重启尝试。
- commit/B1 安装失败策略：L4 只尝试一次；commit 安装若已分配影子页后失败则永久 fail-closed（避免页池泄漏/重复映射），仅分配前失败允许后续重试。

**配置持久化**：

- `A:\FENESTRA\AFOPT0.CFG` / `AFOPT1.CFG`：64 B、magic `ZAF1`、version 1、双槽序号 + CRC32；仅实际修改设置时写卡。
- v12 配置 ABI 不变：旧配置中的 `wave2_on` / `c2_hd_mode` 字段仍被校验/读取而不使旧文件失效，但运行期忽略，新保存归零（`0` / `Z8_AF_C2_OFF`）；`follow_subject` 语义未动。
- L4 AF Writeback **不持久化**（不占配置 reserved 字节）。

## 安装、使用与回滚（摘要）

1. 确认卡为 **exFAT**，且已有可正常启动的 Fenestra v1.0 Zf C3.01 环境。
2. 关机取卡，备份 `A:\FENESTRA\`（至少备份旧的 `zf-ai-af.wlm` 与 `AFOPT0/1.CFG`）。卡上只保留一份 `zf-ai-af.wlm`；若还有 v11 测试用的 `zf-w2test.wlm`，移出/删除（v12 不需要）。
3. 从 `dist/zf-ai-af/zf-ai-af.wlm` 复制到 `A:\FENESTRA\zf-ai-af.wlm`；核对大小 **117,411 B** 与 SHA-256 `4433a2707dd2e6fd2c5892d1cf0764612a890a6d86df12cb28e1dd2b3aab2165`。
4. 插卡开机，确认模块 `zf-ai-af` 已启用；后台约从开机后 5 秒起尝试安装钩子（失败会重试）。打开插件页 `AI AF Strategy v1`，先核对：页面无 Wave2/Core2 两行、根行无 C2、Status 无 W2、Firmware bridge 为 `Hooks OK SP+B1`。
5. 先保持 L4 Off 验证默认路径；需要时再把 AI AF Enhancement 置 On，单变量打开 L4 AF Writeback 并记录 Off/On 读数。
6. **回滚**：关机取卡，删除 `A:\FENESTRA\zf-ai-af.wlm`（必要时删除 `AFOPT0.CFG`/`AFOPT1.CFG` 或恢复旧备份）→ 重启即回原厂行为。钩子只改 RAM/影子页，不写 NOR。

完整的上机步骤、回填项与判定表见 [`RUNBOOK.md`](RUNBOOK.md)。

## 已知限制与未验证项

- **L4 几何与长时稳定性未验证**：`L4 188` 只证明同步事件命中；逐帧 AF 框几何正确性、长时间运行、其他场景/光照/运动条件未验证。稳定性提高为单场景用户定性观察，不是量化结论。
- **L4 网格矩形仍未知**：v10 候选 `0x0A03929D38` 经字节复核已作废（实际是 4 个 int8 字段）；v12 传 `NULL`，使用坐标失配/DX 回退。
- **影子页发布风险**：叶子 PTE 发布为单次 CAS，非严格 BBM；QEMU 不模拟 TLB。commit 栈约 3.3 KiB、影子页池 16 页不复位等既有约束不变。
- **未接入/未验证**：L5 eye mailbox、`photo_af_area_mode` SettingDB、CVT1 的真机等价点；CVT1 / face geometry / IPU snapshot probe 仅随模块编译并通过宿主测试，未单独做真机行为验证。
- **已放弃功能**：Wave 2 AI Eye、Core 2 HD Sub-NPU（含 M1 U384 Auto HD 480、HD crop、FaceNP Core2、AI 热加载、Route B、All-in-One probe 等对应编译单元）不在 v12 中；vendored 源文件仍含这些上游代码，仅保留 provenance，不编译/不运行。
- **平台边界**：仅适用于 Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01；不兼容 Fenestra v0.x，不适用于其他机型/固件版本。
- **证据属于用户回报**：2027-01-01 的真机确认来自用户描述；没有代理实机测量，也没有页面截图收据（页面无两行这一点为用户确认）。所有 QEMU/宿主/离线静态结论不能表述为真机行为。

## 本文件夹文档

| 文件 | 内容 |
| --- | --- |
| `README.md` | 本文件：功能、v12 变更、页面/设置、真机反馈、限制、安装摘要 |
| [`RUNBOOK.md`](RUNBOOK.md) | 上机前准备、编号操作步骤、需要回填的结果、判定标准与失败处理、回滚 |
| [`01-port-report.md`](01-port-report.md) | 移植/设计报告：上游溯源、钩子架构、v12 删除范围、验证数据、证据边界与版本历史 |
| [`../../source/zf-ai-af/README.md`](../../source/zf-ai-af/README.md) | 源码目录、构建/测试命令、证据索引、许可说明 |

## 许可

- 上游 `YCX81/z8-extended` 代码为 **GPL-3.0-only**；本插件源码默认 GPL-3.0-only，见仓库根 `LICENSE` 与 `source/zf-ai-af/LICENSE-z8-extended-GPL-3.0.txt`。
- 构建依赖 Fenestra v1.0 SDK 头文件/模块侧库，但**本仓库不包含 Fenestra SDK 源码**；Fenestra 本体遵循其上游许可（PolyForm Noncommercial 1.0.0 及其 EXCEPTIONS.md）。
- 本仓库不包含 Nikon 固件、密钥或受保护归档。
