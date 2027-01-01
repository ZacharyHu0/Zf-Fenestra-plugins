# zf-ai-af — PROGRESS

> 本文件是本插件线（z8-extended modules/ai-af → Fenestra v1.0 Zf C3.01 适配）的公开进度入口。完整历史细节保留在本地归档。

## 状态

**v12 已真机用户确认（2027-01-01）**：按用户要求移除 Wave 2 AI Eye 与 Core 2 HD Sub-NPU 两行及对应功能；默认路径 `Hooks OK SP+B1` 正常（L4 Off：P 705 / B1 429，均增长）；L4 AF Writeback On 后 `Hooks OK SP+B1+L4` 且 P 4336 / B1 2351 / L4 188 均增长；同场景遮挡/摇镜/短暂丢失稳定性明显提高；重启后回 `Hooks OK SP+B1`、页面无 Wave2/Core2 两行。离线/宿主/QEMU 通过。

**证据边界**：真机结果为**用户回报**（非代理相机测量）；L4 计数只证明同步写回事件命中，不证明逐帧几何；稳定性提高为单场景定性观察。详见 [`../../doc/zf-ai-af/README.md`](../../doc/zf-ai-af/README.md) 与 [`evidence/camera-test-20270101-v12.json`](evidence/camera-test-20270101-v12.json)。

## 当前迭代

- 版本：**v12**（2027-01-01；WLM build version 1.0.0，见 `evidence/build_receipt.json` 中的 `--version 1.0.0` 与 `tools/build_plugin.py` 默认值）
- 交付件：`dist/zf-ai-af/zf-ai-af.wlm`（**117,411 B**，SHA-256 `4433a2707dd2e6fd2c5892d1cf0764612a890a6d86df12cb28e1dd2b3aab2165`）
- 模块 id / 卡文件：`zf-ai-af` / `A:\FENESTRA\zf-ai-af.wlm`（native v4，entry_abi=2，resident，target `zf-c301`，纯标量，`optional=0`）
- 目标：Fenestra `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`）；Nikon Zf C3.01（`6891edd2…fe08`）
- 上游：YCX81/z8-extended @ `6cd9846e854aca7760653dfca06279d20bd9af1d`（GPL-3.0-only）
- 文档/报告：[`../../doc/zf-ai-af/README.md`](../../doc/zf-ai-af/README.md)、[`RUNBOOK.md`](../../doc/zf-ai-af/RUNBOOK.md)、[`01-port-report.md`](../../doc/zf-ai-af/01-port-report.md)

## 已完成

| 能力 | 证据 |
| --- | --- |
| **v12 移除 UI/菜单动作**：删除 Wave 2 AI Eye、Core 2 HD Sub-NPU 行；根行去 C2、Status 去 W2；页面根行 + 10 行（8 可操作 + 2 只读）；preset 锁定 4 行 | `src/fenestra_native.c`、`src/aiaf_core.c/.h`、[`../../doc/zf-ai-af/01-port-report.md`](../../doc/zf-ai-af/01-port-report.md) §2.1 |
| **v12 移除 Wave2 运行时**：删除 `zf_bus`、`core.services` 端点 `zf.ai-af.wave2`、消息校验/写入、`zf_bridge` Wave2 API 与 diag 字段；diag v5（43 字段）；所有路径清 `WAVE2_MBOX` | `src/zf_bridge.c/.h`、`src/fenestra_native.c`、[`evidence/offline-verification.json`](evidence/offline-verification.json)、[`evidence/wave2-core2-removal-receipt.json`](evidence/wave2-core2-removal-receipt.json) |
| **v12 移除 Core2 编译单元**：Core2 HD / M1 / AutoHD / HD crop+NEON / FaceNP+NEON / AI 热加载 / RouteB / AllInOne 不编入；仅 5 个 portable wrapper；`optional=0` 无 SIMD | `tools/build_plugin.py`、[`evidence/module.json`](evidence/module.json)、[`evidence/offline-verification.json`](evidence/offline-verification.json)、[`evidence/vendor-check.txt`](evidence/vendor-check.txt)（45 文件逐字节一致） |
| **v12 配置兼容**：64 B ZAF1 v1 布局不变；`wave2_on/c2_hd_mode` 旧值可读、运行期忽略、新保存归零；`follow_subject` 语义不变 | `src/aiaf_core.c`、[`evidence/host-tests.txt`](evidence/host-tests.txt)（518 断言 0 失败） |
| v12 构建与离线：117,411 B / 28,401 指令 / 176 text 符号；13 项检查全 PASS；LF 公开快照重建逐字节一致 | [`evidence/offline-verification.json`](evidence/offline-verification.json)、[`evidence/public-rebuild-check.json`](evidence/public-rebuild-check.json)、[`evidence/reproducibility.json`](evidence/reproducibility.json) |
| **v12 QEMU 生产默认关（240 s）**：diag v5 installed=1/enabled=1；`b1_gate_calls=1689`；`b1_feature_mask=0x0000000f`（wave2_bit=0）；L4 requested/installed/active=0；0 fault | [`evidence/qemu-v12-prod-default-off/diag.json`](evidence/qemu-v12-prod-default-off/diag.json) |
| **v12 QEMU test-on（240 s，测试构建 `927319c2…586be3`，仅强制 L4 On，不随仓库分发）**：diag v5；`b1_gate_calls=1595`；L4 requested/installed/active=1，`l4_gate_calls=l4_hook_calls=890`，`sync_hits=0`；0 fault | [`evidence/qemu-v12-teston-l4/diag.json`](evidence/qemu-v12-teston-l4/diag.json) |
| **v12 真机用户回报（2027-01-01）**：L4 Off `Hooks OK SP+B1` / `P 705 B1 429`；L4 On `Hooks OK SP+B1+L4` / `P 4336 B1 2351 L4 188`；同场景稳定性明显提高；重启回 `SP+B1` 且无 Wave2/Core2 两行 | [`evidence/camera-test-20270101-v12.json`](evidence/camera-test-20270101-v12.json) |

