# zf-dx-fx v1（2026-12-31）RUNBOOK

> 文档目录：[`doc/zf-dx-fx/`](README.md) · 功能说明：[`README.md`](README.md) · 移植报告：[`01-port-report.md`](01-port-report.md)
> 状态：离线构建 + 主机测试 + 包校验通过；**真机未验**。以下按 Fenestra v1.0 通用卡上模块流程编写；若相机 UI 文字与描述有差异，以实际菜单为准并回填记录。
> 插件行为一句话：装 DX 镜头 + Enable=On 时，把原厂 DX 豁免标志（属性 0x04002b13 的 cell）置 1，期望原厂不再按 DX 强制；**插件不改画幅键**，解除限制后请在相机的影像区域菜单里手动选 FX；默认 Off。

## 1. 需要哪些文件（精确到来源与落点）

| 文件 | 从哪来 | 放到哪 | 为什么 |
| --- | --- | --- | --- |
| `dxfx.wlm` | 本仓库 `dist/zf-dx-fx/dxfx.wlm`（8,387 B，SHA-256 `2930d81b7d3a8e42f76d0654791fbf177b894506e37b08068cb80d3b4cc0ab4f`） | 卡（slot 0）`A:\FENESTRA\dxfx.wlm` | 插件本体；Fenestra 从 slot 0 的 `A:\FENESTRA\` 加载 `.wlm`。**不要改名**（模块 id `dxfx` 由文件名派生） |
| Fenestra v1.0 Zf C3.01 卡启动环境 | 你已有的 Fenestra v1.0 Zf C3.01（`v1.0.0-zf-c301`）安装 | 卡 0 的 Fenestra 装载文件（按 Fenestra 官方/项目流程） | 运行时宿主；本仓库不含 Fenestra Core/Port，也不刷固件 |
| `DXFX.CFG`（**自动生成**，勿手工编辑） | 插件页切换 Enable 时写入 | 卡 `A:\FENESTRA\DXFX.CFG` | 记住 Enable 状态并跨重启恢复；缺失/损坏时默认 Off |
| 文档 / 源码 / 证据 | 本仓库 `doc/zf-dx-fx/`、`source/zf-dx-fx/` | 不需要放卡 | 给你复核、回滚、复跑用 |

卡上 `A:\FENESTRA\` 下不要出现第二个 `dxfx*.wlm`（会与模块 id 冲突）。本仓库不改动 Fenestra Core 或其他插件文件。

## 2. 怎么操作（编号步骤）

1. **准备/备份卡**：关机，取出卡（slot 0），在电脑上备份卡上 `A:\FENESTRA\` 目录。确认 Fenestra v1.0 Zf C3.01 环境按原有流程能正常启动、模块列表能进入。可选：若之前装过旧版 `dxfx`，先删除 `A:\FENESTRA\dxfx.wlm` 与 `A:\FENESTRA\DXFX.CFG`，避免旧设置干扰。
2. **复制插件**：把仓库 `dist/zf-dx-fx/dxfx.wlm` 复制为卡上 `A:\FENESTRA\dxfx.wlm`。确认文件大小 8,387 B（可选：电脑计算 SHA-256 应等于 `2930d81b7d3a8e42f76d0654791fbf177b894506e37b08068cb80d3b4cc0ab4f`）。
3. **先装非 DX 镜头（FX 镜头或无镜头）插卡开机**：等待相机完全启动。按 Fenestra v1.0 常规方式启用模块/打开 WonderLantern 模块列表，确认出现 `dxfx` / `FX Area with DX Lens` 页面，并能进入 3 行：`Enable`（SWITCH 行，选中后是 Off/On 选择页）、`Status`、`Diagnostics`。记下 `Enable` 初始值（首次安装应为 Off）与 `Status`/`Diagnostics` 行文本。
4. **Off 基线（FX 镜头）**：保持 `Enable = Off`，确认 `Diagnostics` 行 `err=0x0000`；拍一张正常照片（可选），确认原厂行为正常。记下 `Status` 行（预期 `attr=0 ex=1`，画幅 `p/v` 记实际值）。
5. **插 DX 镜头，记录原厂强制状态**：关机，装上 DX 镜头（Z 口 DX 或 FTZ + F 口 DX），开机。不要打开 Enable。进入插件页，记下 `Status` 行：重点看 `attr=` 与 `ex=`（预期 `attr` 非 0（1/2/3）、`ex=0`，画幅 `p=1` 或 `v=5`；若实际不同，原样记下）。同时确认原厂行为：相机强制 DX、照片影像区域 FX 不可选/被锁（记下菜单实际表现）。
6. **打开 Enable**：进入插件页 `Enable`（SWITCH 行）→ 选中后进入 Off/On 选择页 → 选 `On`。等 1–2 秒，回到页面看 `Status` 与 `Diagnostics`：
   - 预期变化：`ex` 变为 `1`；`Diagnostics` 的 `fix` 计数增加，`err=0x0000`。
   - 注意：本插件**不改画幅键**，`p` 可能仍显示 `1`（DX）或 `v` 仍 `5`，这是正常的——画幅要你在下一步菜单里选。
   - 记下实际显示的完整文本。若 `err` 非 0，记下值（含义见 §3 错误码）。
7. **照片测试（单变量）**：保持 DX 镜头 + Enable=On。进入相机照片拍摄菜单 → 影像区域/Choose image area：
   - 记录 FX 选项是否可选、菜单显示哪些选项（与原厂 Off 时对照）；
   - 选 `FX`（若可选）。退出菜单，再进插件页看 `Status` 的 `p` 是否变为 `0` 且保持（若回到 1，说明相机在回写/重新强制，记下变化与速度）；
   - 拍 1 张 JPEG（或 RAW）测试照，记下是否成功写卡、有无报错码（如 0x17）；看照片视角是否为 FX 全幅（DX 镜头 FX 四角会有暗角，属预期）。
   - 可选对照：把 Enable 切 Off 后拍一张，确认回到 DX 裁切视角（原厂行为）。
8. **视频测试（单独记）**：回到插件页确认 Enable=On，`Status` 行 `ex=1`。进入视频拍摄菜单 → 画幅/影像区域/帧尺寸相关项：记录原厂 Off 时与 Enable On 后哪些可选、是否可选择 `FX`（或对应全幅选项）；若能选，录 1–2 秒短片，确认能录制/写卡；记录 `v` 读数和任何报错。
9. **关闭 Enable（恢复测试）**：仍在 DX 镜头上，进入 `Enable` → 选 `Off`。等 1–2 秒，回到页面记 `Status`：预期 `ex=0`（恢复原厂 DX 状态）；`Diagnostics` 的 `rs` 计数应增加（至少 1）。回照片菜单确认 FX 再次不可选/被强制 DX（原厂行为）。
10. **持久化测试（可选但建议）**：Enable=On 关机重启，插卡开机且仍装 DX 镜头，进插件页确认 `Enable` 是否恢复为 On（读 `A:\FENESTRA\DXFX.CFG`），并记 `Status` 是否回到 `ex=1`。
11. **回滚/收尾**：关机 → 取卡 → 删除 `A:\FENESTRA\dxfx.wlm`（如需恢复默认同时删除 `A:\FENESTRA\DXFX.CFG`）→ 重启，确认相机恢复原厂行为；把测试照片/短片拷出（文件名保持原样）。

> 如果只想临时停用：把插件页 `Enable` 切 `Off`（会在 DX 镜头下恢复 exemption cell 0 并停止覆写）。

## 3. 结果需要回填什么

### 必填项

1. **页面/加载**：是否出现 `dxfx` / `FX Area with DX Lens`？能否进入页面并看到 `Enable`、`Status`、`Diagnostics` 三行？`Enable` 选中后是否出现 Off/On 选择页？若看不到，记 Fenestra 模块列表里 `dxfx` 的状态/报错。
2. **DX 镜头型号**（Z 口 DX 或 FTZ + F 口 DX；是否带 CPU 触点）与相机固件版本（应为 Zf C3.01）。
3. **各阶段 `Status` 行完整文本**（至少 4 个状态）：
   - FX 镜头 + Enable Off；
   - DX 镜头 + Enable Off；
   - DX 镜头 + Enable On（切 On 后 1–2 s，未手动改画幅前）；
   - DX 镜头 + 菜单选 FX 后；
   - DX 镜头 + Enable Off（恢复后）。
   每行含 `attr=`、`ex=`、`p=`、`v=`。
4. **各阶段 `Diagnostics` 行完整文本**：`fix=`、`rs=`、`err=0x....`（至少 Enable On 后和 Enable Off 后各一行）。
5. **照片测试**：
   - 原厂 Off 时与 Enable On 后照片菜单里 FX 是否可选？Enable On 后选择 FX 后 `p` 是否保持 0（还是回 1）？
   - 拍照是否成功写卡？文件名；Enable On+FX 与 Enable Off 的两张对照样张（原图拷出）；
   - 有没有报错码/红字/卡死/重启？
6. **视频测试**：原厂 Off 与 Enable On 后视频画幅菜单可用项（截屏/手抄文字）、是否选中 FX、能否录制并写卡、文件名。
7. **关闭恢复**：Enable Off 后 `ex` 是否从 1 变回 0、`rs` 是否增加、原厂强制 DX 是否恢复。
8. **持久化**：`DXFX.CFG` 是否生成？重启后 Enable 是否保持？插件页 `Enable` 初始默认是否为 Off。

### 失败时还要补

- 屏幕截图或手抄：完整 `Status`/`Diagnostics` 文本、错误码/对话框文字；
- Fenestra 模块管理页或日志里 `dxfx` 的状态（enabled / load error / phase）；是否出现 `FX_INTEGRITY`/`FX_CAPABILITY` 拒绝加载；
- 相机是否还能正常开机/拍照；删除 `dxfx.wlm` 后是否恢复原厂；
- 若不出现页面：卡路径（`A:\FENESTRA\dxfx.wlm` 是否精确）、是否还有其他同名/同类 wlm；
- 若相机异常：当时 Enable 状态、是否装 DX 镜头、菜单/拍摄动作、是否重启，以及 `err` 行。

### 判定标准与下一步

| 观察结果 | 判定 | 下一步 |
| --- | --- | --- |
| 页面出现；DX 镜头下 `attr` 非 0，Enable On 后 `ex` 变 1；照片菜单 FX 可选，选 FX 后 `p` 保持 0 且拍摄成功；视频 FX 可用；Enable Off 后 `ex` 回 0 且原厂强制 DX 恢复；无报错 | **真机基础通过** | 记录样张与读数；可继续系统测试（不同 DX 镜头/FTZ、重启持久化、连续切换、PTP 行为检查） |
| 页面出现但 DX 镜头下 `attr=0`（一直为 0） | 推断的键（0x04002b0c）不是本机 DX 属性键或该镜头未上报 | 回填 `attr/ex` 读数、镜头型号；下一步需在真机读取属性键/改找正确属性键（或改用 Z8 式站点 hook） |
| `attr` 非 0 但 Enable On 后 `ex` 仍为 0，或 `err=0x21` | 写入的 cell 未被 getter 认可（cell 地址/表项变化或写未生效） | 回填 `err` 与 `Status`；检查是否加载时通过了表校验；下一步复核 getter 链/cell 地址 |
| `ex` 变 1 但照片菜单 FX 仍不可选 / 选 FX 后 `p` 立刻回到 1 | 解除 restriction 后仍有别的路径强制画幅，或相机缓存了镜头/区域标志 | 回填菜单表现、`p` 变化速度、`Status`；下一步改为读取入口 hook / 代码 patch（Z8 式站点 hook） |
| `ex` 在 0/1 间来回跳、菜单卡顿 | 相机高频回写 exemption cell（轮询 100 ms 追不上） | 立即 Enable Off 或删插件回滚；回填截图/速度；下一步改读取入口 hook |
| 照片能拍但失败于报错 0x17/拒绝（`ex=1` 时仍发生） | 还有 guard 直接读 DX 属性 `0x04002b0c` 而非 exemption，或全局标志影响了别的校验 | 回填报错与状态；下一步针对该 guard 做站点 hook / 定向 patch |
| 视频测试失败但照片通过 | 视频菜单/键路径不同，或 exemption 只对照片路径有效 | 回填视频菜单项与 `v` 读数；下一步针对视频路径找 guard/hook |
| 页面不出现 / 模块加载失败（`FX_INTEGRITY`/`FX_CAPABILITY`） | 目标/原像/表校验不匹配或 UI 注册问题 | 删除插件恢复；回填 Fenestra 日志、版本与报错；核对是否 Zf C3.01 与 v1.0.0-zf-c301 |

### Diagnostics `err` 码

| err | 含义 |
| --- | --- |
| `0x0000` | 正常（最近一次修正/回读成功） |
| `0x0021` | 写了 exemption cell=1 但 getter 回读仍为 0——下一 tick 会重试 |
| `0x0022` | 关闭恢复写 cell=0 后回读仍非 0 |

（加载阶段若 target identity / getter 原像 / descriptor 表不匹配，模块直接返回 `FX_CAPABILITY` 或 `FX_INTEGRITY`，不会创建任务或写任何东西。）
