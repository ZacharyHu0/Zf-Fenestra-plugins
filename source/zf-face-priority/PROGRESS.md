# zf-face-priority — PROGRESS（公开入口）

> 本文件是插件线 `z8-extended modules/face-priority → Fenestra v1.0 Zf C3.01` 的公开进度；完整历史细节保留在本地归档。

## 状态

**DRAFT PR / 离线验证中（v2.16，v2.16 未上机；v2.15 已有用户真机四阶段反馈）**：当前 PR 提供 v2.16 候选（`faceprio.wlm` 128,024 B，SHA-256 `9a123e3b…8b5e`）：在 v2.15 的 Registered VIP 原生 cmd6 注入基础上，修根页 Registered faces 文本缓冲前缀/截断 bug，并把 INJ diag 扩展为紧凑 `k…i…r…x…h…s…`（源 cmd 位掩码 + r5/r6 计数）。v2.15 已获用户真机四阶段结果（2027-01-01，用户回报 + 照片）：P2 现场白框/对焦到 VIP 且 i314（强正面支持，但缺新鲜帧 w9/w10，不能写成每次 cmd6 必中）；P3 VIP 不在仍 6/28 误匹配（b56.7%）；P4 单人 r7；Registered faces 显示 `Standard1/8 (gallery ...` 即 v2.15 文本 bug。**v2.16 未刷写、未上机。**

## 当前迭代

- 版本：**v2.16 DRAFT PR**（2027-01-01）
- 成品：`../../dist/zf-face-priority/faceprio.wlm`（128,024 B，SHA-256 `9a123e3b7c7f5951dfc89780aad6f1ef2e1f806b40fcfe95b463561dc6ca8b5e`）
- 模块 id / 卡文件：`faceprio` / `A:\\FENESTRA\\faceprio.wlm`（native v4，entry_abi=2，resident，target `zf-c301`）
- 目标：Fenestra `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`）；Nikon Zf C3.01（`6891edd2…fe08`）
- 上游：YCX81/z8-extended @ `6cd9846e854aca7760653dfca06279d20bd9af1d`（GPL-3.0-only）；模型 YCX81/expeed7-models（CC BY-NC-SA 4.0 + 摄影例外）
- 文档：[doc/zf-face-priority/README.md](../../doc/zf-face-priority/README.md)、[RUNBOOK.md](../../doc/zf-face-priority/RUNBOOK.md)、[01-port-report.md](../../doc/zf-face-priority/01-port-report.md)
- 上一版：v2.15（127,660 B，`58661ffd…c42f`；真机四阶段结果已记录于 [`evidence/camera-test-20270101-v2.15.json`](evidence/camera-test-20270101-v2.15.json)）

## 已完成

