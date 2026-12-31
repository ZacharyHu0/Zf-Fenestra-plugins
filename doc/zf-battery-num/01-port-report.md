# zf-battery-num 移植报告（v0.x r10 → Fenestra v1.0 → v2 改名）

日期：2026-12-31（v1）；2026-12-31 改名 v2
目标：Fenestra v1.0.0 `v1.0.0-zf-c301`（GitHub tag `v1.0.0-zf-c301`，commit `be60ed0cbd80f2053021be73543f084c648e437e`）
模块：`zf-battery-num`（v2，改名前 v1 为 `show-bat-num-zf`）
证据：[`source/zf-battery-num/evidence/`](../../source/zf-battery-num/evidence/)；代码：[`source/zf-battery-num/`](../../source/zf-battery-num/README.md)

证据标记：**[实测]**＝工具输出/主机运行；**[核对]**＝源码或字节级比对；**[推断]**＝由文档/代码推得但未运行验证；**[未知]**。

## 1. 结论与架构取舍

- **适配方式**：保留原 v0.x 架构（EL0 服务模块 `module.c` + `native_sdk.c` 异步加载并托管内嵌 EL1 companion 二进制），
  没有改写成 v1.0 的 `--native` v4 EL1 模块；只把 EL0 两文件按 v1.0 SDK 重新编译并修两处 ABI；
  native companion（6960 B）逐字节不变。这样保留原模块菜单开关/禁用语义与已验证的 companion 二进制。**[核对]**
- **旧 v0.x r10 包不能在 v1.0 上直接用**：r10 的 `FxUiControl` 是 384 B / ABI 1，v1.0 核心强制
  `q->bytes == sizeof(FxUiControl) == 672` 且 ABI 为 2（或 1 归一化），384 B 会被 `FX_ARGUMENT` 拒绝；
  模块入口在第一页 UI 发布处因 reply 非 `FX_OK` 返回 3 退出。**[核对]**
- **v1 → v2**：v1（模块 id `show-bat-num-zf`，`show-bat-num-zf.wlm`，sha `f74a586d…4fec`）已由用户
  **2026-12-31 真机确认实测可用**；随后按要求把模块 id / 卡内文件名 / 根页面标题全部改为 `zf` 开头的
  **`zf-battery-num`**（v2，`zf-battery-num.wlm` 19532 B，sha `e5ea03cb…a904`）。v2 只改名称与标题文本，
  companion 不变；v2 未单独上机。**[实测/核对/未知]**

## 2. v0.x → v1.0 差异与处理

### 2.1 必须处理的 ABI 断点（均已处理）

| 项 | v0.x link81 头文件 | Fenestra v1.0 头文件 | v1.0 核心行为（源码） | 处理 |
|---|---|---|---|---|
| `FxUiControl` | 384 B，ABI 1（`FX_UI_TEXT=48`，`options[8][32]`） | **672 B，ABI 2**（`FX_UI_CONTROL_BYTES=672`，`label/text[128]`，`options[8][48]`） | `src/platform_ui_store.c`：`q->bytes != sizeof(FxUiControl)` 即 `FX_ARGUMENT`；`abi` 接受 2 或 `FX_PLATFORM_ABI(1)` 并归一化为 2 | `module.c` 加 `_Static_assert(FX_UI_CONTROL_ABI==2 && sizeof(FxUiControl)==FX_UI_CONTROL_BYTES)`，控件 `.abi=FX_UI_CONTROL_ABI`；用 v1.0 头文件重编（`sizeof` 自动 672） |
| `FxHookProgram` | 1576 B，32 步（`FX_HOOK_STEPS=32`） | `FxHookProgram` 6184 B / 128 步；`FxHookProgramV1` 1576 B / 32 步 | `src/hooks.c` 接受两种上传尺寸，并把 32 步 V1 自动升为 128 步内部布局 | `native_sdk.c` 程序对象改用 `FxHookProgramV1`（上传仍 1576 B / 3 个 768 B 分片）；`test_loader.c` 同步校验 `abi=1, bytes=1576` |

主机 gcc 对原始头文件的实测尺寸：v0.x `FxUiControl=384 / ABI1; FxHookProgram=1576 / 32 steps`；
v1.0 `FxUiControl=672 / ABI2; FxHookProgram=6184 / 128 steps; FxHookProgramV1=1576`。

### 2.2 逐项确认未变的 v1.0 服务面（源码核对）

- **模块格式与目标身份**：v1.0 打包器生成的包为 `.wlm` v2、header 128 B、`entry_abi=1`（服务 ABI）、
  `required=0x3b0000`（QUERY|MEMORY|NATIVE|MENU|BINDING，与 r10 相同）；target identity
  `6891edd2…fe08` 与 `targets/zf-c301.json` 的 `module_identity` 一致。`validate_package` PASS。**[实测]**
