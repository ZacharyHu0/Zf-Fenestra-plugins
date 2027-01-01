# zf-face-priority v2.15 移植/设计报告（DRAFT PR）

日期：2027-01-01  
状态：**离线验证（构建/宿主/UI 回放/静态）通过；未刷写、未上机。**  
成品：`dist/zf-face-priority/faceprio.wlm`（127,660 B，SHA-256 `58661ffd3502bed456cc287f8adac89b3cd3d7d05d5f174e46f94a44e8cdc42f`）

## 1. 上游与目标

- 上游：YCX81/z8-extended @ `6cd9846e854aca7760653dfca06279d20bd9af1d`，`modules/face-priority`（GPL-3.0-only）；模型 `ARCINT8.BIN` / `L5NET.BIN` 来自 YCX81/expeed7-models（CC BY-NC-SA 4.0 + 摄影商用例外）。
- 目标：Fenestra v1.0.0-zf-c301（commit `be60ed0cbd80f2053021be73543f084c648e437e`）/ Nikon Zf C3.01（module identity `6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08`），native v4，entry_abi=2，resident，module id `faceprio`。
- 架构：27 条 CV 模式下 `record+0x20` 构造器（stock `0x40FAEB60`）在 `zf_bridge_poll()` 校验后替换为 `zf_bridge_ctor_hook`，构造新 cv_self 后把 `[cv_self+0x40]` 原子 CAS 到 `zf_bridge_hook_entry`（stock `0x410B7910`，SS 回调）。钩子对 `msg 0x04150009`（REQ_SELECT）在调用原函数后按模式修改 `0x0A03CDBAE0` 的 0xB84 B SelectionList，或用 v2.15 的 cmd6 注入；LR 门控只允许 commit 调用者（`0x40FB0E78`）。
- SubjectDb 指针槽 `0x0A03CDCE98`；frame_id 位于 `db+0x844`（静态证实）；SelectionList：count@+0（1..32）+ 32×0x5C 条目（action_mode+0x00、group_id+0x04、input_cat+0x30、selection_rank+0x38、selected_part_cat+0x3C、priority_flag+0x50）。

## 2. 已真机确认的历史（v2.13 / v2.14）

- v2.13：View face 缩略图修复在真机确认（可看图、重启后保持）。
- v2.14（纯诊断）三场景用户真机数据（非代理测量，证据 [`../source/zf-face-priority/evidence/camera-test-20270101-v2.14.json`](../../source/zf-face-priority/evidence/camera-test-20270101-v2.14.json)）：

| 场景 | Firmware bridge 行 | 解码 | 白框 |
| --- | --- | --- | --- |
| VIP + 其他人 | `t65m42s20a0w8g3-c1` | 65 ticks / 42 matches（65%）/ 20 REQ_SELECT / a0 / w8 NO_TARGET；gid3 不在 SL（g3-），SL count=1 | 其他人 |
| VIP 不在、多人 | `t197m2s275a0w13e50` | 2/197 matches（1%）；w13 REID_STALE age50 | 其他人 |
| 仅 VIP | `t68m67s139a0w9g4` | 67/68 matches；w9 ALREADY_PRIMARY gid4 | VIP |

结论：REID 匹配能力存在（单人 99%，多人 65%），多人阻塞点是 **matched VIP gid 不在 SelectionList**；只改 SL rank 无法解决。

## 3. v2.15 静态取证与设计

### 3.1 原生 cmd6 路径（强证据）

- `FUN_410b7910` case `0x04150009` 内 switch(cmd) case 6：读 `DAT_a04a0f524`（SS+0x882C，`0x0A04A0F524`）作为 direct_target_gid，调用 `FUN_410c5c1c` 校验。
- `FUN_410c5c1c`（原指令 `0x410c5c1c..0x410c5ca0`）：拒绝越界 gid；调 `FUN_410c3bd0(db,gid)` 扫描槽 0..25，找 `state(+0x54)==2` 且（`all_parts_expired(+0x2e)==0` 或 `selection_rank(+0x34)==2`）且 `group_id(+0x30)==gid` 的组；要求返回索引 ≤25、state==2 且同上过期/rank 条件；通过时 gid 保持不变，失败置 -1。**全程不检查 SelectionList。**
- 通过后代码写选中项（action_mode=2、group_id=gid、+0x38=2），并把该 gid 当主候选参与 SL 构建（伪代码行 681/790-810/1012/1135-1161）。cmd6 分支不调用 `FUN_410c5a98`，不置 SS_HELPER+0x138 手动 latch。

### 3.2 注入点（强证据）

