# zf-face-priority v2.15（DRAFT PR，未上机）— Nikon Zf C3.01 / Fenestra v1.0 人脸优先

**卡文件**：`faceprio.wlm`（**127,660 B**，SHA-256 `58661ffd3502bed456cc287f8adac89b3cd3d7d05d5f174e46f94a44e8cdc42f`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-face-priority/faceprio.wlm`](../../dist/zf-face-priority/faceprio.wlm) → 复制到卡上 `A:\FENESTRA\faceprio.wlm`（**不要改名**）  
**模块 id / 卡文件名**：`faceprio`；**插件根页标题**：`Face Priority`  
**状态**：**DRAFT PR — 仅离线验证（构建、宿主测试、AArch64 编译、核心 UI 回放、反汇编/地址扫描）；未刷写、未上机、未连接相机。** 本 PR 请保持 draft，不要在真机验证前合并到 main。

> **卡格式**：卡必须是 **exFAT**。`faceprio.wlm` 文件名长 12 字符，超过 Fenestra v1.0 的 FAT32 ≤8 字符短名规则；FAT32 下会被 SFN 改写为带 `~` 的名字并跳过。  
> **Blue box 请保持 Off**：蓝框代码在 v2.8/v2.9 有 fault 史，本版未改蓝框；本 PR 不恢复/不建议打开它。

> **希望协助构建/验证这个插件？** 见 [CONTRIBUTING.md](CONTRIBUTING.md)：构建/测试环境、最需要的帮助清单、参与规则与回填模板。

## 这是什么

把 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/face-priority`（main commit `6cd9846e854aca7760653dfca06279d20bd9af1d`，GPL-3.0-only）适配为 **Fenestra v1.0 Zf C3.01** 原生常驻插件（native v4，`target zf-c301`）：

- **Registered VIP 对焦优先**：在卡上注册人脸（最多 8 槽，Z8 风格 64-D FACEGAL2 画廊 + A1A/L5 模型），REID worker 从取景 NV12 识别 VIP，通过桥接钩子在每帧提交前把主目标设到 VIP。
- **Leftmost / Rightmost**：按 SelectionList 中脸部中心 X 选最左/最右目标并安全交换 rank（不越界、不变更 SL 数量/rank 不变式）。
- **机内人脸注册 / 清除 / 槽位选择 / View face**：Priority slot 页管理 8 个槽；v2.13 起注册时用同一帧 NV12 + 候选框生成 64×64 RGB565 缩略图 sidecar（`A:\FENESTRA\FACEIMG0..7.BIN`），重启后可加载；View face 页内显示缩略图。
- **诊断**：根页 Firmware bridge 行显示钩子/寄存器状态与 REID 计数（`t` ticks / `m` matches / `s` select calls / `a` applied / `w` why + 上下文）；Priority slot 页提供 REID diag 与 v2.15 新增的 INJ diag。
- **不改固件**：所有钩子只改 RAM 指针/状态、SL rank 与 SubjectDb 选择目标，不写 NOR/NVM、不刷固件。

## 当前状态与真机数据

| 项目 | 状态 | 说明 |
| --- | --- | --- |
| v2.13 / v2.14 真机 | **已由用户真机反馈**（2027-01-01，非代理操作相机） | View face 可看图且重启后保持；v2.14 纯诊断三场景数据见下 |
| **v2.15 真机** | **未上机**（DRAFT PR） | 本版首次改变 Registered VIP 选中行为，需按 [RUNBOOK.md](RUNBOOK.md) 上机验证 |
| 离线验证 | **PASS** | WLM 127,660 B / sha256 `58661ffd…c42f`；宿主 26 项 / 21,784 断言 0 失败；AArch64 11 文件 0 告警；UI 回放 16 控件不启 pager；反汇编/地址扫描 PASS；公开 LF 源码重建逐字节一致 |

**v2.14 真机三场景（Firmware bridge 原文；用户回报）**：

