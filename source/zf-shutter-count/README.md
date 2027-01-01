# zf-shutter-count — source

Nikon Zf C3.01 + Fenestra v1.0 的「机内实时快门次数显示」插件（native v4 EL1 常驻模块，单文件 `src/zf_shutter.c`）。
功能参照 [BCLWC/Z502-Patch](https://github.com/BCLWC/Z502-Patch) 的 *On-Camera Real Shutter Count (fwver)*
（GPL-3.0；仅功能与思路参照，本目录为 Zf 独立实现）。

- 成品：[`../../dist/zf-shutter-count/zf-shutter-count.wlm`](../../dist/zf-shutter-count/zf-shutter-count.wlm)（3,368 B，sha256 `b4d11dbc…020efe0e`）
- 文档：[README](../../doc/zf-shutter-count/README.md) · [RUNBOOK](../../doc/zf-shutter-count/RUNBOOK.md) · [移植/设计报告](../../doc/zf-shutter-count/01-port-report.md)
- 状态：**真机实测可用（2027-01-01 用户回报）**；v3 与实测 v2 同字节，仅改名 `zf-shutter-count`。

## 目录

```
source/zf-shutter-count/
  README.md            本文件
  PROGRESS.md          插件线进度与上机状态
  src/zf_shutter.c     模块源码（native v4；无 EL0 loader / companion blob）
  tools/build.py       构建脚本（host/build_sdk_module.py 包装）
  tools/qemu_runner.py QEMU 验证运行器（需私有 runtime 资产：bios.eg.bin / BOOT.BIN / P_6891ED.BIN）
  docs/                设计 / 变更 / 改名记录（01 v1、02 v2 三行、03 v3 改名）
  evidence/
    module.json / module.elf                 v3 构建产物元数据
    verification.json                        v3 QEMU 复核收据（改名版）
    qemu-v2/                                 v2 三行版 QEMU 收据 + 7 张截图（动态注入验证）
    qemu-v3-rename/                          v3 改名版 QEMU 收据 + 截图（列表名 zf-shutter-count）
```

## 复现构建

需要 Fenestra v1.0 Zf C3.01 SDK checkout（上游 tag `v1.0.0-zf-c301`），不在本仓库内：

```sh
python source/zf-shutter-count/tools/build.py --fenestra-src <Fenestra-1.0.0-zf-c301 checkout>
# 产物：build/zf-shutter-count/zf-shutter-count.wlm
#   3,368 B  sha256 b4d11dbc2cbe864601f5fbbe16b45a5ecaf6ad50577411372609a3b6020efe0e
```

构建参数：`--native --id zf-shutter-count --target zf-c301 --required 0x3f0000 --optimize z`
（`entry_abi=2`，resident；`required` = FX_SDK_QUERY|MEMORY|FILES|NATIVE|MENU|BINDING）。

## 关键地址（Zf C3.01，完整 EG sha256 0b536313…e4889f8）

- `0x40e89f84`：CaptureDataControl 读接口 `uint32_t get(uint32_t id)`（纯读、无锁）
  - `0x4805` → 单元 `0xa03e58e40`（总快门释放数，与 EXIF MakerNote 0x00A7 同源）
  - `0x4804` → 单元 `0xa03e58e3c`（机械快门数，对应 EXIF 0x0037；以真机回填闭环）
- 有效条件：`v != 0x80000000 && v < 100000000`（0 视为有效；查表未命中返回 0）
- 上述函数/表字节在 stock C3.01、link84-gate、link84g-imenu3 三份 EG 中逐字节一致（见 `docs/01-…` §2.3）。

## QEMU 验证（摘要）

- v2 三行版：页面 94262 / 69845 / 24417；改 0x4805→95000 → 95000 / 69845 / 25155；改 0x4804→70000 → 95000 / 70000 / 25000；
  改 0x4805=0x80000000 → Total n/a、Electronic n/a；恢复 → 94262 / 69845 / 24417；`ui_error=0`。
- v3 改名版：`zf-shutter-count.wlm` 加载成功；WonderLantern 列表显示 `zf-shutter-count`；页面三行不变；`ui_error=0`。
- 收据与截图：`evidence/qemu-v2/`、`evidence/qemu-v3-rename/`。

## 许可证

插件源码按仓库根 `LICENSE`（GPL-3.0-only）发布。功能思路参照 BCLWC/Z502-Patch（GPL-3.0），未复制其代码。
