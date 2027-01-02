# zf-dx-fx 移植报告（v1 静态版 2026-12-31；v2 修正 2027-01-02；v3 显示修复 2027-01-02）

**当前产物（v3）**：`dxfx.wlm`，10907 B，SHA-256 `302acfa805a3a9b812151f7ac1f7835e33486174674294fee53469294c313d87`  
**v2 历史产物（2027-01-02 用户真机确认有效）**：`dxfx.wlm`，10391 B，SHA-256 `3ca54e1f81ed3395b370a0abed05fa876d43151e88508e3cc580c74a43502410`  
**v1 历史产物（已作废）**：`dxfx.wlm`，8387 B，SHA-256 `2930d81b7d3a8e42f76d0654791fbf177b894506e37b08068cb80d3b4cc0ab4f`  
**目标**：Fenestra v1.0 tag `v1.0.0-zf-c301`（commit `be60ed0cbd80f2053021be73543f084c648e437e`，tarball SHA-256 `bcfa6491…`） / Nikon Zf C3.01（module identity `6891edd2…fe08`）  
**来源功能**：YCX81/z8-extended `modules/dx-fx`（**FX Area with DX Lens**：装 DX 镜头时仍允许 FX 画幅）  
**状态**：v2 已由用户 2027-01-02 真机确认有效（DX 镜头 Enable On 后预览变 FX）；v3 仅修复 Status/Diagnostics 文本拼接 bug，机制与 v2 相同，离线构建/主机测试/包校验/静态证据 PASS、**v3 未单独上机**。**已知未修问题（2027-01-02 用户反馈）**：选择图像区域 1:1 时预览仍 FX 完整 2:3（见 §8.4）。v1 真机反馈无效（菜单/图标 FX 但预览仍 DX）；§1–§6 为 v1 静态分析历史，v2 修正与原因见 §7，v2 确认/v3 修复见 §8。默认 `Enable = Off`。

证据标记：**[实测]**＝本轮工具输出/主机运行；**[核对]**＝源码或字节级比对；**[推断]**＝由代码/文档推得、未实机验证；**[未知]**。

## 1. 上游功能（Z8 dx-fx）是什么

[核对] `z8-extended/modules/dx-fx/`：
- `src/dx_fx.c`：一个全局门控 `dx_fx_gate`；
- `src/dx_fx_hooks.S` + `module.json`：9 个 Z8 C 3.11 入口 patch（1–3 照片/视频画幅分支，4–5 route，6–8 USB/PTP，9 DX 镜头 predicate 表项）。Off 时回放原指令，On 时走"无 DX 限制"分支；
- 上游 `docs/features-and-usage.md` §16：Off = 原厂强制 DX；On = 装 DX 镜头时保留所选影像区域/视频画幅，FX 与其它画幅可选；DX 镜头身份、取景框 DX 标识、EXIF、Image Dust Off 保持原厂；
- [核对] 上游 `modules/dx-fx-sim/src/dx_fx_sim_hooks.S` 写明其依赖的两条相机属性：
  - `0x4002D0C` **DX lens attribute**（1/2/3 表示 DX 镜头，0 非 DX）；
  - `0x4002D13` **FX-area exemption flag**（FX 镜头原厂为 1；模拟 DX 镜头时写成 0，使原厂 guards 表现得像真 DX 镜头）。
  - 其 DX predicate `0x403A3AC4` 的实现正是 `(get(0x4002D0C) != 0) ? (get(0x4002D0C+7)==0) : 0`（[核对] Z8 3.11 stock 反汇编）。

Z8 的地址全部是 Z8 专属，不能用于 Zf；本插件只移植"语义"，不使用任何 Z8 代码/地址。

## 2. Zf C3.01 上的对应物（静态证据）

Zf C3.01 EG 来源：Ghidra 共享导出（Zf-C3.01-EG / 2026-11-01 / run02，本地只读副本供脚本检查）；EG SHA-256 `0b53631396314e17e5b5a46a6758a35ae521c1e8bddc2fb59b61bcf72e4889f8`，analysis ELF SHA-256 `0fe9c9f8865b322700fe6a7e4ebff4daf7ab91d0b940d2b3b1381bdbf082be7e`。

