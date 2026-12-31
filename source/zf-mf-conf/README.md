# zf-mf-conf（源码）

`zf-mf-conf` 是 Fenestra v1.0 Zf C3.01 的 EL0 service-ABI 插件（非 CPU 镜头 MF 对焦确认；v1.0 lite 实现：4 站点 `camera.nor.redirect/v1` + 自有映射 cave，无 54,416 B 克隆 companion）。

- 成品插件：[`../../dist/zf-mf-conf/zf-mf-conf.wlm`](../../dist/zf-mf-conf/zf-mf-conf.wlm)
- 功能与使用说明：[`../../doc/zf-mf-conf/README.md`](../../doc/zf-mf-conf/README.md)
- 上机步骤：[`../../doc/zf-mf-conf/RUNBOOK.md`](../../doc/zf-mf-conf/RUNBOOK.md)
- 重设计报告：[`../../doc/zf-mf-conf/01-port-report.md`](../../doc/zf-mf-conf/01-port-report.md)

## 目录

```
source/zf-mf-conf/
  README.md
  PROGRESS.md
  src/v1.0-lite/
    module.c                # EL0 UI 状态机（页面标题 MF confirm for non-CPU lens）
    native_sdk.c / .h       # core.memory 状态缓冲 + rtos.mappings 映射 cave + nor.redirect 4-site 批
    native_policy.h         # FmState (96 B)
    lite_patch.h            # 由 gen_lite_patch.py 生成（站点字/cave 模板/哈希）
    lite_config.h           # LITE_TRACE_ENABLED 0（生产不写卡）
    legacy_native_blocks.bin # 312 B 旧 helper(248)+threshold(64) 原块（sha256 2f82f7ef…）
  tools/
    gen_lite_patch.py       # 生成 lite_patch.h（需要 stock Zf C3.01 EG）
    build_mf_lite_v1.py     # 调 Fenestra v1.0 host/build_sdk_module.py 构建
    verify_mf_lite_v1.py    # 离线校验（29 项）
  evidence/
    lite-v1-20270101/       # 完整 lite QEMU/离线收据（早期命名）
    rename-20270101/        # 改名版构建/校验/QEMU 冒烟 + 用户真机反馈记录
```

## 构建与校验

需要 Fenestra v1.0 `v1.0.0-zf-c301` 源码树（commit `be60ed0cbd80f2053021be73543f084c648e437e`，tarball SHA-256 `bcfa6491e97bae54a6e0d108a2a236c14204ecad7d7a06535cebf1516ca91e4b`）、stock Zf C3.01 EG（`EGZF301.BIN`，application sha256 `6891edd2…`）以及 `clang` / `ld.lld`。本仓库不内置上游源码 tarball 或 Nikon 固件。

在 `source/zf-mf-conf/` 下：

```sh
python tools/build_mf_lite_v1.py \
  --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> \
  --firmware <EGZF301.BIN> \
  --output-dir build/zf-mf-conf-v1-20270101
# 产出 build/zf-mf-conf-v1-20270101/zf-mf-conf.wlm
# 应为 14,180 B，SHA-256 40753807e8118d83fb82688a2233f8825f3c6511dded1aff2cf9685758bef841

python tools/verify_mf_lite_v1.py \
  --wlm ../../dist/zf-mf-conf/zf-mf-conf.wlm \
  --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> \
  --firmware <EGZF301.BIN> \
  --old-native-dir <optional v0.x stocklike build dir with native.bin> \
  --out /tmp/verify-mf-conf.json
```

注意：`zf-mf-conf.wlm` 为 10 字符 stem，上卡需 **exFAT**（FAT32 长名会被 SFN 改写并跳过）。

## 许可

GPL-3.0-only（见仓库根 `LICENSE`）。
