# v13 QEMU UI 持久化与失败路径证据（2027-01-01）

- 构建：v13，118,475 B，SHA-256 `38b0d36ac0be0f123085c0f9970a3d7de7559cd3bf7ab1fa7f2740e77bbde81f`。
- 环境：WSL ubuntu2404 + Nikon Zf C3.01 QEMU 模型（4×cortex-a53），每阶段 120 s，离线；QMP MCU 真实按键：Setup → WonderLantern → zf-ai-af → 下移 7 行 → OK 切换 `Sync AI AF to AF Box`。
- 详细机器可读汇总：[`../qemu-ui-persistence.json`](../qemu-ui-persistence.json)；画面截图见 `doc/zf-ai-af/images/qemu-v13-*.png`。

| 阶段 | 验证内容 | 结果 |
| --- | --- | --- |
| p1 | 在有效 AFOPT0 且无 AIAF_L4.CFG 的干净卡上点击该行 | 行名完整显示、点击后 On；diag `l4_requested=1 l4_installed=1 l4_active=1`；卡镜像出现 16 B ZFL1 v1 on=1 `AIAF_L4.CFG`（sha256 `2ac26d45…`）及 AFOPT0/1 |
| p2 | 用 p1 写后卡镜像中读出的 FENESTRA 文件重建干净启动卡；启动后点击 Off | 启动画面该行 On、Status 显示 L4；点击后 Off、Status 无 L4；最终 diag `l4_requested=0 l4_installed=1 l4_active=0`、`l4_gate_calls=l4_hook_calls=120`（说明启动时已安装并在切换前运行）；卡文件变 on=0（sha256 `7f2a974a…`） |
| p3 | 用 p2 写后卡镜像文件重建干净启动卡 | 启动该行 Off、Status 无 L4；diag `l4_requested=0 l4_installed=0 l4_active=0 l4_last_error=-1`；卡文件仍 on=0 |
| pfail | 预置同名目录 `FENESTRA/AIAF_L4.CFG/` 使 L4 文件打开/写失败后点击该行 | AFOPT 先写成功（AFOPT1 更新），L4 写失败；本次启动运行态保持 Off（行 Off、diag `l4_requested=0 l4_installed=0 l4_active=0`） |

**边界**：p2/p3 不是同一镜像原地重启；QEMU 强制结束会遗留 `B_6891ED.FLG` 安全模式标记，因此用上一阶段实际写出的文件重建干净卡来模拟正常重启。`pfail` 只覆盖同名目录导致的打开/写失败，不覆盖撕裂写（非原子写失败可能留下损坏文件，下次启动按 CRC fail-closed 为 Off）。QEMU 不能证明真机重启持久化、AF 几何或 `l4_sync_hits` 命中。
