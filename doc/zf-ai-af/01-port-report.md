# 01 — z8-extended ai-af → Fenestra v1.0（Zf C3.01）适配报告

> 日期：2027-01-01  
> 当前交付件：`dist/zf-ai-af/zf-ai-af.wlm`（**v13**，118,475 B，SHA-256 `38b0d36ac0be0f123085c0f9970a3d7de7559cd3bf7ab1fa7f2740e77bbde81f`）  
> 目标：Fenestra tag `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`）/ Nikon Zf C3.01（module identity `6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08`）  
> 上游：YCX81/z8-extended `modules/ai-af`（commit `6cd9846e854aca7760653dfca06279d20bd9af1d`，GPL-3.0-only）  
> 状态：**离线/宿主/离线扫描/QEMU UI 保存-重启-失败路径验证通过；2027-01-01 用户真机确认 v13 无问题**（用户回报：“这个版本没有问题了”；未提供逐项读数/截图）。v12 历史真机反馈保留；v13 新增持久化在真机上的逐项表现仍按用户实际回填为准。

## 0. 用户反馈与根因

2027-01-01 用户 v12 真机反馈：

1. **“无法保存上次的 L4 AF Writeback 设置，其他都能保存。”**
2. **“这个条目晦涩难懂，条目名字改为效果描述。”**

根因（代码事实）：v12 把 `L4 AF Writeback` 做成**会话级**开关：`g_l4_requested` 默认 0，UI 只调用 `zf_bridge_set_l4_writeback()` 改内存状态，不写入 `AFOPT0/1.CFG`；启动时也没有把 L4 偏好读回/下发，因此重启后回到 Off 是原设计，不是卡写入失败或其他设置保存逻辑坏了。

v13 按用户要求修改：

- 把该行名从内部机制名 `L4 AF Writeback` 改为效果描述 **`Sync AI AF to AF Box`**。
- 把该开关持久化到独立的 16 B `A:\FENESTRA\AIAF_L4.CFG`，启动时在有效 AFOPT 加载后恢复；旧卡/缺文件默认 Off。
- 切换时先保存 AFOPT 再保存 `AIAF_L4.CFG`，**两步都成功才改变运行状态**；失败不改运行态。
- 其余设置、页面其他行、L4 写回实现、fail-closed 行为均与 v12 相同。

2027-01-01 稍后用户真机确认 **v13 无问题**（原话：“这个版本没有问题了。”）；用户未提供新的逐项计数、页面截图或分步读数，本报告不从此句推断 On/Off 重启具体数值或几何结论。

## 1. 代码与配置设计

### 1.1 UI 行名

`src/fenestra_native.c` 的 `k_row_labels[]` 中 `CTL_L4` 行：

- 旧：`L4 AF Writeback`（15 字符）
- 新：**`Sync AI AF to AF Box`**（20 字符；远小于 `FX_UI_TEXT=128`，QEMU 1024×682 截图中完整显示不截断，见 [images/qemu-v13-row-on.png](images/qemu-v13-row-on.png)）

根行、其他行、`Status` 的 `L4 <n>` 计数标识保持不变（`L4` 现在与新行名对应同一个同步命中计数；文档已注明旧名对应关系）。

### 1.2 为什么不写进 AFOPT

核实 `z8_ai_ui_abi.h` 与 `aiaf_core.c`：

- `ExtAfOptCfg` 固定 64 B（`ZAF1` v1），`reserved[33]` 被 `aiaf_cfg_valid()` 要求全 0；`aiaf_cfg_finalize()` 每次保存都会 `memset(reserved, 0, ...)`。
- 若把 L4 偏好塞进 `reserved`，**v12 回滚读取时会把整份 AFOPT 判为无效**，丢失所有设置。
- 复用已废弃的 `wave2_on` / `c2_hd_mode` 字段会混淆语义，也不合适。

因此 v13 新增独立配置：

