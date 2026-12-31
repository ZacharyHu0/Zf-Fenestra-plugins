# zf-batt-num — PROGRESS

> 本文件是本插件线的总体进度入口；逐轮细节、截图与读回见 [`../../doc/zf-batt-num/01-port-report.md`](../../doc/zf-batt-num/01-port-report.md) 与 `evidence/`。

## 状态

**QEMU 复核通过，逻辑同真机实测 v4；改名后的新包未单独上机（DEVICE PENDING）**：
2027-01-01 用户真机确认 v4 构建（旧卡文件 `zf-batnum-v4.wlm`，SHA-256 `d21b6efc…65602f5`）逻辑可用；
随后按用户要求改模块 id / 卡文件名 / 模块列表名称为 `zf-batt-num`、设置页标题为 `zf battery percent num` 并重编
（新卡文件 `zf-batt-num.wlm`，SHA-256 `2dd1a7c4…0a2f92`），QEMU 复核 PASS，改名后的新字节未单独上机。

## 当前迭代

- 版本：**v2**（native v4 改名重编版，2027-01-01）
- 成品：`dist/zf-batt-num/zf-batt-num.wlm`（11,492 B，sha256 `2dd1a7c42403c6d889ad8a2999df48da55d90ef26176fdecaf2e24e63c0a2f92`）
- 模块 id / 卡内文件 / 相机模块列表名称：`zf-batt-num` / `FENESTRA/zf-batt-num.wlm` / `zf-batt-num`
- 设置页标题（根页面）：`zf battery percent num`
- 目标：Fenestra v1.0（tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e`）/ Nikon Zf C3.01（`zf-c301`，module identity `6891edd2…fe08`，`required=0x3f0000`，`entry_abi=2`，`optimize=z`）
- 已作废旧版（不随本仓库分发）：`zf-battery-num.wlm` v2（EL0+6960 B blob，19,532 B，sha256 `e5ea03cb…a904`）、`zf-batnum-v4.wlm` v1（11,492 B，sha256 `d21b6efc…65602f5`，用户 2027-01-01 真机实测通过）

## 已完成

| 能力 | 证据 |
|---|---|
| **native v4 重写**：单 EL1 模块，无 EL0 loader、无 6960 B blob；19,532 B → 11,492 B（−41.2%） | `evidence/module.json`、`doc/zf-batt-num/01-port-report.md` §2/§5 |
| **改名**：模块 id / 卡文件名 / 列表名称 `zf-batt-num`，根页面标题 `zf battery percent num` | `evidence/module.json`、`evidence/qemu-verification.json`、`evidence/screenshots/02_wonderlantern_list.png`、`03_module_page.png` |
| **QEMU PASS（改名重编版）**：加载/任务/6 钩子/5 控件 UI/列表显示 `zf-batt-num`/标题 `zf battery percent num`/Display 切换/Refresh 五档+保存/无错误 | `evidence/qemu-verification.json` + 7 张截图 |
| 包内字符串检查：含 `zf battery percent num` 1 次；旧名/旧标题 0 次 | `doc/zf-batt-num/01-port-report.md` §3 |
| 逻辑同用户实机确认的 v4 构建 | `doc/zf-batt-num/README.md`、`VERSION.txt`（`device_tested_logic`） |

## 未完成

1. **改名后的新包未单独上机**：QEMU 已复核列表名称、设置页标题与交互；真机需确认安装/启用重启、电量数字、Display/Refresh、重启恢复。
2. **QEMU 边界**：battery-standin 百分比恒 0 且电池图标不可见（overlay `reason=6`），数字绘制/VG 未在 QEMU 执行；绘制代码沿用真机确认可用的 v1/v2 实现。
3. 设置持久化长期写卡耐久/异常断电未验证；多插件并存影响未单独验证。

## 下一步

1. 按 `doc/zf-batt-num/RUNBOOK.md` 上机确认：从卡内移出旧 `zf-battery-num.wlm` / `zf-batnum-v4.wlm` / `show-bat-num-zf.wlm` / `battery-zf.wlm` → 放入 `zf-batt-num.wlm` → `Setup → Fenestra → Modules` 启用并重启 → `Setup → WonderLantern → zf-batt-num`（标题 `zf battery percent num`）检查 Display / Refresh / 状态 / 诊断 → 拍摄画面确认电池数字 → 重启确认 Refresh 恢复。
2. 复跑离线构建：`python tools/build_v4.py --fenestra-src <Fenestra v1.0 checkout> --output build/zf-batt-num`（产物应与 `dist/zf-batt-num/zf-batt-num.wlm` 逐字节一致）。

## 上机状态

- **zf-batt-num.wlm（本包，sha256 `2dd1a7c4…0a2f92`）**：**QEMU PASS，真机未测**（改名重编的新字节）。
- **zf-batnum-v4.wlm（改名前 v4，sha256 `d21b6efc…65602f5`）**：用户 **2027-01-01 真机实测通过**（逻辑与本包相同）。
- 本轮无相机连接、无 PTP、无刷写。
