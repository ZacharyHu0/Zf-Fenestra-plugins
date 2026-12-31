# zf-batt-num v2 移植/设计报告（2027-01-01）

## 1. 摘要与身份

| 项 | 值 |
| --- | --- |
| 插件 id / 相机模块列表名称 | `zf-batt-num`（由卡文件名派生，11 字符 ≤15） |
| 卡文件 | `FENESTRA/zf-batt-num.wlm`（`dist/zf-batt-num/zf-batt-num.wlm`） |
| 设置页标题（根页面 label） | `zf battery percent num` |
| 大小 / SHA-256 | 11,492 B / `2dd1a7c42403c6d889ad8a2999df48da55d90ef26176fdecaf2e24e63c0a2f92` |
| 目标 | Fenestra v1.0.0-zf-c301（tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e`）/ Nikon Zf C3.01 |
| 模块头 | `target=zf-c301`，module identity `6891edd2…fe08`，`required=0x3f0000`，`entry_abi=2`，`optimize=z`，resident |
| 构建方式 | Fenestra v1.0 `host/build_sdk_module.py --native --id zf-batt-num --target zf-c301 --required 0x3f0000 --optimize z` |
| 真机状态 | 逻辑与 2027-01-01 用户真机实测通过的 v4 构建（`zf-batnum-v4.wlm`，SHA-256 `d21b6efc…`）相同；**改名后的新包 QEMU PASS，未单独上机** |

## 2. 方案：Fenestra v1.0 native v4（单 EL1 常驻模块）

旧 `zf-battery-num` v2 是 v0.x r10 的 EL0 服务模块 + 内嵌 EL1 companion blob 架构（19,532 B，其中 6,960 B 为 companion blob）。本版改用 Fenestra v1.0 的 `--native` v4 能力重写：

- 不再有 EL0 模块、内嵌 companion blob、`core.hooks` VM 门与 EL0 绑定声明。
- `fenestra_native_entry` 校验 `api->target` 32 B 身份，用 `api->resolve()` 解析 `rtos.task.create/resume/delay` 与 `rtos.memory.allocate/release`，分配 16 KiB 栈并对齐 16 B，以 Core 既有参数创建并 resume 1 个自有 RTOS 任务，设置 `FxNativeExports{purpose=FX_MODULE_SERVICE, notify}` 后返回 0。
- 自有任务（10 tick 周期）：
  - 轮询 `FX_UI_POLL` 事件（Display ON/OFF、Refresh 五档、对话框 accept/cancel）；
  - 按 Refresh 间隔调用原厂电池快照 `0x40e7ed74`（首次尽快读取，改档从确认时刻重新计时；快照无效时每秒重试）；
  - 通过 `fx_native_ui_put` 发布根页面 + 4 个控件（全部由任务按需重发，FX_BUSY 自动重试）；
  - 每 1 s 检查 6 个原厂 OSD 回调槽，仍等于原厂函数时直接写入 `gate_0..gate_5`（无需 VM 门）；
  - 使用与旧版相同的 `native_preferences.h` 双记录设置读写。
- 渲染钩子：直接 EL1 函数替换原厂 6 个回调槽；保留原 r10 的 busy 防护、原像素 capture/restore、原生字体 + 黑描边 `0x402f7*` 文本绘制、成员列表过滤与 vg 坐标转换（代码从 device-tested 的 v1/v2 实现逐段搬入，只去掉 gate/fallback/loader 传递层）。
- 资源：BSS `g_state`=336 B、`g_ctrl`=672 B，运行时堆栈 16 KiB；无新增全局常驻大数组。
- GUI 互斥锁：状态/诊断采样只在 1 s 分支执行（不在 10 ms 任务循环里反复加锁）。

## 3. 本次改名改动（2027-01-01）

用户要求：插件文件名 / 模块 id / 相机模块列表名称统一为 `zf-batt-num`；设置菜单标题（根页面）改为 `zf battery percent num`；用它替换 GitHub 仓库 `ZacharyHu0/Zf-Fenestra-plugins` 中原先同功能的旧插件 `zf-battery-num`。

实际改动只有三处源码/构建常量（逻辑不变）：

| 位置 | 改前 | 改后 |
| --- | --- | --- |
| `tools/build_v4.py` 的 `--id` | `zf-batnum-v4` | `zf-batt-num`（输出 `zf-batt-num.wlm`，构建器 module.json id 同名） |
| `src/zf_bat_v4.c` 根页面 label | `zf-battery-num v4` | `zf battery percent num` |
| `src/zf_bat_v4.c` 首行注释 | `zf-batnum-v4` | `zf-batt-num` |

- 卡文件名 `zf-batt-num.wlm` 由 `--id zf-batt-num` 生成；相机侧模块 id / WonderLantern 列表名称由卡文件名派生，QEMU 列表实测显示 `zf-batt-num`。
- 包内字符串检查：`zf battery percent num` 出现 1 次；旧标题/旧名 `zf-battery-num v4`、`zf-battery-num`、`zf-batnum-v4` 出现 0 次。（模块 id 字符串本身不写入 .wlm 负载，id 由卡文件名派生、由构建器写入 `module.json`；QEMU 列表显示验证了派生结果。）
- WLM 大小仍为 11,492 B；SHA-256 由 `d21b6efc…65602f5` 变为 `2dd1a7c4…0a2f92`。
- 旧 `zf-batnum-v4` 的源码/交付/证据保留为历史记录；本仓库只保留新 id 的 dist/doc/source 三个目录。

## 4. 构建与 QEMU 验证证据

- 构建器输出 `module.json`：[source/zf-batt-num/evidence/module.json](../../source/zf-batt-num/evidence/module.json)（id `zf-batt-num`、file `zf-batt-num.wlm`、11,492 B、required `0x3f0000`、entry_abi 2）。
- QEMU 完整读回与判定：[source/zf-batt-num/evidence/qemu-verification.json](../../source/zf-batt-num/evidence/qemu-verification.json)，截图目录 [source/zf-batt-num/evidence/screenshots/](../../source/zf-batt-num/evidence/screenshots/)。
- QEMU 环境：`qemu-system-aarch64` 10.2.4 dirty（sha256 `3f83284f…9cf5c2`），`-machine nikon-zf`，bios = 带 v1.0 card-loader 的 EG（sha256 `08ff0227…2ff09`），卡内 `FENESTRA/BOOT.BIN`（`7be81ff0…e3540`）、`PORTS/P_6891ED.BIN`（`6d0f9121…a2377`）、`zf-batt-num.wlm`、启动槽 `S_6891ED.0` desired=3（Enable On）。
- 5 轮 QEMU 运行（load/task/hooks、Setup 菜单、Fenestra Enable 页、WonderLantern 列表、设置页 Display/Refresh 交互）全部 PASS：
  1. 模块加载：`module_base 0xa1728c000`，任务运行，`settings_error=0`，`ui_error=0`，无 fatal；
  2. 钩子：6 个回调槽全部由原厂 `0x4033083c/0x40334634` 变为 `gate_0..gate_5`（`installed=63`），渲染回调计数 172–178；
  3. UI：WonderLantern 列出 `zf-batt-num`；根页面标题完整显示 `zf battery percent num`（未截断），行 Display ON、Refresh 30s、Battery overlay、v4 native diagnostics；
  4. 事件：Display 按 OK → `enabled=0`，文本变 OFF / `Battery overlay: off`；再按 OK 恢复 ON；Refresh 五档正常，选 10s → `refresh_index=0`、`settings_dirty=0`、`settings_error=0`、倒计时重置；
  5. 电池快照：首次无效时每秒重试，25s 窗口内 `polls=5` 且 `valid=1`；overlay 到达图标可见性检查 `reason=6`（QEMU 下电池图标对象 `obj+0x28=0` 不可见）。
- QEMU 边界：battery-standin 百分比恒 0 且原厂电池图标不可见，因此数字字形绘制 / VG 捕获未在 QEMU 中实际执行；该绘制代码与真机验证可用的 v1/v2 相同。真机仍需确认实际数字叠加、Display/Refresh 与重启恢复。

### 别名/ID 撞名检查（2026-12-31/2027-01-01 阶段）

在私有研究工作区的 `plugin/`（含本插件全部目录）、旧快照 `modules/`、仓库检出版本、`devtools/zf-port/` 与卡文件清单中搜索 `zf-batt-num`：外部命中 0；仅命中本插件自己的新构建目录、源码/构建脚本、QEMU 临时运行目录。卡文件名无其他 `zf-batt-num.wlm`；旧版文件名 `zf-battery-num.wlm` / `zf-batnum-v4.wlm` 仅存在于本插件已作废的旧交付件中。

## 5. 大小对比（v1.0 构建器实测）

| 版本 | 架构 | .wlm | .text | .rodata | 备注 |
| --- | --- | ---: | ---: | ---: | --- |
| 旧 zf-battery-num v2（2026-12-31，已作废） | EL0 服务 + 6960 B companion blob | 19,532 B | 10,184 B | 7,612 B（含 blob） | 逻辑与 v1 相同；未单独上机；已被本包替换 |
| 旧 zf-batnum-v4 v1（2027-01-01，已作废） | `--native` v4 EL1 单模块 | 11,492 B | 9,936 B（`-Oz`） | 584 B | 用户真机实测通过；改名前构建 |
| **zf-batt-num v2（2027-01-01，当前）** | `--native` v4 EL1 单模块（改名重编） | **11,492 B** | 9,936 B（`-Oz`） | 584 B | 比旧 v2 减小 41.2%；QEMU PASS，未单独上机 |

## 6. 风险与注意事项

- **启用/禁用需重启**：`Setup → Fenestra → Modules` 中启用/禁用 `zf-batt-num` 需要重启相机才生效；启用后本次开机内不能卸载。
- **Display / Refresh** 在 `Setup → WonderLantern → zf-batt-num` 设置页（标题 `zf battery percent num`）切换：Display 即时生效但重启恢复 ON，且 Display OFF 只停止绘制、不恢复原厂回调槽；Refresh 五档持久化到 `FENESTRA/bat-num-pref0.bin` / `bat-num-pref1.bin`。
- 安装前必须移出旧 `zf-battery-num.wlm` / `zf-batnum-v4.wlm` / `show-bat-num-zf.wlm` / `battery-zf.wlm`，避免多个模块挂接同一组 6 个渲染回调槽。
- 原生 EL1 模块共享固件故障域；本插件只进行只读快照/绘制调用与卡内设置文件读写，不写固件、不写属性。
- 任务延迟按 RTOS tick 估算（`TASK_PERIOD_TICKS=10`，默认按 1 ms/tick 设计；QEMU 中 30s 倒计时按预期推进）。若真机 tick 频率不同，可在后续版本调整常数（不影响功能逻辑）。
- 改名后的新包未单独上机：本轮验证等级为「QEMU PASS（新字节） + 逻辑同用户 2027-01-01 真机实测通过的 v4 构建」；请在真机按 RUNBOOK 做一次确认。

## 7. 历史与仓库替换

- 旧 `zf-battery-num`（v1 `show-bat-num-zf.wlm` 真机确认，v2 `zf-battery-num.wlm` 改名重编）已由本插件线取代；本仓库旧 `dist/doc/source/zf-battery-num` 三个目录被删除，由 `zf-batt-num` 三个目录替代。
- 旧 v4 候选 `zf-batnum-v4.wlm` 仅作为历史证据保留在私有研究记录中，不随本仓库分发。
- 源码/构建脚本/证据：[source/zf-batt-num/README.md](../../source/zf-batt-num/README.md)；本地旧交付件已加 `SUPERSEDED-已作废.txt`。
