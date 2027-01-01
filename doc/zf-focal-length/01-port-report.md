# zf-focal-length 移植分析（上游 29-focal-length → Fenestra v1.0 WLM）

> 日期：2027-01-01。范围：只读离线分析；未连接相机。
> 上游：QHXWL/zf-mods `main`（文档 `docs/features/focal-length.md`；记录 `scripts/library/features/29-focal-length.json`，
> 本地副本 `tmp/zf-mods-src`，sha256 见 `../../source/zf-focal-length/evidence/upstream_decode.json`）。
> 目标固件：Nikon Zf C 3.01 EG（`tags` 见 AGENTS；79,144,341 B，sha256 `6891edd2…fe08`）。
> 目标框架：Fenestra v1.0.0-zf-c301（`tmp/fp-src/fenestra-v1.0`）。

## 0. 结论摘要

1. 上游功能是 **stock-relative 二进制补丁集**（5 条记录）：3 个 4 字节代码站点 + 1 个 904 B 洞穴代码块 + 1 个 1760 B 数据块（stock `0x43873110` 表的拷贝，3 个入口改指洞穴小函数）。不是模块。
2. 它接在 stock 的 **Live View 变焦/焦距 OSD 指示器**（power-zoom 指示器）管线上：
   - `0x404432e8` 状态/变更检测函数：把「当前焦距」纳入变更判定并写入洞穴全局 `0xa04d83810`；
   - `0x4044342c` 同函数的「本帧显示哪些 OSD 项」判定：有可用焦距时把 `w22`（= `[G+0x31a]`，power-zoom 指示位）置 1；
   - `0x40428a64` 绘制函数：当洞穴缓存命中时，用 `%dmm` / `%d.%dmm` 整数格式化替代 stock 的 `%gmm` 浮点格式化（≥1000 mm 整毫米截断，避开 8 字节文本缓冲溢出）。
3. 焦距来源：洞穴 helper `0x408f51d4` 逐级校验 stock 运行期对象链，最后读 `[0xa0297ba84]`（0.1 mm 单位，上限 99990 = 9999.0 mm，超出按 0）；
   非 CPU 镜头（`[0xa046e6d1c] ∈ {0,2,4}`）返回 `-1`，让 stock 走原路径显示已注册的非 CPU 镜头焦距。
4. 上游的菜单开关（Setting ID `0x06000e20`，值 cell `0xa03e4e120`）不是 stock 在用设置：
   该 ID 在 stock 的「设置组→描述符表」里能查到（组 `0x0e`，条目 676，cell `0xa03e4e120`），
   但 stock 代码不直接引用该 ID/cell；zf-mods base 只是把它加入登记表（17 项）并用自己的菜单框架显示行。
   helper 里 `[0xa03e4e120] != 0 → 返回 0` 就是上游的「Focal length display」开关（0 = 显示，默认 0 = On；推断依据见 §4）。
5. **本插件的移植决策**：不复刻 zf-mods 菜单框架（在 Fenestra v1.0 下已被证实不显示，见 zf-more-ctrl `docs/01-port-analysis.md` §10.1/§11），
   开关改由 Fenestra 插件页承载（`Setup → WonderLantern → zf-focal-length`），设置持久化走模块自有的卡上双记录文件；
   洞穴代码用插件自有汇编实现（固定 VA `0x48300000` 的映射页），3 个站点用 `camera.nor.redirect/v1` 原地打补丁（与 zf-mf-conf lite 同一路径）。
   上游 helper 里的 `[0xa03e4e120]` 检查换成插件 State 里的 `enabled` 位。

## 1. 上游记录（事实，见 `../../source/zf-focal-length/evidence/upstream_decode.json`）

| 记录 VA | 长度 | 变更字节 | 形态 |
| --- | ---: | ---: | --- |
| `0x40428af4` | 4 | 4 | `ldrb w9,[x8,#0x31a]` → `b 0x408f5178` |
| `0x4044335c` | 4 | 4 | `b.ne 0x404433dc` → `b 0x408f5000` |
| `0x4044342c` | 4 | 4 | `tbz w23,#1,0x40443450` → `b 0x408f5070` |
| `0x408f5000` | 904 | 684 | 洞穴代码：B 蹦床（`0x408f5000`）、C 蹦床（`0x408f5070`）、`0x408f50a0` 的 3 条设置行 handler、`0x408f5120` base 共享 helper、A 蹦床（`0x408f5178`）、焦距 helper（`0x408f51d4`） |
| `0x408f7000` | 1760 | 441 | stock 表 `0x43873110` 的拷贝，3 个 32 B 条目（id `0x2af`/`0x2b4`/`0x2d7`）的指针改为 `0x408f50a0`（zf-mods 菜单行） |

