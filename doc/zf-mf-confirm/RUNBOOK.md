# zf-mf-confirm v1（2026-12-31）RUNBOOK

> 文档目录：[`doc/zf-mf-confirm/`](README.md) · 功能说明：[`README.md`](README.md) · 移植报告：[`01-port-report.md`](01-port-report.md)
> 成品：`dist/zf-mf-confirm/mf-conf.wlm`（66,242 B，SHA-256 `b80ac4a977bea79781505d61e1f97ff39672895ed0249eb1d22e8c74962affed`）
> 状态：离线构建 + v1.0 预检 + 主机状态机测试通过；**真机未验证**。**上机前请确认相机为 Zf C3.01 且已装好 Fenestra v1.0（`v1.0.0-zf-c301`）卡内 Core/Port**。
> 插件行为一句话：在模块页把 `non-CPU MF detect` 开关切 On/Off，控制非 CPU（dummy）镜头的 MF 对焦确认门是否生效；具体取景器指示以实际观察为准。

## 1. 需要哪些文件（精确到来源与落点）

| 文件 | 从哪来 | 放到哪 | 为什么 |
| --- | --- | --- | --- |
| `mf-conf.wlm`（66,242 B，SHA-256 `b80ac4a9…62affed`） | 本仓库 `dist/zf-mf-confirm/mf-conf.wlm` | 卡 slot 0 的 `A:\FENESTRA\mf-conf.wlm` | 插件本体；**不要改名**（模块 id `mf-conf` 由文件名派生） |
| `FENESTRA\BOOT.BIN` + `FENESTRA\PORTS\P_6891ED.BIN` | 已装配好的 Fenestra v1.0 Zf 卡（`v1.0.0-zf-c301` 构建产物） | 卡 slot 0 `A:\FENESTRA\` | v1.0 Core 与 Zf C3.01 Port（本仓库不提供，不刷固件） |
| 启动日志/设置文件 `S_6891ED.0/1`（若已有） | 现有 Fenestra v1.0 卡 | 保持在 `A:\FENESTRA\` | v1.0 的 Enable 开关状态 |
| 文档 / 源码 / 证据 | 本仓库 `doc/zf-mf-confirm/`、`source/zf-mf-confirm/` | 不需要放卡 | 给你复核、回滚、复跑用 |

> **文件名变更：** 卡上文件名由原 v0.x 的 `mf-confirm-zf.wlm`（12 字符 stem）改为 `mf-conf.wlm`（7 字符 stem），满足 Fenestra v1.0 对 FAT32 `<= 8` 字符短名的要求；模块 id 随之改为 `mf-conf`。

卡上 `A:\FENESTRA\` 下不要出现第二个 `mf-conf*.wlm` 或旧 v0.x `mf-confirm-zf.wlm`（会混装）：如存在旧文件先移除或改名。本插件不改动 Fenestra Core 或其他插件文件。

## 2. 怎么操作（编号步骤）

1. **备份**：关机，取卡（slot 0），把卡上 `A:\FENESTRA\` 目录（至少 `BOOT.BIN`、`PORTS\`、启动日志）复制到本地备份目录。
2. **拷贝模块**：把本仓库 `dist/zf-mf-confirm/mf-conf.wlm` 复制到卡 slot 0 的 `A:\FENESTRA\mf-conf.wlm`（文件名必须就是 `mf-conf.wlm`，不要改名）。确认文件大小 66,242 B（可选：电脑计算 SHA-256 应等于 `b80ac4a977bea79781505d61e1f97ff39672895ed0249eb1d22e8c74962affed`）。
3. **装卡**：把卡插入相机 slot 0，开机。若相机异常或出现 Safe mode（卡根/卡内 `A:\FENESTRA\B_6891ED.FLG` 残留），先按 Fenestra v1.0 的 Safe mode 流程处理（菜单 `Enable` 切换会清标志），不要强行重复启动。
4. **打开模块**：进相机菜单 → `FENESTRA` → `Enable` 设为 `Next On`（如当前 Off）→ 正常关机再开机（v1.0 在下次启动生效）。检查 `FENESTRA` → `Modules`：应能看到并启用 `mf-conf`（目标 `zf-c301`）。
5. **进模块页**：`FENESTRA` → `WonderLantern` → 选择页面 `MF confirmation Zf (research)`。检查：
   - 存在开关行 `non-CPU MF detect`（默认应为 On 状态；v1.0 的开关是多选一页 On/Off，选中后返回本页）。
   - 三行信息：`Status`、`Debug`（`G:xxxx T:xxxx M:xxxx`）、`Inputs`（`L:xx M:xx D:xx A:xx`）。
6. **功能观察**：装 dummy/非 CPU 镜头，半按对焦或按 v0.x 既有验证流程观察取景器中的绿色圆/三角确认指示是否按开关生效（关闭开关应恢复股票行为）。切换开关后再观察状态行与 `Debug` / `Inputs` 计数变化。

## 3. 结果需要回填什么

### 必填项

1. **Modules/加载**：`Modules` 页是否出现 `mf-conf`？状态是启用/不兼容/未列出？（拍照或逐字抄录）
2. **页面/Status**：模块页 `MF confirmation Zf (research)` 是否能打开？`Status` 行显示什么（应为 `Active` / `Pass-through` / `Off` / `Error` 之一；`Starting` 仅在刚完成初始化、首次快照前的极短瞬态出现）？
3. **开关行为**：`non-CPU MF detect` 切 On/Off 后页面与取景器指示的实际变化；`Debug`/`Inputs` 数值是否随对焦更新？
4. **开关图形**：黄色开关图形是否正常显示（若只显示普通 On/Off 文本而无黄色拨动开关，说明 `graphical_switch` 未命中，请注明）。
5. **稳定性**：相机是否正常启动/关机、有无异常或 Safe mode。
6. **镜头与固件**：dummy/非 CPU 镜头型号、相机固件版本（应为 Zf C3.01）。

### 失败时还要补

- 相机屏幕照片（Fenestra 菜单页 / 模块页 / 取景器）；
- `A:\FENESTRA\` 文件清单、卡根是否出现 `B_6891ED.FLG`、卡是 exFAT 还是 FAT32、以及是否装有其他 `.wlm`；
- 若是 `Status: Error` 或菜单中长时间完全没有模块页：注明当时 `Enable` 状态、重启次数与是否有其他模块同时启用。

## 4. 判定标准与下一步

- **通过（离线功能层）**：模块出现在 Modules、页面可打开、开关可切换、`Debug`/`Inputs` 有变化 → 再进行 dummy 镜头光学/Focus 指示验收；记录结果后可进入下一轮真实合焦判定验证。
- **模块未出现/不兼容**：核对卡文件是否为 `A:\FENESTRA\mf-conf.wlm`、卡分区是否 exFAT（FAT32 必须保证 8.3 短名，本包已用 7 字符名）、Fenestra 是否为 `v1.0.0-zf-c301` 且 Port 为 `P_6891ED.BIN`、`Enable` 是否在下次启动生效。
- **模块页显示 Status: Error（或菜单中长时间完全没有模块页）**：说明原生安装返回 11/12（股票槽位值不符）且已耗尽 60 次×50 tick 重试预算，模块按原 `fail()` 路径显示 `Error`；也可能是其它安装错误（13/14）。不要反复重启，请回传屏幕状态与卡文件清单，按失败样本分析。
- **回滚**：把 `A:\FENESTRA\mf-conf.wlm` 改名为 `mf-conf.wlm.disabled`（exFAT）或 `mf-conf.off`（FAT32），或直接删除；本插件不修改 NOR，无需重刷。
