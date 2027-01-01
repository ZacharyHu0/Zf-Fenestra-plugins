# zf-face-priority v2.16（DRAFT PR，v2.16 未上机；v2.15 已获用户真机反馈）— Nikon Zf C3.01 / Fenestra v1.0 人脸优先

**卡文件**：`faceprio.wlm`（**128,024 B**，SHA-256 `9a123e3b7c7f5951dfc89780aad6f1ef2e1f806b40fcfe95b463561dc6ca8b5e`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-face-priority/faceprio.wlm`](../../dist/zf-face-priority/faceprio.wlm) → 复制到卡上 `A:\\FENESTRA\\faceprio.wlm`（**不要改名**）  
**模块 id / 卡文件名**：`faceprio`；**插件根页标题**：`Face Priority`  
**状态**：**DRAFT PR — v2.16 仅离线验证（构建、宿主测试、AArch64 编译、核心 + 模块 UI 主机回放、反汇编/地址扫描）；v2.16 未刷写、未上机、未连接相机。** PR #3 保持 draft，不要在真机验证前合并到 main（分支名保留历史名 `pr/zf-face-priority-v2.15-draft`）。

> **卡格式**：卡必须是 **exFAT**。`faceprio.wlm` 文件名长 12 字符，超过 Fenestra v1.0 的 FAT32 ≤8 字符短名规则；FAT32 下会被 SFN 改写为带 `~` 的名字并跳过。  
> **Blue box 请保持 Off**：蓝框代码在 v2.8/v2.9 有 fault 史，本版未改蓝框；本 PR 不恢复/不建议打开它。

> **希望协助构建/验证这个插件？** 见 [CONTRIBUTING.md](CONTRIBUTING.md)：构建/测试环境、最需要的帮助清单、参与规则与回填模板。

## 这是什么

把 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/face-priority`（main commit `6cd9846e854aca7760653dfca06279d20bd9af1d`，GPL-3.0-only）适配为 **Fenestra v1.0 Zf C3.01** 原生常驻插件（native v4，`target zf-c301`）：

- **Registered VIP 对焦优先**：在卡上注册人脸（最多 8 槽，Z8 风格 64-D FACEGAL2 画廊 + A1A/L5 模型），REID worker 从取景 NV12 识别 VIP；v2.15 起在 REID 提交路径按门控注入 Zf 原生 **cmd6**（switch_cmd=6 + direct_target_gid），让固件按 SubjectDb group_id 选主目标，不要求 VIP 已在 SelectionList。
- **Leftmost / Rightmost**：按 SelectionList 中脸部中心 X 选最左/最右目标并安全交换 rank（不越界、不变更 SL 数量/rank 不变式）。
- **机内人脸注册 / 清除 / 槽位选择 / View face**：Priority slot 页管理 8 个槽；注册时用同一帧 NV12 + 候选框生成 64×64 RGB565 缩略图 sidecar（`A:\\FENESTRA\\FACEIMG0..7.BIN`），重启后可加载；View face 页内显示缩略图。
- **诊断**：根页 Firmware bridge 行显示钩子/寄存器状态与 REID 计数（`t` ticks / `m` matches / `s` select calls / `a` applied / `w` why + 上下文）；Priority slot 页提供 REID diag 与 INJ diag。
- **不改固件**：所有钩子只改 RAM 指针/状态、SL rank 与 SubjectDb 选择目标，不写 NOR/NVM、不刷固件。

## 当前状态与真机数据