| 项 | 值 |
| --- | --- |
| 文件 | `A:\FENESTRA\AIAF_L4.CFG` |
| 大小 | 16 B |
| Magic | `ZFL1`（little-endian `0x314C465A`） |
| Version / bytes | 1 / 16（LE16，字段偏移见下） |
| 布局 | `+0x00` u32 magic；`+0x04` u16 version；`+0x06` u16 bytes；`+0x08` u8 on(0/1)；`+0x09..0x0B` 保留 0；`+0x0C` u32 IEEE CRC32（CRC 字段置 0 后对 16 B 计算） |
| codec | `aiaf_l4_cfg_encode()` / `aiaf_l4_cfg_parse()`（`src/aiaf_core.c/.h`，纯函数，宿主测试） |

`AFOPT0/1.CFG` 保持 64 B `ZAF1` v1 逐字节布局不变（没有新增字段、没有改 version、没有改 CRC 计算），所以 v12 仍能完整读取 v13 写出的 AFOPT；v12 忽略 `AIAF_L4.CFG`，回滚 v12 时该开关回到其默认 Off。

### 1.3 启动加载与保存流程

**启动**（`ui_task_main` 的 tick ≥ 50）：

1. `load_cfg_from_card(&have_cfg)` 选 AFOPT 双槽；只有至少一个槽 CRC/字段有效时 `have_cfg=1`。
2. `zf_bridge_apply_cfg(&g_cfg)` 应用 Master/Preset/Style/策略。
3. 若 `have_cfg`：读 `AIAF_L4.CFG` 并解析；文件缺失、读取失败、CRC/字段非法 → 视为 Off。若 `have_cfg=0`（AFOPT 缺失/损坏/无有效槽）→ 强制 Off，不读 L4 文件。调用 `zf_bridge_set_l4_writeback(saved)`。
4. 下一次循环：既有逻辑在 `zf_bridge_l4_requested() && !installed && !attempted && commit+B1 已安装` 时调用一次 `zf_bridge_l4_install()`；失败仍 fail-closed（`ERR n`），同一启动不循环重试。
5. 启动路径只读不写卡；没有有效 AFOPT 时不会悄悄创建配置。

**UI 切换**（`handle_ui_event` 的 `CTL_L4`）：

1. 计算目标 On/Off；若与当前 `zf_bridge_l4_requested()` 相同则只刷新 UI。
2. `commit_l4_toggle(on)` 先调用 `save_cfg_to_card(seq)` 写 AFOPT（用局部副本 finalize，写失败不改内存 `g_cfg`）。若失败直接返回，**运行状态不变**；这样即使新卡此前没有 AFOPT，也不会出现“本次显示 On、重启因无 AFOPT 被强制 Off”。
3. AFOPT 写成功后调用 `save_l4_cfg_to_card(on)` 写 16 B `AIAF_L4.CFG`。若第二步失败也直接返回，**本次启动运行状态仍不变**；磁盘上的旧 `AIAF_L4.CFG` 可能保持原样，也可能因 `card_write_exact()` 非原子写而留下部分覆盖的 16 B 文件；若文件已损坏（CRC/字段非法），下次启动会按 fail-closed 强制 Off（AFOPT 只更新了同设置的 seq，不改变语义）。
4. **仅当两步都写成功**才调用 `zf_bridge_set_l4_writeback(on)`、应用配置并刷新 UI，因此显示 On 时下次启动能从有效 AFOPT + `AIAF_L4.CFG` 恢复（若文件未被外部损坏）。
5. 其他设置走 `commit_cfg()`：只有 AFOPT 写成功后才把当前运行时 L4 偏好写入 `AIAF_L4.CFG`，避免“删掉 AFOPT 但遗留 On 的 AIAF_L4.CFG，之后改其他设置→新 AFOPT 出现→旧 On 被复活”。

### 1.4 未改动部分

