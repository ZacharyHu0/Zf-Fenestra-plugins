# zf-focal-length — source / build / verify / evidence

Fenestra v1.0（Zf C3.01）native v4 插件 **zf-focal-length**（Live focal length + v2 定焦隐藏开关 + Pass-through/Active State）的源码与收据。
文档见 [doc/zf-focal-length/](../../doc/zf-focal-length/README.md)；成品见 [dist/zf-focal-length/](../../dist/zf-focal-length/zf-focal-length.wlm)。

## 目录

```
source/zf-focal-length/
  PROGRESS.md                       # 进度与上机状态
  src/v1.0/cave.S                   # 洞穴蹦床（A/B/C）+ 焦距/镜头类别 helper（AArch64，固定 VA 0x48300000）
  src/v1.0/zf_focal.c               # native v4 模块（绑定/映射/原子补丁/UI/偏好 v2；State Pass-through/Active）
  src/v1.0/focal_patch.h            # tools/gen_cave.py 生成的模板 + 3 站点表（模板 992 B）
  tools/analyze_upstream.py         # 上游 29-focal-length 记录解码（stock EG）
  tools/gen_cave.py                 # 汇编 cave.S → 模板 + 站点 B 编码（需 LLVM clang/ld.lld/llvm-objcopy/llvm-nm）
  tools/build.py                    # gen_cave + host/build_sdk_module.py（--native --optimize z）
  tools/verify.py                   # 离线校验（包/分支/原像/保护区间/无 BL/直读缓冲/State 文案/无 FP/无未定义符号/id 唯一）
  tools/qemu_run.py                 # QEMU（WSL）运行器：QMP 按键 + GDB 读内存/断点注入 + 截图（仓库副本用 ZF_WS 指定工作区）
  evidence/
    upstream_decode.json            # 上游 5 条记录解码（3 站点 + 904 B 洞穴 + 1760 B 数据块）
    build_receipt.json              # WLM 9,752 B sha256 c0152d5e…
    verify_receipt.json             # 37 项离线校验全 PASS
    qemu/qemu-verification.json     # v1 QEMU 运行摘要（对照/负结果/持久化）
    qemu/persist_card_receipt.json  # v1 偏好槽摘录
    qemu/hide-prime-verification.json  # v2 最终构建 QEMU 运行摘要（默认界面/选择器/开关/重启/变焦断点注入/负结果）
    qemu/persist_card_receipt_v2.json  # v2 偏好双槽记录摘录（seq1 flags1 / seq2 flags3）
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

工具内的默认路径沿用本地工作区布局（`plugin/zf-focal-length/...`）；在仓库副本中运行时把 `--fenestra-src`/`--stock-eg`/`--out` 指到你的路径，
并把环境变量 `ZF_WS` 设为工作区根（`tools/qemu_run.py`）。
模板 sha256 `a9fe9451561bc6a5c73a199add5a8b00139ba60526f4649f4d56153578fe3e98`；WLM 9,752 B sha256 `c0152d5e6bc2fef6d7b99b31209b0485ce99d64552d5232fd43fa7b5ff552b2e`（v2 最终构建，可重复构建字节一致）。

## 状态

- **v2（2027-01-02，当前最终构建 c0152d5e）**：离线 37/37 PASS + QEMU PASS（默认界面 State `Active (hide on prime)`、选择器直接 OK 不翻转、Hide 切 Off 显示 50mm、重启恢复 Off/On、变焦分支断点注入、pref v2 双槽持久化）；**真机待测**。
- **v1（2027-01-01）**：**已实测可用**（用户回报：变焦、定焦都可用；无触点镜头显示为设定的焦段）。细节见 PROGRESS.md。