### 2.1 属性对：0x04002b0c / 0x04002b13（与 Z8 同构，差值同为 +7）

| 事实 | 证据 |
| --- | --- |
| 0x04002b0c 与 0x04002b13 在 Zf EG 的反编译代码里成对出现，且模式与 Z8 `(attr!=0 && exempt==0)` 一致 | `../../source/zf-dx-fx/evidence/zf-eg-dx-guard-sites-20261231.json`；90 个函数引用其一，11 个同时引用两者 |
| 两个键的 descriptor：group 0x2b，idx 0x0c / 0x13；type=9（u32 读）；value 单元分别是 `0xa03e5cf88` / `0xa03e5cfa8` | `../../source/zf-dx-fx/evidence/zf-eg-evidence-20261231.json`（verdict PASS） |
| 原厂 getter `0x410a1d54` 的 16 字节原像与 2026-11-18/19 v0.x 插件收据记录的 C3.01 原像逐字节相同 | 同上；`f37bbfa9f303002aecffff9720010036` |
| 所有属性读取最终走 `0x40fdbc88(key, out)`：它按 `group=(key>>8)&0xff`、`idx=key&0xff` 查 `0x43ddd7c0`/`0x43ddd7d8`/`0x43dc37c8`/`0x43dc37d0` 表，返回 `*value_cell` | `0x40fdbc88` 反编译（见 `../../source/zf-dx-fx/evidence/zf-eg-dx-guard-sites-20261231.json`）；三条调用链：`0x410a1d54→0x40fd93d0→0x40fdbc88`、`0x40865248→0x40fd93d0→0x40fdbc88`、`0x40e89f84→0x40ee8958→0x40fd943c→0x40fdbc88` |
| 运行时若表项与上述地址/type 不一致，插件会拒绝加载（`FX_INTEGRITY`） | `../../source/zf-dx-fx/src/dxfx.c` `validate_stock_layout()` |

**语义判读（[推断]，静态依据强，真机未验证）**：
- Z8 的 predicate 键对是 `0x4002D0C / 0x4002D13`（差 7）；Zf 唯一同时对这一对键、模式相同的是 `0x04002b0c / 0x04002b13`（差 7），且 Zf guards 同样写 `attr != 0 && exempt == 0` 表示 DX 限制；
- 因此把 `0x04002b13` 的 value cell 从 0 改成 1，等价于让消费该标志的 Z8 式 guard 认为"这支 DX 镜头享有 FX-area 豁免"；而 `0x04002b0c`（DX 镜头属性）保持不动，所以只读 `0x04002b0c` 的 DX 镜头身份逻辑不受本插件影响。

**⚠ 与 Z8 dx-fx 的覆盖面差异（重要，[核对] 后的更正）**：
- `0x04002b13` 是一个**全局属性标志**，不只喂画幅 guard。Zf 上它还被 PTP 能力/数据路径（`0x40830424`、`0x408307a4`、`0x40850afc`、`0x4084b56c`、`0x4084beb4`）、`CaptureStateControlService` 校验（`0x40f78b80`/`0x40f7bbd4`，`attr∈{1,3} && exempt!=1` 报 0x17）等读取；
- 本插件把该 cell 全局置 1 时，这些消费者**也会**看到 exempt=1，因此不是"只改画幅、其它 DX 逻辑保持原厂"。Z8 上游用 9 个站点定向 hook，刻意让 PTP/其它依赖 DX 的功能保持 stock；本 Zf v1 是**全局标志覆写**，这一点是设计偏离，可能带来 PTP 能力上报、capture 校验路径的行为变化（[推断]，未真机验证具体表现）。`0x04002b0c` 不写，故只看 attr 的功能（EXIF 镜头识别等，若存在）不受影响。

