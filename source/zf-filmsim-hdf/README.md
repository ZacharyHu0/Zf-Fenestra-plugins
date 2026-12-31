# zf-filmsim-hdf — 源码、构建与证据

把 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/filmsim-hdf`（commit `6cd9846e854aca7760653dfca06279d20bd9af1d`）核心功能适配为 Fenestra v1.0 Zf C3.01 原生 EL1 v4 插件。

- 成品：[`../../dist/zf-filmsim-hdf/zf-filmsim-hdf.wlm`](../../dist/zf-filmsim-hdf/zf-filmsim-hdf.wlm)（186,316 B，SHA-256 `bc7741ca41f60a07a7bdf8019a18038060e456ae04531ffbecc1684d876e070c`）
- 功能/使用说明：[`../../doc/zf-filmsim-hdf/README.md`](../../doc/zf-filmsim-hdf/README.md)；上机说明：[`../../doc/zf-filmsim-hdf/RUNBOOK.md`](../../doc/zf-filmsim-hdf/RUNBOOK.md)
- 状态：**2027-01-01 真机确认可用**（用户回报“实测没有问题”）；已知限制：拍后额外处理时间期间无法打开图库、快连拍可能漏处理部分图像（隔若干张才应用效果）。
- 进度与收据入口：[`PROGRESS.md`](PROGRESS.md)、[`evidence/`](evidence/)

## 目录

- `src/` — 插件源码；`src/z8core/`、`src/z8core_neon/` 为 Z8 核心；`src/fenestra_native.c` 为入口/UI/钩子/主图门与预览门快照缩放；`src/filmhdf_core.c/.h` 含 `filmhdf_resample_nv16`；`src/zf_hook_slots.h` 为 58 槽表。
- `tools/` — `build_plugin.py`、`host_test.c`（含 NV16 缩放/letterbox 测试）、`grain_ref_test.c`、`bench_host.c`。
- `evidence/` — 构建/验证/上机/问题收据（含 `hardware-test-v12-20270101.json`、`hardware-test-v11-20270101.json`、`hardware-test-v8-20270101.json`、`offline-verification.json` 等）。

## 构建

```
python tools/build_plugin.py --fenestra-src <Fenestra v1.0.0-zf-c301 源码> --output <输出目录>
```

固定上游：Fenestra tag `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`）；Z8 源提交见 `evidence/upstream-provenance.json`。

## 许可

- 移植的 Z8 核心源码为 GPL-3.0-only（见 `LICENSE-z8-extended-GPL-3.0.txt`）。
- 构建使用 Fenestra v1.0 公共 SDK 头文件与模块侧库，派生件许可遵循 Fenestra 仓库说明（PolyForm Noncommercial 1.0.0 与 EXCEPTIONS.md）。

## 源码哈希与换行

本仓库文本文件以 LF 保存；`evidence/build_receipt.json` 的 `source_hashes` 是构建时 CRLF 工作副本的 SHA-256，LF 规范化后的哈希见 `evidence/source-hashes-lf.json`。成品 `dist/zf-filmsim-hdf/zf-filmsim-hdf.wlm` 由该 CRLF 工作副本构建，其 SHA-256 记录在 `dist/zf-filmsim-hdf/VERSION.txt` 与 `SHA256SUMS.txt`。