| 能力 | 证据 |
| --- | --- |
| **v2.16 Registered faces 文本缓冲修复 + INJ diag 扩展（DRAFT，未上机）**：CTL_REGISTERED 先 `text_set(out,cap,"")`；INJ diag 改紧凑 `k<last>i<attempts>r<last>x<mask_hex>h<r5_count>s<r6_count>`；桥新增 `inj_rej_head/inj_rej_src_cmd/inj_cmd_mask`（bit n=源 switch_cmd n，mode 检查后记录；reset/set_mode/NULL 清零，UI 刷新签名纳入）；未改门控/阈值/策略/年龄窗/缩略图/蓝框 | 128,024 B / `9a123e3b…8b5e`；宿主 26 项/21,784 断言；核心 UI + 模块 UI 回放（row5=`1/8 (gallery OK)`、row107=`k0i314r0x15h2s7`，v2.15 对照复现旧串）；[`evidence/host-tests.txt`](evidence/host-tests.txt)、[`evidence/ui-harness.txt`](evidence/ui-harness.txt)、[`evidence/build_receipt.json`](evidence/build_receipt.json)、[`evidence/public-rebuild-check.json`](evidence/public-rebuild-check.json) |
| **v2.15 真机四阶段（2027-01-01，用户回报 + 照片）**：P1 注册后 `t68m58s196a0w9g2`（解码 ticks 68 / matches 58≈85% / s196 / w9 gid2） / `c68 x0 f0 b83.5 / k0 i0 r5`；P2 场景1 VIP+别人 `t154m83s443a0w13e... / c270 x0 f0 b88.0 / k1 i314 r2`（用户确认白框/对焦到 VIP；最后菜单快照为旧状态，非新鲜帧 w9/w10）；P3 场景2 VIP 不在多人 `t28m6s201a0w13e25 / c181 x0 f0 b56.7 / k0 i0 r2`（6/28≈21% 误匹配，b56.7%>Standard 46%）；P4 场景3 VIP 单人 `t80m78s251a0w9g2 / c106 x0 f0 b88.0 / k0 i35 r7`（不作优先级证明）；根页 Registered faces 显示 `Standard1/8 (gallery ...` 为 v2.15 文本缓冲 bug；IMG_3331 旧 v2.11 画面经用户确认排除 | [`evidence/camera-test-20270101-v2.15.json`](evidence/camera-test-20270101-v2.15.json) |
| **v2.15 Registered VIP cmd6 注入（离线完成，真机见上）**：REID 提交前按门控写源快照 direct gid 先/switch_cmd=6 后并复读；返回后仅仍匹配则恢复（cmd 先/gid 后）+恢复 SS 工作 cmd/slot/gid+清 manual reason；saved_cmd==0 时补偿 prev-track 0x100 B 拷贝；门控含 HeadInd、源 cmd==0、single 跳过；新增 INJ diag（k/i/r）控件 107（16 控件不启 pager） | 127,660 B / `58661ffd…c42f`；历史收据保存在本地归档 |
| **v2.14 真机三场景诊断（2027-01-01，用户回报）**：VIP+别人 `t65m42s20a0w8g3-c1`（匹配 65% 但 gid3 不在 SL（g3-）、SL count=1）；VIP 不在多人 `t197m2s275a0w13e50`（2/197）；VIP 单人 `t68m67s139a0w9g4`；View face 保持修复 | [`evidence/camera-test-20270101-v2.14.json`](evidence/camera-test-20270101-v2.14.json) |
| **v2.13 View face 修复（真机确认）**：推理后立即用同帧缓冲+候选框生成 64×64 RGB565 缩略图，卡保存后写 sidecar/回读/比较/置掩码；View face 可显示并跨重启保持 | 用户真机回报 2027-01-01；历史报告保存在本地归档 |
| 更早里程碑（v1–v2.12）：构造器钩子 + `[cv_self+0x40]` 指针槽、27 条 CV 记录表、LR 门控、A1A/L5 模型与 8 槽画廊、511 B 卡 I/O 分块、扁平多级 UI 等 | 本地归档与历史证据（公开仓库只收录当前版本相关证据子集） |

## 未完成 / 已知问题

1. **v2.16 未上机**：根页 Registered faces 修复后的显示、紧凑 INJ diag 值列、View face 回归待真机确认；v2.15 结果不等于 v2.16 已验证。
2. **P2 缺少新鲜帧 w9/w10**：菜单最后快照 w13/r2/k1 是旧状态；不能推出每次 cmd6 必中或 VIP 进提交 SL；SL 追加段仍为伪代码推断。
3. **P3 误匹配未治理**：VIP 不在多人仍 6/28（~21%）、b56.7% > Standard 46%；阈值/对齐/确认帧未改。
4. **未补偿 stock cmd!=0 副作用**：`0x0A04A0F980` 起 0x288 B 历史表每注入帧清零且同回调不重填；`DAT_a0397f1a0` 一次性标记被消耗但不产生 cmd0→cmd4 转换。仅 prev-track 0x100 B 拷贝已在 finish 补偿。
5. **FaceInd-only VIP 跳过**（INJ diag r5/h）；Zf cmd6 对 FaceInd-only 的安全性未验证。
6. **源 cmd 分布未知**（k/x/s，非 0 时 r6 跳过；不放开 cmd1）；**并发写源快照竞态**（FUN_40e23730/FUN_40e21b60）未量化。
7. **v2.14 `reid diag c0 x0 f0 b-` 与 t/m 矛盾未解释**（v2.15 照片中未复现）。
8. **Blue box 已知 fault 风险未解决**（保持 Off）；View face 依赖注册时生成 sidecar；16 控件长期 UI 稳定性未长时间验证。
9. 资产依赖：`FACEMDL.BIN`/`FACEGAL2.BIN` 需卡上已有（不在仓库）；ARCINT8/L5NET 随 dist 附带（保留 model_source_license）。
10. 多脸耗时/识别率等历史未完成项保持未关闭。

