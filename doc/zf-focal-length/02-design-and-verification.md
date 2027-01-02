# zf-focal-length 设计、Fenestra v1.0 特性利用与验证

> 日期：2027-01-01（v1）；2027-01-02 追加 v2（§9）与 v3（§10）。与 [01-port-analysis.md](01-port-analysis.md) 配套：01 讲上游补丁是什么，本篇讲本插件怎么实现、为什么这样实现、验证到什么程度。
> **版本状态**：v1（9,252 B，sha256 `c11b86bf…`）真机已确认基础显示；v2（9,752 B，`c0152d5e…`）新增定焦隐藏开关，**被真机否证**（接定焦仍显示、Diag L-，见 §10.1）；**v3（9,736 B，sha256 `1794deaa…`）** 改读原厂焦段缓存全局修复 mode 2 判定，离线 37/37 + QEMU 通过，**真机已实测可用（DEVICE CONFIRMED，2027-01-02 用户回报「实现了，成功」）**。

## 1. 交付形态（一句话）

单文件 **native v4 WLM** `A:\FENESTRA\zf-focal-length.wlm`（v1 9,252 B `c11b86bf…`；v2 9,752 B `c0152d5e…`；**v3 9,736 B `1794deaa…`**），
Fenestra v1.0 Zf C3.01 原生 EL1 常驻模块；在 `Setup → WonderLantern → zf-focal-length` 页提供
**Focal length display** 开关（默认 On）、**Hide on prime lens** 开关（v2，定焦隐藏，默认 On）、`State`、`Diag` 四行（+ Back）。不写固件、不写 Nikon NVM、不依赖外部 `.nor` 文件。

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
- 证据：`evidence/qemu/run-t1..t4/serial.log`（含异常 dump）与 `run-t5` 起（恢复正常）。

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
| 0x3c | hide_prime | 模块 | v2：1=定焦隐藏 On（默认），0=Off |
| 0x40 | lens_class | helper | v2：0=未知，1=变焦（min!=max），2=定焦（min==max!=0 且 mode==1） |
| 0x44/48 | min_code / max_code | helper | v2：原厂解析 0x2870 缓冲区 buf[0x14]/buf[0x15]（字段 0x1fb/0x1fc） |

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

`A:\FENESTRA\zf-focal-pref0.bin` / `zf-focal-pref1.bin`，每条 20 B。
**v1**：`{u32 magic="FLPF"(0x46504c46), u32 version=1, u32 sequence, u32 index(0=Off,1=On), u32 checksum}`。
**v2（2027-01-02 起，见 §9.3）**：`{magic, version=2, sequence, flags, checksum}`，`flags bit0=enabled, bit1=hide_prime`；v1 记录仍可读并自动迁移。
checksum = 前 16 字节 FNV-1a。切换时写另一槽（seq+1）、写后立即回读比对；`Diag` 行的 `P<n>` 是当前生效序号，
`PE<step>:<rc>` 表示偏好 I/O 出错（step 1=无 card.files、2=读、3=序号耗尽、4=打开失败、5=写、6=关闭、7=短写、8=回读校验）。
**Reset all settings 不会清卡上偏好文件**（与上游「回 On」的差异已记账）。

## 6. QEMU 验证（2027-01-01，收据 `evidence/qemu/qemu-verification.json`）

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
偏好记录摘录见 `evidence/qemu/persist_card_receipt.json`（4 GiB 卡镜像已删除）。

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

## 9. v2（2027-01-02）：定焦镜头默认隐藏开关 + 记忆

> v2 最终构建：WLM **9,752 B**，sha256 `c0152d5e6bc2fef6d7b99b31209b0485ce99d64552d5232fd43fa7b5ff552b2e`；
> 模板 992 B（0x3e0）sha256 `a9fe9451561bc6a5c73a199add5a8b00139ba60526f4649f4d56153578fe3e98`；离线校验 37/37 PASS；
> 交付 `deliverables/zf-focal-length-c301-v2-20270102/`（及同名 zip）。v1 交付件保留不动。

### 9.1 需求与行为

- 用户 2027-01-02：「加一个开关，在定焦镜头上关闭焦距显示功能」「在定焦镜头上默认关闭焦距显示功能。这个选择带记忆，冷热重启不丢失」。
- 新开关 `Hide on prime lens`（FX_UI_SWITCH，id=3，默认 On = `FL_DEFAULT_HIDE_PRIME 1`）。页面五行：
  `Focal length display`(On) / `Hide on prime lens`(On) / `State` / `Diag` / `Back`。
