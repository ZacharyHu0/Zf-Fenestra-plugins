> **v1.0.0（2027-01-02）· 未上机验证（DRAFT）**

# RUNBOOK — zf-vr-guide v1.0（Zf C3.01）上机说明

> 本文件是给用户照做的执行说明。**在执行任何相机操作前请先确认下面的边界；本插件尚未在真机上运行过。**

## 0. 安全边界（先读）

- 插件只在 **运行时** 写入：EG 代码页由 Fenestra `camera.nor.redirect/v1` 临时覆盖（关闭/卸载时还原）；防抖芯片只写运行 RAM（不改芯片闪存，断电即恢复芯片自身值）。**不刷写 EG/NOR 闪存。**
- 依赖 Fenestra v1.0 Zf 卡启动环境（`A:\FENESTRA\BOOT.BIN` + `PORTS\P_6891ED.BIN`，即项目当前 link84/link100 v1.0 树）。不要与其它会改同一 EG 页/同一显示钩子的工具同时启用。
- 出问题/想立即停用：把 `Guide` 行切到 Off；若无法操作，**取出电池等 5 秒**再装回（内存态改动全部消失，芯片在下次启动会重新载入自身默认参数）。
- 不要用 USB 联机状态测试拍摄界面的保屏/录制（联机时相机禁录/界面行为不同）；菜单与状态行可以联机前检查。

## 1. 需要哪些文件（放哪、为什么）