| 项目 | 状态 | 说明 |
| --- | --- | --- |
| v2.13 / v2.14 真机 | **已由用户真机反馈**（2027-01-01，非代理操作相机） | View face 可看图且重启后保持；v2.14 三场景诊断见下 |
| **v2.15 真机** | **已由用户真机反馈**（2027-01-01，四阶段 P1–P4 + 照片；非代理测量） | 详见下节与 [camera-test-20270101-v2.15.json](../../source/zf-face-priority/evidence/camera-test-20270101-v2.15.json)；P2 为强正面支持但非“每次 cmd6 必中”证明 |
| **v2.16 真机** | **未上机**（DRAFT PR） | 本版只修 Registered faces 文本缓冲 bug + 扩展 INJ diag 诊断；选择行为/门控未改 |
| 离线验证 | **PASS** | WLM 128,024 B / sha256 `9a123e3b…8b5e`；宿主 26 项 / 21,784 断言 0 失败；AArch64 11 文件 0 告警；核心 UI 回放 16 控件不启 pager；模块 UI 回放 PASS + v2.15 对照；反汇编/地址扫描 PASS；公开 LF 源码重建逐字节一致 |

### v2.15 真机四阶段（2027-01-01，用户回报 + 照片；事实记录）

用户最终确认的顺序为：P1=注册人脸后（IMG_3333/3334）→ P2=场景 1 VIP+别人（IMG_3335/3336）→ P3=场景 2 VIP 不在多人（IMG_3337/3338）→ P4=场景 3 VIP 单人（IMG_3339/3340）。

| 阶段 | 照片 | Firmware bridge | REID diag | INJ diag（v2.15 旧格式） | 观察/解读 |
| --- | --- | --- | --- | --- | --- |
| P1 注册后 | IMG_3333/3334 | `t68m58s196a0w9g2` | `c68 x0 f0 b83.5` | `k0 i0 r5` | ticks 68 / matches 58（约 85%）/ s196（REQ_SELECT）；w9 gid2 已主目标；无注入；r5 末次评估目标无活跃 HeadInd |
| P2 场景 1 VIP+别人 | IMG_3335/3336 | `t154m83s443a0w13e...`（age 被值列截断） | `c270 x0 f0 b88.0` | `k1 i314 r2` | **用户确认现场白框/对焦移动到 VIP**；i314=累计 314 次通过全部门控并完成写后复验的注入；菜单最后快照是打开菜单时旧状态 w13/r2/k1，不是新鲜帧 w9/w10 |
| P3 场景 2 VIP 不在多人 | IMG_3337/3338 | `t28m6s201a0w13e25` | `c181 x0 f0 b56.7` | `k0 i0 r2` | VIP 不在仍有 6/28 ticks 匹配（约 21%），b56.7% 高于 Standard 46%；误匹配风险仍存在；i0 无注入；r2 与末次邮箱不新鲜一致（w13 age25） |
| P4 场景 3 VIP 单人 | IMG_3339/3340 | `t80m78s251a0w9g2` | `c106 x0 f0 b88.0` | `k0 i35 r7` | 78/80 匹配；35 次已复验注入；末次 r7=单人已选；单人自然主目标，不作优先级证明 |

- **P2 证据等级**：强正面支持 / 与 v2.15 设计相符（用户现场看到白框/对焦到 VIP + INJ i314>0），但**不能写成“已证明每次原生 cmd6 都选中 VIP”**：最后快照是菜单打开时旧状态，不是新鲜帧 w9/w10；VIP 是否进入提交 SelectionList、每次 cmd6 是否必中、源 cmd 完整分布都未被这组照片证明。
- **UI bug（照片可见）**：v2.15 根页 Registered faces 在所有阶段都显示 `Standard1/8 (gallery ...`；源码根因是 `build_row_text(CTL_REGISTERED)` 复用前一行 Sensitivity 的 `char text[]`（内容 `Standard`）后直接 `text_u32` 追加数字，没有先清空缓冲。v2.16 修复。
- 照片期间未见 `UI unavailable; Retry`（但 16 控件长期安全性仍未证明）；REID 行 `x0 f0` 无回退/对齐失败；v2.14 偶发 `c0 x0 f0 b-` 本轮未复现（仍未解释）。
- `IMG_3331`（EXIF 11:46:01，旧 v2.11 的 `UI unavailable; Retry` 画面）经用户确认是旧图/发错，已排除。
- 更早的 v2.14 真机三场景（VIP+别人 `t65m42s20a0w8g3-c1`，匹配 65% 但 gid3 不在 SL；VIP 不在多人 `t197m2s275a0w13e50`，2/197；VIP 单人 `t68m67s139a0w9g4`）与 v2.13 View face 确认见 [camera-test-20270101-v2.14.json](../../source/zf-face-priority/evidence/camera-test-20270101-v2.14.json) 与 [01-port-report.md](01-port-report.md)。

