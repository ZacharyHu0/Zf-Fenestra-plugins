# zf-mods-suite 设计与修复报告 (Draft)

## 针对 PR #4 / PR #5 已知问题的工程化修复

1. **彻底规避 Pool 0 (~7 MiB) OOM**：自研 `ZFP1` 零堆流式加载器（`zfm_stream.c`），单趟优先用 Pool 1 暂存 RAM 完成 `64 KiB` DMA 读取、SHA-256 校验与顺序应用（`CAVE → XIP → DDR → LIVE`），Pool 1 不可用时无缝回退双趟流式读取。
2. **修复视频菜单空白标签**：`zfbridge`（RWX `0x48140000`）采用动态 Fenestra 优先链式分支（`zfm_stream_chain_branch()`），先保存原目标再挂钩 `0x40338ee8` / `0x403e42b4`。
3. **无损重定位 35 条 `<0x40200000` 洞穴**：`zfm_vid` 全部迁移至 `0x40A18000` / `0x40A28000` / `0x40A2E540` 区间，静态审计 0 残留旧地址、0 重叠。
4. **修复 `33-afmodels` 并发花屏与加载瓶颈（`AFM2`）**：`zfm_afm` 在 Phase-A 同步阶段使用单句柄 `64 KiB` 滑动 DMA + 512 B 扇区对齐 + ARMv8 硬件 `crc32d`（`0` 次 `seek64`），运行期 `PCNNP` 重载在 `MTX_IPUSVC` 锁外读卡、锁内拷贝。
5. **修复热重启 `OFF → ON` 卡死**：在 `zfm_pack_entry.c`、`zfm_afm_entry.c`、`zfbridge_entry.c` 的 `FX_RESIDENT_SHUTDOWN` 路径中同步调用 `zfm_stream_restore()`，确保关机前 `13/13` 关键钩子全部还原为原厂指令。

## WSL `zf-qemu` 三启动验证（见 `source/zf-mods-suite/evidence/qemu_three_boot_verify.json`）

- `b1_cold_ff`（冷启动 `0xFF`）：`14/15` 运行、`0` 故障、`39/39` `zfm_afm` DRAM 校验通过、`13/13` 关机钩子干净、`0` 异常。
- `b2_warm_dram`（热 DRAM 保留）：`14/15` 运行、`0` 故障、`39/39` `zfm_afm`、`13/13` 干净、`0` 异常。
- `b3_switch_compat`（`dxfx.wlm.disabled`）：`13/14` 运行（`dxfx` 已跳过）、`0` 故障、`39/39` `zfm_afm`、`13/13` 干净、`0` 异常。