- L4 第二影子页（`0x40E00000`，gate `0x40E00D2C`）、预像七字校验、原厂 4 条指令重放、`z8_l4_post_copy_sync()`、网格矩形 NULL/DX 回退、只尝试一次 fail-closed：与 v12 相同。
- commit/B1 钩子、SubjectPolicy、Occlusion Coast 输入、37×25 深度网格、CVT1/face/IPU 保留单元：与 v12 相同。
- `AFOPT0/1.CFG` 64 B 格式与旧 `wave2_on/c2_hd_mode` 兼容读取逻辑：不变。
- 无 NOR/NVM/固件写入；不改 Host/系统文件；不进行 USB/PTP 交互。

## 2. 兼容性与回滚

- **v12 卡升级 v13**：AFOPT 正常读取，没有 `AIAF_L4.CFG` → 该行默认 Off；其他设置不变。
- **v12 回滚**：v13 写出的 AFOPT 仍是合法 `ZAF1` v1；v12 忽略独立的 `AIAF_L4.CFG`，L4 回 Off（v12 无此持久化功能）。
- **删除全部配置**：删除 `AFOPT0.CFG`、`AFOPT1.CFG`、`AIAF_L4.CFG`（或仅删除 wlm 停用插件）；重启回默认。只删 AFOPT 时启动会强制 L4 Off，后续任何设置保存都会把 L4 文件同步为 Off。
- **主配置损坏/缺失**：强制 L4 Off；不因旧 L4 文件而在下次保存后复活。
- **L4 写入失败**：仍保持原厂 AF（fail-closed）；保存的偏好保留在卡上，下次启动按流程再尝试一次（不是同一启动内循环重试）；用户可把它置 Off。

## 3. 验证数据与证据

### 3.1 离线、宿主与发布检查（事实）

| 项 | 结果 | 证据 |
| --- | --- | --- |
| 宿主测试 | **541 断言，0 失败**（原 518 + 新增 `AIAF_L4.CFG` codec 测试：On/Off 往返、magic/version/size/on/reserved/CRC 损坏拒绝、失败不覆盖输出） | [`evidence/host-tests.txt`](../../source/zf-ai-af/evidence/host-tests.txt) |
| 构建 | **118,475 B**，SHA-256 `38b0d36ac0be0f123085c0f9970a3d7de7559cd3bf7ab1fa7f2740e77bbde81f`；本地 v13/v13-repro 逐字节一致；公开 LF 源码快照重建同样逐字节一致 | [`evidence/build_receipt.json`](../../source/zf-ai-af/evidence/build_receipt.json)、[`public-rebuild-check.json`](../../source/zf-ai-af/evidence/public-rebuild-check.json)、[`reproducibility.json`](../../source/zf-ai-af/evidence/reproducibility.json) |
| 离线扫描 | **13 项全 PASS**；28,660 指令 / 181 text 符号 / 275 带尺寸符号；无向量指令、无禁止 Wave2/Core2 符号、无 `zf.ai-af.wave2`、`optional=0`；二进制字符串含 `Sync AI AF to AF Box` 与 `A:\FENESTRA\AIAF_L4.CFG`，不含旧 `L4 AF Writeback` | [`evidence/offline-verification.json`](../../source/zf-ai-af/evidence/offline-verification.json)、[`evidence/module.json`](../../source/zf-ai-af/evidence/module.json) |
| vendor 检查 | PASS：45 文件（15 源 + 30 头）与上游 `6cd9846e854a` 逐字节一致 | [`evidence/vendor-check.txt`](../../source/zf-ai-af/evidence/vendor-check.txt)、[`evidence/upstream-provenance.json`](../../source/zf-ai-af/evidence/upstream-provenance.json) |

### 3.2 QEMU UI 四阶段（仿真事实，不等同真机）

