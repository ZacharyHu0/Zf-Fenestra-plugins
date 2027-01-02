# zf-focal-length — PROGRESS

> 本文件是插件线「QHXWL/zf-mods 29-focal-length（Live focal length）→ Fenestra v1.0 Zf C3.01」的唯一进度入口。
> 分析与设计：[docs/01-port-analysis.md](docs/01-port-analysis.md)、[docs/02-design-and-verification.md](docs/02-design-and-verification.md)（v2 见 §9，v3 真机修复与实测见 §10）。

## 状态

**v3（2027-01-02，最终构建 `1794deaa`）已实测可用（DEVICE CONFIRMED，用户 2027-01-02 回报「实现了，成功」）**；离线 37/37 PASS + QEMU PASS。
单文件 native v4 插件 `FENESTRA/zf-focal-length.wlm`（**9,736 B，sha256 `1794deaa…`**），
页面 `focal length display`：**Focal length display**、**Hide on prime lens**（默认 On）两开关 + State/Diag；
定焦/变焦判定读原厂焦段缓存全局 `0xa0297ba90` / `0xa0297ba94`（0.1 mm，与 mode 无关）。
GitHub 已推送 v3：内容提交 `f8b2f1e`（用户 2027-01-02 明确授权；记录提交见下）。

## 当前迭代

- **版本**：v3（2027-01-02），最终构建 `1794deaa` — **已实测可用**
- **模块 id / 卡文件名 / 列表名**：`zf-focal-length` / `zf-focal-length.wlm` / `zf-focal-length`（15 字符 → **需 exFAT 卡**）
- **根页面标题**：`focal length display`；行：`Focal length display`(SWITCH) / `Hide on prime lens`(SWITCH) / `State` / `Diag` / `Back`
- **交付**：`deliverables/zf-focal-length-c301-v3-20270102/`（同名 zip，12,130 B，sha256 `386b2b5b58fe21a711e68ce91c2178c1d0d5a08d09170ecdbc917f534720636d`）
- **产物**：`FENESTRA/zf-focal-length.wlm`，**9,736 B**，sha256 `1794deaac7b0bab3911e3b178d56cde3483d74841529633abdd10b10f475cb0a`；模板 976 B sha256 `ed5c376a2041d77d69192f5ffba7f7e7d549231d8e7df72f2b4fee4b684bffb1`
- **目标**：Fenestra v1.0.0-zf-c301；Nikon Zf C3.01（identity `6891edd2…fe08`）
- **上游**：QHXWL/zf-mods `main`（`29-focal-length`）

## 已完成

