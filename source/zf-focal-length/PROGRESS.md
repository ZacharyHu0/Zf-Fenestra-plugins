# zf-focal-length — PROGRESS

> 本文件是插件线「QHXWL/zf-mods 29-focal-length（Live focal length）→ Fenestra v1.0 Zf C3.01」的唯一进度入口。
> 分析与设计：[docs/01-port-analysis.md](docs/01-port-analysis.md)、[docs/02-design-and-verification.md](docs/02-design-and-verification.md)。

## 状态

**v1（2027-01-01）已实测可用**（用户 2027-01-01 真机回报：变焦、定焦镜头均可用，无触点（非 CPU）镜头显示为设定的焦段）；离线校验 + QEMU 端到端 PASS。
单文件 native v4 插件 `FENESTRA/zf-focal-length.wlm`（9,252 B，sha256 `c11b86bf…c93`），
在 `Setup → WonderLantern → zf-focal-length` 页提供 **Focal length display** 开关（默认 On）+ State/Diag 行；
3 个 4 B 代码站点经 `camera.nor.redirect/v1` 原子批改跳 `0x48300000` 的洞穴蹦床，在取景器变焦/焦距指示位置显示实时焦距。

## 当前迭代

- **版本**：v1（2027-01-01）
- **模块 id / 卡文件名 / 列表名**：`zf-focal-length` / `zf-focal-length.wlm` / `zf-focal-length`（15 字符 → **需 exFAT 卡**）
- **根页面标题**：`focal length display`；行：`Focal length display`(SWITCH) / `State` / `Diag` / `Back`
- **交付**：`deliverables/zf-focal-length-c301-v1-20270101/`（同名 zip `deliverables/zf-focal-length-c301-v1-20270101.zip`，10,629 B，sha256 `48c2244f6105f0588b226924916cc31ad035f331ed28d3ad1adf2e0a0fdda4dc`；testzip OK，4 成员）
- **产物**：`FENESTRA/zf-focal-length.wlm`，9,252 B，sha256 `c11b86bf6b68f92d6280cd1327035eab26c1063934dd009dcef1b7684bbd1c93`
- **源码 / 构建**：`src/v1.0/zf_focal.c`、`src/v1.0/cave.S`、`src/v1.0/focal_patch.h`（生成）；`tools/build.py`（`--native --id zf-focal-length --target zf-c301 --required 0x3f0000 --optimize z`）
- **目标**：Fenestra v1.0.0-zf-c301；Nikon Zf C3.01（identity `6891edd2…fe08`）
- **上游**：QHXWL/zf-mods `main`（记录 `scripts/library/features/29-focal-length.json`；文档 `docs/features/focal-length.md`）

## 已完成

| 能力 | 证据 |
| --- | --- |
| 上游 5 条记录解码（3 站点 + 904 B 洞穴 + 1760 B 数据块）+ stock 侧 Ghidra 语境 | `evidence/upstream_decode.json`、`docs/01-port-analysis.md` |
| 洞穴汇编（A/B/C 蹦床 + helper，直接寻址 State @0x48300800）+ 站点编码生成 | `src/v1.0/cave.S`、`tools/gen_cave.py`（模板 sha256 `072b4ea4…`） |
| native v4 模块（`core.memory`/`rtos.mappings`/`core.machine`/`core.translation`/`camera.nor.redirect`/`card.files` + FX_S_UI） | `src/v1.0/zf_focal.c`、`evidence/build_receipt.json`（9,252 B，entry_abi=2，resident） |
| 离线校验 30+ 项全 PASS（包校验、分支编码/可达、原像 sha、模板在包内、55 段保护区间无重叠、无未定义符号、无 FP/NEON、id 唯一） | `tools/verify.py`、`evidence/verify_receipt.json` |
| **QEMU 端到端**：模块加载→注册站点→洞穴映射→取景显示 **50mm**（对照无模块只显示 (hand) 图标无数字）；`--lens 85` → **85mm** | `evidence/qemu/qemu-verification.json`、`evidence/qemu/run-t5/`、`run-t6-lens85/`、`run-ctrl/` |
| **QEMU UI**：WonderLantern 列出 `zf-focal-length`；页面 `focal length display`（State: On 50.0mm st6）；开关切 Off → `enabled=0 last=0`、偏好写出、退出菜单取景恢复 stock 外观 | `evidence/qemu/run-t12ui/`（10 张 PNG + report） |
| **QEMU 持久化**：同一卡重启 → `enabled=0` 从 `ZF-FOCAL-PREF0.BIN` 读回；再切 On → `enabled=1 last=500`、写 `ZF-FOCAL-PREF1.BIN`(seq2)、取景恢复 50mm | `evidence/qemu/run-t14persist/`、`run-t15on/`、`persist_card_receipt.json` |
| 负结果留档：映射属性误用 RX → APPLV 写 State 触发 permission fault（`ESR 0x9600004F`）；修正为 RWX `0xE` | `evidence/qemu/run-t1..t4/serial.log`、`docs/02` §2.1 |
| **真机实测（用户 2027-01-01 回报）**：变焦镜头与定焦镜头均可显示焦距；无触点（非 CPU）镜头显示为相机里设定的焦段（helper 返回 -1 → stock 显示路径） | 本文件「上机状态」、`docs/02` §8 |
| 交付包（FENESTRA/ + VERSION.txt + README.txt + SHA256SUMS.txt + zip） | `deliverables/zf-focal-length-c301-v1-20270101/` |

## 未完成 / 边界

1. 真机已确认变焦/定焦显示与无触点镜头回退到设定焦段；以下细项**未在真机单独确认**：≥1000 mm 整毫米截断、Power Zoom 镜头优先、电影录制中隐藏 / clean DISP 页隐藏、正常关机后开关持久化（QEMU 已测，真机待用户后续确认）。
2. 真机 cache/TLB/页表与多核时序（QEMU 不能代表）。
3. 与 zf-mf-conf（VA 0x48200000）等模块共存的理论检查只到地址不重叠；同卡共存未跑 QEMU/真机。
4. 「Reset all settings 回 On」不成立：设置存于卡上偏好文件，Nikon 重置不触碰（与上游行为差异，已记账）。
5. 设置项位置与上游不同：上游把行注入原厂设定菜单「电池信息」上方；本插件按 Fenestra 惯例放 `Setup → WonderLantern → zf-focal-length` 页。
6. 未更新根 `AGENTS.md` 插件表（等用户确认后再加行）。

## 下一步

1. 插件已按用户授权推送到 GitHub `ZacharyHu0/Zf-Fenestra-plugins`（dist/doc/source 三目录 + 根 README）。
2. 后续如用户回报细项（≥1000 mm 截断、PZ、录像中隐藏、真机重启持久化），回填本文件与仓库文档。

## 上机状态

**已实测可用（DEVICE CONFIRMED，2027-01-01 用户回报）**：实测通过，变焦、定焦镜头都可用；无触点（非 CPU）镜头显示为设定的焦段。
本轮验证过程无相机连接、无 PTP、无刷写；构建/校验/QEMU 证据在 `evidence/`。
