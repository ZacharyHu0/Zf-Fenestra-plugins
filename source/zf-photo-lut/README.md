# source/zf-photo-lut

`zf-photo-lut`（`zflut.wlm`）的完整脱敏源码、蹦床汇编与可移植构建脚本。

## 构建方法

需要 `clang` / `lld` / `llvm-objcopy` 及 [Fenestra v1.0](https://github.com/ZacharyHu0/Fenestra/tree/v1.0.0-zf-c301) 源码树：

```bash
export FENESTRA_ROOT=/path/to/Fenestra
export ZF_EG_BIN=/path/to/stock_zf_c301_eg.bin   # 仅重新生成 zf_lut_patch_table.h 时需要
python3 tools/build_plugin.py --fenestra-root "$FENESTRA_ROOT"
```

- 源码已预置 `src/zf_lut_patch_table.h`（仅含 SHA-256 校验锁与 36 条 4 B 跳转描述，不含固件字节）。
- 许可：`GPL-3.0-only`（见 `LICENSE`）。
