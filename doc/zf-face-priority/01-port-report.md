# zf-face-priority v2.16 移植/设计报告（DRAFT PR；v2.16 未上机，v2.15 已获用户真机反馈）

日期：2027-01-01  
状态：**v2.16 离线验证（构建/宿主/核心+模块 UI 回放/静态）通过；v2.16 未刷写、未上机。**  
成品：`dist/zf-face-priority/faceprio.wlm`（128,024 B，SHA-256 `9a123e3b7c7f5951dfc89780aad6f1ef2e1f806b40fcfe95b463561dc6ca8b5e`）

## 1. 上游与目标

- 上游：YCX81/z8-extended @ `6cd9846e854aca7760653dfca06279d20bd9af1d`，`modules/face-priority`（GPL-3.0-only）；模型 `ARCINT8.BIN` / `L5NET.BIN` 来自 YCX81/expeed7-models（CC BY-NC-SA 4.0 + 摄影商用例外）。
- 目标：Fenestra v1.0.0-zf-c301（commit `be60ed0cbd80f2053021be73543f084c648e437e`）/ Nikon Zf C3.01（module identity `6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08`），native v4，entry_abi=2，resident，module id `faceprio`。
- 架构：27 条 CV 模式下 `record+0x20` 构造器（stock `0x40FAEB60`）在 `zf_bridge_poll()` 校验后替换为 `zf_bridge_ctor_hook`；构造新 cv_self 后把 `[cv_self+0x40]` 原子 CAS 到 `zf_bridge_hook_entry`（stock `0x410B7910`，SS 回调）。钩子对 `msg 0x04150009`（REQ_SELECT）在调用原函数后按模式修改 `0x0A03CDBAE0` 的 0xB84 B SelectionList，或用 v2.15 的 cmd6 注入；LR 门控只允许 commit 调用者（`0x40FB0E78`）。
- SubjectDb 指针槽 `0x0A03CDCE98`；frame_id 位于 `db+0x844`（静态证实）；SelectionList：count@+0（1..32）+ 32×0x5C 条目（action_mode+0x00、group_id+0x04、input_cat+0x30、selection_rank+0x38、selected_part_cat+0x3C、priority_flag+0x50）。

## 2. 已真机确认的历史（v2.13 / v2.14 / v2.15）

### 2.1 v2.13 / v2.14（用户回报，非代理测量）

- v2.13：View face 缩略图修复在真机确认（可看图、重启后保持）。
- v2.14（纯诊断）三场景用户真机数据（[`evidence/camera-test-20270101-v2.14.json`](../../source/zf-face-priority/evidence/camera-test-20270101-v2.14.json)）：

| 场景 | Firmware bridge 行 | 解码 | 白框 |
| --- | --- | --- | --- |
| VIP + 其他人 | `t65m42s20a0w8g3-c1` | 65 ticks / 42 matches（65%）/ 20 REQ_SELECT / a0 / w8 NO_TARGET；gid3 不在 SL（g3-），SL count=1 | 其他人 |
| VIP 不在、多人 | `t197m2s275a0w13e50` | 2/197 matches（1%）；w13 REID_STALE age50 | 其他人 |
| 仅 VIP | `t68m67s139a0w9g4` | 67/68 matches；w9 ALREADY_PRIMARY gid4 | VIP |

### 2.2 v2.15 真机四阶段（2027-01-01，用户回报 + 照片）

证据：[`evidence/camera-test-20270101-v2.15.json`](../../source/zf-face-priority/evidence/camera-test-20270101-v2.15.json)。用户最终确认顺序 P1=注册后 → P2=场景 1 VIP+别人 → P3=场景 2 VIP 不在多人 → P4=场景 3 VIP 单人。

