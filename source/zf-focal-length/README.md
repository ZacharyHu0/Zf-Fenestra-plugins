# zf-focal-length — source / build / verify / evidence

Fenestra v1.0（Zf C3.01）native v4 插件 **zf-focal-length**（Live focal length + Hide on prime lens + Pass-through/Active State）的源码与收据。
文档见 [doc/zf-focal-length/](../../doc/zf-focal-length/README.md)；成品见 [dist/zf-focal-length/](../../dist/zf-focal-length/zf-focal-length.wlm)。

## 状态

- **v3（2027-01-02，当前最终构建 1794deaa）— 已实测可用（DEVICE CONFIRMED）**：用户 2027-01-02 回报「实现了，成功」；离线 37/37 PASS + QEMU PASS；真机只读确认定焦 40mm lo=hi=400、变焦 lo=240/hi=1200（mode=2）。
- **v2（2027-01-02）**：真机失败（定焦仍显示、Diag L-），根因真机 lens mode=2 而 v2 字段仅 mode 1 有效；已由 v3 修复。
- **v1（2027-01-01）**：**已实测可用**（用户回报：变焦、定焦都可用；无触点镜头显示设定焦段）。

## 目录

```
source/zf-focal-length/
  PROGRESS.md                       # 进度与上机状态
  src/v1.0/cave.S                   # 洞穴蹦床（A/B/C）+ 焦距/镜头类别 helper（AArch64，VA 0x48300000）
  src/v1.0/zf_focal.c               # native v4 模块（绑定/映射/原子补丁/UI/偏好 v2；State Pass-through/Active）
  src/v1.0/focal_patch.h            # tools/gen_cave.py 生成（模板 976 B + 3 站点表）
  tools/analyze_upstream.py         # 上游解码
  tools/gen_cave.py                 # 汇编 cave.S → 模板 + 站点 B 编码
  tools/build.py                    # gen_cave + host/build_sdk_module.py（--native --optimize z）
  tools/verify.py                   # 离线校验（37 项：包/分支/原像/保护区间/无 BL/焦段全局常量/State 文案/无 FP/无未定义符号/id 唯一）
  tools/qemu_run.py                 # QEMU（WSL）运行器：QMP 按键 + GDB 读内存/断点注入 + 截图（仓库副本用 ZF_WS 指定工作区）
  evidence/
    upstream_decode.json            # 上游 5 条记录解码
    build_receipt.json              # WLM 9,736 B sha256 1794deaa…
    verify_receipt.json             # 37 项离线校验全 PASS
    qemu/v3-verification.json       # v3 最终构建 QEMU 回归摘要（默认/切 Off/重启/变焦注入/Pass-through + 真机只读确认）
    qemu/hide-prime-verification.json  # v2 QEMU 摘要（历史）
    qemu/qemu-verification.json     # v1 QEMU 摘要（历史）
    qemu/persist_card_receipt*.json # 偏好槽记录摘录
    device/live-lens-probe-20270102.json           # 真机只读：mode=2、buffer4 全 0、focal/range 全局 400/400
    device/live-lens-probe2-20270102.json          # 真机只读：flag0/flag4、镜头记录头、mode2 缓冲区
    device/live-focal-range-globals-20270102.json  # 真机只读：定焦 40mm lo=hi=400
    device/live-focal-range-globals-zoom-20270102.json # 真机只读：变焦 lo=240 hi=1200
    permission-fault-serial-excerpt.txt  # 历史负结果（RX 映射 permission fault）
```

## 构建与校验（离线）

需要：Python 3、LLVM（`clang`/`ld.lld`/`llvm-objcopy`/`llvm-nm`）、Fenestra v1.0 源码树（`--fenestra-src`）与 stock EG（`--stock-eg`，sha256 `6891edd2…fe08`）。

```sh
python plugin/zf-focal-length/tools/build.py --receipt plugin/zf-focal-length/evidence/build_receipt.json
python plugin/zf-focal-length/tools/verify.py --out plugin/zf-focal-length/evidence/verify_receipt.json
python plugin/zf-focal-length/tools/analyze_upstream.py
```

模板 sha256 `ed5c376a2041d77d69192f5ffba7f7e7d549231d8e7df72f2b4fee4b684bffb1`；WLM 9,736 B sha256 `1794deaac7b0bab3911e3b178d56cde3483d74841529633abdd10b10f475cb0a`（v3，可重复构建字节一致）。
仓库副本运行时请设置环境变量 `ZF_WS` 指向工作区根（`tools/qemu_run.py`）。