- 全部 5 条记录的 preimage 哈希在 stock EG 上通过（`analyze_upstream.py` 断言）。
- 洞穴 0x408f5000 区块内非零段与反汇编见 `../../source/zf-focal-length/evidence/upstream_decode.json` 的 `cave.disasm_nonzero`。
- 数据块前 88 字节与 stock `0x43873110` 逐字节相同（`stock_origin_va`）。

## 2. stock 侧上下文（事实 = Ghidra 伪代码 + 反汇编）

设 `G = 0xa0341c9b0`、`H = 0xa0341d068`（G 的上一帧快照，字段一一对应）：

| G 偏移 | Ghidra 名 | 用途（按读取处） |
| --- | --- | --- |
| `+0x57` | `DAT_a0341ca07` | 状态字段（w26），变更检测比较项 |
| `+0x58` | `DAT_a0341ca08` | stock 焦距值（0.1 mm；来自快照 `0xa03455d64`） |
| `+0x9c` | `DAT_a0341ca4c` | 状态字段（w24） |
| `+0x17c` | `DAT_a0341cb2c` | 标志字（w23，bit0/bit1 参与显示判定） |
| `+0x31a` | `DAT_a0341ccca` | power-zoom 指示器标志（w22） |
| `+0x31c` | `DAT_a0341cccc` | power-zoom 数值（整数格式化路径用） |
| `+0x36/37/38` | `DAT_a0341c9e6/7/8` | 三个布尔（w19/w21/w20） |
| `+0x183` | `DAT_a0341cb33` | 状态位 |

- `0x40428a64 FUN_40428a64`（绘制）：遍历 `PTR_DAT_a028347d0`（0x50 步长表，计数值 `DAT_a028347ca`）找 `byte[1]==1` 的项；
  `[G+0x31a] != 0` 走整数格式（`[G+0x31c] % 10 == 0 → "%dmm"`，否则 `"%d.%dmm"`）；
  `== 0` 走 `%gmm`（`[G+0x58] / 10.0`，上限 99990）。格式串实测：`0x429f14ec="%d.%dmm"`、`0x429f14ef="%dmm"`、`0x429f14f4="%gmm"`。
- `0x404432e8 FUN_404432e8`（状态/变更检测）：读 G 的 8 个字段与 H 比较；变化时把 OSD 项 `*(u16*)PTR_DAT_a028347d0 = 1`，
  再按两组条件置 `item[1]=1`（第一组依赖 `w23&2`/`w26`/`w25`/`w24`；第二组依赖 `w23&1`/`w22`/三布尔）；
  末尾 `FUN_40434a7c()` 为真时 `*(u16*)item = 0x101`。
- `0x4103c3cc` / `0x410431fc` 读写 `0xa0297ba84`（焦距缓存；0xffffffff 表示未设）。
- `0x404432e8` / `0x40428a64` 的函数指针分别存在于数据表 `0x429e9b28` / `0x429e7a30`（OSD 项回调表，推断）。

## 3. 洞穴代码语义（逐条对应 `upstream_decode.json`）

### 3.1 站点 A（`0x40428af4` → `0x408f5178`，绘制）

```
ldrb w9,[x8,#0x31a]            ; 原指令
if (w9 != 0) goto stock 0x40428af8      ; power-zoom 优先
w14 = [0xa04d83810]            ; 洞穴缓存（=上游「last」）
if (w14 == 0) goto stock
w10 = helper()
if (w10 != w14) return         ; 缓存未同步 → 本帧不画（等状态函数重绘）
if (w10 < 0) goto stock        ; -1=none → stock 路径（非 CPU 已注册镜头用 stock %g）
w8 = w10
if (w8 >= 10000) w8 = (w8/10)*10    ; ≥1000.0 mm 截成整毫米
goto 0x40428b00                ; 整数/十分位格式化并绘制
```

### 3.2 站点 B（`0x4044335c` → `0x408f5000`，状态/变更检测）

