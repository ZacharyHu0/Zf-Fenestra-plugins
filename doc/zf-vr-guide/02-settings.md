# SETTINGS — zf-vr-guide v1.0

## 菜单行

| # | 行标签 | 值 | 默认 | 说明 |
|---|---|---|---|---|
| 0 | `Guide (box+dot+VR hold): On/Off` | On/Off | Off | 总开关；写入芯片运行参数 + 安装动态代码补丁；关闭还原；开启失败时内存状态自动回 Off（不改 GUIDE.CFG） |
| 1 | `Steady pixel shift: On/Off` | On/Off | Off | Guide 开启时附加 PSL/PSF 补丁并在 ENQ 钩子把像素位移帧改写为 Normal；Guide 关闭时仅存配置 |
| 2 | `Sport exposure as Normal: On/Off` | On/Off | On | ENQ 钩子把 w[2]==2 的曝光命令改写为 Normal，并补 0x0F0F/缓存步长字 |
| 3 | `Slow drift filter: On/Off` | On/Off | On | 前两轴 drift 五字 1150/60/86/-345/400 与芯片默认值互切（Guide 开启时即时写/读回） |
| 4 | `Save last burst record` | 动作 | — | 写 `A:\FENESTRA\GUIDEn.DAT`（n 最小未占用 0..99） |
| 5 | `Status` | 只读 | — | 状态提示 + `r<报告数> s<命令数> w<改写数>` |

## 卡上文件

- `A:\FENESTRA\GUIDE.CFG`：6 字节 ASCII `<guide><ps><sport><slow>\r\n`，每字符 `0`/`1`；缺失或格式错→默认 `0011`（Guide Off、Steady Off、Sport On、Slow On）。开机约 5 s 读（I/O 失败重试到 13 s 后默认）。
- `A:\FENESTRA\VRPARn.DAT`：2816 B（0xB00）芯片原始参数块备份；每次开启尝试读到块后先保存再校验（校验拒绝也会留下该次读到的块）；n 最小未占用 0–99；已有 100 个则拒绝开启。
- `A:\FENESTRA\GUIDEn.DAT`：记录文件，60 B 头（magic `VGR1` 0x31524756、version 1、bytes、shots、bursts、log_n、img_x/y、max_x/y、dot_x/y、reserved[3]）+ 每条 16 B（t_us:u32、pa:s16、pb:s16、x:s32、y:s32），最多 128 条。

## 代码补丁 span（由 camera.nor.redirect/v1 动态提交）

| 名称 | VA | 原字/原字节 | 新字 | 何时装 |
|---|---|---|---|---|
| ENQ gate | 0x40e82d64 | f81b0ffa a90163f9 a9025bf7 a90353f5 | 16 B 绝对跳板→vrg_gate_enq | Guide On |
| SMP gate | 0x40e81c44 | d2803708 79c03810 f2a07948 79c0280b | 16 B 跳板→vrg_gate_smp | Guide On |
| BLANK gate | 0x402dcfc0 | a9be53f5 a9017bf3 d2895114 f2a05f14 | 16 B 跳板→vrg_gate_blank | Guide On |
| STOP gate | 0x402b2be0 | 370002c1 37180321 372003c1 37080461 | 16 B 跳板→vrg_gate_stop | Guide On |
| BEGIN gate | 0x402b2ab0 | 370002e1 37180341 37200401 370804c1 | 16 B 跳板→vrg_gate_begin | Guide On |
| ACC A | 0x40e82fa0 | 71000b5f (cmp w26,#2) | 71000f5f (cmp w26,#3) | Guide On |
| ACC B | 0x40e83000 | 71000b5f | 71000f5f | Guide On |
| PSL | 0x40e85aa4 | 54000121 (b.ne +0x24) | 14000009 (b +0x24) | Guide On + Steady pixel shift On |
| PSF | 0x40e8733c | 321b03ea (mov w10,#0x20) | 5280140a (mov w10,#0xa0) | Guide On + Steady pixel shift On |

## 芯片运行参数写入（0xB00 块）

- hold 片：轴 0/1/2 各 22 B @ 0x12E/0x2AE/0x42E；只把相对偏移 0/6/20 的三个 s16 写成 0，其余 16 B 原样写回；写后回读。
- centre 片：2 B @ 0xAF0，由 0x0100 → 0x0000，写后回读；还原写回原值。
- drift 片：轴 0/1 各 36 B @ 0x46/0x1C6；五字 @0x46/0x62/0x64/0x66/0x68：原厂 1400/100/100/-350/400 ↔ 本插件 1150/60/86/-345/400；写后回读。
- 合法 ID：0xAF8 八字节 `20 22 10 07 45 4d 44 4d`。
- 请求：id `0xF040` 读 / `0xF041` 写，每次 ≤0x80 B；请求结构 0x30 B（+0 id u16、+4 芯片地址、+8 长度、+0x18 写源指针、+0x20 读目标指针）。
- 请求错误提示：`-31`→`Stabiliser not ready - try again`（1 s 内未被接受）；`-32`→`Stabiliser no answer - restart camera`（入队后 2 s 无回调，槽不释放）；`-33`→`Stabiliser request rejected`（code/status 非成功）；`-34`→`Stabiliser request still pending - restart camera`；`-46`→`Stabiliser readback mismatch`。
- 校验（写芯片前）：block ID；三轴 hold 片各三字（任一轴全 0→`Stabiliser already changed`；0/越界混合或越界→`Unexpected stabiliser hold words`）；centre 字（0x0100/0）；两轴 drift 五字（原厂或本插件值）。