| 场景 | 行原文 | 解码 | 白框落点 |
| --- | --- | --- | --- |
| VIP + 至少一名其他人同框 | `t65m42s20a0w8g3-c1` | 65 ticks / 42 matches（约 65%）/ 20 次 REQ_SELECT / a0 / w8 NO_TARGET；目标 gid3 不在 SelectionList（g3-），SL 只有 1 条 | 其他人 |
| VIP 完全不在、多个其他人 | `t197m2s275a0w13e50` | 2/197 匹配（约 1%）；最后一次 w13 REID_STALE age 50 | 其他人 |
| 仅 VIP 一人 | `t68m67s139a0w9g4` | 67/68 匹配；w9 ALREADY_PRIMARY gid4（正常） | VIP |

另外用户报告 REID diag 行显示 `c0 x0 f0 b-`，并确认是在三场景测试后、未切 Mode 时读取。源码中 `c/x/f/b` 与 `t/m` 在同一个 REID 循环累加、切 Mode 时由同一个 `reset_reid_diag()` 一起清零；`matches=42` 要求 `attempts>0`，因此二者不可能来自同一计数窗口。该矛盾仍未解释，下轮请同场不切 Mode 连续抄三行复核。

## v2.15 改了什么（仅 Registered VIP 选中路径）

v2.14 数据说明阻塞点是“worker 认出了 VIP（gid3）但 gid3 不在 SelectionList 里”——只改 SL rank 无法选中不在列表里的目标。静态取证发现 Zf 原生 **cmd6（switch_cmd=6 + direct_target_gid）** 可在构建 SelectionList 之前按 SubjectDb 组 id 直接选主目标：

- 入口校验 `FUN_410c5c1c → FUN_410c3bd0` 只在 SubjectDb 扫描槽位：要求 `state==2` 且（`all_parts_expired==0` 或 `selection_rank==2`）且 `group_id==gid`；**不检查 SelectionList**。
- `0x04150009` 进入 `FUN_410b7910` 时会先把全局输入快照 `0x0A03A0B5C8` 的 0x1B4 B 拷入 SS 工作区；源 cmd 在 `0x0A03A0B758`（+0x190），源 gid 在 `0x0A03A0B760`（+0x198）。
- v2.15 在调用原函数前按门控写源快照：**先写 gid、后写 cmd=6**，`dmb ishst` 后立即复读确认；返回后仅在仍等于注入对时恢复（**先恢复 cmd、后恢复 gid**），恢复 SS 工作区 cmd/slot/gid，并把 cmd6 写入的 SS manual reason（`0x0A04A08294`）从 2 清 0，避免自己的 `manual_yield` 误判。写前对源 switch_cmd 再复检一次。
- 门控：仅设备 commit 调用路径、仅 Mode=Registered VIP；邮箱 seqlock 有效、db 指针匹配、帧龄在 `[-2,+8]`；gid 0..25；目标槽 `group_id==gid`、`state==2`、`all_parts_expired==0`；有活跃 FaceInd 或 HeadInd 且**必须有活跃 HeadInd**；源 switch_cmd 必须为 0（自动保持；手动 2/3/6/9 等一律不碰）；human_cnt≤1 且 SS 当前 selected gid==target 时跳过。
- **已补偿项**：saved_cmd==0 时 `finish` 会把 SS 主跟踪 `0x0A04A08830` 的 0x100 B 拷到 prev-track 快照 `0x0A04A0F778`（stock cmd0 末尾会做，cmd6 会清零；与 Z8 `fp_sync_ss_post_direct_gid` 的 AUTO_KEEP 分支一致）。
- 新增 Priority slot 页第 7 行控件 **INJ diag**（总控件 16 = `FX_UI_CONTROLS(16)`，核心回放确认不启 pager；View face 页槽仍 14）：显示 `k<源cmd> i<注入次数> r<最后门控码>`。
- 未改：提权策略函数（`swap_to_primary / apply_extreme_policy / apply_gid_policy / manual_yield`，与 v2.14 逐字节相同）、Sensitivity 阈值表、REID 年龄窗 `[-2,+8]`、View face/缩略图、蓝框 4 文件与 `box_task_main`。

## 已知问题与残余风险（请先读）

