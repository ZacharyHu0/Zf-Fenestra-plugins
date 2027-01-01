# zf-face-priority v2.15 RUNBOOK（DRAFT PR，未上机）

> 文档目录：[doc/zf-face-priority/](README.md) · 功能说明：[README.md](README.md) · 报告：[01-port-report.md](01-port-report.md)  
> 当前卡文件：`faceprio.wlm`（127,660 B，SHA-256 `58661ffd3502bed456cc287f8adac89b3cd3d7d05d5f174e46f94a44e8cdc42f`）；模块 id/卡文件名 `faceprio`；根页标题 `Face Priority`。  
> 状态：**DRAFT PR — 仅离线验证，未刷写、未上机**。请按本 RUNBOOK 上机验证并回填结果；异常立即回滚。

## 1. 需要哪些文件

| 文件 | 从哪来 | 放到哪 | 为什么 |
| --- | --- | --- | --- |
| `faceprio.wlm` | 本仓库 [`dist/zf-face-priority/faceprio.wlm`](../../dist/zf-face-priority/faceprio.wlm)（127,660 B，SHA-256 `58661ffd3502bed456cc287f8adac89b3cd3d7d05d5f174e46f94a44e8cdc42f`） | 卡 slot 0 的 `A:\FENESTRA\faceprio.wlm` | 插件本体；**不要改名**（模块 id 由文件名派生） |
| `ARCINT8.BIN` | 本仓库 `dist/zf-face-priority/card_files/NIKON/FACEID/ARCINT8.BIN`（106,592 B，SHA-256 `fc3789145b7dd440e0da70647de20e82d432c3a74fd88342c42ca264e0b4e276`） | `A:\NIKON\FACEID\ARCINT8.BIN` | A1A/Z8FA v2 模型（卡上已有且哈希一致可不覆盖） |
| `L5NET.BIN` | 本仓库 `dist/zf-face-priority/card_files/NIKON/FACEID/L5NET.BIN`（29,984 B，SHA-256 `3c7c777d9eee2206fe34c93bba866190d1766bd3cbd31e3ba8b95a5363322c2a`） | `A:\NIKON\FACEID\L5NET.BIN` | LAND5 模型（同上） |
| `FACEMDL.BIN` | **不在本仓库**（用户已有卡资产） | `A:\FENESTRA\FACEMDL.BIN` | 旧 Z8FM 39,152 B 模型，REID worker 读取；缺失时状态行 `need FACEMDL.BIN` |
| `FACEGAL2.BIN` / `FACEGAL2.BAK` | **不在本仓库** | `A:\FENESTRA\` | 8 槽 64-D 画廊/备份；至少已有 1 个注册人脸（Registered faces = 1/8 (gallery OK)） |
| `FACECFG0.CFG` / `FACECFG1.CFG`、`FACEIMG0..7.BIN` | 插件自动读写（保留现有） | `A:\FENESTRA\` | 配置与缩略图 sidecar；不要手改 |
| Fenestra v1.0 Zf C3.01 环境 | 用户已有（BOOT.BIN + `PORTS\P_6891ED.BIN`） | 卡 0 原有位置 | 宿主；本插件不替换 Core/Port |
| 卡格式 | **exFAT** | — | `faceprio.wlm` 长 12 字符；FAT32 ≤8 短名规则会跳过它 |
| 回滚文件 | v2.14 `faceprio.wlm`（SHA-256 `c08437f75284326df3bf4b1367b3299ad5833106332a24162dfd2b2798a2f86a`）或 v2.13（`273d8b99…32e1`） | 电脑备份 | 异常时换回 |

模型再分发声明：`dist/zf-face-priority/model_source_license/{LICENSE,EXCEPTIONS.md,NOTICE.md}`，必须保留。

## 2. 怎么操作（编号步骤）

1. **备份**：关机取卡（slot 0），把 `A:\FENESTRA\` 下的 `faceprio.wlm`、`FACECFG0/1.CFG`、`FACEIMG*.BIN`、`FACEMDL.BIN`、`FACEGAL2.BIN` 备份到电脑。卡上只留一个 `faceprio.wlm`。
2. **核对哈希**：确认 `faceprio.wlm` 大小 127,660 B、SHA-256 `58661ffd3502bed456cc287f8adac89b3cd3d7d05d5f174e46f94a44e8cdc42f`。  
   - Windows PowerShell：`Get-FileHash .\faceprio.wlm -Algorithm SHA256`  
   - Windows CMD：`certutil -hashfile faceprio.wlm SHA256`  
   - Git Bash/Linux：`sha256sum faceprio.wlm`
3. **拷贝**：把 `faceprio.wlm` 放到卡根 `A:\FENESTRA\faceprio.wlm`；若卡上 `A:\NIKON\FACEID\ARCINT8.BIN` / `L5NET.BIN` 缺失或哈希不符，从 `dist/zf-face-priority/card_files/` 复制过去。确认 `FACEMDL.BIN` 和 `FACEGAL2.BIN` 已在卡上。安全弹出。
4. **开机与页面检查**：插卡开机 → 进 Face Priority。确认：
   - Blue box = Off（必须）。
   - Models 正常（A1A+ / L5+）；
   - Registered faces 显示 `1/8 (gallery OK)`（若显示 none/旧画廊，先处理注册/画廊，不要继续）；
   - Priority slot 页有 7 行，末尾两行是 `REID diag` 与 `INJ diag`；View face 可进入。
5. **回归 View face**：进入 Priority slot → View face，确认能显示已注册缩略图；返回。
6. **场景测试（每个场景前先清零）**：根页 Mode → 选 `Off` → 再点 Mode → 选 `Registered VIP`（t/m/s/a、REID diag、INJ diag 全部从 0 开始）。回到实时取景，让画面处于该场景并半按对焦几秒；然后进菜单，**不要切 Mode**，依次抄三行：
   - 根页 Firmware bridge 行
   - Priority slot 页 REID diag 行
   - Priority slot 页 INJ diag 行
   - 并记录白框/对焦落在谁脸上（VIP / 别人 / 不确定）
   三个场景：
   - **场景 1（关键）**：VIP 与至少一名其他人同框；预期白框/对焦移动到 VIP 脸上。
   - **场景 2**：VIP 完全不在、只有几个别人；预期不要选中陌生人（本版未改阈值，若误选请如实记录）。
   - **场景 3**：只有 VIP 一人；预期保持不变（不算修复证据，用于回归）。
   每个场景之间重复本步的 Mode 清零。**测试后不要先切 Mode 再抄行。**
7. **可选复测**：若场景 1 未生效，保持同一场景再读一次 INJ diag 与 w 后缀（尤其 w12→`o/r/k`），记录。也可切 Sensitivity 对比 b 值（每次切后需 Mode 清零）。
8. **回滚**：若插件异常（掉线/花屏/View face 失败/对焦行为异常），断电取卡换回 v2.14 或 v2.13 的 `faceprio.wlm`（Blue box 保持 Off）。

## 3. 结果需要回填什么

**必填（每个场景各一份）**：

1. 场景类型 + 白框/对焦实际落点（VIP / 别人 / 不确定）。
2. 三行原文：Firmware bridge 行（`t…m…s…a…w…+后缀`）、REID diag 行（`c… x… f… b…`）、INJ diag 行（`k… i… r…`）。
3. Sensitivity 值、Registered faces 行文字（确认 1/8 gallery OK）。
4. 是否按第 6 步切过 Mode 清零。
5. 若出现 `reid diag c0 x0 f0 b-`，请注明读取时刻与当时三行原文。

**失败/异常时补**：哪一步、INJ diag 的 r 值、bridge 行 w 及后缀（w8→`g<gid>…-c<sl>`、w12→`o/r/k`、w13/w15→`e<age>`）、是否掉插件、卡上文件是否仍在、能否复现；截图/页面照片最佳。

## 4. 判定标准与下一步

| 观察 | 判定 | 下一步 |
| --- | --- | --- |
| 场景 1 白框移到 VIP，INJ diag `i>0 r0 k0`，bridge `w9`（或 `w10`）且目标 gid 在 SL（无 `g3-` / 出现 `g<gid>+`） | 原生 cmd6 路线成功 | 继续稳定化（持续跟踪/切换）、误匹配治理（场景 2 Loose 阈值/确认帧）与手动让权 lease |
| INJ diag `i>0 r0` 但 bridge 仍 `w8` 且目标 gid 不在 SL（`g3-`） | 注入发生但 VIP 未进 SL（SL 追加静态推断不成立） | 回填三行原文；下一步查 SL 构建器过滤/输入段 |
| INJ diag `r5` | 目标组只有 FaceInd、无活跃 HeadInd（故意跳过） | 不放开；单独做 Zf cmd6 FaceInd-only 安全取证/小实验 |
| INJ diag `r6` 且 `k≠0` | 正常源 cmd 不是 0 | 回报 k 值，按实际 cmd 分布放宽门控 |
| INJ diag `r2` | 邮箱不新鲜或 db 不一致 | 结合 bridge w13/w15、REID diag b/m 查匹配稀疏/对齐/换槽 |
| INJ diag `r3` | group_id 与槽位不一致或组失效/过期 | 回报实际 gid/行；重查 group_id/槽位关系 |
| INJ diag `r7`（单人已选跳过） | 正常跳过（单人场景预期） | 以场景 1 为准，不算失败 |
| INJ diag `i>0` 但 bridge `w12` | manual_yield 误判为手动选择 | 回报 w12 后缀 o/r/k 与 k 值 |
| 场景 2 出现 `w9/w10` 或白框跳陌生人 | 误匹配未治理（本版未改阈值） | 记录 b 值与 m/t；后续单独做阈值/确认帧 |
| 出现 `c0 x0 f0 b-` 且 t/m 非零 | 计数显示/读取时机矛盾未解释 | 同场连续重读三行并回报 |
| 掉插件/花屏/对焦异常 | 高优先级故障 | 立即回滚 v2.14/v2.13 并回报页面/卡状态 |

## 5. 限制与安全提醒（v2.15）

- **未上机**：v2.15 仅离线验证；上机前请确认已备份并知道回滚件。
- **未补偿 stock cmd!=0 副作用**（每注入帧触发）：`0x0A04A0F980` 起 0x288 B 历史表被清零且同 0x04150009 回调不重填；`DAT_a0397f1a0` 一次性标记被消耗但不产生 cmd0→cmd4 转换。仅 prev-track 0x100 B 拷贝已在 finish 补偿。若观察到异常行为（对焦追踪/手动 L/R 历史异常），先回滚并回报。
- **FaceInd-only VIP 不注入**（r5）；**源 cmd 分布未知**（k）；**并发写快照竞态**未量化；**SL 入列**为伪代码推断。
- 本版不改阈值/策略/年龄窗；场景 2 的误匹配仍需后续版本治理。
- Blue box 请保持 Off；不开 Blue box 测试本版。
- 只适用于 Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01；不刷固件；不连相机。
