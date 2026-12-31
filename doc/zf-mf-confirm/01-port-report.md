# zf-mf-confirm v1 — Fenestra v1.0 Zf C3.01 移植报告

（同步自本地工程适配报告；路径已按本仓库 `dist/` / `doc/` / `source/` 结构改写。）

- 日期：2026-12-31
- 目标：把原适配 Fenestra v0.x（link81 系列）的 Zf dummy（非 CPU）镜头对焦检测插件 `mf-confirm-zf` 移植为 Fenestra v1.0（GitHub tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e`）的 `.wlm` 插件。
- 交付：[`../../dist/zf-mf-confirm/mf-conf.wlm`](../../dist/zf-mf-confirm/mf-conf.wlm)（id `mf-conf`，66,242 B，SHA-256 `b80ac4a977bea79781505d61e1f97ff39672895ed0249eb1d22e8c74962affed`）
- 状态：**离线构建 + v1.0 owner preflight 通过 + 主机状态机测试通过；未上机，未做 v1.0 QEMU/Unicorn 动态验证**。

## 1. 输入与基线（全部事实）

| 项 | 值 |
| --- | --- |
| 上游基线 | Fenestra tag `v1.0.0-zf-c301`（GitHub API refs/tags 返回 commit `be60ed0cbd80f2053021be73543f084c648e437e`；源码 tarball SHA-256 `bcfa6491e97bae54a6e0d108a2a236c14204ecad7d7a06535cebf1516ca91e4b`；本仓库不内置上游源码 tarball，复跑构建需自备该 tag 源码树） |
| v0.x 模块源（历史工程） | `work/fenestra-zf-link81-upstream-20261102/modules/mf_confirm_hysteresis_20261117/`（`module.c` `1bbedb82…`，`native_sdk.c` `bccde5fa…`，`native_blob.h` `7c095bdc…`，`native_policy.h` `5b9e94f8…`，`native_sdk.h` `2fb978fb…`）；快照已复制到本仓库 `source/zf-mf-confirm/src/v0x-baseline/` |
| v0.x 旧交付件（历史工程） | `deliverables/mf-confirm-zf.wlm`（SHA-256 `bd44b794fc92dd563bb1bb894779be5a8b47698b218e43498640f354f0d2b826`，64,131 B，未改动） |
| v0.x 原生构建现场（历史工程） | `tmp/build/mf-native-stocklike-20261117/`（`native.bin` 54,416 B、`result.json`、`native.elf` 等，未改动） |
| v1.0 目标档案 | `targets/zf-c301.json`：`sha256 = module_identity = 6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08`（与 v0.x 模块 identity 相同） |
| 构建工具 | 上游 `host/build_sdk_module.py` + WinLibs LLVM 19.1.1（clang/ld.lld），经 `source/zf-mf-confirm/tools/build_mf_conf_v1.py` 调用 |

## 2. 改动与依据

### 2.1 源码复用（未改 `module.c`）

`src/v1.0/module.c` 与 v0.x 基线内容相同（构建时本地 CRLF 源文件 SHA-256 `1bbedb82…`，与 `evidence/v1.0-port-20261231/module.json` 的 sources 记录一致）。注：本仓库 `.gitattributes` 把文本行尾归一为 LF，因此 checkout 后仓库内文本源码的 SHA-256 与构建时不同（例：`module.c` 为 `61f52e73…`，`native_sdk.c` 为 `f80e3910…`），编译产物不受影响。v1.0 的 EL0 service-ABI 与 SDK 仍提供 `FxSdkClient` / `fx_sdk_*` / `FxServiceModule`；`FxUiControl` 从 v0.x 的 384 B 变为 v1.0 的 672 B（`FX_UI_TEXT` 128 B），用 v1.0 头文件重编后 `.abi=1`（`FX_PLATFORM_ABI`）与 `bytes=sizeof(FxUiControl)` 被 v1.0 `ui_decode_control` 接受并归一为 ABI 2（`src/platform_ui_store.c:286-289`）。v1.0 `FX_UI_SWITCH` 选择器发送 `FX_INPUT_CHANGE` + 值 0/1（`src/native_ui.c:176`），与 `module.c` 既有事件分支一致。

### 2.2 模块 id 改为 `mf-conf`（7 字符）

v1.0 `docs/getting-started.md` §6 明确：`.wlm` 放入 `A:\FENESTRA\`，FAT32 上 stem 需 `<= 8` 字符，被 SFN 改写带 `~` 的 `.wlm` 会被跳过；模块 id 与卡文件名派生一致（v0.x 规则同）。原 `mf-confirm-zf`（12 字符）在 exFAT 可用但在 FAT32 有被跳过风险；新包统一使用 `mf-conf.wlm` / id `mf-conf`。**本地工程冲突检索（2026-12-31）**：排除该插件自身目录后，在旧工程 `plugin/` 与 `deliverables/` 的文本文件中检索 `mf-conf.wlm`、`--id mf-conf`、`"id": "mf-conf"` 均无命中；文件名检索只见到历史 v0.x 文件 `MF-confirm-zf.wlm` / `mf-confirm-zf.wlm`（不同 stem/id）。本仓库入库时其它目录仅有 `zf-dx-fx`（id `dxfx`），无冲突。

### 2.3 早期启动（Phase A）槽位等待重试（`native_sdk.c` 唯一代码改动）

**事实依据：**
- v1.0 `docs/architecture.md` 与 `src/platform/common/port_lifecycle.c`：`((required|optional) & FX_SDK_NATIVE) != 0` 的模块被 `fx_module_classify_boot_flags()` 归为 Early（Phase A），在 `boot_settled = 1`（Nikon boot barrier / Stage-4 `Create2nd` 之前）由 `fx_port_boot_plan_run_early` 装载。
- 本模块 `required = 0x3b0000` 含 `FX_SDK_NATIVE`（0x80000），因此必然走 Phase A 早期装载。
- v0.x link81 的模块控制器在 `manager->activated` 后才启动（`src/platform/zf_c301/module_controller.c:146`），由启动/卡事件驱动，晚于启动早期。
- 原生 companion 的 `install()`（`native.bin` 偏移 0x898）在两个股票指针槽不是 0x40db2080 / 0x40db0b18（也不是已安装自己的回调）时返回 11 / 12；这两个槽分别是运行期注册的：`40db1ff4 → 40e25630` 写 `0xa03a0b378`；`40db0a1c → 40c0020c` 写 `0xa036841c8`（历史工程 `reports/mf-confirm/evidence/mf-confirm-20261106-audit/` 的 `40db1ff4.c` 与 `lowerbar-native-focus-chain.md`）。`40db8038` 是 `40db1ff4` 的唯一直接调用者且无直接 caller（运行期入口）。

**改动：** `src/v1.0/native_sdk.c` 在 `OPEN` 之后新增 `core.schedule` 打开（`SCHEDULE` 状态），`PREPARE` 收到 `value[0] == 11u || 12u` 时不立即调用 `fail()`，改为 `RETRY_TICKET` → `RETRY_SLEEP`（`fx_sdk_wait(schedule, retry_ticket, 50u)`，50 个原生 RTOS tick）→ 回到 `PREPARE` 重新调用原生 `fm_control(0)`；**重试有界：最多 60 次**（`retry_attempts++ < 60u`），超过预算仍为 11/12 时落回原 `fail(r->value[0])` 路径。其它错误码沿用原 `fail()`。这样若 Phase A 早于股票槽注册，模块先在有界窗口内周期重试，待槽位写入股票原值后完成 `APPLY/VERIFY`；若 60 次预算耗尽（例如槽位永久不符），模块进入 `READY` 且 `error=11/12`，`module.c` 照常创建页面并显示 `Status: Error`（不会无限无页面）；注意重试等待期间 `fm_native_step` 返回非 0，模块页尚未 PUT，因此页面上不会看到 `Starting`。若槽位一开始就就绪，PREPARE 第一次成功，行为与旧版一致（仅多一次 `core.schedule` open）。

### 2.4 原生 companion blob 沿用（未重编）

`src/v1.0/native_blob.h` 与 v0.x stocklike 源 SHA-256 相同（`7c095bdc…`），解析出的 54,416 B 与历史工程 `tmp/build/mf-native-stocklike-20261117/native.bin` 逐字节相同；其 `result.json` 的 4 处补丁（`0xc00006bcc→0xc00000300`、`0xc00009288/0xc00009290→0xc00000200`、`0xc00009550→0xc00000200`）逐字核对一致（收据见 `evidence/v1.0-port-20261231/verify-v1-port.json`）。v1.0 zf-c301 目标 identity 与 v0.x 相同（`6891edd2…`），EG 代码地址未变。

### 2.5 构建参数

`source/zf-mf-confirm/tools/build_mf_conf_v1.py` 固定参数：`--target zf-c301 --required 0x3b0000 --native-stack-bytes 65536 --user-stack-bytes 65536 --lifecycle-tier resident --id mf-conf`。原生栈保持 64 KiB 与 v0.x 一致（克隆的 display 函数栈帧本身约 8.8 KiB，且调用链较深）。重跑该脚本得到同一 SHA-256（`b80ac4a9…`）。

## 3. 离线验证结果

1. **v1.0 独立 preflight**（`tools/verify_v1_port.py` 调用上游 `host/module_header.py:validate_package`）：PASS。`.wlm` 为 package version 3、header 128 B、entry ABI 1（EL0 service）、required 0x3b0000、optional 0、stacks 65536/65536、period 33 ms / budget 100 ms、tier resident、body SHA-256 自洽、identity 与 `targets/zf-c301.json` 一致。收据 [`verify-v1-port.json`](../../source/zf-mf-confirm/evidence/v1.0-port-20261231/verify-v1-port.json)，构建器回执 [`module.json`](../../source/zf-mf-confirm/evidence/v1.0-port-20261231/module.json)。
2. **v1.0 hook 冲突审计**：`standard_core_hooks('zf-c301')` 共 37 个 hook；5 个克隆股票函数区间（task `0x40e25370+580`、postprocess `0x40e26408+10140`、classifier `0x40e10ac0+4300`、display `0x40db0b18+5288`、indicator `0x40db2080+264`）内 0 个 hook；native blob 内无直接 B/BL 指向 hook；161 个 veneer 目标无一为 hook。v1.0 未引用/未占用 `0xa03a0b378`、`0xa036841c8`（`src`/`include`/`targets` 检索无命中）。
3. **GUI profile 常量审计**：`targets/zf-c301.json` 的 `GUI_VALUE_CHILD_ID=0x4917`、`GUI_MUTEX=0xa03408b68`、`GUI_LOCK_FN=0x40d31444`、`GUI_UNLOCK_FN=0x40d313f0`、`GUI_CURRENT_PAGE=0x403e49d4`、`GUI_MARK_DIRTY=0x403fb644` 与 `graphical_switch` 使用的硬编码一致；`camera.menu.text.get=0x40338ee8` 被 v1.0 hook 到 `fx_zf_menu_text→fx_port_menu_text`，静态读源码确认：stock 文本 id 走原文本表，模块 UI 文本 id（`>= mod_base`）经 `fx_port_module_text→fx_native_ui_text` 返回 UTF-16 标签（`port_menu_ui.c:486-514`、`port_module_ui.c:332-351`、`native_ui_values.c:446-480`）。此结论为静态，未动态验证。
4. **主机状态机测试**（`evidence/v1.0-port-20261231/host-native-sdk-test.c`，用 v1.0 头文件在主机 clang 编译，三个场景）：(a) 正常路径——PREPARE 前两次返回 11 后返回 0：新 `native_sdk.c` 完成 153 步，2 次 50-tick 等待、42 页映射（14 页 × 3 private roots）、DECLARE 1 次、APPLY(op1)+VERIFY(op3)、开关关闭 APPLY(op2)+VERIFY，`RESULT PASS`；(b) 重试耗尽路径——PREPARE 始终返回 11：61 次 PREPARE / 60 次 50-tick 等待后结束于 `error=11, observation=0, apply_ops=0`，`RESULT PASS_BOUNDED_FAIL`（证明有界回退到 fail 生效，页面会得到 Error 状态）；(c) 负对照——同一 harness 对未修改 v0.x `native_sdk.c`：`RESULT FAIL 6`（证明测试能区分修复）。输出见 [`host-native-sdk-test.stdout.txt`](../../source/zf-mf-confirm/evidence/v1.0-port-20261231/host-native-sdk-test.stdout.txt)、[`host-native-sdk-test-bounded-fail.stdout.txt`](../../source/zf-mf-confirm/evidence/v1.0-port-20261231/host-native-sdk-test-bounded-fail.stdout.txt)、[`host-native-sdk-test-v0x-negative-control.stdout.txt`](../../source/zf-mf-confirm/evidence/v1.0-port-20261231/host-native-sdk-test-v0x-negative-control.stdout.txt)。

## 4. 未验证 / 风险（明确标注）

- **未上机（真机）**；**未在 v1.0 QEMU/Unicorn 全系统 E2E 运行本 WLM**。`physical_qualified: false` 的 v1.0 自身也要求真机资格验证。
- 第 2.3 节的早期槽位注册时序是基于源码/反编译的**推断**，没有 v1.0 动态观测；主机状态机只证明 C 侧有界重试逻辑，不证明真实固件在 Phase A 的槽位值。若实测页面显示 `Error` 或一直看不到模块页，优先按此线索排查。
- `graphical_switch` 在 v1.0 模块页面（`FxNativeUi` 行渲染）上能否找到 id `0x4917`、draw callback `0x4032c5d0` 的控件未动态验证；若找不到，原生函数返回 0x101/0x102 且不修改控件（模块开关功能本身仍走 v1.0 选择器事件），但这属于推断。
- 功能本身在 v0.x QEMU 收据中即为 `feature_complete: false`（真实传感器/DSP、主体识别接受未验证）；本包不声称功能在真机有效。
- 原生 companion blob 内含逐字复制的原厂 EG 函数克隆（54,416 B，来自历史 v0.x stocklike 构建）；本仓库为公开仓库，再分发与使用风险由使用者自行判断。