## v2.16 改了什么（仅文本修复 + 诊断扩展）

1. **Registered faces 文本修复**（`src/fenestra_native.c`）：`build_row_text(CTL_REGISTERED)` 开头增加 `text_set(out, cap, "")` 清空复用缓冲；其他行/控件顺序/数量不变。模块 UI 回放在真实源码 `put_all_controls()` 路径上得到 `1/8 (gallery OK)`（不以 Standard 开头、未截断、长度 < 128 B）；同一 harness 对冻结 v2.15 源码复现 `Standard1/8 (gallery OK)`。
2. **INJ diag 扩展为紧凑格式（无空格）**（`src/zf_bridge.h/.c`、`src/fenestra_native.c`）：
   - 格式：`k<last>i<attempts>r<last>x<mask_hex>h<r5_count>s<r6_count>`
   - `k` = 最近一次 REID prepare 读到的源 switch_cmd（尚无 `k-`）；
   - `i` = 切 Mode/复位以来通过全部门控并完成写后复验的注入次数；
   - `r` = 最后一次门控结果（0 成功 / 1 非 REID / 2 邮箱或 DB / 3 gid/槽位/组 / 4 无活跃脸头 / 5 仅 FaceInd 无活跃 HeadInd / 6 源 cmd≠0 / 7 单人已选 / 8 写后复验撕裂；尚无 `r-`）；
   - `x` = 源 switch_cmd 位掩码（大写十六进制、无 0x；bit n=源 cmd n，仅在 REID mode 检查通过后记录，n<32；从未见过 `x0`）；
   - `h` = r5（无活跃 HeadInd）拒绝计数；`s` = r6（源 cmd≠0，含写前复检）拒绝计数。
   - 例：`k0i314r0x15h2s7` = 末次源 cmd 0，累计 314 次成功注入，末次成功，见过源 cmd 0/2/4（0x15），累计 2 次 r5、7 次 r6。
   - v2.15 旧格式为 `k<last> i<attempts> r<last>`（有空格、无 x/h/s）；看到旧格式说明还在跑 v2.15。
   - 桥 ctx/diag 新增 `inj_rej_head / inj_rej_src_cmd / inj_cmd_mask`；reset、set_mode 变化、inj_status(NULL) 清零，inj_status 读取；`reid_ui_sig_t` 纳入三个字段以触发 UI 刷新。
3. **未改**：提权策略函数（`swap_to_primary / apply_extreme_policy / apply_gid_policy / manual_yield`，与 v2.15 逐字节相同）、Sensitivity 阈值表、REID 年龄窗 `[-2,+8]`、HeadInd 门控（FaceInd-only 仍 r5 跳过）、源 cmd==0 门控（不放开 cmd1）、单人已选跳过、写/恢复协议、View face/缩略图、蓝框 4 文件与 `box_task_main`。

## 已知问题与残余风险（请先读）

1. **v2.16 未上机**：根页 Registered faces 修复后的实际显示、紧凑 INJ diag 在值列的可读性、View face 回归，均需真机确认。v2.15 的四阶段结果不等于 v2.16 已上机。
2. **P2 缺少新鲜帧 w9/w10**：菜单内最后快照 `w13/r2/k1` 是打开菜单时读取的旧状态；不能据 P2 推断每次 cmd6 都选中 VIP 或 VIP 已进入提交 SL。
3. **P3 误匹配未治理**：VIP 不在多人仍 6/28 匹配（~21%）、b56.7% > Standard 46%；v2.16 未改阈值/对齐/确认帧。
4. **两项未补偿的 stock cmd!=0 副作用**（v2.15/v2.16 相同）：
   - 只要 `switch_cmd!=0`，stock 清零 `0x0A04A0F980` 起 **0x288 B**（16×0x28 历史表）；唯一读写路径 `FUN_410be918 → FUN_410bebfc/FUN_410beee8`（由 `FUN_410bac08` 在 msg 5/6/7 路径调用），同一次 `0x04150009` 回调不重填；**每注入帧触发，v2.16 不恢复**。
   - `FUN_40e21778` 消耗一次性标记 `DAT_a0397f1a0`；stock cmd0 在标记=1 时会转 cmd4（AF_POINT），注入 cmd6 时标记被清但不产生该转换；**v2.16 不恢复**。
   - 仅 prev-track 0x100 B 拷贝已在 finish 补偿（`saved_cmd==0` 时 `0x0A04A08830 → 0x0A04A0F778`）。