1. **未上机**：v2.15 的原生 cmd6 注入是否真的让 VIP gid 进入提交的 SelectionList 并把白框/对焦移到 VIP，尚未在相机上验证。SL 追加段依据 `FUN_410b7910` 伪代码推断，不是动态实测。
2. **两项未补偿的 stock cmd!=0 副作用**（不在最初批准方案中，评审时发现并披露）：
   - 只要 `switch_cmd!=0`，stock 会把 `0x0A04A0F980` 起 **0x288 B**（16×0x28 历史表）清零；其唯一读写路径是 `FUN_410be918 → FUN_410bebfc/FUN_410beee8`，由 `FUN_410bac08` 在 msg 5/6/7 路径调用；**同一次 0x04150009 回调内不会重填**，所以该表在下次输入处理前保持空。**v2.15 不恢复它；每次注入帧都会触发。**
   - `FUN_40e25dd8` 调用的 `FUN_40e21778` 会消耗一次性标记 `DAT_a0397f1a0`；stock cmd0 在该标记为 1 时会转成 cmd4（AF_POINT），注入 cmd6 时标记被清掉但不产生该转换。**v2.15 不恢复它。**
   - 仅 prev-track 0x100 B 拷贝已在上面的 finish 补偿。
3. **FaceInd-only VIP 故意跳过**：目标组必须有活跃 HeadInd；若 VIP 只有 FaceInd，INJ diag 显示 `r5` 且不注入（Z8 上 cmd6 对 FaceInd-only 曾造成 KLT zombie 副作用；Zf 内联 cmd6 路径在已查被调函数文本中未发现 aux_track_ptr/部件状态写入，但未动态验证）。
4. **源 cmd 分布未知**：正常取景时源快照 `switch_cmd` 是否为 0 未实测（`k` 值）；若不为 0，注入会被 `r6` 跳过，需要按实际 cmd 分布放宽门控。
5. **并发写源快照竞态**：`0x0A03A0B5C8` 也由 `FUN_40e23730`（经 `FUN_40e25c20`）与 `FUN_40e21b60` 写入；注入到 orig 拷贝之间窗口极短，恢复采用“值仍匹配才写回”，撕裂缝隙会取消自己的 cmd=6；概率与影响未验证。
6. **v2.14 的 `reid diag c0 x0 f0 b-` 与 t/m 计数窗口矛盾未解释**（见上）。
7. **Loose 阈值下无 VIP 仍误匹配（2/197）未治理**：v2.15 只修“选中 VIP”通路，未改阈值/对齐/确认帧。
8. **Blue box 已知 fault 风险未解决**：保持 Blue box = Off；本版未改蓝框。
9. **资产依赖**：REID 需要卡上已有 `A:\FENESTRA\FACEMDL.BIN`（39,152 B，旧 Z8FM 模型）与 `A:\FENESTRA\FACEGAL2.BIN`（64-D 画廊，至少注册 1 人）。二者不在本仓库；缺少时状态行会指名缺项，worker 不运行。ARCINT8.BIN/L5NET.BIN 已随 dist 提供（见下）。
10. **只适用于 Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**；不兼容 Fenestra v0.x。

## 页面与诊断

- **根页 Face Priority**：8 行（Mode、Blue box、Sensitivity、Registered faces、Priority slot 页、Clear all faces、Models、Firmware bridge）。
  - Mode 选项：Off / Registered VIP / Leftmost / Rightmost。
  - Blue box 请保持 Off。
  - Sensitivity：Loose / Standard / Strict（REID 阈值 40.0% / 46.0% / 54.0%）。
- **Priority slot 二级页**：7 行（Choose slot 8 槽、Select slot、Face registration、Clear face、View face、REID diag、INJ diag）；总控件 16 ≤16 不触发 pager；View face 页槽 14。
- **Firmware bridge 行**（Registered VIP 运行中）：`t<ticks>m<matches>[r<rc>]s<select_calls>a<applied>w<why><ctx>`
  - why：2 OFF / 3 STOPPING / 4 REID_PENDING / 5 BAD_MODE / 6 BAD_LIST / 7 NOT_REFILLED / 8 NO_TARGET / 9 ALREADY_PRIMARY / 10 APPLIED / 11 POLICY_ERR / 12 MANUAL_YIELD / 13 REID_STALE / 14 FOREIGN_CALLER / 15 REID_DB。
  - 上下文：w8→`g<gid>z|-c<sl>`（`g3-` 表示 SL 无 gid3；`g3+` 表示存在）；w9→`g<gid>`；w12→`o/r/k`；w13/w15→`e<age>`；w14→`c<tag>`；w7→`c<post>p<pre>`；w6→`c<sl>`。
