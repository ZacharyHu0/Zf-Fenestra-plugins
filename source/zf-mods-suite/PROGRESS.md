# PROGRESS — zf-mods-suite (Draft)

- [x] Phase 2（`zfbridge`, `zfm_ctl`, `zfm_af`, `zfm_sht`, `zfm_snd`）+ `ZFP1` 单趟 Pool-1 流式加载。
- [x] Phase 3（`zfm_vid`，35 条 `<0x40200000` 洞穴重定位 + 动态 Fenestra 优先链式 Hook）。
- [x] Plan 2B（`zfm_aiaf` + `zf-ai-af` 双 AI AF 引擎免重启热切换）。
- [x] Phase 4（`zfm_afm` `AFM2` 512 B 对齐单句柄 `64 KiB` DMA + 硬件 `crc32d`）。
- [x] `FX_RESIDENT_SHUTDOWN` 同步钩子恢复 + WSL `zf-qemu` 三启动全通过。
- [ ] 等待维护者确认 `.zfp` / `zfm_afm.bin` 载荷合入策略与真机长期验收。
