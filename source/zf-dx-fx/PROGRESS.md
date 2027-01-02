# zf-dx-fx PROGRESS

## 状态
**v2 候选，真机未验证**。v1（2026-12-31）真机反馈无效：装真 DX 镜头启用后菜单/图标显示 FX，但实时预览实际仍 DX；v1 结论作废，v2 已替换 dist 文件。离线构建 + 主机测试 + 包校验 PASS。

## 当前迭代
- 版本：`zf-dx-fx v2（2027-01-02）`
- 成品：`dist/zf-dx-fx/dxfx.wlm`（10,391 B，SHA-256 `3ca54e1f81ed3395b370a0abed05fa876d43151e88508e3cc580c74a43502410`）
- 文档：`doc/zf-dx-fx/`（README / RUNBOOK / 01-port-report 含 §7 v2 修正）
- 源码/证据：`source/zf-dx-fx/`（v2 evidence 在 `evidence/v2-20270102/`）
- 目标：Fenestra v1.0 tag `v1.0.0-zf-c301` / Nikon Zf C3.01（identity `6891edd2…fe08`）
- 模块 id：`dxfx`（卡文件 `dxfx.wlm`，复制到 `A:\FENESTRA\dxfx.wlm`）

## 已完成
- v1 静态分析（保留在报告 §1–§6 与 `evidence/`）：Z8 dx-fx 语义、Zf 属性对 `0x04002b0c/0x04002b13`、descriptor cell、getter/setter 原像、guard 引用等。
- **v1 真机反馈记录（2027-01-02）**：真 DX 镜头启用 v1 后菜单可选 FX、菜单与实时预览图标 FX，但实际预览仍 DX → v1 仅改菜单/图标层，实际取景裁切未变。
- **v2 修正（源码已完成，待真机验证）**：
  1. Enable=On 时无条件持续保持豁免 cell `0x04002b13=1`（预置，避免镜头插入竞态）；关闭时 DX 镜头仍在则恢复 0。
  2. 覆写有效区域属性 `0x1f24` cell `0xa03e5c248`：读模式 `0x1f8c`（0 照片/1 视频），照片 DX 1→FX 0、视频 DX 5→FX 4；先调原厂 setter `0x410a205c`，回读不符则直接写 cell；关闭时恢复 DX 值。
  3. Status 增加 `m=`、`a=`；Diagnostics 增加 `afix=`；错误码 `0x31/0x32`。
  4. 加载时校验 setter 原像与 `0x1f24` descriptor 表项/type/cell。
- 静态证据：`evidence/v2-20270102/effective-area-evidence.json`（0x1f24/0x1f8c descriptor 与几何表行 0=6048×4032、1=3984×2656、4=6048×3400、5=3984×2240 PASS）。
- 已定位 Zf 对应 Z8 站点函数：Z8 `0x40ED8F74` ↔ Zf `0x40e9f330`（站点 3 `0x40e9f368`），Z8 `0x40ED90D0` ↔ Zf `0x40e9f4b8`（站点1 对应 `0x40e9f594`），以及同类 `0x40e9f1e0`；v2 暂未使用，留作下一版代码 hook 备选。
- 构建/验证 PASS：`evidence/v2-20270102/build_receipt.json`、`module.json`、`package-verify.json`、`host-test.txt`。

## 未完成
- **v2 真机验证**：预览是否真的变 FX；照片/视频拍摄；关闭恢复；持久化。
- 若 v2 无效/仍预览 DX：需做 native v4 代码 hook（Z8 式站点 patch：`40e9f330` / `40e9f4b8`，及其它 route/PTP/前端路径），需解决代码内存可写性与 trampoline 放置。
- 未跑 QEMU/Unicorn；全局豁免标志对 PTP/capture 校验的影响仍未在真机确认。

## 下一步
1. 按 `doc/zf-dx-fx/RUNBOOK.md` 上机：记录各阶段 `Status` 的 `attr ex m a p v` 与 `Diagnostics` 的 `fix afix rs err`，重点看 Enable On 后 `a` 是否变 FX 值以及预览是否变 FX。
2. 回填 §3 必填项；若 `a` 未变或预览仍 DX，按判定表进入代码 hook 方案。

## 上机状态
**v1 已真机否定（2027-01-02 反馈：菜单 FX、预览仍 DX）；v2 未验证**（`physical_qualified=false`）。
