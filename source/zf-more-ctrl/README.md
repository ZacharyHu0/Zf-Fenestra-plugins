# zf-more-ctrl — source / build / verify / evidence

Fenestra v1.0（Zf C3.01）native v4 插件 **zf-more-ctrl** 的三合一 WLM 协作基线——当前为 entry 快照诊断构建（diag1，2027-01-01）源码与收据。
文档见 [`doc/zf-more-ctrl/`](../../doc/zf-more-ctrl/README.md)；协作目标与任务见 [`doc/zf-more-ctrl/COLLABORATION.md`](../../doc/zf-more-ctrl/COLLABORATION.md)；成品见 [`dist/zf-more-ctrl/zf-more-ctrl.wlm`](../../dist/zf-more-ctrl/zf-more-ctrl.wlm)。

> **状态：DIAGNOSTIC DRAFT / 三合一 WLM 协作中 — 真机问题未解决，本构建只在 QEMU 验证页面。** 详见 doc 的已知问题；不要在日常使用。

## 目录

```
source/zf-more-ctrl/
  README.md
  PROGRESS.md
  src/fenestra_native.c              # native v4 模块（含 entry 快照诊断行；应用逻辑基于 v5-minus-42）
  src/generated/patch_table.h        # 303 条 / 33,814 B 补丁表（orig + patch 字节）
  tools/gen_module_header.py         # 由 records JSON 生成 src/generated/patch_table.h（LF）
  tools/build.py                     # 调用 Fenestra v1.0 host/build_sdk_module.py 构建
  tools/verify.py                    # 离线包/ELF/补丁表逐字节校验脚本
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

复现前提（重要）：
- 仓库**不包含** Fenestra 源码；`--fenestra-src` 必须指向 Fenestra v1.0 源码树 tag `v1.0.0-zf-c301`、commit `be60ed0cbd80f2053021be73543f084c648e437e`。
- 仓库**不包含** QEMU 可执行文件、EG/固件镜像、虚拟卡构建脚本或菜单驱动脚本；只保存了一次 QEMU 结果收据与截图，不能一键复跑 QEMU。
- 构建与校验实测结果记录在 `evidence/build_receipt.json`、`evidence/verify_receipt.json`；若在其他主机/工具链重建导致 WLM SHA-256 变化，请一并附上收据与工具链版本。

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

## 修改补丁记录（协作拆分/恢复功能时）

1. 编辑 `evidence/records_minus42_full.json`（建议先另存新 JSON 做单变量拆分，保留原始 303 条基线）。每条记录字段：`va`、`len`、`tag`、`note`、`orig`、`patched`；记录必须按 `va` 升序且不重叠。
2. 运行生成器重新生成 `src/generated/patch_table.h`（`--records` / `--output` 可指定其它路径；输出为 LF）：

    ```sh
    python source/zf-more-ctrl/tools/gen_module_header.py
    ```

3. 按上面的 build/verify 命令重新构建并校验。`verify.py` 会**逐字节**比较 ELF 中 `zfmc_orig` / `zfmc_patch` 与记录 JSON 的 `orig` / `patched`，并逐项比较 `zfmc_records`（va/len/偏移/flags）；记录与产物不一致会 FAIL。

当前 `tools/gen_module_header.py` 从 `evidence/records_minus42_full.json` 生成 303 条 / 33,814 B 的 `src/generated/patch_table.h`（已随本分支提交）。

## 证据与边界

- 本目录只包含插件源码、303 条补丁表与必要收据；**不包含完整 Nikon 固件、密钥或受保护归档**。补丁表本身是 patch 所需的 orig/patch 字节片段。
- QEMU 证据只对应一次 exFAT 卡/QEMU 运行（页面截图在 `doc/zf-more-ctrl/images/`）；不能代表真机关机/恢复行为。
- 已知问题（A/B 交替、B 态预览卡死/约 10 s 自动关快门、`ok 1` 计数 bug、Shutter Shield 运行时已移除、QWERTY/Delete 本构建未重验）见 `doc/zf-more-ctrl/README.md` 与 `01-port-report.md`。
- 许可：与根目录一致 GPL-3.0-only；上游功能来源见 `doc/zf-more-ctrl/01-port-report.md`。
