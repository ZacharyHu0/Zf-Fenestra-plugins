# zf-ai-af v12（2027-01-01）RUNBOOK

> 文档目录：[doc/zf-ai-af/](README.md) · 功能说明：[README.md](README.md) · 报告：[01-port-report.md](01-port-report.md)  
> 当前卡文件：`zf-ai-af.wlm`（117,411 B，SHA-256 `4433a2707dd2e6fd2c5892d1cf0764612a890a6d86df12cb28e1dd2b3aab2165`）；模块 id/卡文件名 `zf-ai-af`；页根标题 `AI AF Strategy v1`。  
> 状态：**2027-01-01 用户真机回报确认**（L4 Off/On 路径、重启回 `Hooks OK SP+B1`、页面无 Wave2/Core2 两行、同场景稳定性提高）；离线/宿主/QEMU 通过。L4 逐帧几何与长时稳定性仍未验证。

## 1. 需要哪些文件

| 文件 | 从哪来 | 放到哪 | 为什么 |
| --- | --- | --- | --- |
| `zf-ai-af.wlm` | 本仓库 [`dist/zf-ai-af/zf-ai-af.wlm`](../../dist/zf-ai-af/zf-ai-af.wlm)（117,411 B，SHA-256 `4433a2707dd2e6fd2c5892d1cf0764612a890a6d86df12cb28e1dd2b3aab2165`） | 卡 slot 0 的 `A:\FENESTRA\zf-ai-af.wlm` | 插件本体；**不要改名**（模块 id 与文件名对应） |
| Fenestra v1.0 Zf C3.01 卡启动环境 | 已有的 `v1.0.0-zf-c301` 安装（如 `A:\FENESTRA\BOOT.BIN`、`A:\FENESTRA\PORTS\P_6891ED.BIN`） | 卡 0 原有位置 | 运行时宿主；本插件不替换 Fenestra Core/Port、不刷固件 |
| 旧插件备份 | 卡上原有 `zf-ai-af.wlm`、`AFOPT0.CFG`、`AFOPT1.CFG` | 电脑备份目录 | 便于回滚；v11 的 `zf-w2test.wlm` 不要保留 |
| `AFOPT0.CFG` / `AFOPT1.CFG` | 无需手工放入；插件改设置时自动生成/更新于 `A:\FENESTRA\`（64 B ZAF1 v1 双槽） | 自动生成 | 持久化 Master/Preset/Style/策略行；L4 AF Writeback 不持久化 |
| 卡格式 | 卡 0 必须为 **exFAT** | — | Fenestra v1.0 加载与长文件名要求 |

> 卡上不要放两份 `zf-ai-af.wlm`，也不要改名为 `zf-ai-af-xxx.wlm`；卡上若仍有 v11 测试模块 `zf-w2test.wlm`，请移出（v12 已删除 Wave2 总线/端点，不需要它）。

## 2. 怎么操作（编号步骤）

1. **关机取卡**（slot 0）；确认卡已有可用 Fenestra v1.0 Zf C3.01 环境。
2. **备份**：把卡内 `A:\FENESTRA\` 复制到电脑备份（至少旧 `zf-ai-af.wlm` 与 `AFOPT*.CFG`）；清理卡上其它位置的重复副本与 `zf-w2test.wlm`。
3. **核对哈希**：在电脑上对 `zf-ai-af.wlm` 计算 SHA-256，必须为 `4433a2707dd2e6fd2c5892d1cf0764612a890a6d86df12cb28e1dd2b3aab2165`，大小 `117411` 字节。  
   - Windows PowerShell：`Get-FileHash .\zf-ai-af.wlm -Algorithm SHA256`  
   - Windows CMD：`certutil -hashfile zf-ai-af.wlm SHA256`  
   - Git Bash / Linux / macOS：`sha256sum zf-ai-af.wlm`
4. **拷贝**：把 `zf-ai-af.wlm` 复制到 `A:\FENESTRA\zf-ai-af.wlm`（覆盖旧同名文件；不要改名）。安全弹出卡。
5. **开机**：插入卡，等待相机完全启动。确认 `zf-ai-af` 模块处于 Enable（按你现有 Fenestra 模块列表/WonderLantern 方式启用；若刚启用或换卡，先重启一次）。后台约从启动后 5 秒起尝试安装 commit+B1 钩子（失败会重试）；安装期间不要按快门。
6. **首次页面检查**：打开插件页 `AI AF Strategy v1`，逐项核对 v12 形态：
   - 页面为 **根行 + 10 行**：AI AF Enhancement、Scene Preset、AF Style、Anti-Decoy Lock、Occlusion Coast、Part Stability、AF Depth Shrink、L4 AF Writeback、Status、Firmware bridge。
   - **不应出现** `Wave 2 AI Eye`、`Core 2 HD Sub-NPU` 两行；根行不应有 `C2`；Status 不应有 `W2`。
   - 默认/重启后 L4 AF Writeback 为 `Off`；Firmware bridge 应为 `Hooks OK SP+B1`。
   - 非 Custom 预设时，Anti-Decoy Lock / Occlusion Coast / Part Stability / AF Depth Shrink 四行为只读（灰色）；AF Style 与 L4 可编辑；Scene Preset / AF Style 为二级选择。
   - 记录根行、全部 10 行、Status、Firmware bridge 的完整原文（或屏幕照片）。
7. **默认路径计数（L4 Off）**：确认 `AI AF Enhancement = On`（总开关；若为 Off，根行显示 `hooks OK (bypass)`，策略/B1 不接管，请先置 On 再测行为）。确认 `L4 AF Writeback = Off`。打开取景 3–5 秒（让相机有主体并跟踪），回到插件页：
   - Firmware bridge 应为 `Hooks OK SP+B1`；
   - Status 应为 `P <n> B1 <n>`，且 P、B1 相对之前增长。记录数值（本次真机参考：3–5 秒取景后 `P 705 B1 429`，但计数随操作时长/场景变化，不要求复现同一数字）。
8. **单变量打开 L4 AF Writeback**：保持 Master On、场景/取景条件不变，只把 `L4 AF Writeback` 置 `On`：
   - 预期先短暂 `On (pending)`，安装成功后 `On`；
   - Firmware bridge 变为 `Hooks OK SP+B1+L4`；
   - Status 末尾出现 `L4 <n>`（初始可能为 0，随后随同步事件增长）。
   - **若显示 `ERR n`**：记录 n（2=预像校验，3=无页/页分配，4=MMU，5=安装后验证），Bridge 应保持 `Hooks OK SP+B1`；这是 fail-closed，原厂 AF 不变。**不要反复重启/重试**；按第 12 步回滚并回报。
9. **L4 行为对比（可选，同一场景）**：在同一主体/场景下分别用 L4 Off 与 On 观察遮挡、摇镜、短暂丢失时的跟踪稳定性，记录具体现象。注意：这是单场景定性比较，不是盲测；Off→On 后生效有短暂提交延迟。
10. **L4 计数记录**：开 L4 后继续取景/跟踪，回页面读取 `Status`（完整原文，含 P/B1/L4）。本次真机参考为 `P 4336 B1 2351 L4 188` 且三者均增长；同样，数字随操作时长/场景变化，只要求趋势。
11. **关闭/重启确认**：把 L4 AF Writeback 置 Off，确认行回 `Off`、Bridge 回 `Hooks OK SP+B1`、Status 不再带 L4；再完整重启一次，确认 L4 仍为 Off、Bridge `Hooks OK SP+B1`、页面仍无 Wave2/Core2 两行。
12. **回滚**：关机取卡 → 删除 `A:\FENESTRA\zf-ai-af.wlm`（如需恢复旧配置，一并删除 `AFOPT0.CFG`/`AFOPT1.CFG` 或恢复备份）→ 插卡重启。钩子只在 RAM/影子页，不写 NOR/NVM；移除后即回原厂。

## 3. 结果需要回填什么

### 必填项

1. **版本与哈希确认**：文件大小 `117,411 B`、SHA-256 `4433a2707dd2e6fd2c5892d1cf0764612a890a6d86df12cb28e1dd2b3aab2165` 是否匹配；卡格式是否 exFAT。
2. **页面形态**：是否无 `Wave 2 AI Eye` / `Core 2 HD Sub-NPU` 两行；根行、10 行、Status、Firmware bridge 的完整原文或截图；是否有 `C2` / `W2` 残留文本。
3. **默认路径（L4 Off）**：Firmware bridge 原文；P / B1 数值与是否增长；打开取景时长与场景；UI 锁定/二级选择/刷新是否正常。
4. **L4 On**：L4 行状态（`On (pending)` / `On` / `ERR n`）；Firmware bridge 原文；Status 完整原文（含 P/B1/L4）；Off→On 后等待多久出现 `On`；P/B1/L4 是否均增长。
5. **行为对比**：同一场景 Off vs On 的遮挡/摇镜/短暂丢失观察（尽量描述具体场景、焦距、主体类型与不同点）。若无差异也请如实填写。
6. **关闭与重启**：置 Off 后各行是否回退；重启后 L4 是否回 Off；Bridge 是否 `Hooks OK SP+B1`；页面是否仍无两行。
7. **回滚确认**：移除 `zf-ai-af.wlm`（及/或配置）重启后是否恢复正常（true/false）。

### 若失败，还要补什么

- **页面照片**：根行、全部行、Status、Firmware bridge、异常/错误码画面；L4 行显示 `ERR n` 时尤其重要。
- **模块未加载/钩子未装**：Fenestra About/模块列表、卡上 `A:\FENESTRA\` 文件列表、Enable 状态、是否还有第二份同名文件或 `zf-w2test.wlm`。
- **ERR n**：记录 `n`、发生时机（开机/切换 L4/K 快门）、其它已启用插件；不要反复重启尝试。
- **死机/黑屏/重启/乱码/跑焦严重**：立即关机取卡并移出 `zf-ai-af.wlm`；记录阶段、设置、最后屏幕原文与照片。
- **计数异常**：P/B1/L4 具体数值（不要只写"增长/没增长"）、取景时长、Master 开关状态、所用场景模式与镜头类型。

### 判定标准与下一步

| 现象 | 判定 | 下一步 |
| --- | --- | --- |
| 页面为根行 + 10 行，无 Wave2/Core2 两行；根行无 C2、Status 无 W2；Bridge `Hooks OK SP+B1`；L4 Off 时 P/B1 增长 | v12 默认路径与 UI 删除通过 | 可直接使用 L4 Off；做 L4 On 单变量测试 |
| L4 行 `On`，Bridge `Hooks OK SP+B1+L4`，Status 含 `L4 <n>` 且 n 增长，无异常 | L4 钩子安装与同步命中在真机跑通 | 做同场景 Off/On 对比并回填；注意几何正确性与长时稳定性仍未由该计数证明 |
| L4 行 `ERR n`，Bridge 仍 `Hooks OK SP+B1` | L4 fail-closed，原厂 AF 未变 | 回报 n 与完整读数；可保持 Off 或重启，不要反复重试 |
| 仍看到 Wave2/Core2 行或 C2/W2 文本 | 卡上仍是旧版 wlm（或旧模块被加载） | 核对 `zf-ai-af.wlm` SHA-256、删除重复/旧文件、覆盖为 v12 并重启 |
| 死机/黑屏/重启/明显跑焦/异常 | 高优先级故障 | 立即移出 wlm 回滚，回报阶段、设置、照片与最后读数 |
| P/B1/L4 数值与 705/429/4336/2351/188 不同但趋势增长 | 正常（计数依赖操作时长/场景/主体） | 记录完整数值与条件，不要求固定数字 |
| Master Off 时 P/B1 增长但画面无 AI AF 效果 | 正常：钩子仍安装并计数，但策略/B1 bypass | 将 AI AF Enhancement 置 On 后再测行为 |
| L4 On 但 `L4 0` 且无同步事件 | 钩子可能已安装但没有满足条件的 L4 同步机会 | 确认 Master On、有主体跟踪；持续取景并回填完整 Status/Bridge |

## 4. 限制与安全提醒（v12）

- 真机确认来自 **2027-01-01 用户回报**：L4 Off/On 路径、重启回 `Hooks OK SP+B1`、页面无 Wave2/Core2 两行、同场景稳定性提高；**未验证** L4 逐帧几何正确性、长时间/其他场景稳定性。稳定性提高是单场景定性观察，不是盲测/统计结论。
- `L4 <n>` 是 `l4_sync_hits` 计数（同步函数实际命中 L4 记录同步/veto 时递增），不是帧数，不是几何正确性的证明。
- L4 为会话级、默认 Off、重启回 Off；只尝试一次，失败 fail-closed。
- L4 网格矩形未知（`0x0A03929D38` 候选已作废），当前传 `NULL` 走坐标失配/DX 回退。
- 影子页叶子发布为单次 CAS（非严格 BBM）、commit 栈约 3.3 KiB；QEMU 不模拟 TLB；这些都是既有残余风险。
- 所有钩子只改 RAM/影子页，不写 NOR/NVM、不刷固件；不涉及 USB/PTP 连接。
- 旧配置 `AFOPT0/1.CFG` 可读；`wave2_on` / `c2_hd_mode` 字段被忽略并在下次保存时归零；`follow_subject` 语义保持。
- 参考证据：[`source/zf-ai-af/evidence/camera-test-20270101-v12.json`](../../source/zf-ai-af/evidence/camera-test-20270101-v12.json)。