### 2.2 Zf 上实际读这对键的 guard（覆盖面说明，非修改点）

均为 [核对]（反编译，函数见 `../../source/zf-dx-fx/evidence/zf-eg-dx-guard-sites-20261231.json`）：
- `0x40686f20`：镜头/区域标志计算中，`attr!=0` 时 `flags |= (get(exempt)==0)`（与 Z8 predicate 同型，结果被 4 个调用者使用）；
- `0x405ecebc`：镜头事件条件 `get(exempt)!=0 || *(lens+0x34)==1`（与 Z8 0x405E0560 同型）；
- `0x40628974`：`attr!=0 && exempt==0` 时清 `DAT_a0284e588` 的 0x10000 位；
- `0x40f78b80` / `0x40f7bbd4`：`attr∈{1,3} && exempt!=1` 时报错码 0x17（CaptureStateControlService 路径）；
- `0x40ef5048`：大函数内计算 `bVar20 = (attr!=0 && exempt==0)`；
- `0x40830424` / `0x408307a4` / `0x40850afc` / `0x4084b56c` / `0x4084beb4`：PTP 能力/数据服务路径读 exempt 决定能力位；
- `0x40e96584` / `0x40e97230` / `0x40efd69c` / `0x4103c3cc` / `0x403a762c`：属性快照/能力表/大分发函数读取（不在禁写因果链上）。

### 2.3 画幅设置键与 setter（仅作背景；本版不写画幅）

- 照片画幅键 `0x07000500`：0=FX，1=DX，4=16:9，8=1:1（[核对] v0.x 研究 + `0x404f425c`/`0x404f491c` 反编译；旧收据 20261118/20261119a）；
- 视频画幅键 `0x07000f00`：4=FX，5=DX（[核对] `reports/nraw-prores-zf/raw-zf-recording-display-20261104.md` 等记录的原厂读取 4→FX / 5→DX）；
- `0x410a205c(key, value)` 写设置并同步更新缓存（[核对] 旧收据；旧 v0.x 插件 `override-dx-zf-20261119a` 用它在 EL0 绑定里把 `0x07000500` 钉在 0 或 1；该线 20261118h 收据记录"画面已回 FX"，那是旧插件的真机观察，本轮未复现）。
- **本 v1 插件不调用 setter，不改 `0x07000500`/`0x07000f00`**：画幅选择仍由用户在菜单中操作。旧 setter 证据只说明"若将来需要回压画幅，这条路径存在"。

## 3. 本插件做了什么

模块类型：**Fenestra v1.0 native v4 resident**（`entry_abi=2`，`--native`，`--target zf-c301`），不是 EL0 服务模块、不需要 native_blob。
- 模块 id / 卡文件名：`dxfx` / `dxfx.wlm`（卡路径 `A:\FENESTRA\dxfx.wlm`；不与其他插件线共用 id）。
- 插件页（WonderLantern）：`FX Area with DX Lens`（root PAGE，含 SWITCH `Enable`、`Status`、`Diagnostics`）。SWITCH 行选中后进入 Off/On 选择页，选项 0=Off、1=On，产生一次 `FX_INPUT_CHANGE`（value 0/1）；插件只处理 CHANGE，不再处理 ACTIVATE，避免一次按键双触发。
- 设置持久化：`A:\FENESTRA\DXFX.CFG`（32 B，magic `DXFX`，version 1，CRC32；缺失/损坏按默认 Off；5 s 后异步读取，最多 8 次）。
- 任务循环（100 ms，自有 RTOS 任务，栈 32 KiB，priority 28）：
  1. 每 tick 用原厂 getter `0x410a1d54` 读 `0x04002b0c`（attr）与 `0x04002b13`（exempt）；同时读 `0x07000500`/`0x07000f00` **仅用于状态显示**；
  2. Enable=On 且 `attr!=0 && exempt==0`：把 `0x04002b13` 的 value cell `0xa03e5cfa8` 原子写 1，并用 getter 回读确认（再读为 0 记 `err=0x21` 并下一 tick 重试）；
  3. Enable=Off 且此前覆写过（`overridden=1`）、仍是 DX 镜头且 exempt!=0：把 cell 写回 0（恢复原厂 DX 状态），并回读确认（失败记 `err=0x22`）；
  4. 其他情况不写任何东西；**不写画幅设置、不写 `0x04002b0c`**；
  5. 关闭/收到 shutdown 时尽力恢复一次。