## 下一步

1. 按 [doc/zf-face-priority/RUNBOOK.md](../../doc/zf-face-priority/RUNBOOK.md) 在真机上验证 v2.16（需用户明确授权/自行刷写）：先看根页 Registered faces 是否显示 `1/8 (gallery OK)`（无 Standard 前缀）；回归 View face；每个场景 Mode 清零；场景 1 VIP+别人、场景 2 VIP 不在多人、场景 3 VIP 单人；每场景后不切 Mode 连抄 Firmware bridge / REID diag / INJ diag（完整 `k…i…r…x…h…s…`）并记录白框落点；优先拿 P2 新鲜帧 w9/w10 与 x/h/s。
2. 按 INJ diag 结果分支：`i>0 r0` + bridge w9/w10 且 gid 在 SL → 路线继续获支持，做稳定化与 P3 误匹配治理；`i>0 r0` 但 w8 g- → 查 SL 构建器；`h`/r5 → 评估 Zf cmd6 FaceInd-only 安全性；`s`/r6 或 `x` 非 0 → 按实际源 cmd 设计门控（不放开 cmd1，手动 2/3/6/9 不碰）；r2/r3/w12 → 对应排查。
3. 监控未补偿副作用；若真机出现对焦/追踪/手动切换异常，回滚 v2.15/v2.14/v2.13 并重新评估快照/恢复方案或非注入路线。
4. 回退：v2.15 `58661ffd…c42f`、v2.14 `c08437f7…f86a`（纯诊断）或 v2.13 `273d8b99…32e1`；Blue box 保持 Off。

## 上机状态

| 版本 | 状态 |
| --- | --- |
| v2.13 | **真机确认（2027-01-01 用户回报）**：View face 可看图，重启后注册与图像保持 |
| v2.14 | **真机测试（2027-01-01 用户回报）**：View face 保持修复；三场景数据见上（VIP 未生效） |
| v2.15 | **真机四阶段（2027-01-01 用户回报 + 照片）**：P1 注册后 `t68m58s196a0w9g2`（解码 ticks 68 / matches 58≈85% / s196 / w9 gid2） / `c68 x0 f0 b83.5 / k0 i0 r5`；P2 场景1 VIP+别人 `t154m83s443a0w13e... / c270 x0 f0 b88.0 / k1 i314 r2`（白框/对焦到 VIP；缺新鲜帧 w9/w10）；P3 场景2 VIP 不在多人 `t28m6s201a0w13e25 / c181 x0 f0 b56.7 / k0 i0 r2`（6/28 误匹配）；P4 场景3 VIP 单人 `t80m78s251a0w9g2 / c106 x0 f0 b88.0 / k0 i35 r7`；根页 Registered faces 显示 Standard 前缀 bug 见上 |
| **v2.16** | **未上机（DRAFT PR）**；离线构建/宿主 26 项 21,784 断言/AArch64 11 文件 0 告警/核心 UI 16 控件 + 模块 UI 行文本回放（PASS + v2.15 对照）/反汇编/地址扫描/LF 重建逐字节一致 |