环境：WSL ubuntu2404 + Nikon Zf C3.01 QEMU 模型（4×cortex-a53），每阶段 120 s，离线；QMP MCU 真实按键进入 Setup→WonderLantern→zf-ai-af→下移 7 行→OK 切换。机器可读汇总与完整边界见 [`evidence/qemu-ui-persistence.json`](../../source/zf-ai-af/evidence/qemu-ui-persistence.json)、[`evidence/qemu-v13-ui/README.md`](../../source/zf-ai-af/evidence/qemu-v13-ui/README.md)。

| 阶段 | 输入/动作 | 结果 |
| --- | --- | --- |
| p1 实际点击保存 On | 干净卡：有效 AFOPT0（Master On/Custom）+ zf-ai-af.wlm；无 AIAF_L4.CFG；点击第 8 行 | 行名完整显示、行变 On；diag v5 `l4_requested=1 l4_installed=1 l4_active=1 last_error=0`、`b1_gate_calls=224`；卡镜像出现 16 B `FENESTRA/AIAF_L4.CFG` on=1（sha256 `2ac26d45f2270c44…`）及 AFOPT0/1 |
| p2 重启显示 On + 点击 Off | 从 p1 写后卡镜像读出 FENESTRA 文件（含 AIAF_L4.CFG/AFOPT）重建干净启动卡；启动后点击 Off | 启动画面第 8 行 On、Status 显示 `L4 0`；点击后行 Off、Status 无 L4；最终 diag `l4_requested=0 l4_installed=1 l4_active=0 last_error=0`、`l4_gate_calls=l4_hook_calls=120`、`b1_gate_calls=223`；卡镜像 L4 文件变 on=0（sha256 `7f2a974aa39a2cd7…`） |
| p3 重启保持 Off | 从 p2 写后卡镜像文件重建干净启动卡 | 启动第 8 行 Off、Status 无 L4；diag `l4_requested=0 l4_installed=0 l4_active=0 last_error=-1`、`l4_gate_calls=0`；卡文件仍 on=0 |
| pfail 写 L4 文件失败 | 预置同名目录 `FENESTRA/AIAF_L4.CFG/` 使 L4 写失败；点击该行 | AFOPT 先写成功（AFOPT1 更新），L4 写失败；本次启动行仍 Off、Status 无 L4；diag `l4_requested=0 l4_installed=0 l4_active=0` |

**QEMU 方法边界**：QEMU `run.py` 到点强制结束会遗留 `B_6891ED.FLG` 安全模式标记（下一次启动 WonderLantern 显示 `No loaded modules`）；因此 p2/p3 启动卡是从上一阶段实际写出的卡镜像中逐个读出 FENESTRA 文件（含新写出的 `AIAF_L4.CFG`、`AFOPT0/1.CFG`）后重建的干净 exFAT 卡，模拟正常关机清除该标记后的重启，**不是直接复用同一块盘镜像**。`pfail` 只覆盖同名目录导致的打开/写失败，不覆盖撕裂写（真实卡写非原子，失败可能留下损坏的 16 B 文件，下次启动按 CRC fail-closed 为 Off）。QEMU 只证明最终构建的 UI 事件→保存两文件→启动恢复/失败路径成立；**不能证明真机重启持久化、`l4_sync_hits` 命中或 AF 几何正确**。QEMU 画面中 Firmware bridge 行在 L4 激活时因行宽显示为截断的 `Hooks OK SP+...`（既存布局问题），判断以第 8 行值 + Status 是否含 `L4` 为准。

### 3.3 真机反馈（用户回报）