- 安全闸：入口校验 target identity（32 B，`6891edd2…fe08`）、getter 16 B 原像（`f37bbfa9…`）、descriptor table 的表项/type/cell 地址；任一不符以 `FX_INTEGRITY`/`FX_CAPABILITY` 拒绝加载。可选 card 绑定解析失败时保持指针为 NULL（不借用已解析地址）。

### 与 v0.x 参考插件的差异（有意）

| | v0.x `override-dx-zf-20261119a`（参考） | 本插件 v1 |
| --- | --- | --- |
| 机制 | EL0 模块轮询/持续写 `0x07000500=0` 压回原厂回写；两个开关（override/force DX）+ info 页 | 原生 v4；只覆写 DX 豁免属性 cell（上游 Z8 用同一标志语义） |
| 画幅键 | 直接持续写 `0x07000500` | **不写画幅键**；解除限制后由用户在菜单选 FX（与上游"保留你的选择"语义一致，避免和用户手动选 DX/相机回写打架） |
| 视频 | 未处理 | 不写视频画幅键；仅展示 `0x07000f00` 当前值 |
| 界面 | 两开关 + info | 一个 Enable 开关 + Status/Diagnostics 行 |
| 触发条件 | 手动开 override 后无条件保持 FX | Enable=On 且实际检测到 DX 镜头（attr!=0）才动作；无 DX 镜头时完全不写任何属性/设置 |

## 4. 离线验证（本轮实际运行）

| 项目 | 结果 | 证据 |
| --- | --- | --- |
| Fenestra v1.0 构建（`host/build_sdk_module.py --native --id dxfx --target zf-c301 --no-werror --optimize 2`） | PASS；无 stderr 输出 | `../../source/zf-dx-fx/evidence/build.stdout.txt`、`../../source/zf-dx-fx/evidence/build.stderr.txt`、`../../source/zf-dx-fx/evidence/build_receipt.json` |
| 包独立校验（`host.module_header.validate_package` + module.json 字段比对） | PASS：8387 B，entry_abi=2，target zf-c301，required 0x3f0000，image 53801 B，4 段，0 重定位 | `../../source/zf-dx-fx/evidence/package-verify-20261231.json`、`../../source/zf-dx-fx/evidence/module.json` |
| Zf EG 证据脚本（preimage / target identity / descriptor 表→cell） | PASS（10/10 checks） | `../../source/zf-dx-fx/evidence/zf-eg-evidence-20261231.json` |
| 反编译引用汇总（键 0x04002b0c/0x04002b13 的 90 个函数、11 个双引用 guard） | 生成并落盘 | `../../source/zf-dx-fx/evidence/zf-eg-dx-guard-sites-20261231.json` |
| 主机单测（gcc 13，`-std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined`） | PASS：config 校验/CRC、gate 决策序列（含 Off/On/回写重试/关闭恢复） | `../../source/zf-dx-fx/evidence/host-test-20261231.txt` |
| 上游树溯源（Fenestra tag/commit/tarball；z8-extended main commit 与 4 个参考文件 raw 哈希） | PASS：Fenestra tarball 与 GitHub codeload 标签包逐字节相同（`bcfa6491…`），`verify_source.py` 899 文件 PASS；z8-extended 本地 4 文件 sha256 与上游 main raw 相同 | `../../source/zf-dx-fx/evidence/upstream-provenance-20261231.json` |