- **REID diag 行**：`c<attempts> x<fallback> f<fail> b<best%>`（自切 Mode 以来；b-- 表示尚无样本）。
- **INJ diag 行（v2.15 新增）**：`k<源cmd> i<注入次数> r<最后门控码>`
  - k = 最近一次 Registered VIP 提交时读到的源快照 switch_cmd（正常应为 0；`k-`=尚无提交）。
  - i = 切 Mode 以来通过全部门控并完成复验的注入次数（>0 表示注入发生）。
  - r：0 成功注入 / 1 非 REID 模式 / 2 邮箱不新鲜或 db 不一致 / 3 gid、槽位或组状态不符 / 4 无活跃脸/头部件 / 5 仅 FaceInd 无活跃 HeadInd（本版故意跳过） / 6 源 cmd≠0 / 7 单人且已是主目标 / 8 写后复验撕裂（已取消 cmd，未注入） / `r-` 尚无评估。
  - r 是“最后一次评估”的结果；多人场景 VIP 命中时理想读数 `k0 i>0 r0`。

## 需要哪些文件

| 文件 | 来源 | 放到哪 | 说明 |
| --- | --- | --- | --- |
| `faceprio.wlm` | 本仓库 `dist/zf-face-priority/faceprio.wlm`（127,660 B，SHA-256 `58661ffd…c42f`） | 卡 slot 0 的 `A:\FENESTRA\faceprio.wlm` | 插件本体；**不要改名**（模块 id 由文件名派生） |
| `ARCINT8.BIN` | 本仓库 `dist/zf-face-priority/card_files/NIKON/FACEID/ARCINT8.BIN`（106,592 B，sha256 `fc378914…e276`） | `A:\NIKON\FACEID\ARCINT8.BIN` | A1A/Z8FA v2 模型（YCX81/expeed7-models，CC BY-NC-SA 4.0 + 摄影例外） |
| `L5NET.BIN` | 本仓库 `dist/zf-face-priority/card_files/NIKON/FACEID/L5NET.BIN`（29,984 B，sha256 `3c7c777d…22c2a`） | `A:\NIKON\FACEID\L5NET.BIN` | LAND5 模型（同上许可） |
| `FACEMDL.BIN` | **未随仓库提供**（用户已有卡资产） | `A:\FENESTRA\FACEMDL.BIN` | 旧 Z8FM 39,152 B 模型，REID worker 使用；缺失则状态行提示 `need FACEMDL.BIN` |
| `FACEGAL2.BIN` / `.BAK` | **未随仓库提供** | `A:\FENESTRA\` | 8 槽人脸画廊/备份；需先注册至少 1 人 |
| `FACECFG0/1.CFG`、`FACEIMG0..7.BIN` | 插件运行/注册时自动维护 | `A:\FENESTRA\` | 配置与缩略图 sidecar；保留现有 |
| Fenestra v1.0 Zf C3.01 启动环境 | 用户已有 Fenestra v1.0.0-zf-c301（BOOT.BIN + `PORTS\P_6891ED.BIN`） | 卡 0 原有位置 | 宿主；本插件不替换 Fenestra Core/Port |
| 卡格式 | **exFAT** | — | FAT32 ≤8 短名规则会跳过 `faceprio.wlm` |

模型许可证/声明随 dist 放在 `dist/zf-face-priority/model_source_license/`（`LICENSE`、`EXCEPTIONS.md`、`NOTICE.md`）；重新分发模型必须保留它们。

## 安装、使用与回滚（摘要）

1. 确认卡为 **exFAT**，Fenestra v1.0 Zf C3.01 环境正常，备份卡内 `A:\FENESTRA\`。
2. 将 `dist/zf-face-priority/faceprio.wlm` 复制到 `A:\FENESTRA\faceprio.wlm`；核对大小 **127,660 B** 与 SHA-256 `58661ffd3502bed456cc287f8adac89b3cd3d7d05d5f174e46f94a44e8cdc42f`。
3. 若卡上缺少 `A:\NIKON\FACEID\ARCINT8.BIN` / `L5NET.BIN`，从 `dist/zf-face-priority/card_files/` 复制；确认 `FACEMDL.BIN` 和 `FACEGAL2.BIN` 已在卡上（不在仓库中）。
4. 插卡开机进入 Face Priority；确认 Models 显示 A1A+ L5+、Registered faces 显示 1/8 (gallery OK)、Blue box = Off。
5. 回归 View face 仍能显示缩略图；然后按 [RUNBOOK.md](RUNBOOK.md) 逐场景测试（每个场景前 Mode→Off→Registered VIP 清零；场景后不切 Mode 连续抄三行）。
6. **回滚**：关机取卡，换回 v2.14 `faceprio.wlm`（SHA-256 `c08437f75284326df3bf4b1367b3299ad5833106332a24162dfd2b2798a2f86a`，纯诊断）或 v2.13（`273d8b99…32e1`），或删除 `faceprio.wlm`；Blue box 保持 Off。

## 验证摘要（离线；未上机）

- 构建：`faceprio.wlm` **127,660 B**，SHA-256 `58661ffd3502bed456cc287f8adac89b3cd3d7d05d5f174e46f94a44e8cdc42f`；image 613,132 B / 4 段 / 67 重定位 / stderr 空。
- 宿主测试：26 项 / 21,784 断言 / 0 失败（新增 bridge_inject：写序+复验+恢复+prev-track 补偿、源 cmd 非 0 跳过、邮箱/DB 不一致、槽位不匹配、无部件、FaceInd-only、单人跳过/注入、并发改写不覆盖、计数清零）。
- AArch64：11 文件 `-mgeneral-regs-only -Wall -Wextra` 0 告警。
- 核心 UI 回放（WSL gcc，Fenestra v1.0 核心源码）：PASS，16 控件不启 pager，Priority slot 页 7 行含 REID diag/INJ diag，View face 页槽仍 14。
- 反汇编：embed/symbol/字符串检查全 true；`put_all_controls` 调 `ui_put_control` 16 次；dispatch 调 `zf_bridge_inj_prepare/finish`；`build_row_text` 调 `zf_bridge_inj_status`。
- 地址扫描：allocated 600,925 B / 146 候选 / Z8 专属 0。
- 公开 LF 源码重建：从 `source/zf-face-priority` 的 LF 快照重建 WLM 与 dist 逐字节一致（见 [`source/zf-face-priority/evidence/public-rebuild-check.json`](../../source/zf-face-priority/evidence/public-rebuild-check.json)）。
- 证据目录：[`source/zf-face-priority/evidence/`](../../source/zf-face-priority/README.md)。

## 本文件夹文档

| 文件 | 内容 |
| --- | --- |
| `README.md` | 本文件：功能、状态、v2.15 改动、已知问题、页面/诊断码、安装摘要 |
| [`RUNBOOK.md`](RUNBOOK.md) | 上机步骤、需要文件表、三场景测试、回填项、判定标准、回滚 |
| [`01-port-report.md`](01-port-report.md) | 移植/设计报告：静态证据、门控、补偿/残余风险、离线验收 |
| [`../../source/zf-face-priority/README.md`](../../source/zf-face-priority/README.md) | 源码目录、构建/测试命令、证据索引、许可 |
| [`../../source/zf-face-priority/PROGRESS.md`](../../source/zf-face-priority/PROGRESS.md) | 公开进度入口 |
| [`CONTRIBUTING.md`](CONTRIBUTING.md) | 协作指南：构建/测试、需要的帮助（P0 真机验证 / P1 副作用与 FaceInd-only / P2 误匹配与 c0）、PR 与证据规则、回填模板 |

## 许可

- 插件源码与 vendored 上游代码为 **GPL-3.0-only**（见仓库根 `LICENSE` 与 `source/zf-face-priority/LICENSE-z8-extended-GPL-3.0.txt`）。
- `ARCINT8.BIN` / `L5NET.BIN` 来自 `YCX81/expeed7-models`，按 **CC BY-NC-SA 4.0 + 摄影商用例外** 分发；证据/通知见 `dist/zf-face-priority/model_source_license/`，再分发必须保留 LICENSE/EXCEPTIONS/NOTICE 并注明来源。
- 构建使用 Fenestra v1.0 SDK 头文件/模块侧库，但本仓库**不包含** Fenestra SDK 源码、Nikon 固件、密钥或受保护归档。
