# zf-vpmods — 源码、构建与证据（Draft PR / v2.5）

把 QHXWL/zf-mods v0.5.8-beta2 的 Video + Photo（mask03：base-essentials + photo-shooting + video-log）移植为 Fenestra v1.0（tag v1.0.0-zf-c301）Zf C3.01 原生常驻模块 zfvpmods.wlm + 3 个 FNOR 覆盖包。

- 成品：[../../dist/zf-vpmods/](../../dist/zf-vpmods/)（zfvpmods.wlm + zfvpmods-shared/video/photo.nor）
- 使用说明（含已知问题）：[../../doc/zf-vpmods/README.md](../../doc/zf-vpmods/README.md)
- 上机步骤/验收：[../../doc/zf-vpmods/RUNBOOK.md](../../doc/zf-vpmods/RUNBOOK.md)
- 移植与验证报告：[../../doc/zf-vpmods/01-port-report.md](../../doc/zf-vpmods/01-port-report.md)
- 状态：**Draft PR / 迁移进行中** — 目标是完成 zf-mods 照片（photo-shooting）与视频（video-log）功能的完整迁移；已真机只读回读验证补丁字节（v2.5 statics + 19 VA 样本全匹配），但仍有 3 项已复现未修缺陷（faster H+ 17fps、C15/C30 RAW+速度对、关机再开机挂起+设置不持久）与 1 项结构风险（00-platform 被裁的潜在影响），修完前仅作验证用。

## 目录

- src/：模块与策略源码
  - fenestra_native.c：native v4 入口、任务环、Phase V 校验、cave/blank/main/existing 页安装、页面池、UI、钩子安装、LIVE_DATA 处理；
  - zfvp_policy.c/.h：FNOR 解析、错误码 1..21、b 编码/分支判断、页工具、cave 窗口判定（ZFVP_CAVE_LO=0x408d3ef0、ZFVP_CAVE_HI=0x40c00000）；
  - zfvp_sha256.c/.h：SHA-256；
  - shadow_pages.h：生成的 11 空白页 + 2 hook 页 + 5 条 page patch 表（来自 tools/build_assets.py 对 v2.5 资产生成的结果；v2.5 资产实际使用的就是这一份）；
  - zfvp_testcfg.h：变体默认配置（full，UI 版本 2.5.0）。
- tools/：构建与验证脚本
  - build_assets.py：把 zf-mods 内嵌库（banks/base-essentials、banks/photo-shooting、banks/video-log、glue/mask_03）转换成 3 个 FNOR v2 文件 + shadow_pages.h + build_receipt.json；支持 --drop-feature（本版用 --drop-feature 00-platform --drop-feature 22-battery）；
  - build_plugin.py：用 Fenestra host/build_sdk_module.py 构建 zfvpmods.wlm；强制从 assets 目录复制 shadow_pages.h 进构建源目录（修 2.3 漂移）；变体 full/t1/t2/t3；
  - verify_assets.py：独立校验 FNOR 头/目标/payload SHA/原像 SHA/排序/非重叠/protected 字节与页级重叠；
  - verify_module.py：包校验、ELF 与 rodata 表校验（5 page patch / 5 stock 原字 / 11 空白页哈希）、反汇编约束、host_test 编译运行；
  - host_test.c：宿主单测（v2.5 为 111 tests PASS）；
  - runtime_cave_orig.json：cave 窗口 [0x408d3ef0,0x40c00000) 真机运行期原像覆盖（真机 0xFF+稀疏位，stock 文件为 0x00）；
  - package_deliverable.py：打包本地交付目录（卡文件 + VERSION/SHA256SUMS + evidence）。
- docs/：01-port-analysis.md（早期移植分析，含 §6 28-localization 更正）；
- evidence/：
  - assets_build_receipt.json（v2.5 资产构建收据；含 dropped_owners 00-platform:20、22-battery:18 与各文件 sha256；本机绝对路径已替换为 `<workspace>`，原收据哈希记在 `public_copy`）；
  - module_build_receipt.json（模块构建收据；同上路径归一化）；
  - verify_receipt.json（verify_module 输出，PASS/111 tests）；
  - qemu_v25vid.json（QEMU v25vid：按键到录制规格页，rc=0、无异常、statics 与截图证据）；
  - realhw_v25.json（真机只读回读：单会话 diagnostics+heap 7 MB+19 VA 样本+22-battery 10 落点 stock 比对，全匹配）；
  - source-hashes-lf.json（仓库 LF 快照与本地构建收据的源码哈希映射；标出仅换行符不同或构建期生成的文件）；
  - public-rebuild-check.json（用仓库 LF 快照的 src + tools/build_plugin.py 重建，产出与 dist/zf-vpmods/zfvpmods.wlm 逐字节一致）。

## 构建前置（不随本仓库提供）

本目录不包含以下依赖；构建前需自备：

1. Fenestra v1.0 源码树（tag v1.0.0-zf-c301；提供 `host/build_sdk_module.py` 与 `host/nor_file.py`；脚本按原工作目录布局 `../tmp/zf-c64-slots-work/fenestra-v1` 作默认值，可用 `--fenestra-src` 覆盖）；
2. zf-mods v0.5.8-beta2 源码（含 `app/embedded/zf-mods-library.zfm` 与 `scripts/library/features`；脚本默认按原布局 `../tmp/zf-mods-src`，可用 `--zf-mods-src` 覆盖）；
3. Nikon Zf C3.01 原厂 EG 文件（79,144,341 B，sha256 `6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08`；脚本默认按原布局 `../tmp/zf-c64-slots-work/inputs/EGZF301_stock.bin`，可用 `--stock-eg` 覆盖）；
4. 工具链：Python 3.10、clang/llvm-objdump/llvm-nm/llvm-readelf（Windows llvm 或 WSL 均可）。

## 重建 v2.5 的命令（从仓库根目录运行，按实际路径替换 `<out>` / `--fenestra-src` 等）

    python source/zf-vpmods/tools/build_assets.py --zf-mods-src <zf-mods> --fenestra-src <fenestra-v1> --stock-eg <stock EG> --drop-feature 00-platform --drop-feature 22-battery --output <out>/assets
    python source/zf-vpmods/tools/build_plugin.py --variant full --fenestra-src <fenestra-v1> --assets-dir <out>/assets --output <out>/module --overwrite
    python source/zf-vpmods/tools/verify_assets.py <out>/assets
    python source/zf-vpmods/tools/verify_module.py --fenestra-src <fenestra-v1> --stock-eg <stock EG> --module-dir <out>/module --assets-dir <out>/assets --wlm-name zfvpmods.wlm --out <out>/verify_receipt.json

（本仓库 `src/` 为 LF 归一化快照，`shadow_pages.h` 与 `package_deliverable.py` 与本地原工作副本仅差换行符；见 `evidence/source-hashes-lf.json` 与 `evidence/public-rebuild-check.json`。）

## 许可与溯源

- 上游：QHXWL/zf-mods v0.5.8-beta2（GPL-3.0），mask03 补丁集（banks/base-essentials + photo-shooting + video-log + glue/mask_03）；本仓库的 .nor 是上游补丁字节的 FNOR 封装（含从 Nikon Zf C3.01 EG 派生的拷贝/补丁字节）。
- 框架：Fenestra v1.0.0-zf-c301（commit be60ed0cbd80f2053021be73543f084c648e437e）。
- 源码 GPL-3.0-only（见仓库根 LICENSE）；不含任何密钥。
- 详见 [PROGRESS.md](PROGRESS.md) 与 [docs/01-port-analysis.md](docs/01-port-analysis.md)。
