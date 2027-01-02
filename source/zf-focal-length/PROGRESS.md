# zf-focal-length — PROGRESS

> 本文件是插件线「QHXWL/zf-mods 29-focal-length（Live focal length）→ Fenestra v1.0 Zf C3.01」的唯一进度入口。
> 分析与设计：[docs/01-port-analysis.md](docs/01-port-analysis.md)、[docs/02-design-and-verification.md](docs/02-design-and-verification.md)（v2 见 §9，界面截图见 §9.4.2 与 docs/images/）。

## 状态

**v2（2027-01-02，最终构建 `c0152d5e`）离线校验 37/37 + QEMU 通过，真机待测**（v1 基础显示已由用户 2027-01-01 真机确认）。
单文件 native v4 插件 `FENESTRA/zf-focal-length.wlm`（**9,752 B，sha256 `c0152d5e…`**），
页面 `focal length display` 提供 **Focal length display**（默认 On）与 **Hide on prime lens**（v2，定焦隐藏，默认 On）两个开关 + State/Diag 行；
State 显示 `Pass-through` / `Active` / `Active (hide on prime)`；定焦/变焦判定直接读原厂已解析 0x2870 镜头缓冲区（原厂字段 0x1fb/0x1fc 同源）；
选择写在卡上双槽 pref（v2 flags），冷/热重启后恢复；界面与取景截图已归档到 `docs/images/`。

## 当前迭代

- **版本**：v2（2027-01-02），最终构建 `c0152d5e`
- **模块 id / 卡文件名 / 列表名**：`zf-focal-length` / `zf-focal-length.wlm` / `zf-focal-length`（15 字符 → **需 exFAT 卡**）
- **根页面标题**：`focal length display`；行：`Focal length display`(SWITCH) / `Hide on prime lens`(SWITCH) / `State` / `Diag` / `Back`
- **交付**：`deliverables/zf-focal-length-c301-v2-20270102/`（同名 zip `deliverables/zf-focal-length-c301-v2-20270102.zip`，13,075 B，sha256 `79bc55491ba769f1424df204b42ff9856bf5c8c4da0f7afae3ecc00a2bc000cf`）
- **产物**：`FENESTRA/zf-focal-length.wlm`，**9,752 B**，sha256 `c0152d5e6bc2fef6d7b99b31209b0485ce99d64552d5232fd43fa7b5ff552b2e`；模板 992 B sha256 `a9fe9451561bc6a5c73a199add5a8b00139ba60526f4649f4d56153578fe3e98`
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
| **v2 界面文案（用户要求）**：State 显示 `Pass-through` / `Active` / `Active (hide on prime)`（完整 28 字符会被 UI 截断，故用 22 字符后缀）；Diag 末尾 `Lp/Lz/L-`（去掉超宽的 min/max，仍写 State 0x44/0x48）；界面/取景截图存 `docs/images/` 与 `docs/02` §9.4.2 | `src/v1.0/zf_focal.c`、`docs/images/`、`docs/02` §9.1/§9.4.2 |
| **v2 最终构建离线校验 37/37 PASS**（含 UI 新标签、State 文案、直读常量、State 新偏移、无 BL、无 FP/未定义符号） | `evidence/verify_receipt.json`（9,752 B，`c0152d5e…`） |
| **v2 最终构建 QEMU 验证**：hp16 新卡默认（State `Active (hide on prime)`、Diag P0 Lp、选择器打开高亮当前值 On、直接 OK 不翻转、up+OK 切 Off → State `Active`/P1、取景 50mm）；hp17 重启恢复 Off → 切回 On → 隐藏；hp18 重启保持 On（State `Active (hide on prime)`/P2、取景隐藏）+ GDB 断点注入 24/183 → class1/stage6/last500 显示 50mm；hp19 主开关 Focal length display 切 Off → 页面 State `Pass-through`/P1 Lp、Hide 仍 On、取景恢复原厂外观、pref0 flags=2（enabled=0, hide_prime=1） | `evidence/qemu/hide-prime-verification.json`、`persist_card_receipt_v2.json`、`run-hp16-final-default/`、`run-hp17-final-reboot-off/`、`run-hp18-final-reboot-on-zoom/`、`run-hp19-pass-through/` |
| v2 负结果留档：QEMU nikon-zf 模型强制 zf_profile={true,50,100} 且 zf_lens_profile_reply 写 payload[20]=[24]=[25]=code(focal) → 0x2870 永远 80/80；周期轮询 <1s 写回解析缓冲，直接内存补丁（hp4 单槽/hp5 双槽）无效 | `run-hp4-zoompatch/`、`run-hp5-zoompatch/`、`docs/02` §9.4.1 |
| v2 交付包目录 + 同名 zip + 三节执行说明（文件/操作/回填） | `deliverables/zf-focal-length-c301-v2-20270102/`、`.zip`（13,075 B sha256 `79bc5549…`） |
| v2 中间推送：main `647ba04`（v2 初版构建 8c1c8b7e）+ `9898b7f`（push 记录） | `tmp/Zf-Fenestra-plugins-filmsim-hdf-20270101` |
| **v2 最终发布**：main `8c00d48`（最终构建 `c0152d5e` 的 dist/doc/source 更新 + docs/images 最终界面截图 + State/Diag 文案；远端 WLM 回读 9,752 B sha256 `c0152d5e…`） | gh api 回读、`tmp/Zf-Fenestra-plugins-filmsim-hdf-20270101` |
| **v2 Pass-through 补测并发布**：main `81faaaf`（hp19 主开关切 Off → 页面 State `Pass-through` 截图入库；文档/证据同步） | gh api 回读、`run-hp19-pass-through/` |