| 能力 | 证据 |
| --- | --- |
| v1：上游解码、洞穴汇编、native v4 模块、离线 33/33、QEMU 端到端、**真机实测可用（2027-01-01 用户回报：变焦/定焦可用，无触点显示设定焦段）** | `docs/02` §1–§8、v1 交付包 |
| v2：定焦隐藏开关（默认 On）+ State `Pass-through`/`Active`/`Active (hide on prime)` + Diag `Lp/Lz/L-` + 卡上双槽 pref v2；离线 37/37 + QEMU 通过 | `docs/02` §9、`deliverables/zf-focal-length-c301-v2-20270102/` |
| **v2 真机失败（2027-01-02 用户回报）**：两开关默认 On，接定焦仍显示焦距，Diag `A4 B59 C4 H63 X1 P2 L-`（lens_class=0 → 未隐藏） | 用户回报；根因见下行 |
| **真机只读诊断（Fenestra USB Debug，单会话只读，writes=0/native_calls=0）**：定焦 NIKKOR Z 40mm f/2：mode=2、`0xa0297ba90=400`、`0xa0297ba94=400`（40.0mm 相等）；换上变焦镜头：mode=2、`0xa0297ba90=240`（24.0mm）、`0xa0297ba94=1200`（120.0mm 不等） | `evidence/device/live-lens-probe-20270102.json`、`live-lens-probe2-20270102.json`、`live-focal-range-globals-20270102.json`、`live-focal-range-globals-zoom-20270102.json` |
| **根因**：v2 读字段 0x1fb/0x1fc（getter 表 tag=2，仅 mode==1 有效）；真机 Z 镜头 mode=2 时返回 0 → class 0。QEMU 合成镜头 mode=1 未暴露 | `docs/02` §10.1 |
| **v3 修复**：反汇编 `0x4103c3cc` 定位原厂焦段缓存全局 `0xa0297ba90` / `0xa0297ba94`（默认分支用 0x1fb/0x1fc；case 1 分支用 0x95/0x94 与 0x93/0x92——选择子 `[x29]` 与 mode 的直接关系未追溯属推断，但 case 1 字段均 tag=1/仅 mode!=1 有效，真机 mode=2 读值 40/0 与全局 400/400 吻合）；cave 改为直接读两个全局并比较（等值>0 定焦，不等变焦，取不到不隐藏） | `src/v1.0/cave.S`、`docs/02` §10.2、`tools/verify.py`（`prime_class_range_globals`） |
| **v3 离线校验 37/37 PASS** | `evidence/verify_receipt.json`（9,736 B，`1794deaa…`） |
| **v3 QEMU 验证**：`v3-default-off` 新卡默认 500/500、State `Active (hide on prime)`/P0 Lp、切 Off→`Active`/P1、取景 50mm；`v3-reboot-off-on` 重启恢复 Off→切回 On→隐藏；`v3-reboot-on-zoom` 重启保持 On + 断点注入 lo=240/hi=700 → class1 显示 50mm；`v3-pass-through` 主开关 Off → State `Pass-through`、取景原厂外观 | `evidence/qemu/v3-verification.json`、`run-v3-*/` |
| **v3 真机实测通过（DEVICE CONFIRMED，2027-01-02 用户回报「实现了，成功」）**：定焦默认隐藏、变焦显示、重启记忆均已确认 | 本文件「上机状态」、`docs/02` §10.4 |
| v3 交付包目录 + zip（12,130 B `386b2b5b…`）+ 三节执行说明 + 界面截图（`docs/images/` v3 全套：默认页/选择器/Hide Off/重启 Off-On/Pass-through/定焦隐藏/变焦注入/取景） | `deliverables/zf-focal-length-c301-v3-20270102/`、`.zip` |
| **v3 GitHub 发布**：main `f8b2f1e`（dist/doc/source 更新为 v3：WLM 9,736 B `1794deaa…`、doc §10 + v3 截图全套、device 只读证据、v3-verification；根 README 行/详情标「已实测可用」；远端 WLM 回读一致） | gh api 回读、`tmp/Zf-Fenestra-plugins-filmsim-hdf-20270101` |
| （历史）v1/v2 推送：v1 `3d160d5`；v2 期间 `647ba04`/`9898b7f`/`8c00d48`/`12cba63`/`81faaaf`/`bbafc2c` | `tmp/Zf-Fenestra-plugins-filmsim-hdf-20270101` |

## 未完成 / 边界

1. v1 遗留细项未真机单独确认：≥1000 mm 整毫米截断、Power Zoom 优先、录制中隐藏 / clean DISP 页隐藏。
2. QEMU 变焦分支为 GDB 断点注入 lo=240/hi=700（非原厂自然产生）；真机变焦已用只读读值确认 lo=240/hi=1200，并且 v3 真机实测通过。
3. 「Reset all settings 回 On」不成立；设置项位置在 WonderLantern 插件页（与上游不同）。
4. 未更新根 `AGENTS.md` 插件表。

## 下一步

1. 已交付并实测确认；后续用户回报细项或改动时再更新。
2. GitHub 已发布 v3：内容提交 `f8b2f1e`（2027-01-02 用户明确授权）；后续改动仍需用户单独允许才推送。

## 上机状态

- **v1**：**已实测可用（DEVICE CONFIRMED，2027-01-01 用户回报）**：变焦、定焦都可用；无触点镜头显示设定焦段。
- **v2**：**真机失败（2027-01-02 用户回报）**：定焦仍显示，Diag `L-`（class 0）→ 已定位 mode=2 根因并由 v3 修复。
- **v3（当前最终构建 1794deaa）**：**已实测可用（DEVICE CONFIRMED，2027-01-02 用户回报「实现了，成功」）**：定焦默认隐藏、变焦显示、重启记忆确认通过；离线 37/37 PASS + QEMU PASS。本轮联机检查仅用 Fenestra USB Debug 做只读内存读取（writes=0、native_calls=0，先查 job_status=idle，未改相机状态）。
