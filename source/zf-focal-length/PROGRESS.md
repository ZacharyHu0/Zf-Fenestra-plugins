# zf-focal-length — PROGRESS

> 本文件是插件线「QHXWL/zf-mods 29-focal-length（Live focal length）→ Fenestra v1.0 Zf C3.01」的唯一进度入口。
> 分析与设计：[docs/01-port-analysis.md](docs/01-port-analysis.md)、[docs/02-design-and-verification.md](docs/02-design-and-verification.md)（v2 见 §9）。

## 状态

**v2（2027-01-02）离线校验 + QEMU 通过，真机待测**（v1 基础显示已由用户 2027-01-01 真机确认）。
单文件 native v4 插件 `FENESTRA/zf-focal-length.wlm`（**9,952 B，sha256 `8c1c8b7e…34a`**），
页面 `focal length display` 提供 **Focal length display**（默认 On）与 **Hide on prime lens**（v2，定焦隐藏，默认 On）两个开关 + State/Diag 行；
定焦/变焦判定直接读原厂已解析 0x2870 镜头缓冲区（原厂字段 0x1fb/0x1fc 同源）；选择写在卡上双槽 pref（v2 flags），冷/热重启后恢复。

## 当前迭代

- **版本**：v2（2027-01-02）
- **模块 id / 卡文件名 / 列表名**：`zf-focal-length` / `zf-focal-length.wlm` / `zf-focal-length`（15 字符 → **需 exFAT 卡**）
- **根页面标题**：`focal length display`；行：`Focal length display`(SWITCH) / `Hide on prime lens`(SWITCH) / `State` / `Diag` / `Back`
- **交付**：`deliverables/zf-focal-length-c301-v2-20270102/`（同名 zip `deliverables/zf-focal-length-c301-v2-20270102.zip`）
- **产物**：`FENESTRA/zf-focal-length.wlm`，**9,952 B**，sha256 `8c1c8b7edd4123fdcdfbf207710e3fc3b3348108dc7d512db27071e4f132834a`；模板 992 B sha256 `a9fe9451561bc6a5c73a199add5a8b00139ba60526f4649f4d56153578fe3e98`
- **源码 / 构建**：`src/v1.0/zf_focal.c`、`src/v1.0/cave.S`、`src/v1.0/focal_patch.h`（生成）；`tools/build.py`（`--native --id zf-focal-length --target zf-c301 --required 0x3f0000 --optimize z`）
- **目标**：Fenestra v1.0.0-zf-c301；Nikon Zf C3.01（identity `6891edd2…fe08`）
- **上游**：QHXWL/zf-mods `main`（`scripts/library/features/29-focal-length.json`；`docs/features/focal-length.md`）

## 已完成