历史基线（本地保留）：v1 配置层；v3–v6 commit 影子页/B1/SS AF-area/PDAF 深度网格（v6 作废）；v7 首次真机钩子计数（P 3399 / B1 2163）；v8 UI；v9 计时器；v10 Occlusion Coast 输入 + UI 真机确认；v11 默认关闭 L4 回写/commit 重试防泄漏 + Wave2 跨模块测试（v11 未上机）。

## 未完成

1. **L4 写回几何与长时稳定性未验证**：逐帧 AF 框几何正确性、长时间运行、其他场景/光照/主体条件；`L4 188` 仅为同步命中计数。
2. **L4 网格矩形未知**：v10 候选 `0x0A03929D38` 已作废；当前传 `NULL`，走坐标失配/DX 回退。
3. **既有未接**：L5 eye mailbox、`photo_af_area_mode` SettingDB、CVT1 真机等价点；face geometry / IPU snapshot 仅编译与宿主测试。
4. **既有风险**：影子页叶子单次 CAS 非严格 BBM；commit 栈约 3.3 KiB；影子页池 16 页不复位。
5. **已放弃功能**：Wave 2 AI Eye、Core 2 HD Sub-NPU（用户要求放弃；vendored 源文件只保留 provenance；恢复需重新移植）。

## 下一步

1. 上机/使用按 [`../../doc/zf-ai-af/RUNBOOK.md`](../../doc/zf-ai-af/RUNBOOK.md)：先 L4 Off 验证默认路径与页面形态，再单变量开 L4，回填完整 Status/Bridge/页面原文与行为对比。
2. 若 L4 出现 `ERR n` 或异常：按 RUNBOOK 回滚并收集读数（不要反复重试）。
3. 需要 L4 几何确认时：另行设计多场景/长时真机测试；不要用本版 `L4 188` 推断几何正确。
4. 若需恢复 Wave2/Core2：另开插件线重新移植模型/槽位契约，不在 v12 范围内。

## 上机状态

| 版本 | 状态 |
| --- | --- |
| v7 | 已真机验证（2027-01-01，用户回报）：钩子计数 P 3399 / B1 2163 |
| v10 | 已真机验证（2027-01-01，用户回报）：`Hooks OK SP+B1` / P 232 B1 155 W2 0；锁定/二级选择页/取景计数正常 |
| v11 | 未上机（其 L4 默认关闭与 commit 重试防泄漏延续到 v12） |
| **v12** | **已真机用户确认（2027-01-01，用户回报）**：L4 Off/On 两条路径、计数增长、重启回 `SP+B1`、页面无 Wave2/Core2 两行、同场景稳定性提高；**未验证** L4 逐帧几何/长时稳定性 |