| 阶段 | 照片 | Firmware bridge | REID diag | INJ diag（v2.15 旧格式） | 现场观察/解读 |
| --- | --- | --- | --- | --- | --- |
| P1 注册后 | IMG_3333/3334 | `t68m58s196a0w9g2` | `c68 x0 f0 b83.5` | `k0 i0 r5` | ticks 68 / matches 58（约 85%）/ s196（REQ_SELECT）；w9 gid2 已是主目标；i0 无注入；r5 末次评估无活跃 HeadInd |
| P2 场景 1 VIP+别人 | IMG_3335/3336 | `t154m83s443a0w13e...`（age 截断） | `c270 x0 f0 b88.0` | `k1 i314 r2` | **用户确认白框/对焦到 VIP**；i314=累计通过门控并完成写后复验的注入；最后菜单快照 w13/r2/k1 是旧状态，不是新鲜帧 w9/w10 |
| P3 场景 2 VIP 不在多人 | IMG_3337/3338 | `t28m6s201a0w13e25` | `c181 x0 f0 b56.7` | `k0 i0 r2` | VIP 不在仍 6/28 ticks 匹配（~21%），b56.7% > Standard 46%；误匹配风险仍存在；i0 无注入；r2 与末次邮箱不新鲜一致 |
| P4 场景 3 VIP 单人 | IMG_3339/3340 | `t80m78s251a0w9g2` | `c106 x0 f0 b88.0` | `k0 i35 r7` | 78/80 匹配；i35=35 次已复验注入；末次 r7=单人已选；单人自然主目标，不作优先级证明 |

- **P2 的口径**：强正面支持 / 与 v2.15 设计相符（用户现场看到白框/对焦到 VIP + i314>0），但不能写成“每次原生 cmd6 都选中 VIP”；缺少新鲜帧 w9/w10，不能证明 VIP 进入提交 SelectionList 或推断源 cmd 分布（菜单里 k1 只观测一次）。
- **P3**：VIP 不在仍有误匹配（6/28、b56.7%），v2.16 未改阈值/确认帧；这是独立后续任务。
- **P4**：单人自然主目标，不作为优先级证明。
- **P1**：r5 只说明末次评估目标无活跃 HeadInd，不推断 VIP 永远 FaceInd-only。
- **UI bug**：所有根页 Registered faces 显示 `Standard1/8 (gallery ...`；源码根因为 `build_row_text(CTL_REGISTERED)` 复用前一行 Sensitivity 的 `text[]` 后未清空便追加数字；v2.16 修复。
- 照片期间未见 `UI unavailable; Retry`（长期安全性未证明）；REID `x0 f0` 无回退/对齐失败；v2.14 `c0 x0 f0 b-` 本轮未复现（仍未解释）；`IMG_3331`（11:46:01，旧 v2.11 画面）用户确认已排除。

## 3. v2.15 静态取证与设计（v2.16 未改）

### 3.1 原生 cmd6 路径（强证据）

- `FUN_410b7910` case `0x04150009` 内 switch(cmd) case 6：读 `DAT_a04a0f524`（SS+0x882C，`0x0A04A0F524`）作为 direct_target_gid，调用 `FUN_410c5c1c` 校验。
- `FUN_410c5c1c`（原指令 `0x410c5c1c..0x410c5ca0`）：拒绝越界 gid；调 `FUN_410c3bd0(db,gid)` 扫描槽 0..25，找 `state(+0x54)==2` 且（`all_parts_expired(+0x2e)==0` 或 `selection_rank(+0x34)==2`）且 `group_id(+0x30)==gid` 的组；通过时 gid 保持不变，失败置 -1。**全程不检查 SelectionList。**
- 通过后代码写选中项（action_mode=2、group_id=gid、+0x38=2），并把该 gid 当主候选参与 SL 构建（伪代码行 681/790-810/1012/1135-1161）。cmd6 分支不调用 `FUN_410c5a98`，不置 SS_HELPER+0x138 手动 latch。
- SL 入列/成为 PRIMARY 依赖隐式参数与标记，属伪代码推断；P2 缺少新鲜帧 w9/w10，真机尚未闭合。

### 3.2 注入点（强证据）

