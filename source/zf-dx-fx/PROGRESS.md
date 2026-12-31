# zf-dx-fx PROGRESS

## 状态
离线构建 + 主机测试 + 包校验 PASS；**真机未验证**（插件 v1，2026-12-31）。默认 Enable=Off。

## 当前迭代
- 版本：`zf-dx-fx-v1-20261231`
- 成品：`dist/zf-dx-fx/dxfx.wlm`；文档：`doc/zf-dx-fx/`；源码：`source/zf-dx-fx/`
- 卡文件：`card/dxfx.wlm`（8387 B，SHA-256 `2930d81b7d3a8e42f76d0654791fbf177b894506e37b08068cb80d3b4cc0ab4f`）
- 模块 id：`dxfx`；目标：Fenestra v1.0 `v1.0.0-zf-c301` / Nikon Zf C3.01（identity `6891edd2…fe08`）
- 功能来源：`YCX81/z8-extended` `modules/dx-fx`（FX Area with DX Lens；main commit `6cd9846e…`）；参考旧 v0.x 插件 `deliverables/fenestra-zf/override-dx-zf-20261119a/`（只读）
- 基线溯源：Fenestra tag `v1.0.0-zf-c301` = commit `be60ed0cbd80f2053021be73543f084c648e437e`，tarball SHA-256 `bcfa6491e97bae54a6e0d108a2a236c14204ecad7d7a06535cebf1516ca91e4b`（与 GitHub codeload 同 ref 包逐字节相同）——`evidence/upstream-provenance-20261231.json`

## 已完成
- Z8 `dx-fx` 行为梳理：9 个 hook、门控 `dx_fx_gate`、键语义（`0x4002D0C` DX lens attribute / `0x4002D13` FX-area exemption flag，差 7）——证据见 `../../doc/zf-dx-fx/01-port-report.md` §1（报告 §1）。
- Zf C3.01 对应属性对定位：`0x04002b0c` / `0x04002b13`；descriptor group 0x2b idx 0x0c/0x13，type 9，value cell `0xa03e5cf88` / `0xa03e5cfa8`；getter `0x410a1d54` 原像核对 PASS——`evidence/zf-eg-evidence-20261231.json`、`tools/verify_eg_evidence.py`。
- Zf guard 引用汇总：90 个函数引用两键之一，11 个同时引用（含 `0x40686f20`、`0x405ecebc`、`0x40628974`、`0x40f78b80`/`0x40f7bbd4`、`0x40ef5048`、PTP 408xxxxx 系列）——`evidence/zf-eg-dx-guard-sites-20261231.json`、`tools/dump_guard_refs.py`。注意 exemption 是全局属性，PTP/capture 校验也会读到（见报告 §2.1 偏离说明）。
- 新 native v4 插件源码：`src/dxfx.c`、`src/dxfx_logic.h`；UI 开关/状态行；`A:\FENESTRA\DXFX.CFG` 持久化；每 100 ms 覆写 DX 豁免 cell（关闭恢复）；不写画幅键。
- 构建：`tools/build_plugin.py` → `evidence/build.stdout.txt`、`evidence/module.json`；独立包校验 `evidence/package-verify-20261231.json` PASS。
- 主机单测：`tools/host_test.c`（gcc 13 ASan/UBSan）PASS——`evidence/host-test-20261231.txt`。

## 未完成
- **真机上机验证**（未连相机、未刷写、未发设备命令）：DX 镜头上 `attr/ex` 实际读数、菜单/拍摄行为、视频画幅、关闭恢复均未验证。
- 未跑 QEMU/Unicorn 模拟（native v4 加载未在模拟器验证）。
- 若真机上相机高频回写 cell、缓存 guard 结果，或仍需强制画幅，本版仅靠 100 ms 轮询；可能需要改为读取入口 hook 或代码 patch（参考 Z8 9 站点 hook）。
- 全局 exemption 标志对 PTP 能力/数据路径与 capture 校验的影响未真机验证；与 Z8 定向 hook 的差异已在报告标注。
- FTZ + F 口 DX 镜头、1:1/16:9 选择保留、取景框 DX 标识等边缘行为未验证。

## 下一步
1. 按 `../../doc/zf-dx-fx/RUNBOOK.md` 上机：Enable Off 基线 → 插 DX 镜头看 Status 行 `attr=`/`ex=` → Enable On → 菜单选 FX → 拍照/视频验证 → 关 Enable 验证恢复。
2. 回填 §3 必填项；若失败按 Diagnostics `err=` 码与填写表定位。
3. 如需修复，优先根据真机读数调整（例如 `attr` 实际取值、`ex` 是否被相机重写、菜单是否需要重进才刷新）。

## 上机状态
**未验证**（`physical_qualified=false`）。仅离线构建、主机测试、静态字节/反编译证据；任何 QEMU/主机结论都不代表真机行为。
