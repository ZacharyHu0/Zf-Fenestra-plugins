# zf-ai-af — 源码、构建与证据

把 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/ai-af`（commit `6cd9846e854aca7760653dfca06279d20bd9af1d`，GPL-3.0-only）中可移植的 AI AF Strategy 核心适配为 Fenestra v1.0 Zf C3.01 原生常驻插件（v13）。

- 成品：[`../../dist/zf-ai-af/zf-ai-af.wlm`](../../dist/zf-ai-af/zf-ai-af.wlm)（118,475 B，SHA-256 `38b0d36ac0be0f123085c0f9970a3d7de7559cd3bf7ab1fa7f2740e77bbde81f`）
- 功能与使用说明：[`../../doc/zf-ai-af/README.md`](../../doc/zf-ai-af/README.md)；上机步骤：[`../../doc/zf-ai-af/RUNBOOK.md`](../../doc/zf-ai-af/RUNBOOK.md)；技术报告：[`../../doc/zf-ai-af/01-port-report.md`](../../doc/zf-ai-af/01-port-report.md)
- 状态：**2027-01-01 用户真机确认 v13 无问题**（用户回报：“这个版本没有问题了”；未提供新的逐项读数或截图）；离线/宿主（541 断言）/离线扫描（13 项）/vendor（45 文件）/QEMU UI（保存-重启-失败路径）通过。
- v13 相对 v12：`L4 AF Writeback` 行改名 **`Sync AI AF to AF Box`**；开关改为持久化到独立 16 B `A:\FENESTRA\AIAF_L4.CFG`（magic `ZFL1` v1 + CRC32），启动在有效 AFOPT 后恢复，缺失/损坏/AFOPT 无效强制 Off；AFOPT 64 B 格式未变。
- 已知限制：L4 逐帧几何正确性、长时/其他场景稳定性未验证；L4 网格矩形未知（传 NULL 回退）；影子页单次 CAS 非严格 BBM；QEMU 非真机、其重启阶段为从写后卡镜像抽出文件重建干净卡（详见 `doc/zf-ai-af/01-port-report.md`）。
- 进度与收据入口：[`PROGRESS.md`](PROGRESS.md)、[`evidence/`](evidence/)

## 目录

- `src/`：
  - 插件自有：`fenestra_native.c`（入口/UI/任务环/设置）、`aiaf_core.c/.h`（配置 codec、预设/动作、AIAF_L4.CFG 16 B codec）、`zf_bridge.c/.h`（commit/B1/L4 桥接与诊断）、`zf_mmu_shadow.c`（Zf MMU 影子页安装）、`zf_commit_trampoline.S` / `zf_l4_trampoline.S`、`aiaf_compat.c`、`aiaf_core_link.c`、`aiaf_port_config.h`、`compat/string.h`。
  - `src/units/`：5 个保留的 portable scalar wrapper（SubjectPolicy v2、Hook B1/L4、CVT1、face geometry v2、IPU snapshot probe）。
  - `src/z8core/` 与 `src/core/include/`：45 个逐字节 vendored 的 z8-extended 文件（15 C 源 + 30 头文件）；v12+ 保留 provenance，其中 10 个放弃功能的 wrapper 不再编译。
  - 本目录**不包含 Fenestra SDK 头文件**；构建时由 `--fenestra-src` 提供。
- `tools/`：`build_plugin.py`（构建 native v4 .wlm）、`run_host_tests.py` + `host_test.c` + `host_neon_stubs.c`（宿主单测）、`verify_offline.py`（离线扫描）、`vendor_upstream.py`（vendor 校验）；`probe_zf_*.py`、`verify_zf_hook.py` 为静态取证辅助脚本，不参与构建/宿主测试。
- `evidence/`：公开证据子集（原始本地证据中被路径归一化或被删改的副本有显式标注）：
  - [`camera-test-20270101-v13.json`](evidence/camera-test-20270101-v13.json) — v13 用户真机确认原话与边界（用户回报非代理测量）；
  - [`camera-test-20270101-v12.json`](evidence/camera-test-20270101-v12.json) — 历史 v12 真机反馈；
  - [`build_receipt.json`](evidence/build_receipt.json) — 路径归一化公开副本（`public_copy` 标注原始本地收据 SHA-256；源码哈希按 LF 快照重算）；
  - [`module.json`](evidence/module.json)、[`offline-verification.json`](evidence/offline-verification.json)、[`host-tests.txt`](evidence/host-tests.txt)、[`reproducibility.json`](evidence/reproducibility.json)、[`vendor-check.txt`](evidence/vendor-check.txt)、[`source-hashes-lf.json`](evidence/source-hashes-lf.json)、[`public-rebuild-check.json`](evidence/public-rebuild-check.json)；
  - [`upstream-provenance.json`](evidence/upstream-provenance.json)、[`hook-localization.json`](evidence/hook-localization.json)、[`l4-layout-recheck-v11.json`](evidence/l4-layout-recheck-v11.json)；
  - [`qemu-ui-persistence.json`](evidence/qemu-ui-persistence.json)、[`qemu-v13-ui/README.md`](evidence/qemu-v13-ui/README.md) — QEMU UI 四阶段（p1 点击保存 On、p2 重启 On→点击 Off、p3 重启 Off、pfail 写失败）；说明其为 QEMU 仿真、p2/p3 为重建干净启动卡，不是同镜像原地重启或真机验证。
  - 画面截图在 [`doc/zf-ai-af/images/`](../../doc/zf-ai-af/images/)；证据文件中的 `tmp/...` 等相对路径指本地实验工作目录（如原收据/复现记录），不是本仓库路径；仓库未收录完整历史证据、QEMU 卡镜像或测试模块。

## 构建与验证

前置：Python 3.11+、LLVM `clang` 与 `ld.lld` 在 PATH（或设置 `FENESTRA_CLANG` / `FENESTRA_LLD`）；Fenestra checkout 为 tag `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`）。

```bash
# 构建（输出 zf-ai-af.wlm + module.json + build_receipt.json）
python tools/build_plugin.py --fenestra-src <Fenestra v1.0.0-zf-c301 checkout> --output <build dir> --overwrite