- 入口先执行 `thunk_FUN_40e25dd8(&DAT_a04a0f38c)`，把全局快照 `0x0A03A0B5C8` 的 0x1B4 B 拷到 SS 工作区 `0x0A04A0F38C`。`FUN_40e25dd8` 原指令：`x21=0x0A03A0B350`，`x20=x21+0x278=0x0A03A0B5C8`，`cmd=[x21,#0x408]=0x0A03A0B758`。
- `FUN_40e23730` 写源快照：switch_cmd=+0x190（`0x0A03A0B758`）、switch_slot=+0x194、direct_target_gid=+0x198（`0x0A03A0B760`）；拷贝后落到 SS `0x0A04A0F51C/520/524`。

### 3.3 v2.15 改法（v2.16 保留）

- 设备 dispatch 在 REID 模式、commit 调用者路径、`sl_raw==0x0A03CDBAE0` 时，调用原函数前执行 `zf_bridge_inj_prepare()`：
  - 门控：邮箱 seqlock 有效 + db 指针匹配 + 年龄 `[-2,+8]`；gid 0..25；目标槽 `group_id==gid`、ACTIVE、`all_parts_expired==0`；有活跃 FaceInd 或 HeadInd；**必须有活跃 HeadInd**（FaceInd-only 记 r5 跳过）；源 `switch_cmd==0`（并在 26 组扫描后立刻复检）；`human_cnt<=1 && pre_sel_gid==gid` 跳过（r7）。
  - 写序：保存 src cmd/slot/gid → 写 `gid` → `dmb ishst` → 写 `cmd=6` → `dmb ishst` → 复读两者；不一致则若 cmd 仍为 6 写回 saved_cmd 并返回 r8。成功 armed=1、attempts++。
- 原函数返回后 `zf_bridge_inj_finish()`：若源 cmd==6 且 gid==target → 先写回 saved_cmd，再写回 saved_gid；恢复 SS 工作 cmd/slot/gid；若 SS manual reason（`0x0A04A08294`）==2 清 0；**当 saved_cmd==0 时把 SS 主跟踪 `0x0A04A08830` 的 0x100 B（64×u32）拷到 prev-track 快照 `0x0A04A0F778`**（补偿被 cmd6 清零的 stock cmd0 拷贝；同 Z8 `fp_sync_ss_post_direct_gid` AUTO_KEEP 分支）。
- 其余原策略（manual_yield 门控、apply_gid_policy、apply_extreme_policy、swap_to_primary）与阈值/年龄窗未改，逐字节校验。

### 3.4 未补偿的 stock cmd!=0 副作用（明确披露，v2.16 未改）

- stock 入口在 `switch_cmd!=0` 时清零 `0x0A04A0F980` 起 0x288 B（16×0x28 历史表）。其唯一读写路径为 `FUN_410bebfc/FUN_410beee8`（经 `FUN_410be918` 调用；`FUN_410be918` 由 `FUN_410bac08` 在 msg 5/6/7 路径调用）。`FUN_410b7910` 在同一次 `0x04150009` 回调后面不再调用它们，因此该表在下次输入处理前保持空。v2.15/v2.16 **不恢复**，每次注入帧都会清零。
- `FUN_40e25dd8` 调用 `FUN_40e21778()`：读取并清零一次性标记 `DAT_a0397f1a0`（writer `FUN_40e23730` line 648 置 1）。stock cmd0 在该标记为 1 且 cmd==0 时会把 cmd 转为 4（AF_POINT）；注入 cmd6 时该标记被消耗但不产生此转换。v2.15/v2.16 **不恢复**。
- 仅 prev-track 0x100 B 已补偿（§3.3）。

## 4. v2.16 改了什么

