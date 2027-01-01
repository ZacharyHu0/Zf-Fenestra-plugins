# zf-face-priority — 源码、构建与证据

把 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/face-priority`（main commit `6cd9846e854aca7760653dfca06279d20bd9af1d`，GPL-3.0-only）适配为 Fenestra v1.0 Zf C3.01 原生常驻插件（v2.16，DRAFT PR）。

- 成品：`../../dist/zf-face-priority/faceprio.wlm`（128,024 B，SHA-256 `9a123e3b7c7f5951dfc89780aad6f1ef2e1f806b40fcfe95b463561dc6ca8b5e`）
- 使用说明：`../../doc/zf-face-priority/README.md`；上机步骤：`../../doc/zf-face-priority/RUNBOOK.md`；报告：`../../doc/zf-face-priority/01-port-report.md`
- 状态：**DRAFT PR — v2.16 仅离线验证（构建、宿主测试、AArch64 编译、核心+模块 UI 回放、反汇编/地址扫描）；v2.16 未刷写、未上机。v2.15 已获用户真机四阶段反馈（用户回报 + 照片，非代理测量），但不等于 v2.16 已验证。**
- 已知问题与残余风险见 `../../doc/zf-face-priority/README.md` 与 `../../doc/zf-face-priority/01-port-report.md`；摘要：v2.16 新增文本缓冲修复与 INJ diag x/h/s；P2 白框到 VIP + i314 但缺新鲜帧 w9/w10（不是每次 cmd6 必中证明）；P3 VIP 不在仍 6/28 误匹配（b56.7%）；未补偿 stock cmd!=0 副作用（`0x0A04A0F980` 0x288 B 历史表清零、`DAT_a0397f1a0` 一次性标记消耗）；FaceInd-only 跳过（r5/h）；源 cmd 分布未知（k/x/s）；并发写源快照竞态；v2.14 `c0 x0 f0 b-` 矛盾未解释；Blue box 保持 Off。
- 进度入口：[`PROGRESS.md`](PROGRESS.md)；公开证据：[`evidence/`](evidence/)
- 协作指南：[`../../doc/zf-face-priority/CONTRIBUTING.md`](../../doc/zf-face-priority/CONTRIBUTING.md)（构建环境、需要的帮助清单、PR/证据规则）

## 目录

- `src/`（80 文件）：插件自有源码（`fenestra_native.c`、`zf_bridge.c/.h`、`zf_face_engine.c/.h`、`zf_reid.c/.h`、`zf_face_gallery.c/.h`、`zf_face_img.c/.h`、`zf_face_view.c/.h`、`zf_card_io.c/.h`、`zf_frame.c/.h`、`zf_frame_io.c/.h`、`zf_box.c/.h`、`zf_box_io.c/.h`、`faceprio_core.c/.h`、`faceprio_core_link.c`、`faceprio_port_config.h`、`compat/string.h`）与逐字节 vendored 的 z8-extended 标量/NEON/ABI 头文件（`src/z8core/`、`src/units/`）。本目录**不包含** Fenestra SDK 头文件，也不包含 Nikon 固件/密钥。
- `tools/`：`build_plugin.py`（构建 native v4 .wlm）、`run_host_tests.py`、`host_test.c`（v2.16 含 inj_cmd_mask/rej_head/rej_src_cmd 断言）、`host_neon_stubs.c`（宿主单测）。静态取证辅助脚本未随公开仓库提供（本地研究脚本仅用于生成静态结论，已在报告中列明）。
- `evidence/`（公开子集；文件内容中的占位如 `<Fenestra v1.0.0-zf-c301 checkout>` / `<build dir>` / `<public LF rebuild>` 为路径归一化）：
  - `build_receipt.json` — 从公开 LF 源码快照重建的收据（source_hashes 与 `source-hashes-lf.json` 一致；生产 WLM 与 dist 同哈希）；
  - `module.json`、`host-tests.txt`、`a64-compile.txt`、`ui-harness.txt`（核心 UI + 模块 `put_all_controls` + v2.15 对照）、`disasm.txt`、`address-scan.txt`；
  - `public-rebuild-check.json`、`source-hashes-lf.json`（含 80 src 文件与 4 tools 文件哈希）— 公开 LF 重建/逐字节一致验证；
  - `camera-test-20270101-v2.14.json` — v2.14 真机三场景/View face/REID diag 用户回报记录（非代理测量）；
  - `camera-test-20270101-v2.15.json` — v2.15 真机四阶段 P1–P4 用户回报 + 照片记录（非代理测量；含 UI 文本 bug 观察、排除的旧图、口径说明）；
  - `verification.json` — 公开验证收据汇总（含未验证项与已知风险）。
  - 本地完整历史证据、早期版本交付目录、源码冻结副本、UI harness 源文件未随公开仓库提供。

## 构建与验证

前置：Python 3.11+、LLVM `clang` 与 `ld.lld` 在 PATH（或设置 `FENESTRA_CLANG` / `FENESTRA_LLD`）；Fenestra checkout 为 tag `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`）。

```bash
# 构建（输出 faceprio.wlm + module.json + build_receipt.json）
python source/zf-face-priority/tools/build_plugin.py --fenestra-src <Fenestra v1.0.0-zf-c301 checkout> --output <build dir> --overwrite --version 2.16.0

