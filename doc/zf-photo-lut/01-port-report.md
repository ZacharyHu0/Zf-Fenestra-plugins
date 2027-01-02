# zf-photo-lut (`zflut.wlm`) 移植报告

## 架构与地址规划

- **模块 ABI**：Fenestra v1.0 `native v4`（EL1 resident，`--optional 0x400000`，标量与 `--simd-source` NEON 分离编译，`optimize=s`）。
- **蹦床与状态页**：固定映射 4 KiB RWX 页 **`0x48100000`**：`+0x000..+0x7FF` `cave.S`（828 B）、`+0x800..+0x82F` `ZfTrampTable`、`+0xA00..+0xBFF` `ZfStubState`、`+0xC00..+0xDFF` `ZfPluginSync`。
- **零重叠挂钩**：36 条 4 B DDR 跨度全部通过 `camera.nor.redirect/v1` 原子提交，绕开 Fenestra Core `0x40338ee8`（改走 `0x40336394` / `0x403364e4`）；与 `zf-mf-conf` (`0x48200000`)、`zf-focal-length` (`0x48300000`)、`zf-ai-af` (`0x40E00000`) 零冲突。
- **不含固件载荷**：源码与成品 `zflut.wlm` 仅包含 SHA-256 校验锁与自研代码，不含任何尼康固件字节。

## 验证摘要

- `zflut.wlm`：`274,984 B`，SHA-256 `318ccaebb5668e1cbb3fb9677dd1e2545f439221d4fbcac16555609d4df67f9c`。
- **Preflight**：`image_bytes=542,436`, `segments=4`, `relocations=183`, `entry_abi=2`, `required=0x3f0000`, `optional=0x400000`。
- **WSL `zf-qemu` 三启动验证**：冷启动 `0xFF` / 热 DRAM 保留 / `.wlm.disabled` 切换均达成 `plugin_ready=1`、`magic=0x5a465354`、`0` 故障、`0` 异常。
- **已知冲突**：不可与 `zf-filmsim-hdf.wlm` 同时启用。
