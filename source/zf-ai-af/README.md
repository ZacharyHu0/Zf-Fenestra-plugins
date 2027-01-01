# zf-ai-af — 源码、构建与证据

把 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/ai-af`（commit `6cd9846e854aca7760653dfca06279d20bd9af1d`，GPL-3.0-only）中可移植的 AI AF Strategy 核心适配为 Fenestra v1.0 Zf C3.01 原生常驻插件（v12）。

- 成品：[`../../dist/zf-ai-af/zf-ai-af.wlm`](../../dist/zf-ai-af/zf-ai-af.wlm)（117,411 B，SHA-256 `4433a2707dd2e6fd2c5892d1cf0764612a890a6d86df12cb28e1dd2b3aab2165`）
- 功能与使用说明：[`../../doc/zf-ai-af/README.md`](../../doc/zf-ai-af/README.md)；上机步骤：[`../../doc/zf-ai-af/RUNBOOK.md`](../../doc/zf-ai-af/RUNBOOK.md)；技术报告：[`../../doc/zf-ai-af/01-port-report.md`](../../doc/zf-ai-af/01-port-report.md)
- 状态：**2027-01-01 用户真机回报确认**（L4 Off/On 路径、重启回 `Hooks OK SP+B1`、页面无 Wave2/Core2 两行、同场景稳定性明显提高）；离线/宿主/QEMU 通过。
- 已知限制：L4 逐帧几何正确性与长时/其他场景稳定性未验证；L4 网格矩形未知（传 NULL 回退）；影子页单次 CAS 非严格 BBM；稳定性提高为单场景定性观察。详见 `doc/zf-ai-af/README.md`。
- 进度与收据入口：[`PROGRESS.md`](PROGRESS.md)、[`evidence/`](evidence/)

## 目录

- `src/`：
  - 插件自有：`fenestra_native.c`（入口/UI/任务环/设置）、`aiaf_core.c/.h`（配置 codec 与预设/动作）、`zf_bridge.c/.h`（commit/B1/L4 桥接与诊断）、`zf_mmu_shadow.c`（Zf MMU 影子页安装）、`zf_commit_trampoline.S` / `zf_l4_trampoline.S`、`aiaf_compat.c`、`aiaf_core_link.c`、`aiaf_port_config.h`、`compat/string.h`。
  - `src/units/`：5 个保留的 portable scalar wrapper（SubjectPolicy v2、Hook B1/L4、CVT1、face geometry v2、IPU snapshot probe）。
  - `src/z8core/` 与 `src/core/include/`：45 个逐字节 vendored 的 z8-extended 文件（15 C 源 + 30 头文件）；v12 保留 provenance，其中 10 个放弃功能的 wrapper 不再编译。
  - 本目录**不包含 Fenestra SDK 头文件**；构建时由 `--fenestra-src` 提供。
- `tools/`：`build_plugin.py`（构建 native v4 .wlm）、`run_host_tests.py` + `host_test.c` + `host_neon_stubs.c`（宿主单测）、`verify_offline.py`（离线扫描）、`vendor_upstream.py`（vendor 校验）；`probe_zf_*.py`、`verify_zf_hook.py` 是静态取证辅助脚本，不参与构建/宿主测试。
- `evidence/`：公开证据子集（原始本地证据中被路径归一化或被删改的副本会显式标注），包括：
  - [`camera-test-20270101-v12.json`](evidence/camera-test-20270101-v12.json) — 2027-01-01 用户真机回报原始语句与观察；
  - [`build_receipt.json`](evidence/build_receipt.json) — 路径归一化公开副本（`public_copy` 标注原始本地收据 SHA-256；源码哈希按 LF 快照重算）；
  - [`module.json`](evidence/module.json)、[`offline-verification.json`](evidence/offline-verification.json)、[`host-tests.txt`](evidence/host-tests.txt)、[`reproducibility.json`](evidence/reproducibility.json)、[`wave2-core2-removal-receipt.json`](evidence/wave2-core2-removal-receipt.json)、[`vendor-check.txt`](evidence/vendor-check.txt)、[`source-hashes-lf.json`](evidence/source-hashes-lf.json)、[`public-rebuild-check.json`](evidence/public-rebuild-check.json)；
  - [`upstream-provenance.json`](evidence/upstream-provenance.json)、[`hook-localization.json`](evidence/hook-localization.json)、[`l4-layout-recheck-v11.json`](evidence/l4-layout-recheck-v11.json)；
  - `qemu-v12-prod-default-off/`、`qemu-v12-teston-l4/`（仅 `diag.json` 与 `README.md`，不含 QEMU 镜像/卡镜像/测试模块）。
  - 说明：证据文件来自本地实验记录，文本中的 `tmp/...` 等相对路径指当时本地工作目录，不是本仓库路径；仓库未收录完整历史证据与二进制 QEMU 快照。

## 构建与验证

前置：Python 3.11+、LLVM `clang` 与 `ld.lld` 在 PATH（或设置 `FENESTRA_CLANG` / `FENESTRA_LLD`）；Fenestra checkout 为 tag `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`）。

```bash
# 构建（输出 zf-ai-af.wlm + module.json + build_receipt.json）
python tools/build_plugin.py --fenestra-src <Fenestra v1.0.0-zf-c301 checkout> --output <build dir> --overwrite

# 宿主测试（应输出 518 assertions, 0 failures）
python tools/run_host_tests.py --output <host build dir>

# 离线校验（应对 dist/zf-ai-af/zf-ai-af.wlm 通过 13 项检查）
python tools/verify_offline.py --fenestra-src <Fenestra checkout> --module-dir <build dir> --out offline-verification.json

# vendor 校验（需要 commit 6cd9846e... 的 z8-extended checkout）
python tools/vendor_upstream.py --z8-extended <z8-extended checkout> --check
```

**复现结果**：本仓库 `src/` 为 LF 归一化快照；出版时已从该 LF 快照重新构建，产物与 `dist/zf-ai-af/zf-ai-af.wlm` 逐字节一致，大小 117,411 B，SHA-256 `4433a2707dd2e6fd2c5892d1cf0764612a890a6d86df12cb28e1dd2b3aab2165`（[`evidence/public-rebuild-check.json`](evidence/public-rebuild-check.json)）。本地原始 `v12-build_receipt.json` 的源码哈希对应混合 CRLF/LF 工作副本，二者映射见 [`evidence/source-hashes-lf.json`](evidence/source-hashes-lf.json)。

## 许可

- 插件自有源码与 vendored 上游文件均为 **GPL-3.0-only**（源码文件头均有 SPDX 标识；vendored 上游文本见 [`LICENSE-z8-extended-GPL-3.0.txt`](LICENSE-z8-extended-GPL-3.0.txt)）。插件所移植的 z8-extended 代码仅适用于 GPL-3.0-only 条款。
- 构建使用 Fenestra v1.0 公共 SDK 头文件与模块侧库，但**不随本仓库分发**；Fenestra 本体遵循其仓库说明（PolyForm Noncommercial 1.0.0 与 EXCEPTIONS.md）。
- 本仓库不包含 Nikon 固件、密钥或受保护归档。