- State 文本：`Pass-through`（enabled=0，或 helper 未取得焦距：stage 0/1/2/3/5，或非 CPU stage 4 交回 stock 路径）、`Active`（stage 6，插件正在控制显示）、`Active (hide on prime)`（stage 7 且 hide_prime=1，正在隐藏定焦）；初始化失败仍显示 `E<步>:<码>`。`Active`/`Active (hide on prime)` 由 hp16–18 实测渲染，`Pass-through` 由 hp19（切主开关 Off）实测渲染。
  （完整 "Active (hide on prime lens)" 28 字符超出该 UI 文本宽度会截断为 "Active (hide on prime ..."，故后缀采用 22 字符的 "Active (hide on prime)"，开关行本身仍写 "Hide on prime lens"。）
- helper（`cave.S` `fl_helper`，`HL_value` 段）：focal 读取与边界检查之后，直接读原厂已解析 0x2870 镜头缓冲区的
  最短/最长焦代码，写 State `lens_class`(0x40)/`min_code`(0x44)/`max_code`(0x48)：
  0=未知、1=变焦（min!=max）、2=定焦（min==max!=0 且 mode==1）。
  `class==2 && hide_prime!=0` → 返回 w10=0（不显示，stage=7）；否则返回焦距（stage=6）。
- 不 BL 原厂 getter、不压栈：v2 中间版曾用两次 `BL 0x41067d10` + 64 B 栈帧；因 OSD 刷新路径上无必要调用原厂函数且要避开
  ABI/重入风险，最终版改为纯全局读（模板 992 B，< State 偏移 0x800；`verify.py` 检查 `no_bl_in_cave` 与 `prime_class_direct_buffer`）。
- Diag 末尾为镜头类别 `Lp`（定焦）/ `Lz`（变焦）/ `L-`（未知）；不再显示 min/max 代码（原 32 字符超宽被截断），min/max 仍写入 State（0x44/0x48）供证据读取。
- 不写 stock 全局；只写自己的 State。无法判定时（mode!=1、字段为 0、非 CPU 镜头）保持原显示行为，不会误隐藏。

### 9.2 原厂依据（静态反汇编，stock EG sha `6891edd2…`）

- 原厂镜头名格式化 `FUN_4103b2b4`（entry 0x4103b2b4）：从数据块 `0xa02b2b8f0` memcpy 32 B =
  8 个 u32 `[0x1e5, 0x1fb, 0x1fc, 0x1e3, 0x1e7, 0x1e6, 0x1f9, 0x1ff]` 到栈；逐个调 `0x41067d10(id)`，
  用 `[sp+0xc]`（字段 0x1fb）与 `[sp+0x10]`（字段 0x1fc）查焦距表 `0xa02b148e8` 比较；相等格式化 `%gmm`
  （0xa02b2b3dd），不等格式化 `%g-%gmm`（0xa02b2b3da）。→ **0x1fb/0x1fc 就是原厂自己用的最短/最长焦代码**。
- getter 链 `0x41067d10(id)` → `0x410687e0`：表 `0xa02b2e248 + id*0x28`（+0x18 函数 `0x410689ec`、+0x20 参数 0x27）；
  ids 0x1f7/0x1fb/0x1fc 表项 tag=2，mode==1 时取 (+4=缓冲区 4, +8=偏移 0x10/0x14/0x15)，经 `0x410689ec` 单字节读。
  - 模式 `[0xa04706b44]` 必须 == 1（mode!=1 时 tag=2 表项返回空）；
  - 缓冲区 4 基址 = `0xa046fc540 + 0x3f74 + ([0xa046f8500]&1) * 0x104` = `0xa047004b4 + flag*0x104`（双槽乒乓，0x104=260 B）。
  - 整条链只有普通全局 load + 间接跳转，无锁、无函数调用、无可重入状态。
- cave 直接读：`mode==1` → `min=buf[0x14], max=buf[0x15]`；两者非 0 才判 1/2，否则 class 0。

### 9.3 偏好记录 v2 与记忆

- `FlPref` 20 B：`magic("FLPF"=0x46504c46), version=2, sequence, flags, checksum(FNV-1a 前 16 B)`，`flags bit0=enabled, bit1=hide_prime`。
- 读：两槽取校验通过且 sequence 最大者；v1 记录（version=1，flags<=1）迁移为 v2 flags = old | (default_hide<<1)；
  无有效记录 → enabled=1、hide_prime=1（两项默认 On）。
- 写：切换任一开关时写另一槽（seq+1），关闭后立即回读比对 sequence/flags；Diag 显示 `P<seq>`，失败 `PE<step>:<rc>`。
- 记录在卡上（`A:\FENESTRA\zf-focal-pref0.bin` / `zf-focal-pref1.bin`），不依赖 Nikon NVM；正常关机/重启后从卡恢复。