5. **FaceInd-only VIP 故意跳过**：目标组必须有活跃 HeadInd；只有 FaceInd 时 INJ diag 显示 r5（v2.16 用 h 计数累计）；Zf 内联 cmd6 路径对 FaceInd-only 是否安全未动态验证，本版不放开。
6. **源 cmd 分布未知**：正常取景源 `switch_cmd` 是否为 0 未实测；v2.16 的 `x`/`s` 正是为收集分布；本版不放开 cmd1 或手动 cmd。
7. **并发写源快照竞态**：`0x0A03A0B5C8` 也由 `FUN_40e23730`（经 `FUN_40e25c20`）与 `FUN_40e21b60` 写入；注入到 orig 拷贝窗口极短，恢复仅“值仍匹配才写回”，撕裂会取消自己的 cmd=6；概率/影响未量化。
8. **v2.14 `reid diag c0 x0 f0 b-` 与 t/m 矛盾未解释**（v2.15 照片中未复现，仍保留观察项）。
9. **Blue box 已知 fault 风险未解决**：保持 Blue box = Off；本版未改蓝框。
10. **资产依赖**：REID 需要卡上已有 `A:\\FENESTRA\\FACEMDL.BIN`（39,152 B 旧 Z8FM 模型）与 `A:\\FENESTRA\\FACEGAL2.BIN`（64-D 画廊，至少注册 1 人）。二者不在本仓库；`ARCINT8.BIN`/`L5NET.BIN` 随 dist 提供（见下）。
11. **只适用于 Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**；不兼容 Fenestra v0.x。

## 页面与诊断

- **根页 Face Priority**：8 行（Mode、Blue box、Sensitivity、Registered faces、Priority slot 页、Clear all faces、Models、Firmware bridge）。
  - Mode：Off / Registered VIP / Leftmost / Rightmost。
  - Blue box 保持 Off。
  - Sensitivity：Loose / Standard / Strict（REID 阈值 40.0% / 46.0% / 54.0%）。
  - Registered faces：v2.16 起应显示如 `1/8 (gallery OK)`（不再有 Standard 前缀/截断）。
- **Priority slot 二级页**：7 行（Choose slot 8 槽、Select slot、Face registration、Clear face、View face、REID diag、INJ diag）；总控件 16 ≤16 不触发 pager；View face 页槽 14。
- **Firmware bridge 行**（Registered VIP 运行中）：`t<ticks>m<matches>[r<rc>]s<select_calls>a<applied>w<why><ctx>`
  - why：2 OFF / 3 STOPPING / 4 REID_PENDING / 5 BAD_MODE / 6 BAD_LIST / 7 NOT_REFILLED / 8 NO_TARGET / 9 ALREADY_PRIMARY / 10 APPLIED / 11 POLICY_ERR / 12 MANUAL_YIELD / 13 REID_STALE / 14 FOREIGN_CALLER / 15 REID_DB。
  - 上下文：w8→`g<gid>z|-c<sl>`；w9→`g<gid>`；w12→`o/r/k`；w13/w15→`e<age>`；w14→`c<tag>`；w7→`c<post>p<pre>`；w6→`c<sl>`。
- **REID diag 行**：`c<attempts> x<fallback> f<fail> b<best%>`（切 Mode 清零；`b--` 无样本）。
- **INJ diag 行（v2.16）**：`k<last>i<attempts>r<last>x<mask_hex>h<r5_count>s<r6_count>`（无空格；含义见上节；旧 v2.15 为 `k… i… r…`）。

