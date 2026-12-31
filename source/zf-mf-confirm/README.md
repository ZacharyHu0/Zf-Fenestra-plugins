# zf-mf-confirm（源码）

`zf-mf-confirm` 是 Fenestra v1.0 Zf C3.01 的 EL0 service-ABI 插件（dummy / 非 CPU 镜头 MF 对焦确认检测）；本目录是它的源码、构建/验证脚本与证据。

- 成品插件：[`../../dist/zf-mf-confirm/mf-conf.wlm`](../../dist/zf-mf-confirm/mf-conf.wlm)
- 功能与使用说明：[`../../doc/zf-mf-confirm/README.md`](../../doc/zf-mf-confirm/README.md)
- 上机步骤：[`../../doc/zf-mf-confirm/RUNBOOK.md`](../../doc/zf-mf-confirm/RUNBOOK.md)
- 移植报告（证据链/风险/偏离）：[`../../doc/zf-mf-confirm/01-port-report.md`](../../doc/zf-mf-confirm/01-port-report.md)

## 目录

```
source/zf-mf-confirm/
  README.md
  PROGRESS.md
  src/v0x-baseline/        # 原 v0.x stocklike 模块源码快照（只读基线；module.c/native_sdk.c/native_sdk.h/native_policy.h/native_blob.h）
  src/v1.0/                # v1.0 构建源：module.c 与 v0.x 逐字节一致；native_sdk.c 增加 Phase A 有界重试；native_blob.h 原样沿用
  tools/build_mf_conf_v1.py   # 调用 Fenestra v1.0 host/build_sdk_module.py 构建 mf-conf.wlm
  tools/verify_v1_port.py     # v1.0 preflight + 原生 blob/hook/GUI profile 静态审计
  evidence/v1.0-port-20261231/ # 构建日志、module.json、独立校验、主机状态机测试源码与输出
```

## 构建

需要 Fenestra v1.0 `v1.0.0-zf-c301` 源码树（commit `be60ed0cbd80f2053021be73543f084c648e437e`，tarball SHA-256 `bcfa6491e97bae54a6e0d108a2a236c14204ecad7d7a06535cebf1516ca91e4b`）以及 `clang` / `ld.lld`。本仓库不内置上游源码 tarball（PolyForm-Noncommercial-1.0.0）；从 GitHub tag `v1.0.0-zf-c301` 取源码树即可。

```sh
python tools/build_mf_conf_v1.py \
  --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> \
  --output build/mf-conf-v1-20261231
```

产出 `build/mf-conf-v1-20261231/mf-conf.wlm`（应等于成品 `dist/zf-mf-confirm/mf-conf.wlm`：66,242 B，SHA-256 `b80ac4a977bea79781505d61e1f97ff39672895ed0249eb1d22e8c74962affed`）。

## 验证（离线）

```sh
# 1) 包独立校验 + 原生 blob / v1.0 hook / GUI profile 静态审计
python tools/verify_v1_port.py \
  --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> \
  --out evidence/v1.0-port-20261231/verify-v1-port.json
# 可选：若手头有 v0.x stocklike 的 native.bin，可加 --v0x-native-bin <native.bin> 做逐字节复核

# 2) 主机状态机测试（clang/gcc，c11；三个场景）
mkdir -p build
clang -std=c11 -Wall -Wextra \
  -I <Fenestra-1.0.0-zf-c301 checkout>/include -I src/v1.0 \
  evidence/v1.0-port-20261231/host-native-sdk-test.c src/v1.0/native_sdk.c \
  -o build/host_native_sdk_test
build/host_native_sdk_test                # 期望 RESULT PASS
build/host_native_sdk_test always-fail    # 期望 RESULT PASS_BOUNDED_FAIL
```

已有收据见 `evidence/v1.0-port-20261231/`；上游溯源与改动的依据见 [`../../doc/zf-mf-confirm/01-port-report.md`](../../doc/zf-mf-confirm/01-port-report.md)。

## 许可与边界

- 仓库根 `LICENSE` 为 GPL-3.0-only；本插件源码沿用仓库许可，另见 `doc/zf-mf-confirm/01-port-report.md` §4 关于 native companion blob 中逐字克隆原厂 EG 函数的说明。
- 未连接相机、未刷写、未在 v1.0 QEMU/Unicorn 中运行；`physical_qualified: false`。