### 9.4 QEMU 验证（v2 最终构建 `c0152d5e`；收据 `evidence/qemu/hide-prime-verification.json`、`persist_card_receipt_v2.json`）

| 运行 | 目的 | 结果 |
| --- | --- | --- |
| run-hp16-final-default | 全新卡（无 pref）默认界面 + 选择器 + 切 Off | 页面两开关 On、`State Active (hide on prime)`（完整显示）、`Diag … P0 Lp`；两个选择器打开都高亮当前值 `On`，直接按 OK 不翻转（无 pref 写出）；`up+OK` 选 Off → `State Active`、`Diag … P1 Lp`；2 次 MENU → 取景显示 50mm；state: hide_prime=0 enabled=1 class=2 stage=6 last=500 |
| run-hp17-final-reboot-off | 同卡重启（清 FLG 模拟正常关机）→ 切回 On | 重启后 pref0 seq1 flags=1 恢复 hide_prime=0：页面 `Hide Off`、`State Active`、`Diag P1 Lp`；选择器切回 On → `Diag P2`；2 次 MENU → 取景隐藏；state: hide_prime=1 stage=7 last=0 |
| run-hp18-final-reboot-on-zoom | 同卡重启（On 持久化）+ 变焦分支 | 重启后 pref1 seq2 flags=3 恢复 hide_prime=1：页面 `Hide On`、`State Active (hide on prime)`、`Diag P2 Lp`；取景隐藏；GDB 断点注入 24/183 → class=1 stage=6 last=500 min=24 max=183，取景显示 **50mm**（hide_prime=1） |
| run-hp19-pass-through | 主开关 Focal length display 切 Off | 页面 Hide 仍 On、`State Pass-through`、`Diag P1 Lp`；取景恢复原厂外观（无数字）；pref0 seq1 flags=2（enabled=0, hide_prime=1）；state enabled=0 last=0 |
| run-hp4/hp5-zoompatch | 直接内存补丁制造变焦（负结果） | 写入成功但 <1 s 被原厂周期性 0x2870 轮询写回 80/80；见 §9.4.1 |
| （历史，已被最终构建取代）run-hp3..hp12 / hp13..hp15 | 旧构建 `8c1c8b7e` / `e4ab345f` | 行为一致；`e4ab345f` 的 28 字符 State 后缀超宽被截断，故缩短为 `Active (hide on prime)` |

- **选择器初始高亮**：hp13/hp14/hp16/hp17 四轮均观察到选择器打开时高亮当前值（On 或 Off），直接按 OK 只确认当前值、不翻转、不写 pref（hp16 最终构建已复测）。旧 run-hp9 的单张 hide_picker 截图显示 Off 高亮未能复现，按非代表性截图处理，文档/交付包均不以它为准。
- 偏好卡记录（最终）：`PREF0 = 464c5046 02000000 01000000 01000000 b3fa4541`（seq1 flags1），`PREF1 = 464c5046 02000000 02000000 03000000 929be4e3`（seq2 flags3）；hp19（主开关 Off）`PREF0 = 464c5046 02000000 01000000 02000000 803dc150`（seq1 flags2）。

#### 9.4.1 QEMU 模型限制与变焦分支注入方法（事实）

- QEMU（zf-qemu）`hw/arm/nikon-z63.c` 的 nikon-zf 机器 init：`if (lens_on && !zf_profile.enabled) zf_profile={true,50,100}`；
  `hw/arm/nikon-zf-lens-profile.h` 的 `zf_lens_profile_reply` 对 0x2870 写
  `payload[20]=payload[24]=payload[25]=code(focal)` → **每次 0x2870 回复的最短/最长焦必然相等（80/80）**。
- `run-hp5-zoompatch/qemu.log` 可见原厂周期性轮询 0x2870（如 #192、#197…），解析缓冲区在 <1 s 内被重写，故直接内存补丁
  （hp4 单槽 / hp5 双槽）均失败（负结果留档）。
- run-hp18-final-reboot-on-zoom 用 GDB 软件断点：在 cave `0x48300318`（两条 `ldrb` 前）命中 4 次，每次置 `w11=24, w12=183`
  （QEMU 模型声明的 10–1000 mm 默认变焦代码）并把 PC 设为 `0x48300320` 跳过两条读指令；第 3 次返回后
  `state_at_hit={last:500, stage:6, lens_class:1, min:24, max:183, hide_prime:1, a_calls:1}`，截图显示 50mm。
  **性质说明：这是 harness 注入的镜头代码，不是模型自然回复**；它验证了 cave 在 min!=max 时的分支，真机变焦镜头行为仍待实测。