**未做/未验证**：
- 没有连接相机、没有刷写固件、没有发送任何设备命令；真机行为完全未验证（**上机状态：未验证**）；
- 未运行 QEMU/Unicorn（本插件为 native v4，本轮环境未验证模拟器可加载 v1 native 模块）；
- 未验证 UI 渲染实际外观（只按 v1 头文件字段与 v1 core 的 SWITCH/ACTION 校验逻辑核对）；
- 未验证相机对属性 cell 被外部改写后的刷新/缓存行为。

## 5. 残余风险与待上机确认

1. **最大假设**：Zf 原厂在真 DX 镜头上确实把 `0x04002b13` 读成 0、并把 `0x04002b0c` 读成非 0（由 Z8 dx-fx-sim 文档与 Zf guard 代码推断，未在真机读值）。上机后看插件 Status 行 `attr=… ex=… p=… v=…` 即可直接判定。
2. **全局标志偏离**：如上 §2.1 所述，`0x04002b13` 同时喂 PTP 能力/数据路径与 capture-state 校验；置 1 会改变这些路径看到的 exempt（[推断]）。这是与 Z8 9 站点定向 hook 的已知差异，需要在真机上确认 PTP/拍摄/菜单是否出现副作用。
3. **解除限制后画幅仍为 DX**：本版不写 `0x07000500`/`0x07000f00`。若 Enable=On 时相机已把画幅强制成 DX，需要用户手动进菜单选 FX；若选 FX 后相机仍立刻改回 DX，说明还有不经 exemption 的强制路径，下一版需改为读取入口 hook / 代码 patch（参考 Z8 站点 hook）。
4. **缓存/刷新**：若相机在镜头插入时把 `0x40686f20` 之类的结果缓存进 UI 结构而不重新读取属性，仅改 cell 可能不会立刻刷新菜单灰显；需上机看菜单/拍摄是否生效。
5. **相机持续回写 cell**：若相机任务周期性把 cell 写回 0，本插件每 100 ms 会重写 1；若写回频率高于 10 Hz，Status 行 `ex` 会来回跳。届时需要改读取入口 hook。
6. **直接写 RAM cell**：本插件用 `__atomic_store_n` 写 `0xa03e5cfa8`（u32），这是 `0x40fdbc88` 读取的同一 value cell；入口已校验 descriptor 表项、type 与地址。若换固件版本/目标，target identity 与表校验会先拒绝加载。
7. **关闭/卸载恢复**：正常关闭（Enable=Off）会把 cell 从 1 恢复为 0（仅 DX 镜头且仍是 1 时）；关机 RAM 复位。若插件被强行移除而任务未运行，行为未知。
8. **DX 镜头以外的镜头**：FX 镜头 `attr=0` 时本插件不写任何属性；FTZ + F 口 DX 镜头是否同样设置 attr/exempt 未验证（Z8 文档称按设计支持，但相机未验证）。
9. **画幅选择**：本版不覆盖任何画幅设置，也不自动切回 FX；用户主动选 1:1/16:9/DX 都不被插件修改。

## 6. 与上游/旧交付的关系

- 上游参考：`YCX81/z8-extended` main commit `6cd9846e854aca7760653dfca06279d20bd9af1d` 的 `modules/dx-fx`（上游仓库 `modules/dx-fx`；`module.json`/`dx_fx.c`/`dx_fx_hooks.S`/`dx_fx_sim_hooks.S` 的 sha256 已与 GitHub main raw 逐文件核对相同，见 `../../source/zf-dx-fx/evidence/upstream-provenance-20261231.json`；GPL-3.0-only；仅作行为/键语义参考，未复制其汇编或 Z8 地址；包内附 GPL-3.0 文本）；
- Fenestra 基线：用户给的 `https://github.com/ZacharyHu0/Fenestra/tree/v1.0.0-zf-c301` 在 GitHub API 中是 **tag**（branches 只有 `main`、`release/v1.0`），tag 指向 commit `be60ed0cbd80f2053021be73543f084c648e437e`；本轮实际使用的 tarball 与 `https://codeload.github.com/ZacharyHu0/Fenestra/tar.gz/refs/tags/v1.0.0-zf-c301` 的 sha256 相同（`bcfa6491e97bae54a6e0d108a2a236c14204ecad7d7a06535cebf1516ca91e4b`）。
- 旧 v0.x 参考（原项目内线，只读参考，未修改）：`deliverables/fenestra-zf/override-dx-zf-20261119a/`；
- 本仓库布局：`dist/zf-dx-fx/`（成品 `dxfx.wlm`）、`doc/zf-dx-fx/`（本文档与 README/RUNBOOK）、`source/zf-dx-fx/`（源码、工具、evidence）；不改动其它插件目录或项目既有文件。

