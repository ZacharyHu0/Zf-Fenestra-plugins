# zf-dx-fx PROGRESS

## 状态
**v3 已发布（2027-01-02）**：v2 机制已被用户真机确认有效 + Status/Diagnostics 文本拼接修复；v3 离线构建/主机单测/包校验/静态证据 PASS，**v3 仅显示改动、未单独上机**。已知未修问题：Enable=On + DX 镜头选图像区域 1:1 时预览仍 FX 2:3，待用 v3 完整文本读数定位。

## 当前迭代
- 版本：`zf-dx-fx v3（2027-01-02）`
- 成品：`dist/zf-dx-fx/dxfx.wlm`（10,907 B，SHA-256 `302acfa805a3a9b812151f7ac1f7835e33486174674294fee53469294c313d87`）
- 文档：`doc/zf-dx-fx/`（README / RUNBOOK / 01-port-report 含 §7 v2 修正、§8 v2 真机确认 + v3 显示修复 + 1:1 新问题）
- 源码/证据：`source/zf-dx-fx/`（v3 evidence 在 `evidence/v3-20270102/`）
- 目标：Fenestra v1.0 tag `v1.0.0-zf-c301` / Nikon Zf C3.01（identity `6891edd2…fe08`）
- 模块 id：`dxfx`（卡文件 `dxfx.wlm`，复制到 `A:\FENESTRA\dxfx.wlm`）

## 已完成
- v1 静态分析（保留在报告 §1–§6 与 `evidence/`）：Z8 dx-fx 语义、Zf 属性对 `0x04002b0c/0x04002b13`、descriptor cell、getter/setter 原像、guard 引用等。
- **v1 真机反馈记录（2027-01-02）**：真 DX 镜头启用 v1 后菜单可选 FX、菜单与实时预览图标 FX，但实际预览仍 DX → v1 仅改菜单/图标层，实际取景裁切未变；v1 作废。
- **v2 机制与离线验证（2027-01-02）**：
  1. Enable=On 时无条件保持豁免 cell `0x04002b13=1`；关闭时 DX 镜头仍在则恢复 0。
  2. 覆写有效区域属性 `0x1f24` cell `0xa03e5c248`：读模式 `0x1f8c`（0 照片/1 视频），照片 DX 1→FX 0、视频 DX 5→FX 4；先调原厂 setter `0x410a205c`，回读不符则直接写 cell；关闭时恢复 DX 值。
  3. Status 增加 `m=`、`a=`；Diagnostics 增加 `afix=`；错误码 `0x31/0x32`。
  4. 加载时校验 setter 原像与 `0x1f24` descriptor 表项/type/cell。
- **v2 真机确认（2027-01-02 用户反馈）**：v2 实测成功、有效；DX 镜头 + Enable=On 后实时预览变为 FX（对 DX 3:2 流程有效）。
- **v2 文本显示 bug 定位**：`text_u32`/`text_hex4` 调 `text_set`（从头覆盖）导致 Status 最终只剩最后的 `v` 值、Diagnostics 只剩 `err` 四位十六进制 ⇒ 实机 `Status 4` 是 `v=4`（不是 `attr=4`），`Diag 0000` 是 `err=0x0000`；见报告 §8.2。
- **v3 修正**：新增共享 `src/dxfx_text.h`（追加写 + `dxfx_format_status`/`dxfx_format_diag`），`dxfx.c` 与 `host_test.c` 共用；新增完整文本格式断言（旧覆盖行为下失败、修复后 PASS）；机制代码未改。
- **v3 离线构建/验证 PASS**：`evidence/v3-20270102/build_receipt.json`、`module.json`、`package-verify.json`、`host-test.txt`、`effective-area-evidence.json`（含 row8 4032×4032 1:1）、`zf-eg-evidence.json`。
- 静态证据：geometry 表 row0=6048×4032 FX3:2、row1=3984×2656 DX3:2、row4=6048×3400 FX16:9、row5=3984×2240 DX16:9、row8=4032×4032 1:1；`0x1f24` 在 `4041ec6c` 等多处直接作为 `0x4102c31c` 行号。
- 已定位 Zf 对应 Z8 站点函数：Z8 `0x40ED8F74` ↔ Zf `0x40e9f330`（站点 3 `0x40e9f368`），Z8 `0x40ED90D0` ↔ Zf `0x40e9f4b8`（站点1 对应 `0x40e9f594`），以及同类 `0x40e9f1e0`；v2/v3 暂未使用，留作后续代码 hook 备选。

## 未完成
- **已知未修问题（2027-01-02 用户反馈）**：Enable=On + DX 镜头选图像区域 1:1 时预览仍是 FX 完整 2:3；原因待 v3 读数定位（报告 §8.4）。
- **v3 真机显示验证**：相机 UI 行宽能否完整显示 `attr= ex= m= a= p= v=`（30 字符）与 `fix= afix= rs= err=0x....`（31 字符）；v3 未单独上机。
- 1:1 / 16:9 等非 3:2 画幅在 DX 镜头 + 插件下的行为未确认；若属性路线不够，需做 native v4 代码 hook（Z8 式站点 patch：`40e9f330` / `40e9f4b8` 等），需解决代码内存可写性与 trampoline 放置。
- 未跑 QEMU/Unicorn；全局豁免标志对 PTP/capture 校验的影响仍未在真机确认。

## 下一步
1. 上机 v3：按 `doc/zf-dx-fx/RUNBOOK.md` 记录各阶段完整 `Status` 与 `Diagnostics`；重点做 **1:1 专项**：DX 镜头 Enable On 选 1:1 时读 `a=`、`p=`、`m=`，并做 Enable Off / FX 镜头 1:1 对照。
2. 回填 RUNBOOK §3；若 `a` 被 v2 从 1 写回 0 则扩展映射；若 `a=8` 预览仍不变则查其它属性/缓存；若 `a` 保持 0/1 则查明相机为何不把 1:1 写入 `0x1f24`，必要时走代码 hook。

## 上机状态
- v1 已真机否定（2027-01-02：菜单 FX、预览仍 DX）。
- v2 已真机确认有效（2027-01-02 用户反馈：DX→FX 预览生效）；v2 文本显示 bug 已定位。
- v3 未单独上机（机制同 v2，仅显示修复）；v3 离线验证 PASS。
- 已知未修：1:1 预览仍 FX 2:3（2027-01-02 用户反馈）。