- 直读缓冲区（`mode [0xa04706b44]` / `buf4[0x14,0x15]`）只在 QEMU 的 80/80 上与旧 getter 版（`0x41067d10(0x1fb/0x1fc)`）结果对照一致（run-hp2 vs run-hp3）；不等值（24/183）路径由上述断点注入验证 cave 分支，未由原厂解析器自然产生。

#### 9.4.2 界面截图（证据原图在 `evidence/qemu/run-hp16/17/18...`）

![v2 插件页默认：两开关 On、State Active (hide on prime)](images/ui-page-v2-default-on.png)

![Hide on prime lens 选择器：打开时高亮当前值 On](images/ui-hide-picker.png)

![Hide 切 Off：State Active、Diag P1 Lp](images/ui-page-hide-off-50mm.png)

![重启后保持 Off：State Active、Diag P1 Lp](images/ui-page-reboot-off.png)

![重启后保持 On：State Active (hide on prime)、Diag P2 Lp](images/ui-page-reboot-on.png)

![取景：默认定焦隐藏（仅手掌图标）](images/liveview-prime-hidden.png)

![取景：Hide 切 Off 后定焦显示 50mm](images/liveview-hide-off-prime-50mm.png)

![取景：变焦分支（断点注入 24/183）显示 50mm](images/liveview-zoom-class-show-50mm.png)

![取景：重启后 Off 持久化显示 50mm（v2 先前构建，行为同）](images/liveview-reboot-off-50mm.png)

![主开关 Off：State Pass-through、Diag P1 Lp](images/ui-page-pass-through.png)

### 9.5 边界（v2 仍依赖真机确认）

- 真机定焦/变焦镜头在 0x2870 中上报的最短/最长焦代码是否如预期（定焦 min==max，变焦 min!=max）；若某变焦镜头两代码相等会被判为定焦。
- 真机 `card.files` 写卡在正常关机/冷热重启后的落盘行为（QEMU 只做了整机重启循环验证，没有真机冷/热重启之分；写后 close + 回读校验，无单独 flush 子操作）。
- 非 CPU 镜头保持原行为（helper 在非 CPU 分支返回 -1，不进入镜头分类，State 显示 `Pass-through`）。
- Diag 不再显示 min/max 代码（避免 UI 截断）；min/max 仍在 State 0x44/0x48（证据 json 记录）。

## 10. v3（2027-01-02）：真机 mode 2 修复 —— 改读原厂焦段缓存全局

> v3 构建：WLM **9,736 B**，sha256 `1794deaac7b0bab3911e3b178d56cde3483d74841529633abdd10b10f475cb0a`；
> 模板 976 B（0x3d0）sha256 `ed5c376a2041d77d69192f5ffba7f7e7d549231d8e7df72f2b4fee4b684bffb1`；离线校验 37/37 PASS；
> 交付 `deliverables/zf-focal-length-c301-v3-20270102/`（及同名 zip）。

### 10.1 真机失败（v2 `c0152d5e`）

- 用户反馈：两开关默认 On，接定焦镜头仍显示焦距，Diag `A4 B59 C4 H63 X1 P2 L-` —— `L-` 即 `lens_class=0`，没有进入定焦判定。
- 只读联机检查（Fenestra USB Debug：`WpdPtp('zf-c301')` + `Client.hello` + `RtosDebug`；先 `job_status`=idle，单会话只读、`writes=0/native_calls=0`；证据 `evidence/device/live-lens-probe-20270102.json`、`live-lens-probe2-20270102.json`、`live-focal-range-globals-20270102.json`）：
  - 镜头 NIKKOR Z 40mm f/2（buffer 11 内含 ASCII 名称）；`[0xa04706b44]`（stock lens mode）= **2**（QEMU 合成镜头时为 1）；
  - `[0xa046f8500]=0x5510`（bit0=0）、`[0xa046f8504]=0x17b0`（bit0=0）；v2 读的 buffer 4 两槽（0xa047004b4/0xa047005b8）前 0x30 字节全 0 → 0x1fb/0x1fc 读不到；
  - `0xa046fa540` 记录头 `55 00 03 00 03 00 00 28 00 2f 00 2e 00 ...`，byte[9]=0x2f（bit7=0）；正常 setter `0x41067930` 用 `2 - (byte[9]>>7)` 设 mode；
  - focal cache `0xa0297ba84=400`（40.0mm）；**`0xa0297ba90=400`、`0xa0297ba94=400`**（相等 → 定焦）。
