# zf-more-ctrl — source / build / verify / evidence

Fenestra v1.0（Zf C3.01）native v4 插件 **zf-more-ctrl** 的 entry 快照诊断构建（diag1，2027-01-01）源码与收据。
文档见 [`doc/zf-more-ctrl/`](../../doc/zf-more-ctrl/README.md)；成品见 [`dist/zf-more-ctrl/zf-more-ctrl.wlm`](../../dist/zf-more-ctrl/zf-more-ctrl.wlm)。

> **状态：DIAGNOSTIC DRAFT — 真机问题未解决，本构建只在 QEMU 验证页面。** 详见 doc 的已知问题；不要在日常使用。

## 目录

```
source/zf-more-ctrl/
  README.md
  PROGRESS.md
  src/fenestra_native.c              # native v4 模块（含 entry 快照诊断行；应用逻辑基于 v5-minus-42）
  src/generated/patch_table.h        # 303 条 / 33,814 B 补丁表（orig + patch 字节）
  tools/build.py                     # 调用 Fenestra v1.0 host/build_sdk_module.py 构建
  tools/verify.py                    # 离线包/ELF/补丁表校验脚本
  evidence/
    records_minus42_full.json        # 303 条记录完整 JSON
    minus42_diff.json                # 相对 v5 321 条移除的 18 条记录清单
    build_receipt.json               # 构建摘要（不含本机绝对路径）
    verify_receipt.json              # 离线校验收据
    qemu-entrydiag.json              # 本构建 QEMU 页面验证摘要
    usb-debug-a-state.json           # 真机 A 态只读收据
    usb-debug-b-state.json           # 真机 B 态只读收据
```

## 构建（离线）

需要：Python 3、LLVM（`llvm-readelf`/`llvm-nm`/`llvm-objdump`）、Fenestra v1.0 源码树（包含 `host/build_sdk_module.py`）。

```sh
python source/zf-more-ctrl/tools/build.py \
  --fenestra-src <path-to-fenestra-v1> \
  --output <output-dir> --overwrite
python source/zf-more-ctrl/tools/verify.py \
  --fenestra-src <path-to-fenestra-v1> \
  --module-dir <output-dir> \
  --records source/zf-more-ctrl/evidence/records_minus42_full.json \
  --out <output-dir>/verify_receipt.json
```

预期输出：`zf-more-ctrl.wlm` **85,016 B**，SHA-256 `82a47fd7701e5566e67ed4ed36f1ce8ebde85157f6b828087aafd5d95ee72ba3`；离线校验记录见 `evidence/verify_receipt.json`。

## 证据与边界

- 本目录只包含插件源码、303 条补丁表与必要收据；**不包含完整 Nikon 固件、密钥或受保护归档**。补丁表本身是 patch 所需的 orig/patch 字节片段。
- QEMU 证据只对应一次 exFAT 卡/QEMU 运行（页面截图在 `doc/zf-more-ctrl/images/`）；不能代表真机关机/恢复行为。
- 已知问题（A/B 交替、B 态预览卡死/约 10 s 自动关快门、`ok 1` 计数 bug、Shutter Shield 运行时已移除、QWERTY/Delete 本构建未重验）见 `doc/zf-more-ctrl/README.md` 与 `01-port-report.md`。
- 许可：与根目录一致 GPL-3.0-only；上游功能来源见 `doc/zf-more-ctrl/01-port-report.md`。
