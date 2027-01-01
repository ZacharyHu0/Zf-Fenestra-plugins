# zf-face-priority 协作指南（DRAFT PR #3）

本 PR（https://github.com/ZacharyHu0/Zf-Fenestra-plugins/pull/3）的目的是让社区一起把 **zf-face-priority**（Nikon Zf C3.01 / Fenestra v1.0 人脸优先插件，Registered VIP 对焦优先）从「离线验证的 v2.15 草案」推进到「真机验证、可合并 main」。

**当前状态：DRAFT PR；仅离线验证（构建/宿主测试/AArch64 编译/核心 UI 回放/反汇编/地址扫描）；未刷写、未上机、未连接相机。** 请不要把本分支合并到 main；也不要把离线结果写成真机行为。

- 分支：`pr/zf-face-priority-v2.15-draft`（PR #3 的 head；main 未改）
- 成品：`dist/zf-face-priority/faceprio.wlm`（127,660 B，SHA-256 `58661ffd3502bed456cc287f8adac89b3cd3d7d05d5f174e46f94a44e8cdc42f`）
- 使用文档：[README.md](README.md) · 上机/回填：[RUNBOOK.md](RUNBOOK.md) · 技术报告：[01-port-report.md](01-port-report.md)
- 源码/构建/证据：[`../../source/zf-face-priority/README.md`](../../source/zf-face-priority/README.md)

## 1. 快速开始：获取、构建与测试

```bash
# 获取 PR 分支（main 尚未包含本插件）
git clone https://github.com/ZacharyHu0/Zf-Fenestra-plugins.git
cd Zf-Fenestra-plugins
git fetch origin pr/zf-face-priority-v2.15-draft
git checkout pr/zf-face-priority-v2.15-draft

# 构建（输出 faceprio.wlm + module.json + build_receipt.json）
python source/zf-face-priority/tools/build_plugin.py \
  --fenestra-src <Fenestra v1.0.0-zf-c301 checkout> \
  --output <build dir> --overwrite --version 2.15.0

# 宿主测试（应输出 checks=21784 tests=26 failed=0）
python source/zf-face-priority/tools/run_host_tests.py --output <host build dir>
```

**前置条件（构建）**

- Fenestra v1.0.0-zf-c301 源码 checkout（tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e`；仓库不包含 Fenestra SDK 源码，需要自行从 Fenestra 仓库取得）；构建脚本调用其中的 `host/build_sdk_module.py`。
- Python 3.11+（本地已知可用 3.12.13）；LLVM `clang` 与 `ld.lld` 在 PATH，或通过 `FENESTRA_CLANG` / `FENESTRA_LLD` 指定（本地已知可用 clang 19.1.1）；Windows 下可在 Git Bash 或 WSL 运行，Linux/macOS 同理。
- 期望产物：`faceprio.wlm` **127,660 B**，SHA-256 `58661ffd3502bed456cc287f8adac89b3cd3d7d05d5f174e46f94a44e8cdc42f`；image 613,132 B / 4 段 / 67 重定位 / stderr 空。
- 若哈希不同：先确认文本行尾（仓库 `.gitattributes` 要求 LF）、clang/lld 版本与 `--version 2.15.0`，并把 OS/工具链版本、命令与 receipt 附在 issue/PR 评论里；不要把不同哈希的同名 WLM 当已验证成品提交。

**AArch64 语法/告警检查（11 文件，应为 0 warnings）**：在仓库根目录执行（Windows 可用 Git Bash 或 WSL）：

```bash
INC="-I source/zf-face-priority/src -I source/zf-face-priority/src/compat \
 -I source/zf-face-priority/src/z8core/face-priority \
 -I source/zf-face-priority/src/z8core/face-priority/include \
 -I source/zf-face-priority/src/z8core/face-priority/ui \
 -I source/zf-face-priority/src/z8core/face-priority/reid_engine \
 -I source/zf-face-priority/src/z8core/face-priority/a1a \
 -I source/zf-face-priority/src/z8core/face-priority/bodynp \
 -I source/zf-face-priority/src/z8core/ai-af \
 -I source/zf-face-priority/src/z8core/ai-af/include \
 -I source/zf-face-priority/src/z8core/core-include \
 -I <Fenestra checkout>/include"
for f in zf_card_io.c zf_bridge.c zf_box.c zf_box_io.c zf_face_gallery.c zf_face_img.c \
         zf_face_engine.c zf_face_view.c zf_reid.c faceprio_core.c fenestra_native.c; do
  clang --target=aarch64-none-elf -std=c11 -O2 -Wall -Wextra -mgeneral-regs-only \
    -fsyntax-only $INC source/zf-face-priority/src/$f