- **命名绑定**：v1.0 `src/platform_native.c` 仍提供 `core.translation`（FUNCTION）、`rtos.mappings`、
  `core.machine`、`core.memory`、`core.hooks`（后四者 DEVICE/HOOK）。**[核对]**
- **`FX_BIND_DECLARE`**：v1.0 `src/platform_bindings.c` 仍允许 owner（capabilities 含 `FX_SDK_NATIVE`）
  声明 FUNCTION/TABLE 绑定；loader 构造的 `FxBindingInfo`（120 B）逐字段满足要求；`binding_open` 对已声明
  FUNCTION 返回 lease token，`FX_VM_CALL.value` 用它解析。**[核对]**
- **`FX_BIND_INFO`**：v1.0 `binding_info` 仍把 `module_identity` 32 B 放进 `reply.value[0..3]`，与 loader 的 `ID` 校验一致。**[核对]**
- **`core.memory`**：`ALLOCATE`（导出地址）、`WRITE`（request+数据）、`FROM_MODULE`/`TO_MODULE`、`COPY` 判定与旧核心同构；
  `fx_platform_module_range` 允许读取模块镜像内任意段（RO/RW）。**[核对]**
- **`rtos.mappings` 根编号**：v1.0 把请求 `root 0..2` 映射为 `root+1` 后取 `source->roots[root-1]`，与旧核心完全一致；
  `private_roots=mapping_private(state)`（`state+0x38`）同旧；请求/信息结构逐字段同旧。**[核对]**
- **`core.machine` / `core.translation`**：`FX_MACHINE_INSTRUCTIONS` 仍被接受、`FxMachineRequest` 同旧；
  `core.translation` 仍为 `fx_translation_probe(address, access)`，参数 `(code_base, 0)` 返回 PAR_EL1，loader 的 `bit0==0` 判定不变。**[核对]**
- **`core.hooks`**：`make_program` 的 3 条 before 指令（`CONSTANT reg7=gate, CALL dispatch, RETURN`）符合 v1.0 `fx_hook_program_check`
  （`table/expected` 非零、`expected&3==0`、`offset&7==0`、`before_count≤32`）。**[核对]**
- **UI 字段与层级约束**：v1.0 要求 CHOICE `option_count>0 && value<option_count`、DIALOG `value≤1`、
  label/text/options 非空合法 UTF-8、parent 为活 PAGE；本模块 5 个控件（page 1 / action 4 / choice 5 value 0..4 / dialog 2,3，parent=1）
  均满足，且各 id 类型/parent/flags 恒定。**[核对]**
- **UI 事件**：v1.0 无事件返回 `FX_EMPTY`、事件 `bytes=sizeof(FxUiEvent)=24`（仅文本输入事件为 152 B）；模块不产生文本输入事件，判定兼容。**[核对]**

### 2.3 行为差异与风险：Phase A 提前加载

- v1.0 新增 4 级生命周期与分级启动屏障：`required|optional` 含 `FX_SDK_NATIVE` 的 EL0 模块被
  `fx_module_classify_boot_flags()` 判为 `FX_INDEX_CACHE_FLAG_EARLY`（Phase A，在 `boot_settled=1` 前运行；
  `include/fenestra_module_lifecycle.h`、`docs/module-development.md`）。旧 link81 快照未见该分层机制。**[推断]**
- 影响面：首次 `PREPARE→LOAD_SETTINGS` 会调用原厂卡文件包装（`0x402e661c` 等）读取
  `A:\FENESTRA\bat-num-pref*.bin`。若早期阶段卡接口未就绪会得到 `Settings: error`（电量叠绘仍可用，改选 Refresh 可重试保存）。
- 有利旁证（源码核对，非实机）：v1.0 模块加载器在 Phase A 装载/预读 `.wlm` 时就走
  `src/platform/common/port_loader.c` 的 `fx_port_card_open(path,0,0)` → 板级 `card_open`（= 原厂 `0x402e661c`）。
- **经验证据**：v1（同一逻辑、旧名）已由用户 2026-12-31 真机回报实测可用，说明 Phase A 下首次设置读取/绘制钩子在真机上可以工作。
  细分时序（设置读写在早期阶段的具体耗时/边界）未单独仪器验证。**[未知]**

## 3. 源码改动（相对 v0.x r10）

只改了 5 类位置；其余源文件（含 `native_blob.h`、`native_payload.c`、`native_preferences.h`、`native_policy.h`、
`native_sdk.h`、`test_native.c`、`test_preferences.c`、`test_status.c`）与 r10 逐字节相同：

1. `module.c`：加入 v1.0 UI ABI 编译期断言；控件 `.abi` 由 `1u` 改为 `FX_UI_CONTROL_ABI`（2）；根页面标题
   v1 时仍为 `show-battery-num-zf`，**v2 改为 `zf-battery-num`**；注释更新。
