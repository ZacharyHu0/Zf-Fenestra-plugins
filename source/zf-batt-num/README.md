# zf-batt-num（源码）

`zf-batt-num` 是 Nikon Zf C3.01 / Fenestra v1.0 的「电量数字显示」卡上插件（native v4：单 EL1 常驻模块，无 EL0 loader / 无内嵌 companion blob）。
本目录是它的源码、构建脚本与验证证据。

- 成品插件：[`../../dist/zf-batt-num/zf-batt-num.wlm`](../../dist/zf-batt-num/zf-batt-num.wlm)（11,492 B，SHA-256 `2dd1a7c42403c6d889ad8a2999df48da55d90ef26176fdecaf2e24e63c0a2f92`）
- 功能与使用说明：[`../../doc/zf-batt-num/README.md`](../../doc/zf-batt-num/README.md)
- 上机步骤：[`../../doc/zf-batt-num/RUNBOOK.md`](../../doc/zf-batt-num/RUNBOOK.md)
- 移植/设计报告（证据链/风险）：[`../../doc/zf-batt-num/01-port-report.md`](../../doc/zf-batt-num/01-port-report.md)

## 目录

```
source/zf-batt-num/
  README.md
  PROGRESS.md
  src/zf_bat_v4.c            # 单 EL1 native v4 源文件（入口 + RTOS 任务 + OSD 钩子 + 绘制 + UI + 设置）
  src/native_preferences.h   # 双记录设置文件格式（与旧版相同）
  src/status_text.h          # 状态/诊断文本格式化
  tools/build_v4.py          # 调 Fenestra v1.0 host/build_sdk_module.py（--native --id zf-batt-num --optimize z）
  evidence/module.json       # v1.0 构建器输出（id/file/hash/preflight/sources）
  evidence/qemu-verification.json  # QEMU 2027-01-01 改名重编版验证读回
  evidence/screenshots/      # 7 张 QEMU 截图（00 setup 菜单 … 06 Refresh 10s）
```

## 构建

需要：
- Fenestra v1.0 `v1.0.0-zf-c301` 源码树（tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e`）
- Python 3.11+、`clang` / `ld.lld`（用于 `host/build_sdk_module.py`）

在本目录执行：

```sh
python tools/build_v4.py \
  --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> \
  --output build/zf-batt-num
```

产出 `build/zf-batt-num/zf-batt-num.wlm`（应等于成品：11,492 B，SHA-256
`2dd1a7c42403c6d889ad8a2999df48da55d90ef26176fdecaf2e24e63c0a2f92`）与 `build/zf-batt-num/module.json`。
等效命令：`host/build_sdk_module.py src/zf_bat_v4.c --native --id zf-batt-num --target zf-c301 --required 0x3f0000 --optimize z --include-dir src --output-dir <out> --overwrite`。

## 验证证据

- `evidence/module.json`：构建器输出（`id=zf-batt-num`、`file=zf-batt-num.wlm`、11,492 B、`required=0x3f0000`、`entry_abi=2`、`resident`、源码哈希）。
- `evidence/qemu-verification.json`：2027-01-01 QEMU 5 轮运行读回（加载/任务/6 钩子/UI 列表 `zf-batt-num`/页面标题 `zf battery percent num`/Display 切换/Refresh 五档保存），PASS_QEMU。
- `evidence/screenshots/`：`00_setup_menu.png`、`01_fenestra_enable_on.png`、`02_wonderlantern_list.png`、`03_module_page.png`、`04_display_off.png`、`05_refresh_picker.png`、`06_refresh_10s.png`。
- QEMU 边界：battery-standin 百分比恒 0 且原厂电池图标不可见（`obj+0x28=0`，overlay `reason=6`），数字字形/VG 绘制未在 QEMU 执行；绘制代码沿用真机确认可用的 v1/v2 实现。

## 历史与许可

- **当前版本 zf-batt-num v2（2027-01-01）**：按用户要求将模块 id / 卡文件名 / 相机模块列表名称统一为 `zf-batt-num`，根页面标题改为 `zf battery percent num`；逻辑与用户 2027-01-01 真机实测通过的 v4 构建 `zf-batnum-v4.wlm`（SHA-256 `d21b6efc…65602f5`）相同，本包 QEMU 复核通过、未单独上机。
- 旧 `zf-battery-num`（v1 `show-bat-num-zf` 真机确认、v2 EL0+6960 B companion blob）已作废并由本插件替换；旧名产物不随本仓库分发。
- 插件启用/禁用需重启相机才生效；启用后可在 `Setup → WonderLantern → zf-batt-num`（页面标题 `zf battery percent num`）切换 Display 与 Refresh。
- 源码沿用仓库根 [`LICENSE`](../../LICENSE) 的 GPL-3.0-only 默认声明；构建时依赖的 Fenestra v1.0 SDK 不随本仓库分发，遵循其上游许可。