## 7. v2 修正（2027-01-02）：真机反馈与有效区域 0x1f24

### 7.1 真机反馈（[用户实测]，推翻 v1 结论）

- 装**真 DX 镜头**并启用 v1 后：照片菜单可以选择 FX，菜单都显示 FX，实时预览图标也是 FX，但**实时预览实际仍是 DX 范围**。
- 结论：v1 只写 DX 豁免属性 `0x04002b13` 只改变了菜单/图标（及 PTP/capture 校验等读取该标志的路径），**没有改变实际取景/有效区域**。v1 的“FX 可用”结论作废；有效区域层才是实际画幅来源。

### 7.2 有效区域属性 `0x1f24` 的静态证据（[核对]）

| 事实 | 证据 |
| --- | --- |
| 键 `0x1f24` = group 0x1f / idx 0x24，descriptor type 9 (u32)，value cell `0xa03e5c248`；模式键 `0x1f8c` cell `0xa03e5c3f8` | `../../source/zf-dx-fx/evidence/v2-20270102/effective-area-evidence.json`（PASS） |
| `0x4102c31c(0x1f24,0)` 指向几何表；行首 u32 低/高 16 位 = 宽/高：row0 6048×4032 (FX 3:2)、row1 3984×2656 (DX 3:2)、row4 6048×3400 (FX 16:9)、row5 3984×2240 (DX 16:9) | 同上；`0x4102c31c` 反编译 + 表 `0xa029751d0` |
| `0x40d3f9a8`：`0x1f8c==1` 用视频键 `0x07000f00`，否则用照片键 `0x07000500` → 0=照片模式, 1=视频模式 | 反编译 `0x40d3f9a8` |
| `0x406a75a4` 把视频 1f24 4→HUD area 0(FX)、5→1(DX) | 反编译 `0x406a75a4` |
| 实时显示控制（LiveViewDisplayControl）在 `0x40ef5048` / `0x40ef9c08` / `0x40e94cb8` 中读取 `0x1f24` 与 `0x4002b0c`；`0x40ef5048` 仅把 (attr!=0 && exempt==0) 当作 DX 限制状态之一 | 反编译（见 v2 证据 JSON 与现有 `zf-eg-dx-guard-sites` 记录） |

### 7.3 Zf 对应 Z8 dx-fx 站点（已定位，v2 暂未使用，留作下一版）

[核对] 反汇编逐指令比对：Z8 `modules/dx-fx` 的站点 3 所在函数 `0x40ED8F74` 与 Zf **`0x40e9f330`** 几乎逐指令相同（Z8 站点 `0x40ED8F9C: and w8,w9,w8` ↔ Zf `0x40e9f368: and w8,w9,w8`）；Z8 站点 1/2 所在函数 `0x40ED90D0` 与 Zf **`0x40e9f4b8`** 同构（Zf 对应分支含 `0x40e9f594: cbnz w10, 0x40e9f5a4`，Z8 站点1 `0x40ED91C0: cbnz w9, 0x40ED91CC`）。Zf 上第三个同类 helper `0x40e9f1e0` 存在但本版本轮未启用。若 v2 的属性路线仍无效，下一版应在上述函数做带门控的代码 hook（或等效读取入口 hook），按 Z8 语义绕过 DX 强制分支；不得把 Z8 地址直接套到 Zf。

### 7.4 v2 实际改动（[核对]）

