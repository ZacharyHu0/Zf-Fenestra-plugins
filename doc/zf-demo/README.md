# zf-demo（Fenestra v1.0 官方 demo）

**卡文件**：`zf-demo.wlm`（10,759 B，SHA-256 `003f4fc81de24a63558ba0453c5bda58afe4e646236b0334a59e7e7f83307dc3`，原样收录自 Fenestra v1.0 tag `v1.0.0-zf-c301` 的 `modules/demo/zf-demo.wlm`）  
成品位置：[`../../dist/zf-demo/zf-demo.wlm`](../../dist/zf-demo/zf-demo.wlm) → 复制到卡上 `A:\FENESTRA\zf-demo.wlm`  
**状态**：上游官方 demo 原样收录，未修改；针对 `zf-c301` target identity 的 `validate_package` PASS（entry_abi=1）；**未在真机验证**。

## 功能

- Fenestra v1.0 官方 EL0 demo 模块（WonderLantern 演示）：在 1280×800 画面绘制字符雨，周期性把字符聚成 `wonderlantern` 字样再散开，画面角落显示 `FENESTRA / WONDERLANTERN` 与 `BACK: MODULES`。
- 源码来自上游 Fenestra tag `v1.0.0-zf-c301` 的 `modules/demo/`（`module.c` / `sdk.c`）；本仓库不镜像该源码，见 [`../../source/zf-demo/README.md`](../../source/zf-demo/README.md)。

## 用法

1. 把 `dist/zf-demo/zf-demo.wlm` 复制到卡 slot 0 的 `A:\FENESTRA\zf-demo.wlm`（不要改名）。
2. 在 Fenestra 模块列表（WonderLantern）中启用/打开 `zf-demo` 页面，即可看到字符雨动画；按返回回模块列表。
3. 回滚：删除 `A:\FENESTRA\zf-demo.wlm` → 重启。
