# zf-ai-af — PROGRESS

> 本文件是本插件线（z8-extended modules/ai-af → Fenestra v1.0 Zf C3.01 适配）的公开进度入口。完整历史细节保留在本地归档。

## 状态

**v13（2027-01-01）已获用户真机确认无问题**（用户回报：“这个版本没有问题了”；未提供新的逐项读数/截图）：按用户 v12 真机反馈，把 `L4 AF Writeback` 行改名为效果描述 **`Sync AI AF to AF Box`**，并把该开关改为独立 `AIAF_L4.CFG`（16 B ZFL1 v1 CRC32）持久化保存；启动仅在有效 AFOPT 加载后恢复，缺失/损坏/AFOPT 无效强制 Off；切换时 AFOPT 与 `AIAF_L4.CFG` 两步都写盘成功才改变状态（保存失败不伪称已保存）；`AFOPT0/1.CFG` 64 B 格式不变。离线/宿主 541 断言/离线扫描 13 项/复现/QEMU UI 保存/重启 On/Off/写失败路径通过。

**v12（2027-01-01，历史基线）**：移除 Wave 2 AI Eye 与 Core 2 HD Sub-NPU 两行及对应功能；默认路径 SP+B1 正常，L4 On 后 SP+B1+L4 且 L4 计数增长（188），同场景遮挡/摇镜/短暂丢失稳定性明显提高；重启后回 SP+B1 且页面无 Wave2/Core2 两行（v12 L4 为会话级不写卡，重启回 Off 是原设计）。

## 当前迭代

- 版本：**v13**（iteration 13；WLM build version 1.0.0，2027-01-01；用户真机确认无问题）
- 构建：**118,475 B**，SHA-256 `38b0d36ac0be0f123085c0f9970a3d7de7559cd3bf7ab1fa7f2740e77bbde81f`；v13/v13-repro 逐字节一致；公开 LF 快照重建一致
- 模块 id / 卡文件：`zf-ai-af` / `A:\FENESTRA\zf-ai-af.wlm`（native v4，entry_abi=2，resident，target `zf-c301`，optional=0，无 SIMD）；新增配置 `A:\FENESTRA\AIAF_L4.CFG`（16 B ZFL1 v1）
- 目标：Fenestra `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`）；Nikon Zf C3.01（`6891edd2…fe08`）
- 上游：YCX81/z8-extended @ `6cd9846e854aca7760653dfca06279d20bd9af1d`（GPL-3.0-only）
- 文档：[`../../doc/zf-ai-af/README.md`](../../doc/zf-ai-af/README.md)、[`RUNBOOK.md`](../../doc/zf-ai-af/RUNBOOK.md)、[`01-port-report.md`](../../doc/zf-ai-af/01-port-report.md)

## 已完成

| 能力 | 证据 |
| --- | --- |
| **v13 行名与持久化**：`CTL_L4` 标签 `L4 AF Writeback` → `Sync AI AF to AF Box`；新增 16 B `AIAF_L4.CFG`（ZFL1 v1）encode/parse；启动有效 AFOPT 后恢复；切换时 AFOPT 与 `AIAF_L4.CFG` 两步都写成功才改状态；`commit_cfg` 在 AFOPT 写成功后同步 L4 文件 | `src/fenestra_native.c`、`src/aiaf_core.c/.h`、[`evidence/host-tests.txt`](evidence/host-tests.txt)（541 断言 0 失败） |
| v13 构建/离线：118,475 B / 28,660 指令 / 181 text 符号 / 275 带尺寸符号；13 项检查全 PASS；二进制含 `Sync AI AF to AF Box` 与 `A:\FENESTRA\AIAF_L4.CFG`，无旧 `L4 AF Writeback`；vendor 45 PASS | [`evidence/build_receipt.json`](evidence/build_receipt.json)、[`evidence/offline-verification.json`](evidence/offline-verification.json)、[`evidence/reproducibility.json`](evidence/reproducibility.json)、[`evidence/vendor-check.txt`](evidence/vendor-check.txt)、[`evidence/public-rebuild-check.json`](evidence/public-rebuild-check.json) |
| **QEMU UI v13 四阶段**：p1 实际按键点击保存 On（卡镜像出现 16 B on=1 `AIAF_L4.CFG`，行名完整显示）；p2 从写后卡镜像文件重建干净卡启动显示 On（最终点击 Off：requested=0 installed=1 active=0 gate=hook=120，卡文件变 on=0）；p3 重启保持 Off（requested=installed=active=0）；pfail 让 L4 写失败时行仍 Off、运行态不变 | [`evidence/qemu-ui-persistence.json`](evidence/qemu-ui-persistence.json)、[`evidence/qemu-v13-ui/README.md`](evidence/qemu-v13-ui/README.md) |
| **v13 用户真机确认（2027-01-01）**：用户回报“这个版本没有问题了”（未提供逐项计数/截图，不从此句推断具体重启读数或几何） | [`evidence/camera-test-20270101-v13.json`](evidence/camera-test-20270101-v13.json) |
| 历史基线：v12 移除 Wave2/Core2（页面无两行）；v7–v10 真机钩子/UI/Coast 等证据保留在本地与 v12 历史真机记录 | [`evidence/camera-test-20270101-v12.json`](evidence/camera-test-20270101-v12.json)、本地归档 |

## 未完成 / 已知未验证

1. **L4 写回逐帧几何正确性与长时/其他场景稳定性**仍未验证（v12 单场景定性观察；v13 用户接受确认未提供这些细节）。
2. **L4 网格矩形未知**：v10 候选 `0x0A03929D38` 已作废；当前传 `NULL`，DX 用坐标失配回退。
3. **既有未接**：L5 eye mailbox、`photo_af_area_mode` SettingDB、CVT1 真机等价点；face geometry / IPU snapshot 仅编译与宿主测试。
4. **既有风险**：影子页叶子单次 CAS 非严格 BBM；commit 栈约 3.3 KiB；影子页池 16 页不复位；`card_write_exact` 非原子（损坏的 `AIAF_L4.CFG` 下次启动强制 Off）。
5. **已放弃功能**：Wave 2 AI Eye、Core 2 HD Sub-NPU（vendored 源文件仅保留 provenance；恢复需重新移植）。

## 下一步

1. 使用/复核按 [`../../doc/zf-ai-af/RUNBOOK.md`](../../doc/zf-ai-af/RUNBOOK.md)；若未来需要报告具体持久化读数，重点记录第 8 行 On/Off、Status 是否带 `L4`、卡上 `AIAF_L4.CFG` 是否存在。
2. 若需要 L4 几何或长时稳定性结论：另行设计多场景/长时真机测试；不要用本版 `L4` 计数或用户接受语推断几何正确。
3. 若需恢复 Wave2/Core2：另开插件线重新移植模型/槽位契约，不在 v13 范围。

## 上机状态

| 版本 | 状态 |
| --- | --- |
| v7 | 已真机验证（2027-01-01，用户回报）：钩子计数 P 3399 / B1 2163 |
| v10 | 已真机验证（2027-01-01，用户回报）：`Hooks OK SP+B1` / P 232 B1 155 W2 0；锁定/二级选择页/取景计数正常 |
| v11 | 未上机 |
| v12 | 已真机验证（2027-01-01，用户回报）：L4 Off/On、计数与同场景稳定性、重启回 SP+B1、无 Wave2/Core2 两行 |
| **v13** | **2027-01-01 用户真机确认无问题**（“这个版本没有问题了”；未提供逐项读数/截图）；离线/QEMU 详证见上 |