# 宿主测试（应输出 541 assertions, 0 failures）
python tools/run_host_tests.py --output <host build dir>

# 离线校验（应对 dist/zf-ai-af/zf-ai-af.wlm 通过 13 项检查）
python tools/verify_offline.py --fenestra-src <Fenestra checkout> --module-dir <build dir> --out offline-verification.json

# vendor 校验（需要 commit 6cd9846e... 的 z8-extended checkout）
python tools/vendor_upstream.py --z8-extended <z8-extended checkout> --check
```

**复现结果**：本仓库 `src/` 为 LF 归一化快照；出版时已从该 LF 快照重新构建，产物与 `dist/zf-ai-af/zf-ai-af.wlm` 逐字节一致，大小 118,475 B，SHA-256 `38b0d36ac0be0f123085c0f9970a3d7de7559cd3bf7ab1fa7f2740e77bbde81f`（[`evidence/public-rebuild-check.json`](evidence/public-rebuild-check.json)）。本地原始 `v13-build_receipt.json` 的源码哈希对应混合 CRLF/LF 工作副本，二者映射见 [`evidence/source-hashes-lf.json`](evidence/source-hashes-lf.json)。

## 许可

- 插件自有源码与 vendored 上游文件均为 **GPL-3.0-only**（源码文件头均有 SPDX 标识；vendored 上游文本见 [`LICENSE-z8-extended-GPL-3.0.txt`](LICENSE-z8-extended-GPL-3.0.txt)）。插件所移植的 z8-extended 代码仅适用于 GPL-3.0-only 条款。
- 构建使用 Fenestra v1.0 公共 SDK 头文件与模块侧库，但**不随本仓库分发**；Fenestra 本体遵循其仓库说明（PolyForm Noncommercial 1.0.0 与 EXCEPTIONS.md）。
- 本仓库不包含 Nikon 固件、密钥或受保护归档。
