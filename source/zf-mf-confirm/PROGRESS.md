# zf-mf-confirm — PROGRESS

## 状态

Fenestra v1.0（`v1.0.0-zf-c301`）适配版 **离线构建与 preflight 通过**；已有可上卡候选 `mf-conf.wlm`，**未上机 / 未做 v1.0 QEMU 动态验证**。

## 当前迭代

2026-12-31 · **zf-mf-confirm v1**（模块 id `mf-conf`）· 成品 [`../../dist/zf-mf-confirm/mf-conf.wlm`](../../dist/zf-mf-confirm/mf-conf.wlm)（SHA-256 `b80ac4a977bea79781505d61e1f97ff39672895ed0249eb1d22e8c74962affed`，66,242 B）· 文档 [`../../doc/zf-mf-confirm/README.md`](../../doc/zf-mf-confirm/README.md) · 报告 [`../../doc/zf-mf-confirm/01-port-report.md`](../../doc/zf-mf-confirm/01-port-report.md)

## 已完成

- 上游基线：Fenestra tag `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`，tarball SHA-256 `bcfa6491e97bae54a6e0d108a2a236c14204ecad7d7a06535cebf1516ca91e4b`）；本仓库不内置上游源码 tarball。
- 从 v0.x stocklike 源（历史工程 `work/fenestra-zf-link81-upstream-20261102/modules/mf_confirm_hysteresis_20261117/`）建立 `src/v0x-baseline/` 只读基线；原 v0.x 交付 `deliverables/mf-confirm-zf.wlm` 与 `tmp/build/mf-native-stocklike-20261117/` 未改动。
- `src/v1.0/`：`module.c` 保持 v0.x 原样；`native_sdk.c` 增加 v1.0 早期启动（Phase A）槽位未注册时的 `core.schedule` 等待重试（仅对原生返回 11/12 生效，最多 60 次×50 ticks，超限回到原 `fail()` 使页面显示 `Error`）；`native_blob.h` 原生 companion 逐字节沿用（哈希与 v0.x stocklike `module.json` 源登记一致）。
- 以 v1.0 构建器产出 `mf-conf.wlm`（id `mf-conf`，target `zf-c301`，package v3 / header 128 B / EL0 ABI 1 / required 0x3b0000 / stacks 65536+65536 / resident）；重复运行 [`tools/build_mf_conf_v1.py`](tools/build_mf_conf_v1.py) 可字节复现同一 SHA-256。
- 独立离线验证 [`tools/verify_v1_port.py`](tools/verify_v1_port.py) 全部通过：v1.0 `validate_package` 预检、identity 匹配、native blob 一致性及 4 处补丁字、对照 v1.0 37 个 Core hook 无区间/分支/veneer 冲突、`graphical_switch` 所需 GUI profile 常量一致。收据：[verify-v1-port.json](evidence/v1.0-port-20261231/verify-v1-port.json)。
- 主机状态机测试（`native_sdk.c`）：PREPARE 返回 11 两次后成功 → 等待 2×50 ticks 后完成 APPLY/VERIFY 并响应开关关闭（`RESULT PASS`）；PREPARE 始终返回 11 → 60 次重试后落 `error=11`（`RESULT PASS_BOUNDED_FAIL`）；未修改 v0.x `native_sdk.c` 在同一 harness 上 `RESULT FAIL 6`（负对照）。见 [正常路径](evidence/v1.0-port-20261231/host-native-sdk-test.stdout.txt)、[重试耗尽路径](evidence/v1.0-port-20261231/host-native-sdk-test-bounded-fail.stdout.txt)、[负对照](evidence/v1.0-port-20261231/host-native-sdk-test-v0x-negative-control.stdout.txt)。

## 未完成

- 未在真机 Zf C3.01 + Fenestra v1.0 上安装/启动/对焦验证。
- 未在 v1.0 QEMU/Unicorn 全系统环境中加载本 `.wlm`（早期槽位注册时序、`FxNativeUi` 页面上的 `graphical_switch` 黄色开关路径均为静态推断或主机模拟）。
- v0.x 既有功能边界仍在：真实传感器/DSP 与主体识别接受在 v0.x 的 QEMU 收据中即标为 `feature_complete: false`。

## 下一步

1. 按 [`../../doc/zf-mf-confirm/RUNBOOK.md`](../../doc/zf-mf-confirm/RUNBOOK.md) 装卡上机，回填 Modules 状态、页面 Status、开关与取景器指示变化。
2. 若页面显示 `Error` 或一直看不到模块页，按 RUNBOOK 失败清单回传屏幕与卡文件，核对 v1.0 早期槽位实际时序。
3. 如需补动态验证：在具备 v1.0 全套 QEMU 环境时，将本 `.wlm` 加入 `card/FENESTRA/` 运行启动与菜单检查。

## 上机状态

**未上机。** 仅离线构建、v1.0 预检与主机状态机模拟。原 v0.x `mf-confirm-zf.wlm` 的历史 QEMU 收据（在历史工程 `reports/mf-confirm/evidence/mf-confirm-20261106-audit/`，不在本仓库内）不代表 v1.0 包已在真机或 QEMU 验证。