- 入口先执行 `thunk_FUN_40e25dd8(&DAT_a04a0f38c)`，把全局快照 `0x0A03A0B5C8` 的 0x1B4 B 拷到 SS 工作区 `0x0A04A0F38C`。`FUN_40e25dd8` 原指令：`x21=0x0A03A0B350`，`x20=x21+0x278=0x0A03A0B5C8`，`cmd=[x21,#0x408]=0x0A03A0B758`。
- `FUN_40e23730` 写源快照：switch_cmd=+0x190（`0x0A03A0B758`）、switch_slot=+0x194、direct_target_gid=+0x198（`0x0A03A0B760`）；拷贝后落到 SS `0x0A04A0F51C/520/524`。

### 3.3 v2.15 改法

- 设备 dispatch 在 REID 模式、commit 调用者路径、`sl_raw==0x0A03CDBAE0` 时，调用原函数前执行 `zf_bridge_inj_prepare()`：
  - 门控：邮箱 seqlock 有效 + db 指针匹配 + 年龄 `[-2,+8]`；gid 0..25；目标槽 `group_id==gid`、ACTIVE、`all_parts_expired==0`；有活跃 FaceInd 或 HeadInd；**必须有活跃 HeadInd**（FaceInd-only 记 r5 跳过）；源 `switch_cmd==0`（并在 26 组扫描后立刻复检）；`human_cnt<=1 && pre_sel_gid==gid` 跳过（r7）。
  - 写序：保存 src cmd/slot/gid → 写 `gid` → `dmb ishst` → 写 `cmd=6` → `dmb ishst` → 复读两者；不一致则若 cmd 仍为 6 写回 saved_cmd 并返回 r8。成功 armed=1、attempts++。
- 原函数返回后 `zf_bridge_inj_finish()`：若源 cmd==6 且 gid==target → 先写回 saved_cmd，再写回 saved_gid；恢复 SS 工作 cmd/slot/gid；若 SS manual reason（`0x0A04A08294`）==2 清 0；**当 saved_cmd==0 时把 SS 主跟踪 `0x0A04A08830` 的 0x100 B（64×u32）拷到 prev-track 快照 `0x0A04A0F778`**（补偿被 cmd6 清零的 stock cmd0 拷贝；同 Z8 `fp_sync_ss_post_direct_gid` 的 AUTO_KEEP 分支）。
- 其余原策略（`manual_yield` 门控、`apply_gid_policy`、`apply_extreme_policy`、`swap_to_primary`）与阈值/年龄窗未改，逐字节校验。

### 3.4 未补偿的 stock cmd!=0 副作用（明确披露）

- stock 入口在 `switch_cmd!=0` 时清零 `0x0A04A0F980` 起 0x288 B（16×0x28 历史表）。其唯一读写路径为 `FUN_410bebfc/FUN_410beee8`（经 `FUN_410be918` 调用；`FUN_410be918` 由 `FUN_410bac08` 在 msg 5/6/7 路径调用）。`FUN_410b7910` 在同一次 `0x04150009` 回调后面不再调用它们，因此该表在下次输入处理前保持空。v2.15 **不恢复**，每次注入帧都会清零。
- `FUN_40e25dd8` 调用 `FUN_40e21778()`：读取并清零一次性标记 `DAT_a0397f1a0`（writer `FUN_40e23730` line 648 置 1）。stock cmd0 在该标记为 1 且 cmd==0 时会把 cmd 转为 4（AF_POINT）；注入 cmd6 时该标记被消耗但不产生此转换。v2.15 **不恢复**。
- 仅 prev-track 0x100 B 已补偿（§3.3）。

### 3.5 诊断控件

- 新增控件 107 `INJ diag`（parent Priority slot 页；总控件 16 = `FX_UI_CONTROLS(16)`；UI 回放确认不启 pager，View face 页槽仍 14）：`k<last_cmd> i<attempts> r<last_reason>`；r 码：0 OK、1 BAD_MODE、2 MAILBOX、3 BAD_GROUP、4 NO_PART、5 NO_HEAD（FaceInd-only）、6 SRC_CMD、7 SINGLE、8 TORN、`r-` 未评估、`k-` 未读。
- 现有 REID diag（`c/x/f/b`）与 Firmware bridge 行格式不变。

## 4. 离线验收

