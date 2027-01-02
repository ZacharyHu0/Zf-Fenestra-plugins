# zf-dx-fx v2（2027-01-02）RUNBOOK

> 文档目录：[`doc/zf-dx-fx/`](README.md) · 功能说明：[`README.md`](README.md) · 移植报告：[`01-port-report.md`](01-port-report.md)
> 状态：**v2 候选**；离线构建 + 主机测试 + 包校验 PASS；**真机未验证**。v1 真机反馈：菜单/图标 FX，但预览实际仍 DX（v1 已作废，见 README）。
> 插件行为一句话：装 DX 镜头 + Enable=On 时，持续把豁免属性 `0x04002b13` 置 1，并把有效成像区域 `0x1f24` 从当前模式的 DX 值改为 FX 值（照片 1→0，视频 5→4）；同时扩展 Status/Diagnostics 便于判定。

## 1. 需要哪些文件（精确到来源与落点）

| 文件 | 从哪来 | 放到哪 | 为什么 |
| --- | --- | --- | --- |
| `dxfx.wlm` | 本仓库 `dist/zf-dx-fx/dxfx.wlm`（10,391 B，SHA-256 `3ca54e1f81ed3395b370a0abed05fa876d43151e88508e3cc580c74a43502410`） | 卡（slot 0）`A:\FENESTRA\dxfx.wlm` | 插件本体；Fenestra 从 slot 0 的 `A:\FENESTRA\` 加载 `.wlm`。**不要改名** |
| Fenestra v1.0 Zf C3.01 卡启动环境 | 你已有的 Fenestra v1.0 Zf C3.01（`v1.0.0-zf-c301`）安装 | 卡 0 的 Fenestra 装载文件 | 运行时宿主；本仓库不含 Fenestra Core/Port，也不刷固件 |
| `DXFX.CFG`（**自动生成**） | 插件页切换 Enable 时写入 | 卡 `A:\FENESTRA\DXFX.CFG` | 记住 Enable 状态并跨重启恢复；缺失/损坏默认 Off |
| 文档 / 源码 / 证据 | 本仓库 `doc/zf-dx-fx/`、`source/zf-dx-fx/` | 不需要放卡 | 复核/回滚/复跑用 |

卡上 `A:\FENESTRA\` 下不要出现第二个 `dxfx*.wlm`。**升级 v1 → v2 前先删除旧 `A:\FENESTRA\dxfx.wlm` 再复制新文件**（同一文件名，确认大小变为 10,391 B）。

## 2. 怎么操作（编号步骤）

1. **准备/备份卡**：关机取卡，备份卡上 `A:\FENESTRA\`。删除旧版 `A:\FENESTRA\dxfx.wlm`；可选删除旧 `A:\FENESTRA\DXFX.CFG` 让 Enable 恢复默认 Off。
2. **复制插件**：把仓库 `dist/zf-dx-fx/dxfx.wlm` 复制为 `A:\FENESTRA\dxfx.wlm`；确认大小 10,391 B（SHA-256 `3ca54e1f…2410`）。
3. **先装 FX 镜头（或无镜头）插卡开机**：确认 Fenestra v1.0 与模块可启动。进入插件页 `FX Area with DX Lens`，确认 3 行：`Enable`（SWITCH：选后出现 Off/On 选择页）、`Status`、`Diagnostics`。记下初始文本（首次安装 Enable 应为 Off）。
4. **Off 基线（FX 镜头）**：保持 Enable=Off，记下 `Status` 预期 `attr=0 ex=1 m=0 a=0 p=0 v=4`（视频值 v 按实际；`m`/`a` 以实际为准），`Diagnostics err=0x0000`。
5. **插 DX 镜头，记录原厂 Off 状态**：关机装上 DX 镜头（Z 口 DX 或 FTZ + F 口 DX），开机，**不要开 Enable**。进入插件页记录完整 `Status`：
   - 预期 `attr` 非 0（1/2/3）、`ex=0`；
   - 照片模式：`m=0`，`a=1`（DX 3:2），`p=1`；视频模式：`m=1`，`a=5`（DX 16:9），`v=5`；
   - 记录原厂行为（强制 DX、FX 不可选或不可保持）。
6. **打开 Enable**：进入 `Enable` → 选 `On`。等 1–3 秒，回页面看 `Status` / `Diagnostics`：
   - 预期 `ex` 变为 `1`；`Diagnostics` 的 `fix` 增加，`err=0x0000`；
   - 若当前为照片模式：预期 `a` 从 1 变为 `0`，`afix` 增加；
   - 若当前为视频模式：预期 `a` 从 5 变为 `4`，`afix` 增加；
   - 记录完整文本。注意：**本插件不自动改 `p`/`v` 菜单显示值**，画幅仍要到相机菜单选 FX。
7. **核心判定（观察预览）**：Enable=On 后直接看实时取景：**画面范围是否从 DX 变为 FX 全幅**（DX 镜头 FX 四角可能发暗，这是预期）。同时记下 `Status` 里的 `a=` 与 `afix=`。
8. **照片测试**：进相机照片菜单 → 影像区域选 `FX`（若可选）。退出菜单后再进插件页看 `Status` 的 `p=` 与 `a=` 是否分别保持 FX（`p=0`、`a=0`）。拍 1 张 JPEG/RAW，确认写卡、无报错码；看照片视角是否为 FX。
9. **视频测试**：切到视频模式，进 `Status` 看 `m=`（应为 1）与 `a=`（Enable On 后应为 4）；进视频菜单选 FX，录 1–2 秒短片，确认可录/写卡；记录 `v=`（应为 4）与任何报错。
10. **关闭恢复**：仍在 DX 镜头下把 Enable 切 `Off`。等 1–3 秒，记 `Status`：`ex` 应回 0；`a` 应恢复到 DX 值（照片 1 / 视频 5）；`rs` 应增加；确认预览回到原厂 DX 范围。
11. **持久化（可选）**：Enable=On 关机重启（仍装 DX 镜头），确认 Enable 恢复 On、`a` 又为 FX 值、预览为 FX。
12. **回滚**：关机 → 取卡 → 删除 `A:\FENESTRA\dxfx.wlm`（及 `DXFX.CFG`）→ 重启。

## 3. 结果需要回填什么

### 必填项

1. **镜头型号**（Z 口 DX / FTZ + F 口 DX）与相机固件（应为 Zf C3.01）。
2. **各阶段完整 `Status` 文本**（含 `attr=`、`ex=`、`m=`、`a=`、`p=`、`v=`）：FX 镜头 Off；DX 镜头 Off（照片与视频各一）；DX 镜头 Enable On 后（1–3 s，照片与视频各一）；Enable Off 后。
3. **各阶段完整 `Diagnostics` 文本**（`fix=`、`afix=`、`rs=`、`err=0x....`），尤其 Enable On 后与 Off 后。
4. **预览判定**：Enable On 后实时取景是否真的变成 FX 全幅？（是 / 否 / 不确定；若有对比照片请附上 Enable Off 与 Enable On 各一张对照照。）
5. **照片测试**：菜单 FX 是否可选？选择后 `p` 与 `a` 是否保持 FX？拍摄是否成功写卡？是否报错（如 0x17）？
6. **视频测试**：`m` 是否为 1？`a` 是否变 4？视频画幅能否选 FX？能否录制写卡？
7. **关闭恢复**：`ex` 是否回 0、`a` 是否回 DX 值、`rs` 是否增加、预览是否回 DX。
8. **持久化**：`DXFX.CFG` 是否生成？重启后 Enable 与效果是否保持。

### 失败时还要补

- 屏幕截图或手抄：完整 `Status`/`Diagnostics` 文本、错误码；相机菜单/预览实际范围描述（是否只有预览错还是照片文件也 DX）；
- Fenestra 启动日志/模块管理页中 `dxfx` 状态（enabled / load error / phase）；是否出现 `FX_INTEGRITY`/`FX_CAPABILITY` 拒绝加载；
- 删除 `dxfx.wlm` 后是否恢复原厂；相机是否重启/卡死；装有其他哪些插件；卡格式（exFAT/FAT32）。

### 判定标准与下一步

| 观察结果 | 判定 | 下一步 |
| --- | --- | --- |
| Enable On 后 `ex=1`、`a` 变 FX 值（照片 0/视频 4）、`afix` 增加，**实时预览变 FX**；照片/视频拍摄成功；Enable Off 后 `ex=0`、`a` 回 DX 值且预览回 DX | **v2 真机通过** | 记录样张；继续测不同镜头/FTZ/持久化 |
| `ex` 变 1 但 `a` 保持 DX 值（照片 1/视频 5），`afix=0` 或 `err=0x31` | 有效区域属性写不进/被相机立即改回 | 回填 `m/a/afix/err`；下一步需代码级 hook（Z8 式站点 patch） |
| `a` 已变 FX 值但**预览仍 DX** | 说明实际取景裁切不由 `0x1f24` 属性读取驱动（或在更下游/已缓存） | 回填状态；下一步改为 hook Zf 对应 Z8 站点函数（`40e9f330` 视频画幅、`40e9f4b8` 照片画幅等）或读取入口 hook |
| `a` 在 DX/FX 值间来回跳 | 相机高频重写 `0x1f24`，100 ms 轮询追不上 | 回填截图/速度；立即 Enable Off 或删插件回滚；下一步改 hook |
| 照片通过但视频失败（或反之） | 单一模式键/值映射不匹配 | 回填对应模式 `m/a/p/v` 数与菜单表现；按模式修正映射 |
| Enable Off 后 `a` 不回 DX 值 | 恢复逻辑失败 | 回填 `err`/`rs`；重启可复位，后续修恢复逻辑 |
| 页面不出现 / 加载失败（`FX_INTEGRITY`/`FX_CAPABILITY`） | target/原像/descriptor 表校验不符或 UI 注册问题 | 删除插件恢复；回填 Fenestra 版本/日志/报错 |

### Diagnostics `err` 码

| err | 含义 |
| --- | --- |
| `0x0000` | 正常（最近一次修正/回读成功） |
| `0x0021` | 写了豁免 cell=1 但 getter 回读仍为 0——下一 tick 重试 |
| `0x0022` | 关闭恢复豁免 cell=0 后回读仍非 0 |
| `0x0031` | 有效区域 `0x1f24` 写 FX 值后回读不符（setter 与 direct cell 都失败） |
| `0x0032` | 关闭恢复 `0x1f24` DX 值后回读不符 |

（加载阶段若 target identity / getter setter 原像 / descriptor 表不匹配，模块直接返回 `FX_CAPABILITY` 或 `FX_INTEGRITY`，不会创建任务或写任何东西。）
