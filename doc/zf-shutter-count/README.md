# zf-shutter-count v3（2027-01-01）— 功能与使用说明

**卡文件**：`zf-shutter-count.wlm`（3,368 B，SHA-256 `b4d11dbc2cbe864601f5fbbe16b45a5ecaf6ad50577411372609a3b6020efe0e`，目标 **Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01**）  
成品位置：[`../../dist/zf-shutter-count/zf-shutter-count.wlm`](../../dist/zf-shutter-count/zf-shutter-count.wlm) → 复制到卡上 `A:\FENESTRA\zf-shutter-count.wlm`（不要改名；模块 id 由文件名派生）  
**模块 id / 相机模块列表名称**：`zf-shutter-count`　　**设置页标题（根页面）**：`zf shutter count`  
**状态**：**真机实测可用（2027-01-01 用户回报）**。v3 的 `.wlm` 字节与实测通过的 v2 完全相同（同一 SHA-256），仅把卡文件名 / 模块 id / 菜单条目显示名称从 `zf-shutter` 改为 `zf-shutter-count`；改名后的列表名已在 QEMU 复核显示为 `zf-shutter-count`。

## 这是什么

Nikon Zf C3.01 的「机内实时快门次数显示」卡上插件（Fenestra v1.0 `--native` v4：单 EL1 常驻模块，无 EL0 异步加载器、无内嵌 companion blob）：

- 功能迁移自 [BCLWC/Z502-Patch](https://github.com/BCLWC/Z502-Patch) 的 *On-Camera Real Shutter Count (fwver)*（Z502 上是把 `SC:<次数>` 画在原厂「设定 → 固件版本」页底部，数值取 `0x40E9190C(0x4905)`）；本插件按用户选择改为 Fenestra 的 WonderLantern 独立插件页。
- 页面（`Setup → WonderLantern → zf-shutter-count`，标题 `zf shutter count`）只显示三行数字：
  - **Total** — 总快门释放次数（相机 CaptureData ID `0x4805`，与照片 EXIF MakerNote `0x00A7 ShutterCount` 同源）；
  - **Mechanical** — 机械快门次数（CaptureData ID `0x4804`；参考照片的机械快门数对应 EXIF MakerNote `0x0037 MechanicalShutterCount`）；
  - **Electronic** — 总 − 机械（插件内计算；任一侧无效或 Mechanical > Total 时显示 `n/a`）。
- 三行都是 ACTION 控件：按 OK 立即重读一次；另有 1 秒轮询自动刷新（数值/有效性变化才重发控件）。
- 数值读取：`uint32_t v = FUN_40e89f84(id)`（Zf C3.01 原厂 CaptureDataControl 读接口，纯读、无锁）；`!= 0x80000000 且 < 100000000` 视为有效（0 视为有效）。
- 模块不写固件、不写属性、不写卡文件；不安装任何原厂回调钩子（不会与 zf-batt-num 等抢渲染回调槽）。
- 目标 `zf-c301`（module identity `6891edd2…fe08`，`required=0x3f0000`，`entry_abi=2`，resident，`optimize z`）。
- 兼容性提示：v3 的卡文件名变为 `zf-shutter-count.wlm`；安装时请把旧的 `A:\FENESTRA\zf-shutter.wlm`（v1/v2）移出，避免新旧两个模块同时加载。

## 启用与页面

- **插件本身的启用 / 禁用**：`Setup → Fenestra → Modules` 中找到 `zf-shutter-count` 启用或禁用；**启用 / 禁用都需要重启相机才生效**（v4 是常驻 EL1 模块）。
- 启用并重启后：`Setup → WonderLantern → zf-shutter-count` 进入页面（标题 `zf shutter count`）：

```
zf shutter count
  Total        95422
  Mechanical   70532
  Electronic   24890
  Back
```

（上面是参考照片 DSC_2372.JPG 对应的数值：照片 MakerNote `0x00A7 = 95422`、`0x0037 = 70532`，电子 = 95422 − 70532 = 24890。）

## 使用流程图示（QEMU 截图）

以下截图来自 Fenestra v1.0 Zf C3.01 卡启动 QEMU 中的物理键导航复核（QEMU 界面语言为中文，夹具值为 94262 / 69845 / 24417，与真机数值无关）：

1. **Setup（设定菜单，扳手图标）**：可见 `Fenestra` 与 `WonderLantern` 入口。
   ![Setup 菜单](../../source/zf-shutter-count/evidence/qemu-v3-rename/setup.png)
2. **Setup → WonderLantern**：列表显示 **`zf-shutter-count`**，选中按 OK 进入页面。
   ![WonderLantern 列表显示 zf-shutter-count](../../source/zf-shutter-count/evidence/qemu-v3-rename/wl_list.png)
3. **插件页（标题 `zf shutter count`）**：三行 Total / Mechanical / Electronic + Back。
   ![插件页三行](../../source/zf-shutter-count/evidence/qemu-v3-rename/page.png)
4. **动态刷新**（v2 同字节证据）：GDB 改计数单元后页面自动跟变（Total 95000 / Mechanical 70000 / Electronic 25000）。
   ![动态跟变](../../source/zf-shutter-count/evidence/qemu-v2/after_poke_mech_70000.png)

## 取值来源（Zf C3.01 静态证据链摘要）

- 照片 EXIF MakerNote `0x00A7`（ShutterCount）由固件从「相机信息结构」`0xa046ab4e0 + 0x12f8`（`0xa046ac7d8`）写出；该字段在拍摄处由 `obj+0x2520` 填入，而 `FUN_40f4c7e8` 在快门释放时把 `CaptureData 0x4805 + 1` 写进 `obj+0x2520`。
- `CaptureData` 读接口 `FUN_40e89f84(0x4805)` → 单元 `0xa03e58e40`（u32）；`FUN_40e89f84(0x4804)` → 单元 `0xa03e58e3c`（u32）。
- 参考照片 DSC_2372.JPG（用户回传）MakerNote：`0x00A7 = 95422`（ShutterCount）、`0x0037 = 70532`（MechanicalShutterCount）；用户给出的数字 95422 / 70532 与之一致（机械 ↔ 0x4804 的映射以真机回填为最终闭环）。
- 详细证据链、函数地址、字节一致性检查（stock C3.01 / link84-gate / link84g-imenu3 三份 EG 一致）见 [`01-port-report.md`](01-port-report.md)。

## QEMU 验证与限制

- v2（三行版，字节同 v3）：页面 94262 / 69845 / 24417；改 0x4805→95000 → 95000 / 69845 / 25155；改 0x4804→70000 → 95000 / 70000 / 25000；改 0x4805=0x80000000 → Total n/a、Electronic n/a；恢复 → 94262 / 69845 / 24417；`ui_error=0`。
- v3（改名版）：`zf-shutter-count.wlm` 加载成功（`module_base 0xa1728c000`），WonderLantern 列表显示 `zf-shutter-count`，页面三行不变，`ui_error=0`。
- **QEMU 限制**：夹具计数是注入值；真实拍摄时 0x4805/0x4804 的自增路径（`0x40f4c7e8`）未在 QEMU 执行（已由真机实测覆盖）。
