# zf-focal-length — source / build / verify / evidence

Fenestra v1.0（Zf C3.01）native v4 插件 **zf-focal-length**（Live focal length）的源码与收据。
文档见 [`doc/zf-focal-length/`](../../doc/zf-focal-length/README.md)；成品见 [`dist/zf-focal-length/`](../../dist/zf-focal-length/zf-focal-length.wlm)。

## 目录

```
source/zf-focal-length/
  PROGRESS.md                       # 进度与上机状态
  src/v1.0/cave.S                   # 洞穴蹦床（A/B/C）+ 焦距 helper（AArch64，固定 VA 0x48300000）
  src/v1.0/zf_focal.c               # native v4 模块（绑定/映射/原子补丁/UI/偏好）
  src/v1.0/focal_patch.h            # tools/gen_cave.py 生成的模板 + 3 站点表
  tools/analyze_upstream.py         # 上游 29-focal-length 记录解码（stock EG）
  tools/gen_cave.py                 # 汇编 cave.S → 模板 + 站点 B 编码（需 LLVM clang/ld.lld/llvm-objcopy/llvm-nm）
  tools/build.py                    # gen_cave + host/build_sdk_module.py（--native --optimize z）
  tools/verify.py                   # 离线校验（包/分支/原像/保护区间/无 FP/无未定义符号/id 唯一）
  tools/qemu_run.py                 # QEMU（WSL）运行器：QMP 按键 + GDB 读内存 + 截图
  evidence/
    upstream_decode.json            # 上游 5 条记录解码（3 站点 + 904 B 洞穴 + 1760 B 数据块）
    build_receipt.json              # WLM 9,252 B sha256 c11b86bf…
    verify_receipt.json             # 33 项离线校验全 PASS
    qemu/qemu-verification.json     # 11 次 QEMU 运行摘要（含对照/负结果/持久化）
    qemu/persist_card_receipt.json  # 偏好槽（FLPF seq1 index0 / seq2 index1）摘录
    permission-fault-serial-excerpt.txt  # 负结果：RX 映射下 APPLV 写 State 的 permission fault
```

## 构建与校验（离线）

需要：Python 3、LLVM（`clang`/`ld.lld`/`llvm-objcopy`/`llvm-nm`，Windows 默认用 `C:/Program Files/LLVM/bin`）、
Fenestra v1.0 源码树（`--fenestra-src`，默认 `tmp/fp-src/fenestra-v1.0`）与 stock EG（`--stock-eg`，默认 `tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin`，sha256 `6891edd2…fe08`）。

```sh
python plugin/zf-focal-length/tools/build.py --receipt plugin/zf-focal-length/evidence/build_receipt.json
python plugin/zf-focal-length/tools/verify.py --out plugin/zf-focal-length/evidence/verify_receipt.json
python plugin/zf-focal-length/tools/analyze_upstream.py   # 上游解码收据
```

工具内的默认路径沿用本地工作区布局（`plugin/zf-focal-length/...`）；在仓库副本中运行时把 `--fenestra-src`/`--stock-eg`/`--out` 指到你的路径。
模板 sha256 `072b4ea4e1d9768f1881b16387e05936bc90e427b0a89c5cd2777e8f7e97da30`；WLM 9,252 B sha256 `c11b86bf6b68f92d6280cd1327035eab26c1063934dd009dcef1b7684bbd1c93`（可重复构建，字节一致）。

## 状态

**已实测可用**（用户 2027-01-01 回报：变焦、定焦都可用；无触点镜头显示为设定的焦段）。细节见 PROGRESS.md。