| 文件 | 来源 | 放到卡上 | 作用 |
|---|---|---|---|
| `zf-vr-guide.wlm`（24,196 B，SHA-256 `6914d6de…1c3a`） | 本仓库 `dist/zf-vr-guide/` | `A:\FENESTRA\zf-vr-guide.wlm` | 插件本体（native v4 resident） |
| `BOOT.BIN` / `PORTS\P_6891ED.BIN` | 当前 Zf Fenestra v1.0 卡（项目已有） | `A:\FENESTRA\` / `A:\FENESTRA\PORTS\P_6891ED.BIN` | 运行环境（不要用本包替换） |
| 可选 `GUIDE.CFG` | **第一次不要预放**；由插件自己菜单操作后生成 | `A:\FENESTRA\GUIDE.CFG` | 保存 4 个开关（`guide,ps,sport,slow\r\n`）；想冷启动即启用才需要单独准备 |

运行时插件会产生：
- `A:\FENESTRA\VRPARn.DAT`（2816 B）：每次开启 Guide 读到芯片 0xB00 块后先保存（随后校验；即使校验拒绝也会留下该次读到的块，n 取最小未占用 0–99，不覆盖）。**保留它**，它证明改前芯片内容。
- `A:\FENESTRA\GUIDEn.DAT`：按 `Save last burst record` 保存的 burst 记录（头 60 B `VGR1` + 16 B×n 日志）。

## 2. 怎么操作（编号步骤）

### 2.1 准备
1. 确认相机固件 **C3.01**，卡为 exFAT；Fenestra v1.0 已按现有方式可启动并进外部模块页。
2. 把 `zf-vr-guide.wlm` 复制到 `A:\FENESTRA\zf-vr-guide.wlm`（若之前有同名文件先改名保留，不覆盖旧测试件）。
3. 插卡开机，进入 **Fenestra › 外部模块**，确认出现 `VR Guide v1.0`；按 OK 进入应看到 6 行（Guide/Steady pixel shift/Sport exposure as Normal/Slow drift filter/Save last burst record/Status）。第一次应为全 Off/默认状态（Guide Off、Steady Off、Sport On、Slow On），Status 为 `Ready - Off`。
4. **先做只读检查（不按 Guide 开关）**：进入后再切到别页或取景，确认相机原有菜单/拍摄/回放正常，没有卡死。

### 2.2 第一次开启（单变量，先只开总开关）
5. 在 `VR Guide v1.0` 页，先把 `Steady pixel shift` 保持 **Off**、`Slow drift filter` 按你的测试计划先保持默认 On（若想按 PR 建议做 A/B，建议先记录默认 On，再单独关它）。
6. 按 `Guide (box+dot+VR hold)` → 应短暂显示 `Applying...`，随后变 `On`，Status 显示 `On r0 s0 w0`（r/s 随取景增长）。卡上应新出现 `VRPAR0.DAT`（2816 B）。
7. 若 Status 出现任何错误：该行会自动回 `Off`（`GUIDE.CFG` 文件不改；但之后切换 Sport/Steady/Slow 任一行时保存会把 `guide=0` 写进 `GUIDE.CFG`）。**不要连续重按**（同一错误最多再试 1 次），记录完整 Status 文本、卡上文件列表（是否有 `VRPAR*.DAT` / `GUIDE.CFG`）、相机固件版本，按 §4 回填。

### 2.3 取景/长曝光检查（每次只测一项）
8. 回到正常取景，等 1–2 秒：屏幕下部应出现白色方框 + 中心十字 + 绿点（点在框中心附近）；轻微晃动机身，点应在框内/外移动并变红（超 ±640 像素估计）。若看不到叠加层，记录 Status 的 `r` 是否增长（`r>0` 说明报告钩子在跑；叠加层未显示属 scene 层问题）。
9. 拍一张普通照片（非像素位移、Normal 模式）：Status 的 `s` +1；多次连拍看 `w` 是否随 Sport 曝光增长（若相机为 Sport 模式）。保存记录：按 `Save last burst record` → Status 应显示 `Saved GUIDEn.DAT`。
10. 长曝光测试（例如 5 s 快门）：按下快门期间屏幕应保持显示（不黑屏）；结束后屏幕正常恢复。若黑屏/闪屏/卡死，立即按 §4 上报并先切 Off。
11. 关闭测试：按 `Guide` 切到 Off → Status 应显示 `Off`。若显示 `Stabiliser chip not restored - Take the battery out 5 s` 或 `Could not turn off - Take the battery out 5 s`，**取出电池 5 秒再开机**并上报。

### 2.4 稳定像素位移（可选，有前提）
12. 仅当第 8–11 步正常后再测：先把 `Steady pixel shift` 切 On（Status 应回 `On`，不报错），再在相机设置里开像素位移拍摄并试拍。
13. **已知缺口**：本 v1 未移植像素位移连拍的 monitor-off/on 保屏，连拍时屏幕可能仍然熄灭/变暗；这不是闪退。重点观察 Status `w` 是否增长（说明像素位移命令改写生效），以及连拍是否正常完成/是否卡死。
14. 随时可把 `Steady pixel shift` / `Slow drift filter` / `Sport exposure as Normal` 切 Off 做单变量对照；每次切换后记下 Status 和是否报错。

### 2.5 结束/卸载
15. 不需要时把 `Guide` 切 Off；或删除/改名 `zf-vr-guide.wlm` 后重启。拔出电池 5 秒可强制清除所有内存态改动。

## 3. 需要回填什么（必填 + 失败时补什么）

**必填（即使成功也请给）**
- 固件版本（应为 C3.01）与卡名/卡型；`zf-vr-guide.wlm` 的 SHA-256（确认不是旧包）。
- 每步的 **Status 文本**（逐字）以及 `r/s/w` 数值（取景 1–2 s、普通拍照后、长曝光后、退出后各一次）。
- 第 8 步：方框/点/十字是否出现、颜色是否随晃动变绿/红（可拍屏幕照片）。
- 第 10 步：5 s 长曝光期间屏幕是否保持显示、结束后是否正常。
- 第 11 步：关闭后 Status 文本；卡上是否生成 `VRPAR0.DAT`（文件大小）及 `GUIDE.CFG` 内容（8 字节十六进制或 4 个字符）。

**任何失败/异常时补充**
- 失败发生在哪一步、按了哪一行、之前是否切过其它行；
- 相机现象（黑屏/卡死/自动重启/按键无响应/错误码）；是否 USB 联机；
- 卡上 `A:\FENESTRA\` 文件清单（含 `GUIDE*.DAT`、`VRPAR*.DAT`、日志/诊断文件）；如有 `GUIDEn.DAT` / `VRPARn.DAT` 请附上；
- 是否同时启用其它 Fenestra 插件/补丁（尤其会改 EG 或显示/菜单的）；
- 发生异常后的恢复方式（切 Off 是否恢复 / 是否需拔电池）。

## 4. 判定标准与下一步

| 结果 | 判定 | 下一步 |
|---|---|---|
| 菜单出现且 Status `Ready - Off`，其它功能正常 | 加载通过（未验证 hook） | 继续 §2.2 |
| 按 Guide 后 `On`、`VRPAR0.DAT` 生成、`r` 随取景增长 | 钩子+芯片请求基本通过 | 继续长曝光/叠加层验收；记录 `r/s/w` |
| `Firmware differs...` | 入口原字/请求函数原字不匹配（或已被别工具改） | **停**；核对固件是否 C3.01/是否别的插件占用；回填 Status 文本，不要反复试 |
| `Stabiliser not ready - try again` | VR 请求在 1 s 内未被固件接受（VR 任务忙/未就绪）；补丁已回滚、芯片未写入（若回滚失败会显示 `Code restore failed...` / `Stabiliser restore failed...` 而非本条） | 可稍后再按 1 次；仍失败则停并回填 Status 与是否开过其它插件 |
| `Stabiliser no answer - restart camera` / `Stabiliser request still pending - restart camera` | 请求已入队但 2 s 内无回调 / 已有未完成请求挡新请求（请求槽保持占用） | **关机重启相机**（或拔电池 5 s）；停；回填完整 Status 与是否开过其它插件 |
| `Stabiliser request rejected` | 回调 code/status 非成功（非 0x04290023 / 非 0） | 停；回填完整 Status；不要反复按 |
| `Stabiliser readback mismatch` | 写芯片后回读不一致（已尝试回滚） | 停；回填 Status 与 VRPAR 是否存在 |
| `Code restore failed - restart camera` / `Stabiliser restore failed - restart camera` | 失败回滚时动态补丁/芯片还原失败 | **关机重启**（或拔电池 5 s）；停；回填所有文件与现象 |
| `Code patch failed` / `Could not save VRPAR file` | 动态补丁提交失败 / 卡写失败（未写芯片） | 停；回填 Status 与卡状态 |
| `Stabiliser already changed...` / `Unexpected stabiliser...` / `Stabiliser block ID differs` | 芯片参数不是默认/未知 | **取出电池 5 秒**再开机；回填 VRPAR 是否存在 |
| 看不到方框/点，但 `r` 增长 | scene 叠加层未显示或画在不可见处 | 回填 `r` 与取景截图/照片；检查是否在菜单/回放 |
| 长曝光黑屏/闪屏 | 保屏不完整或 stop/begin 补做时序不足 | 立即切 Off；回填现象与 Status；不要继续像素位移测试 |
| 像素位移连拍中屏幕熄灭 | **已知缺口**（monitor-off 保屏未移植） | 若其余正常可继续观察连拍是否完成；记录 `w` 是否增长 |
| 卡死/崩溃/需拔电池 | 严重不符 | 拔电池 5 秒；不再开启；回填所有文件与现象，等待修复版 |

## 5. 复现构建（离线）

```bash
python source/zf-vr-guide/tools/build_plugin.py --fenestra-src <Fenestra v1.0 source tree> --output <out-dir> --version 1.0.0 --overwrite
python source/zf-vr-guide/tools/run_host_tests.py --output <test-out-dir>
python source/zf-vr-guide/tools/verify_offline.py --build <out-dir> --out source/zf-vr-guide/evidence/offline-verification.json
```
