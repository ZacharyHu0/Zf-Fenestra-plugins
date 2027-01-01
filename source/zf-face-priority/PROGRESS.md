# zf-face-priority — PROGRESS（公开入口）

> 本文件是插件线 `z8-extended modules/face-priority → Fenestra v1.0 Zf C3.01` 的公开进度；完整历史细节保留在本地归档。

## 状态

**DRAFT PR / 离线验证中（v2.15，未上机）**：当前 PR 提供 v2.15 Registered VIP 原生 cmd6 注入候选（`faceprio.wlm` 127,660 B，SHA-256 `58661ffd…c42f`）。v2.13/v2.14 已获用户真机反馈（View face 修复；v2.14 三场景诊断数据），v2.15 首次改变 Registered VIP 选中行为，**未刷写、未上机**。

## 当前迭代

- 版本：**v2.15 DRAFT PR**（2027-01-01）
- 成品：`../../dist/zf-face-priority/faceprio.wlm`（127,660 B，SHA-256 `58661ffd3502bed456cc287f8adac89b3cd3d7d05d5f174e46f94a44e8cdc42f`）
- 模块 id / 卡文件：`faceprio` / `A:\FENESTRA\faceprio.wlm`（native v4，entry_abi=2，resident，target `zf-c301`）
- 目标：Fenestra `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`）；Nikon Zf C3.01（`6891edd2…fe08`）
- 上游：YCX81/z8-extended @ `6cd9846e854aca7760653dfca06279d20bd9af1d`（GPL-3.0-only）；模型 YCX81/expeed7-models（CC BY-NC-SA 4.0 + 摄影例外）
- 文档：[doc/zf-face-priority/README.md](../../doc/zf-face-priority/README.md)、[RUNBOOK.md](../../doc/zf-face-priority/RUNBOOK.md)、[01-port-report.md](../../doc/zf-face-priority/01-port-report.md)

## 已完成

| 能力 | 证据 |
| --- | --- |
| **v2.15 Registered VIP cmd6 注入（DRAFT，未上机）**：REID 提交前按门控写源快照 direct gid 先/switch_cmd=6 后并复读；返回后仅仍匹配则恢复（cmd 先/gid 后）+恢复 SS 工作 cmd/slot/gid+清 manual reason；saved_cmd==0 时补偿 prev-track 0x100 B 拷贝；门控含 HeadInd、源 cmd==0、single 跳过；新增 INJ diag（k/i/r）控件 107（16 控件不启 pager）。未改策略函数/阈值/年龄窗/缩略图/蓝框 | 127,660 B / `58661ffd…c42f`；宿主 26 项/21,784 断言；[`evidence/host-tests.txt`](evidence/host-tests.txt)、[`build_receipt.json`](evidence/build_receipt.json)、[`public-rebuild-check.json`](evidence/public-rebuild-check.json) |
| **v2.14 真机三场景诊断（2027-01-01，用户回报）**：VIP+别人 `t65m42s20a0w8g3-c1`（匹配 65% 但 gid3 不在 SL（g3-）、SL count=1）；VIP 不在多人 `t197m2s275a0w13e50`（2/197）；VIP 单人 `t68m67s139a0w9g4`；View face 保持修复 | [`evidence/camera-test-20270101-v2.14.json`](evidence/camera-test-20270101-v2.14.json) |
| **v2.13 View face 修复（真机确认）**：推理后立即用同帧缓冲+候选框生成 64×64 RGB565 缩略图，卡保存后写 sidecar/回读/比较/置掩码；View face 可显示并跨重启保持 | 用户真机回报 2027-01-01；历史报告保存在本地归档 |
| 更早里程碑（v1–v2.12）：构造器钩子 + `[cv_self+0x40]` 指针槽、27 条 CV 记录表、LR 门控、A1A/L5 模型与 8 槽画廊、511 B 卡 I/O 分块、扁平多级 UI 等 | 本地归档与历史证据（公开仓库只收录 v2.15 相关证据子集） |

## 未完成 / 已知问题

1. **v2.15 未上机**：cmd6 是否让 VIP 进入 SL 并移动白框未验证；SL 追加段为伪代码推断。
2. **未补偿 stock cmd!=0 副作用**：`0x0A04A0F980` 起 0x288 B 历史表每注入帧清零且同回调不重填；`DAT_a0397f1a0` 一次性标记被消耗但不产生 cmd0→cmd4 转换。仅 prev-track 0x100 B 拷贝已在 finish 补偿。
3. **FaceInd-only VIP 跳过**（INJ diag r5）；Zf cmd6 对 FaceInd-only 的安全性未验证。
4. **源 cmd 分布未知**（k；非 0 时 r6 跳过）；**并发写源快照竞态**（FUN_40e23730/FUN_40e21b60）未量化。
5. **v2.14 `reid diag c0 x0 f0 b-` 与 t/m 矛盾未解释**。
6. **Loose 阈值下无 VIP 误匹配（2/197）未治理**；策略/阈值/年龄窗未改。
7. **Blue box 已知 fault 风险未解决**（保持 Off）；View face 依赖注册时生成 sidecar。
8. 资产依赖：`FACEMDL.BIN`/`FACEGAL2.BIN` 需卡上已有（不在仓库）；ARCINT8/L5NET 随 dist 附带（保留 model_source_license）。
9. Blue box On 稳定性、多脸耗时/识别率等历史未完成项保持未关闭。

## 下一步

1. 按 [doc/zf-face-priority/RUNBOOK.md](../../doc/zf-face-priority/RUNBOOK.md) 在真机上验证 v2.15（需用户明确授权/自行刷写）：回归 View face；每个场景 Mode 清零；场景 1 VIP+别人、场景 2 VIP 不在多人、场景 3 VIP 单人；每场景后不切 Mode 连抄 Firmware bridge / REID diag / INJ diag 三行并记录白框落点。
2. 按 INJ diag 结果分支：`i>0 r0`+bridge w9/w10 且 gid 在 SL → 路线成功，继续稳定性/误匹配治理；`i>0 r0` 但 w8 g- → 查 SL 构建器；`r5` → 评估 Zf cmd6 FaceInd-only 安全性；`r6 k!=0` → 按实际 cmd 放宽；`r2/r3/w12` → 对应排查。
3. 监控未补偿副作用；若真机出现对焦/追踪/手动切换异常，回滚 v2.14/v2.13 并重新评估快照/恢复方案或非注入路线。
4. 回退：v2.14 `c08437f7…f86a`（纯诊断）或 v2.13 `273d8b99…32e1`；Blue box 保持 Off。

## 上机状态

| 版本 | 状态 |
| --- | --- |
| v2.13 | **真机确认（2027-01-01 用户回报）**：View face 可看图，重启后注册与图像保持 |
| v2.14 | **真机测试（2027-01-01 用户回报）**：View face 保持修复；三场景数据见上（VIP 未生效） |
| **v2.15** | **未上机（DRAFT PR）**；离线构建/宿主 26 项 21,784 断言/AArch64 11 文件 0 告警/UI 回放 16 控件/反汇编/地址扫描/LF 重建逐字节一致 |
