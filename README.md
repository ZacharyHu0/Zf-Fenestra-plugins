# Zf-Fenestra-plugins

[English version](README.en.md) ｜ [安装指南](#安装指南)

Nikon **Zf (C3.01)** 的 [Fenestra v1.0](https://github.com/ZacharyHu0/Fenestra/tree/v1.0.0-zf-c301)（tag `v1.0.0-zf-c301`，commit `be60ed0c`）卡上插件集合。

仓库分三个部分，每个插件在三边都有独立同名文件夹，按用途直接取用：

- **dist/** — 成品插件：拿起来就能上卡（`dxfx.wlm` 等）
- **doc/** — 功能与使用说明文档、移植报告、图片等
- **source/** — 源码、构建/验证脚本、证据

本仓库只放插件本体、源码、文档、构建/验证脚本与证据；**不包含** Nikon 固件、密钥或任何受保护归档。所有插件都是卡上加载的 `.wlm`，不刷写固件（框架安装见[安装指南](#安装指南)）。

> **卡格式提示**：卡必须是 **exFAT**——QEMU 只验证过 exFAT 路径；许多插件名称超过 Fenestra v1.0 的 FAT32 ≤8 字符短名规则（如 `zf-mf-conf.wlm`、`zf-batt-num.wlm` 等，FAT32 下长名会被 SFN 改写成带 `~` 的名字并被跳过）。

## 插件列表

| 插件 | 版本 | 功能 | 文档（doc） | 状态 |
| --- | --- | --- | --- | --- |
| [`zf-demo`](dist/zf-demo/zf-demo.wlm) | v1.0 upstream（10.5 KB） | 字符雨 / `wonderlantern` 动画演示（WonderLantern demo 页） | [README](doc/zf-demo/README.md) | **真机确认可用**（2026-12-30 用户回报） |
| [`zf-batt-num`](dist/zf-batt-num/zf-batt-num.wlm) | v2（2027-01-01；native v4；11.2 KB） | 电量数字显示：原电池图标旁叠加百分比数字；设置页 `zf battery percent num`（Display 开关、Refresh 五档并持久化） | [README](doc/zf-batt-num/README.md) · [RUNBOOK](doc/zf-batt-num/RUNBOOK.md) · [报告](doc/zf-batt-num/01-port-report.md) | **2026-12-31 用户真机确认** |
| [`zf-dx-fx`](dist/zf-dx-fx/dxfx.wlm) | v3（2027-01-02；10.7 KB） | FX Area with DX Lens：装 DX 镜头时允许 FX 画幅（卡文件 `dxfx.wlm`；v2 增加有效区域 0x1f24 覆写，v3 修复 Status/Diagnostics 显示） | [README](doc/zf-dx-fx/README.md) · [RUNBOOK](doc/zf-dx-fx/RUNBOOK.md) · [报告](doc/zf-dx-fx/01-port-report.md) | **v2 真机确认有效（2027-01-02）；v3 仅显示修复、未单独上机**；已知未修：选择 1:1 预览仍 FX 2:3 |
| [`zf-mf-conf`](dist/zf-mf-conf/zf-mf-conf.wlm) | v1（2027-01-01，lite；13.8 KB） | MF confirm for non-CPU lens：非 CPU 镜头手动对焦确认；配合原厂 MF subject detection（all/large/small/off），按对焦框颜色与左下角对焦提示快速合焦 | [README](doc/zf-mf-conf/README.md) · [RUNBOOK](doc/zf-mf-conf/RUNBOOK.md) · [报告](doc/zf-mf-conf/01-port-report.md) | **已实测可用**（2027-01-01 用户确认；AF 镜头 Pass-through、MF 镜头 Active） |
| [`zf-filmsim-hdf`](dist/zf-filmsim-hdf/zf-filmsim-hdf.wlm) | v12（2027-01-01；native v4；181.9 KB） | FilmSim HDF / Nikon Zf 胶片颗粒：3 风格光学 HDF（Weak/Medium/Strong）× Standard/Black Mist/White Mist；Grain 1–6 × Small/Medium/Large × Zf Exact/Sharp；处理主图与三张嵌入预览 | [README](doc/zf-filmsim-hdf/README.md) · [RUNBOOK](doc/zf-filmsim-hdf/RUNBOOK.md) · [报告](doc/zf-filmsim-hdf/01-port-report.md) · [v12 报告](doc/zf-filmsim-hdf/06-v12-preview-at-main-gate.md) | **真机确认可用**（2027-01-01）；已知限制：拍后处理期间无法打开图库、快连拍可能漏处理部分图像 |
| [`zf-ai-af`](dist/zf-ai-af/zf-ai-af.wlm) | v13（2027-01-01；native v4；115.7 KB） | AI AF Strategy v1：SubjectPolicy commit + Hook B1；`Sync AI AF to AF Box` 持久化开关（默认 Off，重启保留） | [README](doc/zf-ai-af/README.md) · [RUNBOOK](doc/zf-ai-af/RUNBOOK.md) · [报告](doc/zf-ai-af/01-port-report.md) | **2027-01-01 用户真机确认 v13** |
| [`zf-shutter-count`](dist/zf-shutter-count/zf-shutter-count.wlm) | v3（2027-01-01；native v4；3.3 KB） | 机内实时快门次数（页面 `zf shutter count`）：Total 总快门数 / Mechanical 机械快门数 / Electronic = Total − Mechanical；数据与照片 EXIF 同源 | [README](doc/zf-shutter-count/README.md) · [RUNBOOK](doc/zf-shutter-count/RUNBOOK.md) · [报告](doc/zf-shutter-count/01-port-report.md) | **真机实测可用**（2027-01-01 用户回报） |
| [`zf-focal-length`](dist/zf-focal-length/zf-focal-length.wlm) | v3（2027-01-02；native v4；9.5 KB） | Live focal length：实时焦距显示 + 定焦隐藏（`Hide on prime lens` 默认 On）；设置页 `focal length display` 两开关，选择存卡；无触点镜头显示已登记焦段 | [README](doc/zf-focal-length/README.md) · [RUNBOOK](doc/zf-focal-length/RUNBOOK.md) · [报告](doc/zf-focal-length/01-port-report.md) · [设计/验证](doc/zf-focal-length/02-design-and-verification.md) | **已实测可用**（2027-01-02 用户回报「实现了，成功」：定焦默认隐藏、变焦显示、重启记忆；v1 基础显示 2027-01-01 已确认） |

> 「插件」列的链接直达 `dist/` 下的成品 `.wlm`（卡上文件名即链接目标文件名，不要改名；`zf-dx-fx` 的卡文件名为 `dxfx.wlm`）。版本列括号末尾的 `xx.x KB` 为成品文件大小（按 1 KB = 1024 B 计）；完整字节数与 SHA-256 见各 `dist/<plugin>/VERSION.txt` 与 `SHA256SUMS.txt`。插件的安装、启用/禁用与删除见[安装指南](#安装指南)。

## 安装指南

本仓库只提供插件 `.wlm`。首次使用需先给 Nikon Zf 安装 **Fenestra v1.0** 框架：用 ZFlashKit 刷一次机身加载器（固件钩子），再把 `FENESTRA` 运行目录（含 Core 与 Port 文件）放到 SD 卡上。框架装好后，加装、更换或删除插件只需要操作 SD 卡。

### 准备

- **相机**：Nikon **Zf**，系统固件必须是官方 **C 3.01**（在 `MENU → 设置菜单（扳手）→ 固件版本` 核对）；其他版本不适用。
- **SD 卡**：全尺寸 SD 卡（主卡槽，非 microSD），日常启动用的卡必须为 **exFAT**（推荐）或 FAT32（仅适合 ≤8 字符短名的插件）。请先备份卡内照片与设置。
- **其他**：满电电池、读卡器、USB 数据线、电脑。
- **Fenestra v1.0 Zf 安装包**：从 [Fenestra v1.0 Zf C3.01 发布包](https://github.com/ZacharyHu0/Fenestra/releases/download/v1.0.0-zf-c301/Fenestra-v1.0-Zf-C3.01-SD.zip) 下载并解压。包内与本流程有关的文件：
  - `zf-fenestra-c301-loader.zplugin`：机身加载器（固件钩子），刷入一次；
  - `FENESTRA/BOOT.BIN`：Fenestra 核心（Core），放在 `FENESTRA/` 根目录；
  - `FENESTRA/PORTS/P_6891ED.BIN`：Zf C3.01 的 Port 文件；
  - `FENESTRA/zf-demo.wlm`：官方演示插件（可选）。
- **ZFlashKit**：从 [github.com/AnyZcam/ZFlashKit](https://github.com/AnyZcam/ZFlashKit) 下载（机身加载器刷入与卸载工具，支持 Windows 11 / macOS 12+）。

### 1. 用 ZFlashKit 刷入固件钩子（约 1 秒）

1. 打开 ZFlashKit，选择 **Zf**，按向导准备 ZFlashCore 服务卡（通过读卡器写入全尺寸 SD 卡；已有适用于 Zf 的 ZFlashCore 服务卡可直接使用）。
2. 相机关机，插入该卡和满电电池。按住 **i + 删除（垃圾桶）+ OK** 三键，把电源拨到 ON 进入服务模式；确认指示灯反复绿闪三次、停顿后，用 USB 数据线连接电脑。
3. 在 ZFlashKit 中选择 **Install → Choose File…**，选中解压目录中的 `zf-fenestra-c301-loader.zplugin`，核对机型、固件与检查结果，点击 **Start Install**，等待 **Plugin Installed**。刷写很快，**约 1 秒**即可完成。
4. 等工具确认安装并校验成功后再断开 USB；把电源拨到 OFF，取出电池和 SD 卡。

### 2. 把 Core 与 Port 文件放入 SD 卡

相机关机取卡，通过读卡器连接电脑。把解压出的**整个 `FENESTRA` 文件夹**复制到主 SD 卡（全尺寸 SD，slot 0）根目录；若卡上已有同名文件夹则合并，保留原有配置和虚拟 NVM。不要改文件名或目录层级，卡上应至少为：

```text
<SD 卡根目录>/
└── FENESTRA/
    ├── BOOT.BIN              # Core 核心文件（FENESTRA 根目录）
    ├── PORTS/
    │   └── P_6891ED.BIN      # Zf C3.01 的 Port 文件
    └── zf-demo.wlm           # 官方演示插件（可选）
```

安全弹出卡，插入 Zf 的**全尺寸 SD 卡槽**（主卡槽），装入电池后直接拨到 ON 正常开机（**不要**按服务模式组合键）。按 `MENU` 打开设置菜单（扳手图标），同时看到 **Fenestra** 和 **WonderLantern** 两个菜单项，即表示框架加载成功；若入口不全，先检查 `FENESTRA` 是否多套了一层文件夹。

### 3. 下载并放入插件

1. 在本仓库的 [`dist/<插件名>/`](dist/) 下找到需要的 `.wlm`，或直接点击上方[插件列表](#插件列表)「插件」列的链接下载。每个插件在 `doc/<插件名>/` 下有功能说明，多数还附 RUNBOOK 与报告。
2. 相机关机取卡，把 `<id>.wlm` 复制到卡上的 **`A:\FENESTRA\`**（与 `BOOT.BIN` 同级）。**不要改文件名**——模块 id 由文件名派生。
3. 同一功能只保留一个版本的文件（例如旧的 `zf-shutter.wlm`、`mf-conf.wlm` 等不要和新版放在一起），避免两个模块同时加载。
4. 文件名超过 8 个字符的插件必须放在 exFAT 卡上（FAT32 会把长名改成带 `~` 的短名并跳过该模块）。

### 4. 启用、关闭与删除插件

- **框架总开关**：`MENU → 设置菜单 → Fenestra → Enable`，设为 **On**（可能显示 `Next On`），等待保存完成后正常关机再开机。
- **启用 / 禁用单个插件**：在 `Fenestra → Modules` 中找到插件并启用或禁用，等待保存完成后正常关机再开机。多数插件需要重启后生效（例如常驻模块 `zf-batt-num`、`zf-shutter-count`）；个别插件例外，以各插件文档为准。插件自己的设置页在 `Setup → WonderLantern → <插件>`。
- **删除插件**：关机 → 取卡 → 删除 `A:\FENESTRA\<id>.wlm`（必要时一并删除该插件的 `.CFG`、偏好文件等配套文件）→ 插回卡开机。
- 各插件的具体操作与判定标准见 `doc/<插件名>/README.md` 与 `RUNBOOK.md`。

### 5. 禁用框架

- **临时停用（保留机身加载器）**：
  - 在 `Fenestra → Enable` 中设为 **Off**（或 `Next Off`）并重启：框架菜单仍在，但开机不加载任何插件。
  - 或把卡上的 `FENESTRA` 文件夹移走/重命名（或换一张没有 `FENESTRA` 文件夹的卡）再开机：机身加载器检测不到卡上运行文件，直接按官方原厂固件启动，表现与未修改的相机一致。可以用「带 `FENESTRA` 的卡 / 干净卡」两张卡物理切换是否启用框架和插件，避免重要拍摄时被打断。
- **彻底移除**：进入服务模式，用 ZFlashKit 卸载机身加载器（见下一节）。

### 6. 刷回官方固件

- **推荐：ZFlashKit 卸载 / Revert（约 1 秒）**：用 ZFlashCore 服务卡按上面第 1 节第 1–2 步进入服务模式并连接 ZFlashKit，点击卸载 / Revert 按钮恢复官方固件（ZFlashCore 在刷写前记录了被改动扇区的原始字节，可一键还原为官方固件）。完成后断开 USB、关机；建议把 SD 卡上的 `FENESTRA` 文件夹移走或删除。
- **备选：机内固件更新**：也可以用尼康相机原有的「固件版本 → 更新」方式，刷入官方 Zf C 3.01 固件恢复官方状态；无需服务模式，但速度比 ZFlashKit 慢。

## 目录结构

```text
Zf-Fenestra-plugins/
├─ dist/                      # 成品：拿起来就能上卡
│  └─ <plugin>/
│     ├─ <id>.wlm            # 复制到卡 A:\FENESTRA\<id>.wlm
│     ├─ VERSION.txt         # 版本/目标/SHA-256
│     └─ SHA256SUMS.txt
├─ doc/                       # 文档：功能、用法、报告、图片
│  └─ <plugin>/
│     ├─ README.md           # 功能与使用说明
│     ├─ RUNBOOK.md          # 上机步骤、判定标准、回填项
│     ├─ 01-port-report.md   # 移植/设计报告（证据链、风险）
│     └─ images/             # 截图、示意图等（如有）
└─ source/                    # 源码：构建、测试、证据
   └─ <plugin>/
      ├─ README.md
      ├─ PROGRESS.md
      ├─ src/                # 模块源码
      ├─ tools/              # 构建 / 主机测试 / 校验脚本
      └─ evidence/           # 构建收据、包校验、静态证据
```

## 常见问题

**1. 运行时拔出 SD 卡会怎么样？**

答：框架还会继续运行，但插件在读取卡内文件时可能出现意外情况，不建议在运行时拔卡。

**2. SD 卡不放入这些文件（我用电脑格式化了 SD 卡）会怎么样？**

答：正常使用，表现和未修改的官方固件一样。实际上可以借此准备两张卡——一张放相关文件、一张不放——通过换卡快速物理切换是否启用框架和插件，避免重要拍摄时因框架意外被迫中断。

**3. 出错了！应该怎么办？**

答：推荐按照以下顺序尝试：

1. 先关机，关机后等待 10 秒再开机（热启动）。
2. 如果关机开关无响应，尝试直接拔出电池后等待 5 秒，再次插入电池开机（冷启动）。
3. 如果依然有问题，而且最近更改了插件文件或者改动了 SD 卡相关文件，可以在 Fenestra 菜单中点击 **Clear virtual NVM**（清除虚拟 NVM）后再次尝试冷启动。
4. 如果依然有问题，再次检查文件是否齐全，重新下载安装相关文件。

如果问题可以复现，请[提交 Issue](https://github.com/ZacharyHu0/Zf-Fenestra-plugins/issues)，附上使用的相机与镜头、插件等相关信息、bug 触发条件、故障表现等；如果文字难以描述，可以上传图片或视频。

## 上游与溯源

- `zf-focal-length` 的功能参考 [QHXWL/zf-mods](https://github.com/QHXWL/zf-mods) 的 `docs/features/focal-length.md`（`29-focal-length`，main commit `1539d147…`）；Zf 模块为本仓库独立实现（本仓库不含上游固件补丁数据）。
- `zf-focal-length` v2 的定焦隐藏开关（Hide on prime lens）与镜头类别直读为本地扩展；镜头类别字段 0x1fb/0x1fc 的语义取自 stock Zf C3.01 EG 静态反汇编（原厂镜头名格式化函数），本仓库不含固件数据。
- Fenestra v1.0 Zf 基线：tag `v1.0.0-zf-c301`。
- `zf-dx-fx` 的功能语义参考 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/dx-fx`（main commit `6cd9846e…`，GPL-3.0-only）。
- `zf-filmsim-hdf` 的功能内核参考 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/filmsim-hdf`（main commit `6cd9846e…`，GPL-3.0-only）。
- `zf-ai-af` 的功能内核参考 [YCX81/z8-extended](https://github.com/YCX81/z8-extended) 的 `modules/ai-af`（main commit `6cd9846e854aca7760653dfca06279d20bd9af1d`，GPL-3.0-only）。
- `zf-shutter-count` 的功能参考 [BCLWC/Z502-Patch](https://github.com/BCLWC/Z502-Patch) 的 *On-Camera Real Shutter Count (fwver)*（GPL-3.0；仅功能与思路参照，Zf 模块为本仓库独立实现）。

## 许可

插件源码默认 GPL-3.0-only（各插件源码目录内附许可证/声明；见根目录 `LICENSE`）。