## 需要哪些文件

| 文件 | 来源 | 放到哪 | 说明 |
| --- | --- | --- | --- |
| `faceprio.wlm` | 本仓库 `dist/zf-face-priority/faceprio.wlm`（128,024 B，SHA-256 `9a123e3b…8b5e`） | 卡 slot 0 的 `A:\\FENESTRA\\faceprio.wlm` | 插件本体；**不要改名**（模块 id 由文件名派生） |
| `ARCINT8.BIN` | 本仓库 `dist/zf-face-priority/card_files/NIKON/FACEID/ARCINT8.BIN`（106,592 B，sha256 `fc378914…e276`） | `A:\\NIKON\\FACEID\\ARCINT8.BIN` | A1A/Z8FA v2 模型（YCX81/expeed7-models，CC BY-NC-SA 4.0 + 摄影例外） |
| `L5NET.BIN` | 本仓库 `dist/zf-face-priority/card_files/NIKON/FACEID/L5NET.BIN`（29,984 B，sha256 `3c7c777d…22c2a`） | `A:\\NIKON\\FACEID\\L5NET.BIN` | LAND5 模型（同上许可） |
| `FACEMDL.BIN` | **未随仓库提供**（用户已有卡资产） | `A:\\FENESTRA\\FACEMDL.BIN` | 旧 Z8FM 39,152 B 模型，REID worker 使用；缺失时状态行提示 `need FACEMDL.BIN` |
| `FACEGAL2.BIN` / `.BAK` | **未随仓库提供** | `A:\\FENESTRA\\` | 8 槽画廊/备份；需先注册至少 1 人 |
| `FACECFG0/1.CFG`、`FACEIMG0..7.BIN` | 插件运行/注册时自动维护 | `A:\\FENESTRA\\` | 配置与缩略图 sidecar；保留现有 |
| Fenestra v1.0 Zf C3.01 启动环境 | 用户已有 Fenestra v1.0.0-zf-c301（BOOT.BIN + `PORTS\\P_6891ED.BIN`） | 卡 0 原有位置 | 宿主；本插件不替换 Core/Port |
| 卡格式 | **exFAT** | — | FAT32 ≤8 短名规则会跳过 `faceprio.wlm` |

模型许可证/声明随 dist 放在 `dist/zf-face-priority/model_source_license/`（`LICENSE`、`EXCEPTIONS.md`、`NOTICE.md`）；重新分发必须保留。

## 安装、使用与回滚（摘要）

1. 确认卡为 **exFAT**，Fenestra v1.0 Zf C3.01 环境正常，备份卡内 `A:\\FENESTRA\\`。
2. 将 `dist/zf-face-priority/faceprio.wlm` 复制到 `A:\\FENESTRA\\faceprio.wlm`；核对大小 **128,024 B** 与 SHA-256 `9a123e3b7c7f5951dfc89780aad6f1ef2e1f806b40fcfe95b463561dc6ca8b5e`。
3. 若卡上缺少 `A:\\NIKON\\FACEID\\ARCINT8.BIN` / `L5NET.BIN`，从 `dist/zf-face-priority/card_files/` 复制；确认 `FACEMDL.BIN` 与 `FACEGAL2.BIN` 已在卡上。
4. 插卡开机进入 Face Priority；确认 Models 显示 A1A+ L5+、Registered faces 显示 `1/8 (gallery OK)`（无 Standard 前缀）、Blue box = Off。
5. 回归 View face 仍 Open；然后按 [RUNBOOK.md](RUNBOOK.md) 逐场景测试（每场景前 Mode→Off→Registered VIP 清零；场景后不切 Mode 连续抄三行）。
6. **回滚**：关机取卡，换回 v2.15 `faceprio.wlm`（SHA-256 `58661ffd3502bed456cc287f8adac89b3cd3d7d05d5f174e46f94a44e8cdc42f`）或 v2.14（`c08437f7…f86a`）/v2.13（`273d8b99…32e1`），或删除 `faceprio.wlm`；Blue box 保持 Off。