# 宿主测试（应输出 checks=21784 tests=26 failed=0）
python source/zf-face-priority/tools/run_host_tests.py --output <host build dir>
```

**已知可用构建环境（本地 v2.16 收据）**：Python 3.12.13；LLVM clang 19.1.1 / ld.lld；Fenestra v1.0.0-zf-c301（commit `be60ed0cbd80f2053021be73543f084c648e437e`）。Windows Git Bash / WSL / Linux 均可按上述命令运行；工具链或行尾不同可能产生不同哈希，请记录环境并在 issue/PR 里比对。  
**AArch64 告警检查**：对 `zf_card_io.c zf_bridge.c zf_box.c zf_box_io.c zf_face_gallery.c zf_face_img.c zf_face_engine.c zf_face_view.c zf_reid.c faceprio_core.c fenestra_native.c` 用 `clang --target=aarch64-none-elf -std=c11 -O2 -Wall -Wextra -mgeneral-regs-only -fsyntax-only`（include 目录见 `tools/build_plugin.py` 与 `CONTRIBUTING.md`）应为 0 warnings。  
**UI 回放 harness 源文件未随公开仓库提供**（只附结果 `evidence/ui-harness.txt`，含核心 16 控件 + 模块 `put_all_controls` 行文本 + v2.15 对照）；修改 UI 时请自行提供回放/截图/日志。  

**公开 LF 快照重建结果**：`src/` 文本已按仓库要求归一化为 LF；从该 LF 源码快照重建的 `faceprio.wlm` 与 `dist/zf-face-priority/faceprio.wlm` 逐字节一致（128,024 B，SHA-256 `9a123e3b7c7f5951dfc89780aad6f1ef2e1f806b40fcfe95b463561dc6ca8b5e`），ELF SHA-256 `fcef092821a207a89836f480ceb559de02901d8a477f782bcb524abe719125ae`；宿主测试从该 LF 快照运行同样 26 项/21,784 断言 0 失败。详见 [`evidence/public-rebuild-check.json`](evidence/public-rebuild-check.json)。

## 许可

- 插件自有源码与 vendored 上游文件均为 **GPL-3.0-only**；上游文本见 [`LICENSE-z8-extended-GPL-3.0.txt`](LICENSE-z8-extended-GPL-3.0.txt)。
- `dist/zf-face-priority/card_files/NIKON/FACEID/{ARCINT8.BIN,L5NET.BIN}` 来自 YCX81/expeed7-models，按 **CC BY-NC-SA 4.0 + 摄影商用例外** 分发；必须保留 `dist/zf-face-priority/model_source_license/{LICENSE,EXCEPTIONS.md,NOTICE.md}`。
- 构建使用 Fenestra v1.0 SDK 头文件/模块侧库，但**本仓库不包含 Fenestra SDK 源码**；本仓库不包含 Nikon 固件、密钥或受保护归档。
