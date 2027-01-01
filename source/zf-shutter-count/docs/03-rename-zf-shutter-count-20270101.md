# zf-shutter v3：改名 zf-shutter-count + 实测可用标注 + 仓库发布（2027-01-01）

承接 [`01-design-and-evidence-20270101.md`](01-design-and-evidence-20270101.md)（v1）、
[`02-v2-three-rows-20270101.md`](02-v2-three-rows-20270101.md)（v2 三行版）。

## 1. 用户 2027-01-01 指令

1. 插件实测可用（v2 三行版在 Nikon Zf C3.01 上实测通过）。
2. 插件文件名与菜单条目显示名称都改为 `zf-shutter-count`。
3. 推送到 <https://github.com/ZacharyHu0/Zf-Fenestra-plugins>，标注已实测可用。

## 2. 改名（id 由卡文件名派生）

- Fenestra v1.0：`src/module_manager.c filename()` 取卡文件去 `.wlm` 作模块 id，限长 31 字符
  （`FX_MODULE_ID_BYTES = 32`，`fx_service_name(id,32,0)`）；`zf-shutter-count` = 16 字符合法。
- `tools/build.py`：`--id zf-shutter-count`，默认输出 `build/zf-shutter-count/`。
- 产物 `zf-shutter-count.wlm`，**3,368 B，sha256 `b4d11dbc2cbe864601f5fbbe16b45a5ecaf6ad50577411372609a3b6020efe0e`**
  ——与 v2（`zf-shutter.wlm`）**逐字节相同**（`.wlm` 不嵌入 id；只有文件名/派生 id 变了）。
- WonderLantern 列表条目 / Fenestra Modules 列表名称随 id 变为 `zf-shutter-count`；页面标题仍 `zf shutter count`。
- 安装注意：卡上旧的 `zf-shutter.wlm`（v1/v2）必须移出，否则新旧两个模块会同时加载。

## 3. QEMU 复核（改名版，`evidence/qemu-20270101-v3-rename/`）

- 卡文件 `zf-shutter-count.wlm` 加载成功（`module_base 0xa1728c000`，`module_sha256 b4d11dbc…`）。
- WonderLantern 列表显示 **`zf-shutter-count`**（`wl_list.png`）；进入后页面标题 `zf shutter count`，三行
  Total 94262 / Mechanical 69845 / Electronic 24417（`page.png`）；结束状态 total=94262 mech=69845
  total_ok=1 mech_ok=1 ui_pending=0 ui_error=0。

## 4. 实测状态

- **真机实测可用**：用户 2027-01-01 回报「插件实测可用」——对应 v2 三行版，字节与 v3 完全相同
  （sha256 `b4d11dbc…020efe0e`）。
- v3 仅改名（卡文件名 / 模块 id / 列表名），QEMU 已复核列表名 `zf-shutter-count`；真机改名后的列表名可按
  RUNBOOK 回填项 1 顺手确认。

## 5. 交付与仓库

- 本地交付：`deliverables/zf-shutter-count-c301-v3-20270101/`（+ 同名 ZIP，sha256 `404ee8dc928052baed66c5057c82a79a8bfbd6e5160611f5c6978236a202e790`）。
- 旧交付作废：v1 目录/zip、v2 目录/zip 均加 `SUPERSEDED-已作废.txt`，zip 改名 `-superseded.zip`。
- GitHub：`ZacharyHu0/Zf-Fenestra-plugins` 新增 `dist/zf-shutter-count/`、`doc/zf-shutter-count/`、`source/zf-shutter-count/`
  与根 README 插件表一行（状态：真机实测可用 2027-01-01 用户回报）。
