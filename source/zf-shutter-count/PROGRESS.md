# zf-shutter-count — PROGRESS

> 本文件是本插件线（Zf 机内实时快门次数显示）的唯一入口。
> 设计与证据链：[`docs/01-design-and-evidence-20270101.md`](docs/01-design-and-evidence-20270101.md)（v1）、
> [`docs/02-v2-three-rows-20270101.md`](docs/02-v2-three-rows-20270101.md)（v2 三行）、
> [`docs/03-rename-zf-shutter-count-20270101.md`](docs/03-rename-zf-shutter-count-20270101.md)（v3 改名 + 实测可用 + 仓库发布）。

## 状态

- **v3（2027-01-01）当前交付，已实测可用**：Fenestra v1.0 native v4 插件页 `Setup → WonderLantern → zf-shutter-count`
  （页面标题 `zf shutter count`），显示三行：**Total**（总，0x4805）/ **Mechanical**（机械，0x4804）/ **Electronic**（总 − 机械）。
  用户 2027-01-01 回报「插件实测可用」（对应 v2 三行版，字节与 v3 完全相同，sha256 `b4d11dbc…020efe0e`）；
  v3 仅把卡文件名 / 模块 id / 菜单条目名称改为 `zf-shutter-count`，QEMU 复核列表名与页面 PASS。
- v1（单行 + 对话框）、v2（三行，旧文件名 `zf-shutter.wlm`）已被 v3 取代（旧交付已标 `SUPERSEDED-已作废.txt`，旧 zip 改名 `-superseded.zip`）。

## 当前迭代

- **版本**：v3（2027-01-01）
- **模块 id / 卡文件名 / 列表名称**：`zf-shutter-count` / `zf-shutter-count.wlm` / `zf-shutter-count`
- **根页面标题**：`zf shutter count`
- **交付**：`deliverables/zf-shutter-count-c301-v3-20270101/`（同名 ZIP `deliverables/zf-shutter-count-c301-v3-20270101.zip`，sha256 `404ee8dc928052baed66c5057c82a79a8bfbd6e5160611f5c6978236a202e790`）
  - `FENESTRA/zf-shutter-count.wlm`（3,368 B，sha256 `b4d11dbc2cbe864601f5fbbe16b45a5ecaf6ad50577411372609a3b6020efe0e`）
  - `VERSION.txt`、`README.txt`（安装/回填：注意移出旧 `zf-shutter.wlm`）、`SHA256SUMS.txt`
- **源码 / 构建**：`src/zf_shutter.c`、`tools/build.py`（`--id zf-shutter-count`）
  （`python plugin/zf-shutter-count/tools/build.py --fenestra-src tmp/fp-src/fenestra-v1.0`）
- **QEMU 证据**：`evidence/qemu-20270101-v3-rename/`（当前）、`evidence/qemu-20270101-v2/`、`evidence/qemu-20270101/`（历史）
- **GitHub**：已推送到 `ZacharyHu0/Zf-Fenestra-plugins`（`dist/zf-shutter-count/`、`doc/zf-shutter-count/`、`source/zf-shutter-count/` + 根 README 插件表；标注真机实测可用）。
- **来源功能**：BCLWC/Z502-Patch 的 "On-Camera Real Shutter Count (fwver)"。

## 已完成

| 能力 | 证据 |
|---|---|
| Zf 取值来源：`0x40e89f84(0x4805)` = EXIF 0x00A7 总快门数（静态链路）；`0x4804` 疑为 EXIF 0x0037 机械快门数（数值旁证，待回填闭环） | `docs/01-design-and-evidence-20270101.md` §2、`docs/02-v2-three-rows-20270101.md` §2 |
| 参考照片 DSC_2372.JPG 只读解析：MakerNote 0x00A7=95422、0x0037=70532 | `docs/02-v2-three-rows-20270101.md` §2 |
| 三份 EG（stock C3.01 / link84-gate / link84g-imenu3）取值函数与相关表字节一致 | `docs/01-design-and-evidence-20270101.md` §2.3 |
| v2 三行页面（Total / Mechanical / Electronic，无对话框）+ QEMU 动态验证 | `evidence/qemu-20270101-v2/` |
| **v2 三行版真机实测可用**（用户 2027-01-01 回报「插件实测可用」） | `docs/03-rename-zf-shutter-count-20270101.md` §4、本文件「上机状态」 |
| v3 改名 `zf-shutter-count`（卡文件 + id + 列表名；字节与 v2 相同）+ QEMU 复核列表名 | `evidence/qemu-20270101-v3-rename/` |
| v3 交付包 + 旧版作废标记 + GitHub 仓库发布 | `deliverables/zf-shutter-count-c301-v3-20270101/`、`docs/03-…` §5 |

## 未完成

1. 真机上改名后的列表条目名 / Modules 名称 `zf-shutter-count` 的确认（QEMU 已见；`docs/03` 回填项 1）。
2. `0x4804 ↔ EXIF 0x0037` 映射的最终闭环（真机三行回填 95422 / 70532 / 24890）。

## 下一步

1. 上机 v3：移出旧 `A:\FENESTRA\zf-shutter.wlm` → 放 `A:\FENESTRA\zf-shutter-count.wlm` → 开机 → 确认列表名 `zf-shutter-count` 与三行数值。
2. 回填后更新本文件「上机状态」与 `docs/03` §4。

## 上机状态

- **v2 三行版（sha256 `b4d11dbc…020efe0e`，旧文件名 `zf-shutter.wlm`）**：**真机实测可用**（用户 2027-01-01 回报「插件实测可用」）。
- **v3 改名版（`zf-shutter-count.wlm`，与 v2 同字节 `b4d11dbc…`）**：字节同已实测的 v2；改名后的列表名 QEMU 复核 PASS；真机改名版未单独跑回填。
- v1（sha256 `c77e5f2d…e9248238`）：已作废。
- 本轮无相机连接、无 PTP、无刷写（仅本地构建、QEMU 验证与 git 推送）。