| 能力 | 证据 |
| --- | --- |
| v1 上游 5 条记录解码（3 站点 + 904 B 洞穴 + 1760 B 数据块）+ stock 侧 Ghidra 语境 | `evidence/upstream_decode.json`、`docs/01-port-analysis.md` |
| v1 洞穴汇编（A/B/C 蹦床 + helper，State @0x48300800）+ 站点编码生成 | `src/v1.0/cave.S`、`tools/gen_cave.py` |
| v1 native v4 模块（`core.memory`/`rtos.mappings`/`core.machine`/`core.translation`/`camera.nor.redirect`/`card.files` + FX_S_UI） | `src/v1.0/zf_focal.c`、`evidence/build_receipt.json` |
| v1 离线校验 33 项全 PASS；QEMU 端到端（50mm/85mm、开关 Off、持久化重启与再开启）；负结果（RX 属性 permission fault）留档 | `evidence/verify_receipt.json`、`evidence/qemu/qemu-verification.json`、`docs/02` §6 |
| **v1 真机实测（用户 2027-01-01）**：变焦/定焦均显示焦距；无触点镜头显示已设定焦段 | `docs/02` §8、v1 交付包 |
| v1 GitHub 发布：main `3d160d5b…`（dist/doc/source 三目录 + 根 README） | `tmp/Zf-Fenestra-plugins-filmsim-hdf-20270101` |
| **v2 定焦隐藏判定**：原厂依据（镜头名格式化 `FUN_4103b2b4` 用 0x1fb/0x1fc 比较 `%gmm`/`%g-%gmm`；getter 0x41067d10→409689ec 表项映射 buf4 +0x14/+0x15；mode [0xa04706b44]==1；buf4 基址 0xa047004b4+flag*0x104）；cave 改为纯全局直读、无 BL/无栈帧 | `docs/02` §9.2、`src/v1.0/cave.S`、`tools/verify.py`（`no_bl_in_cave`、`prime_class_direct_buffer`） |
| **v2 离线校验 36/36 PASS**（含 UI 新标签、直读常量、State 新偏移、无 BL、无 FP/未定义符号） | `evidence/verify_receipt.json`（9,952 B，`8c1c8b7e…`） |
| **v2 QEMU 验证**：默认定焦隐藏（class2/stage7/last0）；Hide 切 Off → pref0 seq1 flags1、State `On 50.0mm st6`、显示 50mm；重启恢复 hide_prime=0 仍显示；切回 On → pref1 seq2 flags3、隐藏；再重启恢复 hide_prime=1 仍隐藏；变焦分支经 GDB 断点注入 24/183 → class1/stage6/last500 显示 50mm | `evidence/qemu/hide-prime-verification.json`、`persist_card_receipt_v2.json`、`run-hp3-direct/`、`run-hp6-zoombp/`、`run-hp7-nav/`、`run-hp9-hideoff/`、`run-hp10-reboot-off/`、`run-hp11-hideon/`、`run-hp12-reboot-on/` |
| v2 负结果留档：QEMU nikon-zf 模型强制 zf_profile={true,50,100} 且 zf_lens_profile_reply 写 payload[20]=[24]=[25]=code(focal) → 0x2870 永远 80/80；周期轮询 <1s 写回解析缓冲，直接内存补丁（hp4 单槽/hp5 双槽）无效 | `run-hp4-zoompatch/`、`run-hp5-zoompatch/`、`docs/02` §9.4.1 |
| v2 交付包目录 + 同名 zip + 三节执行说明（文件/操作/回填） | `deliverables/zf-focal-length-c301-v2-20270102/`、`.zip` |
| **v2 GitHub 发布**：`ZacharyHu0/Zf-Fenestra-plugins` main `647ba04207cd24e57ef48aa140f2aec3049e4660`（dist/doc/source 更新 + 8 张新截图 + v2 证据摘要；远端 WLM 回读 9,952 B sha256 `8c1c8b7e…`） | `tmp/Zf-Fenestra-plugins-filmsim-hdf-20270101`、gh api 回读 |

## 未完成 / 边界

1. **v2 功能待真机确认**：定焦默认隐藏、Hide 开关 Off/On、冷/热重启记忆（QEMU 已测；真机 `card.files` 落盘与真实镜头 min/max 上报需实测）。
2. 变焦分支在 QEMU 只能靠 GDB 断点注入（模型强制 80/80）；真机变焦镜头仍须实测——若某变焦镜头 min==max 会被误判为定焦。
3. v1 已记录细项仍未单独真机确认：≥1000 mm 整毫米截断、Power Zoom 镜头优先、电影录制中隐藏 / clean DISP 页隐藏。
4. 真机 cache/TLB/页表与多核时序（QEMU 不能代表）；与 zf-mf-conf 等模块同卡共存未跑。
5. 「Reset all settings 回 On」不成立：设置存卡上 pref 文件，Nikon 重置不触碰。
6. 设置项位置与上游不同：按 Fenestra 惯例放 `Setup → WonderLantern → zf-focal-length` 页。
7. Diag 行加入镜头类别/min/max 后 UI 宽度不足显示省略号（仅诊断行外观）。
8. 未更新根 `AGENTS.md` 插件表（等用户确认）。

## 下一步

1. 用户真机测试 v2 交付包（`deliverables/zf-focal-length-c301-v2-20270102/`，按 README.txt 三节）：定焦默认隐藏、切 Off 显示、重启记忆、变焦照常显示；回填 State/Diag 文本与现象。
2. 真机回填后再更新插件状态、仓库 README 行的测试状态（v2 已推送 GitHub main `647ba04`）。

## 上机状态

- **v1**：**已实测可用（DEVICE CONFIRMED，2027-01-01 用户回报）**：实测通过，变焦、定焦镜头都可用；无触点（非 CPU）镜头显示为设定的焦段。
- **v2（当前）**：**真机待测**（离线 36/36 PASS + QEMU PASS；QEMU 变焦分支为断点注入代码验证）。本轮验证无相机连接、无 PTP、无刷写；证据在 `evidence/`。