## 验证摘要（v2.16 离线；v2.16 未上机）

- 构建：`faceprio.wlm` **128,024 B**，SHA-256 `9a123e3b7c7f5951dfc89780aad6f1ef2e1f806b40fcfe95b463561dc6ca8b5e`；image 613,532 B / 4 段 / 67 重定位 / stderr 空。
- 宿主测试：26 项 / 21,784 断言 / 0 失败（新增 v2.16 断言：`inj_cmd_mask` 1→5、`rej_src_cmd=1`、`rej_head=1`、reset/set_mode/NULL 清零）。
- AArch64：11 文件 `-mgeneral-regs-only -Wall -Wextra` 0 告警。
- 核心 UI 回放（WSL gcc，Fenestra v1.0 核心源码）：PASS，16 控件不启 pager，Priority slot 页 7 行含 REID/INJ diag，View face 页槽仍 14。
- 模块 UI 回放（同一环境编译真实 `fenestra_native.c` 的 `put_all_controls()` 路径）：PASS；行序不变，Sensitivity=`Standard`，Registered faces=`1/8 (gallery OK)`（无 Standard 前缀、未截断），INJ diag=`k0i314r0x15h2s7`；同一 harness 对冻结 v2.15 源码复现 `Standard1/8 (gallery OK)` 与 `k0 i314 r0`。
- 反汇编：embed/symbol/字符串检查全 true；`put_all_controls` 调 `ui_put_control` 16 次；dispatch 调 `zf_bridge_inj_prepare/finish`；`build_row_text` 调 `zf_bridge_inj_status`。
- 地址扫描：allocated 601,001 B / 146 候选 / Z8 专属 0。
- 公开 LF 源码重建：从 `source/zf-face-priority` 的 LF 快照重建 WLM 与 dist 逐字节一致（见 [`source/zf-face-priority/evidence/public-rebuild-check.json`](../../source/zf-face-priority/evidence/public-rebuild-check.json)）。
- 证据目录：[`source/zf-face-priority/evidence/`](../../source/zf-face-priority/README.md)。

## 本文件夹文档

| 文件 | 内容 |
| --- | --- |
| `README.md` | 本文件：功能、状态、v2.15 真机四阶段、v2.16 修复/诊断、已知问题、诊断码、安装摘要 |
| [`RUNBOOK.md`](RUNBOOK.md) | 上机步骤、需要文件表、三场景测试、回填项、判定标准、回滚 |
| [`01-port-report.md`](01-port-report.md) | 移植/设计报告：静态证据、门控、补偿/残余风险、v2.16 离线验收 |
| [`../../source/zf-face-priority/README.md`](../../source/zf-face-priority/README.md) | 源码目录、构建/测试命令、证据索引、许可 |
| [`../../source/zf-face-priority/PROGRESS.md`](../../source/zf-face-priority/PROGRESS.md) | 公开进度入口 |
| [`CONTRIBUTING.md`](CONTRIBUTING.md) | 协作指南：构建/测试、需要的帮助（P0 真机验证 / P1 副作用与 FaceInd-only / P2 误匹配与 c0）、PR 与证据规则、回填模板 |

## 许可

- 插件源码与 vendored 上游代码为 **GPL-3.0-only**（见仓库根 `LICENSE` 与 `source/zf-face-priority/LICENSE-z8-extended-GPL-3.0.txt`）。
- `ARCINT8.BIN` / `L5NET.BIN` 来自 `YCX81/expeed7-models`，按 **CC BY-NC-SA 4.0 + 摄影商用例外** 分发；证据/通知见 `dist/zf-face-priority/model_source_license/`，再分发必须保留 LICENSE/EXCEPTIONS/NOTICE 并注明来源。
- 构建使用 Fenestra v1.0 SDK 头文件/模块侧库，但本仓库**不包含** Fenestra SDK 源码、Nikon 固件、密钥或受保护归档。