done
```

**公开 LF 源码重建与已有证据**

- `source/zf-face-priority/src` 为 LF 归一化快照（80 文件）；从该快照重建的 `faceprio.wlm` 与 dist 逐字节一致，宿主测试同样 26 项 / 21,784 断言通过：见 `source/zf-face-priority/evidence/public-rebuild-check.json` 与 `source-hashes-lf.json`。
- 构建收据（从 LF 快照重建、路径归一化）：`source/zf-face-priority/evidence/build_receipt.json`；宿主/AArch64/反汇编/地址扫描/UI 回放结果在同一 `evidence/` 目录。
- 公开仓库**未包含** UI 核心回放 harness 源文件（只附运行结果 `ui-harness.txt`）；如果你修改 UI 布局/控件数量，请在 PR 里附上你自己的 Fenestra v1.0 核心回放或截图/日志，并重新导出证据。不要声称真机 UI 已验，除非确实上机测试。
- 本地原构建收据使用混合 CRLF/LF 源哈希；公开 `build_receipt.json` 对应 LF 快照，WLM 与 dist 同哈希。

## 2. 现在最需要哪些帮助（按优先级）

### P0 — 真机验证 v2.15（最关键）
- **需要**：Nikon Zf（C3.01）+ Fenestra v1.0.0-zf-c301 + exFAT 卡 + 已注册 1 张人脸（`FACEGAL2.BIN` 1/8 gallery OK）+ 卡上已有 `FACEMDL.BIN`（39,152 B；不在仓库）。**保持 Blue box = Off**。
- **做什么**：严格按 [RUNBOOK.md](RUNBOOK.md) 操作；先回归 View face；场景 1 VIP+别人、场景 2 VIP 不在多人、场景 3 VIP 单人；每个场景前 Mode→Off→Registered VIP 清零；每个场景结束后**不切 Mode** 连续抄三行（Firmware bridge / REID diag / INJ diag）并记录白框落点。
- **输出什么**：每个场景的三行原文 + 白框落点 + Sensitivity + Registered faces + 是否切 Mode 清零；异常时附 INJ diag r 值、w 后缀、是否掉插件、卡上文件；最好截图。Rollback 到 v2.14（`c08437f7…f86a`）或 v2.13（`273d8b99…32e1`）。
- **判定**：场景 1 白框到 VIP、`i>0 r0 k0`、bridge `w9`（或 w10）且 gid 在 SL → 成功；`i>0 r0` 但 w8 g- → SL 追加推断不成立；r5=仅 FaceInd；r6 k≠0=源 cmd 非 0；r2/r3/w12 分别查邮箱/DB、槽位/组、manual_yield。完整表见 RUNBOOK。

### P1 — 复核 cmd6 副作用与注入设计（静态/RE/真机辅助）
- **未补偿副作用 1**：`switch_cmd!=0` 时 stock 清零 `0x0A04A0F980` 起 0x288 B（16×0x28 历史表）；唯一读写路径 `FUN_410be918 → FUN_410bebfc/FUN_410beee8`（由 `FUN_410bac08` 在 msg 5/6/7 路径调用），同一次 `0x04150009` 回调不重填。**请复核/提出**：该表清空的实际影响；能否安全快照/恢复；或是否有不改 cmd 的注入点（如 copy 之后的 hook）。
- **未补偿副作用 2**：`FUN_40e21778` 消耗一次性标记 `DAT_a0397f1a0`；stock cmd0 在标记=1 时转 cmd4，注入 cmd6 时不转换。请确认该标记触发时机与是否会漏掉 AF point 帧，评估是否恢复/规避。
- **并发写源快照**：`0x0A03A0B5C8` 也由 `FUN_40e23730`（经 `FUN_40e25c20`）与 `FUN_40e21b60` 写入；请确认任务/中断上下文与竞态概率，评估是否需要在注入窗口加保护或改用更稳的注入点。现状：写序 gid→cmd、复读、恢复只在值匹配时执行、撕裂取消自己的 cmd=6。

### P1 — FaceInd-only 安全性（INJ diag r5）
- 目前目标组必须有活跃 HeadInd；仅 FaceInd 的 VIP 不注入（r5）。
- **需要**：复核 Zf 内联 cmd6 路径对 FaceInd-only 组是否安全（Z8 上 cmd6 对 FaceInd-only 触发 KLT zombie 的先例是否在 Zf 存在）；用静态分析或设计低风险真机小实验证明后再决定是否放开。

### P1 — 源 switch_cmd 分布与门控
- 目前仅当源快照 `switch_cmd==0`（AUTO_KEEP）才注入；正常取景时实际值未实测（INJ diag `k`）。
- **需要**：真机上按 RUNBOOK 回填 `k` 值；若出现 k≠0（1/7 等），分析命令语义并评估是否放宽允许集合（保留手动 2/3/6/9 不碰）。

### P2 — 误匹配治理（场景 2）与 v2.14 c0 异常
- **场景 2**：VIP 完全不在的多人场景仍出现 2/197 次匹配（Loose 阈值 40.0%）；v2.15 未改阈值/对齐/确认帧。需要基于 REID diag `c/x/f/b` 与多灵敏度数据设计抑制（阈值/确认帧/模板质量/对齐）。
- **c0 异常**：用户回填 `reid diag c0 x0 f0 b-`（测试后未切 Mode 读取），但源码中 `c/x/f/b` 与 `t/m` 同循环累加、同 reset 清零，`m=42` 要求 `attempts>0`。请帮助复核 UI 刷新/缓存/读取顺序，或在同一场景复现并回填三行原文。

### P2 — 其他
- View face 缩略图/8 槽注册稳定性回归；多人/性能（标量 A1A/L5 耗时）测量；Blue box 历史 fault 单独治理（本 PR 不碰蓝框，保持 Off）。
- `FACEMDL.BIN` / `FACEGAL2.BIN` 不在本仓库；若你知道可公开再分发的来源或复现步骤，请开 issue/PR（**不要**提交来源/许可不明的二进制或 Nikon 固件/密钥）。

## 3. 已知问题与残余风险（摘要，完整见 README）

1. **未上机**：cmd6 是否让 VIP 进入提交 SelectionList 并移动白框/对焦未验证；SL 追加为伪代码推断。
2. **未补偿 stock cmd!=0 副作用**：`0x0A04A0F980` 0x288 B 历史表每注入帧清零且同回调不重填；`DAT_a0397f1a0` 一次性标记被消耗但不产生 cmd0→cmd4；仅 prev-track 0x100 B 拷贝在 finish 补偿（`0x0A04A08830 → 0x0A04A0F778`）。
3. **FaceInd-only 跳过**（r5）；**源 cmd 分布未知**（k/r6）；**并发写源快照竞态**；**SL 入列为推断**。
4. **v2.14 c0 与 t/m 矛盾未解释**；**Loose 场景 2 误匹配未治理**。
5. **Blue box 必须 Off**；**FACEMDL.BIN/FACEGAL2.BIN 未随仓库**；卡必须 **exFAT**（`faceprio.wlm` 12 字符，FAT32 ≤8 短名规则会跳过）。
6. 模型 `ARCINT8.BIN` / `L5NET.BIN` 来自 YCX81/expeed7-models，CC BY-NC-SA 4.0 + 摄影商用例外；再分发必须保留 `dist/zf-face-priority/model_source_license/{LICENSE,EXCEPTIONS.md,NOTICE.md}`。

## 4. 参与方式与 PR 规则

- **基分支**：PR #3 还是 draft，请从 `pr/zf-face-priority-v2.15-draft` 切分支（或 fork 后以它为 base）提交指向该分支的 draft PR/评论；不要直接改 main、不要抢先合并。等真机验证通过 + 维护者审阅后再合并。
- **一次只改一个变量**：每个 PR 聚焦一个改动；新实验/备选路线另开分支；不要 force-push 覆盖别人的提交。
- **目录与格式**：仓库按 `dist/<plugin>` / `doc/<plugin>` / `source/<plugin>` 组织；不要改其它插件目录。文本按 `.gitattributes` 使用 **LF**；提交前扫描并删除本机绝对路径、用户名、token/密钥；不要提交 `tmp/`、`build/`、`*.o`、`*.elf` 或本地缓存。
- **产物与哈希**：若更新 `dist/zf-face-priority/faceprio.wlm`，同步更新 `VERSION.txt` 与 `SHA256SUMS.txt`（按仓库 LF blob 精确字节重算；格式 `<sha256> *<relative path>`），并在证据里记录 WLM 大小/SHA-256、构建环境与命令。不要提交未验证的构建到 dist 当作成品。
- **安全边界**：本插件只是卡上 WLM，不刷固件、不写 NOR/NVM；不要在未授权时连接/自动化操作相机；真机测试自行备份并准备回滚（v2.14/v2.13）；Blue box 保持 Off；若异常（掉插件/花屏/对焦异常）立即回滚并回报，不要反复重试。
- **证据与口径**：事实/推断/未知分开；给出报告或收据、日期、SHA-256；宿主/静态/QEMU 结果不能直接写成真机行为；引用用户回报时注明“用户回报”。真机结果请按 RUNBOOK 的三行原文 + 白框落点格式贴出。
- **许可**：插件源码与 vendored 上游代码 GPL-3.0-only；模型按 CC BY-NC-SA 4.0 + 摄影商用例外，保留通知；不要加入 Nikon 固件、密钥或受保护归档。

## 5. 反馈/PR 模板

真机测试（评论/issue）：

```text
版本/哈希：v2.15 / 127660 B / 58661ffd...
相机/环境：Zf C3.01 + Fenestra v1.0.0-zf-c301；卡 exFAT；Blue box Off；Sensitivity=...；Registered faces=...
步骤：Mode Off→Registered VIP 清零；场景=...
Firmware bridge：...
REID diag：...
INJ diag：...
白框落点：VIP / 别人 / 不确定
异常/回滚：...
```

代码/文档 PR：说明改了什么、为什么、影响哪个文件；给出构建命令/哈希、宿主测试输出（`checks=... tests=... failed=...`）、AArch64 检查、静态/真机证据和回滚方案；如未上机请在标题/正文标注 UNVERIFIED。
