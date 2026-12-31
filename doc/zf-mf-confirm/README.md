# zf-mf-confirm v1（2026-12-31）— 功能与使用说明

**卡文件**：`mf-conf.wlm`（66,242 B，SHA-256 `b80ac4a977bea79781505d61e1f97ff39672895ed0249eb1d22e8c74962affed`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-mf-confirm/mf-conf.wlm`](../../dist/zf-mf-confirm/mf-conf.wlm) → 复制到卡上 `A:\FENESTRA\mf-conf.wlm`（不要改名；模块 id `mf-conf` 由文件名派生）  
**状态**：离线构建 + v1.0 owner preflight + 主机状态机测试 PASS；**真机未验证**（`physical_qualified=false`）；**未在 v1.0 QEMU/Unicorn 动态运行**。

## 这是什么

把原先适配 Nikon Zf Fenestra v0.x（link81 系列）的 dummy（非 CPU）镜头 MF 对焦确认检测插件 `mf-confirm-zf` 移植为 **Fenestra v1.0（`v1.0.0-zf-c301`）插件**：

- 模块 id / 卡文件名：`mf-conf` / `mf-conf.wlm`（EL0 service-ABI `.wlm`，package v3，target `zf-c301`，resident）。
- 页面标题仍为 `MF confirmation Zf (research)`，包含 `non-CPU MF detect` 开关及 `Status` / `Debug`（`G:xxxx T:xxxx M:xxxx`）/ `Inputs`（`L:xx M:xx D:xx A:xx`）状态行。
- 模块内部沿用同一份 54,416 B 原生 companion blob（`native_blob.h`，与 v0.x stocklike 包逐字节一致），通过 v1.0 保留的 `core.memory` / `rtos.mappings` / `core.translation` / `fx_sdk_declare` 路径装载并挂接股票回调槽。

> **卡上文件名变更**：原 v0.x 交付件文件名为 `mf-confirm-zf.wlm`（12 字符 stem）。v1.0 `docs/getting-started.md` §6 要求 `.wlm` stem `<= 8` 字符（否则 FAT32 上被 SFN 改写带 `~` 的 `.wlm` 会被跳过），因此本插件改用 `mf-conf.wlm`（7 字符），模块 id 随之改为 `mf-conf`。卡上若还留有旧 v0.x `mf-confirm-zf.wlm`，先移除或改名，避免同功能旧 id 混装。

## v1.0 适配改了什么、为什么

1. **按 v1.0 SDK / 头文件重编**：`FxUiControl` 变为 672 B（v0.x 为 384 B），`FX_UI_TEXT` 128 B；`module.c` 源码与 v0.x 逐字节相同，在 v1.0 SDK 下编译即得到新 ABI（`.abi=1` 由 v1.0 `ui_decode_control` 接受并归一为 ABI 2）。
2. **id 缩为 `mf-conf`（7 字符）**：见上方“卡上文件名变更”。
3. **v1.0 早期启动（Phase A）有界重试**：v1.0 把带 `FX_SDK_NATIVE` 的模块归入 Phase A，在 Nikon boot barrier（Stage-4 `Create2nd` 之前）加载；而 v0.x link81 在启动完成/卡挂载事件之后才启动模块。股票回调槽 `0xa03a0b378`、`0xa036841c8` 是运行期注册的（`40db1ff4→40e25630`、`40db0a1c→40c0020c`），早期装载时可能尚未写入原值。`native_sdk.c` 因此增加 `core.schedule` 打开步骤与重试状态：原生 `fm_control(0)` 返回 11/12（槽尚未为股票原值）时睡 50 ticks 后重试，**最多 60 次（约 3000 ticks）**；超过预算仍为 11/12 时回到原 `fail()` 路径，模块页面照常创建并显示 `Status: Error`，不会无限停留在无页面状态。
4. **构建参数对齐 v0.x**：`--required 0x3b0000`（QUERY|MEMORY|NATIVE|MENU|BINDING）、native/user stack 均 65536 B、`--lifecycle-tier resident`。

## 静态审计与离线验证

全部收据在 [`../../source/zf-mf-confirm/evidence/v1.0-port-20261231/`](../../source/zf-mf-confirm/evidence/v1.0-port-20261231/)：

- 上游 v1.0 `host/module_header.py:validate_package` 对成品 `.wlm` 预检通过（version 3，header 128 B，EL0 service entry ABI=1，required 0x3b0000，stacks 65536/65536，resident）。
- 嵌入的 `native_blob.h` SHA-256 与 v0.x stocklike `module.json` 登记的源哈希一致（`7c095bdc…`）；解析出的 54,416 B 与 v0.x `native.bin` 逐字节相同，4 处 `result.json` 补丁字与跳转目标全部匹配。
- 对照 v1.0 `zf-c301` 完整 37 个 Core hook 表：没有任何 hook 落在 5 个克隆股票函数区间内，没有直接 B/BL 或 veneer 目标指向 v1.0 hook；v1.0 未占用 `0xa03a0b378` / `0xa036841c8`。
- `graphical_switch` 依赖的 v1.0 GUI profile 常量（`GUI_VALUE_CHILD_ID=0x4917`、mutex、lock/unlock、current page、mark dirty）与预期一致；v1.0 的 `0x40338ee8` hook（`fx_zf_menu_text`）对模块 UI 文本 id 走 `fx_port_module_text`/`fx_native_ui_text` 解析（静态阅读，未动态验证）。
- 主机状态机测试（三个场景）：(a) PREPARE 连续两次返回 11 后成功 → 2 次 50-tick 等待后完成 APPLY/VERIFY（`RESULT PASS`）；(b) PREPARE 始终返回 11 → 60 次 50-tick 重试后落 `error=11`（`RESULT PASS_BOUNDED_FAIL`，61 次 PREPARE / 60 次等待）；(c) 负对照：未修改 v0.x `native_sdk.c` → `RESULT FAIL 6`。

## 已知边界（必须读）

- **没有真机刷写/上机**；未运行 v1.0 QEMU/Unicorn 全系统 E2E。`physical_qualified: false` 的 Fenestra v1.0 本身也不替代真机资格。
- 早期启动重试的**真实时序**只做了静态推断 + 主机状态机模拟；若 v1.0 的槽位实际写入另有条件（例如被无条件覆盖），本包未验证。
- v1.0 模块页面是新的 `FxNativeUi` 渲染路径；`graphical_switch` 对黄色开关控件（回调 `0x4032c5d0`）的运行时补丁是否命中，未动态验证（找不到时原生函数返回 0x101/0x102 且不修改控件，开关功能仍走 v1.0 选择器事件；属推断）。
- 模块页在原生初始化 `READY` 后才 `FX_UI_PUT`，重试等待期间页面上不会显示 `Starting`；`Starting` 仅在初始化成功、首次 snapshot 之前的极短瞬态出现，重试预算耗尽后页面会以 `Status: Error` 出现。
- 该功能在 v0.x 的 QEMU 收据本身亦标注 `feature_complete: false`（真实传感器/DSP 与主体识别接受仍待验证）；本 v1.0 包不改变这一点。

## 本文件夹文档

| 文件 | 内容 |
| --- | --- |
| `README.md` | 本文件：功能、v1.0 改动、离线验证、边界 |
| [`RUNBOOK.md`](RUNBOOK.md) | **上机步骤**、需要回填的结果、判定标准、回滚 |
| [`01-port-report.md`](01-port-report.md) | 移植报告：源码复用、早期重试验证依据、hook 冲突审计、主机测试、残余风险 |

## 文件位置

- 成品：[`dist/zf-mf-confirm/`](../../dist/zf-mf-confirm/)（`mf-conf.wlm`、`VERSION.txt`、`SHA256SUMS.txt`）
- 源码/构建/证据：[`source/zf-mf-confirm/`](../../source/zf-mf-confirm/README.md)
- 上游基线：Fenestra tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e`，源码 tarball SHA-256 `bcfa6491e97bae54a6e0d108a2a236c14204ecad7d7a06535cebf1516ca91e4b`（本仓库不内置上游源码 tarball）

## 安全与回滚

- 本插件只作为 Fenestra v1.0 卡上模块加载，不刷固件、不写内部 NVM。
- 回滚：关机 → 取卡 → 把 `A:\FENESTRA\mf-conf.wlm` 改名为 `mf-conf.wlm.disabled`（exFAT）或 `mf-conf.off`（FAT32），或直接删除 → 重启。
