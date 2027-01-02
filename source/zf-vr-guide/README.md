# zf-vr-guide — source / build / verify / evidence

Fenestra v1.0（Zf C3.01）native v4 插件 **zf-vr-guide**（Z6III 手持辅助 / 防抖优化原型移植；**未上机验证，DRAFT**）的源码与收据。
文档见 [`../../doc/zf-vr-guide/`](../../doc/zf-vr-guide/README.md)；成品见 [`../../dist/zf-vr-guide/zf-vr-guide.wlm`](../../dist/zf-vr-guide/zf-vr-guide.wlm)；进度见 [PROGRESS.md](PROGRESS.md)。

## 目录

```text
source/zf-vr-guide/
  PROGRESS.md
  src/
    fenestra_native.c        # UI/状态机/钩子/芯片请求/补丁会话/叠加层
    vrguide_core.c/.h        # 运动累积->圆点、scene 命令、芯片参数校验、记录序列化
    vrguide_gates.S          # 5 个 AArch64 gate（ENQ/SMP/BLANK/STOP/BEGIN）+ vrg_stock_stop
    vrguide_sha256.c/.h      # 内置 SHA-256
  tools/
    build_plugin.py          # Fenestra host/build_sdk_module.py 封装
    run_host_tests.py        # 编译并运行 host_test.c（30 断言）
    host_test.c
    verify_offline.py        # 离线包/符号/反汇编/地址常量检查（35 项）
  LICENSE / EXCEPTIONS.md / NOTICE / NOTICE.Fenestra   # 上游 CC-BY-NC-SA-4.0 + Fenestra 例外
  evidence/
    offline-verification.json    # 35 项静态校验 PASS（build 字段已改为仓库相对位置）
    host-test-output.txt         # 主机测试 30 项 ALL PASS
    build_receipt.json           # 构建收据（WLM 24,196 B sha256 6914d6de…）
    module.json                  # 模块清单（id zf-vr-guide / zf-c301 / entry_abi 2 / resident）
    qemu-summary.json            # QEMU 冒烟摘要（含物理快照 hex 与返回码判定）
    qemu-state-extract.json      # QEMU heap2m 快照中模块状态/补丁站点/UI 文本提取
```

## 构建与校验（离线）

需要：Python 3、C 编译工具链（主机测试）、LLVM 反汇编/符号工具（`llvm-objdump` / `llvm-nm` 或交叉工具链）、Fenestra v1.0 源码树（`--fenestra-src`，tag `v1.0.0-zf-c301` commit `be60ed0c`）。

```sh
python source/zf-vr-guide/tools/build_plugin.py --fenestra-src <Fenestra v1.0 source tree> --output <out-dir> --version 1.0.0 --overwrite
python source/zf-vr-guide/tools/run_host_tests.py --output <test-out-dir>
python source/zf-vr-guide/tools/verify_offline.py --build <out-dir> --out source/zf-vr-guide/evidence/offline-verification.json
```

WLM：24,196 B，SHA-256 `6914d6de2f51dbb5816d2163d426cd5357a613c7aa8a09c65fe8ffb6e1a91c3a`（与 `dist/zf-vr-guide/zf-vr-guide.wlm` 同字节）。

## 验证摘要

- 主机测试 30 项 ALL PASS；离线静态校验 35 项 PASS（无 FP/SIMD、无未定义符号、5 个 gate + 5 个处理函数符号、12 个关键地址常量）。
- QEMU 冒烟（最终构建，`GUIDE.CFG=1111`，90 s，rc=0）：模块加载；9 处原字匹配；9 span `camera.nor.redirect/v1` 提交成功由返回码路径判定（`g_msg` 为 -31 文本，只在 `apply_patch_set` 返回 0 后写入）；VR 请求因 QEMU 无 VR 任务返回 `-31` → 失败分支；`g_msg` 非 `Code restore failed...` 且 `g_nor_session=0` 证明 `RESTORE` 返回 OK；`g_cfg_on` 回 0。
- **QEMU 未验证**：钩子本体、芯片读写成功路径、回调成功码、scene 实际绘制、长曝光保屏、像素位移命令改写（QEMU 无 VR 任务/报告流）。物理快照 9 站点等于 stock 只证底层物理镜像未改写（XIP shadow page 限制）。
- 详见 [`../../doc/zf-vr-guide/01-port-report.md`](../../doc/zf-vr-guide/01-port-report.md) §3。

## 许可证

本插件沿用上游 Make-Z63-Great-Again/Z-Firmware-Analysis PR #12 / z6iii-handheld-guide 的 **CC-BY-NC-SA-4.0 + Fenestra 商业摄影例外**（见 `LICENSE`、`EXCEPTIONS.md`、`NOTICE`、`NOTICE.Fenestra`）；非尼康官方项目。
