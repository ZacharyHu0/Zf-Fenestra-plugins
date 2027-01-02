# zf-mods-suite 上机测试 RUNBOOK (Draft)

1. 准备纯原厂 Nikon Zf **C3.01** + Fenestra v1.0 (`v1.0.0-zf-c301`)，卡格式 **exFAT**。
2. 将 `dist/zf-mods-suite/` 下的 `.wlm`、`.zfp`、`zfm_afm.bin` 复制到 `A:\FENESTRA\`。
3. 确保 `loadord.txt` 满足依赖顺序：`zfbridge` 居首；`zfm_af` 早于 `zfm_aiaf`；`zfm_aiaf` 早于 `zf-ai-af`。
4. 开机检查：
   - `WonderLantern → 原生菜单与设置扩展`：`Hooks | 2/2 @0x48140000`、`31-cfg | rc=0`；
   - `WonderLantern → 对焦模型增强`：`正常 7/7`、`DSP 2/2 IPU 5/5`、`39/39 (0 失败)`；
   - 视频拍摄菜单 / 视频文件类型 0 空白标签；
   - 关机再开机热重启验证无卡死（所有 hook 在 `FX_RESIDENT_SHUTDOWN` 同步恢复）。
5. 回滚：关机 → 删除对应 `.wlm` 或改名为 `.wlm.disabled` → 重启。
