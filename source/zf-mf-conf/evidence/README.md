# zf-mf-conf 证据索引

- `lite-v1-20270101/`：lite 方案（旧命名 `mf-lite.wlm`，14,172 B，sha256 `dcbf8e95…`）的完整 QEMU/离线收据：
  - `qemu-probe-lite5.json`（45 s：4 站点字、cave、状态、gate_calls=1504）
  - `qemu-bp-threshold-enter.json` / `qemu-breakpoint-flow.json`（threshold 0x48200300→0x40e10cf0；helper 0x48200200→0x40db20d4）
  - `qemu-ui-toggle-off.json` / `qemu-ui-toggle-off-on.json`（模块页、Off/On 两向写入）
  - `verify-lite-v1.json`（离线 27 项）
- `rename-20270101/`：`zf-mf-conf.wlm`（14,180 B，sha256 `40753807…`，2027-01-01 用户确认**已实测可用**）收据：
  - `module.json`（上游 v1.0 构建清单）
  - `verify-mf-conf.json`（离线 29 项）
  - `qemu-ui-rename-smoke.json`（exFAT 卡 WonderLantern 显示 `zf-mf-conf`；页面标题 `MF confirm for non-CPU lens`；gate_calls=1127）
  - `USER_DEVICE_FEEDBACK.md`（用户 2027-01-01 实机反馈记录：Status 行 AF 镜头 Pass-through、MF 镜头 Active；停用再启用 zf-mf-conf 无需重启、再次启用仍生效）

说明：本仓库不包含 Nikon 固件、Fenestra v1.0 卡启动文件或 QEMU 镜像；截图见 `doc/zf-mf-conf/images/`。
