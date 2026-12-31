# zf-mf-conf v1（2027-01-01）RUNBOOK

> 文档目录：[`doc/zf-mf-conf/`](README.md) · 功能说明：[`README.md`](README.md) · 设计报告：[`01-port-report.md`](01-port-report.md)
> 成品：`dist/zf-mf-conf/zf-mf-conf.wlm`（14,180 B，SHA-256 `40753807e8118d83fb82688a2233f8825f3c6511dded1aff2cf9685758bef841`）
> 状态：**已实测可用**（2027-01-01 用户确认；Status 行：AF 镜头 `Pass-through`、MF 镜头 `Active`）；QEMU 通过（只验证过 exFAT 路径，卡必须 exFAT）。
> 插件行为一句话：开启后允许非 CPU（dummy）镜头 MF 对焦确认，与 photo shooting menu 原厂 MF subject detection（all/large/small/off）配合使用。

## 1. 需要哪些文件

| 文件 | 从哪来 | 放到哪 | 为什么 |
| --- | --- | --- | --- |
| `zf-mf-conf.wlm`（14,180 B，SHA-256 `40753807…bef841`） | 本仓库 `dist/zf-mf-conf/zf-mf-conf.wlm` | 卡 slot 0 的 `A:\FENESTRA\zf-mf-conf.wlm` | 插件本体；不要改名（id 由文件名派生） |
| `FENESTRA\BOOT.BIN` + `FENESTRA\PORTS\P_6891ED.BIN` + `S_6891ED.0/1` | 你现有的 Fenestra v1.0 Zf C3.01 卡启动环境 | 保持原位 | 本包只支持 Fenestra v1.0 Zf C3.01（不是 link81/link84/v0.x） |
| **卡文件系统** | — | **必须 exFAT** | `zf-mf-conf` 为 10 字符，超过 v1.0 的 FAT32 ≤8 字符规则；FAT32 下被 SFN 改写成带 `~` 的名字会被跳过 |
| 清理冲突 | — | 从 `A:\FENESTRA\` 移出/删除旧 `mf-conf.wlm`、`mf-confirm-zf.wlm`、`mf-lite.wlm` 或其它旧 mf-confirm 文件 | 改同一组 4 个原厂代码站点，禁止共存 |

## 2. 怎么操作

1. **备份**：关机取卡，备份 `A:\FENESTRA\` 文件清单。
2. **清理冲突**：确认卡上没有旧 `mf-conf*` / `mf-lite*` 插件。
3. **拷贝**：把 `dist/zf-mf-conf/zf-mf-conf.wlm` 复制到卡 `A:\FENESTRA\zf-mf-conf.wlm`。
4. **校验**：确认文件大小 14,180 B；SHA-256 应为 `40753807e8118d83fb82688a2233f8825f3c6511dded1aff2cf9685758bef841`。
5. **开机**：插卡开机进入取景界面。
6. **打开模块页**：`MENU` → 左侧图标条选扳手「设定菜单」→ `WonderLantern` → 列表应显示 **`zf-mf-conf`** → `OK` 进入。
7. **核对页面**（建议拍照）：标题应为 **`MF confirm for non-CPU lens`**；第一行 `non-CPU MF detect  On>`；下方 `Status`、`Debug G:xxxx T:xxxx M:xxxx`、`Inputs L:xx M:xx D:xx A:xx`、`Back`。
   - 启用插件后 `Status` 行预期（用户真机反馈）：**AF 镜头 `Pass-through`**，**MF 镜头 `Active`**；开关切 Off 时 `Off`。
8. **测开关**：第一行按 `OK` 进入 `Off / On / Back`，选 `Off` → 返回页面应显示 `Off>` / `Status Off`；再选回 `On`。
9. **配合原厂 MF subject detection**：photo shooting menu 中原厂 MF subject detection 设为 `all` / `large` / `small` / `off` 测试兼容性；二者配合可自动抓取对焦目标，并根据对焦框颜色与左下角对焦提示手动合焦。
10. **关机/回滚**：正常关机后拔卡；回滚删除或改名 `zf-mf-conf.wlm`（`zf-mf-conf.wlm.disabled`）即可，本插件不改 NOR/NVM。

## 3. 需要回填什么

**必填（如需复测）：**
1. WonderLantern 列表是否显示 `zf-mf-conf`；页面标题是否为 `MF confirm for non-CPU lens`（附页面照片）。
2. AF 镜头 / MF 镜头下 `Status` 是否分别为 `Pass-through` / `Active`；开关切 Off 是否显示 `Off`（附照片或明确描述）。
3. 原厂 MF subject detection 设 all / large / small / off 时是否均正常配合；有无异常。
4. 正常关机重启后模块是否仍出现、可切换。

**失败时补：** 页面照片（WonderLantern/模块页/取景器）、`A:\FENESTRA\` 文件清单、卡是否 exFAT、是否残留旧 `mf-conf*`/`mf-lite*`、`Enable` 状态、是否出现 Safe mode。

**判定：** 页面出现 + 名称/标题正确 + Status 与开关行为符合 + 原厂 MF subject detection 各档正常 → 通过。异常时不要连续重试超过三次，保留卡文件回传。
