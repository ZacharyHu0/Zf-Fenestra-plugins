# zf-battery-num — PROGRESS

> 本文件是本插件线的总体进度入口；逐轮细节与收据见 `evidence/` 与
> `doc/zf-battery-num/01-port-report.md`。

## 状态

**可用（v1 逻辑已真机确认；v2 改名版离线验证通过、未单独上机）**：v1（旧名 `show-bat-num-zf`）于 2026-12-31
由用户回报真机实测可用；按要求改名 `zf-battery-num`（模块 id / 卡内文件名 / 根页面标题）为 v2，重编并验证通过。

## 当前迭代

- 版本：**v2**（`zf-battery-num`，2026-12-31；仅改名 + 根页面标题文本）
- 成品：`dist/zf-battery-num/zf-battery-num.wlm`（19532 B，sha256
  `e5ea03cb6ff69bd52eaa208e4a9fdeedb0e4473368a431a4d3c5fd978b93a904`）
- 目标：Fenestra v1.0（GitHub tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e`）
  / Nikon Zf C3.01（target `zf-c301`，module identity `6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08`）
- 模块 id / 卡内文件 / 菜单标题：`zf-battery-num` / `FENESTRA/zf-battery-num.wlm` / `zf-battery-num`
- 旧 v1（已作废，旧名，不在本仓库分发）：`show-bat-num-zf.wlm`，sha `f74a586d…4fec`，真机实测可用
- 旧 v0.x r10 基线：`show-battery-num-zf-c301-20261103-r10.zip` 的 `show-bat-num-zf.wlm`（sha `df136ab1…7319`），**不适用于 v1.0**

## 已完成

| 能力 | 证据 |
|---|---|
| **v1 真机实测可用**（用户 2026-12-31 回报，Fenestra v1.0 + Zf C3.01） | 本文件「上机状态」 |
| v2 改名（module id / 卡内文件 / 根页面标题 `zf-battery-num`；包内无旧名字符串） | `evidence/package-verify.json`、`evidence/build_receipt.json` |
| 源码来源：Fenestra v1.0 快照与 GitHub tag `v1.0.0-zf-c301` 900/900 文件一致 | `evidence/source-provenance.json` |
| v1.0 构建器重建（`--id zf-battery-num --target zf-c301 --required 0x3b0000 --optimize s`）产物 = dist | `evidence/build_receipt.json`、`evidence/module.json` |
| UI 适配：`FxUiControl` 384 B/ABI 1 → 672 B/ABI 2 | `doc/zf-battery-num/01-port-report.md` §2 |
| 钩子适配：`FxHookProgramV1`（32 步 ABI-1，1576 B） | 同上 |
| companion 逐字节未改（6960 B，sha `652da540…23a0`，偏移 4708/4624/6952） | `evidence/build_receipt.json` §native_companion |
| 5 项主机测试（v1.0 头文件 + ASan/UBSan）：native/loader/ui/status/preferences | `evidence/host-tests.txt` |
| 原厂 Zf C3.01 EG 159 项绑定校验复跑 PASS | `evidence/eg-bindings-verification.json` |
| 包校验（`validate_package` + blob/字符串/源码哈希检查） | `evidence/package-verify.json` |

## 未完成

1. **v2 未单独上机**：改名重编版未单独确认（逻辑与实测可用的 v1 相同）。
2. **未跑 v1.0 模拟器/QEMU/Unicorn**。
3. 设置持久化的长期写卡耐久、异常断电，以及多插件并存影响未单独验证。

## 下一步

1. 按 `doc/zf-battery-num/RUNBOOK.md` 上机确认 v2（移出旧 `show-bat-num-zf.wlm`，放入 `zf-battery-num.wlm`，
   启用并进入 WonderLantern → `zf-battery-num`，核对显示/开关/五档/重启恢复）并回填。
2. 复跑离线闸门：`python tools/build_and_test.py --fenestra-src <Fenestra v1.0 checkout>`。

## 上机状态

- **v1（`show-bat-num-zf.wlm`，sha `f74a586d…4fec`）**：用户 **2026-12-31 回报真机实测可用**。
- **v2（`zf-battery-num.wlm`，sha `e5ea03cb…a904`）**：改名重编版，**未单独上机**。