```
cset w14, ne                   ; 原 b.ne 的条件
w10 = 0
if (w22 == 0 && (w23 & 1) != 0) {
    w10 = helper()
    if (w10 < 0) { if (w26 != 0 && w25 != 0) keep; else w10 = 0; }   ; w26=G.57, w25=G.58
}
if (w10 != [0xa04d83810]) { [0xa04d83810] = w10; goto 0x404433dc; }  ; 变化 → 重绘分支
if (w14 != 0) goto 0x404433dc else goto 0x40443360                   ; 原比较链
```

### 3.3 站点 C（`0x4044342c` → `0x408f5070`，显示判定）

```
if (w22 == 0) {
    w8 = [0xa04d83810]
    if (w8 != 0) { if (w8 < 0) goto 0x40443430; w22 = 1; }
}
goto 0x40443430 / 0x40443450        ; 原 tbz w23,#1 语义（0x40443450）或顺序体（0x40443430）
```

### 3.4 焦距 helper（`0x408f51d4`）

```
if ([0xa03e4e120] != 0) return 0                        ; 上游开关（0=显示）——本插件删除，改用 enabled
P = [0xa033749d0]; 对齐(8) 且在 [0xa02000000, 0xa3ffeff28] 内; [P+0x54]==3; [P+0xd0]==1
Q = [0xa03401c20]; 对齐(8) 且在 [0xa02000000, 0xa3ffefe8] 内; [Q]==8;
    idx=[Q+8]-1 <= 0x3f; R=[Q+0x10] 对齐且在 [0xa02000000,0xa3ffefe00] 内;
    S=R[idx] 对齐且在 [0xa02000000,0xa3ffeffa0] 内; [S]==0x061d0005; [S+8]==0; [S+0x20]==0
w = [0xa046e6d1c]; if (w <= 4 && (w & 1) == 0) return -1   ; 非 CPU 镜头协议
v = [0xa0297ba84]; return (v <= 99990) ? v : 0
```

（范围上界即 `0xa3fff0000 - {0xd8,0x18,0x200,0x60}`；这些上界常量与 `0xa02000000` = 1 GiB RAM 窗口起点一致。）

### 3.5 数据块 `0x408f7000`（不属于核心显示逻辑）

stock `0x43873110` 表（32 B/项）拷贝，3 个条目（`0x2af`/`0x2b4`/`0x2d7`）指向 `0x408f50a0`：
```
0x408f50a0: mov w1, #0xe20; movk w1, #0x600, lsl16; b 0x40916078
```
`0x40916078` 在 zf-mods base-essentials bank 里（stock 为 0 填充），是「翻转 Setting 0x06000e20 并刷新菜单行」的通用 handler。
=> 这部分纯属 zf-mods 菜单框架，**本插件不复刻**（见 §5）。

## 4. 上游开关语义（证据 + 推断）

- 事实：`0x40916078` 调 `0x403f6118`→`0x410a1d54`（getter）和 `0x403f611c`→`0x410a205c`（setter）；getter 走 `0x40fd93d0`→`0x40fdbc88`。
- 事实：`0x40fdbc88` 按 `(id>>8)&0xff` 查组表 `0x43ddd7c0`（0x30/组），`idx = base + (id&0xff)`，
  查描述符表 `0x43dc37c8`（0x18/项：`type@+0, cell@+8, desc@+16`）。`id=0x06000e20` → 组 0x0e（base 0x284=644，count 0x6c=108）→ idx 676
  → `type=9, cell=0xa03e4e120, desc=0x43dea440`。**该表项在 stock EG 里就存在**。
- 事实：stock 代码里无 `0x06000e20` 常量（movz/movk 扫描 0 命中），也无对 `0xa03e4e120` 的直接引用（Ghidra xref `[]`；仅 zf-mods 洞穴引用）。
- 事实：zf-mods base 把 `0xe1c/0xe20/0x1e1b` 三个 ID 加进 `0x409d1680` 登记表；`0x408f5120` 读 cell 并 `cset eq` 传 UI。
- 推断：上游把 stock 未使用的设置槽（`0x06000e20` / cell `0xa03e4e120`）挪作「Focal length display」，cell=0 表示显示（默认 On）。
  证据方向：helper `!= 0 → 返回 0（不显示）`；`0x408f5120` `cset w1, eq` 把 0 映射为「亮/On」；文档写「On by default」。
- **本插件不读也不写 `0xa03e4e120`**；开关一律走插件 State 的 `enabled`（1=On）。
  「Reset all settings 后回 On」在本插件不成立（Nikon 重置不会动卡上偏好文件）——记账为已知差异。