1. **Registered faces 文本缓冲修复**：`build_row_text(CTL_REGISTERED)` 先 `text_set(out, cap, "")`；修复 v2.15 照片中的 `Standard1/8 (gallery ...`。未改其他行、控件顺序/数量（16 控件 ≤ FX_UI_CONTROLS(16)，不启 pager，View face 页槽 14）。
2. **INJ diag 扩展**：格式改为无空格 `k<last>i<attempts>r<last>x<mask_hex>h<r5_count>s<r6_count>`：
   - `k` 最近源 cmd；`i` 已复验注入次数；`r` 末次门控码（0–8；`r-` 未评估）；
   - `x` 源 switch_cmd 位掩码（大写 hex 无 0x；bit n=源 cmd n；mode 检查通过后记录，n<32；无则 0）；
   - `h` r5（无活跃 HeadInd）计数；`s` r6（源 cmd≠0，含写前复检）计数。
   - 桥 ctx/diag 增加 `inj_rej_head/inj_rej_src_cmd/inj_cmd_mask`；reset/set_mode 变化/inj_status(NULL) 清零，inj_status 读取；UI 刷新签名纳入三字段。
   - 旧 v2.15 格式为 `k<last> i<attempts> r<last>`（有空格，无 x/h/s）。
3. **未改**：提权策略函数、阈值、年龄窗、HeadInd/源 cmd==0/单人跳过门控、写/恢复协议、View face/缩略图、蓝框 4 文件与 box_task_main。v2.16 不放开 FaceInd-only，也不放开 cmd1。

## 5. 离线验收（v2.16）

| 检查 | 结果 | 证据 |
| --- | --- | --- |
| 构建 | `faceprio.wlm` 128,024 B，SHA-256 `9a123e3b…8b5e`；image 613,532 B / 4 段 / 67 重定位 / stderr 0 | [`../source/zf-face-priority/evidence/build_receipt.json`](../../source/zf-face-priority/evidence/build_receipt.json)、[`module.json`](../../source/zf-face-priority/evidence/module.json) |
| 宿主测试 | 26 项 / 21,784 断言 / 0 失败；新增 mask 1→5、rej_src_cmd=1、rej_head=1、reset/set_mode/NULL 清零断言 | [`host-tests.txt`](../../source/zf-face-priority/evidence/host-tests.txt) |
| AArch64 | 11 文件 PASS，0 告警 | [`a64-compile.txt`](../../source/zf-face-priority/evidence/a64-compile.txt) |
| 核心 UI 回放 | PASS：16 控件不启 pager；Priority slot 页 7 行；View face 页槽 14 | [`ui-harness.txt`](../../source/zf-face-priority/evidence/ui-harness.txt) |
| 模块 UI 回放 | 真实 `fenestra_native.c` `put_all_controls` 路径 PASS：`Sensitivity=[Standard]`、`Registered faces=[1/8 (gallery OK)]`、`INJ diag=[k0i314r0x15h2s7]`；冻结 v2.15 对照复现 `Standard1/8 (gallery OK)` 与 `k0 i314 r0` | [`ui-harness.txt`](../../source/zf-face-priority/evidence/ui-harness.txt) |
| 反汇编 | embed/symbol/字符串全 true；`put_all_controls` 调 `ui_put_control` 16 次；dispatch 调 `inj_prepare/finish`；`build_row_text` 调 `inj_status`；立即数 0xB758/0xF51C/0x8294/0x66C 存在 | [`disasm.txt`](../../source/zf-face-priority/evidence/disasm.txt) |
| 地址扫描 | allocated 601,001 B / 146 候选 / Z8 专属 0 | [`address-scan.txt`](../../source/zf-face-priority/evidence/address-scan.txt) |
| 公开 LF 重建 | 从 LF 快照重建 WLM 逐字节一致；宿主测试同样 26/21784 通过；tools 含更新后的 `host_test.c` | [`public-rebuild-check.json`](../../source/zf-face-priority/evidence/public-rebuild-check.json)、[`source-hashes-lf.json`](../../source/zf-face-priority/evidence/source-hashes-lf.json) |
| 源快照 | 80 文件；相对 v2.15 仅改 `fenestra_native.c`、`zf_bridge.c`、`zf_bridge.h`；策略函数/阈值/年龄窗/蓝框 4 文件与 box_task_main 未变 | 见验证收据 |
| 上机 | **v2.16 未刷写、未上机**；v2.15 用户真机四阶段见 §2.2 | — |

