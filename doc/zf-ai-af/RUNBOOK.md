# zf-ai-af v13（2027-01-01）RUNBOOK

> 文档目录：[doc/zf-ai-af/](README.md) · 功能说明：[README.md](README.md) · 报告：[01-port-report.md](01-port-report.md)  
> 当前卡文件：`zf-ai-af.wlm`（118,475 B，SHA-256 `38b0d36ac0be0f123085c0f9970a3d7de7559cd3bf7ab1fa7f2740e77bbde81f`）；模块 id/卡文件名 `zf-ai-af`；页根标题 `AI AF Strategy v1`。  
> 状态：**2027-01-01 用户真机确认 v13 无问题**（用户回报：“这个版本没有问题了”；未提供逐项读数/截图）；离线/宿主/离线扫描/QEMU UI 保存-重启-失败路径通过。

## 1. 需要哪些文件

| 文件 | 从哪来 | 放到哪 | 为什么 |
| --- | --- | --- | --- |
| `zf-ai-af.wlm` | 本仓库 [`dist/zf-ai-af/zf-ai-af.wlm`](../../dist/zf-ai-af/zf-ai-af.wlm)（118,475 B，SHA-256 `38b0d36ac0be0f123085c0f9970a3d7de7559cd3bf7ab1fa7f2740e77bbde81f`） | 卡 slot 0 的 `A:\FENESTRA\zf-ai-af.wlm` | 插件本体；**不要改名**（模块 id 与文件名对应） |
| Fenestra v1.0 Zf C3.01 卡启动环境 | 已有 `v1.0.0-zf-c301` 安装（如 `A:\FENESTRA\BOOT.BIN`、`A:\FENESTRA\PORTS\P_6891ED.BIN`） | 卡 0 原有位置 | 运行时宿主；本插件不替换 Fenestra Core/Port、不刷固件 |
| 旧文件备份 | 卡上原有 `zf-ai-af.wlm`、`AFOPT0.CFG`、`AFOPT1.CFG`、`AIAF_L4.CFG`（若有） | 电脑备份目录 | 便于回滚；v11 的 `zf-w2test.wlm` 不要保留 |
| `AFOPT0.CFG` / `AFOPT1.CFG` | 无需手工放；插件改设置时自动生成/更新于 `A:\FENESTRA\`（64 B ZAF1 v1 双槽） | 自动生成 | 持久化 Master/Preset/Style/策略行；格式与 v12 相同 |
| `AIAF_L4.CFG` | 切换 `Sync AI AF to AF Box` 时自动生成/更新于 `A:\FENESTRA\`（16 B ZFL1 v1，CRC32） | 自动生成 | v13 新增：持久化该开关 On/Off；缺失/损坏/AFOPT 无效时强制 Off |
| 卡格式 | 卡 0 必须为 **exFAT** | — | Fenestra v1.0 加载要求 |

> 从 v12 升级时卡上通常没有 `AIAF_L4.CFG`，首次启动 v13 第 8 行默认 Off；其他设置从 `AFOPT0/1.CFG` 照常恢复。卡上只保留一份 `zf-ai-af.wlm`。

## 2. 怎么操作（编号步骤）

1. **关机取卡**（slot 0）；确认卡已有可用 Fenestra v1.0 Zf C3.01 环境。
2. **备份**：复制卡内 `A:\FENESTRA\` 到电脑（至少 `zf-ai-af.wlm`、`AFOPT0.CFG`、`AFOPT1.CFG`，若已有 `AIAF_L4.CFG` 也备份）；清理重复 `zf-ai-af.wlm` 与 `zf-w2test.wlm`。
3. **核对哈希**：确认 `zf-ai-af.wlm` 大小 118,475 B、SHA-256 `38b0d36ac0be0f123085c0f9970a3d7de7559cd3bf7ab1fa7f2740e77bbde81f`。  
   - Windows PowerShell：`Get-FileHash .\zf-ai-af.wlm -Algorithm SHA256`  
   - Windows CMD：`certutil -hashfile zf-ai-af.wlm SHA256`  
   - Git Bash / Linux / macOS：`sha256sum zf-ai-af.wlm`
4. **拷贝**：把 `zf-ai-af.wlm` 复制到 `A:\FENESTRA\zf-ai-af.wlm`（覆盖旧同名文件；不改名）。安全弹出卡。
5. **开机**：插卡开机，确认模块 `zf-ai-af` Enable。后台约从启动后 5 秒起尝试安装 commit+B1 钩子（失败会重试）；安装期间不要按快门。
6. **页面检查**：打开 `AI AF Strategy v1`：
   - 页面为 **根行 + 10 行**，第 8 行为 `Sync AI AF to AF Box`（其后是 Status、Firmware bridge）；**不应再出现 `L4 AF Writeback`**；无 `Wave 2 AI Eye`、`Core 2 HD Sub-NPU` 两行，无 C2/W2 文本。
   - 从 v12 升级且没有 `AIAF_L4.CFG` 时，`Sync AI AF to AF Box` 应为 **Off**；Firmware bridge 为 `Hooks OK SP+B1`（若该行因屏幕行宽截断显示 `Hooks OK SP+...`，以第 8 行状态与 Status 是否带 `L4` 为准）。
   - 若此前已用 v13 保存过 On，重启后该行应显示 On（或短暂 On (pending) → On），Status 应带 `L4`。
   - 记录根行、10 行、Status、Firmware bridge 完整原文或照片。
7. **默认路径（Off）**：确认 `AI AF Enhancement = On`，`Sync AI AF to AF Box = Off`。打开取景 3–5 秒后回页面：Status `P <n> B1 <n>` 且 P/B1 增长（参考 v12 读数 `P 705 B1 429`，不要求同数字）。
8. **打开 `Sync AI AF to AF Box`（保存 On）**：保持 Master On，单变量把该行置 On：
   - 预期先 `On (pending)`，安装成功后 `On`；Status 追加 `L4 <n>`（初始可能 0，随后增长）。
   - 此时卡上应生成 `A:\FENESTRA\AIAF_L4.CFG`（16 B），AFOPT 也会保存当前设置。
   - 若显示 `ERR n`：记录 n（2=预像，3=无页/页分配，4=MMU，5=验证）；Bridge 应保持可读的 `Hooks OK SP+B1`；fail-closed，原厂 AF 不变，不要反复重试/重启。
9. **持久化验证 A（On → 完整重启仍 On）**：**完整关机再开机**（不是只关屏幕），不要改设置，打开同一页面：该行应为 `On`（启动短暂 pending 后 On），Status 应带 `L4 <n>`（0 或随后增长）。若回到 Off：记录页面原文、卡上 `AIAF_L4.CFG`/`AFOPT0.CFG`/`AFOPT1.CFG` 是否存在及文件大小。
10. **持久化验证 B（Off → 完整重启仍 Off）**：把该行置 Off，确认行 `Off`、Status 不再带 L4；再次完整关机开机，确认仍为 `Off`、Status 无 L4。
11. **行为对比（可选，同一场景）**：同一主体/场景比较 Off 与 On 在遮挡、摇镜、短暂丢失时的稳定性，记录具体现象。v13 的 L4 写回实现与 v12 相同；不把单场景定性观察当作几何/量化结论。
12. **回滚/收尾**：关机取卡，删除 `A:\FENESTRA\zf-ai-af.wlm`（如需清除配置，一并删除 `AFOPT0.CFG`/`AFOPT1.CFG`/`AIAF_L4.CFG` 或恢复备份）→ 插卡重启。钩子只在 RAM/影子页，不写 NOR/NVM。

## 3. 结果需要回填什么

### 必填项（如需复核/报告问题）

1. **版本与哈希**：`zf-ai-af.wlm` 大小 118,475 B、SHA-256 `38b0d36a…de81f` 是否匹配；卡格式 exFAT。
2. **页面文本**：第 8 行是否显示 `Sync AI AF to AF Box`（不能仍是 `L4 AF Writeback`）；根行/10 行/Status/Firmware bridge 原文；是否无 Wave2/Core2、无 C2/W2。
3. **升级首次启动**：若从 v12 升级，该行是否默认 Off；卡上原本有无 `AIAF_L4.CFG`。
4. **On → 完整重启**：重启后该行是否仍 On；Status 是否带 `L4`；若失败，卡上 `AIAF_L4.CFG`/`AFOPT*.CFG` 是否存在及大小。
5. **Off → 完整重启**：关闭后行/Status 是否回退；重启后是否仍 Off。
6. **失败附加**：页面照片（根行、全部行、Status、Bridge、第 8 行）；卡上配置文件是否存在及文件大小（可备份回传这几个小文件，不回传整卡/固件）；`ERR n` 记录 n 与阶段；死机/黑屏/明显跑焦立即移出 wlm 回滚并回报。

### 判定标准与下一步

| 现象 | 判定 | 下一步 |
| --- | --- | --- |
| v12 升级首启：第 8 行 `Sync AI AF to AF Box`，默认 Off | 升级默认路径通过 | 做 On 保存与重启验证 |
| 置 On 后 `On` + Status `L4` 增长 | L4 安装/运行路径通过 | 做 On→完整重启与 Off→完整重启 |
| On 后完整重启仍 On（Status 带 L4） | 持久化 On 通过（用户回报） | 继续验证 Off 持久化 |
| Off 后完整重启仍 Off | 持久化 Off 通过 | 可正常使用 |
| On 后重启变回 Off | 持久化失败 | 回填卡上配置文件存在/大小、页面原文与步骤；保持 Off 或回滚 v12 |
| 仍显示 `L4 AF Writeback` 或 Wave2/Core2 行 | 卡上仍是旧 wlm | 核对 SHA-256，覆盖为 v13 并重启 |
| `ERR n`，Bridge 仍可读 `Hooks OK SP+B1`（或被截断） | L4 fail-closed | 记录 n 与原文；可置 Off 或重启，不要反复重试 |
| 死机/黑屏/重启/明显跑焦 | 高优先级故障 | 立即移出 wlm 回滚并回报 |

## 4. 限制与安全提醒（v13）

- **2027-01-01 用户确认 v13 无问题**（用户回报：“这个版本没有问题了”；未提供逐项读数/截图）；不要从这句话推断具体 On/Off 重启数值或 L4 几何。
- v13 改动仅：行名 `Sync AI AF to AF Box`、独立 `AIAF_L4.CFG` 持久化、启动恢复与两步保存事务；L4 写回算法/影子页/fail-closed 与 v12 相同。
- v12 真机参考（用户回报）：L4 Off `Hooks OK SP+B1` / `P 705 B1 429`；On `Hooks OK SP+B1+L4` / `P 4336 B1 2351 L4 188`；同场景稳定性提高（单场景定性，未盲测未量化）。
- `L4 <n>` 是 `l4_sync_hits` 计数，不是帧数，不是几何正确证明；L4 逐帧几何、长时与其他场景稳定性未验。
- L4 网格矩形未知（`0x0A03929D38` 候选已作废），当前传 NULL 走坐标失配/DX 回退。
- 影子页叶子发布为单次 CAS（非严格 BBM）、commit 栈约 3.3 KiB；QEMU 不模拟 TLB；QEMU/宿主/离线结果不能表述为真机行为。
- QEMU 里 Firmware bridge 行在 L4 激活时会截断成 `Hooks OK SP+...`（既存行宽问题），判断以行的 On/Off 与 Status 是否含 `L4` 为准。
- 所有钩子只改 RAM/影子页，不写 NOR/NVM、不刷固件；不涉及 USB/PTP 连接。
- 旧配置 AFOPT0/1.CFG 可读；`wave2_on/c2_hd_mode` 忽略并归零；`AIAF_L4.CFG` 损坏/缺失或 AFOPT 无效时强制 Off。