1. **豁免预置**：`dxfx_gate_decision` 在 enabled 时只要 `exempt==0` 就写 1（不再加 `attr!=0` 条件），避免镜头插上瞬间相机先按豁免=0 缓存状态；关闭时若 `attr!=0` 且仍为 1 则恢复 0。
2. **有效成像区域 0x1f24**：`gate_step` 每 100 ms 读取 `mode=0x1f8c`、`area=0x1f24`；当 enabled && attr!=0 && `area==DX值`（照片 1 / 视频 5）时，先调用原厂 setter `0x410a205c(0x1f24, FX值)`（照片 0 / 视频 4），若 getter 回读不符则直接写 descriptor cell `0xa03e5c248` 再回读；关闭时若仍 DX 镜头且值为我们写入的 FX 值，则尝试写回 DX 值（照片 1 / 视频 5）。错误码：`0x31` FX 写入/回读失败、`0x32` 关闭恢复失败。
3. **诊断**：`Status` 增加 `m=`（0x1f8c）与 `a=`（0x1f24）；`Diagnostics` 增加 `afix=`（有效区域修正次数）。
4. **安全校验**：加载时同时校验 getter/setter 16 B 原像与 `0x1f24` descriptor 表项/type/cell；仍不写 `0x04002b0c`、不改 `0x07000500`/`0x07000f00` 菜单值。

### 7.5 v2 离线验证与未验证

- 构建 PASS：`dxfx.wlm` 10391 B，SHA-256 `3ca54e1f…2410`（`../../source/zf-dx-fx/evidence/v2-20270102/build_receipt.json`、`module.json`）。
- 包独立校验 PASS（`validate_package`，entry_abi=2，target zf-c301；preflight 见 `../../source/zf-dx-fx/evidence/v2-20270102/package-verify.json`）。
- 主机单测 PASS（config + gate 序列 + area 映射：照片 0/1、视频 4/5、attr=0/disabled/mode>1 不写）。
- 静态证据校验 PASS（`effective-area-evidence.json`）。
- **未验证**：v2 是否能真正改变真机实时预览/拍照/录制；仍可能有更下游的传感器/前端强制路径。失败判定见 `RUNBOOK.md` §3。

## 8. v2 真机确认、v3 显示修复与 1:1 新问题（2027-01-02）

### 8.1 真机反馈（[实测/用户报告]）

- **v2 有效**：装真 DX 镜头 + Enable=On 后，实时预览确实从 DX 变为 FX 全幅。
- **v2 界面仍显示**：`Status 4`、`Diagnostics 0000`（文本拼接 bug，见 §8.2）。
- **新发现问题**：Enable=On + DX 镜头时，用户选择图像区域 **1:1**，结果预览仍是 **FX（完整 2:3）**，不是 1:1。

### 8.2 Status/Diagnostics 文本拼接 bug 的根因（[核对]）

- v1/v2 的 `build_texts()` 设计格式：`Status = attr=<a> ex=<e> [m=<m> a=<a>] p=<p> v=<v>`，`Diagnostics = fix=<f> [afix=<af>] rs=<r> err=0x<4hex>`。
- 但 `text_u32()` / `text_hex4()` 内部调用 `text_set(dst, cap, tmp)`（从缓冲区开头覆盖），不是追加；`build_texts()` 每写一个字段就会抹掉前面所有内容，最终：
  - `Status` 只剩最后一步 `text_u32(g_stat_video)` → 只有 `v` 的十进制数字；
  - `Diagnostics` 只剩最后一步 `text_hex4(g_err)` → 只有 4 位十六进制错误码。
- 因此 v1/v2 实机照片里的 **`Status 4` 是 `v=4`（`g_stat_video = prop_get(0x07000f00) = 4`），不是 `attr=4`**；`Diag 0000` 是 `err=0x0000`。`attr`/`ex`/`p`/`m`/`a` 在 v1/v2 上根本没有显示。
- 主机复现：用旧 helper 输入 `attr=1 ex=1 p=1 v=4 err=0`，输出 `status=[4] diag=[0000]`；对旧行为运行新增文本断言（期望 `attr=1 ex=1 m=0 a=0 p=1 v=4`）失败，修复后 PASS。