| 检查 | 结果 | 证据 |
| --- | --- | --- |
| 构建 | `faceprio.wlm` 127,660 B，SHA-256 `58661ffd…c42f`；image 613,132 B / 4 段 / 67 重定位 / stderr 0 | [`../source/zf-face-priority/evidence/build_receipt.json`](../../source/zf-face-priority/evidence/build_receipt.json)、[`module.json`](../../source/zf-face-priority/evidence/module.json) |
| 宿主测试 | 26 项 / 21,784 断言 / 0 失败 | [`host-tests.txt`](../../source/zf-face-priority/evidence/host-tests.txt) |
| AArch64 | 11 文件 PASS，0 告警 | [`a64-compile.txt`](../../source/zf-face-priority/evidence/a64-compile.txt) |
| UI 回放 | PASS：16 控件不启 pager；Priority slot 页 7 行；View face 页槽 14 | [`ui-harness.txt`](../../source/zf-face-priority/evidence/ui-harness.txt) |
| 反汇编 | embed/symbol/字符串全 true；`put_all_controls` 调 `ui_put_control` 16 次；dispatch 调 `inj_prepare/finish`；`build_row_text` 调 `inj_status`；立即数 0xB758/0xF51C/0x8294/0x66C 存在 | [`disasm.txt`](../../source/zf-face-priority/evidence/disasm.txt) |
| 地址扫描 | allocated 600,925 B / 146 候选 / Z8 专属 0 | [`address-scan.txt`](../../source/zf-face-priority/evidence/address-scan.txt) |
| 公开 LF 重建 | 从 LF 快照重建 WLM 逐字节一致；宿主测试同样 26/21784 通过 | [`public-rebuild-check.json`](../../source/zf-face-priority/evidence/public-rebuild-check.json)、[`source-hashes-lf.json`](../../source/zf-face-priority/evidence/source-hashes-lf.json) |
| 源快照 | 80 文件；相对 v2.14 仅改 `fenestra_native.c`、`zf_bridge.c`、`zf_bridge.h`；策略函数/阈值/年龄窗/蓝框 4 文件与 box_task_main 未变 | 见验证收据 |
| 上机 | **未刷写、未上机** | — |

## 5. 事实 / 推断 / 未知

**事实（可复核）**：
- v2.14 三场景真机数据与白框落点（§2）；View face 修复确认。
- Zf cmd6 校验只查 SubjectDb（`FUN_410c5c1c/FUN_410c3bd0` 原指令）；源快照字段/拷贝地址（`FUN_40e25dd8/FUN_40e23730`）；cmd6 不调用 `FUN_410c5a98`（report 11 唯一调用点）。
- 离线验证与 LF 重建结果（§4）。

**推断（未上机证实）**：
- cmd6 成功后目标 gid 的 0x5C 选中项会进入 SelectionList 并成为 PRIMARY（依据 `FUN_410b7910` 伪代码 681/790-810/1012/1135-1161，依赖 `FUN_410bf1a4` 隐式参数与 `DAT_a04a076bc` 标记）；首次上机 SL gid/w9 会验证。
- 清 SS manual reason 后 manual_yield 在注入 tick 不误判。

**未知（必须上机）**：
- 原生 cmd6 是否真的让白框/对焦移动到 VIP 并稳定保持。
- 正常取景源 cmd（k）是否为 0；FaceInd-only VIP 行为（r5 跳过）；并发写源快照竞态概率/影响。
- 未补偿副作用（0x288 B 历史表清空、`DAT_a0397f1a0` 消耗）对真机行为的影响。
- v2.14 `c0 x0 f0 b-` 与 t/m 计数矛盾的原因。

## 6. 下一步判定树

- 场景 1 白框到 VIP + `i>0 r0 k0` + bridge `w9/w10` 且 gid 在 SL → 路线成功；继续稳定性、误匹配治理（场景 2 阈值/确认帧）与手动让权 lease。
- `i>0 r0` 但 bridge 仍 `w8` 且目标 gid 不在 SL → SL 追加推断不成立；查 SL 构建器过滤条件。
- `r5` → 仅 FaceInd；单独评估 Zf cmd6 FaceInd-only 安全性后再决定放开。
- `r6 k!=0` → 按实际源 cmd 分布放宽门控。
- `r2/r3/w12` → 分别查邮箱/DB、group_id/槽位、manual_yield 上下文。
- 未补偿副作用若在真机引发可观察异常 → 回滚 v2.14/v2.13，并评估快照/恢复或改走非注入路线。

## 7. 证据索引

- 公开证据目录：[`../source/zf-face-priority/evidence/`](../../source/zf-face-priority/evidence/)
- 说明：`evidence/build_receipt.json` 是从公开 LF 源码快照重建并做路径归一化的收据；原本地构建收据使用混合 CRLF/LF 源哈希，公开 LF 哈希见 `source-hashes-lf.json`，重建产物与 dist 逐字节一致见 `public-rebuild-check.json`。`disasm.txt` / `address-scan.txt` 中的 `<public LF rebuild>` 指公开 LF 重建产物目录。
