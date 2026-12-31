# zf-battery-num（源码）

`zf-battery-num` 是 Nikon Zf C3.01 / Fenestra v1.0 的「电量数字显示」卡上插件（EL0 服务模块 + 内嵌 EL1 companion）。
本目录是它的源码、构建/主机测试/验证脚本与证据。

- 成品插件：[`../../dist/zf-battery-num/zf-battery-num.wlm`](../../dist/zf-battery-num/zf-battery-num.wlm)
- 功能与使用说明：[`../../doc/zf-battery-num/README.md`](../../doc/zf-battery-num/README.md)
- 上机步骤：[`../../doc/zf-battery-num/RUNBOOK.md`](../../doc/zf-battery-num/RUNBOOK.md)
- 移植报告（证据链/风险/偏离）：[`../../doc/zf-battery-num/01-port-report.md`](../../doc/zf-battery-num/01-port-report.md)

## 目录

```
source/zf-battery-num/
  README.md
  PROGRESS.md
  src/battery_zf/          # EL0 模块 + companion 源码 + 5 项主机测试
  tools/                   # 构建/主机测试、包校验、原厂 EG 绑定校验
  evidence/                # 构建收据、包校验、EG 校验、来源核对、主机测试日志
```

`src/battery_zf/` 主要文件：
- `module.c`：EL0 模块入口与 UI 页（Display / Refresh / 状态 / 诊断）
- `native_sdk.c`、`native_sdk.h`：异步 SDK 加载器（映射 companion、声明绑定、安装 `core.hooks` 门、设置读写）
- `native_blob.h`：内嵌 EL1 companion（6960 B，sha256 `652da5409c69638553f2554c3d27b68b8324605a75cc16db531e7df26c0723a0`，零重定位）
- `native_payload.c`、`native_policy.h`、`native_preferences.h`：companion 源码/结构/设置文件包装
- `status_text.h`：UI 文本格式化辅助
- `test_native.c`、`test_loader.c`、`test_ui.c`、`test_status.c`、`test_preferences.c`：主机测试

## 构建与主机测试

需要：
- Fenestra v1.0 `v1.0.0-zf-c301` 源码树（tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e`）
- Python 3.11+、`clang` / `ld.lld`（用于 `host/build_sdk_module.py`）
- gcc（Linux/macOS 原生；Windows 使用 WSL，默认 `ubuntu2404`，可 `--wsl-distro` 指定）

```sh
python tools/build_and_test.py \
  --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> \
  --output build
```

产出 `build/wlm/zf-battery-num.wlm`（应等于成品：19532 B，SHA-256
`e5ea03cb6ff69bd52eaa208e4a9fdeedb0e4473368a431a4d3c5fd978b93a904`）、`build/wlm/module.json` 与 `build/results.json`；
同时用 v1.0 `include/` 头文件编译并运行 5 项主机测试（ASan/UBSan）。

## 验证（离线）

```sh
# 1) 包校验（Fenestra host.module_header.validate_package + blob/源码哈希检查）
python tools/verify_package.py \
  --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> \
  --wlm build/wlm/zf-battery-num.wlm \
  --module-json build/wlm/module.json \
  --out build/package-verify.json

# 2) 或直接校验 dist 成品
python tools/verify_package.py \
  --fenestra-src <Fenestra-1.0.0-zf-c301 checkout> \
  --wlm ../../dist/zf-battery-num/zf-battery-num.wlm \
  --out build/package-verify-dist.json
```

可选（需要自有原厂 Zf C3.01 EG 镜像与 Ghidra 导出；不随仓库分发）：

```sh
python tools/verify_eg_bindings.py \
  --eg <Zf-C3.01 EG image> \
  --shared <Ghidra Zf-C3.01-EG export dir containing functions/> \
  --out build/eg-check
```

已有收据见 `evidence/`：
- `build_receipt.json`：综合收据（wlm 哈希、源码哈希、5 项测试、159 项 EG 校验、来源、v1→v2 改名、真机状态）
- `package-verify.json`：`validate_package` + 包内检查结果
- `module.json`：v1.0 构建器输出的模块清单/预检
- `host-tests.txt`：5 项主机测试 PASS 行
- `eg-bindings-verification.json`：159 项原厂 EG 地址/结构校验
- `source-provenance.json`：Fenestra v1.0 来源核对（900/900 文件与 GitHub tag 一致）

## 历史与许可

- v1（旧名 `show-bat-num-zf` / `show-battery-num-zf`，sha `f74a586d…4fec`）由用户 2026-12-31 真机确认可用；
  v2 仅改模块 id / 卡内文件名 / 根页面标题为 `zf-battery-num`。旧名产物不随本仓库分发。
- v0.x（link81 / r10）电池插件是适配基线；r10 与新包不通用（UI ABI 从 384 B 变为 672 B）。
- 本仓库不包含 Fenestra SDK 源文件或 Nikon 固件。源码沿用仓库根 [`LICENSE`](../../LICENSE) 的默认声明（GPL-3.0-only）；
  构建时依赖的 Fenestra v1.0 SDK 不随本仓库分发，遵循其上游许可（`PolyForm-Noncommercial-1.0.0` + `EXCEPTIONS.md`）。
- 内嵌 companion blob（`native_blob.h` 及 `.wlm` 内的 6960 B）由自有 `native_payload.c` 与 SDK 的 `src/memory.c` 等一起编译生成；
  再分发/使用前请自行确认与 Fenestra 上游许可的兼容性。
