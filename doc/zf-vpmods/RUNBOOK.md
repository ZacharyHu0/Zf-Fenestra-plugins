# zf-vpmods v2.5 — 上机执行说明（Draft PR / 迁移进行中）

**版本：zf-vpmods v2.5（2027-01-01）— Draft PR / 迁移进行中（目标：完成 zf-mods 照片 + 视频功能迁移；Fenestra v1.0.0-zf-c301 / Nikon Zf C3.01）。当前有 3 项已复现未修缺陷 + 1 项结构风险（见 README「已知问题」），修完前仅作验证用。**

## 1. 需要哪些文件（4 个全部替换；shared.nor 为 627 条）

| 文件（dist/zf-vpmods/） | 放到卡上 | sha256 | 大小 |
| --- | --- | --- | --- |
| zfvpmods.wlm（UI 2.5.0） | A:\FENESTRA\zfvpmods.wlm | ae8d6e8c96c68d6891e97019de8faf2ea64c054492d96c1d79cbc9d922f8e5cb | 63,692 B |
| zfvpmods-shared.nor（627 条） | A:\FENESTRA\zfvpmods-shared.nor | 7d5f843dbd70a0f195e8e9b197485d233695c17bad40e872a09db5769410fe09 | 151,617 B |
| zfvpmods-video.nor（2004 条） | A:\FENESTRA\zfvpmods-video.nor | 9780111d1ce410cf64e45fa86200e9f037365b6abf5b7db758e8f138eb0726a1 | 288,237 B |
| zfvpmods-photo.nor（2818 条） | A:\FENESTRA\zfvpmods-photo.nor | b3e4aee6171c88203dc08c2796707d15b76ac55e51a4bad6174b0544bec5c876 | 385,539 B |

- 卡必须 exFAT；FENESTRA\BOOT.BIN 保持不动；旧 shared.nor（650/643/537/523 条版）绝不混用。
- 其它模块除你确认不冲突的独立电池插件外全部 .disabled（v2.5 已删 22-battery，不再与独立电池插件抢 22-battery 的那批显示 hook）。
- 若同时启用的其它插件先改了本包某个补丁落点的字节，模块 Phase V 校验会以 Error 19 失败关闭（blank 0/11、existing 0/0、不应用任何补丁）；此时请回报 Error 行原样数字。

## 2. 怎么操作

1. 在 dist/zf-vpmods/ 运行 sha256sum -c SHA256SUMS.txt，确认 5 行全部 OK（4 个卡文件 + VERSION.txt）。
2. 相机拨 OFF（若已无反应直接拔电池）；取卡；备份卡上旧 zfvpmods*。
3. 把 dist/zf-vpmods/ 下 4 个文件全部复制覆盖到卡 A:\FENESTRA\。
4. 若卡上有 FENESTRA\B_6891ED.FLG：不要手删；若开机进 Fenestra safe mode，在菜单里把 Enable 切一次确认后正常关机清除。
5. 插卡开机；等最多约 60–90 秒（读卡校验完成前别按键）。
6. 检查 Fenestra → ZF VP Mods：Version 应为 zfvpmods 2.5.0；Pages blank 11/11 | existing 3/3；Hooks menu_page ok; menu_text ok；Error none；Stage done。
7. 复测已知修复：视频菜单 → 画面尺寸/帧频，应正常打开并显示分辨率/帧率列表（不卡死）。
8. 修完前验证完请把 zfvpmods.wlm 改名 .disabled（当前版本有已知稳定性问题：关机再开机可能需拔电池、H+/C15/C30 设置不生效）。

## 3. 结果需要什么

必填：模块页全部行（Version / Pages / Hooks / Error / Stage）；第 7 步录制规格页是否正常打开；是否出现 Error（原样抄 Error 行与 detail 数字）；是否测试了 H+/C15/C30/关机再开机及结果；是否联机（USB 联机时不要测回放，相机联机不提供回放）。

### 判定标准（全通过）

- 离线/静态：g_error=0、g_stage=3；entries=5449（=3627 SOLID+1822 LIVE）；verify_ok=3238、verify_bad=0、cave_skipped=2211、ddr_entries=3209、xip_entries=418、live_entries=1822、live_bad=0、solid_bad=0、write_bad=0、pa_faults=0；apply_files_ok=6、apply_entries=5449、apply_ddr_ok=3209、apply_cave_ok=2211、apply_xip_ok=418、apply_live_ok=1822、apply_page_errors=0、apply_xip_pages=54、shadow_count=54、pool_used=77、blank_installed=11、existing_installed=3/3、hook_installed=2（hook_state=[1,1]）。
- 屏幕：zfvpmods 2.5.0 / Pages blank 11/11 | existing 3/3 / Hooks ok / Error none / Stage done；「画面尺寸/帧频」页正常打开。

### Error ≠ none 时还要回填（错误码）

1 生成表不一致；2 池耗尽；3 AT S1E1R 失败；4 MMU 走页失败；5 不支持的叶跨度；6 PTE 发布失败；7 拆分表 PA 别名不符；8 空白页非零；9 hook 复制页丢路由分支；10 hook 路由超时；11 页补丁原字不符；12 card API 解析失败；13/14/15 读卡 open/read/close 失败；16/17/18 FNOR 头/目标/元数据错；19 原像 SHA 失配（detail=(文件索引<<24)|条目索引；1=shared、2=video、3=photo）；20 payload SHA 失配；21 没有可写 VA/PA 路径。Error 19 说明别的插件或运行期状态先改了我们要校验的字节——模块 fail-closed 不会应用任何补丁。

## 4. 修复后的完整验收/回归步骤（给后续修法用）

1. 模块页：Error none / Stage done / Hooks ok。
2. faster H+：照片拍摄菜单 H+ fps 选 17 fps，退出重进仍显示 17 fps；释放模式 H+、快门 ≥1/1000 s 连拍 RAW：实测应明显高于 12fps（目标 ~16–17fps），且连拍快门声均匀（不再忽大忽小）。
3. C15/C30 速度对：选 20/30，C20 图标下实测应约 19.98fps（不是仍 15fps）；C25 应约 24.98fps。
4. C15/C30 RAW：SDR 下照片拍摄菜单与 i 菜单「图像品质」应可选 RAW / RAW+JPEG / JPEG（不再灰显 NORMAL 锁死）。
5. 关机/开机（核心回归）：正常关机 → 屏幕正常熄灭、不冻结；等 3–5 秒，不拔电池直接开机 → 正常亮屏启动；确认 H+ fps / C15-C30 速度对 / release-mode 都保持。连续「关机→开机」3 次全部正常。
6. 3:2 Open Gate 防回归：ProRes 422 3:2 行从视频拨回照片不黑屏、不进 safe mode。
7. 回放：先拔掉 USB 线（联机状态不提供回放）再按回放键，应正常进图库。
8. 任何一步失败：记录模块页 Error/Stage、哪一步失败、是否需拔电池、实际帧率（测量方法）与屏幕照片。

## 5. 恢复 / 回滚

- 关机取卡，把 FENESTRA\zfvpmods.wlm 改名 zfvpmods.wlm.disabled（或把 4 个 zfvpmods* 移出卡），插回开机；若进 safe mode 在 Fenestra 菜单切一次 Enable 清 B_6891ED.FLG（不要手删）。
- 模块只改内存/页表，不刷闪存；若关机再开机无反应，直接拔电池。
