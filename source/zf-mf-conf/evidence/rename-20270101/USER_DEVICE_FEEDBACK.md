# 用户真机反馈（2027-01-01）

来源：用户对话原话（非本会话机器收据）：

> 实测一切正常工作。如果选择启用插件，在Status行，AF镜头会显示passthrough，MF镜头会显示Active。

- 对应构建：`mf-lite.wlm`（14,172 B，SHA-256 `dcbf8e95fc1c1e95100db4560c9762996e9fb50f0892b0d48d3b5e6ab8cd45cc`），与当前交付改名版 `zf-mf-conf.wlm`（14,180 B，SHA-256 `40753807e8118d83fb82688a2233f8825f3c6511dded1aff2cf9685758bef841`）只差模块 id、卡文件名、页面标题。
- 用户同时给出一句功能说明（写入 README/仓库）：兼容 photo shooting menu 中原厂自带的 MF subject detection 功能，可设置为 all / large / small / off；两者配合可以自动抓取对焦目标，并根据对焦框颜色和左下角的对焦提示，高效地手动合焦。
- 证据等级：用户实机口述反馈；本会话 QEMU 收据只覆盖 QEMU 行为，不并入此条。