- 根因：字段 getter `0x41067d10` 的表项分 mode：字段 0x1fb/0x1fc（tag=2）只在 mode==1 有效；真机 Z 镜头为 mode=2 时返回 0 → class 0 → 不隐藏。QEMU 合成镜头走 mode=1，所以此前没有暴露。

### 10.2 原厂对应与 v3 修法

- 反汇编 `0x4103c3cc`：在同一段状态计算中，默认分支（`[x29]>4` 及 case 0/2/4）用字段 0x1fb → 全局 `0xa0297ba90`、0x1fc → `0xa0297ba94`；case 1 分支用字段 0x95/0x94 → `0xa0297ba90`、0x93/0x92 → `0xa0297ba94`（同一 0.1mm 换算公式）。**推断说明**：开关选择子 `[x29]` 与 `[0xa04706b44]`(mode) 的直接关系未追溯；成立的事实是 case 1 所用字段 0x95/0x94、0x93/0x92 都是 tag=1（仅 mode!=1 有效），且真机 mode=2 时读值 40/0 与全局 400/400 吻合。
- 真机 live 值：mode 2 字段位于 buffer 10（基址 `0xa046fc540 + (flag4&1)*0x51e3 + 0xbb`）：0x95=buf10+0x6=40、0x94=buf10+0x4=0；0x93=buf10+0xa=40、0x92=buf10+0x8=0；0x12d/0x12c（buffer 12）=40/0 → focal cache 400。
- v3 cave helper：删掉 mode/buffer 读法，直接读 `[0xa0297ba90]`(lo) 与 `[0xa0297ba94]`(hi)（0.1 mm）：
  - lo==hi>0 且 ≤99990 → class 2 定焦（hide_prime=1 时隐藏，stage 7）；
  - lo!=hi → class 1 变焦（显示）；
  - 任一为 0/超界 → class 0 未知（不隐藏）。
- 与 mode 无关：QEMU mode 1 与真机 mode 2 都由原厂更新同一对全局；不再依赖字段表/槽位/flag。`verify.py` 检查改为 `prime_class_range_globals`（0xa0297ba90/94 常量）。
- 真机只读第二轮确认（用户换上变焦镜头，单会话只读；`evidence/device/live-focal-range-globals-zoom-20270102.json`）：mode=2，`0xa0297ba90=240`（24.0mm）、`0xa0297ba94=1200`（120.0mm）→ **lo≠hi → class 1 变焦（显示）**。定焦 40mm（400/400 等值 → 定焦隐藏）与变焦（240/1200 不等 → 显示）均已在真机只读确认。

### 10.3 v3 QEMU 回归（最终构建 `1794deaa`；收据 `evidence/qemu/v3-verification.json`）

| 运行 | 结果 |
| --- | --- |
| run-v3-default-off | 全新卡：focal_lo=focal_hi=500；页面 State `Active (hide on prime)`、Diag P0 Lp；Hide 切 Off → State `Active`、P1；2 次 MENU → 取景显示 50mm；state hide_prime=0 class=2 stage=6 last=500 |
| run-v3-reboot-off-on | 同卡重启恢复 Off（page State Active）；切回 On → P2；退出取景隐藏；state hide_prime=1 stage=7 last=0 class=2 |
| run-v3-reboot-on-zoom | 重启恢复 On：页面 State `Active (hide on prime)`、Diag P2 Lp；取景隐藏；GDB 断点在 `0x483002f8` 置 w11=240 w12=700 并跳至 `0x483002fc`（注入 lo!=hi）→ class=1 min=240 max=700 stage=6 last=500，取景显示 50mm（hide_prime=1） |
| run-v3-pass-through | 主开关 Focal length display 切 Off：页面 Hide 仍 On、State `Pass-through`、Diag Lp；退出取景原厂外观；state enabled=0 hide_prime=1 |

截图：`docs/images/ui-page-v3-default.png`（默认页：State `Active (hide on prime)`）、`docs/images/liveview-v3-zoombp.png`（注入 240/700 后显示 50mm）。

### 10.4 真机状态

- **v3 真机实测通过（DEVICE CONFIRMED，2027-01-02 用户回报「实现了，成功」）**：定焦默认隐藏、变焦照常显示、重启记忆均已确认。
- 依据：v1 基础显示已实测可用；v2 被真机否证（定焦未隐藏、Diag L-）；v3 按真机只读证据修复（定焦 40mm：mode 2、lo=hi=400；变焦：mode 2、lo=240、hi=1200）。

