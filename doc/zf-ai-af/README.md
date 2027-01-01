# zf-ai-af v13（2027-01-01）— Nikon Zf C3.01 / Fenestra v1.0 AI AF Strategy 插件

**卡文件**：`zf-ai-af.wlm`（118,475 B，SHA-256 `38b0d36ac0be0f123085c0f9970a3d7de7559cd3bf7ab1fa7f2740e77bbde81f`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-ai-af/zf-ai-af.wlm`](../../dist/zf-ai-af/zf-ai-af.wlm) → 复制到卡上 `A:\FENESTRA\zf-ai-af.wlm`（**不要改名**）  
**模块 id / 卡文件名**：`zf-ai-af`；**插件页根标题**：`AI AF Strategy v1`  
**状态**：**2027-01-01 用户真机确认无问题**（用户回报：“这个版本没有问题了”；未提供新的逐项读数或截图）；离线 `validate_package`、541 条宿主断言、13 项离线扫描、vendor 校验与 QEMU UI 保存/重启/失败路径验证通过。

> 真机确认来自用户在 Nikon Zf C3.01 上的回报，不是代理操作相机测得。用户确认语句与边界见 [camera-test-20270101-v13.json](../../source/zf-ai-af/evidence/camera-test-20270101-v13.json)。上一版 v12 的真机读数仍作为历史记录保留在 [camera-test-20270101-v12.json](../../source/zf-ai-af/evidence/camera-test-20270101-v12.json)。

## 这是什么

把 [YCX81/z8-extended](https://github.com/YCX81/z8-extended)（commit `6cd9846e854aca7760653dfca06279d20bd9af1d`，GPL-3.0-only）的 `modules/ai-af` 中可移植的 AI AF Strategy 核心适配为 Nikon Zf C3.01 / Fenestra v1.0 原生常驻插件（native EL1 v4，`target zf-c301`，纯标量，`optional=0`）：

- **SubjectPolicy v2 commit 钩子**：RAM 影子页挂到 Zf 的 `commitSubjectSelection` 对应函数 `0x40FBE668`，选区提交前运行 SubjectPolicy。
- **Hook B1**：通过 RAM 函数指针槽 `0x0A04A06D50` 挂 AF targets 数据包优化，读取 37×25 PDAF 深度环、AF area 只读字段、CV 陀螺/对焦锁存/手动让权与 SubjectDb 指针。
- **Sync AI AF to AF Box（旧名 L4 AF Writeback）**：可选的 L4 同步开关，默认 **Off**；现在**跨重启保存**（独立 `AIAF_L4.CFG`）。On 时安装第二张影子页（`0x40E00000`，gate `0x40E00D2C`），把 B1 修正同步到 L4 跟踪记录；失败 fail-closed。
- **不再包含 Wave 2 AI Eye 与 Core 2 HD Sub-NPU**（v12 起移除两行 UI、动作、模块总线端点与对应编译单元；vendored 上游源文件仅保留 provenance、不编译/不运行）。
- **不改固件**：所有钩子只改 RAM/影子页，不写 NOR/NVM，不刷固件。

## v13 相对 v12 的改动

1. **行名改成效果描述**：`L4 AF Writeback` → **`Sync AI AF to AF Box`**（把 AI AF 的框修正同步到相机 AF 框；状态行的 `L4 <n>` 同步命中计数保留）。QEMU 1024×682 画面下 20 字符行名完整显示、不截断（见 [images/qemu-v13-row-on.png](images/qemu-v13-row-on.png)）。
2. **开关跨重启保存**：新增独立 `A:\FENESTRA\AIAF_L4.CFG`（16 B，magic `ZFL1` v1，含 on 字节与 IEEE CRC32）。启动时仅在有效 AFOPT 槽选出后读取；文件缺失、损坏、字段非法或 AFOPT 无效时强制 **Off**。首次从 v12 升级（没有该文件）默认 Off。
3. **保存事务**：切换时依次写 AFOPT 与 `AIAF_L4.CFG`，**两步都写成功后才改变运行状态**；任一步失败本次启动状态不变（不把失败当成已保存；AFOPT 写失败也不改写内存配置）。`card_write_exact()` 非原子，L4 文件写失败可能留下损坏的 16 B 文件，下次启动按 CRC/字段校验 fail-closed 为 Off。
4. **兼容旧版**：`AFOPT0/1.CFG` 仍为 64 B `ZAF1` v1 布局，v12 回滚仍能完整读取 AFOPT（但 v12 忽略 `AIAF_L4.CFG`，L4 回其默认 Off）。
5. **L4 写回实现不变**：影子页/预像七字校验/原厂 4 条指令重放/`z8_l4_post_copy_sync()`/网格 NULL 回退/只尝试一次 fail-closed 与 v12 相同。

## 2027-01-01 真机反馈

| 版本 | 报告 | 说明 |
| --- | --- | --- |
| **v13（当前）** | 用户：“这个版本没有问题了。” | **用户真机接受**；未提供新的逐项计数、页面截图或分步读数，不从此句推断具体 On/Off 重启数值或 L4 几何 |
| v12（历史） | L4 Off：Bridge `Hooks OK SP+B1` / Status `P 705 B1 429`；L4 On：Bridge `Hooks OK SP+B1+L4` / Status `P 4336 B1 2351 L4 188`；同场景遮挡/摇镜/短暂丢失稳定性明显提高 | v12 L4 为会话级不写卡（重启回 Off 是原设计）；稳定性为单场景定性观察，未盲测未量化；v13 沿用同一 L4 实现 |

## 页面与设置（v13）

页面为 **根行 + 10 行**（8 个可操作/开关 + 2 个只读）。根行显示：

`Master Off|On | <Scene Preset> | hooks OK / hooks OK (bypass) / hook pending / hook ERR n / SP OK; B1 ...`

> 默认（新配置）`AI AF Enhancement = Off`、`Scene Preset = Wildlife`、`Sync AI AF to AF Box = Off`。Master Off 时钩子仍安装并计数，但策略/B1 旁路（根行 `hooks OK (bypass)`）。

| 行 | 取值 / 显示 | 说明 |
| --- | --- | --- |
| **AI AF Enhancement** | On / Off（默认 Off） | 总开关；On 后策略/B1 生效；Off 旁路但计数仍增长。 |
| **Scene Preset** | Wildlife / Portrait & Event / Sports & Action / Motorsport & Air / Custom CFG | 二级选择；非 Custom 时锁定下方 4 个策略行；不写 Wave2 字段。 |
| **AF Style** | Standard / Panasonic style / Sony style / Hybrid | 二级选择；策略风格位；始终可编辑。 |
| **Anti-Decoy Lock** | On / Off | SubjectPolicy `STICKY`；非 Custom 时只读。 |
| **Occlusion Coast** | On / Off | SubjectPolicy `COAST_REACQ` + B1 `COAST_REFRESH`；读取已接的陀螺/L4 对焦/手动让权/SubjectDb 输入；非 Custom 时只读。是否写回 L4 由下一行单独控制。 |
| **Part Stability** | On / Off | SubjectPolicy `PART_STAB` + B1 `BIAS_CANCEL`；非 Custom 时只读。 |
| **AF Depth Shrink** | On / Off | B1 `PART_TIGHTEN` + `DEPTH_SHRINK`（清 `DEPTH_VETO`），使用 37×25 PDAF 深度网格；非 Custom 时只读。 |
| **Sync AI AF to AF Box** | Off / On (pending) / On / ERR n（默认 Off） | **跨重启保存到 `AIAF_L4.CFG`**；On 时安装第二影子页并同步 L4；只尝试一次，失败 fail-closed；需 Master On 才可能产生同步命中。旧名 L4 AF Writeback。 |
| **Status** | `P <n> B1 <n>`，该开关请求后追加 `L4 <n>` | 只读；模块加载以来累计计数。L4 = 同步命中数，不是帧数。 |
| **Firmware bridge** | `Hooks OK SP+B1` / `Hooks OK SP+B1+L4` / `SP OK B1 pend` / `SP OK B1 ERR n` / `Hook pending` / `Hook ERR n` | 只读。QEMU 画面里 L4 激活时该行因行宽显示为截断的 `Hooks OK SP+...`（既存行宽问题）；实际状态以第 8 行 On/Off 与 Status 是否含 `L4` 为准。 |

**错误码 `ERR n`**（UI 打印内部负码绝对值）：`2` 预像校验失败；`3` 无可用影子页/页分配失败；`4` MMU 映射/发布失败；`5` 安装后验证失败。L4 失败一次即 fail-closed，不写 L4，Bridge 保持 `Hooks OK SP+B1`；不要反复重启尝试。

**配置文件**：`A:\FENESTRA\AFOPT0.CFG` / `AFOPT1.CFG`（64 B ZAF1 v1，双槽 seq+CRC32，旧 `wave2_on/c2_hd_mode` 字段仍可读、运行期忽略、新保存归零）；`A:\FENESTRA\AIAF_L4.CFG`（16 B ZFL1 v1，仅保存 `Sync AI AF to AF Box`，缺失/损坏/AFOPT 无效强制 Off）。

## 验证结果（证据等级）

| 结论 | 等级 | 证据 |
| --- | --- | --- |
| v13 用户接受无问题 | **用户回报（真机，2027-01-01）**；未提供逐项读数 | [camera-test-20270101-v13.json](../../source/zf-ai-af/evidence/camera-test-20270101-v13.json) |
| 宿主 541 断言 0 失败；离线 13 项全 PASS；vendor 45 PASS；公开 LF 快照重建与 dist 逐字节一致 | 离线/宿主/静态事实 | [public-rebuild-check.json](../../source/zf-ai-af/evidence/public-rebuild-check.json)、[offline-verification.json](../../source/zf-ai-af/evidence/offline-verification.json)、[host-tests.txt](../../source/zf-ai-af/evidence/host-tests.txt) |
| QEMU UI 四阶段：实际按键保存 On → 卡镜像生成 `AIAF_L4.CFG`(on=1) → 重建卡启动显示 On → 切 Off 写 on=0 → 重启保持 Off；写失败时行仍 Off、运行态不变 | QEMU 仿真事实（**非真机**） | [qemu-ui-persistence.json](../../source/zf-ai-af/evidence/qemu-ui-persistence.json)、[qemu-v13-ui/README.md](../../source/zf-ai-af/evidence/qemu-v13-ui/README.md) |
| L4 逐帧 AF 几何、长时稳定性、其他场景 | **未验证**（v13 用户确认不含这些细节） | 见下方限制 |

**QEMU 方法边界**：QEMU `run.py` 到点强制结束会留下 `B_6891ED.FLG` 安全模式标记；因此 p2/p3 启动卡是从上一阶段写出的卡镜像中读出 FENESTRA 文件（含新写出的 `AIAF_L4.CFG`/`AFOPT0/1`）重建的干净 exFAT 卡，不是同一镜像原地重启。QEMU 只证明该构建的 UI 事件→保存两文件→启动恢复/失败路径，不证明真机重启持久化、`l4_sync_hits` 命中或 AF 几何。

QEMU 画面（非真机截图，1024×682）：

![QEMU v13 点击后行 On，行名完整](images/qemu-v13-row-on.png)

![QEMU v13 重启后仍 On，Status 带 L4](images/qemu-v13-reboot-on.png)

## 安装、使用与回滚（摘要）

1. 确认卡为 **exFAT**，已有可正常启动的 Fenestra v1.0 Zf C3.01 环境。
2. 关机取卡，备份 `A:\FENESTRA\`（至少旧 `zf-ai-af.wlm`、`AFOPT0.CFG`、`AFOPT1.CFG`、`AIAF_L4.CFG` 若有）。卡上只保留一份 `zf-ai-af.wlm`；v11 测试模块 `zf-w2test.wlm` 不需要。
3. 复制 `dist/zf-ai-af/zf-ai-af.wlm` 到 `A:\FENESTRA\zf-ai-af.wlm`；核对大小 **118,475 B** 与 SHA-256 `38b0d36ac0be0f123085c0f9970a3d7de7559cd3bf7ab1fa7f2740e77bbde81f`。
4. 插卡开机，打开 `AI AF Strategy v1`：第 8 行应为 `Sync AI AF to AF Box`（无旧 `L4 AF Writeback`）；首次从 v12 升级该行默认 Off。
5. 需要时把 Master 置 On，再单变量打开该行；完整验证步骤/回填项见 [RUNBOOK.md](RUNBOOK.md)。
6. **回滚**：关机取卡，删除 `A:\FENESTRA\zf-ai-af.wlm`（必要时删除 `AFOPT0.CFG`/`AFOPT1.CFG`/`AIAF_L4.CFG` 或恢复旧备份）→ 重启。钩子只改 RAM/影子页，不写 NOR。

## 已知限制

- **L4 几何/长时未验证**：`L4 <n>` 是同步命中计数，不证明逐帧 AF 框几何；长时/其他场景/光照稳定性未验证。v12 的稳定性提高是单场景定性反馈。
- **用户确认范围有限**：v13 用户只说“这个版本没有问题了”；未提供逐项 On/Off 重启读数或截图，不把该确认扩展为未测项结论。
- **L4 网格矩形未知**：v10 候选 `0x0A03929D38` 已作废，当前传 NULL 走坐标失配/DX 回退。
- **影子页风险**：叶子单次 CAS 非严格 BBM；commit 栈约 3.3 KiB；影子页池 16 页不复位。QEMU 不模拟 TLB。
- **未接入/未验证**：L5 eye mailbox、`photo_af_area_mode` SettingDB、CVT1 真机等价点；CVT1 / face geometry / IPU snapshot probe 仅编译与宿主测试。
- **写入非原子**：`card_write_exact` 写 `AIAF_L4.CFG` 若损坏，下次启动按 fail-closed Off。
- **平台边界**：仅 Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01；不兼容 v0.x / 其他固件。
- 不包含 Nikon 固件、密钥或受保护归档；不写 NOR/NVM。

## 本文件夹文档

| 文件 | 内容 |
| --- | --- |
| `README.md` | 本文件：功能、v13 变更、页面/设置、证据、安装摘要与限制 |
| [RUNBOOK.md](RUNBOOK.md) | 上机/升级步骤、持久化验证、回填项、判定标准、错误处理与回滚 |
| [01-port-report.md](01-port-report.md) | 移植/设计报告：上游溯源、配置设计、启动/保存流程、验证数据、边界与版本历史 |
| [../../source/zf-ai-af/README.md](../../source/zf-ai-af/README.md) | 源码目录、构建/测试命令、证据索引、许可 |
| `images/` | QEMU v13 画面截图（非真机） |

## 许可

- 上游 `YCX81/z8-extended` 代码与本插件源码为 **GPL-3.0-only**；见仓库根 `LICENSE` 与 `source/zf-ai-af/LICENSE-z8-extended-GPL-3.0.txt`。
- 构建依赖 Fenestra v1.0 SDK 头文件/模块侧库，但**本仓库不包含 Fenestra SDK 源码**；Fenestra 遵循其上游许可（PolyForm Noncommercial 1.0.0 与 EXCEPTIONS.md）。
- 本仓库不包含 Nikon 固件、密钥或受保护归档。