### 8.3 v3 修正（[核对]）

- 新增共享头 `../../source/zf-dx-fx/src/dxfx_text.h`：`dxfx_text_set/append/u32/hex4` 中 `u32`/`hex4` 改为追加写；`dxfx_format_status()` / `dxfx_format_diag()` 集中生成完整文本；`dxfx.c` 与 `host_test.c` 包含同一头文件，测试打在真实实现上。
- **机制逻辑与 v2 完全一致**：未改豁免条件、`0x1f24` 映射、setter/direct-cell、加载校验或写入时机；仅移动文本 helper 并修复显示。
- 主机新增断言：`attr=1 ex=1 m=0 a=0 p=1 v=4`、`attr=2 ex=1 m=1 a=4 p=8 v=5`、`fix=0 afix=0 rs=0 err=0x0000`、`fix=3 afix=12 rs=4 err=0x0031`，并测截断边界不越界。
- 离线验证 PASS（`../../source/zf-dx-fx/evidence/v3-20270102/`）：构建 10907 B / SHA-256 `302acfa8…3d87`（`build_receipt.json`、`module.json`）；包校验 `validate_package` PASS（entry_abi=2，target zf-c301）；`host-test.txt` PASS；`effective-area-evidence.json` PASS（新增 row8=4032×4032 1:1）；`zf-eg-evidence.json` PASS。
- **未验证**：v3 未单独上机（机制同 v2）；相机 UI 行宽是否能完整显示约 30/31 字符的 Status/Diagnostics 文本 [未知]。

### 8.4 新问题：选择 1:1 后预览仍为 FX 2:3（[用户反馈]，v3 未修）

- **静态事实 [核对]**：几何表 `0x4102c31c` 的 row8 = `0x0fc00fc0` = **4032×4032（1:1）**（`effective-area-evidence.json` 的 `geometry_row_8`）；多处代码直接把 `get(0x1f24)` 作为 `0x4102c31c` 的行号（如 `4041ec6c`、`404722e4`、`404734d8`、`40471758` 调 `4102c31c(get(0x1f24),0)`）；`406a75a4` 与 `40da7b7c` 对 `0x1f24==8` 有单独分支。
- **静态事实 [核对]**：v2/v3 的 `dxfx_area_should_fix(enabled, attr, mode, area)` 只在 `enabled && attr!=0 && mode<=1` 且 `area == dxfx_area_dx_value(mode)`（照片 `1` / 视频 `5`）时返回 1，写入 `0`（照片）/ `4`（视频）；`area==8`（1:1）不会触发任何写入。
- **推论与未知 [推断]/[未知]**：若 1:1 正常对应 `a=8`，按 v2/v3 代码不会把它改成 0（FX 3:2）。实测预览为 FX 完整 2:3，说明当时生效的 `a` 是 0，可能原因：
  1. 相机选择 1:1 时没有把 `0x1f24` 写成 8（保持 0 或 1）；
  2. 相机短暂写成 1（DX）后被 v2 的 `area==1` 规则写回 0（FX 3:2）；
  3. 预览裁切还依赖其他属性/缓存（但 v2 覆写 `0x1f24` 曾使 DX→FX 预览生效，需读数核对）。
  v2 界面文本 bug 掩盖了 `a=`/`p=`，目前无法排除任何一种。
- **下一步判据**：用 v3 完整文本在 Enable On/Off 下选择 1:1 并回填 `m=` `a=` `p=`、预览比例与照片文件比例（RUNBOOK §2 步骤 11、§3 第 8 项）；若 `a` 被 v2 从 1 写回 0 则扩展映射；若 `a=8` 但预览不变则查其它属性/缓存；若 `a` 保持 0/1 则查相机为何不把 1:1 写入 `0x1f24`，必要时走 Z8 式站点代码 hook。**v3 不包含此修复。**