2. `native_sdk.c`：`program` 与 `make_program` 临时变量改用 `FxHookProgramV1`。
3. `status_text.h`：仅注释（说明 v1.0 字段 128 B，本文件仍限 47 字节）。
4. `test_loader.c`：上传缓冲/解析类型改 `FxHookProgramV1`，断言 `HOOK_BEGIN` 尺寸与 `abi=1, bytes=1576`。
5. `test_ui.c`：断言 PUT 的 `q->bytes==672` 且 `c.abi==FX_UI_CONTROL_ABI`；根页面标题断言 `zf-battery-num`。

native companion 未重编：`native_blob.h` 仍是 r10 的 6960 B（sha256 `652da5409c69638553f2554c3d27b68b8324605a75cc16db531e7df26c0723a0`），
偏移 `fm_control=4708`、`fm_dispatch=4624`、`fm_state_pointer=6952` 未变，零重定位；它只调用原厂 Zf C3.01 固件地址，
与 Fenestra 版本无关。**[核对]**

## 4. v2 改名对照（2026-12-31）

| 项 | v1（已作废，旧名） | v2（当前） |
|---|---|---|
| 模块 id | `show-bat-num-zf` | **`zf-battery-num`**（14 字符 ≤15） |
| 卡内文件名 | `FENESTRA/show-bat-num-zf.wlm` | **`FENESTRA/zf-battery-num.wlm`** |
| 根页面标题 | `show-battery-num-zf` | **`zf-battery-num`** |
| .wlm 大小 / sha256 | 19540 B / `f74a586d383e81930f980e395944bf81e1382eefc5de08b0608c5fa592664fec` | 19532 B / `e5ea03cb6ff69bd52eaa208e4a9fdeedb0e4473368a431a4d3c5fd978b93a904` |
| 真机状态 | 用户 2026-12-31 回报**实测可用** | 改名重编版，未单独上机 |
| 设置文件 | `FENESTRA/bat-num-pref0/1.bin` | 不变（保留即可沿用旧设置） |

撞名检查：对`plugin`、旧快照 `modules`、`deliverables`、`devtools/zf-port` 做文件名与文本搜索，`zf-battery-num` 仅命中本插件自身（外部 0 命中）。

## 5. 来源与验证（全部离线、主机侧）

| 项 | 结果 | 证据 |
|---|---|---|
| Fenestra v1.0 来源核对：本地快照 vs GitHub tag `v1.0.0-zf-c301`（commit `be60ed0c…437e`） | 900/900 跟踪文件逐字节一致（0 缺失、0 不同） | `source/zf-battery-num/evidence/source-provenance.json` |
| v1.0 构建器重建（`--id zf-battery-num --target zf-c301 --required 0x3b0000 --optimize s`） | PASS，产物与 dist 逐字节相同（19532 B / `e5ea03cb…a904`） | `evidence/build_receipt.json`、`evidence/module.json` |
| v1.0 包预检（`module_header.validate_package`） | PASS（v2 / 128 B / entry_abi 1 / caps 0x3b0000 / 4 段 / 5 重定位） | `evidence/package-verify.json` |
| 5 项主机测试（native / loader / ui / status / preferences），gcc `-std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined`，include 指向 v1.0 `include/` | 5/5 PASS | `evidence/host-tests.txt` |
| 原厂 Zf C3.01 EG 绑定复核（159 项） | PASS（159/159） | `evidence/eg-bindings-verification.json` |
| 包内字符串检查 | 含 `zf-battery-num`，不含旧名 `show-battery-num-zf` / `show-bat-num-zf` | `evidence/package-verify.json` |
| 旧 r10（v0.x）交付与源码未被修改 | PASS（哈希与 r10 收据一致） | `evidence/build_receipt.json` |

## 6. 未验证 / 限制

- **v2 未单独上机**：只改模块名与标题文本；v1 逻辑已由用户真机确认可用（2026-12-31 回报）。
- **未跑 v1.0 模拟器/QEMU/Unicorn**：本轮环境无相应仿真器。
- v1.0 上游 `physical_qualified` 仍为 false（上游文档自述）；本插件上机按 `doc/zf-battery-num/RUNBOOK.md` 回填。
- 设置持久化的物理卡断电耐久、早期 Phase A 卡 I/O 详细时序、多插件并存影响未单独验证。
- 本仓库不包含 Nikon 固件、密钥或受保护归档；`native_blob.h` 为自有 `native_payload.c` 编译产物（无固件字节）。
  构建依赖 Fenestra v1.0 SDK（头文件与 `src/memory.c` 不随本仓库分发，遵循其上游许可 `PolyForm-Noncommercial-1.0.0` + `EXCEPTIONS.md`）。
  本目录源码沿用本仓库根 `LICENSE` 的默认声明（GPL-3.0-only，见 `source/zf-battery-num/README.md`）；
  内嵌 companion blob 由 `native_payload.c` 与 SDK 的 `src/memory.c` 等一起编译生成，再分发/使用前请自行确认与 Fenestra 上游许可的兼容性。