## 6. 事实 / 推断 / 未知

**事实（可复核）**：
- v2.13/v2.14/v2.15 用户真机回报与照片（§2）；View face 修复确认；v2.15 P2 现场白框到 VIP + i314>0，P3 6/28 误匹配 b56.7，P4 i35/r7。
- Zf cmd6 校验只查 SubjectDb（`FUN_410c5c1c/FUN_410c3bd0` 原指令）；源快照字段/拷贝地址（`FUN_40e25dd8/FUN_40e23730`）；cmd6 不调用 `FUN_410c5a98`。
- Registered faces 前缀/截断与 v2.15 源码未清空 `text[]` 对应；v2.16 修复后模块 UI harness 与 v2.15 对照输出不同。
- v2.16 离线验证与公开 LF 重建结果（§5）；旧交付哈希未变。

**推断（未上机证实）**：
- v2.16 相机上根页 Registered faces 显示 `1/8 (gallery OK)` 等（真实源码 `put_all_controls` 主机路径 + 字串 <128 B；仍需上机确认值列渲染）。
- P2 的 i314 + 用户现场观察共同支持 v2.15 cmd6 路线有效，但不能推出“每次 cmd6 必中”或“VIP 必进提交 SL”。
- cmd6 成功后目标 gid 的 0x5C 选中项进入 SelectionList/PRIMARY 依据伪代码推断；P2 缺新鲜帧 w9/w10 尚未闭合。

**未知（必须上机/后续）**：
- v2.16 真机页面（Registered faces、紧凑 INJ diag 值列）与 View face 回归。
- 正常取景源 cmd（k/x/s）；r5/r6 频率；P2 新鲜帧 w9/w10 与提交 SL。
- 未补偿副作用（0x288 B 历史表清零、`DAT_a0397f1a0` 消耗）长期影响。
- P3 误匹配治理；16 控件长期 UI 稳定性；v2.14 c0 矛盾原因。

## 7. 下一步判定树

- v2.16 根页 Registered faces 无 Standard 前缀并显示 `1/8 (gallery OK)` → 文本修复真机确认。
- 场景 1 白框到 VIP + INJ `i>0 r0` + 新鲜帧 bridge `w9/w10` 且 gid 在 SL → 路线继续获强支持；下一步稳定化、P3 误匹配治理、手动让权 lease。
- `i>0 r0` 但 bridge 仍 `w8` 且目标 gid 不在 SL → SL 追加推断不成立；查 SL 构建器过滤条件。
- `r5` / `h` 增长 → 目标无活跃 HeadInd；单独评估 Zf cmd6 FaceInd-only 安全性后再决定是否放开。
- `r6` / `s` 增长或 `x` 非 0 → 按实际源 cmd 分布设计门控（保留手动 2/3/6/9 不碰）。
- `r2/r3/w12` → 分别查邮箱/DB、槽位/组、manual_yield；`r7` 单人正常跳过。
- 插件异常/掉线/花屏 → 立即回滚 v2.15/v2.14/v2.13，Blue box 保持 Off。

## 8. 证据索引

- 公开证据：[`../../source/zf-face-priority/evidence/`](../../source/zf-face-priority/evidence/verification.json)（`verification.json`、`camera-test-20270101-v2.14.json`、`camera-test-20270101-v2.15.json`、`build_receipt.json`、`host-tests.txt`、`a64-compile.txt`、`ui-harness.txt`、`disasm.txt`、`address-scan.txt`、`public-rebuild-check.json`、`source-hashes-lf.json`）。
- 源码与构建命令：[`../../source/zf-face-priority/README.md`](../../source/zf-face-priority/README.md)。
- 上机步骤与回填：[`RUNBOOK.md`](RUNBOOK.md)；协作：[CONTRIBUTING.md](CONTRIBUTING.md)。
- 本地完整历史报告/证据 80 文件源码冻结副本不随公开仓库提供；公开仓库只收录当前 v2.16 源码与证据子集。