| 版本 | 报告 | 说明 |
| --- | --- | --- |
| **v13（当前）** | 用户：“这个版本没有问题了。” | 用户真机接受 v13；未提供新的逐项计数/页面截图/分步读数（记录见 [`camera-test-20270101-v13.json`](../../source/zf-ai-af/evidence/camera-test-20270101-v13.json)） |
| v12（历史） | L4 Off `Hooks OK SP+B1` / `P 705 B1 429`（3–5 s 取景）；L4 On `Hooks OK SP+B1+L4` / `P 4336 B1 2351 L4 188`；同场景遮挡/摇镜/短暂丢失稳定性明显提高；重启回 `SP+B1` 且页面无 Wave2/Core2 两行 | v12 L4 会话级不写卡；稳定性为单场景定性观察；记录见 [`camera-test-20270101-v12.json`](../../source/zf-ai-af/evidence/camera-test-20270101-v12.json) |

## 4. 已知限制与风险

- **L4 几何与长时稳定性未验证**：`L4 <n>` 只是 `z8_l4_post_copy_sync` 的同步命中计数，不证明逐帧 AF 几何框正确；长时间、其他场景/光照/运动条件未验证。v12 的稳定性提高是单场景定性观察，v13 沿用同一 L4 实现，未新增真机量化统计。
- **v13 用户确认范围有限**：用户只说“这个版本没有问题了”，未提供逐项 On/Off 重启读数或截图；不把该确认扩展为未测项结论。
- **L4 网格矩形未知**：v10 候选 `0x0A03929D38` 已作废（实为 4 个 int8 字段）；当前传 `NULL`，使用坐标失配/DX 回退。
- **影子页发布风险**：叶子 PTE 发布为单次 CAS，非严格 BBM；commit 栈约 3.3 KiB；影子页池 16 页不复位；QEMU 不模拟 TLB。
- **写入非原子**：`card_write_exact()` 写 `AIAF_L4.CFG` 失败可能留下损坏 16 B 文件；下次启动 CRC/字段校验失败强制 Off。
- **未接入/未验证**：L5 eye mailbox、`photo_af_area_mode` SettingDB、CVT1 真机等价点；CVT1 / face geometry / IPU snapshot probe 仅编译/宿主测试。
- **已放弃功能**：Wave 2 AI Eye、Core 2 HD Sub-NPU 不在 v13 中；vendored 源文件仍含上游相关代码，仅保留 provenance、不编译/不运行。
- **平台边界**：仅 Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01；不兼容 v0.x、其他机型/固件。
- 不写 NOR/NVM、不刷固件；仓库不含 Nikon 固件、密钥、受保护归档或 QEMU 镜像。

## 5. 版本历史（简）

| 版本 | 概要 |
| --- | --- |
| v1–v6 | 配置层、commit 影子页、B1 槽、SS AF-area、PDAF 深度网格；v6 深度环槽选择缺陷已作废 |
| v7 | 首次真机钩子计数（P/B1）通过（2027-01-01） |
| v8–v10 | 原生 UI、计时器、Occlusion Coast 输入/手动让权/SubjectDb；v10 真机确认 UI 与 SP+B1 计数 |
| v11 | 默认关闭 L4 回写（第二影子页、fail-closed、commit 重试防泄漏）；L4 网格候选撤回；未上机 |
| v12 | 移除 Wave2/Core2 两行/运行时/编译单元；配置兼容与 diag v5；真机确认 L4 路径与页面无两行 |
| **v13** | **L4 行改名 `Sync AI AF to AF Box`；新增独立 `AIAF_L4.CFG` 持久化 + 启动恢复 + 两步保存事务；用户真机确认无问题；当前公开交付** |

## 6. 许可

- 上游 z8-extended 及本插件源码：**GPL-3.0-only**；见仓库根 `LICENSE` 与 [`../../source/zf-ai-af/LICENSE-z8-extended-GPL-3.0.txt`](../../source/zf-ai-af/LICENSE-z8-extended-GPL-3.0.txt)。
- 构建依赖 Fenestra v1.0 SDK，但仓库不含其源码；Fenestra 遵循上游许可（PolyForm Noncommercial 1.0.0 及 EXCEPTIONS.md）。
- 仓库不包含 Nikon 固件、密钥、相机序列号、受保护归档或 QEMU 镜像。
