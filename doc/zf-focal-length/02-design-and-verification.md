# zf-focal-length 设计、Fenestra v1.0 特性利用与验证

> 日期：2027-01-01。与 [01-port-analysis.md](01-port-analysis.md) 配套：01 讲上游补丁是什么，本篇讲本插件怎么实现、为什么这样实现、验证到什么程度。

## 1. 交付形态（一句话）

单文件 **native v4 WLM** `A:\FENESTRA\zf-focal-length.wlm`（9,252 B，sha256 `c11b86bf…`），
Fenestra v1.0 Zf C3.01 原生 EL1 常驻模块；在 `Setup → WonderLantern → zf-focal-length` 页提供
**Focal length display** 开关（默认 On）、`State`、`Diag` 三行。不写固件、不写 Nikon NVM、不依赖外部 `.nor` 文件。

## 2. 用到的 Fenestra v1.0 特性（稳定性 + 体积）

| 特性 | 本插件用法 | 换来的东西 |
| --- | --- | --- |
| **native v4（`--native`, `fenestra_native_entry`, entry_abi=2）** | 单 EL1 常驻模块；`FxNativeBootstrap.resolve` 拿 `rtos.task.*`/`rtos.memory.*`/`core.translation` 函数地址；`fx_native_request` 走 `FX_S_PLATFORM`/`FX_S_UI` | 无 EL0 加载器/状态机/512B 交换缓冲样板；`--optimize z` 后整包 9,252 B（对比同机制的 EL0 zf-mf-conf lite 14,180 B） |
| **`camera.nor.redirect/v1` 原子批** | 1 次 `BEGIN_BATCH` + 3 × (`ADD_SPAN`/`FEED`/`VERIFY`) + `COMMIT_BATCH`；每条 4 B DDR 原地 span，带原像/替换 SHA-256 钉死 | 三站点一次事务全成或全失败；原像由 Core 在提交前后各校验一次；单个 wlm 即可安装，不需要 FNOR 文件（避开 zf-vpmods v1 的 FX_BUDGET/FX_INTEGRITY 坑） |
| **`rtos.mappings`（MAP/TRANSLATE/QUERY）** | `core.memory` 分配 8,191 B → 4K 对齐 → 自查 `MAP_ROOT` 能力 → `TRANSLATE` 取 PA/属性 → 把同一物理页映射到固定 VA **0x48300000** | 洞穴代码与站点相距 ≤128 MB（B 可达）；VA 与 zf-mf-conf 的 0x48200000 错开，可共存 |
| **`core.machine`（`FX_MACHINE_INSTRUCTIONS`）** | 映射前对 `cave_native` 清到 PoU；映射后对 `0x48300000` clean+invalidate I-cache | 新代码对其它核可见，不需裸写特权 cache 指令 |
| **`core.translation`（`AT S1E1R` 探测）** | 打补丁前探测 `0x48300000`：bit0=0 且 PA==我们的物理页 | 映射失败时**不进入打补丁阶段**，不会把站点改到未映射地址上 |
| **`FX_S_UI` 672 B `FxUiControl`（ABI 2）** | 根 PAGE + `FX_UI_SWITCH` + 2 个 `FX_UI_ACTION`；单 `FxUiControl` 静态缓冲复用 | 规范控件；`FX_INPUT_CHANGE` 直接给 0/1 |
| **`card.files`（`FX_FILE_OPEN/READ/WRITE/CLOSE`）** | 偏好文件 `zf-focal-pref0.bin`/`zf-focal-pref1.bin`（相对路径 → `A:\FENESTRA\`），双槽 FNV 校验 + 序号 + 回读验证 | 走 Fenestra 配额/路径校验；掉电只可能丢最新一条、旧槽仍可读 |
| **身份钉死** | entry 比对 `api->target` == Zf C3.01 identity `6891edd2…` | 非目标固件拒绝加载 |
| **不碰的东西** | 不写 Nikon NVM（Fenestra 本来就锁了 NVM）；不写 stock 全局；不装 hook 槽 | 与 zf-batt-num / zf-shutter-count / zf-mf-conf 等无共享地址冲突 |

### 2.1 页面属性字（踩过的坑，已修）

`rtos.mappings` 的 `attributes` 是 Zf 端口自己的编码：**低两位是权限选择**（`native_rtos.c` 的缓冲 staging 用
`(orig & 0x9ffffffc) | perm | 0x20000000`，注释写明 `2 = RWX`、`3 = RX`）。`core.memory` 缓冲页 TRANSLATE 回来是 `0xC`（低两位 0 = RW 不可执行）。

- 第一版照抄 zf-mf-conf 的 `attributes | 3` → 映射成 **RX**（只读可执行）。APPLV 任务一进 B 蹦床写 `State` 就吃
  **level-3 permission fault**（QEMU 串口：`PC 0x048300094` = `str w12,[x11,#0x10]`，`FAR 0x048300810`，`ESR 0x9600004F`）。
  zf-mf-conf 没踩到是因为它的洞穴代码只读不写（state 在另一个缓冲）。
- 修正：`FL_MAP_ATTR(a) = ((a) & ~3u) | 2u` → `0xE`（RWX）。之后所有写入正常。
- 证据：`../../source/zf-focal-length/evidence/qemu/run-t1..t4/serial.log`（含异常 dump）与 `run-t5` 起（恢复正常）。

### 2.2 Phase A 计时（观察 + 推断）

- 观察：native v4 属 Phase A 提前加载；t5 及之后所有正常运行的 QEMU 会话里，30 s 时读回三个站点都是替换字（与 Phase A 提交一致），
  APPLV 任务在 3 s 左右已进入洞穴执行（B 蹦床计数、last 写入），表现为**补丁在 Phase A 提交后一直有效到 APPLV 运行**，未见被启动流程覆盖，也未见需要延迟或重试。
- 观察：t1–t4（RX 属性崩溃版）在 30 s 读回时三个站点是 stock 字、而洞穴页映射与 State 仍在（`cave_head` / `magic` 可读）。
- 推断（未单独验证）：t1–t4 读回 stock 字的最可能来源是模块/异常路径触发 span 还原——`nor_redirect.c` 的 `FX_RESOURCE_DETACH` 会调 `restore(s)` 写回原字节；
  但运行记录里没有直接观测到 fault→detach→restore 的调用链。「崩溃后还原」是解释该现象最合理的机制，**不是已证事实**。

## 3. 洞穴页（`0x48300000`）与 State（`0x48300800`）

```
0x48300000  A 蹦床  (站点 0x40428af4: 绘制)
0x4830006c  B 蹦床  (站点 0x4044335c: 状态/变更检测)
0x483000e8  C 蹦床  (站点 0x4044342c: 显示判定)
0x48300128  fl_helper (焦距 helper)
0x48300800  FlState（模块与洞穴共享；页属性 RWX）
```

FlState（偏移与 `cave.S`/`zf_focal.c` 静态断言一致）：

| 偏移 | 字段 | 写者 | 含义 |
| ---: | --- | --- | --- |
| 0x00 | magic | 模块 | 0x464c5a46 ("FZLF") |
| 0x04 | enabled | 模块 | 1=On（显示），0=Off（站点行为=stock） |
| 0x08 | last | B 蹦床 | 缓存的焦距（0.1 mm）：0=无，-1=非 CPU 镜头（-1 传给 stock 路径），>0=值 |
| 0x0c/10/14 | a/b/c_calls | 蹦床 | A 次数、B 的 helper 调用次数、C 次数（诊断） |
| 0x18 | b_changes | B 蹦床 | `last` 被改写的次数 |
| 0x1c | stage | helper | 1=视图对象校验失败，2=Q 对象，3=S 对象，4=非 CPU(-1)，5=值 0/超限，6=ok |
| 0x20 | h_calls | helper | helper 调用次数（A+B） |
| 0x24/28 | err_stage/err_rc | 模块 | 初始化失败阶段 + FxResult（0=成功） |
| 0x2c | progress | 模块 | 最后到达的初始化步（18=ST_DONE） |
| 0x30/34/38 | diag_attrs / pa_lo / pa_hi | 模块 | 洞穴缓冲页 TRANSLATE 回的属性字与物理地址（诊断） |

### 3.1 `enabled=0` 的语义（与上游对齐）

- A/C 蹦床：`enabled=0` 直接走 stock 路径（A 重新执行原 `ldrb w9,[x8,#0x31a]` 后跳 `0x40428af8`；C 执行原 `tbz w23,#1` 分派）。
- B 蹦床：`enabled=0` 时 `w10=0`，仍与 `last` 比较：**若非 0 就写回 0 并走一次「变化分支」**（`0x404433dc`）——
  这样 stock 的 OSD 项状态机把 `item[1]` 清 0，屏幕回到与 stock 完全一致（否则可能残留可见项、stock 绘制 `%gmm(0)` 显示 "0mm"）。
- 之后 `last==0` 时与 stock 判定逐步等价。

### 3.2 与上游的逐点差异

1. 上游 helper 首查 `[0xa03e4e120] != 0 → 返回 0`（其设置槽）→ 换成 `enabled` 门控（见 01 §4）。
2. 上游缓存全局 `0xa04d83810` → 换成 FlState.last。
3. 增加诊断字段/计数（只写自己的 State，不写 stock 全局）。

## 4. 初始化序列（`zf_focal.c` setup，任务上下文）

1. 绑定 `core.memory`/`rtos.mappings`/`core.machine`/`camera.nor.redirect`（缺一即失败），`card.files` 可选（缺则偏好不持久，默认 On）。
2. `load_prefs`：读两个槽，校验 magic/version/序号/索引/校验和，取序号大的；无有效记录 → `enabled=1`。
3. mappings QUERY → `private_roots` 能力检查。
4. `FX_MEMORY_ALLOCATE` 8,191 B（export 地址）→ 4K 对齐 → 拷入 `FL_TEMPLATE`（800 B）→ 写 FlState（magic/enabled）。
5. `core.machine` INSTRUCTIONS(cave_native) 清 PoU → TRANSLATE(cave_native) → PA/attrs → TRANSLATE(0x48300000)（未映射 FX_IO）→ MAP（attrs=`0xE`）→ INSTRUCTIONS(0x48300000) → `core.translation` AT 探测（PA 必须一致）。
6. `nor.redirect`：BEGIN_BATCH → 3 ×（ADD_SPAN 4 B + FEED + VERIFY 重试 ≤64）→ COMMIT_BATCH。
7. 任一步失败：`err_stage/err_rc` 写进 State 与页面 `State` 行（`E<stage>:<rc>`），页面仍可打开。
8. 循环（10 ms tick）：发布待发 UI → 轮询 UI 事件 → 若无事件（`FX_UI_POLL` 返回 FX_EMPTY）休眠 → 500 ms 刷诊断文本（FNV 签名变化才重发）。

失败阶段号：1 core.memory、2 rtos.mappings、3 core.machine、4 camera.nor.redirect、5 mappings QUERY、6 分配、7 TRANSLATE 自身缓冲、8 TRANSLATE 洞穴 VA、9 MAP、10 CLEAN、11 ICACHE、12 AT 探测、13 BEGIN_BATCH、14 ADD_SPAN、15 FEED、16 VERIFY、17 COMMIT_BATCH。
`FxResult` 码（0 OK，1 ARGUMENT，2 STATE，3 CAPABILITY，4 BUDGET，5 BUSY，6 STALE，7 TIMEOUT，8 IO，9 BOUNDS，10 INTEGRITY，11 CLOSE，12 EMPTY）。

## 5. 偏好文件

`A:\FENESTRA\zf-focal-pref0.bin` / `zf-focal-pref1.bin`，每条 20 B：
`{u32 magic="FLPF"(0x46504c46), u32 version=1, u32 sequence, u32 index(0=Off,1=On), u32 checksum}`，
checksum = 前 16 字节 FNV-1a。切换时写另一槽（seq+1）、写后立即回读比对；`Diag` 行的 `P<n>` 是当前生效序号，
`PE<step>:<rc>` 表示偏好 I/O 出错（step 1=无 card.files、2=读、3=序号耗尽、4=打开失败、5=写、6=关闭、7=短写、8=回读校验）。
**Reset all settings 不会清卡上偏好文件**（与上游「回 On」的差异已记账）。

## 6. QEMU 验证（2027-01-01，收据 `../../source/zf-focal-length/evidence/qemu/qemu-verification.json`）

| 运行 | 目的 | 结果 |
| --- | --- | --- |
| run-ctrl | 无模块对照 | 取景左下只显示 (hand) 图标、无数字；`0x48300000` 未映射 |
| run-t1..t4 | 调试（RX 属性崩溃 → 修 RWX → 加诊断） | 负结果留档（serial 里是 0x9600004F permission fault），`cave` 映射成功、State 可读 |
| run-t5 | 50 mm 镜头模型 | 3 站点读回=替换字；`last=500 stage=6`；截图显示 **50mm** |
| run-t6-lens85 | `--lens 85:100` | `last=850`；截图显示 **85mm** |
| run-t12ui | 菜单全流程 | WonderLantern 列出 `zf-focal-length` → 页面标题 `focal length display`、`State: On 50.0mm st6`、`Diag`；开关选 Off 后 `enabled=0 last=0 b_changes=2 P1`；退出菜单后取景恢复 stock 外观（无数字） |
| run-t13persist | 直接重启用 t12 的卡 | 失败：QMP quit 留下的 `B_6891ED.FLG` 让 Fenestra 进 safe mode，模块不加载（见 §七） |
| run-t14persist | 清 `B_6891ED.FLG` 后重启用同一张卡 | 模块正常加载（3 站点读回匹配），`enabled=0`（从 `ZF-FOCAL-PREF0.BIN` 读回），取景无数字 |
| run-t15on | 在 Off 持久化状态上再切回 On | `enabled=1 last=500 stage=6`；写 `ZF-FOCAL-PREF1.BIN`（seq2 index1）；取景恢复 **50mm** |

截图（PNG，均在 `evidence/qemu/run-*/.png`）：`run-t5/screen.png`（50mm）、`run-t6-lens85/screen.png`（85mm）、
`run-t12ui/{wl,page,picker,picker_off,off,lv_after_off}.png`、`run-t14persist/screen.png`、`run-t15on/{page_off,pick_on,after_on,lv_on}.png`。
偏好记录摘录见 `../../source/zf-focal-length/evidence/qemu/persist_card_receipt.json`（4 GiB 卡镜像已删除）。

### 6.1 边界（QEMU 不能证明的）

- 真机变焦拖动时的连续重绘（QEMU 镜头模型每次开机一个定值）。
- 非 CPU 镜头（helper 返回 -1 → stock 显示已注册焦距）、Power Zoom 优先、≥1000 mm 整毫米截断、电影录制中隐藏 / clean DISP 页隐藏。
- 真机 cache/TLB/页表细节与多核时序（QEMU v2 探针与真机差异已有前例）。
- 偏好文件长期写入、断电时写槽、多模块（与 zf-mf-conf / zf-batt-num 等）同时启用。

## 7. 已知问题/坑（记录）

1. **`B_6891ED.FLG` 与 safe mode**：QEMU 用 QMP `quit` 硬停，不会清 Fenestra 的异常关机标志；下一开机 Core 进 safe mode、不自动加载模块。
   真机正常关机由相机清该标志，不受影响。QEMU 里做「重启持久化」验证时，需要在卡镜像上把该文件目录项标记删除（等价于正常关机后的卡状态），run-t14/t15 即如此。
2. **WSL 磁盘**：本机 WSL 根分区已满（503G 用 478G，主要来自其它会话的 `zf-runs` 数据，不能动）。本插件的验证卡直接放在 Windows 工作区文件上（`--card-in` 就地读写），不再往 WSL 复制 4 GiB 镜像；运行脚本结束后删除自己的 `/home/zihao/zf-runs/focal-qemu-*` 目录。


## 8. 真机回填（2027-01-01，用户回报）

- 用户原话：「实测通过，变焦定焦都可用，无触点镜头则显示为设定的焦段」。
- 对照设计：
  - 变焦/定焦镜头显示实时焦距 → 站点 A/B/C + helper 在真机上工作（阶段应为 st6；焦距来自 `0xa0297ba84`）；
  - 无触点（非 CPU）镜头显示「设定的焦段」→ helper 的 `[0xa046e6d1c] ∈ {0,2,4} → 返回 -1` 分支生效，A 蹦床把 -1 交给 stock 路径，
    stock 用 `[G+0x58]`（已注册的非 CPU 镜头焦距）做 `%gmm` 绘制——与上游文档「registered focal length keeps showing as before」一致。
- 仍未在真机单独确认的细项：≥1000 mm 整毫米截断、Power Zoom 镜头优先、电影录制中隐藏 / clean DISP 页隐藏、正常关机后开关选择持久化。
- 状态更新：插件状态由「QEMU PASS，真机待测」改为「**已实测可用**」。
