# zf-dx-fx（源码，v3）

> v1（2026-12-31）真机反馈无效：菜单/图标 FX 但预览仍 DX。v2（2027-01-02）增加有效区域 `0x1f24` 覆写与诊断，**v2 真机确认有效**；v3（2027-01-02）只修复 Status/Diagnostics 文本拼接 bug，机制同 v2。已知未修：Enable On + DX 镜头选 1:1 预览仍 FX 2:3。详见 `../../doc/zf-dx-fx/01-port-report.md` §7–§8。

`zf-dx-fx` 是 Fenestra v1.0 Zf C3.01 的 native v4 插件（FX Area with DX Lens）；本目录是它的源码、构建/验证脚本与证据。

- 成品插件：[`../../dist/zf-dx-fx/dxfx.wlm`](../../dist/zf-dx-fx/dxfx.wlm)
- 功能与使用说明：[`../../doc/zf-dx-fx/README.md`](../../doc/zf-dx-fx/README.md)
- 上机步骤：[`../../doc/zf-dx-fx/RUNBOOK.md`](../../doc/zf-dx-fx/RUNBOOK.md)
- 移植报告（证据链/风险/偏离）：[`../../doc/zf-dx-fx/01-port-report.md`](../../doc/zf-dx-fx/01-port-report.md)

## 目录

```
source/zf-dx-fx/
  README.md
  PROGRESS.md
  LICENSE-z8-extended-GPL-3.0.txt
  src/dxfx.c, src/dxfx_logic.h, src/dxfx_text.h
  tools/build_plugin.py, host_test.c, verify_package.py, verify_eg_evidence.py, verify_area_evidence.py, dump_guard_refs.py
  evidence/                # 构建收据、包校验、Zf EG 证据、主机单测日志
```

## 构建

需要 Fenestra v1.0 `v1.0.0-zf-c301` 源码树（commit `be60ed0cbd80f2053021be73543f084c648e437e`，tarball SHA-256 `bcfa6491…`）以及 `clang` / `ld.lld`：

```sh
python tools/build_plugin.py \
  --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> \
  --output build/dxfx
```

产出 `build/dxfx/dxfx.wlm`（应等于成品 `dist/zf-dx-fx/dxfx.wlm`：10,907 B，SHA-256 `302acfa8…3d87`）。

## 验证（离线）

```sh
# 1) 包独立校验（Fenestra host.module_header.validate_package）
python tools/verify_package.py \
  --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> \
  --wlm build/dxfx/dxfx.wlm \
  --module-json build/dxfx/module.json \
  --out evidence/package-verify-20261231.json

# 2) 主机纯逻辑单测 + 文本格式回归（gcc 13，ASan/UBSan）
gcc -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=address,undefined \
  -Isrc tools/host_test.c -o build/host_test && build/host_test

# 3) Zf C3.01 EG 证据校验（需要 Zf-C3.01-EG.analysis.elf 与 targets/zf-c301.json）
python tools/verify_eg_evidence.py --elf <Zf-C3.01-EG.analysis.elf> \
  --target-json <Fenestra checkout>/targets/zf-c301.json \
  --out evidence/zf-eg-evidence-20261231.json

# 4) 有效区域/几何表证据（含 row 8 = 4032x4032 1:1）
python tools/verify_area_evidence.py --elf <Zf-C3.01-EG.analysis.elf> \
  --out evidence/v3-20270102/effective-area-evidence.json
```

已有收据见 `evidence/`（v3 在 `evidence/v3-20270102/`，v2 在 `evidence/v2-20270102/`）；上游溯源见 `evidence/upstream-provenance-20261231.json`。
