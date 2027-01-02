# zf-dx-fx v3（2027-01-02）RUNBOOK

> 文档目录：[`doc/zf-dx-fx/`](README.md) · 功能说明：[`README.md`](README.md) · 移植报告：[`01-port-report.md`](01-port-report.md)
> 状态：**v3 = v2 机制（2027-01-02 用户真机确认有效）+ Status/Diagnostics 文本修复**；v3 离线构建 + 主机测试 + 包校验 PASS；**v3 未单独上机**（机制同 v2）。v1 真机反馈无效（菜单/图标 FX，预览仍 DX）。
> 已知未修问题（2027-01-02 用户反馈）：Enable=On + DX 镜头时选择图像区域 **1:1**，预览仍是 FX 完整 2:3；本版不改机制逻辑，需先用 v3 完整文本读出 `a=`、`p=` 定位（见 §3 补充项）。
> 插件行为一句话：装 DX 镜头 + Enable=On 时，持续把豁免属性 `0x04002b13` 置 1，并把有效成像区域 `0x1f24` 从当前模式的 DX 3:2/16:9 值改为 FX 值（照片 1→0，视频 5→4）；不处理 1:1（值 8）。

## 1. 需要哪些文件（精确到来源与落点）

| 文件 | 从哪来 | 放到哪 | 为什么 |
| --- | --- | --- | --- |
| `dxfx.wlm` | 本仓库 `dist/zf-dx-fx/dxfx.wlm`（10,907 B，SHA-256 `302acfa805a3a9b812151f7ac1f7835e33486174674294fee53469294c313d87`） | 卡（slot 0）`A:\FENESTRA\dxfx.wlm` | 插件本体；Fenestra 从 slot 0 的 `A:\FENESTRA\` 加载 `.wlm`。**不要改名** |
| Fenestra v1.0 Zf C3.01 卡启动环境 | 你已有的 Fenestra v1.0 Zf C3.01（`v1.0.0-zf-c301`）安装 | 卡 0 的 Fenestra 装载文件 | 运行时宿主；本仓库不含 Fenestra Core/Port，也不刷固件 |
| `DXFX.CFG`（**自动生成**） | 插件页切换 Enable 时写入 | 卡 `A:\FENESTRA\DXFX.CFG` | 记住 Enable 状态并跨重启恢复；缺失/损坏默认 Off |
| 文档 / 源码 / 证据 | 本仓库 `doc/zf-dx-fx/`、`source/zf-dx-fx/` | 不需要放卡 | 复核/回滚/复跑用 |

卡上 `A:\FENESTRA\` 下不要出现第二个 `dxfx*.wlm`。**升级旧版前先删除旧 `A:\FENESTRA\dxfx.wlm` 再复制新文件**（同一文件名，确认大小变为 10,907 B）。

## 2. 怎么操作（编号步骤）

1. **准备/备份卡**：关机取卡，备份卡上 `A:\FENESTRA\`。删除旧版 `A:\FENESTRA\dxfx.wlm`；可选删除旧 `A:\FENESTRA\DXFX.CFG` 让 Enable 恢复默认 Off。
2. **复制插件**：把仓库 `dist/zf-dx-fx/dxfx.wlm` 复制为 `A:\FENESTRA\dxfx.wlm`；确认大小 10,907 B（SHA-256 `302acfa8…3d87`）。
3. **先装 FX 镜头（或无镜头）插卡开机**：确认 Fenestra v1.0 与模块可启动。进入插件页 `FX Area with DX Lens`，确认 3 行：`Enable`（SWITCH：选后出现 Off/On 选择页）、`Status`、`Diagnostics`。记下初始文本（首次安装 Enable 应为 Off）。
4. **Off 基线（FX 镜头）**：保持 Enable=Off，记下 `Status` 预期 `attr=0 ex=1 m=0 a=0 p=0 v=4`（`m`/`a`/`p`/`v` 以实际为准），`Diagnostics` 预期 `fix=… afix=… rs=… err=0x0000`（计数以实际为准）。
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
11. **1:1 专项观测（已知未修问题）**：仍在 DX 镜头 + Enable=On 下，在相机「影像区域」菜单选 **1:1**；退出菜单后记录：
    - 完整 `Status`（尤其 `m=`、`a=`、`p=`、`v=`）与 `Diagnostics`（`fix=`/`afix=`/`rs=`/`err=`）；按静态证据，1:1 对应 `0x1f24=8`（4032×4032），若 `a=8` 但预览仍 2:3，说明预览还看别的属性；若 `a` 是 0/1，记录实际值；
    - 预览实际比例（应 1:1 方形 / 仍 2:3 FX / 其他）；拍 1 张，记录文件比例是否为 1:1；
    - **对照**：把 Enable 切 `Off`（或换 FX 镜头）重复选 1:1，记录预览、`p=`、`a=` 与照片比例，用于区分是否插件导致。
12. **持久化（可选）**：Enable=On 关机重启（仍装 DX 镜头），确认 Enable 恢复 On、`a` 又为 FX 值、预览为 FX。
13. **回滚**：关机 → 取卡 → 删除 `A:\FENESTRA\dxfx.wlm`（及 `DXFX.CFG`）→ 重启。

## 3. 结果需要回填什么

### 必填项

1. **镜头型号**（Z 口 DX / FTZ + F 口 DX）与相机固件（应为 Zf C3.01）。
2. **各阶段完整 `Status` 文本**（含 `attr=`、`ex=`、`m=`、`a=`、`p=`、`v=`）：FX 镜头 Off；DX 镜头 Off（照片与视频各一）；DX 镜头 Enable On 后（1–3 s，照片与视频各一）；Enable Off 后；**1:1 选择后（Enable On 与 Enable Off 对照）**。
3. **各阶段完整 `Diagnostics` 文本**（`fix=`、`afix=`、`rs=`、`err=0x....`），尤其 Enable On 后、Off 后、1:1 选择后。
4. **预览判定**：Enable On 后实时取景是否真的变成 FX 全幅？（是 / 否 / 不确定；若有对比照片请附上 Enable Off 与 Enable On 各一张对照照。）
5. **照片测试**：菜单 FX 是否可选？选择后 `p` 与 `a` 是否保持 FX？拍摄是否成功写卡？是否报错（如 0x17）？
6. **视频测试**：`m` 是否为 1？`a` 是否变 4？视频画幅能否选 FX？能否录制写卡？
7. **关闭恢复**：`ex` 是否回 0、`a` 是否回 DX 值、`rs` 是否增加、预览是否回 DX。
8. **1:1 专项**：Enable On/Off 下选择 1:1 时的 `m/a/p` 读数、预览是否方形、拍摄文件比例；FX 镜头 1:1 是否正常（可选对照）。
9. **持久化**：`DXFX.CFG` 是否生成？重启后 Enable 与效果是否保持。

### 失败时还要补

- 屏幕截图或手抄：完整 `Status`/`Diagnostics` 文本、错误码；相机菜单/预览实际范围描述（是否只有预览错还是照片文件也 DX）；
- Fenestra 启动日志/模块管理页中 `dxfx` 状态（enabled / load error / phase）；是否出现 `FX_INTEGRITY`/`FX_CAPABILITY` 拒绝加载；
- 删除 `dxfx.wlm` 后是否恢复原厂；相机是否重启/卡死；装有其他哪些插件；卡格式（exFAT/FAT32）；
- 若 `Status`/`Diagnostics` 文本被相机 UI 截断，请附实际可见的全部字符（不要补全猜测）。

### 判定标准与下一步

| 观察结果 | 判定 | 下一步 |
| --- | --- | --- |
| Enable On 后 `ex=1`、`a` 变 FX 值（照片 0/视频 4）、`afix` 增加，**实时预览变 FX**；照片/视频拍摄成功；Enable Off 后 `ex=0`、`a` 回 DX 值且预览回 DX | **v2 机制真机通过（已由用户 2027-01-02 确认照片 DX→FX；v3 仅显示修复）** | 继续补全其它画幅/镜头 |
| Enable On + DX 镜头选 1:1 后预览仍 FX 2:3 | **已知未修问题** | 回填 1:1 时 `a/m/p`（Enable On 与 Off 对照）与照片比例；按报告 §8.4 判定：若 `a` 被 v2 从 1 写回 0 则改映射，若 `a=8` 但预览不变则查别的属性/缓存，若 `a` 保持 0/1 则查相机为何不更新 0x1f24 |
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
