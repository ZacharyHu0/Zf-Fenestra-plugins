# zf-shutter-count — RUNBOOK（上机、判定、回填）

## 0. 需要哪些文件

| 文件 | 来源 | 放哪 | 为什么 |
| --- | --- | --- | --- |
| `zf-shutter-count.wlm`（3,368 B，sha256 `b4d11dbc…020efe0e`） | 本仓库 `dist/zf-shutter-count/` | 卡 slot 0：`A:\FENESTRA\zf-shutter-count.wlm` | 插件本体；文件名即模块 id，**不要改名** |
| 卡上旧的 `A:\FENESTRA\zf-shutter.wlm`（v1/v2） | 旧包 | **移出/删除** | 新旧同名模块会同时加载、列表出现重复条目 |

卡格式：exFAT（Fenestra v1.0 Zf 卡）。

## 1. 怎么操作

1. 完整关机，取出 slot 0 卡，备份 `A:\FENESTRA\`。
2. 从 `A:\FENESTRA\` 移出旧的 `zf-shutter.wlm`（如存在）。
3. 复制 `dist/zf-shutter-count/zf-shutter-count.wlm` 到 `A:\FENESTRA\zf-shutter-count.wlm`；核对大小 3,368 B（可选核对 SHA-256 = `b4d11dbc2cbe864601f5fbbe16b45a5ecaf6ad50577411372609a3b6020efe0e`）。
4. 插卡开机。`Setup → Fenestra → Modules` 确认列表出现 **`zf-shutter-count`**；若未启用则启用它并重启相机（启用/禁用需重启才生效）。
5. 重启后：`Setup → WonderLantern → zf-shutter-count`（列表条目名应为 `zf-shutter-count`），进入后页面标题 `zf shutter count`，应只有三行 + Back：
   - `Total` —— 总快门数（= 最近一张照片 EXIF ShutterCount / MakerNote 0x00A7）
   - `Mechanical` —— 机械快门数（= 照片 EXIF MechanicalShutterCount / MakerNote 0x0037）
   - `Electronic` —— Total − Mechanical
6. 按 OK 可立刻重读；页面每 1 秒自动刷新。拍一张照片后等 1–2 秒再看，Total 应 +1（机械快门拍摄时 Mechanical 也会 +1）。
7. 回滚：关机 → 取卡 → 删除 `A:\FENESTRA\zf-shutter-count.wlm` → 重启。

## 2. 结果需要什么（回填）

必填：

1. `Setup → WonderLantern` 里的条目名与 `Setup → Fenestra → Modules` 里的名称是否都是 `zf-shutter-count`；
2. 页面三行数值分别是多少（参考照片 DSC_2372.JPG 的期望值：Total 95422 / Mechanical 70532 / Electronic 24890）；
3. 拍一张后 Total 是否 +1；若是机械快门拍摄 Mechanical 是否 +1、Electronic 是否相应变化；
4. 页面是否只剩三行（Total / Mechanical / Electronic + Back），无其它行。

失败时还要补：

- 能否进入页面（黑屏 / 无响应 / 重启 / 报错）；哪一行不对；是否仍残留旧 `zf-shutter.wlm`；
- 截图或逐行文字；卡上 `A:\FENESTRA\` 的文件列表。

判定：

- 三行数值与照片 EXIF（0x00A7 / 0x0037）一致、Electronic = 差、拍摄后按预期变化 → 通过；
- 任一行显示 `n/a` → 回填是哪一行与该行数值（接口返回无效值或 Mechanical > Total）；
- 页面打不开 / 缺行 / 列表名不对 → 回填现象并重启，保留现场。

## 3. 当前状态

- **真机实测可用（2027-01-01 用户回报）**：三行版 v2（字节与 v3 完全相同）在 Nikon Zf C3.01 上实测可用。
- v3 仅改名（卡文件 / 模块 id / 列表名 → `zf-shutter-count`），QEMU 已复核列表名与页面；真机上改名后的列表名建议顺手确认（回填项 1）。
