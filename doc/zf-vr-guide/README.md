# zf-vr-guide v1.0.0（2027-01-02）— Zf C3.01 手持辅助 / 防抖保持插件（Fenestra v1.0）

**卡文件**：`zf-vr-guide.wlm`（24,196 B，SHA-256 `6914d6de2f51dbb5816d2163d426cd5357a613c7aa8a09c65fe8ffb6e1a91c3a`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-vr-guide/zf-vr-guide.wlm`](../../dist/zf-vr-guide/zf-vr-guide.wlm) → 复制到卡 `A:\FENESTRA\zf-vr-guide.wlm`（不要改名；模块 id `zf-vr-guide` 由文件名派生；需 **exFAT** 卡）  
**状态**：**未上机验证（DRAFT / CANDIDATE）**；离线推导 + 主机测试 30/30 ALL PASS + 静态检查 35/35 PASS + QEMU 冒烟（见 [01-port-report.md §3](01-port-report.md)）；钩子本体、芯片写入成功路径、scene 叠加与保屏未在真机或 QEMU 中执行。

> 目标 **Nikon Zf C3.01** · Fenestra v1.0 native v4 · 模块 id / 卡内文件名 `zf-vr-guide` / `zf-vr-guide.wlm`
> 源码 / 工具 / 证据见 [`../../source/zf-vr-guide/`](../../source/zf-vr-guide/README.md)；上机执行见 [RUNBOOK.md](RUNBOOK.md)；设置细节见 [02-settings.md](02-settings.md)。
从 Z6III C2.01 手持辅助原型（`z6iii-handheld-guide` / Fenestra `camera.stabilizer.guide`，PR [Z-Firmware-Analysis#12](https://github.com/Make-Z63-Great-Again/Z-Firmware-Analysis/pull/12) 评估的原型）移植而来。

## 做什么

- **方框 + 圆点**：取景画面上叠加 1024×682 坐标的方框（中心 513,540，±64 点，对应 ±640 照片像素估计漂移）与中心十字、漂移圆点（绿=在框内，红=超框）。用 Fenestra `camera.display.scene/v1` 全局叠加层，不直接写显示缓冲区/设备寄存器。
- **防抖芯片保持中心（Normal 曝光）**：经 Zf EG 原厂请求接口 `0x40e7f8b0`（编号 `0xF040/F041`）读芯片运行参数块 `0xB00`，把三轴 hold 片（`0x12E/0x2AE/0x42E` 各 22 B）的第 0/6/20 号半字清零、中心标志 `0xAF0` 从 `0x0100` 写 `0x0000`；首次启用前保存完整块到 `A:\FENESTRA\VRPARn.DAT`（先存后改）。
- **Sport 曝光当 Normal 下发**：入队钩子看到 cmd `0x0B`（40 B 块）且 `w[2]==2` 时复制块并改成 `w[2]=1`；`w[7]==0` 时补 `0x0F0F`（或最近一次 Normal 步长字）。
- **稳定像素位移**（独立开关，默认 Off）：在以上基础上，把像素位移帧（`w[2]==0`，且设置项 0x06000600 非零）也改成 Normal，并动态补两处 EG 指令：D3 组包跳过清零步长（`0x40e85aa4` `b.ne`→`b`）、D7 包标志字节 `0x20`→`0xA0`（`0x40e8733c`）。
- **长曝光保屏**（指南开启时自动）：在最近 1 s 有曝光命令时，跳过显示黑屏请求（`0x402dcfc0` 直接应答并返回），并推迟显示驱动停 plane（`0x402b2be0`）到 start plane（`0x402b2ab0`）前补做。**不直接读显示设备寄存器。**
- **慢漂移滤波参数**（独立开关，默认 On）：前两轴 `0x46/0x62/0x64/0x66/0x68` 改为 `1150/60/86/−345/400`；可关掉做 PR 建议的 A/B。
- **记录**：`Save last burst record` 把最近 burst 的 shot 数、最大/当前漂移估计、最多 128 条报告累积日志写入 `A:\FENESTRA\GUIDEn.DAT`（n 0–99 不覆盖）。

## 菜单页（Fenestra › 外部模块 › VR Guide v1.0）

| 行 | 按 OK |
|---|---|
| `Guide (box+dot+VR hold): On/Off` | 总开关：写入芯片参数（先存 VRPARn.DAT）并安装全部钩子/补丁；关闭时还原芯片与代码 |
| `Steady pixel shift: On/Off` | 稳定像素位移（需先开 Guide；未开时只改配置，下次开启生效） |
| `Sport exposure as Normal: On/Off` | 是否改写 Sport 曝光命令（默认 On，照搬原型；PR 指出会延长触边时间，建议 A/B） |
| `Slow drift filter: On/Off` | 慢漂移五字参数（默认 On，照搬原型；PR 指出持续偏差下残留更大，可关） |
| `Save last burst record` | 保存 `GUIDEn.DAT` |
| `Status` | 状态/错误 + `r` 报告数 `s` 曝光命令数 `w` 改写数 |

配置保存于 `A:\FENESTRA\GUIDE.CFG`（6 B：`guide,ps,sport,slow\r\n`，'0'/'1'），开机约 5 秒后自动按配置恢复（卡片就绪前会重试读取）。

## 状态提示

- `Firmware differs - not installed`：入口原字/请求函数原字不匹配（不是 Zf C3.01 或已被另一工具改写）。
- `Firmware differs (pixel shift) - not installed`：Steady pixel shift 的两处原字不匹配。
- `Stabiliser not ready - try again`：VR 请求在 1 s 内未被固件接受（VR 任务忙或未就绪）；可稍后再按一次。
- `Stabiliser no answer - restart camera`：请求已入队但 2 s 内无回调；**关机重启相机**（该请求槽保持占用，之后不会再发新请求）。
- `Stabiliser request rejected`：回调 code/status 不是成功值（`0x04290023` / 0）。
- `Stabiliser request still pending - restart camera`：已有未完成请求，阻止新请求。
- `Stabiliser readback mismatch`：写芯片后回读不一致，已尝试回滚并保持关闭。
- `Stabiliser already changed - battery out 5 s` / `Unexpected stabiliser ...` / `Stabiliser block ID differs`：芯片参数块不是默认/不是我们写的，拒绝写入。
- `Could not save VRPAR file`：卡不可写/VRPAR 已有 100 个，拒绝开启（未写入芯片）。
- `Code patch failed`：动态 NOR 补丁提交失败，保持关闭。
- `Code restore failed - restart camera` / `Stabiliser restore failed - restart camera`：失败回滚时动态补丁/芯片还原失败，需重启或拔电池 5 s。
- `Stabiliser chip not restored - Take the battery out 5 s` / `Could not turn off - Take the battery out 5 s`：关闭时芯片/补丁还原失败。
- `Chip parameters unknown - keeper stopped` / `Chip parameters unexpected - keeper stopped` / `On (chip parameters re-applied)`：守护任务遇到未知值停止触碰 / 发现芯片重载默认并补写。
- 开启失败（如 `Stabiliser not ready`）时内存中的 `Guide` 状态自动回 `Off`（`GUIDE.CFG` 文件不改）；若之后切换 Sport/PS/Slow 任一行，`save_cfg` 会把 `guide=0` 写进 `GUIDE.CFG`；再按 `Guide` 即可重试。

## 目录

- [01-port-report.md](01-port-report.md)：地址再推导表、证据等级、实现取舍、**PR #12 负面结论与未移植项**。
- [02-settings.md](02-settings.md)：菜单设置、卡上文件、补丁 span 与芯片参数表。
- [RUNBOOK.md](RUNBOOK.md)：上机执行说明（文件、步骤、回填项、判定标准）。
- 源码 / 工具 / 证据：[`../../source/zf-vr-guide/`](../../source/zf-vr-guide/README.md)（`src/`、`tools/`、`evidence/`）。
## 构建/测试

```bash
python source/zf-vr-guide/tools/build_plugin.py --fenestra-src <Fenestra v1.0 source tree> --output <out-dir> --version 1.0.0 --overwrite
python source/zf-vr-guide/tools/run_host_tests.py --output <test-out-dir>
python source/zf-vr-guide/tools/verify_offline.py --build <out-dir> --out source/zf-vr-guide/evidence/offline-verification.json
```

当前构建：**24,196 B**，SHA-256 `6914d6de2f51dbb5816d2163d426cd5357a613c7aa8a09c65fe8ffb6e1a91c3a`。

## 明确未完成 / 风险

1. **未上机**；所有真机行为待 RUNBOOK 验收。
2. **像素位移连拍保屏未移植**（只移植了长曝光保屏）；像素位移中屏幕可能仍熄灭，但 Steady pixel shift 的芯片保持/命令改写仍生效。
3. PR #12 明确：保持参数 + Sport→Normal 在窄行程下会更久顶在行程上限；慢漂移参数在持续偏差下残留更大；不能声称实机防抖提升（PR 实机验收 0/17）。
4. 圆点比例继承 Z6III 120 mm / 1/125 s 标定，Zf 上未校准；仅作相对提示。
5. 像素位移设置项读取依赖 `0x410a1d54(0x06000600)`，Zf 真机未验证；读不到时不会改写像素位移命令（不影响 Sport→Normal 与回中保持）。
6. **blank 短路细节**：长曝光保屏短路时只写结果字节 + 调回调并返回 1（与原厂返回值一致），但跳过了原厂 `402dcfc0` 在 `DAT_a02f84aa0 != 0` 时对 `FUN_402de3f8(1/0)`、`FUN_402d3f68(1/2,0)` 和 `DAT_a02f84a9c` 的更新（Z63 原型同样不做）；Zf 这段是不同代码，是否影响显示限幅属**未验证**。
7. **QEMU 边界**：QEMU 无 VR 任务/报告流，只验证到“模块加载 → 读配置 → 9 处原字匹配 → 9 span 动态补丁提交（返回码路径）→ 芯片请求 -31 失败回滚（`g_msg` 非 `Code restore failed...` + `g_nor_session=0` 证 `RESTORE` 返回 OK；`pmemsave` 物理快照只证底层物理镜像未改写，XIP shadow page 下不能单独证还原）”；钩子本体（enq/smp/blank/stop/begin）与芯片读写成功路径只能在真机验证。
8. 许可证沿用上游：CC-BY-NC-SA-4.0 + Fenestra 商业摄影例外；非尼康官方项目。
