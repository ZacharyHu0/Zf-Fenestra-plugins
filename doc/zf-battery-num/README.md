# zf-battery-num v2（2026-12-31）— 功能与使用说明

**卡文件**：`zf-battery-num.wlm`（19,532 B，SHA-256 `e5ea03cb6ff69bd52eaa208e4a9fdeedb0e4473368a431a4d3c5fd978b93a904`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-battery-num/zf-battery-num.wlm`](../../dist/zf-battery-num/zf-battery-num.wlm) → 复制到卡上 `A:\FENESTRA\zf-battery-num.wlm`（不要改名）  
**状态**：离线构建 + 5 项主机测试 + 包校验 + 159 项原厂 EG 校验 PASS；**v1 逻辑已由用户真机确认可用（2026-12-31）**，当前 v2 是改名重编版（模块 id / 文件名 / 菜单标题改为 `zf-battery-num`），**v2 未单独上机**。

## 这是什么

Nikon Zf C3.01 的「电量数字显示」卡上插件（Fenestra v1.0 服务模块 + 内嵌 EL1 companion）：

- 在相机原厂电池图标左侧叠加电量百分比数字（1–3 位，`0–100`），使用原厂字体、黑色描边，保留原电池图标颜色；跟随原生 OSD 重绘。
- 插件页（WonderLantern → `zf-battery-num`）：
  - **Display**：ON / OFF 开关（选中按 OK 直接切换）。仅本次加载期间有效，重启/重载默认 ON。
  - **Refresh**：电量读取间隔五档 `10s` / `30s` / `1min` / `5min` / `10min`；首次无记录默认 `30s`。修改后从确认时刻重新计时；首次加载会尽快读取一次。仅改变读取间隔，屏幕叠绘仍跟随原厂 OSD 绘制。
  - **状态页**：`Hooks n/6; battery p; drawn yes|no`（`drawn` 表示本次加载曾成功绘制的历史记录）。
  - **诊断页**：`CB a/b/c; R x/y/z; VG hhhh`（各显示面回调/原因计数与 VG 错误码）。
- 设置持久化：只写卡内 `FENESTRA/bat-num-pref0.bin` 与 `FENESTRA/bat-num-pref1.bin` 两个插件自有记录文件（轮流写入、带校验，只改选项时写卡；不改固件属性、不改图像）。
  - 更换或格式化卡后没有有效记录则回到默认 30s；升级/改名保留这两个文件即可沿用已保存间隔。
  - 读取/保存失败时，状态页显示 `Settings: error`（当前间隔仍生效，改选一次 Refresh 可重试保存）。
- 模块目标 `zf-c301`（module identity `6891edd2…fe08`），所需能力 `0x3b0000`（QUERY / MEMORY / NATIVE / MENU / BINDING）。不刷固件、不写内部 NVM。

## v2 = v1 改名（旧名已作废）

- **v1（旧名）**：模块 id `show-bat-num-zf`，卡文件 `show-bat-num-zf.wlm`（SHA-256 `f74a586d383e81930f980e395944bf81e1382eefc5de08b0608c5fa592664fec`），用户 2026-12-31 回报**真机实测可用**。
- **v2（当前）**：按用户要求把插件名统一改为 `zf` 开头：模块 id / 卡内文件名 / 根页面标题均为 **`zf-battery-num`**。除名称与标题文本外，源码逻辑与 v1 相同；内嵌 companion 二进制 6960 B 逐字节未改。
- 安装 v2 前请先从卡内 `A:\FENESTRA\` **移出旧 `show-bat-num-zf.wlm`**（以及更早的 `battery-zf.wlm`），避免两个模块同时加载、同时挂载同一组渲染回调。
- 设置文件 `bat-num-pref0/1.bin` 名称不变，保留即可沿用之前保存的刷新间隔。

## 本文件夹文档

| 文件 | 内容 |
| --- | --- |
| `README.md` | 本文件：功能、机制、边界、文件位置 |
| [`RUNBOOK.md`](RUNBOOK.md) | 上机步骤、判定标准、需要回填的结果、诊断/错误含义 |
| [`01-port-report.md`](01-port-report.md) | 移植报告：v0.x r10 → v1.0 适配依据、v2 改名、证据链、残余风险 |

## 已知边界

- **v2 未单独上机**：只改模块名与根页面标题文本；v1 功能已由用户真机确认。仍建议按 RUNBOOK 做一次安装/页面/电量叠加/重启恢复确认。
- **仅适用于 Fenestra v1.0 Zf C3.01**：v0.x（link81）核心不通用；旧 v0.x r10 包也不能在 v1.0 上工作（v1.0 要求 672 B `FxUiControl` ABI 2，旧 384 B 控件会被 `FX_ARGUMENT` 拒绝）。
- v1.0 会把带 `FX_SDK_NATIVE` 的 EL0 模块归入 Phase A 提前加载；首次设置读取发生在开机早期。v1.0 模块加载器在 Phase A 使用同一原厂卡打开接口（`0x402e661c`），且 v1 真机已可用，早期时序风险已降低。
- 设置持久化在主机文件模型下验证了五档恢复、50 次轮换、短读写/损坏/关闭失败等；物理卡断电耐久未单独验证。
- 未跑 QEMU/Unicorn 模拟验证，未测多插件并存时的相互影响。

## 文件位置

- 成品：[`dist/zf-battery-num/`](../../dist/zf-battery-num/)（`zf-battery-num.wlm`、`VERSION.txt`、`SHA256SUMS.txt`）
- 源码/构建/验证脚本/证据：[`source/zf-battery-num/`](../../source/zf-battery-num/README.md)
- 本说明与报告：[`doc/zf-battery-num/`](README.md)

## 安全与回滚

- 本插件只读原厂电量快照与绘制回调，不修改相机设置、属性、图像或固件；仅写卡内两个设置文件。
- 回滚：关机 → 取卡 → 删除 `A:\FENESTRA\zf-battery-num.wlm`（如需恢复默认同时删除 `bat-num-pref0.bin` / `bat-num-pref1.bin`）→ 重启；原厂行为恢复。
