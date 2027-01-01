# zf-more-ctrl — PROGRESS

> 插件线：QHXWL/zf-mods（Shutter Shield · QWERTY keyboard · Delete button）→ Fenestra v1.0 Zf C3.01。
> 诊断报告：[doc/zf-more-ctrl/01-port-report.md](../../doc/zf-more-ctrl/01-port-report.md)；使用说明：[doc/zf-more-ctrl/README.md](../../doc/zf-more-ctrl/README.md)；协作说明：[doc/zf-more-ctrl/COLLABORATION.md](../../doc/zf-more-ctrl/COLLABORATION.md)。

## 状态

**DIAGNOSTIC DRAFT（2027-01-01，三合一 WLM 协作中）** — 目标为 Shutter Shield + QWERTY keyboard + Delete button 三合一；当前仓库只包含 entry 快照诊断构建 **diag1**（基于 v5-minus-42，303 条记录）；仅 QEMU 页面验证；真机问题未解决，不建议日常启用。

## 当前迭代

- 版本：**diag1（2027-01-01）**
- 模块 id / 卡文件：`zf-more-ctrl` / `zf-more-ctrl.wlm`（模块 id 由文件名派生；需 exFAT 卡）
- 根页面标题：`ZF More Ctrl diag1`
- 成品：`dist/zf-more-ctrl/zf-more-ctrl.wlm`（85,016 B，sha256 `82a47fd7701e5566e67ed4ed36f1ce8ebde85157f6b828087aafd5d95ee72ba3`）
- 基础补丁集：303 条 / 33,814 B（移除 42-shutter-shield 18 条运行时记录，保留 cave/数据/事件页/pair 表）
- 诊断新增：`E skip` / `E port3` / `E word` / `E page` 四行，entry 开头、apply 前只读采集
- 目标：Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01

## 已完成

| 能力 | 证据 |
| --- | --- |
| 303 条 strict 补丁表与记录清单（33,814 B） | `evidence/records_minus42_full.json`、`evidence/minus42_diff.json` |
| diag1 模块构建（85,016 B，sha256 `82a47fd7…2ba3`） | `evidence/build_receipt.json`、dist 成品 |
| 离线校验 PASS（包/ABI/identity/resident/符号/无 FP/记录数 303/route 4/live 7 等；新增 `zfmc_orig`/`zfmc_patch`/`zfmc_records` 与记录 JSON 的逐字节/逐项比对） | `evidence/verify_receipt.json` |
| 记录→补丁表生成器（`tools/gen_module_header.py`，可由 303 条 JSON 重现当前 `patch_table.h`，LF 输出） | `source/zf-more-ctrl/src/generated/patch_table.h`、`evidence/build_receipt.json` |
| QEMU UI 验证：标题 `ZF More Ctrl diag1`，`ok 303/303 fail 0`、`shadow 17 pool 22`、`Error none`、`Stage done`；诊断行 `flag 0` / `00002c04 b6=0` / `691e40b9` / `pa a15d96000 eq0` | `evidence/qemu-entrydiag.json`、`doc/zf-more-ctrl/images/` |
| 真机 A/B 只读 USB Debug 收据（v5-minus-42 状态） | `evidence/usb-debug-a-state.json`、`evidence/usb-debug-b-state.json` |

## 未完成 / 已知问题

1. 真机 A/B 状态交替原因未闭合（A：`ok 1/303 fail 1` / `code 9 detail 3`；B：`303/303` 全应用后预览卡死、约 10 s 后快门自动关闭、按快门恢复）。
2. A 态 `ok 1` 为延后记录 `0xa028cd3c0` 在失败后仍被应用导致；本诊断构建未修此 bug。
3. 42-shutter-shield 运行时记录已移除；插件页两个 Shutter 开关仅写设置 cell，无快门动作。
4. 关机→再开机约 20 s 黑屏只在此前 v5（321 条）观察；minus42/diag1 未复测，旧归因未获支持。
5. QWERTY/Delete 未在本构建重验；Delete 功能没有完整真机验收。
6. 不能与 zf-vpmods / 其它 zf-mods 框架插件同卡。
7. 本构建尚未真机验证；QEMU 不能代表真机关机/恢复行为。

## 需要协助（协作入口）

完整任务清单、代码入口与复跑边界见 [doc/zf-more-ctrl/COLLABORATION.md](../../doc/zf-more-ctrl/COLLABORATION.md) §4、§6。优先项：

1. 真机 A/B 两态回填 diag1 完整页面（含四行 E 诊断行）。
2. 修复 `fenestra_native_entry()` 在 `run_apply()` 失败后仍置 `g_early_applied=1`、延后应用 `0xa028cd3c0` 的半状态 bug。
3. 单变量拆分 303 条记录，定位 B 态预览卡死/约 10 s 自动关快门。
4. 恢复 42-shutter-shield 真实运行时快门动作（18 条移除记录见 `evidence/minus42_diff.json`）。
5. 完成 QWERTY/Delete 验收、A/B stock 恢复路径研究、与 zf-vpmods 的兼容性决策。

## 下一步

1. 用 diag1 在真机 A、B 两态采集插件页全部行（含 `E skip` / `E port3` / `E word` / `E page`），确认 entry 时 `0xa035b46b8`、`0x0d15100c`、`0x40396a98` 与页映射。
2. 根据回填区分“低 DDR 保留旧补丁”与其它恢复/时序路径；不要在日常启用本包。
3. 后续才考虑修复 `ok 1` bug、删除/重建 Shutter Shield 适配与解决 B 态卡死。
4. 其它协作任务按 COLLABORATION.md 的优先级推进。

## 上机状态

**本构建未在真机验证（QEMU only）。** 相关真机数据来自 v5-minus-42（A/B 交替与只读收据）；不把 QEMU 结果表述为真机行为。