## 未完成 / 边界

1. **v2 功能待真机确认**：定焦默认隐藏、Hide 开关 Off/On、State/Diag 文案、冷/热重启记忆（QEMU 已测整机重启循环；真机 `card.files` 落盘、冷/热重启与真实镜头 min/max 上报需实测）。
2. 变焦分支在 QEMU 只能靠 GDB 断点注入（模型强制 80/80）；真机变焦镜头仍须实测——若某变焦镜头 min==max 会被误判为定焦。
3. 直读缓冲区只在 QEMU 80/80 上与旧 getter 对照一致；不等值路径由断点注入验证 cave 分支（非原厂解析器自然产生）。
4. v1 已记录细项仍未单独真机确认：≥1000 mm 整毫米截断、Power Zoom 镜头优先、电影录制中隐藏 / clean DISP 页隐藏。
5. 真机 cache/TLB/页表与多核时序（QEMU 不能代表）；与 zf-mf-conf 等模块同卡共存未跑。
6. 「Reset all settings 回 On」不成立：设置存卡上 pref 文件，Nikon 重置不触碰。
7. 设置项位置与上游不同：按 Fenestra 惯例放 `Setup → WonderLantern → zf-focal-length` 页。
8. 未更新根 `AGENTS.md` 插件表（等用户确认）。

## 下一步

1. 用户真机测试 v2 最终交付包（`deliverables/zf-focal-length-c301-v2-20270102/`，按 README.txt 三节）：确认页面显示 `Active (hide on prime)`/两开关/Diag Lp；定焦默认隐藏、切 Off 显示、重启记忆、变焦照常显示；回填 State/Diag 截图与现象。
2. 真机回填后再更新插件状态与仓库 README 的测试状态（v2 最终已推 GitHub main `81faaaf`）。

## 上机状态

- **v1**：**已实测可用（DEVICE CONFIRMED，2027-01-01 用户回报）**：实测通过，变焦、定焦镜头都可用；无触点（非 CPU）镜头显示为设定的焦段。
- **v2（当前最终构建 c0152d5e）**：**真机待测**（离线 37/37 PASS + QEMU PASS；QEMU 变焦分支为断点注入代码验证）。本轮验证无相机连接、无 PTP、无刷写；证据在 `evidence/`。