## 5. 本插件设计（Fenestra v1.0 WLM）

> 最终实现以 [02-design-and-verification.md](02-design-and-verification.md) 为准；下面是设计要点（已与最终代码对齐）。

- 3 个站点走 `camera.nor.redirect/v1` 的 1 批 4 B span（DDR 原地），原像/替换 SHA-256 写死在生成头里。
- 洞穴页：`core.memory` 分配 8,191 B → 4K 对齐 → `rtos.mappings` 映射到固定 VA **0x48300000**（与 zf-mf-conf 的 0x48200000 错开，避免共存冲突）。
- **State 与洞穴代码同页**，位于 `0x48300800`（直接寻址，无指针槽）；数据与代码同页要求映射属性为 **RWX**（`rtos.mappings` 的 attributes 低两位是权限选择：`2=RWX`、`3=RX`；`core.memory` 缓冲页 TRANSLATE 回 `0xC`，故映射用 `(attrs & ~3) | 2 = 0xE`。照抄 zf-mf-conf 的 `|3` 会得到 RX，洞穴写 State 即 permission fault；QEMU 实证见 02）。
- 洞穴内容（本插件自有汇编，`../../source/zf-focal-length/src/v1.0/cave.S`）：A/B/C 蹦床 + helper，逻辑与 §3 等价，只把上游「读 `0xa03e4e120`」换成「读 State.enabled（0 则不显示）」，
  并加诊断计数（a/b/c/helper 调用次数、b 变化次数、helper stage）。
- State（`0x48300800`，模块与洞穴共享）：`magic, enabled, last, a_calls, b_calls, c_calls, b_changes, stage, h_calls, err_stage, err_rc, progress, diag_attrs, diag_pa_lo, diag_pa_hi`（逐字段见 02 §3）。
- 启用/关闭语义（与上游行为对齐）：
  `enabled=0` 时 B 蹦床算出的 `w10=0`：若 `last != 0` 会写回 0 并走一次「变化分支」，让 stock OSD 项复位（否则 OSD 项可能留在可见态、stock 绘制 `%gmm(0)` 显示 "0mm"）；
  之后每次与 stock 变更检测等价；A/C 蹦床在 `enabled=0` 时直接走 stock 路径。
- UI：`Setup → WonderLantern → zf-focal-length`，根页标题 `focal length display`，控件：
  1. `Focal length display`（`FX_UI_SWITCH`，value = enabled）；
  2. `State`（`FX_UI_ACTION`）——`On`/`Off` + 当前焦距（如 `50.0mm`、`non-CPU`、`-`）+ `st<helper stage>`；初始化失败显示 `E<stage>:<rc>`；
  3. `Diag`（`FX_UI_ACTION`）——`A/B/C/H/X` 计数 + 偏好序号 `P<n>`（出错为 `PE<step>:<rc>`）。
- 持久化：`A:\FENESTRA\zf-focal-pref0.bin` / `zf-focal-pref1.bin` 双记录（magic/version/seq/index/checksum，同 zf-batt-num 的偏好格式），
  经 `card.files` 服务读写（不用 stock 文件函数）。
- 身份：模块 id / 卡文件名 / 菜单名 `zf-focal-length`（15 字符 → exFAT 卡；与 `fx_service_name(id,16,0)` ≤15 上限吻合），页面标题 `focal length display`。

## 6. 已知差异与边界（记账）

1. 设置菜单位置不同：上游把行注入原厂设定菜单「电池信息」上方；Fenestra v1.0 下 zf-mods 行注入不显示（zf-more-ctrl 证据），本插件按既有 Fenestra 插件惯例放 `WonderLantern → zf-focal-length` 页。
2. 「Reset all settings 回 On」不成立（偏好文件在卡上；Nikon 重置不清）。默认值 On（无文件时 enabled=1）。
3. 上游记录自带「≥1000mm 整毫米截断」（v0.5.7/8 修 live view 崩溃）；本插件照抄同一截断。
4. 上游状态为「仅在模拟中检查、真机未验证」；本插件同样只做离线 + QEMU 验证，真机行为待上机回填。
5. 与 zf-mf-conf 共用同一套映射/补丁路径但 VA 不同（0x48300000 vs 0x48200000）、站点不同（0x4042…/0x4044… vs 0x40e1…/0x40db…），无地址重叠。
