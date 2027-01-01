# 旋转舞台部件、流派文件夹、分支/大球与手动判定直方图实机验证 · 2026-12-22

在 [pc27](../pc27/README.md) 完成真实 `SRC_ALPHA, ONE` 加色混合、彩虹加载过场、`OptionPanel` 修正、结算判定详情页与关键帧细节动画后，本轮继续补齐以下 4 项核心缺口并完成宿主与 Vita3K Vulkan 实机手动击打验证：

## 1. `.otanim` 任意旋转/斜切四边形与 `clear` 头部动画

- 审计发现 `header/common_0.otanim` 中每 120 帧有 **720 / 7800（9.2%）** 次绘制被 `otanim.c` 的 `is_upright()` 静默丢弃（包括波浪间跳跃旋转的金鱼）。
- 在 `port/app/src/gfx.h`、`gfx_soft.c`、`gfx_vita2d.c` 新增 `gfx_texture_draw_quad()`（宿主走重心坐标双三角光栅化，Vita 走硬件 `vita2d_draw_array_textured` `TRIANGLE_FAN`）。
- `otanim.c` 移除丢弃逻辑，直绘全部旋转/斜切部件；同时保持 `p->blend` 混合模式。
- `stage.h` / `stage.c` 新增 `stage_draw_ex(..., is_clear)`，演奏过及格线时原地切换 `header/common_0.otanim` 的 `"clear"` 剪辑（不增加额外常驻显存）。

## 2. 流派文件夹浏览、随机选曲与 200 ms 背景交叉淡入

- 选曲轮盘按 `L` / `R` / `△` 在「全部歌曲」（默认黄主题，兼容 `pc22` 对照基准）与「流派文件夹」间切换（右上角 `L / R · 流派文件夹 / 全部歌曲` 胶囊）。
- 文件夹视图接入 `song_select/box/bar_genre/{1..10}.png`、`folder_graphic/{1..10}.png`、`box_chara/{0..9}.png`（保持源 1:1 比例不拉伸）、`bar_random.png`（随机选曲）、`bar_genre_back.png`（返回）及 `song_count_balloon.png` 曲目计数气泡。
- 切换流派时按上游 `GenreFadeMs = 200` 交叉淡入 `song_select/box/background/%d.png`。
- 截图：宿主 [select_folders](select_folders.png) / Vita3K [v_folders](v_folders.png)。

## 3. 谱面分支标记（`game/branch`）与巨型大球（`game/kusudama`）

- `port/tools/optimize_assets.py` 增补 `game/branch`（40 KB）与 `game/kusudama`（0.5× 预缩约 1.1 MB）并已 staging。
- `songlib.h` / `songlib.cpp` 将 `tja.hpp` 已解析的 `has_branch` 透传至 `OtpvLoadedChart`。
- 演奏轨道在含 `#BRANCHSTART` 谱面上显示 `game/branch/master_bg.png` 与 `game/branch/master.png`（当前 `tja.cpp` 固定走 `#M` 路线）。
- 接入 `game/kusudama/{kusudama/0..4,renda,counter}.png` 大球下落、击打膨胀、计数弹跳与 5 帧开启淡出动画（参数对齐 `ref/OuRustTaiko/src/effects.rs` `ball` 模块）。

## 4. 验证记录

- **宿主（`fairy stage`）**：`./port/tools/preview.ps1 -Out C:/Temp/otp28/host -Songs C:/Temp/otp-reference01/Songs`，AUTO 456 良 / 0 可 / 0 不可 / 87 连打 / 1007340 分，`Result -> wheel OK`；[play](play.png) 已确认旋转金鱼回归，[select](select.png) / [select_folders](select_folders.png) / [result](result.png) / [result_detail](result_detail.png) 正常。
  - `compare22` RGB MAE：`credit 6.53`、`select 31.57`、`select_diff 12.44`、`play 35.62`、`result 17.17`。
- **VPK 构建与完整性**：`cmake -S port/app -B C:/Temp/otpv-vita -DCMAKE_C_FLAGS=-fno-inline-functions && cmake --build C:/Temp/otpv-vita` 零警告零错误；`dist/OurTaikoPlayV.vpk` `51,428,681` 字节，545 条目 CRC 全部通过，SHA-256 `50B71135D196976EF89196AA3A24E116E140F79E47D27BD087FEA7064370E6A1`；Vita3K 解包 545/545 字节一致。
- **Vita3K Vulkan 手动击打与文件夹实跑**：
  - [v_folders](v_folders.png)：`L/R` 进入流派文件夹、粉色背景交叉淡入与 `动漫` `box_chara` 正常。
  - [v_play_manual](v_play_manual.png)：`Input Calibration` 实机手动击打显示 `+56ms` 红字、`8920` 橙色加分、加色 `outer_ok.png`、`common_1` 柔和灯笼光晕及 `header/common_0` 旋转金鱼。
  - [v_result_manual](v_result_manual.png) / [v_result_detail_manual](v_result_detail_manual.png)：历史最高分 `490740 ↑`，本次手动击打 1 良 / 6 可 / 49 不可，判定详情页实机绘制彩色直方图（`平均偏移 +37.7 ms`、`标准差 9.4 ms`、`绝对平均 37.7 ms`、`偏晚 7`）及均值白线。
  - `OTPV_PERF` 38 组采样稳态 `fps10=584~595`、`free_user=118489088`（约 113 MiB 空闲）。
- **1:1 背景滚动回归**：
  - `host_select` `phase=4 y=318 err=3.9e-7`、`host_diff` `phase=8 y=318 err=4.7e-7`
  - `v_select` `phase=228 y=318 err=1.6e-7`、`v_scroll` `phase=294 y=318 err=1.2e-7`（间隔 1.040 s，横移 `66 px`）

## 余项（仍待后续推进）

- **大型场景与模式**：`game/ending/*`（166 张原图共 `64.66 MB` 未打包，需按关键帧/尺寸裁剪策略再接）、搜索/排序对话框、段位道场（`Dan`）、对战/故事/双人模式、在线账号与排行榜、完整 90 帧里魔王翻面动画（`ura_change`）。
- **玩法与细节**：分支动态切换（目前 `tja.cpp` 固定读取 `#M` 路线，仅静态显示 `master` 标识，未实时切 `#N`/`#E`/`#M` 与 `level_up/down`）；`TimingPage` 音频/判定偏移一键校准保存；`entry_bg.txt` / `rank_result*.txt` 完整逐帧回放器；`game/kusudama` 尚缺含 type-9 大球谱面的 Vita3K 实机截帧验证；部分日文图集汉化；3D 咚酱模型与表情状态机。
- **真机测试**：PS Vita 1000 实体机测试自定义 `SceGxmFragmentProgram`、任意旋转 `vita2d_draw_array_textured`、长时间滚动显存峰值、帧率与打击延迟。
---

## 追加修复（2026-12-22 06:3x，SongTransition 过场按 loading_song.txt 重做、黄条掠过等）

### 难度确认后的过场（SongTransition.cs / loading_song.txt）
- 关闭段：frames 5..55，532 ms，**在难度选择画面上**播放（先 render_select 再叠过渡）。
- 停驻：frame 55（SongLoadingScene.minimumSeconds=2 秒内保持标题/角色/星星/光带）。
- 打开段：进入 PLAY 后以 frames 60..109 覆盖演奏画面播放约 532 ms，然后释放 `global/rainbow_transition/` 贴图。
- 素材与层级按 SceneSwitcher.prefab：
  - CurtainLeft/Right 用 `rainbow_bg_top.png`（960×scale×1080，中心 tx 轨道）；
  - full 用 `rainbow_bg.png`（frames 35..78）；
  - Glow 用 `rainbow_bg_bottom.png` 的 RainbowGlow 子图 (staged 0,144,800,256) 加色混合，alpha 按 #55@3；
  - Band 用 RainbowBand 子图 (0,0,800,128)，中心 (960,400)，宽 1600*(0.25+0.75*info)→1600，高 256；
  - 11 个 RainbowStar 子图 (0,416,64,64)，按源码 11 个坐标与 scale；
  - Don/Katsu 用 chara_left/right（staged 280×280 源，画 560×560），按 loading_song `don/katsu` 轨道；
  - Hint 用 chara_center.png（staged 960×256 源，画 1920×512）；
  - Title/Subtitle 位于 (960,382)/(960,462)，alpha = info。
- 修复 staged 半分辨率贴图仍按原尺寸取 UV 导致 Band/Stars/角色错位的问题。

### 黄条（5/6 连打）结束后掠过
- 对照 `NoteLaneRenderer.cs:411` `scrollsOn = note.IsDrumroll ...`：
  渲染循环对 `OTPV_NOTE_ROLL/BIG_ROLL` 在 `state==4` 后仍继续绘制，直到头部/尾部完全离开轨道；
  moji 循环同步处理。普通音符与气球仍按原逻辑移除。

### 其他（本轮一并）
- GOGO fireworks：`gogo_timer` 初始 -1，首个 GOGOSTART 才从 0 开始，结束后继续计时让烟花播完；
- AUTO 游玩不写入最高分（`finish_song` 仅在 `!auto_play` 时发 SAVE_SCORE）；
- 原版音效接入：don/ka（咚/咔/大/菜单）、balloon_pop、entry/select_mode、ura_switch、cancel、voice_start_song_1p、combo 50/100..1000_1p；
- 小动画：Entry street_lit/glow/twinkle、轮盘 glow 呼吸、音符表情 Alternate/Angry、combo/score TextStretch；
- TJA：跨行 token 流解析（只有逗号结束小节）、空小节保留、`#BPMCHANGE` 在小节内逐 slot 生效；
  `幽霊楽団 PG-mix` 541 音符、95.6s、AUTO 98.7s 到 Result，540 良/0 可/0 不/1001800 分/clear=1。

VPK：51429493 B，SHA-256 `20E1F56ED03395D28C465571650BCCF45A28059C4627A278814189542979ABE4`；已部署到 Vita3K。
---

## 追加修复（2026-12-22 06:5x，结束动画/过场与结算节奏按原版重做）

- **谱面结束后的 EndingView 动画 + 过场**
  - 结束点改为 `SongEnd.Of`：最后一个音符/连打尾 + 2.0 秒。
  - 失败/通关结束动画 3.0 秒；Full Combo / Donderful 5.4166665 秒（与 `EndingFail/Clear/FullCombo/Donderful.anim` 的 `m_StopTime` 一致）。
  - 期间停止判定/输入，演奏画面继续播放，音乐自然进行；结束后切入 Result，Result 自身再从黑场淡入。
  - 用原版 `game/ending` 素材补了各冠种结束标题弹出（fail_s365 / clear_s411 / fullcombo_s234 / donderful_s140）与 Full Combo/Donderful 彩纸；结束时发出 game/fail、clear、full_combo、donderful_combo 原版音效。
  - 说明：当前是原版 Ending 素材的关键层演出，`Ending.prefab` 26 层逐层动画仍未完全还原（余项）。
- **结算揭示节奏按 ResultSequence.cs**
  - FadeIn 100 ms + 316.67 ms；
  - WaitGauge 100f（833.33 ms），之后每格 7f（58.33 ms）填充魂槽；
  - WaitScore 100f，随后 5 行判定每 50f（416.67 ms）落下一行；
  - 第 5 行后 100f（833.33 ms）才显示总分；
  - 分数后 500f（4.1667 秒）显示评级，有评级再 2 秒后显示皇冠，通关再 150f（1.25 秒）显示 Message；
  - 去掉旧的 0.45 秒总分快速滚动和“开局全部判定显示”。
- 验证：宿主 preview 通过；`ending_test` 确认 3 秒/5.42 秒结束动画后进入 Result，13 秒结果页完整显示分数/评级/皇冠/Message；`幽霊楽団 PG-mix` AUTO 仍正常到 Result。

VPK：51694273 B，SHA-256 `716513C94483C2BF1C4B2863E1B0270D0202C24F1CD9CD1AEB24D1F94D61E9E0`；已部署到 Vita3K。

---

## 追加修复（2026-12-22 16:4x，Ending 26 层逐层动画完整还原）

### Ending.prefab 26 层动画烘焙回放（取代关键层近似）
- 新增 port/tools/ending_bake.py：解析 
ef/OurTaikoPlay/Assets/OurTaiko/Generated/Ending.prefab（26 个 Layer Image 节点、子节点顺序=绘制顺序、根锚点 (0.6296875, 0.58522725) → 设计坐标中心 (1209, 447.95)）与 Clips/Ending{Fail,Clear,FullCombo,Donderful}.anim 的 m_EulerCurves / m_FloatCurves / m_EditorCurves / m_PPtrCurves，生成 port/app/src/ending_clips.h（4  clips × 26 层 × 13 通道 = 每 clip 338 条关键帧曲线，int16 量化：时间 1/240 s、位置/尺寸 1/8 px、alpha/pivot 1/1000、缩放 1/256、旋转 1/8°）。
- 精灵 GUID 经 port/tools/ending_guid_scan.py + ending_guid_map.json 解析到 C:/Temp/OTPlayNijiiroSkin/Graphics/game/ending/*.png（111 张被引用，源文件共 53.55 MB）；UI Additive.mat（guid 2182d91d…）→ GFX_BLEND_ADD，其余 → alpha 混合。
- game.c 新 draw_ending：按 EndingView.cs/ClipSampler.cs 语义逐帧采样——m_Enabled/m_Sprite/m_Material 阶跃，其余线性插值、首尾键常量外插（m_PreInfinity/m_PostInfinity=2）；每层按 sizeDelta×localScale 矩形、anchoredPosition 定位、pivot 偏移、localEulerAngles.z 绕 pivot 旋转，经 gfx_texture_draw_quad 任意旋转四边形绘制（宿主重心坐标光栅化 / Vita 硬件 TRIANGLE_FAN）。
- 素材 staging：optimize_assets.py 改为按 ending_manifest.txt 打包 111 张 ending 帧并 0.5× 预缩（Vita 0.5 缩放渲染下 1:1 像素），staging 后 ending 目录约 1.5 MB。
- 时长仍按原版 m_StopTime：失败/通关 3.0 s，Full Combo/Donderful 5.4166665 s；结束音效沿用已接的 game/fail、clear、full_combo、donderful_combo。

### 验证（2026-12-22 16:3x–16:4x）
- 宿主 preview.ps1 -Out C:/Temp/otp-verify29 -Songs C:/Temp/otp-reference01/Songs：AUTO 456 良 / 0 可 / 0 不可 / 87 连打 / 1007340 分（与 pc28 基线一致），Result -> wheel OK；新增 ending_f1.png（t=1.0 s）/ ending_f2.png（t=2.2 s）抓帧，通关结束动画逐层实际绘制（相对演奏帧约 27 万像素变化，覆盖全屏舞台/舞者/文字层），无 skin: missing 日志。
- VPK：重跑 cmake 配置后构建零错误；dist/OurTaikoPlayV.vpk 52,738,436 字节，657 条目 CRC 全部通过（testzip 无坏块），646 个包内文件与构建 staging 逐字节一致；SHA-256 1A8A4E691AA19D1F6954AB8B78BE0F5BC3AB7288A001E520F96FEAF0F59FD95E。
- 已解包 robocopy 部署到 C:/Users/m1610/AppData/Roaming/Vita3K/Vita3K/ux0/app/OTPV00002：eboot.bin 1,034,666 字节与包内一致，data/skin/game/ending 112/112 文件到位。Vita3K 需完全重启后加载新包。
- 待手动：Vita3K 实机回归 SongTransition / 黄条掠过 / GOGO 首现 / AUTO 不记分 / Ending 时长 / Result 时间线（宿主侧已全部通过）；Full Combo/Donderful 结束动画与 PC 原版并排对比。
---

## 追加修复（2026-12-22 17:0x，过线卡顿 / 音符表情 / 鼓指示器 / Ending 根位置）

实机反馈四项，全部按 OurTaikoPlay 源码定位修复：

### 1. 过及格线大卡顿（stage.c）
- 根因：`stage_draw_ex` 在魂槽过线当帧同步 `otanim_load(header/common_0, "clear")` 解析剪辑+解码贴图；魂槽在阈值附近波动时还会反复重载。
- 原版 `StageBandView.cs`：normal 层与 clear 覆盖剪辑自 `Use()` 起常驻同一文件，`Cleared` 只做 0.25 s（`fade`）线性交叉淡入，clear 剪辑从自身起点播放（`ClearSeconds`），完全 opaque 后 normal 层隐藏；`SoulGauge.IsClear` 不做锁存。
- 修复：header 的 normal/clear 两个剪辑在首次绘制（歌曲开始、开场幕布后）各加载一次常驻；`stage_draw_ex` 改收 `clear_alpha`（0..1），game.c 每帧按 dt/0.25 向目标斜坡；clear 剪辑时间轴改为 `seconds - clear_t0`（上升沿重置），与原版一致。过线不再有任何文件加载。

### 2. 音符序列帧动画（NoteExpression.cs / NoteLaneRenderer.cs）
- 根因①：表情切换用 `song_ms*cur_bpm` 瞬时拍且无分段起始拍；原版 `NoteExpression.Frame` 在 combo 首次精确落到 10/50/100 时捕获阈值音符拍（向上取整，`PlaySession.cs:695-697`，combo 重建会重新捕获），10 combo 每 2 拍、50/100 每 4 拍开合嘴，100 combo 开脸为 angry；拍为谱面连续十六分时钟（`ScrollClockTimeline.At16`/4），BPM 变化不失相。
- 根因②：`HeadSprite` 中 Closed 与 Rest 一样用基础贴图；移植版错把大音符 Closed 画成 Alternate。
- 修复：新增 `expr_open_start/fast_start/angry_start`（NaN=未达到）与 `note_expression_capture`；render_play 按原版 Frame 逻辑取表情（拍=clock16/4）；`face_sprite`：Rest/Closed→base，Open→Alternate，Angry→Angry（缺则 Alternate）。

### 3. 左边鼓指示器不跳动（NoteLane.prefab / LaneViews.cs / DrumFlash.anim / DrumPad.cs）
- 根因：移植版给轨道左侧 `game/lane/drum.png` 加了 DrumSqueeze 中心缩放（AUTO 每个音符都触发→持续跳动）。原版 NoteLane 的 `Drum`（276x304 @(262, LaneTop-18)，pivot 左上）是静态装饰；`DrumSqueeze.anim` 属于底部触摸 DrumPad（本移植无触摸鼓）；命中反馈只有 `LaneViews.drumFlashes` 四张覆盖图（drum_don/drum_kat 左右镜像）各播 `DrumFlash.anim`（m_Enabled 1@0→0@0.12，即启用 0.12 s 后关）。
- 修复：主鼓恒静（276x304 静态）；flash 计时改 0.12 s 线性衰减、全 opacity 显示；AUTO 闪烁改为原版 `nextAutoRight` 双手交替（不再是音符索引奇偶）。

### 4. Ending 动画根位置（Ending 在 NoteLane.prefab 的真实父级）
- 根因：烘焙时把 Ending 根锚点 (0.6296875, 0.58522725) 按全屏 1920x1080 画布换算（得 448）；实际 Ending 实例父级是 `LaneForeground`（fileID 8797724709606764172，NoteLane 内 stretch，NoteLane 根 anchor(0,1) pos(0,-276) size 1920x264），即 1920x264 轨道带（design y 276..540）。正确中心 = (1209, 276+(1-0.58522725)*264) = **(1209, 385.5)**，旧值偏低 62.5 design px（屏上 31 px）。
- 修复：`ending_bake.py` 按父级链换算，重新烘焙 `ending_clips.h`（OTPV_END_ROOT_Y 385.5）。

### 关于「结算贴图有问题」
- 核查：result/* 贴图与上一版逐字节一致（67/67），song_select/entry/global/ui 亦 0 变化；`finish_song` 已 `skin_evict("game/")`（含 ending 贴图）后再进 Result。源码层面未发现结算贴图缺陷；若实机仍异常，请给结算页截图进一步定位（怀疑与 Ending 层渲染的实机四边形路径相关，待观察）。

### 验证
- 宿主 `preview.ps1 -Out C:/Temp/otp-verify30`：AUTO 456 良 / 0 可 / 0 不可 / 87 连打 / 1007340 分（基线一致），`Result -> wheel OK`；ending_f1/f2、result*.png 全部产出，无 missing 日志。
- VPK：`dist/OurTaikoPlayV.vpk` 52,738,487 字节，657 条目 CRC 全通过，SHA-256 `D141955E9B4293B38F904925F2C19E742C3B6ADC0F6A542564EEA31163696746`；已解包部署 `ux0/app/OTPV00002`，eboot.bin 与包内一致。Vita3K 需完全重启。---

## 追加修复（2026-12-22 17:5x，选曲分区文件夹改用曲库真实目录）

实机反馈「选歌界面的分区贴图位置错误」。根因：移植版 `draw_folder_wheel` 用硬编码 10 个流派名
（流行音乐/动漫/VOCALOID/综艺/古典/游戏音乐/儿童/南梦宫原创/随机选曲/返回），而原版
`SongSelectScene.Boards.cs BindFolder` 的行来自曲库实际文件夹（`Manager.Folders[board.Folder]`
的 `folder.Title` / `folder.SongCount` / `board.Balloon`），数量随曲库变化；计数气泡
（song_count_balloon）挂在各自文件夹行下方，而非固定坐标。

- `game_init` 扫描后按出现顺序收集唯一 genre（≤12），记录每文件夹曲目数与 Nijiiro 调色板索引
  （`genre_names/genre_counts/genre_skin/genre_count`）。
- `genre_song_count` 改按 genre 字符串计数；新增 `folder_bg_idx/folder_skin_of`（调色板→bar/背景皮）。
- 文件夹轮盘：总行数 = genre_count + 2（随机选曲、返回）；`genre_filter` 语义改为文件夹索引；
  选曲轮盘过滤、背景交叉淡入、返回/随机行全部按新语义。
- `draw_folder_wheel`：行名 = 曲库 genre 名；子标题 = 共 N 首曲目；计数气泡挂在选中行正下方
  （`y + h/2 + 6`），不再固定 (528,251)。

### 其余四项实机反馈的源码核对结论（本轮无代码改动）
- **击打火花图层位置**：判定脸 `hit_effect_*`（216x216）居中判定圈（HitFace.prefab 216x216、
  JudgeCircle (510,-2) lane-local → design (510,278)）；外环 outer_* 336 四格加色；
  飞行弧 NoteArcPath 起点 (618,386)/终点 (1834,246)/pivot (1269.22,415.14)/r≈719.14 与移植常量逐一对应；
  魂槽徽章爆发 game/gauge/hit_effect 中心 (1834,246)（GaugeHitEffectLayout (1834,-30) lane-local），
  落点音符 (1738+96, -126+96) 同心；GaugeHitEffectView 注明爆发画在飞行音符之上——移植绘制顺序
  （魂槽→飞行→爆发+落点）已符合。位置/顺序均与源码一致。
- **结束动画**：Ending 根 (1209,385.5)（LaneForeground 轨道带）已于上一轮修正；层序= prefab 子节点序、
  时长= m_StopTime、音效/语音通道已接。本轮未发现新的源码偏差。
- **卷帘过场**：draw_song_transition 逐元素对照 SongTransition.cs Show() 与
  Animations/loading_song.txt：#47@0/#49@1 tx/sx 关键帧（5/34/79/109）、#3@4 星 alpha（45/55/60/69）、
  #55@3 glow alpha、full=35..78、band 1600*(0.25+0.75*info)/(1.5-0.5*info)、title (960,382)/
  subtitle (960,462)、SceneSwitcher.prefab 各 Image 的 sprite 指派（rainbow_bg_top/bg/bottom、
  chara_left/right/center）全部一致。
- **结算闪烁**：result/* 贴图与代码未变（逐字节核对）；结算页无每帧交替贴图的逻辑缺陷
  （cheer 2.5Hz、gleam 10fps、shine 均为设计动画）。

### 验证
- 宿主 `preview.ps1 -Out C:/Temp/otp-verify31`：6 首曲库（单文件夹 01.fairy stage）文件夹轮盘 3 行
  （文件夹/随机选曲/返回）正常，AUTO 456 良 / 1007340 分基线一致，`Result -> wheel OK`。
- VPK：`dist/OurTaikoPlayV.vpk` 52,738,779 字节，657 条目 CRC 全通过，
  SHA-256 `702A342692E4086337BB73265ECAC5245ED9EAF36A750337671A3BF4C215E6B4`；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。---

## 追加修复（2026-12-22 18:0x，结算页 ResultBoard 时间线动画）

按 `ResultBoard.cs` / `ResultSequence.cs` / `Animations/*.txt`（Lumen 时间线）补结算揭示动画：

- 新增 `port/tools/lumen_bake.py`：解析 result_digit_judge / result_digit_score / best_score /
  crown_mc / crown_loop / result_msg 六个时间线，生成 `port/app/src/result_clips.h`
  （线性关键帧表，`frame = first + ms*0.06` 的 60 fps 容器时钟采样，与 `ResultBoard.Pop` 一致）。
- **判定行/总分落定弹跳**：`result_digit_judge.txt #147@0 sx`（1.3→1）与 `result_digit_score.txt
  #225@0 sx` 按各行/总分落定时刻缩放数字（居中）。
- **High Score**：`ResultBoard.Bind/DrawHighScore`——仅在可记录的提升（ScoreDifference>0）时于
  ScoreLandMs 落下，显示**差值**而非新最佳；`best_score.txt #196@0` 的 ty 做下落/回弹/过冲/停稳、
  a 做整组淡入。移植版此前恒显示且显示最佳值，已改（`res_high_diff`，AUTO 不记录故不显示）。
- **皇冠**：`crown_mc.txt` 时间线——crown 轨道 3× 缩放带淡入弹出、`crown_effect` 鬼影 13..42 帧
  扩张淡出、`crown_loop` 的 #65@1/#67@1/#69@1 窗口在剪辑末尾选 gleam 格做加色扫光；替换旧的
  静态 shine_* + 时间取模 gleam。
- **Message**：`result_msg.txt #277@0`——半尺寸→1.2 过冲（66.7 ms）→150 ms 停稳，图与文字同缩放/淡入。
- 未补（仓库内无精灵映射依据）：皇冠 burstA/B（#38@0/#38@1）与 stars（#50@4）的贴图、
  结算语音（highScoreVoice 等）——曲线已烘焙，待素材/音频通道确认后接。

### 验证
- 宿主 `preview.ps1 -Out C:/Temp/otp-verify32`：AUTO 456 良 / 1007340 分基线一致；新增
  `result_crown.png`（t≈10.2 s 皇冠弹出）/ `result_message.png`（t≈17.5 s Message 弹出）抓帧，
  相对 result.png 分别 166k / 140k 像素变化，确认动画实际绘制。
- VPK：`dist/OurTaikoPlayV.vpk` 52,740,637 字节，657 条目 CRC 全通过，
  SHA-256 `B2B75E65E0A1B8D0A7420AA047AB7B13ECC2251732D4B013E37A99579C4BC85A`；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。---

## 追加修复（2026-12-22 18:3x，分区文件夹开合动画按 folder_board 时间线）

实机反馈「分区系统还存在问题」。根因：移植版的文件夹轮盘用自创的 `expand` 距离公式做行高/角色/
文字动画，而原版 `SongSelectScene.Boards.cs` + `Animations/folder_board.txt`
（common_song_select_main_genre_board.nulm #73，60 fps，labels off=1 / select_on=5 / on=20 /
select_off=30 / genre_deceide=45）是时间驱动的开合：

- `instance_board_center` sy 0.2168→1（帧 8..13）：文件夹板从细条纵向展开到整板；
- `instance_character_l` tx -340→-450 且 a 0→1（帧 9..13）：两侧咚酱滑入并淡入，关时滑出淡出；
- `text_kanban_title_genre` ty 0→-94（帧 8..13）：标题随展开上移；
- `text_kanban_intro_genre` a 0→1（帧 13..18）：intro/曲目行淡入；
- `cursor_center` sy 0.2167→1、a 0→1（帧 8..13）：光标光晕弹入。

实现：`lumen_bake.py` 增补 folder_board 五条轨道 + 标签（`otpv_fb_*`）；`draw_folder_wheel` 改为
选中行按 `folder_sel_at`（选择变化时刻）采样开合时间线——行高 = 352×sy、bar_genre/folder_graphic
按 sy 切换、box_chara 按 tx/a 滑入（左右镜像 ±tx、高 480）、标题按 ty 上移、intro 与计数气泡按
intro a 淡入、光晕按 cursor sy/a × 呼吸曲线；非选中行恒闭（sy=0.2168）。滚轮换行/进出文件夹视图
重置 `folder_sel_at` 重播开合。

### 验证
- 宿主 `preview.ps1 -Out C:/Temp/otp-verify33`：AUTO 456 良 / 1007340 分基线一致；
  select_folders 相对上一版 212k 像素变化（新动画生效），select（轮盘）与 select_diff
  相对上一版 0 像素变化（无回归）。
- VPK：`dist/OurTaikoPlayV.vpk` 52,740,822 字节，657 条目 CRC 全通过，
  SHA-256 `5AD7FF851BFAE33DC5A1995201CB5132748A047FF1FC8B96D332A431B1D01D0F`；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。

### 难度选择界面（待定位）
本会话模型不支持图像输入，无法直接查看实机截图；且 SongSelect 主场景不在仓库内（难度卡/uraswitch/
光标的基坐标只在场景预制体里），移植版布局常量来自早期 PC 截图反推。截图左侧的红色圆徽 + 粉色飘带
对应移植版 `diff_tower_shadow/%d.png @(-140,68) 680x680`（运行时源码无此元素引用，属移植版自加）。
需要指出具体错误元素（或提供 PC 原版同屏对照）后才能按源码精确修正。---

## 追加修复（2026-12-22 18:4x，难度界面背景色按原版 genre id 索引）

用户指认「难度背景颜色不对」。根因：移植版把背景条/文件夹板/歌行 genre 条经 Nijiiro 调色板
remap（`genre_bg_idx`/`folder_skin_idx`）索引，而原版 `SongSelectScene.cs` 直接以 genre id 索引
（`genreBackgrounds[currentGenre]`、`folderBoards[board.Genre]`），且背景跟随**聚焦项**的 genre：
文件夹视图=光标行，普通轮盘=聚焦歌曲的 genre（`ChangeGenre(Manager.FocusedItem.Genre)`，
GenreFadeMs=200 交叉淡入）。

- 新增 `song_folder_of()`：歌曲→genre 文件夹索引（扫描序=管理器 genre id）。
- `folder_bg_idx`/`folder_skin_of` 改为直接返回文件夹索引（背景 %10、板/条 %12），删除调色板 remap。
- SELECT 每帧按聚焦项设置背景：文件夹视图用 `folder_sel`，否则用聚焦歌曲的文件夹索引；
  轮盘移动/文件夹确认/随机选曲/进出视图自动继承，200 ms 淡入与原版一致。
- 歌行 genre 条（`bar_genre/%d`）改按歌曲文件夹索引。

### 验证
- 宿主 `preview.ps1 -Out C:/Temp/otp-verify34`：单文件夹测试库背景仍为 strip 0（与上一版
  select_diff 0 像素差，无回归）；多 genre 曲库下背景/板/条将随聚焦 genre 变化。
  AUTO 456 良 / 1007340 分基线一致，`Result -> wheel OK`。
- VPK：`dist/OurTaikoPlayV.vpk` 52,740,888 字节，657 条目 CRC 全通过，
  SHA-256 `4EDAB54931735F64C63EDD06E8DE48122BB05A8AD83B209F1418D5620BC29293`；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。---

## 追加修复（2026-12-23 02:4x，按上游 GitHub 源码逐项同步）

上游：`https://github.com/OurTaiko/OurTaikoPlay` main 已拉到 `05c0c88`（本机 `ref/OurTaikoPlay`
停在 `a80637e`，文件级对比 192 个文件有差异、新增 23 个文件）。按用户报的「击打火花位置 / 结束动画 /
结算闪烁 / 难度背景」逐项核对上游新提交并移植：

### 1. 击打特效与判定动画（上游 `a7a5480 feat(play): refine hit effects, judgment animation and GoGo Time`）
- **HitFace.anim**：上游改为 alpha 1 → 0 线性 0.2833 s 后关闭；移植版旧实现是 0.5→1→0.5（0.35 s 长）。
  已改为 `t < 0.2833` 时 `a = 1 - t/0.2833`。
- **HitRingView.cs**：大音符时外环缩放 0.4 → 1（0..0.05 s，绕判定点）；并新增两段放射闪光
  `outer_effect_good.png / outer_effect_ok.png`：第一段 0..0.1167 s（缩放 .575→1，alpha 线性衰减），
  第二段仅 良 0.1..0.3 s（.247→.856，alpha 三角波 1-|t-0.2|/0.1）；由 HitRingView.Play 触发。
  移植版此前完全没画这组 outer_effect 贴图，是「击打火花位置/图层」观感偏差的主因之一。
- **JudgmentFade.anim**：alpha 1 保持到 0.1667 s，再线性到 0（0.25 s 结束）；移植版旧实现是从 0 开始
  线性淡出到 0.25 s。已按新曲线。
- **NoteArcPath.cs**：上游把飞行弧从旧版「pivot (1269.22,415.14) 圆扫 r≈719」改成 **30 帧三次贝塞尔**
  （起点 618,110，终点 1834,-30，控制柄相对端点 196.8/-474.8/300.4/-419.3）。移植版 `draw_flights`
  仍是旧圆扫，已按新公式逐字移植（含 P2 分支常量未用，1P 专用）。
- **GogoEntry.anim**：Fire 缩放改为 1.351→3.474（0..0.03334）→ 保持 →1.351（0.3334）；alpha
  0.699→0.82→0.699（移植版旧实现是 3.474→1.351、固定 alpha 178）。已按时间线改。

### 2. 结算皇冠与评级（上游 `49f200d fix(result): match the reference's score rank rays and crown (#243)`）
- **ResultScene.ShineFrame**：crown_loop 的扫光帧由 gleam 换成该皇冠自己的 `crown/shine_clear/fc/dfc.png`
  三格扫光（0/1/2 帧 × 320 px），无专属时回退 gleam。移植版此前：静态 shine 常亮 + 时间取模 gleam
  → 结算「贴图闪烁」来源；现改为按 crown_loop 窗口（#65/#67/#69）取 shine 对应格，且 alpha 210 固定。
- **ResultSequence.RankDurationMs**：上游由 2000 ms 改为 `77.5 * (1000/60) = 1291.6667 ms`（评级停留
  时长=评级 clip 的 77.5 帧 @60fps）；移植版 `RANK_DUR = 2.0f` 已改 1.2916667f，皇冠/Message 时序随之对齐。
- **rank_result.txt / rank_result_kiwami.txt**：上游删掉了尾随字段并微调了若干关键帧（同一提交的
  评级射线动画），移植版目前仍是旧版近似 sin 射线（本轮未逐帧重写，已记待办）。

### 3. 未同步/待办（同一对比中发现）
- `SongSelectScene` 上游新增 ControlGuide/CourseGuide、分页改为 tab、scoreTable 插到 panel 后等
  属功能项，未在本次「回归修复」范围。
- `ResultSequence` 之后的 `RankDurationMs` 已同步；`ResultScene` 的 overlay 移除、自由游玩移除等
  属功能删减，未同步。
- `NoteArcPath` 的 judge shift 偏移（`Position(progress,startDx,startDy)`）已具备公式但移植版
  `draw_flights` 未跟踪 JPOSSCROLL 位移（TJA 深水区 #JPOSSCROLL 时需一并处理）。

### 验证
- 宿主 `preview.ps1 -Out C:/Temp/otp-verify36`：AUTO 456 良 / 1007340 分基线一致，`Result -> wheel OK`。
- VPK：`dist/OurTaikoPlayV.vpk` 52,741,901 字节，657 条目 CRC 全通过，
  SHA-256 `7E06FA84AC08BAA2CCC7F5434BAB390E748B47E95C16585C094CF9C8E1539846`；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。---

## 演奏界面源码审计（2026-12-23 03:0x，对照上游 05c0c88）

以 `C:\Temp\otp-upstream`（github.com/OurTaiko/OurTaikoPlay main，HEAD 05c0c88）为基准，
逐元素核对移植版 `game.c` 演奏界面。结论分三类：

### A. 核对一致（无需改动）
| 元素 | 上游依据 | 移植版 | 结论 |
|---|---|---|---|
| 轨道几何 | NoteLaneRenderer「lane x=498/y=276, judge x=618, note 192」 | LANE_LEFT_D=498 / LANE_TOP_D=276 / JUDGE 618,386 / NOTE=192 | 一致 |
| 判定脸位置 | HitFace 实例 (510,-2) pivot(0,1) 216² → 中心 (618,386) | judge_x-108 / judge_y-108 | 一致 |
| 外环位置 | HitRing 实例 (450,58) 336²，Awake 重定 pivot 后中心 (618,386) | judge_x-168 / judge_y-168 | 一致 |
| 滚动公式 | 测试 `speed = Bpm/240*ScrollX*MeasureWidth`，MeasureWidth=1440 | d16/16*1440（BM/HB）、bpm/240000*1440（NM） | 一致 |
| 音符表情 | NoteExpression.Frame（10/50/100 分段起始拍） | 已于 17:0x 轮同步 | 一致 |
| moji 下落 | MojiDrop = 209-14+24-96 = 123 | judge_y+123 | 一致 |
| 气球脸偏移 | BalloonFace = 12/128 | NOTE*12/128 | 一致 |
| 连打尾宽 | RollTailAspect = sprite.w/h（80/192、120/192） | 原生贴图宽 | 一致 |
| 小节线透明度 | 普通线 white α0.35 | α89/255≈0.349 | 一致 |
| 飞行弧落点 | GaugeHitEffectLayout (1834,-30) lane-local | (1834,246) design | 一致 |
| 判定窗口(Hard/Oni/Edit) | Good 25.025 / Ok 75.075 / Bad 108.4417 ms | GOOD_MS/OK_MS/BAD_MS | 一致 |

### B. 本轮修复的缺陷
1. **Easy/Normal 判定窗口过窄**（`PlaySession.JudgeWindows.Standard`）：上游 Easy/Normal 用
   Good 41.7083 / Ok 108.4417 / Bad 125.125 ms，移植版此前所有难度都用 Oni 窗口。
   新增 `play_windows()` 按 course_id 选择窗口，手动击打判定与超时 Miss 两处均改用。
   （AUTO 恒 0 偏移→恒良，Oni 基线 1007340 分不变。）
2. **连打条身少 1.5px 搭接**（`NoteLaneRenderer` drumroll_width_offset = size.y/128）：
   条身宽度由 `tail_x-x` 改为 `tail_x-x + NOTE/128`，与上游 span+overlap 一致。

### C. 发现的缺陷（需 parser/深水区支持，记入 TODO，未在本轮半实现）
1. **分支起始小节线**：上游 `bar.IsBranchStart` 画 6px 金色 (1,0.8,0.2,0.8)，普通 3px 白。
   移植版 `OtpvBar` 无分支标志、所有小节线统一 3px 白。需 tja.cpp 透传 #BRANCHSTART 位置
   （属 #BRANCHSTART 动态路线深水区）。
2. **魂槽增量公式**：上游 `SoulGauge`/`SoulGaugeRules.ForChart(course,level)` 按各路线音符数
   与 GaugeRate/DamageRate 计算、float 截断 4 位、每次判定 round 5 位；移植版用固定
   `10000/(n*0.72)`、可=0.5×良、不可=0.85×良 的近似（早期为「78–82% 准确率过线」调的）。
   属玩法平衡近似，改动会影响过线手感与既有基线，暂保留并记录。
3. **连打 moji 条**：上游沿连打画 moji_drumroll_mid 长条 + 尾部文字（随 SCROLL 转向）；
   移植版只在头部画单格 moji。属演奏表现细节。
4. **AdLib/Mine/Kadon 音符**：上游不画 AdLib、Mine 误击扣分、Kadon 紫 Note16；移植版 parser
   尚未支持（TJA 深水区 TODO）。

### 验证
- 宿主 `preview.ps1 -Out C:/Temp/otp-verify37`：AUTO 456 良 / 0 可 / 0 不可 / 87 连打 /
  1007340 分（Oni 基线一致），`Result -> wheel OK`，无 missing 日志。
- VPK：`dist/OurTaikoPlayV.vpk` 52,742,169 字节，657 条目 CRC 全通过，
  SHA-256 `1E75F41E13615A971B7677D12EEFB26D930FC4AA1892D8AEF23D4D6272C728B3`；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。---

## 追加修复（2026-12-23 03:4x，Ending 采样器跳键 + 过线后下半场景 clear）

实机反馈两项，均已按上游源码定位：

### 1. 演奏结束动画严重错误
- **根因（致命）**：`game.c` 的 `otpv_ending_sample()` 与 `lumen_sample()` 在扁平关键帧
  `keys[]` 上做 `i += 2`（按「一对」递增）却又按 `keys[2*i]` 取值，实际每帧跳过一半关键帧
  → 位置/尺寸/旋转/透明度全部在两个不连续的关键帧间乱跳，26 层 Ending 动画「严重表现错误」。
  改为 `i += 1`。同一 bug 此前也影响结算动画（皇冠/Message 弹跳）——一并修正。
- **非上游的额外淡出**：`draw_ending` 曾给所有层乘 `(dur-t)/0.40` 全局淡出并在最后 0.35 s
  盖全屏黑幕；上游 `EndingView/ClipSampler` 只按剪辑自身关键帧播（结束瞬间切 Result，由
  ResultScene 自己 100 ms + 316.67 ms 从黑场淡入）。已删除这两段，层 alpha 完全由剪辑数据驱动。
- Ending 资源（Ending.prefab + 4 个 Ending*.anim）经哈希确认与上游 `05c0c88` 完全一致，
  烘焙数据无需重做，仅采样器修复即可。
- 自测：修复后 `ending_f1/f2` 相对上一版分别 243k / 274k 像素变化（此前跳键）；4 个 clip
  的逐层采样跳变分析显示大幅跳变只出现在原版关键帧本身规定的切贴图/换位处。

### 2. 过及格线后下半部分背景不变
- **根因**：上游 `StageView.Show` 在 `shown.IsClear` 时设 `scene.Cleared = first.Clear`，
  `StageBandView` 用 `clear/common_0.otanim` 的 `clear` 剪辑（`Choice.Clear = common_0`）
  以同一 0.25 s 淡入替换 `scene/common_0` 的 `normal`；移植版 `stage.c` 只对 header 做了
  clear 交叉淡入，场景层完全没接 clear 文件。
- 修复（`stage.c`）：
  - 新增预加载 `clear/common_0` 的 `clear` 剪辑（`OTANIM_FILES` 增加 `clear/common_0`，
    已重新 staging、重跑 cmake 配置）；
  - 场景 normal 在 `clear_alpha >= 1` 时隐藏，clear 叠加层按 `clear_alpha` 淡入，
    时间轴取 `seconds - clear_t0`（场景 common_0 无 `syncClear`，clear 剪辑从自身起点播）；
  - 顺带修正 header：`catalog.json` 中 `header/common_0` 是 `syncClear:true`，其 clear 叠加
    层应与 normal 同相位（采样 `Seconds`），不再从过线时刻重置（上一轮实现偏差）。
- 场景 clear 素材 `clear/common_0.otanim` 为 1920 帧 @60fps 循环（约 32 s），其余阶段
  （header/scene/footer/dancers）不变。

### 验证
- 宿主 `preview.ps1 -Out C:/Temp/otp-verify38 -Songs C:/Temp/otp-reference01/Songs`：
  AUTO 456 良 / 0 可 / 0 不可 / 87 连打 / 1007340 分（基线一致），`Result -> wheel OK`，
  无 missing/otanim failed 日志；staging 出现 `stage/clear/common_0.otanim`。
- VPK：`dist/OurTaikoPlayV.vpk` 54,619,432 字节，658 条目 CRC 全通过，
  SHA-256 `6C7680AC5D1B98CB2BC36774B3C0C20CD1A679D71A936221BEB68339A7053671`；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。---

## 追加说明（2026-12-23 03:5x，Ending 确在演奏界面 + 音乐淡出）

用户指出「演奏结束的动画是在演奏界面进行，不是在结算界面」——核对上游
`PlayScene.Finish/UpdateEnding`（`Runtime/Play/PlayScene.cs:606-651`）确认：

- 谱面结束（SongEnd.Of = 最后音符/连打尾 + 2 s）时仍在 **Play 场景**：`Finish()` 停输入与计分、
  `EndingView.Begin` 开始 26 层 Ending 剪辑、`UpdateEnding()` 每帧继续
  `UpdatePlayVisuals(time)`（舞台/舞者/魂槽/命中特效都按歌曲时钟继续演出）并把
  `ending.ShowTime(min(elapsed, endingDuration))` 叠在演奏画面上；`elapsed >= endingDuration`
  后才 `switcher.ShowResult(...)` 切到 Result。音乐在 Ending 期间按 `SongEnd.Fade` 线性淡出到 0。
- 移植版流程一致（已实测确认）：`game_update` 在 `OTPV_SCREEN_PLAY` 时进入 `ending_active`
  分支（`game.c:1038`），`render_play` 末尾 `if (g->ending_active) draw_ending(g)`（`game.c:3131`），
  只有 `ending_t >= ending_duration` 后 `finish_song()` 才把 `screen` 设为 `OTPV_SCREEN_RESULT`；
  `render_result` 中没有任何 Ending.prefab 图层。宿主 preview 日志（`main_host.c` 新增打印）
  实测：`ending frame: screen=2 (PLAY=2) t=1.02 dur=5.417`，随后才 `final_screen=3`（Result）。
- 本轮补上上游 Ending 期间的音乐淡出：`audio_song_set_fade()`（`audio.h/audio_vita.c`，混音时乘
  音量系数），`main_vita.c` 每帧按 `1 - ending_t/ending_duration` 设置、`audio_song_load/stop`
  恢复 1.0（对应 `SongEnd.Fade`）。此前移植版 Ending 期间音乐保持全音量、直到切 Result 才
  `STOP_SONG`，与上游不符。

### 验证
- 宿主 `preview.ps1 -Out C:/Temp/otp-verify39 -Songs C:/Temp/otp-reference01/Songs`：
  `ending frame: screen=2 (PLAY=2) t=1.02 dur=5.417`，AUTO 456 良 / 1007340 分基线一致，
  `Result -> wheel OK`。
- VPK：`dist/OurTaikoPlayV.vpk` 54,619,722 字节，658 条目 CRC 全通过，
  SHA-256 `1684FC5EBCB635974388C100D22A0CAD9CC09D50C0B04E1F15FF435631B9A982`；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。---

## 追加修复（2026-12-23 04:0x，未吹完的气球永久停留 / 气球的逐项对齐）

用户实机截图指出：气球没吹完会一直留在判定点、计数气泡也不消失，并质疑是否与原版表现相同。
对照上游 `PlaySession.Advance`、`BalloonCounterView.ShowTime`、`KusudamaView.ShowTime` 后确认：
**不一样，是真 bug**。

### 上游行为（C:\Temp\otp-upstream）
- `PlaySession.Advance`（长音符分支）：`if (time > note.EndTime && !resolved[i]) { resolved[i] = true; }`
  —— 任何长音符（连打/气球/大玉）过了尾时间即视为结束，未完成的不会永远存在。
- `BalloonCounterView.ShowTime`：`if ((!IsPopped && time > endTime) || (IsPopped && elapsed >= PopFadeSeconds)) ResetDisplay();`
  —— 未爆的气球一过尾时间立刻消失；只有**已爆**的气球会按 166 ms（PopFadeSeconds）淡出。
- `NoteLaneRenderer.Render`：气球节点 `alive = ... && !Resolved`，尾部过后不再绘制；
  计数出现后 `moji` 隐藏（`alive &= balloonCounter.NoteIndex != index`）。
- `KusudamaView.ShowTime`：已爆按 PoppedMs 淡出；未爆在 `StillRolling` 为假（尾时间过后）立即隐藏。
- 球体膨胀帧：`step = min(5, hits * 6 / total)`，`InflationFrames = {0,2,3,4,5,6}`；
  `IsPopped = total > 0 && hits >= total`（BALLOON 0 永不爆）。
- 命中只走 `balloonCounter.RecordHit`，不写入连打计数 `drumrollCounter`（PlayerLane 里两者分开）。

### 移植版根因与修复（game.c / game.h）
1. **长音符超时只设了 note state**：`song_ms > end_ms + 30` 时 `n->state = 4`，但没清
   `is_balloon_active` / `active_balloon_rem`，叠加层画在
   `if (is_balloon_active || balloon_pop_timer > 0)` 上 → 永久停留。改为：
   长音符在 `song_ms > end_ms`（对齐上游 `time > EndTime`，不再 +30 ms）即 resolved；
   若是气球且没有其它气球仍处于 [time_ms, end_ms] 且 pending，清 `is_balloon_active`/
   `active_balloon_rem`/`active_balloon_total`；大玉未爆同样在尾时间清理
   `kusudama_active`/`kusudama_rem`。
2. **气球计数复用了连打计数器**：命中气球时写 `roll_counter`/`roll_counter_timer`，
   既让膨胀帧算错（`tot = roll_counter + rem` 恒得中间帧），又会在气球消失后残留连打气泡。
   新增 `active_balloon_total` 与 `balloon_timer`（独立于连打），命中只写气球状态；
   膨胀帧改为 `min(5, hits*6/total)`；数字拉伸用 `balloon_timer`；爆掉时显示剩余 0
   并按 `balloon_pop_timer / 0.166` 淡出（对齐 PopFadeSeconds）。
3. **BALLOON 0 不应爆**：爆裂条件改为 `balloon_hits > 0 && roll_hits >= balloon_hits`
   （上游 `IsPopped = total > 0 && ...`）。
4. **长音符可击窗口**：连打/气球/大玉命中窗口收紧为 `time_ms <= song_ms <= end_ms`
   （上游 `HittableLong` 即如此，原为 ±10 ms 余量）。

### 验证
- 新增宿主逻辑测试 `C:\Temp\otp-balloon\test_balloon.c`（含 `game.c`，TJA 气球 5 次、尾 2000 ms，
  1000 ms 时击打 1 次）：输出
  `hit at 1000ms: active=1 rem=4 state=0` → `song_ms=3000 active=0 rem=0 state=4 pop=0.000
  pre_ok=1 post_ok=1`，exit 0：尾时间前保持显示、过后立刻清除。
- 宿主 preview `C:/Temp/otp-verify41`：AUTO 456 良 / 1007340 分基线一致，`Result -> wheel OK`。
- VPK：`dist/OurTaikoPlayV.vpk` 54,620,031 字节，658 条目 CRC 全通过，
  SHA-256 `0D1B8FE2BB46B96EDF7FAEB0C1D342F7F7A91095E2B1DF430D6F773826168B81`；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。---

## 追加修复（2026-12-23 04:2x，按源码消除“猜”的部分：计分/魂槽/评级/评级动画/舞者/按钮光晕）

用户反馈「还原保真度不够，很多地方更像是猜的」。本轮把移植版里明显是近似/反推的部分逐项换回
OurTaikoPlay（上游 `C:\Temp\otp-upstream` 05c0c88 + `ref\TJAParser` 源码）的原始公式与数据：

### 1. 真打计分（TJAParser `ShinuchiScoring.cs`）
- 旧：`base_good = floor((1e6 - balloon_total*100)/(10N))*10`，可 = 良/2 取整十，无连打预算。
- 新（逐项源码移植）：c = Easy 6 / Normal 7.5 / Hard 10 / Oni·Edit 15；
  `reserve(t)=ceil(9*floor(c*t)/8)`；H = 全连打时长预算；气球/大玉 B = Σ min(BalloonHits, reserve(dur))；
  A = 100*(B+H)；良 = max(10, 10*ceil((1e6-A)/(10N)))（N=0 时 1,000,000）；可 = 良/2 取整十；
  kiwami 线 = max(1e6, N*良 + A)。新增 `base_ok_score`、`kiwami_threshold`。

### 2. 魂槽增量（`SoulGaugeRules.cs` + `SoulGauge.cs`）
- 旧：`10000/(N*0.72)`，可 0.5×，不可 0.85×（早期猜的“78–82% 准确率过线”）。
- 新：按星级取 GaugeRate（0–7 星 70.7%，8 星 70%，9+ 75%）与 DamageRate（0–7/8 星 0.625，9+ 2.0）；
  `maxCombo = N*GaugeRate/100`，`rank=10000/maxCombo`，`finite=rank/100`；每路线
  increments = trunc4(finite * {1, 0.5, -DamageRate})（0 音符路线用 ×3）；每次判定
  `percent = round(percent + inc, 5, ToEven)`，钳 0..100，`Points = round(percent*100, 3)`。
  `apply_judge` 的良/可/不可三处均改走 `gauge_apply()`。

### 3. 评级（`ScoreRankUtil.cs`）
- 旧 `compute_rank(score, max_score)`：按百分比整数除法。
- 新：`score_rank_from_kiwami(score, kiwami)`——≥ kiwami 为 7（极），否则与 50/60/70/80/90/95% 精确
  比较（`score*100 >= line*pct`，不取整）；替换 finish_song 与 Ending 触发两处。

### 4. 结算评级入场（`ScoreRankAnimation.cs` + `rank_result(.kiwami).txt`）
- 旧：自创 sin 射线 + 静态评级图标 (77,397) 208×208。
- 新：新增 `port/tools/rank_bake.py`，把两份帧表（120 帧：shape id、tx、ty、sx、sy、rot、alpha、
  blend 8=加色；shapes={w,h,ox,oy}）烘成 `port/app/src/rank_clips.h`；结果页 `draw_rank_anim()`
  按 `ScoreRankAnimation.Sample` 执行：根 (181.1,500.7)（场景 `ScoreRank` 实例坐标），
  `frame = min(119, floor(seconds*60))`，层 pivot=(ox/w, 1-oy/h)、sizeDelta=(w,h)、
  anchoredPosition=(tx,-ty)（极 +17,-5）、scale=(sx,sy)、rotation=-rot、alpha、blend；
  评级形（74..86）映射到当前评级图标 s74..s86，36/46 用 s36/s46。Result 场景里
  `ScoreRankView.image` 在 animationView 存在时禁用，故静态图标移除。
- 验证：result_crown/result_message 相对上一版 8.7k 像素变化（位于评级区 x38-203 y164-303 屏幕）。

### 5. 舞台舞者（`DancerTroupe.cs` / `DancerTroupeView.cs`）
- 旧：`active = 3 + (gauge>0.5) + (gauge>0.95)`，帧 = pad + fmod(t*rate, count-2pad)；
  gauge 传的是 gauge/10000，不是相对过线值。
- 新：完整移植 DancerTroupe 状态机——共享 playhead（每拍 +40 帧，BPM 驱动）、舞段起点 80、
  收尾 720、进出各 0.5 s 且落在 Phrase(80) 边界；`CountFor(gauge, clear)` =
  clear ? 5 : max(3, min(5, floor(2*gauge+3)))；开场舞者从 Dance-InFrames 开始跳入；
  出场在下一 phrase 后 0.5 s 内完成。`stage_draw_ex` 现接收相对过线的 gauge
  （`GaugePoints/ClearPoints`，对齐 `StageView.Show`）与 `is_clear`；歌曲重开/时间回退重建剧团。
  `scene` 只加载 `scene/common_0`（上游 catalog 没有 common_1）。

### 6. 难度面板按钮光标（`CourseSelect.Enso` 场景）
- 旧：自己画的 152×152 金色圆角矩形 + sin 呼吸。场景真实组件为 ButtonCursor (440,-462)
  168×168，sprite `song_select/yellow_box/s_crown_clear.png`，随光标在 Back(440)/Option(572) 间
  移动、无呼吸动画。已改为直接画该原版 sprite（168×168，中心 (x,462)）。

### 7. BALLOON 计数默认值（TJAParser `TjaParser.cs:670`）
- TJAParser 对 `#BALLOON` 列表耗尽后的默认是 5，而显式 `0` 保留 0（永不爆）。移植版
  `tja.cpp` 缺省为 0、`songlib.cpp` 又把 0 强转 5。现改为 tja.cpp 缺省 5、songlib 原样透传，
  使 `BALLOON 0` 与上游一致。

### 验证
- 新宿主测试 `C:\Temp\otp-score\test_score.c`（8 个 Oni 音符、LEVEL 1）：输出
  `N=8 good=125000 ok=62500 kiwami=1000000 inc_good=17.6803 inc_ok=8.8401 inc_bad=-11.0502`，
  1 良后 `gauge=1768.030 score=125000`，1 可 2652.040，1 不可 1547.020，
  `rank(0.95×kiwami)=6 rank(kiwami)=7 rank(0.5×kiwami)=1` → `SCORE/GAUGE/RANK OK`（与公式手算一致）。
- `test_balloon.c` 重跑：尾时间后 active=0 state=4，exit 0。
- 宿主 `preview.ps1 -Out C:/Temp/otp-verify43`：AUTO 456 良 / 0 可 / 0 不可 / 87 连打 /
  **1002780 分**（旧 1007340 来自近似公式；新值含连打算术预算：良 2180、预算 = 95 连打预算 ×100），
  `Result -> wheel OK`。
- VPK：`dist/OurTaikoPlayV.vpk` 54,647,771 字节，658 条目 CRC 全通过，
  SHA-256 `BAB70A66A2E412D616D6069DD07FAAC42F2A229146F926906DFEB807E85FCCAE`；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。

### 仍存在、尚未按源码替换的近似（下一批处理）
- 选曲轮盘/光标移动：用指数收敛 `settle()` 代替上游 `MoveMs=120` 的 CubicOut / OpenHold 250 /
  OpenGrow 233 / CourseEnterMoveMs 800 / CourseExitMoveMs 500；难度面板整体淡入
  `CourseFadeDelayMs=400, CourseFadeMs=483` 未做；里魔王翻面 `UraChangeMs=1500 / UraSwapMs=450` 未做。
- 结算页魂槽美术 `draw_result_soul_gauge` 的比例、TimingPage 直方图为简化实现；Don-chan 弹跳
  （12px sin）为自创。
- 演奏页部分 HUD/气球/连打计数位置为早期常量，部分未逐一核对 prefab。
- Stage 的 crowd（`crowd/common_0` full/release）与 renda 未接入；随机舞台 preset 未做。
- TJA 深水区（#BRANCHSTART 动态路线、#SECTION、#LANE_ALPHA、Mine C、AdLib F、Kadon G……）仍是
  parser 层空项，影响演奏/结算/魂槽的正确性（如分支路线音符数本应分别计）。---

## 追加修复（2026-12-23 04:4x，Ending 抽搐根因：曲线 key 数越界读取 + 阶梯插值；补齐 crowd）

用户反馈演奏结束动画仍和之前一样抽搐。复查发现上一轮只修了采样器的步进（`i += 2`→`i += 1`），
但真正致命的是 **ending_bake.py 写出的曲线长度与去重后数组长度不一致**：

### 1. Ending 抽搐的根因（越界读取）
- `ending_bake.py` 在生成 `OtpvEndCurve.n` 时用的是**去重前**的 key 数量
  （`len(clips_data[ci]["curves"][...])`），而 `otpv_end_k_*` 数组里是**去重后**的 pair，
  且相邻重复 key 的去重非常普遍：1352 条曲线中 **832 条** 的 `n` 大于实际数组长度。
- 采样器用 `n` 做上界检查 `if (tq >= c.keys[last])`，而 `last=(n-1)*2` 越过了数组末尾，
  读到的是**相邻静态数组**的字节（别的曲线的时间/数值）→ 时间与数值随机跳变 → 逐帧抽搐。
- 修复：bake 记录去重后的 pair 数 `curve_n[cid]` 并写入 `OtpvEndCurve.n`。重新烘焙后
  `1352 条曲线 n 与实际 pair 数 0 处不一致`（脚本已校验）。

### 2. Ending 曲线是阶梯插值（Unity 源数据如此）
- 四个 Ending*.anim 的所有 float/editor/euler 曲线，`inSlope/outSlope` 全部含 `Infinity`
  （tangentMode 103/0），Unity 的求值就是**常量插值（阶梯）**：上一个 key 的值一直保持到下一个 key。
- 移植版此前对所有非 sprite/enabled 通道做线性插值，和原版行为不一致；现在烘焙输出把
  **全部 13 个通道标记为 step**（`step_channels = 全通道`），采样器按 key 保持值，和 Unity 一致。

### 3. 顺带补齐演奏界面：crowd（满魂槽人群）
- `StageView.Show` 中 `crowd.Cleared = GaugeFull`（SoulGauge 满 10000）；`StageBandView` 的
  release 分支：`crowdBeats` 在状态变化时清零，否则按 BPM 拍数累积，满槽时播 `full` 剪辑，
  离开满槽在 release 剪辑时长内播 `release` 后隐藏。
- [stage.c](<D:/OurTaikoPlayV/port/app/src/stage.c>) 新增 `crowd/common_0` 的 `full`/`release`
  预加载与上述状态机；`optimize_assets.py` 的 `OTANIM_FILES` 增加 `crowd/common_0` 并重新 staging；
  `game.c` 传入 `is_full = gauge >= 10000`。

### 验证
- 烘焙自检：1352 条曲线 n 与数组 pair 数 **0 处不匹配**，step 标记全为 1。
- 宿主 `otp-verify45`：AUTO 456 良 / 0 可 / 0 不可 / 87 连打 / 1002780 分（上一轮精确 Shinuchi
  计分后的值不变），`Result -> wheel OK`，无 otanim missing 日志。
- `ending_f1/f2` 相对修复前（verify43）分别 21,586 / 123,897 像素变化（key 数越界修正生效）。
- VPK：`dist/OurTaikoPlayV.vpk` 54,664,913 字节，659 条目 CRC 全通过，
  SHA-256 `ACCAB0E9A053E68E0F3465E458E3E68567ED220797E0016593688170F0BA50DF`；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。---

## 追加修复（2026-12-23 05:1x，演奏界面：满魂 crowd、贴图循环、缺失的细节动画）

只改演奏界面，按上游源码（`C:\Temp\otp-upstream` @ `05c0c88`）逐项对照。

### 1. 满魂槽 crowd（mob）看不见：源数据坐标是「视图中心」基准
- `Resources/Stage/crowd/common_0.otanim` 的 INFO 视图框是 (0,0,1920,540)，但 full/release
  的点坐标全为负（设计坐标 x −994..−360）；按 `Otanim.Sample`（View 中心 960,270）计算，整个
  crowd 都落在视图左外侧，任何帧都不在画面里（宿主单测：原样绘制 0 像素）。
  这是导出工具把 `fever_anim` 的「视图中心基准」坐标直接写进了 0,0 视图框。
- `stage.c` 的 crowd 改为围绕下带中心绘制（视图中心基准）：`otanim_draw(clip, beats,
  480, 137, 960, 270, 1)`（屏幕像素；等价于把 view 当成 −960,−270..960,270）。
  单测 full/release 每帧 1.3k–1.5k 非黑像素；游戏内满槽帧与「非满槽基线」在屏幕 y272..542
  下带差 3,376 像素（crowd 区域）。crowd 仍按 StageBandView：状态变化清拍数、满槽播 full、
  离满槽播 release 至时长；满槽时 `game.c` 传 `is_full = gauge >= 10000`。

### 2. 魂槽（`SoulGaugeView.cs`、`SoulGaugeArt.asset`、`LaneHud.prefab`、`CellFade.anim`）
- 去掉旧的「直接画满 + 同图加色叠加」近似；实现 `ShowTime` 的 pending 规则：
  `length = floor(points/200)`，`pending = length > floor(previousPoints/200) && elapsed < 0.45`，
  `solid = length - pending`；被 pending 的 cell 不画实心，改画 CellFade 贴图：
  `1p_bar_fade.png`（红）/`bar_clear_transition_fade.png`（过线格）/`bar_clear_fade.png`（金），
  位置按 prefab（738+(length−1)·21，y 27/60），alpha = elapsed/0.45（CellFade.anim 0→1 线性）。
  过线 cap 的显示条件改为 `IsClear && !(pending && length == clearCell)`。
- 彩虹：完全按 `SoulRainbow<Easy/Normal/Hard>.anim`——0.6 s 入场 + 0.6 s 循环（总 1.2 s，
  满槽后从 0 起算，之后 `0.6 + (t−0.6) % 0.6`）。RainbowA 当前帧、alpha = clamp(t/0.45)；
  RainbowB 下一帧（(k+1)%8），入场 alpha = (u² + k·u)/6（第 k 个 75 ms 窗口，k=0..5），
  循环段 alpha = u（每 75 ms 线性 0→1 的锯齿）；帧 = floor(t/0.075) 的 0..7。
- 魂 overlay：alpha 0.5（128）；仍按 SoulOverlay.anim 帧 0,1,4,5 显示。
- 位置/尺寸均按 prefab：RainbowA/B (731, lane_top−67) 1057×78；CellFade y 27/60；
  红/金/clear 贴图用 `SoulGaugeArt` 的实际 sprite（1p_bar_fade、bar_clear_fade、
  bar_clear_transition_fade）。

### 3. 贴图/时间循环错误
- **DrumrollCounter**：旧 timer 0.65 s（猜）→ 按 `DrumrollCounterView.cs` 用 clip 长度
  **2.698 s**（最后一次命中起算）；alpha 1 到 2.532 s，再 166 ms 线性到 0；数字 stretch 仍用
  TextStretch（从最后命中起算），数字在 2.698 s 后消失。
- **HitRing 大音符**：旧代码对大音符套用小音符的 cel 时刻（0.0545/0.0727/0.0909）且 0.2 s 截止。
  按 `HitRingGoodBig/OkBig.anim`：cel 0/0.04/0.06/0.08，alpha 1 到 0.15 → 0.25，时长 0.25 s；
  `HitRingGood/Ok`：cel 0/0.0545/0.0727/0.0909，alpha 1 到 0.1667 → 0.2，时长 0.2 s。大音符
  缩放 0.4→1（0.05 s）仍按 `HitRingView`；两条 ray 的尺寸/alpha 与 `HitRingView.ShowTime` 一致。
- **GaugeHitEffect（落点爆闪）**：按 `GaugeHitEffect.anim` 的阶梯色（Infinity 切线）：t<0.1167
  (253,249,0)，<0.1547 (255,161,55)，其后 (230,41,55)（旧值是手填的近似色）；尺寸 185.6→348
  仍为线性（原曲线斜率即割线），alpha 1 到 0.3 → 0.383；落点 id 仍用 0/0.0333/0.0667 的 3 cel。
- **ComboGlimmer**：行 y 位移按 anim：0.2334 s 内 0→14 px 上升、0.25 s 回到 0，行间错开 1/6 s
  （旧代码 60 px/s 持续上升不回落）。alpha 曲线（Row0：1 到 0.086 → 0 到 0.25）保持不变。
- **GOGO**：火的位置改为 prefab 固定坐标 (626, lane_top+109)（旧代码跟随 judge 并偏 2 px）；
  6 个爆炸位置改为 prefab 的 152/480/800/1120/1440/1768、中心 y 729/726（旧值整体偏 12–15 px）。

### 4. 新增缺失组件：演奏 HUD 的评级徽章（PlayScoreRankView）
- 旧版演奏 HUD 完全没有这个组件（源码 `NoteLane.prefab/ScoreCounter/PlayScoreRank`，
  (152,118) 208×208，`ScoreRankView` + `ScoreRankAnimation` + `PlayScoreRankView`）。
- 新增 `port/tools/play_bake.py`，从 `PlayScoreRank.anim` 烘出曲线到 `port/app/src/play_clips.h`
  （162 个 60 fps key：m_Alpha、m_AnchoredPosition.y）。
- `game.c`：维护 `play_rank`（`ScoreRankUtil.FromScore(score, kiwami)`，只在变化时记时刻），
  绘制 2.6833 s 内的徽章：`s{72+2·rank}.png` 208×208，中心 (152, lane_top−118)，随 anim 上漂
  0..54.7 px、alpha 起落，图标位置补偿 `ScoreRankAnimation` 末帧的 +5 px；rank 0 不画。

### 验证
- 新宿主渲染测试 `C:\Temp\otp-verify46\test_playhud.c`（含 game.c，AUTO 打 `otp-reference01` 的
  第一首到 78 s）：`cell fade at 5167ms`、`rank badge at 57334ms rank=1 since 251ms`、
  `roll counter at 58134ms count=1 timer=2.698`、`full gauge at 78167ms gauge=10000` 全部抓到并
  输出 `hud_cellfade/rank/roll/full/full_nocrowd.png`，exit 0。
- crowd 单测（otanim 直接画）：原视图映射 0 非黑像素；中心映射每帧 1.3k–1.5k。
  `hud_full` vs `hud_full_nocrowd`（仅 gauge 9999 差异）下带差 3,376 px。
- `preview.ps1 -Out C:/Temp/otp-verify47`：AUTO 456 良 / 0 可 / 0 不可 / 87 连打 / 1002780 分，
  `Result -> wheel OK`；`test_score` 与 `test_balloon` 重跑均通过。
- VPK：`dist/OurTaikoPlayV.vpk` **54,666,801 字节，SHA-256
  `5095B2ACBCE267BA1ABE726320B5D1ACFA7EDA690ED01BCBF9931675865D65FC`**，659 条目 CRC 全过；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。

### 仍未覆盖（下一批演奏界面）
- `OtanimView.Sample` 的**子帧缓动**（相邻帧同一 part 的 x/y/颜色线性插值）未实现：当前
  `otanim_draw` 仍取整数帧，stage/dancer 在 60 fps 下看起来比原版顿。
- `PlayScoreRank` 徽章只在 rank 变化时出现 2.68 s；`#SCENEPRESET`/分支路线等未支持项未动。
- HUD 仍有少量早期近似：连打气泡与气球的互斥、TimingFeedback 样式、`NoteLane` 的
  `PlayerIcon`/`ModifierBadges` 等细节未逐 prefab 核对。---

## 追加修复（2026-12-23 05:3x，演奏界面再审计：renda、大音符烟花、TimingFeedback、mod 徽章、ScoreAddition 池）

用户反馈「缺失的细节动画远不止这些」。把 `NoteLane.prefab` / `LaneHud.prefab` 上所有
`ClipSampler`/`AnimatedFloat`/视图脚本逐一对过移植版后，又补了 5 块并修了 2 处：

### 1. StageRendaView：连打命中甩出的角色（原来完全没画）
- `renda/common_0.otanim` 有 6 个一次性 clip（hit_0..hit_5，60 fps，1.72–2.23 s），每次
  连打命中随机播一个，整幅 1920×1080 铺在演奏区、随机偏移在 catalog `hitSpread`
  `[[375,15]]` 内，可同时多个、新的在上；播完即止。
- `stage.c` 新增 `stage_renda_hit()` + 24 槽活动表，`stage_draw_ex` 在 scene 之后、dancers
  之前绘制（上游 StageView 的顺序：scene → header → renda → dancers → footer → crowd）。
  `game.c` 在连打命中（人打与 AUTO）处调用；`optimize_assets.py` 已加入
  `renda/common_0`（VPK 含 `stage/renda/common_0.otanim`）。
- 验证：`test_renda.c` 命中后 0.05 s 相对无命中帧差 73,888 像素（覆盖 x0-959 y2-508）。

### 2. NoteArcView 的烟花尾迹（大音符命中，原版每 3 帧一朵）
- `NoteArcView.Spawn(big)` 记录 trail；`ShowTrails` 在 60 fps 语义下：trail 活
  5+8*3+13=42 帧；j=0..8 时在 flight 帧 5+3j 出现一朵，位置 =
  `NoteArcPath.Position((2.58+3.085*j)/30)`，精灵为 `game/hit_effect/firework.png` 的 13 帧
  （256×256，4×4 切片，帧 0 在 PNG 顶行）。本轮在 `draw_flights` 里按此实现；trail 起始
  由大音符（kind 3/4）命中时记录（16 槽）。小音符只飞不冒花。

### 3. TimingFeedbackView
- `.45 s` 显示、最后 `.12 s` 才淡出：alpha = clamp(judge_timer/0.12, 0, 1)。
- 颜色：<0 `(55,155,255)`、>0 `(255,75,65)`、=0 **白色**（旧代码 0 也按红色）。
- 格式：符号保留原始符号（-0 仍为 "-"），绝对值四舍五入（AwayFromZero）后 "ms"。

### 4. ModifierBadgeView（原来只有一个 auto 图标，位置也不对）
- prefab 网格 `(170,77)`、44 px 方格、3 列；顺序 auto → speed → doron → abekobe →
  kimagure/detarame。speed 仅在 >1.0 时显示，取 `SpeedBadgeValues`
  = {11..20,25,30,35,40} 中最近的较低档（x1.1..x4 共 14 张 `mod_speed_*`）；其余用
  `mod_doron/mod_abekobe/mod_kimagure/mod_detarame`，auto 用 `mod_auto.png`（40×40，其余 39×38）。

### 5. ScoreCounterView / ScoreAdditionView
- 每次加分（连打/气球 +100、判定加分）各自启动一行 ScoreAddition；最多 16 行并行，每行按
  自己的开始时间跑 0.4467 s（旧的单行会被下一次加分覆盖）。
- 数字用 `score_number.png` 叠 prefab 的橙色 `m_Color (0.996, 0.4, 0)`
  = (254,102,0)（旧值 (255,170,40) 是估的）。
- 连打/气球 +100 也重开 ScoreCounter 的 TextStretch，计时统一 0.45 s（旧的是 0.35，起相不对）。

### 核对后确认已正确的（未改）
- `Judgment` 的纵向拉伸即 TextStretch（JudgmentFade.anim 的 m_ScaleCurves·y 与
  TextStretch 一致：1.025→1.15→0.95→1.0），当前实现保留。
- ComboView 的 minimum=10 / silverFrom=50 / goldFrom=100 / pitch=52 与 prefab 一致。
- `ComboAnnounce`、`BalloonCounter`、`DrumrollCounter`、`Kusudama`、`SoulGauge` 的 clip 归属
  已在本轮/or 前轮对齐。

### 仍未覆盖的演奏界面（下一次继续）
- `BranchLaneView` + `BranchChange.anim`（分支路线标签/背景/升级降级动画）：需要 #BRANCHSTART
  的真实路线判定，当前解析器固定 M 路线，只画了静态 master 底色。
- `#LANE_ALPHA`（按小节改变通道背景透明度）未解析、未画。
- `ChartBackdropView`（#BGIMAGE / 影片背景）未支持。
- `DonLaneDriver` 的 3D Don 动作（Nijiiro 的 3D 角色；本皮肤只有 2D，判定为无角色）。
- `Otanim` 的 part RGB 着色未实现（默认 set 全是白色，不影响当前素材）。
- 若干 HUD 曲线仍用分段线性 `anim_curve`，未逐条按 Unity Hermite 切线求值
  （GogoEntry 的 Fire 缩放等零切线曲线会略有差异）。

### 验证
- 宿主 `preview.ps1 -Out C:/Temp/otp-verify49`：AUTO 456 良 / 0 可 / 0 不可 / 87 连打 /
  1002780 分，`Result -> wheel OK`。
- `test_playhud` 用新 stage/game 重跑：full/roll/pending/rank/spark 全部抓到（exit 0）；
  `test_renda` 通过（见上）。
- VPK：`dist/OurTaikoPlayV.vpk` **54,694,061 字节，SHA-256
  `2C582557B694350E10347DC578AAF77F63462E140AC208535E6762E7DD5239ED`**，660 条目 CRC 全过；
  已部署 `ux0/app/OTPV00002`，eboot 与包内一致。Vita3K 需完全重启。---

## 3D Don（2026-12-23 06:3x）：bake + 皮肤渲染 + DonLaneDriver 状态

按 `Assets/OurTaiko/Resources/Chara` 的原素材把演奏页的 3D Don（Chara3D / DonLaneDriver）接进来了，
替换原来画的 2D `pc_don.png`。

### 资产（离线 bake：`port/tools/don_bake.py`）
- 输入：`cos/0.glb`（1849 顶点 / 2596 三角形 / 40 关节 / 3 材质：身体、脸盘底、脸平面）、
  `animations.glb`（只用演奏需要的 19 段动作）、`face/face_000000.png`（12 张脸）。
- 输出到 `<skin root>/don/`：`don3d.bin`（1,100,609 B）、`body.png`、`facehip.png`、`face.png`。
- 调色按 `Chara3D.SetDonColors`（red→color1、green→color2、blue→color3；1P 默认
  color1=(104,191,192)、color2=(249,71,40)、color3=(249,240,225)）。
- 动作：在 **animations.glb 自己的骨架**里采样（通道索引属于那个文件的 46 个节点；40 关节与模型
  同序同名）。每帧 60 fps 求 `skin = globalPose * inverseBind`（模型自己的 inverseBind），
  取 3×4 矩阵按 运动/关节/分量 量化成 uint16（配 min/step 反量化表）；
  每帧还存 EXTRA 关节 x 轴 ×100 取整得到的脸索引（255 = 该动作不改脸）。
- 19 段动作总 946 帧（动作矩阵 908 KB）。

### 运行时（`port/app/src/don3d.c/.h`）
- 移植 `Chara3D`：SetAnim（循环/一次性、prev 返回）、SetBeat/beatAdvanced、Update（
  b < 52 的动作按 BPM 拍同步：Normal×4 拍、NormLoop×2、Sabi×8、BalloonLoop÷2；Kusu 等
  `(frames-1)*1000/60` 慢放；一次性到末帧回 prev）、逐帧脸、CPU 蒙皮（1849 顶点 ×4 权重）、
  固定正交相机（RotX 181.25°、RotY 23°、Scale720×1.5=975 单位/米、Don 在 640×640 区域的
  (320,512)）。
- 移植 `DonLaneDriver.Update/OnJudged`：GOGO（Sabi/SabiStart 及退出）、满槽 FullGage、
  过线 NormUp/NormDown、Miss/Miss6 + 连续 6 可不可的 0.65 暗色 tint、每 10 连击 Combo、
  气球（BalloonLoop/NoBeat/Success/Failure、持球时移到 (615,180) 并改到 lane 之上绘制）、
  大玉（Kusu1PIn/Loop/Failure）。FullCombo（结尾全连）还没有在结束流程里触发。
- 渲染：`don3d_draw` 把三个 primitive 的三角形按视深排序（painter），同贴图连续段合并成一次
  `gfx_texture_draw_tris`；再加一遍“背面/轮廓” pass：所有非脸平面三角形沿屏幕投影法线外扩
  `1.875 * COLOR_0.g` 设计像素，用 `gfx_solid_tris` 填 (13,13,13)——对应 DonModel.shader
  的 Outline pass（不实现 2× 超采样 RT 与 composite 的 16-tap 边缘）。
- 贴图寻址：脸平面 `v' = (v + face)/12`（128×1536 的 12 张脸）；其余保持 glTF v + REPEAT
  （facehip 的 V 在 −1..0）。
- 新 gfx 接口：`gfx_texture_draw_tris`（Vita：`vita2d_draw_array_textured(TRIANGLES)` 一次提交；
  host：复用软件 `draw_tri_tex`）与 `gfx_solid_tris`（Vita：`vita2d_draw_array(TRIANGLES)`）。
- 接入：`start_song` 里 `don3d_reset()`；`apply_judge` 更新 `miss_streak` 并调用 Combo / Miss；
  `handle_drum_hit` 的气球/大玉分支调用 `don3d_balloon_hit` / `don3d_kusu_hit`；`game_update`
  的演奏段调 `don3d_drive(...)`；`render_play` 用 `don3d_draw()`（默认在 header 后、lane 前；
  持球时在 lane 前景后、HUD 前）。`main_vita.c` / `main_host.c` 设置 `don3d_set_root`
  （`app0:/data/skin` / staged skin），关机时 `don3d_shutdown`。CMake 增加 `src/don3d.c`。

### 验证
- 主机 `test_don`（只画 Don）与 `preview.ps1 -Out C:/Temp/otp-verify51`：Don 以 teal 鼓身、
  cream 脸盘环、红脸、cream 脚出现在左上方并以 GOGO 的 Sabi 动作举手；`songs=6 final_screen=3
  score=1002780 good=456 ok=0 bad=0 rolls=87 max_combo=456`，`Result -> wheel OK`。
- VPK：`dist/OurTaikoPlayV.vpk` **55,380,449 字节，SHA-256
  `306403FF13BEFF079EB5EB10A103B4144EDC0F25933C290DA885CE88B59F34E7`**，664 条目 CRC 全过
  （含 `data/skin/don/{don3d.bin,body.png,facehip.png,face.png}`）；已部署 `ux0/app/OTPV00002`，
  eboot 与包内一致。

### 待办 / 已知差异
- 没有 z-buffer/MSAA，用 painter 排序 + mesh 法线外扩近似描边（内部遮挡不完全等同源渲染）；
  16-tap composite 边缘与 2× 超采样没做。
- 金色满槽 tint 在源里 `SetTint(..., amount 0)` 等于无效果，未额外实现。
- 只接了演奏页；入口/选曲/结算的 Don（DonEntrance/DonStill/结果动作）未接。
- 连续 miss 的暗色只作用于 3D Don，顶部的 2D HUD 不受影响。
- 真机性能未测：新增 CPU 蒙皮（1849 顶点）+ 2596 三角形两遍绘制（每帧约 5.2k 三角形，按贴图合并
  批次）。按估算 1–2.5 ms/帧；请用 `OTPV_PERF` 看真机 fps10。---

## 3D Don 外表修正（2026-12-23 07:2x）

对照 PC 参考画面（`C:/Temp/otp-reference01/OurTaikoPlay_Data/play10.png`）发现 3D Don 的
脸盘外圈多了一圈粗黑边、眼睛嘴偏小，按上游源码修正：

1. **脸平面缩放**：`DonPart.FitFacePlane(normalizeFace:false)`（`DonModels.cs:197`）把
   face 材质（`face2_FACIAL...`）的顶点按包围盒中心放大到
   `FacePlaneSize(0.137) × FacePlateScale(4/3)`。`don_bake.py` 烘 `kind==2` 时按同公式缩放
   位置（bake 后脸平面宽 0.1824 m），眼睛/嘴大小与参考一致。
2. **画家排序精度**：没有 z-buffer，原先按整个三角形的平均深度排序，鼓面/脸盘壳（`DonFACEHIP`
   是贴在鼓面前方、几乎同深的壳）和鼓内壁互相盖错——粗黑边就是鼓内壁盖在脸盘上。
   现在 `don3d.c` 把投影面积 > 40 设计 px²（2D 叉积 > 80）的三角形最多细分 3 层，再按局部
   平均深度从远到近画（实测一个常见帧 8,086 个 painter 三角形 / 13,278 个动态顶点），
   并给脸盘/脸平面各加 -0.045/-0.065 米等效的深度偏移，把它们画到鼓口内壁前面（源里由
   ZTest 决定）。
3. 脸部贴图按动作的 EXTRA 关节脸号取 `face.png` 的 cell（Normal 动作第 0..39 帧是 4 号脸，
   其余帧 0/7 号），这与上游 `Chara3D.ApplyAnimFace` 相同；之前测试只固定 0 号脸，所以
   看起来表情不对。

验证：主机用 Python 的逐像素 z-buffer 参考渲染（`C:/Temp/otp-verify50/don_zbuf.py`，按
`Chara3D`/`DonModel.shader` 的投影/贴图/透明度/脸盘缩放逐像素深度测试）逐帧对比，细分后的
C 渲染（`C:/Temp/otp-verify52/play.png`）与 z-buffer 参考在鼓身/脸盘/表情上一致；`preview`
AUTO 仍为 456 良/0 可/0 不可/87 连打/1,002,780 分，`Result -> wheel OK`。

VPK：`dist/OurTaikoPlayV.vpk` **55,380,836 字节，SHA-256
`1289448F3859B351DBD9AD127070F9FF3FA2864D090900E2993CA4B989B168AD`**，664 条目 CRC 全过；
已部署 `ux0/app/OTPV00002`（eboot / don3d.bin 与包内一致）。

仍存差异：没有 2× 超采样 / MSAA / composite 16-tap 边缘，轮廓 pass 用顶点法线外扩近似（比参考
略细、有锯齿）；细分让 CPU 绘制三角形数变为约 3 倍，需用真机 `OTPV_PERF` 复核帧率。

---

## 3D Don：逐像素深度、超采样与 DonComposite（2026-12-23 01:2x，macOS）

本轮在 Mac 上做（`port/scripts/build.sh`）。没有 Vita3K / 真机，所以 **GXM 路径只编译过，没有
运行过**；下面的画面与数值都来自主机渲染器，它按同样的步骤实现。

### 审计：与 `docs/pc22/play10.png` 的差异及上游依据
| 区域 | 原来 | 上游 |
|---|---|---|
| 手臂、鼓边、脚的内部黑线 | 没有（只有剪影外圈） | `DonModel.shader` Outline pass：背面沿法线外推并受深度测试；`Chara3D.cs` `Draw()` 先画模型再画线 |
| 线宽 | 1.875 设计单位 | `DonView.cs` `Draw()`：`2.5 * drawScale * 1080 * ppu / 720` 是**目标像素**，目标是屏幕的 2 倍，折合 3.75 设计单位 |
| 线的颜色 | (13,13,13) | `half4(0.05,…)`，工程是线性空间（`ProjectSettings.asset` `m_ActiveColorSpace: 1`），屏幕上是 (63,63,63)；参考截图的 Don 区域里正好有 2,542 个 (63,63,63) 像素 |
| 外圈 | 没有 | `DonComposite.shader`：16 个采样点、`1.5 * drawScale * ppu` 目标像素，纯黑 |
| 鼓身的浅色带 | 没有 | 身体贴图 REPEAT：V 7.66 行处与第 0 行混合（`DonModels.cs` `wrapMode = Repeat`） |
| Miss 连击的暗色 | 贴图 × 0.65 | 线性空间 × 0.65 |
| 满槽 tint | 当作无效果 | `rgb * (1 - amount) + _TintColor * a`：amount 为 0 时仍加上 (125,110,5)。上一节「等于无效果」的结论是错的 |

### 改动
- `gfx.h` 新增 `gfx_model_*`。Vita：640×640、4×MSAA（存储时 resolve）、D16 深度的离屏场景；合成用
  vita2d 自带的着色器加混合方式完成，不需要自编 GXP：4 次 0.25 相加（footprint 平均），16 次
  `BLEND_FUNC_MAX` 只写 alpha（黑边），再以 One / OneMinusSrcAlpha 显示。主机 `gfx_soft.c` 同步实现。
- `don3d.c`：`don3d_prepare()` 在主场景之前画离屏目标，动作帧 / 脸 / tint 没变就不重画（同 `DonView`
  的 Dirty）。正面剔除；线按插值法线 z > 0.3 裁掉（着色器逐像素 discard，正交投影下等价）。
- `don_bake.py`：身体贴图按线性空间预先纵向过滤 8 倍；另烘 `*_streak.png`、`*_full.png`。`don3d.bin` 不变。
- 画家算法保留为后备：离屏目标创建失败时使用，那时没有内部黑线。
- 顺带修正 `DonLaneDriver.UpdateBalloon`：原代码在持气球时调用 `react()`，被它自己的条件挡住，
  `BALLOON_NOBEAT` 从未播放；停手后再敲也不会回到 `BALLOON_LOOP`。
- `OTPV_PERF` 增加 `don_us`（每帧 `don3d_prepare` 的 CPU 微秒）。

### 验证
- 新增 `port/app/tests/don_test.c`：逐帧画 19 个动作共 945 帧。用它在参考截图里找姿势，新旧渲染器都定位到
  Sabi 第 64 帧；在同一批 10,932 个像素上与缩到 960×540 的参考比较：平均绝对差 **16.08 → 3.72**，差值超过 40
  的像素 **1,664 → 405**（剩下的集中在剪影边缘，那里参考混的是游戏背景，测试用的是纯色）。
- 三角形：每帧平均 2,639、最多 2,673（945 帧实数），原来是 2,568 个描边三角形加 4.7k–8.1k 个 painter 三角形。
- AUTO 回归（456 良的基准谱面不在这台 Mac 上，用两份替代基线，均与改动前相同）：内置 TEST PULSE
  `score=1000900 good=131 ok=0 bad=0 rolls=53 max_combo=131`；上游 `Tests/Shared/Songs~`
  `score=1000230 good=77 ok=0 bad=0 rolls=0 max_combo=77`；两次都 `Result -> wheel OK`。
- VPK：`build/vita/OurTaikoPlayV.vpk` **52,223,263 字节，SHA-256 `7a88fe2701e03daca2c0a4609c1cecaacf855f10eb103337da382f2506e87201`**，663 条目，`unzip -t` 全过。未部署 Vita3K，未做 eboot 对比。

### 仍存差异
- MSAA resolve、脸部贴图过滤和最终混合在 sRGB 值上进行，上游在线性空间；边缘像素略有色差。
- 上游贴图带 mipmap（Trilinear），这里没有。
- 真机帧率、显存与 GXM 路径本身未验证。

## 3D Don：入口、选曲、结算与结尾动作（2026-12-23 01:2x，macOS）

同样没有 Vita3K / 真机：下面的画面与数值来自主机渲染器，VPK 只做了打包检查。

### 审计：原来与上游
| 画面 | 原来 | 上游 |
|---|---|---|
| 入口 | 没有 Don，也没有名牌 | `EntryDons.cs`：参加后站在 (215,910)，`EntryIn` 接 `EntryLoop`，`Drop()` 从下方跃入（317 ms 升 615，再 183 ms 落回）；`Entry.unity` Nameplate (14,910) |
| 选曲 | 静态图 `pc_don.png` | `SongSelectScene.cs` `PlaceDons()`：`SelectLoop`，(225,925)；选项打开 / 关闭播 `SelectPanelUp` / `SelectPanelDown`（`OnOptionsOpened` / `OnOptionsClosing`） |
| 结算 | 静态图按正弦上下跳，过关时底图两帧交替 | `ResultBoard.cs` `PlaceDon()` / `DrawDon()`：(238,919)、0.865 倍，过关 `Normal`；失败先 `MissNormal`，五行成绩落完后循环 `Miss6`。底图 `DonBack` 是静止的，名牌在 (2,922) |
| 结尾 | 动作随画面冻结 | `DonLaneDriver.cs` `OnEnding()`：过关且无不可播 `FullCombo`；`PlayScene.cs` `UpdateEnding()` 期间继续驱动 |

菜单里的 Don 用 `Chara3D` 默认姿势（Y 27.5°，演奏时是 23°）和默认速度 100 BPM；`EntryLoop` / `SelectLoop`
的拍长再除以 1.20。

### 改动
- `don_bake.py`：加 `EntryIn` 6、`EntryLoop` 7、`MissNormal` 16、`SelectLoop` 23、`SelectPanelDown` 24、
  `SelectPanelUp` 25，共 25 个动作，`don3d.bin` 1,316,906 字节。
- `don3d.c`：位置、倍率、朝向不再写死为演奏页（`don3d_place` / `don3d_move` / `don3d_draw_at`）；`don3d_ending()`。
- `game.c`：`drive_menu_don()` 按画面摆放并驱动；`drive_play_don()` 在结尾期间也调用；`game_prepare()` 供主循环在主场景前调用。
- 去掉入口 / 选曲 / 结算里的静态 Don、正弦跳动和底图交替，这些在上游都没有依据。

### 验证
- 与 PC 截图比（`docs/pc22`，缩到 960×540；只比剪影内缩 2 px 的像素，避开背景）。在该动作的全部帧里找最接近的一帧，三张都在**零偏移**处最吻合：

| 截图 | 动作 / 帧 | 平均绝对差 | 差值 > 40 的像素 |
|---|---|---:|---:|
| `select.png` | SelectLoop 4 | 2.97 | 161 / 12,061 |
| `select_diff.png` | SelectLoop 5 | 3.42 | 198 / 12,029 |
| `result.png` | Normal 47 | 3.35 | 150 / 8,771 |

- 新增 `port/app/tests/don_scene_test.c`：走完入口 → 选曲 → 选项 → 满连 → 结算，再不击打失败一次，逐步核对动作号，全部通过
  （失败结算在 3.750 s 即第五行落下时转 `Miss6`）。`don_test.c` 增加 `menu` 模式，供上表使用。
- AUTO 回归与改动前相同：TEST PULSE `score=1000900 good=131 ok=0 bad=0 rolls=53 max_combo=131`；
  `Tests/Shared/Songs~` `score=1000230 good=77 ok=0 bad=0 rolls=0 max_combo=77`；两次都 `Result -> wheel OK`。
  456 良的基准谱面仍不在这台 Mac 上。
- VPK：**52,328,550 字节，SHA-256 `8eefdefc5bcaeb0467bc6aa2ebd9c626c97f21938bbcbc3c7f6efc8aa40a697b`**，663 条目，`unzip -t` 全过。未部署，未做 eboot 对比。

### 仍存差异
- 入口的 Don 没有 PC 截图可比，只按源码核对了位置与时间；名牌在上游 200 ms 淡入（`EntryFlow.NameplateFadeMs`），这里直接出现。
- 登录面板带来的 `DonEntrance` 跳跃、2P 的 Don、外观自定义（`DonLooks`）没有移植。
- 菜单里每次动作换帧都要重画离屏目标，真机开销未测（`OTPV_PERF` 的 `don_us` 现在覆盖所有画面）。

## 谱面分歧、#LANE_ALPHA、BGIMAGE 与车道层级（2026-12-23 01:4x，macOS）

同样没有 Vita3K / 真机：画面来自主机渲染器，VPK 只做了打包检查。

### 上游依据
| 内容 | 上游 |
|---|---|
| 谱面解析 | 包 TJAParser v0.24.0（commit 361f907）`TjaParser.cs`、`NoteMoji.cs`、`LaneAlpha.cs`；本地克隆在 `ref/TJAParser`，不入库 |
| 路线判定与推进 | `Core/PlaySession.cs` `IsActive` 212、`IsShown` 218、`DisplayBranchAt` 226、`Advance` 367、`SelectBranch` 384、`Hit` 492；`Core/BranchConditions.cs` |
| 路线动画 | `Play/BranchLaneView.cs` `Select` 41、`ShowTime` 74；`BranchChange.anim`（1.392 s）；`NoteLane.prefab` BranchIndicator |
| 车道透明度 | `Play/PlayerLane.cs` `ShowLaneAlpha` 312 |
| 背景图 | `Play/ChartBackdropView.cs` `UsePicture` / `Cover` / `Choose`；`Play.Single.unity` ChartBackdrop 1920×1080，在 StageUpper / StageLower 之下 |
| 车道层级 | `NoteLane.prefab`：没有遮罩组件；HitRing 在 PlayerCover 之后、Drum 之前 |

### 改动
- `tja.cpp` / `tja.hpp`：解析器按上游重写。三条路线都保留，各自从 `#BRANCHSTART` 的状态开始；速度、节拍、滚动时钟、
  `#SECTION`、`#LEVELHOLD`、`#LANE_ALPHA`、各路线气球表、音符文字都随谱面输出。原来只取一条路线。
- 新增 `branch.c` / `branch.h`：判定条件、当前路线、GOGO / BPM / 拍 / 滚动时钟 / 车道透明度的查询。
- `game.c`：
  - 每次按键按 `PlaySession.Hit` 判定：咚、咔分两条队列，打错颜色不再算掉前面的音符；一帧只判一次按键。
  - 长帧在每个判定点拆开；计分的 N 只数公共音符加达人路线，魂槽按路线各算各的。
  - 漏掉的音符继续滚出车道（原来立即消失）；音符文字用解析出的帧号；表情从音符自己的拍开始。
  - 分歧车道动画；`#LANE_ALPHA` 只淡化车道底、路线底色和 GOGO 底色。
  - 去掉车道裁剪，判定光圈移到封面之上、鼓之下（原来左侧被切掉）。
- `stage.c`、`gfx_*`：BGIMAGE（PNG / JPEG）代替页眉和场景，舞者、连打特效、footer、人群仍在上面；大图按整数倍缩小。
- `don3d.c`：`don3d.bin` 缺失时 `don3d_set_anim` 会读空模型而崩溃（最初提交就有），已修。

### 验证
- `port/app/tests/tja_golden.py`：与 TJAParser 测试里固定的 SHA-256 比较，6 / 6 一致（OneMeasureOfDonKa、Donkama2000 四个难度、
  分歧谱面整份转储）。
- `port/app/tests/branch_test.c`：跑移植端自己的对局代码，用例与期望值取自上游 `BranchTests.cs`、`BranchLaneFlowTests.cs`、
  `LaneAlphaTests.cs`，66 项全过，AddressSanitizer 无报错。上游 C# 测试本身没有在这台 Mac 上运行（没有 dotnet）。
- 同一程序输出升级 / 降级过程、BGIMAGE 与半透明车道的画面，人工核对过；没有对应的 PC 截图，所以没有像素差数据。
- AUTO 回归不变：TEST PULSE `score=1000900 good=131 ok=0 bad=0 rolls=53 max_combo=131`；
  `Tests/Shared/Songs~` `score=1000230 good=77 ok=0 bad=0 rolls=0 max_combo=77`；两次都 `Result -> wheel OK`。
  456 良的基准谱面仍不在这台 Mac 上。
- VPK：**52,538,139 字节，SHA-256 `b449cde465baf1b566f55ac80243f525e5be87d470f3cf246cf18ee9002d2038`**，663 条目，`unzip -t` 全过。未部署，未做 eboot 对比。

### 与旧文档不一致之处
- “otanim RGB 着色未实现”：已打包的 11 个 common_0 `.otanim` 里没有一个带颜色的绘制，补上也没有可见变化。其它舞台未查。
- “otanim 少量曲线用线性而非 Hermite”：上游 `Otanim.Sample` 本来就是线性插值；`BranchChange.anim` 的切线也等于线性斜率。
  其它 HUD `.anim` 没有逐条查。

### 仍存差异
- 缺 `#E` 或 `#M` 的谱面，上游在普通演奏里拒绝打开，这里照练习模式的办法用现有路线代替。
- 自动演奏的连打速度仍是约 15 次 / 秒，上游是 30 次 / 秒；改它会改变基线的 rolls，单独处理。
- 连打计分用时长的长度，上游对不在拍上的 `8` 用精确分数加尾部补偿，可能差一点分。
- BGIMAGE：不支持 WebP；PNG 边长上限是 GXM 的 4096（上游 8192）；暂停菜单里没有开关。Vita 上的解码和缩小没有实跑。
- BGMOVIE 没有做。

## Mine / AdLib / Kadon 音符与音符表情（2026-12-23 01:4x，macOS）

同样没有 Vita3K / 真机：画面来自主机渲染器，VPK 只做了打包检查。

### 上游依据
- `Core/PlaySession.cs`：`Hit` 492、`NearestTarget`、`KadonWaits`（`KadonWait` 50 ms，37）、`Explode`、`Resolve`；自动演奏不碰 Mine（439）。
- `Core/SoulGauge.cs` `MineDamage` 4%（94）；`Core/PlayResult.cs` `FullCombo` 要求没有踩雷（51）。
- `Play/PlayerLane.cs`：`HitFirstDrumPress` 332、`OnJudged`、`SpawnArc`；`Play/NoteLaneRenderer.cs`：`RestsOpen` 88、`HeadSprite`。
- `Play.Single.unity`：`mineHit` 没有指定音效，所以踩雷没有专门的声音；AdLib 用 `adlib.ogg`，大玉用 `kusudama_pop.ogg`。

### 改动
- 谱面字符 `C` / `F` / `G` 读成 Mine / AdLib / Kadon（原来 `G` 当大咚，`C`、`F` 丢弃）。
- Mine：可内按任意颜色即爆，断连、魂槽 −4%、显示不可但不计入不可；不能再拿全连。放过没有代价。
- AdLib：不显示，按中算连击、分数和魂槽，另外计数，不进良 / 可；飞出的是所打颜色的小音符。
- Kadon：50 ms 内咚、咔各一下，按第一下判定；同一帧同时按两色也算；紫色音符、カドン文字和大音符特效。
- 顺带改正的旧错误：大音符平时应张嘴、只在合拍时闭嘴（原来反了）；气球音符也跟着变表情；
  超时漏掉的音符不再显示不可；大玉破裂改用自己的音效。

### 验证
- `port/app/tests/note_kinds_test.c`：用例与期望值取自上游 `MineTests.cs`、`AdLibTests.cs`、`KadonTests.cs`，75 项全过，
  AddressSanitizer 无报错。其中真实谱面 IrohaUta（4 个 Kadon、1321 个音符）按键和自动两种方式都是全连。
- `branch_test` 66 项、`tja_golden.py` 6 / 6 仍通过。
- AUTO 回归不变：`score=1000900 good=131 ... rolls=53 max_combo=131`；`score=1000230 good=77 ... max_combo=77`；`Result -> wheel OK`。
- VPK：**52,539,330 字节，SHA-256 `e4b06828ece36f5dad2d30cbbbcc5a3136e933160c037230fb1726f679cff2d7`**，663 条目，`unzip -t` 全过。未部署，未做 eboot 对比。

### 仍存差异
- 按键没有先后时间：一帧内同时按两色时，总是先算咔。
- 谱面有纵向 `#SCROLL` 时，上游会把连打条转向尾部，这里仍是水平的。

## 选曲、难度选择、加载过场、结算、菜单音乐与入口（2026-12-23 02:3x，macOS）

没有 Vita3K / 真机：画面来自主机渲染器；声音引擎、GXM 和 vita2d 字体的改动只编译过，没有听过、看过。

### 上游依据
- 选曲：`Scenes/SongSelectScene*.cs`、`SongBoardView.cs`，剪辑 folder_board / song_board / cursor_glow / song_board_ura。
- 难度与选项：`Core/DifficultyCursor.cs`、`Scenes/OptionPanel.cs`、`OptionPanelView.cs`。
- 过场：`Scenes/SongTransition.cs` 17–18（0.532 s，帧 5→55→60→109）、`SongLoadingScene.cs`、`SceneSwitcher.cs`。
- 入口：`Scenes/EntryScene.cs` 与 Entry 场景；只做了移植端已有功能对应的部分。
- 结算：`Core/ResultSequence.cs` 22–170（全部时间）、`Scenes/ResultBoard.cs`（魂槽 165、彩虹 209、最高分 232、皇冠 244、气泡 289）、
  `ResultScene.cs`（输入 318 / 364、声音 381）、`ResultBackground.cs`、`ResultAnalysisView.cs`、`TimingHistogramGraphic.cs`、
  `Core/PlayResult.cs`、`Result.Enso.unity`、`Localization/Strings/Result.csv`。
- 字体：`Text/UiFontSet.cs` 89（Pick）、`Text/TextScripts.cs` 38（Classify）、`Resources/UiFonts/`。

### 改动
- 选曲（`wheel.c`、`game.c`）：轮盘带文件夹、返回和随机选曲板；移动、展开、收起、光标发光按上游时间与剪辑。
- 难度选择：进出动画、表里谱面切换、选项面板滑入滑出；选项语音。
- 过场：场景遮罩和彩虹幕布的开合时长、曲名淡入淡出。
- 入口：敲鼓加入、模式板滑动和确定闪白、名牌淡入。
- 音乐（`audio_vita.c`）：选曲 / 入口 / 结算 BGM 与选曲试听改为流式播放；修掉音效表的一处越界写。
- 结算：
  - 新增 `result_seq.c`：魂槽、各行、分数、评级、皇冠、气泡的先后与时间；咚跳过整段演出，演出结束后才离开；翻页也会先跳过。
  - 13 种提示音与语音：计数循环、落定、魂满、最高分、评级、皇冠、全连、四种评语、过关背景。
  - 背景先是未过关样式，气泡出现时才换成过关样式，富士山有一次伸缩；开场是背景淡出，不是黑幕。
  - 满槽彩虹逐帧叠化、魂的火焰和闪光；选项徽章板；气泡按魂槽量选四种；皇冠的闪光改回普通混合。
  - 判定详情：5 ms 一格、判定窗底色、坐标轴、平均线、早 / 晚 / 零偏差；按不可也计入。
  - 魂槽没过但全连时，存档记全连皇冠，画面不显示（`StoredCrown` / `ResultCrown`）。
- 字体：每段文字按上游规则选字体。新增 `zh.ttf`（上游中文首选的方正胖娃）和字符表 `faces.bin`；含假名或日文字形的用勘亭流。
  行内居中按三种字体各自的上下沿计算。主机预览原来把 `ui.ttf` 画小了约三成，与 Vita 不一致，已改为同一算法。
- `gfx_vita2d.c`：vita2d 每个字体只有一张 512×512 字形图，满了以后新字直接不画（反汇编 `generic_font_draw_text` 确认）。
  现在数着用量，快满时在两帧之间重新打开该字体，最多 2 秒一次。
- 新工具 `port/tools/select_bake.py`（选曲素材）；`lumen_bake.py` 现在输出 `result_clips.h`、`select_clips.h`、`menu_clips.h` 三个文件。
  Windows 上手动打包时，除 `don_bake.py` 外还要跑 `make_fonts.py` 和 `select_bake.py`。`preview.ps1` 的源文件列表已补上，没有在 Windows 上跑过。

### 验证
- 单元测试：`wheel_test` 59 项、`result_seq_test` 38 项、`ui_font_test`、`branch_test`、`note_kinds_test`、`don_scene_test` 全过，AddressSanitizer 无报错。
- 主机 preview `build/verify38`：入口到结算 41 张截图，人工看过；结算含淡入、满槽、分数、评级、皇冠、气泡、跳过、翻页，
  以及一局手动失败的样例（分数与偏差是造的）。没有对应的 PC 截图，所以没有像素差数据。
- AUTO 回归不变：TEST PULSE `score=1000900 good=131 ok=0 bad=0 rolls=53 max_combo=131`；`Tests/Shared/Songs~` 同样 131 良；
  文件夹测试曲库 `score=1000230 good=77 ... max_combo=77`；三次都 `Result -> wheel OK`。456 良的基准谱面仍不在这台 Mac 上。
- VPK：**62,667,785 字节，SHA-256 `ffd6d1431065a9023305365a1051edc0e938b27a6bb8b1ccbba2135b1f30017d`**，712 条目，`unzip -t` 全过。比上一版大约 10 MB，来自菜单音乐、语音、素材和字体。
  未部署，未做 eboot 对比。

### 仍存差异
- 结算：没有偏移校准按钮（移植端没有这两个设置）、评分询问、2P 面板；难度牌和各行标签仍是日文图。
- 入口：没有登录、邀请、2P 和其它模式板；2P 的投币行只是画出来。“自动演奏”板是移植端自己的模式，借用演奏板的图。
- 选曲：没有搜索板、触摸滑动和本地化曲名；随机选曲的随机数不同；上 / 下键移动轮盘、SELECT 切自动演奏是移植端自己的操作。
- 难度选择里 × 直接回到轮盘；音色只有太鼓和静音；旧存档没有良 / 可 / 不可数。
- 过长文字上游只横向压扁，这里等比缩小（vita2d 字体不能单独缩放横向）；半透明描边文字略偏暗。
- vita2d 按字而不按字号存字形：先以小字号出现过的字，放大后会发虚。要彻底解决得自己写字形缓存。

## 搜索、触摸滑动、登录、在线曲库、评分询问、偏移校准与 Vita3K 实测（2026-12-23 04:1x，macOS）

这一轮第一次在 Vita3K 里跑通了整个流程。没有真机。双人界面按决定不做，过长文字保持等比缩小（也是决定，不再算差异）。

### 上游依据
- 偏移校准：`Core/TimingCalibration.cs` 14–49（修正量是平均偏差的一半，A / B 各只能应用一次）、`PlaySettings` 的两个偏移。
- 评分询问：`Scenes/ResultScene.Rating.cs` 34–80（只有在线谱面、且这个账号还没有评过才问）、`Scenes/ChartRatingPrompt.cs`、
  `Online/OnlineClient.Votes.cs` 53。
- 搜索：`SongSearchQuery` / `SongSearchOrder`（难度、星级、三种排序）、`Scenes/SongSearchView.cs`。
- 触摸滑动：`Scenes/SongSelectScene.Swipe.cs`（逐行跟手、惯性、停下时对齐）。
- 登录：`Core/LoginPanelFlow.cs` 19–42、`Scenes/LoginPanel.cs` 546–564（面板与账号环的尺寸）、`Core/QrCode.cs`、
  `Online/OurTaikoAccounts.cs`、`Scenes/PlateUi.cs`。
- 在线曲库：`Online/OnlineClient*.cs`、`Online/PlayableTja.cs`、`Online/Distribution.cs`；过场至少 2 秒取自 `SongLoadingScene`。

### 改动
- 结算页：△ 应用音频偏移 A，□ 应用判定偏移 B；入口新增“游戏设置”，只有这两个偏移。
- 结算后对在线谱面弹出评分询问；本地谱面不弹。
- 选曲：搜索 / 排序板和对话框（关键词用系统键盘）；上下滑动轮盘，点按歌曲板。
- 入口：账号面板，访客、本机账号、扫码登录新账号。授权在玩家自己的手机上完成，本机不输入密码。
- 在线曲库：OurTaiko Database 与 OurTaiko Fanmade 的列表、试听、下载与演奏；下载过的歌留在存储卡，断网也能玩。
- 新模块：`net.cpp`、`net_crypto.cpp`、`online.cpp`、`json.cpp`、`qr.c`、`login.c`、`search.c`、`settings.c`、`prompts.c`、`panel.c`、
  `keyboard_vita.c`、`bench_vita.c`。Windows 主机预览用 `net_none.cpp` 代替联网部分（没有在 Windows 上跑过）。
- 去掉入口的“双人游玩”一行。

### Vita3K 暴露的问题（真机上前两条同样会出错）
- `std::mutex` 从来没有真正上锁：libstdc++ 靠弱符号 `pthread_cancel` 判断有没有线程，静态链接不会把它带进来。链接时强制引入。
- 贴图在 GPU 还在读的时候就被释放，开场幕布结束时崩溃。现在延后 4 帧再释放。
- 演奏中第一次用到的图片现场解码，会卡一下。现在在过场里逐帧预读约 94 张图和舞台动画，读完才开始。
- 只在 Vita3K 出现：它的 `sceNetInetPton` 对域名返回错误值，curl 误当成 IP，HTTPS 证书校验失败。包装了 `inet_pton`。

### 性能
`port/scripts/run-vita3k.sh` 按 Vita 的分辨率、垂直同步和高精度设置启动 Vita3K；`--bench` 按脚本自动操作并记录每帧 CPU 时间，
`--slow` 只用 Mac 的能效核。基准程序同时测出 CPU 与 444 MHz Cortex-A9 的速度比：默认约 2.7–4.8 倍，`--slow` 约 0.75–1.5 倍（有波动）。

每帧 CPU 时间中位数（更新 / Don / 绘制，ms）：

| 画面 | 优化前，默认 | 优化后，默认 | 优化后，`--slow` |
|---|---|---|---|
| 选曲 | 0.03 / 2.10 / 2.60 | 0.03 / 1.83 / 1.62 | 0.20 / 7.20 / 4.15，合计 11.4 |
| 演奏 | 0.02 / 1.83 / 1.81 | 0.02 / 1.60 / 1.34 | 0.13 / 3.96 / 4.47，合计 8.6 |
| 结算 | 0.01 / 2.25 / 1.12 | 0.01 / 1.89 / 0.98 | 没有跑到 |

- 默认速度下各画面约 60 fps。`--slow` 的 CPU 时间低于 16.7 ms 的一帧预算，但它的帧率（7–13 fps）不能参考：模拟器自己的 GPU 转译也被拖慢了。
- 两次相同的运行之间，Don 一项会差到 0.5 ms 左右，小于这个数的变化不能当真。
- 做法：Don 的蒙皮按骨骼组合并矩阵，顶点不再来回复制；一段文字连同八次描边合成一次绘制（原来一个字九次）；皮肤图片按哈希查找；
  `.otanim` 只读需要的剪辑，并以压缩形式留在内存（演奏时堆内存 49.4 → 约 40 MB）。
- 这些不是真机数字：GPU、存储卡和内存带宽都是 Mac 的。

### 验证
- 在 Vita3K 里自动跑完：入口 → 账号面板 → 自动演奏 → 在线曲库（3007 首的 Database）→ 下载 → 演奏 → 结算 → 回到选曲。
  结算 1000480，良 141、可 0、不可 0、连打 22、最大连击 141。画面人工看过。扫码页显示了二维码和验证码；搜索对话框能弹出键盘。
- 单元测试（AddressSanitizer）：`wheel_test` 78 项、`online_test` 70 项、`result_seq_test` 38 项、`branch_test`、`note_kinds_test`（含 IrohaUta）、
  `ui_font_test`、`don_scene_test` 全过。
- 主机 preview `build/verify42`，57 张。与优化前的 `build/verify40` 相比，Don 的优化使 43 张图有个别像素（每张最多 7 个，相差不超过 16）不同，来自浮点舍入；
  其余优化没有改变任何像素。
- AUTO 回归不变：TEST PULSE `score=1000900 good=131 ... rolls=53 max_combo=131`；文件夹测试曲库 `score=1000230 good=77 ... max_combo=77`；
  都是 `Result -> wheel OK`。456 良的基准谱面仍不在这台 Mac 上。
- VPK：**64,581,894 字节，SHA-256 `399a19e5ab5104f313fd84b1a786497a3d82dfb84dc5dbf7902d9491a142d9e9`**，719 条目。已装进 Vita3K 并启动，安装后的 `eboot.bin` 与 VPK 内的 SHA-256 一致
  （`cf05690210c1ba03e46d2ab6123dd6146214c9b2eba61fa34086d418279bc8dd`）。

### 没有验证
- 登录只走到显示二维码，没有人授权过；授权之后的步骤只有对着假服务器的单元测试。
- 没有向服务器投过票；评分询问在主机上看过，提交只在单元测试里跑过。
- 键盘输入文字后搜索：Vita3K 里只看到键盘弹出，没有自动输入；搜索本身由单元测试和主机 preview 覆盖。

### 仍存差异
- 登录只有扫码一种方式；账号环用首字母代替 Don 立绘。
- 不显示封面（WebP）、头像、影片、歌词；MP3 歌曲（Fanmade 847 首中 38 首）提示无法解码。成绩不上传。
- 设置只有两个偏移，上游的设置页大得多；面板没有背景模糊。
- 账号文件用 OpenPsId 加密。Vita3K 没有实现这个接口，在模拟器里等于没有绑定本机。
- 仍有的停顿（默认速度下测得）：进入选曲和入口的第一帧约 0.45 s（在遮罩后面）；第一次显示某个分类 20–50 ms；难度面板约 80–110 ms；
  演奏结束时第一张结尾图约 40 ms。真机会更长。

## 选曲背景条纹与加载过场逐帧还原（2026-12-23 06:0x，macOS）

### 上游依据
- 选曲背景：`Scenes/SongSelectScene.Drawing.cs` 35–50（两张 2880 宽的背景首尾相接，15 秒左移 1920）。
- 过场：`Scenes/SongTransition.cs`、`Resources/SceneSwitcher.prefab`、`Animations/loading_song.txt`；停留 2 秒取自 `SongLoadingScene.cs`；
  `Play/PlayScene.cs` 231–244（幕布完全打开后才开始两秒倒计时）。
- 混合：`ProjectSettings.asset` 49 `m_ActiveColorSpace: 1`，上游在线性光里混合半透明。
- 文字描边：`SkinUi.OutlineWidth`，字号的 0.125 倍，在字形外侧。

### 条纹
移植版只画一张背景。滚动超过 7.5 秒后读到贴图右边界之外，最后一列被拉成横条。现在在接缝处分成两次画。
旧的主机截图（如 `verify42/course_exit.png`）里已经有这个条纹，当时没有看出来。

### 过场原来错在哪里
- 左右幕布各画了整张图，应当各画自己的一半，所以合上和打开时颜色不对。
- 半透明层（白条、角色、星星、底部的光、文字）按存储值混合，应当按线性光混合，所以白条偏暗、发紫。
- 描边太细，淡入淡出时能看到叠在一起的描边。
- 图片到用时才解码，动画中途会停。
- 歌曲倒计时从幕布还没打开时算起，比上游早 0.38 秒。

### 改动
- 新模块 `curtain.c`：图和文字在开始语音播放时逐帧备好；标题、副标题、状态各合成一张带描边的图。
- `gfx_linear_*`：线性光混合。Vita 上用 GPU 的伽马贴图和伽马表面，主机预览用软件模拟。GPU 不支持时退回原来的混合方式，日志里有 `OTPV_LINEAR`。
- `curtain_bake.py`：按上游的双线性采样，直接生成屏幕尺寸的图；`lumen_bake.py` 补上幕布、右侧角色、光和星星的曲线。
- `LEAD_IN_MS` 与 `SONG_LEAD_MS`：2200 → 2582。
- 基准脚本新增 `still`（让游戏时间停住），用来截动画中间的某一帧。

### 验证
- 基准由 `curtain_check.py` 从上游原图、动画曲线和字体独立算出（960×544），不是 Unity 的截图：这台 Mac 上的 Unity 没有许可证，跑不起来。
- 主机：合上、打开各 33 帧全部对比（`tests/curtain_test.c`）。每帧平均差不超过 1.46（满分 255），差值超过 32 的像素不超过 0.65%，集中在文字和角色边缘。
- Vita3K：停在 8 个时刻截图对比。幕布遮满屏幕的 6 帧，平均差 0.08–0.82，超过 32 的像素不超过 0.60%；另外 2 帧能看到后面的画面，
  只核对了幕布部分的差异图。难度面板停留 8 秒以上，背景没有条纹。
- 单元测试（AddressSanitizer）全过：`wheel_test` 78、`online_test` 70、`result_seq_test` 38、`branch_test`、`note_kinds_test`、`ui_font_test`、`don_scene_test`。
- AUTO 回归不变：`build/verify44` `score=1000900 good=131 ... max_combo=131`；文件夹曲库 `score=1000230 good=77`；都是 `Result -> wheel OK`。
- VPK：**64,562,717 字节，SHA-256 `9cb5cbb8808ef53a082903cdabd2045fc023b64a82539fc1d2f82e4863809197`**，721 条目。已装进 Vita3K，`eboot.bin` 的 SHA-256 一致
  （`34ba4fa327f798e4ecb7398033c3609461cc0596ff53411c94e363b343e423cc`）。

### 仍存差异
- 真机没有测过。Vita3K 不让 CPU 读回 GPU 画的内容，所以启动时对伽马表面的自检在模拟器里没有意义。
- 线性光画面每通道 8 位，暗部会有约 1 级的误差。
- 幕布没遮满时，它的边缘仍按存储值混合（约 0.1% 的像素）。
- 圆体（ui.ttf）的字偶距没有应用。
- 准备图片时每张在 Vita3K 上占 6–52 ms，真机更长；这时画面停在难度面板。在线歌曲的下载状态变化时，过场里还有 6–12 ms 的停顿。
- 其他画面仍按存储值混合，大字描边也仍偏细。

## 全部画面改用线性光与上游描边；逐帧核对入口、选曲、演奏、结算（2026-12-23 06:5x，macOS）

### 上游依据
- 混合：`ProjectSettings.asset` 49 `m_ActiveColorSpace: 1`。文字描边：`SkinUi.OutlineWidth`（字号的 0.125 倍，在字形外侧）。
- 入口：`EntryViews.cs` 113–131、210–221、257–262，`DonEntrance.cs`、`EntryDons.cs` 54–70，`SceneSwitcher.cs` 504–511，
  `LoginPanel.cs` 359–372、586、720，`SettingsOverlayView.cs` 81–140、793–799。
- 选曲：`SongSelectScene.cs` 503–532、645–647，`SongSelectManager.cs` 449、886–905，`Generated/PlayOptions.prefab`。
- 演奏：`PlaySession.cs` 451–480，`PlayScene.cs` 118、241、361–367、481–489、667–672，`PlayerLane.cs` 556–578、697–700，
  `SoulGaugeView.cs` 226–233，`StageView.cs` 128、141，`StageBandView.cs` 28、128，`NoteLaneRenderer.cs` 449–464、501–506、625–631，
  `PauseMenuView.cs` 44、701–736，`PlaySettings.cs` 53（判定计数默认打开）。
- 结算：`ResultPointerControl.cs` 33–42，`ResultScene.cs` 439–444，`ResultBoard.cs` 48，`Chara3D.cs` 540、635。
- 毛玻璃：`GlassBackdrop.cs`、`Resources/Glass.shader`、`Resources/GlassBlur.shader`、`GlassPalette.cs`。

### 改动
- 渲染：整个画面画进带伽马的表面，半透明和加色都按线性光混合；贴图一律双线性。GPU 不支持时退回按存储值混合。
- 文字（新模块 `text.c`）：逐字按 TMP 的距离场边缘生成，描边宽度与上游相同；按字号缓存，移动或缩放中的文字不会逐帧重画。
- 毛玻璃：登录和搜索面板背后是打开那一刻的画面，用上游的双重滤波模糊（`gfx_blur.h`）。设置面板改用上游的深色实底。
- 入口：启动时也从遮幕下出现；咚酱选好账号后跃入；只有新旧两块菜单板有动作；设置面板的开合、光标滑动与长按连发；账号圈拖动时光标跟手。
- 选曲：搜索和清除搜索时背景渐变；拖动同一首歌时封面不消失；试听在板子打开后开始，焦点离开或拖动时停；选项箭头位置和 60 帧闪烁；
  最后一行按咚关闭面板时，咚酱不做收起动作；空文件夹不显示气泡。
- 演奏：加判定计数面板和暂停按钮；暂停抽屉的滑入滑出；歌曲时钟启动前不显示音符和舞者；飞行音符、满槽火焰、GOGO 火（加色）、爆炸的方向和层级；
  副标题与谱师每 4 秒轮换；连续漏击时舞台变暗；反向和纵向滚动的连打条；分歧车道缓动。
- 结算：左右滑动翻页；咚酱随页面按子像素移动；魂槽格数只看难度；校准按钮的文字带描边，「已调整」写在数值那一行。
- 预读：入口、选曲、结算的图片在遮幕全黑时读完；难度面板的底图在板子停稳时读。
- `optimize_assets.py` 不再打包 crowd：上游把它画在屏幕外，看不见。

### 验证
- 逐帧：主机连续截图，入口、菜单板、设置、文件夹开合、换曲、拖动、难度、选项、搜索、开场、击打、暂停、继续、结算、翻页，逐帧对照上游的曲线与时长。
  这是对照源码核对，不是与 Unity 画面做像素对比（没有许可证，Unity 跑不起来）。
- 过场仍用 `curtain_check.py` 做像素对比：66 帧里平均差最大 1.10（上一轮 1.46）。
- AUTO：`build/verify47` `score=1005500 good=131 ok=0 bad=0 rolls=99 max_combo=131`；文件夹曲库 `build/verify47s` `score=1000230 good=77 max_combo=77`；
  都是 `Result -> wheel OK`。**基准改变**：自动演奏的连打改按上游的速度（连打每秒 30 次，气球按谱面要求的次数），所以 `rolls` 53 → 99，`score` 1000900 → 1005500；
  良、可、不可和最大连击不变。
- 单元测试（AddressSanitizer）全过：`wheel_test` 78、`online_test` 70、`result_seq_test` 38、`branch_test`、`note_kinds_test`、`ui_font_test`、`don_scene_test`。
  其中 4 个测试的准备步骤要先等开场遮幕结束，或让歌曲时钟先走一帧，期望值没有改。
- Vita3K：入口 → 登录 → 设置 → 搜索 → 演奏 → 暂停 → 重新开始 → 结算 → 翻页 → 选曲，画面正确，约 60 帧。难度面板打开时的停顿 98 → 26 ms，
  结算演出中 49–98 ms 的停顿降到 22 ms 以内。
- VPK：**64,552,568 字节，SHA-256 `d2761ff3d5ca28faf7ed8ba5091d4762f034abb871639c514906bd42063ae248`**，721 条目。已装进 Vita3K，`eboot.bin` 的 SHA-256 一致
  （`6238bf734835858c6cec1ea845dc7911be881af566bc43e2c710130bea83913a`）。

### 仍存差异
- 真机没有测过：伽马表面、毛玻璃的五次离屏绘制、读图停顿。
- 毛玻璃从 960×544 的画面开始缩小（上游是 1920×1080），少一次缩小和最后一次放大，改由双线性读取代替。
- 换到另一种分类的歌曲时才读它的背景（每张约 3 MB，全部常驻超出缓存），第一次会停一两帧。菜单板、设置、登录、搜索和判定详情第一次出现时，
  生成文字还要 10–45 ms（Vita3K 上测得，真机更长）。
- 没有做：名牌的动画图层、在线封面和 JPEG 封面、登录过期提示、入口的「关于」、暂停菜单里练习模式的选项。账号圈上是徽章，不是咚酱的静止像。

## 演奏页三处问题；补齐名牌、封面、练习模式、「关于」（2026-12-23 08:4x，macOS）

### 三处问题的原因
- 背景在第一个音符前不动：`bfda418` 及更早的版本用歌曲时间驱动舞台，开场前它是负数，被夹成 0。上一轮（`59bf6b9`）已改为帧时钟，这一轮在主机和 Vita3K 里确认。
- 抽搐：音频时钟按缓冲区跳，每步 10.67 ms，音符和舞者跟着抖。改为移植上游的歌曲时钟（`Core/SongClock.cs`、`Core/AudioLockedClock.cs`）。
  用户没有说明是哪一张贴图；素材数据本身没有跳变，另一个可能（crowd）上一轮已移除。
- 满魂后的黑线：彩虹魂槽的 8 格在图集里紧贴，双线性采样读到上一格最下面的黑行。`cel_uv` 向内收半个纹素，演奏、结算和难度图标都用它。
  画面最上、最下各两行原来露出底色，现在重复相邻的行。

### 上游依据
- 练习：`Play/PracticeMode.cs`、`Core/PracticeProgress.cs` 13–20（回滚 0.2 s，准备 2 s）、`Play/PracticeView.cs`、`Play/PracticeTimingReview.cs`、
  `Play/PauseMenuView.cs` 447、512，`Play/PlayScene.ModeSwitch.cs` 48，`Assets/Scenes/Play/Play.Practice.unity`。
- 名牌：`Scenes/NameplateView.cs`、`PlateComposition.cs`、`NameplateLayers.cs`、`Online/NameplateDownloads.cs` 35–44。
- 封面、头像：`Scenes/SongJackets.cs` 25–31，`Multi/MultiAvatars.cs`。登录过期：`Scenes/EntryScene.cs` 125。
- 关于：`Scenes/EntryAbout.cs` 19–21、50–84，`RoundButton.cs`、`PressedFace.cs`，`Online/GitHubProject.cs` 25–26、92。

### 改动
- 练习模式（`practice.c`、`pause_menu.c`）：入口第四块板；选小节、速度、分歧路线，准备两秒后开始；判定回看；普通演奏与练习互相切换；暂停菜单的演奏选项和背景图开关。
- 名牌（`plate_set.cpp`、`plate.c`）：从曲库网站取得套件，按上游的图层和动画绘制。
- 图片（`pictures.cpp`、`webp.cpp`）：后台线程解码 PNG、JPEG、WebP；选曲和难度面板显示在线封面；账号圈显示头像或咚酱静止像。
- 入口：登录过期提示；版本号、反馈和 GitHub 按钮、Star 数（`about.c`）。Star 数向 `api.github.com` 匿名查询，10 分钟内最多一次，失败时保留上次的数。
- 停顿：分类背景、难度底图、菜单板在后台解码；面板文字在遮幕后预先生成。
- `optimize_assets.py`：打包 `Resources/About` 的三个图标；`box_chara` 按一半尺寸存。

### 验证
- 主机：文件夹曲库 `build/verify52` `score=1000230 good=77 max_combo=77`；内置谱面 `build/verify53` `score=1005500 good=131 ok=0 bad=0 rolls=99 max_combo=131`；
  都是 `Result -> wheel OK`、`practice OK`。两条基准都没变。
- 单元测试（AddressSanitizer）全过：`practice_test`、`online_test` 86、`wheel_test` 78、`result_seq_test` 38、`branch_test`、`note_kinds_test`、`don_scene_test`、
  `ui_font_test`、`song_clock_test`；`webp_test` 73 张图与参考解码一致（之后没有再改 WebP）。
- 过场：`curtain_check.py` 66 帧，平均差最大 0.89。上下各两行不在上游的布局里，移植版改为重复相邻行，所以脚本不再比较它们。
- Vita3K：第一个音符前背景和舞者在动；满魂截图两张没有黑线；练习的菜单、演奏、回看正常；封面和名牌能显示；Star 数取得成功；约 60 帧。
- 停顿（Vita3K，前 → 后）：设置面板 58 → 10 ms 以内；登录面板 45、菜单板 10–20 → 不再出现；换分类 44–56 → 多数 14 ms 以内；确定难度 60 + 51 → 不再出现。
- VPK：**64,399,063 字节，SHA-256 `c59ff2c2535f8d4baa3bb9557f070bb26d38d10b762d16c11b7e34475a321924`**，727 条目。已装进 Vita3K，`eboot.bin` 的 SHA-256 一致
  （`36cb2038b3db58085097ae56b52d059dc130fa99358f2fc71545de3565e88c7b`）。

### 没有验证
- 真机全部没有测过，包括打开浏览器（`sceAppMgrLaunchAppByUri`）、后台解码和新的歌曲时钟。
- 按钮打开网页只在主机测试里核对了地址，Vita3K 里没有点过。
- 没有用真实账号登录过，所以登录后的头像和名牌只用测试数据核对。练习变速时的声音没有用耳朵听过。
- 任务说明里的 `good=456` 基准谱面不在仓库里，没有跑。

### 仍存差异
- 名牌只下载身上用到的文件（上游全部下载）；套件到达前只显示名字；没有做升段特效和空白标签。
- 封面在内存里留 12 张（上游 24）；咚酱静止像是默认外观；鼓声选项只有太鼓和静音；判定回看总是打开。
- 分类背景要等图片解码完才开始渐变。难度面板第一次打开仍停约 27–37 ms，新出现的在线曲名 10–43 ms（Vita3K）。
- 版本号是移植版自己的（v0.40）；SELECT 切换自动演奏是移植版自己的功能。
- 没有做：背景影片、歌词、MP3 歌曲、成绩上传。

## 停顿、名牌升段特效、歌词、MP3、成绩上传、网页二维码（2026-12-23 09:5x，macOS）

用户的决定：PS Vita 的浏览器打不开这些网页，所以按钮不再打开浏览器；背景影片不做。

### 上游依据
- 歌词：`Core/LyricFile.cs`、`Core/LyricAss.cs`、`Play/LyricsView.cs`；编码 `LocalSongScanner.ReadText`。
- 名牌：`Scenes/PlateComposition.cs` 73、194–228、321（`rankup_instance`、`blank_instance`）。
- 成绩：`Online/OnlineClient.cs` 202–233、300–336、682–845，`Online/PendingScoreQueue.cs`，`Online/OnlineEndpoint.cs` 114–118、278–296，`Online/ServerConfig.cs` 28–57，
  `Core/PlayRecord.cs`，`Scenes/ResultScene.cs` 157–211，`Scenes/SongScores.cs` 25–40，`Play/PlayScene.cs` 335–342，`Play/PlayerLane.cs` 441–451。
- MP3：上游用 BASS 播放。起点和长度的规则没有源码，是用仓库自带的 `libbass.dylib` 对做好的文件逐个测出来的。

### 改动
- 停顿（`text.c`、`game.c`、`main_vita.c`）：字形在单独的线程里生成；难度面板的图片和文字、将要滚到的曲名提前准备。
- 名牌（`plate.c`、`plate_set.cpp`）：空白标签和升段特效。特效的素材由 `optimize_assets.py` 打包。
- 歌词（`lyric_track.cpp`、`lyrics.cpp`、`charset.cpp`）：读 `LYRICS:` 列出的 LRC、SRT、VTT、ASS、SSA，含卡拉 OK 扫色、淡入淡出、移动、换行、边框、底框。
  设置里多一行「歌词」开关。在线谱面的歌词和 WebP 背景图随歌曲一起下载，失败不影响演奏。Shift_JIS 的谱面和 `box.def` 现在也能正确读取。
- MP3（`mp3_file.c`、`audio_vita.c`）：找帧、建跳转表，用 `SceAudiodec` 解码。演奏、练习和试听都支持。
- 成绩上传（`online.cpp`、`game.c`）：
  - 只上传登录账号打的在线谱面。自动演奏、练习和游客的成绩不上传。
  - 进入结算时写入 `online/scores/<键>.json`，之后在后台发送，最多每 30 秒重试一次。断网时打的下次连上再发；键不变，重发不会产生第二条。
  - 发送前核对谱面和音频有没有换过。换过的、或服务器明确拒绝的改名为 `.rejected` 留在本机。
  - 附带回放记录（第 2 版）：每次敲击的时间和类型、偏移、演奏选项、随机翻转的音符。
  - 登录后取回账号在两个曲库的最高分，选曲画面和结算的「新纪录」以它为准；取回之前和游客仍显示本机的记录。
- 网页按钮（`about.c`）：点反馈、GitHub 或 Star 条，显示网址的二维码，用手机扫描；○、× 或点按屏幕返回。这是移植版自己的画面，上游是打开浏览器。

### 顺带发现并改正的问题
- 投票一直发到 `/api/v2/game/charts/…`，服务器回 404。上游按 `ServerConfig.Address` 发到 `/api/v2/sources/<曲库>/game/charts/…`；
  匿名请求这个地址得到 401（要求登录），说明地址存在。第二十轮写的投票功能因此从来没有生效过。
- 演奏中用 SELECT 打开过自动演奏、再关掉，成绩会记成玩家自己的。现在只要用过就不保存、不上传。
- 代码段的结尾离数据段太近时 `vita-elf-create` 会失败（取决于程序大小）。`CMakeLists.txt` 用链接脚本自带的 `__sce_headroom` 留出 16 KB。

### 验证
- 主机：内置谱面 `build/verify59` `score=1005500 good=131 ok=0 bad=0 rolls=99 max_combo=131`；文件夹曲库 `build/verify60` `score=1000230 good=77 max_combo=77`；
  都是 `Result -> wheel OK`、`practice OK`。两条基准都没变。
- 单元测试（AddressSanitizer）全过：`online_test` 113、`lyrics_test` 130、`mp3_test` 1185、`wheel_test` 78、`result_seq_test` 38、`practice_test`、`branch_test`、`note_kinds_test`、
  `text_test`、`ui_font_test`、`don_scene_test`、`digits_test`、`song_clock_test`。`online_test` 用 ThreadSanitizer 再跑一遍，没有报告。
  成绩部分用假服务器核对了请求内容、断网与 503 后重发、同一个键、409、换过音频、游客、换人。
- MP3：95 个文件算出的长度与 libbass 完全一致。Vita3K 里解出的 PCM 与 libbass 比较（开头 3 秒、从 4.0 秒起 2 秒）：错位 0 个采样，平均差 0.5（16 位）。
- 过场：`curtain_check.py` 66 帧，平均差最大 0.89，没变。
- Vita3K：带歌词的 MP3 歌曲能演奏，歌词显示正确；二维码在主机和 Vita3K 的截图上都能被识别出正确的网址。
- 停顿（Vita3K，帧时间超过 8 ms 才记录）：选曲、换分类、进出难度面板、连续滚动都没有慢帧，只剩启动和换画面时遮幕下的读取，以及遮幕刚打开的一两帧（9–17 ms）。
- VPK：**64,553,483 字节，SHA-256 `05c8673c3dbdf94f0d0c890b960c4f7ef8c538bac13e43cc20efdc912c1b3f78`**。已装进 Vita3K，`eboot.bin` 的 SHA-256 一致
  （`e82f47529cd70f41ee12949888fe088c71e43d5c76a77a797200dec2f21cf610`），入口画面约 60 帧。
  Vita3K 启动时在终端打印两行 `Unhandled EXC_BAD_ACCESS`，之后运行正常；当时没有查明原因，见下一节。

### 没有验证
- 没有向真实服务器发送过成绩和投票，也没有用真实账号取过最高分；只用假服务器核对，字段和地址来自上游源码。
- 真机全部没有测过：MP3 解码、后台生成文字、上传时演奏是否掉帧。
- 没有用耳朵听过 MP3，只比较了解码后的数据。

### 仍存差异
- 升段特效在上游只由段位道场的结算播放。移植版没有这个模式，所以平时看不到；画面用测试程序核对过。
- 谱面有分歧又开了随机时，不附带回放（成绩照常上传）：上游的排序会改变同一时刻音符的编号，移植版对不上。
- 离线时打的成绩要等上传成功才算进账号的最高分（与上游相同）。账号自己的歌单、排行榜、段位成绩没有做。
- 不做：背景影片。

## Vita3K 的报错、分歧谱面的回放、账号歌单、段位道场（2026-12-23 11:5x，macOS）

### Vita3K 启动时的两行 `Unhandled EXC_BAD_ACCESS`
不是移植版的错误，不用改。用拦截信号和 `mprotect` 的办法记下调用栈，跑了三次，每次都是同样两处：
1. Vita3K（v0.2.1-4715）把一张贴图交给 GPU 后，用 `mprotect` 把它的内存设成只读（`TextureCache::cache_and_bind_texture` → `add_protect`），好知道内容何时变了。
2. 移植版接着往文字图集里写两个新字形（19 和 13 像素宽）。这次写入触发了保护。
3. macOS 先把异常交给 Vita3K 的 CPU 模拟部分（dynarmic）。它不认识这个地址，打印这一行，再往下传。
4. Vita3K 自己的处理程序恢复写权限、标记贴图已改，写入重新执行。数据没有丢，也不会崩溃。
真机没有这套机制。

### 上游依据
- 回放的音符编号：`List.Sort`（.NET 的内省排序，不稳定）决定同一时刻音符的先后。
- 段位：`Core/DanCourse.cs`、`Core/DanResultFlow.cs`，`Scenes/DanSelectScene.cs`、`DanSelectWidgets.cs`、`DanLoadingCover.cs`、`DanResultScene.cs`，`Play/DanPlayScene.cs`，
  场景 `CourseSelect.Dan`、`Play.Dan`、`Result.Dan`；流程对照 `Tests/Finished/PlayMode/Dan*FlowTests.cs`。
- 排行榜：上游单人模式**没有**排行榜。`ranking` 只出现在联机房间（`MultiRoomScene`、`MultiAvatars`），所以没有东西可以还原；旧待办里的这一条是错的。

### 改动
- 分歧谱面开随机也附带回放（`tja.cpp`、`game.c`）：照搬 .NET 的排序，音符编号与上游一致。
- 账号自己的歌单（`online.cpp`）：登录后显示在选曲画面，打完一首回来时更新。
- 段位道场（新文件 `dan.cpp`、`dan_select.c`、`dan_play.c`、`dan_result.c`、`dan_clips.h`、`game_parts.h`）：
  - 入口多一块「段位道场」；拉门开场、三个分页（本地 / Fanmade / Database）、段位条、曲目与合格条件、确认框、演奏选项、外传代码输入。
  - 三首连打：加载画面、每首前的门、共用的魂槽、条件条（含彩虹和「達成失敗」）、合格 / 不合格演出，暂停只有继续、重来、返回。
  - 结算两页、印章、升段演出（名牌升段特效现在用上了）、祝贺画面。
  - 本机记录存在 `dan_attempts.txt`；登录账号打的服务器段位连同三首成绩一起上传，断网时排队重发，服务器授予段位后重新读取名牌。
  - 本地段位：把 `.otdan.json` 放进 `songs/Dan/`。用过自动演奏的挑战不记录（画面有提示）。

### 验证
- 主机：内置谱面 `build/verify61` `score=1005500 good=131 ok=0 bad=0 rolls=99 max_combo=131`；文件夹曲库 `build/verify62` `score=1000230 good=77 max_combo=77`；
  都是 `Result -> wheel OK`、`practice OK`。两条基准没变。与 `verify59`、`verify60` 逐像素比较：只有入口、登录、设置和加载封面的截图不同（入口多了一块板），
  另有 `swipe.png`（两组都有）和 `wheel_motion.png`（只在内置谱面那组）差 1 级。
- 新测试 `dan_play_test`：选段位 → 合格 → 结算与升段 → 第二首失败 → 重来 → 自动演奏 → 回到入口，全过（ASan）；`dan_test` 156、`online_test` 135 全过。
  `online_test` 的 ThreadSanitizer 起初报 8 处，都是测试自己没加锁读 `dan_keys`，改正后没有报告。
  `branch_test`、`practice_test`、`note_kinds_test`、`lyrics_test`、`don_scene_test`、`wheel_test`、`result_seq_test`、`song_clock_test`、`ui_font_test`、`text_test` 全过。
- 音符编号：28 个服务器谱面的 36 个单人段落里，35 个算出的 `chartHash` 与服务器一致（其中 32 个用稳定排序会不同）。
- Vita3K：本地段位自动演奏三首打完并走到结算；服务器的「2026三段」下载、演奏、不输入而失败、结算、返回选段位，记录写入了文件。
  约 60 帧，剩余内存最低 94,371,840 字节。截图与主机一致。
- VPK：**77,047,788 字节，SHA-256 `65f3f87595b4eb48cb7dc6e2a3653b1efed39abaf06fa685512fd054ab06f2ee`**（多出的约 12.5 MB 是段位的图片和声音）。
  已装进 Vita3K，`eboot.bin` 的 SHA-256 一致（`7025efd461c86c245eed37a765f1a8789e2a5eb57adb04fd71e2d868968f8f78`）。

### 没有验证
- 段位成绩、账号歌单、授予段位后的名牌都只用假服务器核对过，没有用真实账号。
- Vita3K 里没有走过合格后的升段演出和祝贺画面（自动演奏不触发），只在主机上看过。
- 真机没有测过；段位的声音没有用耳朵听过。

### 未知
- 「Black Widow (新版)」魔王（Fanmade，`04f5fe32fbe82a8ee726374b14d36f29`）算出的 `chartHash` 与服务器不同，原因不明。

### 与上游相同、看起来像错误的地方
- 段名偏长时（如「2026三段」）会超出木牌：上游的 `horiName` 固定 36 / 52 px、不缩小，竖排名字最小 36 px。移植版只在超过 200 / 240 px 时等比缩小。
- 结算的「叩けた数」把不可也算进去，条件里的不算（`DanResultScene.cs` 341）。

### 仍存差异
- 段位指定双人谱面的某一侧（P1 / P2）时显示「没有…谱面」：移植版不读双人段落。
- 外传代码用 Vita 的系统键盘输入，提示文字是移植版自己写的。
- 在线段位列表晚到时会重建分页；段位里的歌曲仍会下载背景图，但不显示；结算第二页完全不透明后不再画下面的曲目板。
- 不做：背景影片、双人。

## Windows 主机回归与跨平台编译修复（2026-12-24）

- 拉取 `c829590` 后在本机（Windows 11，VitaSDK 2026.08 / GCC 15.2）重新准备素材
  （`OTPV_UPSTREAM=C:/Temp/otp-upstream` @ `05c0c88`，皮肤 `C:/Temp/OTPlayNijiiroSkin`）验证：
  - 修了两处 Windows 主机编译问题：`wheel.h` 的成员 `near` 与 Windows 头文件的 `near` 宏冲突
    （改名 `near_rows`，`login.c` 里 `Pedestal.near` 同步改为 `around`）；
    `online.cpp` 的 `mkdir(path, 0777)` 在 MinGW 下只有一个参数（`_WIN32` 分支用 `_mkdir`）。
  - `vdpm install curl openssl-1.1.1 zstd` 后，Windows 下 CMake + VitaSDK 交叉编译通过。产物
    `build/vita-win/OurTaikoPlayV.vpk` 为 **77,019,535 字节，SHA-256
    `148225401E16337A529B1FE31FF5106843C7D347736BABCAEC29BD43B8837B26`**；其中 `eboot.bin`
    的 SHA-256 与 macOS 构建一致（`7025efd4…`，1169 条目）。
  - 主机 preview（内置谱面，不传 `-Songs`）通过：`songs=5 final_screen=3 score=1005500
    good=131 ok=0 bad=0 rolls=99 max_combo=131`、`Result -> wheel OK`、`practice OK`，与文档
    中的基准一致。旧的 `-Songs C:/Temp/otp-reference01/Songs`（6 首）不适用于这一版的滑动
    测试步骤（`main_host.c:334`，exit 18）；那一版测试按内置谱面 / 文件夹曲库两组设计。


## 真机安装 0x8010113D：LiveArea 图片格式（2026-12-24）

真机 VitaShell 安装 77 MB 的包时报 0x8010113D（停在 99% 左右）。原因在 port/vita/sce_sys 的
LiveArea 占位图，Vita3K 不检查这些：真机要求 icon0.png 128×128、livearea/contents/bg.png
840×500、livearea/contents/startup.png 280×158，三者都是 **8-bit 索引色 PNG（color type 3）**，
其中 icon0 / bg 不能带 alpha（只有 startup 可以）。原先是 icon0 RGBA 128×128、bg RGB 960×544。

- 已把 icon0.png / g.png 量化成 8-bit 索引色并改到 840×500；startup.png 本来就是 280×158 索引色。
- 新增 port/tools/check_livearea.py 校验这三张图。
- Windows 重新构建后的 VPK：**77,020,055 字节，SHA-256
  974821CA33B40D44931049356C8A2A9EAD801BF57969C42E639BE186234E6370**（eboot.bin 不变，仍与
  macOS 构建的 7025efd4… 一致），已通过 FTP 重新传到 ux0:/OurTaikoPlayV.vpk，读回校验哈希一致。
- 主机 preview（内置谱面）不受影响：score=1005500 good=131 ok=0 bad=0 rolls=99 max_combo=131、
  Result -> wheel OK、practice OK。

（参考：<https://github.com/Hammerill/livearea-specs>，以及各 Vita 移植项目的 0x8010113D 记录。）

## 真机安装 0x80104004：LiveArea template.xml（2026-12-24）

修掉 0x8010113D 之后真机安装又报 `0x80104004`。查 vitasdk 的 livearea.h：
`0x80104004 = SCE_LIVEAREA_ERROR_XML_FORMAT`（SceShell 解析不了 LiveArea 的 frame XML）。
`port/vita/sce_sys/livearea/contents/template.xml` 里写的是 `<livearea style="a1" version="1.00">`，
属性名不对；按 vitasdk/samples/hello_world 的模板改成：

    <livearea style="a1" format-ver="01.00" content-rev="1">

`port/tools/check_livearea.py` 增加对 template.xml 的检查（必须有 `format-ver="01.00"` 与 `content-rev`）。
Windows 重新构建的 VPK：**77,020,049 字节，SHA-256
`4A01AB0C565B8311461F418C262C724408FD80F69546F64781FB62FD19E50F1C`**（eboot 未变）。

## 第二十六轮：真机的加载、帧率、爆音、缺图与抖动（2026-12-23 23:3x，macOS）

真机反馈：每个页面加载很久、帧数偏低、爆音严重、有贴图缺失和闪烁抽搐。本机没有 PS Vita，下面的原因来自源码、vita2d / VitaSDK 的反汇编、
素材统计和 Vita3K 里的计时；**改动没有在真机上验证过**。这一轮只改移植版自己的渲染、音频和读取方式，不改画面，所以没有新的上游依据。

### 原因和改法

| 现象 | 原因 | 改法 |
| --- | --- | --- |
| 缺图 | vita2d 给每张贴图单独申请一块 256 KB 对齐的显存，演奏页 82 MB 像素要占 107 MB；显存不够时退到带缓存的主内存，又不刷新缓存 | `gpu_heap.c`：剩余显存一次申请，自己切分；满了再用不带缓存的主内存（每块 8 MB）。释放推迟到 GPU 用完以后 |
| 闪烁、抽搐 | vita2d 只有一个 1 MB 顶点池，每帧从头重写，而 GPU 可能还落后 2～3 帧 | 自己的顶点区分三份轮换，用 GXM 通知确认 GPU 读完才重写 |
| 爆音 | 只有一个输出缓冲，`sceAudioOutOutput` 返回时硬件还在播它，就被下一段覆盖；解码和读卡也在音频线程里 | 四个缓冲轮换；解码移到单独的线程，提前约 0.68 s 写进环形缓冲；音频线程只做混音，固定在核心 1，优先级高于那里的其他线程 |
| 加载久 | 上百张 PNG 逐个打开、逐个解码；newlib 默认每次只读 1 KB；演奏页每帧只预读一张 | `pack_pictures.py`：1152 张图合成 `pictures.pak`（505 MB 像素，压到 32.6 MB，无损）；两个线程在遮幕合上时按 `assets/screens.txt` 预读下一页；舞台动画也在线程里读 |
| 启动久 | 每次启动都重新解析全部 TJA | `songs.cache`：大小和修改时间没变的谱面直接用上次的结果 |
| 帧数低 | 每帧约 375 次绘制都重设全部状态；读回不带缓存的顶点；Don 合成对整块区域采样 20 次；线程没有分核 | 跳过重复状态、合并绘制（演奏页 240 次调用合成约 50 次）；裁剪在普通内存里做；Don 合成只画身体范围；Don 蒙皮改用 NEON；游戏独占核心 0 |
| 翻页卡顿 | 新文字在当前帧里生成字形 | 遮幕下的面板文字交给线程；其余每帧最多花 4 ms，超出的整行文字等线程做好再显示（晚几帧，不出现半行字） |

### 诊断日志
`ux0:data/ourtaiko/log.txt`（上一次运行的是 `log_old.txt`）：每两秒一行帧率、各部分耗时、等待 GPU 的时间、绘制次数、显存、音频断流次数；
超过 100 ms 的帧单独记一行，并写明有没有没预读到的图片。

### 验证
- 主机：内置谱面 `build/verify65` `score=1005500 good=131 ok=0 bad=0 rolls=99 max_combo=131`；文件夹曲库 `build/verify66` `score=1000230 good=77 max_combo=77`；
  都是 `Result -> wheel OK`、`practice OK`。与 `verify61`、`verify62` 的截图逐像素相同。主机不经过硬件渲染器和音频引擎，这两部分只有 Vita3K 的结果。
- 新测试：`gpu_heap_test`、`skin_test`（687 张图从包里读出来与 PNG 逐字节相同，ASan 和 TSan 都没有报告）、`scan_test`（曲库缓存与重新解析的结果相同，含改动、增删和截断的缓存文件）。
- 原有测试（ASan）全过：`dan_play_test`、`dan_test` 156、`online_test` 135、`lyrics_test` 130、`wheel_test` 78、`result_seq_test` 38、`branch_test`、`practice_test`、
  `note_kinds_test`、`don_scene_test`、`text_test`、`ui_font_test`、`song_clock_test`。`don_scene_test` 起初失败：舞台改为线程读取后，它的模拟时间跑得比读盘快；改为在加载画面等待。
- Don 的 NEON 版（`don_test` 加 `-DDON_NEON=1` 编译）与 C 版逐帧比较 1146 帧：647 帧有不同，每帧最多 10 个像素，都在图案或轮廓的边缘，来自取舍。
- Vita3K 音频：把交给声卡的 40 秒样本存下来核对。MP3 与 macOS 自带解码器的结果最多差 2.4 级（满幅 32768），没有断点；OGG 在缓冲交界处与别处没有区别。
- Vita3K 流程：普通歌曲、练习（跳小节、暂停、继续）、本地段位、服务器段位（下载、失败、结算、返回）。约 60 帧；音频断流 0、贴图申请失败 0、丢失的绘制 0。
- Vita3K 计时（它的 CPU 约为真机的 3～4.5 倍）：入口第一帧 748 ms → 约 110 ms；选曲第一帧约 240 ms → 55 ms；演奏页每帧 CPU 约 3 ms。
- `check_livearea.py` 通过。VPK：**76,714,220 字节，SHA-256 `33f8ec49a97bee802612c8a5087368b2e9e7389b55f29b612fa068085f4d3b65`**
  （`eboot.bin` `71eff96e968f523634370fef27970cfe39b9c77fa4e897f0a07d14176b6b68f7`）。

### 没有验证
- 真机上的全部四个问题。Vita3K 不模拟显存对齐、缓存一致性和 GPU 落后几帧的情况，所以缺图和闪烁在它上面本来就不出现。
- 日志里的 `late`（声音交晚了的次数）在 Vita3K 里每秒约增加 24，可能是模拟器成批取声音造成的，没有确认；在真机上它应该基本不增加。
- 显存用完后转用主内存的路径在 Vita3K 里走到过（第二块 8 MB），没有出错；真机上的读取速度未知。

### 仍存差异
- 新出现的一页文字较多时，会比动画晚几帧出现。
- 第一次启动（或歌曲有改动时）仍要解析谱面。

## 第二十七轮：设置面板、命名牌、服务器状态文字、账号密码登录（2026-12-24 04:0x，macOS）

真机反馈：第二十六轮之后可以流畅游玩；还缺设置项，入口左下角没有命名牌贴图，选曲页右侧多出「OurTaiko 服务器：离线」，登录希望改成账号密码。

### 原因、上游依据和改法

| 项目 | 上游依据 | 原因 / 改法 |
| --- | --- | --- |
| 命名牌 | `Online/NameplateDownloads.cs` 14–35：贴图不在游戏里，由网站 `/api/v2/nameplate/set` 提供 | 主机没连上网站时就没有牌子。`port/tools/nameplate_fetch.py` 在构建时取一份空白牌的素材（4 个文件，158,435 字节）放进 VPK 的 `data/plate`，第一次启动先用它，连上网站后照旧更新。**随包附带是移植版自己的做法** |
| 服务器状态文字 | `Scenes/SongSelectManager.Search.cs` 72–89、126：`SearchStatus` 只在搜索时有内容 | 移植版没有搜索时也画了；现在只在搜索结果里出现，写明是哪台服务器离线 |
| 账号密码登录 | `Online/OurTaikoAccounts.cs` 313–318：`AccountCenter.LoginAsync` | 登录面板右侧改为用户名、密码、登录三行，用系统键盘输入（密码框不显示原文）。密码只发给账号中心，不保存、不写日志，用完即清。**上游的面板用的是浏览器 / 二维码授权，这里按要求改用它已有的密码接口**（第六十九轮起改为扫码） |
| 设置面板 | `Settings/SettingsCatalog.cs`、`SettingsNavigator.cs`、`SettingsOverlayView.cs`、`SettingsShapes.cs`；文字取自 `Localization/Strings/Settings.csv` 的简体中文 | 新的 `settings_overlay.c`：左侧分类、右侧列表、调整模式、侧边选择页、按键录入，按键和触摸都能用 |
| 演奏选项的默认值 | `Settings/PlayerDefaults.cs`（类注释与 `SceneChanged`） | 选中歌曲或打完返回菜单时恢复默认，自动演奏每次都从关闭开始；重试保留。以前打完歌后 AUTO 标记会留着，这一轮改正 |

### 设置里现在有的

- **按键**：左右咚 / 咔、暂停、重新开始；可添加、移除、恢复默认。
- **演奏**：偏移 A / B、自定义判定范围（良 / 可 / 不可，带示意图；这样打的成绩不计入记录，`DanRun.cs` 62–64）、输入延迟 0–100 ms、触屏鼓的开关、布局和大小。
- **画面**：帧率显示、3D 咚酱、背景图片、歌词。
- **声音**：总音量、BGM、歌曲、太鼓、音效、语音，0–200%。
- **账号**：退出登录、服务器线路、刷新歌曲列表、刷新登录。
- **个性化设置**：默认速度、隐身、反转、随机、音色（21 组和无音）、成绩统计板的难度和范围、偏差显示、判定计数、练习的偏差回顾。已登录的玩家以网站上的设置为准。
- **侧栏**：选择显示哪些分类。

音色由单独的线程解码，由音频线程换上。

### 验证
- 主机：`build/verify67` `score=1005500 good=131 ok=0 bad=0 rolls=99 max_combo=131`；`build/verify68` `score=1000230 good=77 max_combo=77`；都是 `Result -> wheel OK`、`practice OK`。
- 与第二十六轮的画面对比：两版都跳过设置和登录流程、并关掉新的帧率显示之后，130 张截图里 126 张逐像素相同；另外 4 张只差选曲页的 AUTO 标记（上表最后一行）。
- 新测试 `settings_test`（保存与读取、焦点移动、触摸、自定义判定、输入延迟、按键绑定、触屏鼓、选项恢复默认）全过。`online_test` 416 项全过（密码登录用的是本地假服务器）。其余 11 个测试全过（均为 ASan）。
- Vita3K：登录面板、系统键盘弹出、设置各页、带触屏鼓的演奏、暂停，约 60 帧，音频断流 0、贴图申请失败 0。音色从第 5 组换到第 7 组，日志确认两组都读到了。
- 断网（代理指向不存在的地址）时，入口的命名牌能用随包的素材画出来。
- `check_livearea.py` 通过。VPK：**77,264,996 字节，SHA-256 `4af2fa36f70046deb048cfbf00d5b8463e8c3df85e5675f89ad31365dee9af96`**
  （`eboot.bin` `fbef363bbeccc3d5fc099389aff7aca73eaaeb021801a68a6c63a792fcf43110`）。

### 没有验证
- **用真实账号密码登录**（第六十九轮起改为扫码）；在键盘里输入文字也没有在 Vita3K 里试过。
- 真机为什么没连上 net.ourtaiko.org：原因未知。现在连接失败会写进 `ux0:data/ourtaiko/log.txt`。
- 触屏鼓的多指同时敲击、各音量档位和各音色的听感。

### 仍存差异
- 没有做的设置：界面语言（第二十九轮已做）、日志等级与输入日志、皮肤包、帧率 / 窗口 / 垂直同步、背景影片、轨道不透明度、自动偏移、响度均衡、输出设备与后端、2P。菜单里的确认、返回和方向键不能改。
- 移植版自己的按键：START 暂停、SELECT 切换自动演奏（后来只剩选曲里有效，演奏中不再切换）；把它们绑定到别的操作后以绑定为准。

## 第二十八轮：标题页、按键指示、触屏鼓、操作类型、LiveArea（2026-12-24，Linux）

### 做了什么

| 项目 | 上游依据 | 改法 |
| --- | --- | --- |
| 标题页 | `PresentedScene.cs`、`Presented.unity`、`Branding/Contributors.json` | `title.c`：三页按原时间线播放、不可跳过，底部是进度。期间在线程里读曲库、连服务器、准备入口的图片、文字和 3D Don。**移植版自己的做法**：第一帧与启动海报逐像素相同，再用 500 ms 淡出到黑；服务器最多等到 15 秒，之后的列表在选曲时继续加载 |
| 按键指示 | 替换上游的 `ControlGuide`、`CourseGuideView` | `hints.c`：入口、选曲、难度、选项底部的提示条和结算的提示，图标由 `hint_icons.py` 画 |
| L / R 跳选 | `SongSelectManager.Ka`、`SkipBoards` | 按一下跳 7 块（曲牌少于 15 块时少一些），按住也只跳一次 |
| 摇杆 | 无 | 演奏时每推一次算一击；菜单里两个摇杆都同方向键（`stick.c` 的 `menu_buttons`）。换画面前就按着的方向要松开再按 |
| 触屏鼓 | 上游的触摸鼓及其布局测试 | 默认显示；`touch_vita.c` 每 4 ms 看一次触摸屏，同一帧里的短促点击也算 |
| 操作类型 | 官方 PS Vita 版太鼓的 A–F | `keyscheme.c` 和设置里的「操作类型」页，带示意图。默认是移植版自己的类型 G：按键同 B，摇杆同 D。自己改过的一套另存在 `own_*`，换类型后可以换回 |
| 结算的触摸 | `ResultPointerControl` | 没有「返回选曲」按钮，单击任意处继续，左右滑动翻页。停留超过半秒、拖动、第二根手指、演奏时就按着的手指都不算单击；评分弹窗打开后 450 ms 内不接受回答 |
| 图标与 LiveArea | 上游的 `AppIcon.png` | `make_livearea.py`：标志按视觉重心居中；LiveArea、启动门、启动海报按瑞士国际主义风格重画 |
| 入口的烟花 | `EntryBackground`：四朵 Twinkle 在 Glow0、Glow1 之下，其中两朵中心靠近屏幕上沿 | 两张 glow 是**不透明**的街景截图，会把伸进去的烟花切掉一块；**移植版自己的做法**：烟花最后画。靠上沿的两朵移到 (1280, 156)、(560, 156) 并缩小，整朵都在画面里 |
| 入口的提示条 | `ControlGuide` | 加入前「○ 开始游戏!」已经写在横条里，底部不再重复；加入后提示条随列表出现 |
| 暂停菜单的提示 | `PauseMenuView.ShowHints` 的红蓝圆圈 | 换成方向键与摇杆、○、START；调整数值时方向键变为左右 |
| Linux | 无 | `build.sh`、`preview.sh`、`test.sh`、`run-vita3k.sh` 在 Linux 与 macOS 上通用 |

### 验证
- `test.sh`：23 项全过；`curtain`、`digits`、`don`、`skin`、`webp` 五个是由别的脚本调用的工具，不在其中。`online_test` 从前偶发失败，是测试与后台线程抢跑，已修：1000 次 0 失败。
- `preview.sh`：`score=1005500 good=131 rolls=99 max_combo=131`，`Result -> wheel OK`、`practice OK`、`title -> Entry OK`。
- Vita3K：`bench_title.txt`、`bench_play.txt`、`bench_input.txt` 走完标题页、入口、选曲（L / R、摇杆）、演奏（触屏鼓、摇杆、触摸暂停）、结算（滑动、单击）。贴图申请失败 0、丢失的绘制 0。模拟器的帧率不代表真机。

### 没有验证
- **真机**：全部改动都没有上过真机。触屏鼓的手感与多指、摇杆的力度门槛、标题页的停顿、LiveArea 的样子，都要在主机上看。
- 联网成功时的标题页：Vita3K 所在的机器连不上服务器，只测了失败和超时。
- 标准频率（333/222/111/111）下的帧率。现在仍固定在 444/222/222/166。

## 第二十九轮：多语言、回放来源、操作类型示意图（2026-12-24，Linux）

### 做了什么

| 项目 | 上游依据 | 改法 |
| --- | --- | --- |
| 界面语言 | `L10n`、`GeneralSettings.Language`、`Localization/Strings/*.csv` | `lang.c`：以源码里的中文为键查表。上游有的文字用上游的译文，其余自己翻译。`port/app/i18n/README.md` 写了怎么加、怎么改 |
| 语言设置 | `SettingsCatalog` 的 `general.language` | 在「画面」页第一行（移植版没有「通用」页）。没有选过时跟随主机，选中后立即生效 |
| 歌名与分类 | `OnlineTitle.In`、`SongDisplay`、`LocalSongScanner.ReadBoxDef` | 各语言的名字一起保存，换语言时原地改名，不重新下载，选曲位置不变。`songs.cache` 换了格式，更新后第一次启动会重新扫描一次 |
| 段位、称号 | `DanCourse.Title(language)`、`NameplateAsync(userId, language)` | 跟随语言。段位结果的祝贺图上游固定用日文那张，照旧 |
| 联网文字 | 无 | 线程里只记状态，显示时才翻译 |
| 回放来源 | 无 | 见 `docs/REPLAY_CLIENT.md`。服务器没有声明支持时，回放与原来完全一样 |
| 操作类型示意图 | 无 | `pad_diagram.py` 按 PCH-1000 重画，按键之间、按键与边缘和屏幕之间留出空隙；不画厂商标志 |

### 与上游不同
- 上游的英文界面用另一套英文字体；移植版用现有字体里的拉丁字母。
- 演奏选项的 Skip Performance 太长，英文写作 Skip。

### 验证
- `test.sh`：24 项测试与 `strings.py`（465 条文字，0 条有问题）全过。`online_test` 在满负载下并行跑 560 次，0 失败；改到的测试用 AddressSanitizer 和 ThreadSanitizer 各跑过一遍。
- `preview.sh` 在三种语言下基线相同：`score=1005500 good=131 rolls=99 max_combo=131`。英文与日文的主要画面逐张看过。
- Vita3K：原有三个脚本与新的 `bench_lang.txt` 都走完，贴图申请失败 0、丢失的绘制 0。用英语主机（`--lang 1`）启动即为英文；在设置里依次换成三种语言，再以日文进入选曲。
- `check_livearea.py` 通过。VPK：**75,657,603 字节，SHA-256 `db12abfe9cda2e7c67d2186ad43fe9eddf53dfa0038f7120852f2dc0ccf3ffec`**。

### 没有验证
- 全部改动都没有上过真机。
- 服务端还不认识 `client`，只用本地假服务器测过。
- 自己翻译的英文和日文没有请母语者看过。

## 第三十轮：选曲试听

停在一首歌上约半秒后，菜单音乐让位给这首歌的试听；移开后菜单音乐回来。

**查到的原因**（都会让试听不响，哪一个是真机上的主因没有确认）：

- **叫不醒**：联网的几个线程等同一个条件变量，广播偶尔会丢（模拟器里三个线程等时 400 次丢 7–12 次，一个线程等时 0 次）。丢了以后线程一直睡着，停多久都没有试听。现在每个线程等自己的，并且每半秒自己看一眼。`skin.c` 的两个解码线程有同样的写法，一并改了；规则写在 `threads_vita.h`。
- **排队**：试听和成绩上传、最好成绩、曲库解析、GitHub 星数共用一个线程，GitHub 连不上时一等就是 10 秒。现在试听和封面有自己的线程 `song_main`。
- **反复断线**：焦点一移开就断开连接，下一首要重新握手。现在快收完的（剩 384 KB 以内）最多再等一会儿（试听 1.5 秒、封面 0.4 秒），连接接着用。
- **不重试、不记录**：失败一次就没有了。现在重试一次，结果写进 `log.txt`。

**占用**：

- 听过的试听在存储卡上留 32 段（每段约 180 KB），再选不联网。
- 歌曲已经下载过时直接播卡里的整首音频，从 `DEMOSTART` 起，不联网，离线也能听。**与上游不同**：上游只用服务器的片段。
- 试听播放时菜单音乐不解码，同一时间只解一路。Vorbis 转 16 位改用 NEON，解码耗时少约 20%（模拟器）。
- 证书库全局只解析一次，第一次握手从约 4.3 秒降到约 2 秒（模拟器）。
- 游戏线程不读盘、不联网，只查一张 32 项的表。

**验证**：`online_test`（普通、AddressSanitizer、ThreadSanitizer）；Vita3K 连真实服务器翻歌（`port/tools/bench_preview.txt`），两次共 38 次停留都被接到；本地 ogg（44.1/48 kHz、单声道）与 mp3 从录音里确认响的是试听。

**没有验证**：真机的耗时、帧率、能否连上服务器。模拟器的速度不代表真机。慢网络下约 180 KB 的片段仍要等几秒。内置的示范曲没有音频文件，没有试听。

## 第三十一轮：里谱面切换

- **按一次就切换**：光标在魔王列时按一次右键（或 R、摇杆向右）即切换。**与上游不同**：上游要按十次（`DifficultyCursor.Right`）。
  从困难移到魔王的那一下不算；按住只切换一次；卡面换过来之前（450 ms）再按不算，免得手快又切回去。触屏按钮同此。
- **掉帧的原因**：每个方向的 90 帧动画是一张 2044×1316 的图，解码后约 10 MB，不在预读之列，第一次显示时由主线程当场解码。
  模拟器里那一帧用 244 ms（切到里）和 251 ms（切回表），真机更久。
- **改法**：`select_bake.py` 把它切成每张 6 格的小图（约 650 KB，画面逐像素不变），每个方向 15 张。选难度时先备好两个方向各 2 张，
  播放时提前读后面 2 张，放完的即释放（`run_ura_flip`）。某张来晚了就让动画等一下，不让游戏停下。
  同时占用的贴图从最多约 21 MB 降到约 4 MB。
- **验证**：`select_test` 的 `flipping`；Vita3K 跑 `port/tools/bench_ura.txt`，来回三次，主线程解码 0 次，最慢的一帧 18–25 ms（模拟器抢占 CPU 时），原来 256 ms。
- **没有验证**：真机。

## 第三十二轮：默认频率（2026-12-24，macOS）

启动时不再超到 444/222/222/166（ARM/总线/GPU/XBAR），改为 **333/222/111/111**。ARM 333 与 GPU 111 查到了资料；总线 222 与 XBAR 111 沿用本仓库
`TODO_CURRENT.md` 的写法，没有查到可靠出处。

**目标怎么定**：手上没有真机，Vita3K 也不模拟真机的 CPU、GPU 速度。已知的只有「旧代码在最高频率下约 59.9 帧」。
所以要让默认频率一样稳，每帧的 GPU 像素量要降到原来的约 50%，主线程的 CPU 时间要降到约 75%。

### 改法

| 项目 | 改法 |
| --- | --- |
| 看不见的像素 | `gfx_cover.c`：按 8×8 像素把图片分成透明、半透明、不透明三类，合并成最多 8 个半透明和 16 个不透明的矩形。透明部分不画；不透明部分关掉混合、带深度先画，被挡住的由 GPU 自己略过。结果等于原来从后往前画 |
| 图集 | 每个部件第一次显示时才划分，每帧限量（`gfx_cover_frame`），没轮到的先整块画。不限量时 GOGO 开始的那一帧要多 6 ms（模拟器） |
| 绘制提交 | 改为带索引的四边形，一帧的顶点数据 369 → 290 KB |
| 咚酱 | `don_poses.c`：姿势由另一个线程提前约 40 帧做好，循环动作做过就留着。主线程原来每帧都要蒙皮，现在几乎不用 |
| 曲终动画 | `ending_ahead`：最后一个音符过后开始在解码线程上提前 0.6 秒读图，有临时读图的帧从 76 帧降到 2 帧，都在结算画面 |
| 文字 | 主线程做字的每帧上限以前只在一段文字开头检查，现在 8 个字以上的逐字检查 |

### 每帧 GPU 要画的像素（整屏的倍数，电脑上统计，含最后拷到屏幕的 1 屏，不含咚酱）

| 画面 | 原来 | 现在 | 比例 |
| --- | --- | --- | --- |
| 演奏 | 5.8 | 3.3 | 57% |
| 演奏，GOGO 结束后的曲终动画 | 6.3 | 4.1 | 64% |
| 载入 | 5.7 | 2.8 | 49% |
| 幕布拉开 | 5.7 | 2.3 | 40% |
| 选曲 | 3.1 | 2.4 | 76% |
| 选曲滚动 | 4.1 | 3.0 | 72% |
| 入口 | 3.4 | 2.5 | 72% |
| 结算 | 4.9 | 2.6 | 53% |
| 结算换页 | 5.7 | 4.1 | 71% |
| 暂停 | 6.6 | 3.7 | 56% |
| 登录 | 5.6 | 4.6 | 82% |
| 设置面板 | 6.3 | 4.9 | 77% |

咚酱自己的画面另外省了一些（清除范围从整张缩到用到的部分）。现在最重的是设置、登录和结算换页，约 4–5 屏，**没有达到 50%**；选曲和入口的比例虽高，本来就轻。

### 主线程 CPU（Vita3K，新旧两份同时跑同一段操作，微秒，只看比例）

| 画面 | 原来 | 现在 | 比例 |
| --- | --- | --- | --- |
| 演奏（含一次暂停和曲终动画） | 2206 | 1533 | 69% |
| 选曲 | 1761 | 793 | 45% |
| 结算 | 1507 | 742 | 49% |
| 入口 | 1191 | 882 | 74% |
| 载入 | 1157 | 702 | 61% |
| 标题页 | 336 | 425 | 126%（本来就很轻） |

### 日志

- 每个画面离开时、以及每 30 秒写一行 `screen N left after …`：总帧数、迟到的帧（超过 25 ms）、幕后迟到的帧，CPU 与 GPU 的平均和最大值，最慢一帧的组成。
- GPU 用时是真的计时：线程盯着 GXM 的通知。最后拷到屏幕那一步要等刷新，没有算在内。
- 画面编号：0 入口、1 选曲、2 演奏、3 结算、4 载入、5–7 段位、8 标题页。

### 与原来不同的地方

- 素材里有许多 alpha 254 的像素（工具把 255 舍成了 254），现在当作不透明。120 张截图里 36 张完全相同，其余最多差 13/255 级，差 2 级以上的最多 1,681 个像素（全屏 522,240）。
- 没有预料到的咚酱动作可能晚一帧（1/60 秒）出现。
- 超过 8 个字的新文字，本帧时间用完时会晚一两帧整段出现。
- 咚酱的姿势占用 10 MB 用户内存（不是贴图内存，也不是 newlib 堆）；申请不到时减半，最少 10 个姿势。

### 验证

- `test.sh`：27 项通过，新增 `gfx_cover_test`、`don_poses_test`；后者普通、AddressSanitizer、ThreadSanitizer 各重复 12 次，0 失败。
- 两条回归基线与原来的代码相同：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；只放 `2 Calibration.tja` 的文件夹曲库 `score=1000230 good=77 max_combo=77`。
- 咚酱 1,146 个姿势的顶点数据与原来的代码逐字节相同（普通 C 与 NEON 各一遍）。
- Vita3K：标题页、登录、设置、入口、选曲、演奏、暂停、结算两页，新旧画面并排看过；贴图申请失败 0，丢失的绘制 0。VPK：75,900,547 字节，SHA-256 `811282bfe92d736b30c45dda56b33dd58f9f8d77a1679582974182b903c02920`。演奏中看得到的长帧（主线程超过 8 ms）从 1–2 帧降到 0。

### 没有验证

- 启动频率：Vita3K 不管设成多少都报 444/222/222/166。真机日志的第一行应当是 `clocks 333/222/111/111`。
- **真机上能否稳定 60 帧。** 上面的比例是估算的依据，不是结果。请带回 `ux0:data/ourtaiko/log.txt`，看 `screen` 开头的行。
- 如果还不够，下一步可以省掉整屏拷贝（约 1 屏，每个画面都省），需要真机确认颜色；再下一步才是压缩贴图，画质会受影响，先问用户。

### 真机卡死与修复（2026-12-25）

真机跑 `fbf94c1`：日志第一行是 `clocks 333/222/111/111`；标题页和入口 7.9–23.9 秒为 59.5–60.5 帧，标题页 GPU 平均 2.95 ms。约 24 秒离开入口时黑屏卡死，核心 1、2 各占 100%，网络线程还在写日志。

**原因**：VitaSDK 的锁和条件变量第一次使用时才用内核信号量建出来（锁 1 个，条件变量 5 个）。OpenSSL 读 136 张证书要占约 3,400 个，真机给不了那么多（日志里的 `SSL … malloc failure`）。这时条件变量建不出来，`pthread_cond_wait` 立刻返回错误**而不放开锁**（反汇编 `libpthread.a` 确认），在循环里等的线程就拿着锁空转。图片线程（`pictures.cpp`，原来就有）和咚酱姿势线程（`don_poses.c`，这一轮新加）都会这样，主线程随后永远等不到锁。

**重现**：Vita3K 不限制信号量，用链接器的 `--wrap` 让 `sceKernelCreateSema` 从第 900 个起一直失败。两个线程空转，主线程卡在离开画面时的 `pictures_free`，与真机一致。0.53 原来的代码在同样条件下也卡在这里，只是空转的线程少一个；真机上它没有卡，推测是条件变量赶在用完之前建好了。

**改法**（`threads_vita.h`）：
- `sync_make`：游戏和线程共用的锁与条件变量在网络启动前建好（字形、图片预读、封面、咚酱、联网）。
- `sync_wait`：等待出错时放开锁，4 ms 后再看，不再空转，也不会一直占着锁。

**验证**：同样的限制下从标题页走到演奏结束，没有失败的等待；限制到只剩 25 个、连字形线程的条件变量都建不出来时也能走完。新增 `sync_test`，修复前的代码在里面会卡死。`test.sh` 28 项通过，两条回归基线不变，Vita3K 不加限制走到结算。VPK：75,900,490 字节，SHA-256 `40789fdf71d70300767ef32f6db60c7a899e9f8ee372fe1082707fdcddc23fa2`。

**没有解决**：信号量用完本身。登录和在线曲库在真机上仍会失败，那是另一处修复（OpenSSL 的锁不用内核信号量），不在这个分支里。标题页在真机上有几帧很长（最长 613 ms，5.6 秒处），原因未查明。

## 第三十三轮：60 帧下的跳帧与长帧（2026-12-25，macOS）

真机跑 `3e16740` 的日志（`docs/reports/pr3-3e16740-vita-log.md`）：帧数大多是 60，手感仍有跳帧和卡顿。日志能看出三类原因：

1. **慢帧之后画面走得不均匀**：一帧慢了以后，后面 2–3 帧在几毫秒内连着做完，每帧画的时刻与它真正显示的时刻对不上。帧数照样是 60。
2. **看得见的长帧**：标题页最长 490 ms，载入 100–160 ms，选曲 36–46 ms，入口最长 87 ms；幕后 150–350 ms。
3. **入口打开设置或登录时只有 52–56 帧**：GPU 画不完。

另外，演奏和结算里有几次 83–99 ms 的停顿，CPU 只用了 9–15 ms。咚酱的 CPU 用时在约 134–194 秒之间从约 435 µs 降到约 326 µs，比例 1.33，正好是 444/333。
推测当时有超频插件或系统改了频率，**没有证实**；新日志会写出频率。

### 改法

| 项目 | 改法 |
| --- | --- |
| 帧的时刻 | `pace.c`、`frames_vita.c`：每帧按它将要显示的那次刷新来画。按键、漏打、连打、分歧按真实时刻判定，不受影响 |
| 主线程不读卡 | 图片、字体、谱面、歌词、背景、舞台由后台线程读取、解码并做成贴图（`song_ahead.c`、`skin.c`、`stage.c`、`text.c`）；主线程补做的拷贝每帧最多约 2 MB |
| 幕布 | 等画面的图和字都到齐再拉开，最多等 1.5 秒 |
| 保存设置 | 由后台线程写卡，连续改动只写最后一次 |
| GPU | 直接画进显示缓冲，省掉整屏拷贝；失败时退回原来的拷贝。设置、登录、搜索的半透明层合并；咚酱描边只在需要的地方算 |
| 触屏鼓 | AUTO 时不显示也不响应；演奏中 SELECT 不再切换 AUTO。选歌时的 AUTO 选项、练习模式暂停菜单里的 AUTO 不变 |

### GPU 用时（由真机日志和像素量推算，**不是实测**，毫秒）

| 画面 | 原来 | 现在 |
| --- | --- | --- |
| 登录 | 13.4 | 5.2 |
| 搜索 | 17 | 7.6 |
| 设置 | 19 | 11.5 |
| 演奏 | 12.7 | 9.3 |
| 演奏，触屏鼓 150% | 13.6 | 10.3 |
| 曲终动画 | 15.3 | 11.6 |
| 结算换页 | 15.4 | 11.5 |
| 结算淡入、过关切换 | 约 17 | 约 14，时间很短 |

### 主线程读卡（Vita3K，同一段操作，KB）

标题页 3068 → 0，选曲 128 → 0，载入 80 → 0，结算 64 → 0；幕后入口 304 → 0，选曲 448 → 0，演奏 364 → 0，结算 400 → 0。模拟器里的毫秒数受电脑负载影响很大，不作依据。

### 日志新增

- `on the display`：每个画面里有几次刷新重复了上一张图、画的时刻与显示的时刻差了几次、从按键到画面隔几次刷新。
- `held up`：某一帧停住时，各步骤和显示线程各用了多少，以及当时的频率；`other clocks`：频率变了。
- `a long frame`：看得见的超过 30 ms、幕后超过 100 ms，写明时间花在读卡、解码、贴图、文字还是等待上。
- `graphics:` 一行的 `straight to the display 1`：直接画进显示缓冲成功；0 是退回了拷贝。

### 验证

- `test.sh`：32 项通过，5 项照旧跳过；新增 `pace_test`、`press_time_test`、`loads_test`、`crypto_locks_test`。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- Vita3K：标题页、登录、设置、入口、选曲、两首歌的演奏、结算、返回选曲，段位的选择、载入、第一首和结算；贴图申请失败 0，没有崩溃。
- VPK（含下面的登录修复）：75,918,787 字节，SHA-256 `2d80fb4f080f37b1ee666f12c945d3a7d81772976a6f93ea3ffef44df57abed6`。
- Vita3K 里文字偶尔缺几个字：每帧把字的贴图原样重写一遍就完整，说明内存里的内容是对的，是模拟器的贴图缓存。真机上应当看不到。

### 没有验证

- **真机上的一切**：手感、GPU 实际用时、直接画进显示缓冲后的颜色和上下边缘两行、载入时间。
- 内存：贴图最多用到 113,664 KB，模拟器里最少剩 25,600 KB（原来 32 MB）；真机预计更少，看日志的 `free KB`。
- 段位模式在模拟器里只走到第一首失败后的结算，换曲只有单元测试。
- 模拟器里新版约十几次运行中有 4 次约 1 秒的停顿（981–1003 ms），位置随机，都在等模拟器的 GPU；旧版 7 次短流程里没有见到。Vita3K 源码里同步对象的等待没有超时，真互相等就不会自己恢复，所以推测是 macOS 图形层取下一张画面的 1 秒上限，**没有证实**。真机日志里看 `held up`。
- 保存成绩仍由主线程写卡，在幕后。

## 第三十四轮：在线登录（2026-12-25，macOS）

真机日志里 17 次联网全部失败，都是 `SSL … malloc failure (curl 27)`。

**原因**：OpenSSL 的每把锁是 VitaSDK 的 `pthread_rwlock_t`，要占 7 个内核信号量；136 张证书各有几把锁。一个进程约 2,048 个内核对象，读证书时就用完了，之后每次连接都建不出锁。OpenSSL 建不出锁时报的也是 `malloc failure`，与内存无关。

**改法**：
- `crypto_locks.c`：用链接器的 `--wrap` 换掉 OpenSSL 的锁，新的锁只是两个原子数，不占内核对象；等锁的线程睡眠，不空转。
- `net.cpp`：证书没有读全时不留着用，下次重读；失败时日志写出还能建多少信号量、堆用了多少。
- `online.cpp`：开机时没连上服务器，选好账号或游客后立刻再取曲库，不必等下一次重试。

**验证**（Vita3K，内核对象限制在 2,032 个，与真机相当）：

| | 不含修复 | 含修复 |
| --- | --- | --- |
| 内核对象最多 | 2,032，已满 | 141 |
| 在线曲库 | 没有，请求全部失败 | 877 + 2,996 首 |
| 在线歌曲 | 没有 | 试听、下载、开始演奏正常 |
| 登录服务器 | 没有单独测 | 空的登录请求得到 HTTP 400，说明安全连接已建立 |

**没有验证**：真机；用真实账号密码登录成功（第六十九轮起改为扫码）。

## 第三十五轮：咚酱动画与剩余长帧（2026-12-25，macOS）

依据：真机报告 `docs/reports/pr3-ee209d1-vita-test.md`（0.53，333/222/111/111）。

### 3D 咚酱，GOGO TIME 开头

**与上游对照**：动作切换、拍同步、表情切换与上游一致，没有改。

| 内容 | 上游 | 移植版 |
| --- | --- | --- |
| 进入 GOGO：先 `Sabi` 再 `SabiStart`；退出：回静止动作，再接 `Miss`／`Miss6` | `Chara/DonLaneDriver.cs:204` `Update` | `don3d.c` `set_gogo` |
| 循环动作的帧由拍数决定；一次性动作 1 拍走完，然后回到原来的循环 | `Chara/Chara3D.cs:592` `Update` | `don3d.c` `update` |
| 切换动作时从第 0 帧开始，记住要回去的循环 | `Chara/Chara3D.cs:514` `SetAnim` | `don3d.c` `set_anim` |

**原因**：提前做姿势的线程猜错了帧。它按「每次刷新前进 1 帧」预做，而 `SabiStart` 的 55 帧要在 1 拍内走完，BPM 150 时每次刷新走 2.25 帧，BPM 300 时走 4.5 帧。于是做好的多半用不上，要用的没做好，画面停一帧再跳过去。GOGO 何时开始谱面里写着，原来也没有利用。

**改法**：
- 动作状态放进一个结构体；预测时复制一份，用**同一段动作代码**向前跑 40 次刷新，步长、动作结束、回到循环都与实际相同。
- 谱面里下一次 GOGO 开始或结束的时刻交给预测（`branch_gogo_changes_in`），切换前就开始做。
- 随时可能出现的动作（Miss、连击、满魂、过关、气球等）各备好前两帧，颜色也按那时的来。
- 仍没有猜中的当帧就做，不再停在旧姿势上。

**主机模型**（线程每次刷新只做得完 1 个姿势；GOGO 开始后 2 拍内没有现成姿势的刷新数）：

| BPM | 原来 | 现在 |
| --- | --- | --- |
| 100 | 15 / 72 | 0 / 72 |
| 150 | 30 / 48 | 0 / 48 |
| 200 | 30 / 36 | 0 / 36 |
| 300 | 22 / 24 | 0 / 24 |

同一段输入下，新旧两版每次刷新选中的动作、帧、表情、颜色逐一相同（3,602 次）。

**上游本来就有的跳变，照原样保留**：`SabiStart` 结束时先显示一帧 `Sabi` 第 0 帧，再跳到当前拍所在的帧；`Sabi` 循环内每 2 拍也有一次较大的动作。

### 长帧

| 真机现象 | 原因 | 改法 |
| --- | --- | --- |
| 选曲、载入时 130–195 ms，长曲末段 148 ms，都在 render | 演奏中临时申请 8 MB 主内存给贴图。日志里的 `fence 1` 是 1 微秒，不是在等 GPU。**由贴图块数的变化推断，真机上没有直接量到** | 启动时一次申请 32 MB 并一直留着；帧间不再申请 |
| 选曲幕布后 update 505 ms | 把最好成绩填进约 3,900 首歌，每个难度都拼一次字符串再查找，约 15,000 次。**同样是推断** | 先用一张位表排除没打过的歌。主机上 5 条成绩时 0.694 → 0.027 ms，300 条时 0.667 → 0.088 ms，结果相同 |
| 进入结算 93–94 ms | 没有确认。写成绩文件和待上传的成绩原来都在主线程 | 两者改由后台线程写；读成绩之前、退出之前先写完 |

启动时留出整块内存之后又发现一处：后台线程给主线程留的 5 MB 只算总量，实际是碎的，放不下一张 4 MB 的图，4 次运行里有 3 次又多申请一块。现在必须留出连续的 5 MB，之后 6 次都没有再申请。

**内存**：贴图上限仍是 113,664 KB，没有降低；模拟器里剩余 25,600 KB，与原来的最低值相同。区别是从启动起就是这个数，不再起伏。试过 256 色调色板，几乎没有图能无损转换，没有采用。

### 日志新增

- `textures: … KB of the main memory took … ms`：启动时应有一行；末尾带 `between frames` 就是又在帧间申请了，前一行写着要多大。
- `screen N: A of the Don's poses made in their own frame, B before`：A 应当远小于 B。
- `a long frame` 多一类 `songs and scores`，停歌也会归类。

### 验证

- `test.sh`：34 项通过，5 项照旧跳过；新增 `don_ahead_test`、`scores_test`。改到的几项另用 AddressSanitizer、ThreadSanitizer 跑过。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- Vita3K，从标题页到演奏、结算、返回选曲：演奏 2,435 帧，0 帧迟到；2,418 个姿势有 5 个是当帧做的；贴图申请失败 0。段位走到第一首开始演奏。
- VPK：75,921,211 字节，SHA-256 `b2866048ea270327c0d86fbc87fe6467e5de2d7e99bd0093d168cf01e9ab01ad`。

### 没有验证

- **真机上的一切**：GOGO 开头的观感、长帧是否消失、启动时申请 32 MB 要多久。
- 模拟器的时钟是 444/222，申请内存几乎不花时间，所以上表的毫秒数不能在模拟器里复现。
- 载入幕布合上后有一次约 100 ms 的 update，新旧两版都有，原因没有查明；那时画面是静止的，真机报告里没有提到。
- 段位的成绩上传仍由主线程写卡，在幕后。

## 第三十六轮：触屏鼓的延迟（2026-12-25，macOS）

### 每一段花多少时间

手指碰到屏幕之后，按代码里的周期算出来的时间（平均 / 最坏，毫秒）：

| 环节 | 原来 | 现在 |
| --- | --- | --- |
| 触摸屏自己每秒采样 60 次 | 8.3 / 16.7 | 同左，硬件决定 |
| 触摸线程去看一眼（4 ms 一次 → 2 ms 一次） | 2 / 4 | 1 / 2 |
| 等下一帧开始 | 8.3 / 16.7 | 声音不再等 |
| 声音排队：等下一次混音，再等前一个缓冲放完（512 → 256 个样本） | 16 / 21.3 | 8 / 10.7 |
| **到鼓声响起，合计** | **34.7 / 58.7** | **17.3 / 29.4** |
| 到鼓面亮起，合计：前三项之后画面还要约 2.9 次刷新（48 ms，真机日志） | 约 67 | 约 66，**没有改善** |

判定也有问题：原来按「这一帧的时刻」判，比手指被看到的时刻平均晚 8 ms，最多晚一帧，而且每次不同。

### 与上游对照

| 内容 | 上游 | 移植版 |
| --- | --- | --- |
| 触摸带着自己的时刻 | `Input/InputManager.cs:344` `PollPads`（`touch.startTime`） | `touch_vita.c` 记下时刻，`TouchSample.age_ms` |
| 按下的时刻换算成谱面时刻，夹在上一帧与这一帧之间；卡顿后按这一帧算 | `Core/PressTimeMap.cs` `Frame`、`At` | `game.c` `press_age_ms`、`advanced_ms` |
| 先判这次敲击，再让这一帧的时间越过音符 | `Play/PlayerLane.cs:222` `Advance` | `game.c`：按敲击时刻推进、判定，再推进到帧时刻 |
| 输入延迟设置从按下时刻起算 | `Play/PlayerLane.cs:332` `HitFirstDrumPress` | `drum_presses` |
| 鼓声与判定在同一帧响 | `Play/PlayerLane.cs:439` `Hit` | **有意不同**：触屏鼓的声音在看到手指时就响，不等帧 |

最后一项与上游不同，因为上游默认 120 帧，等一帧的代价只有这里的一半。声音种类由同一个函数（`settings_drum_pad_zone`）决定；一帧只提前响第一下，与「一帧只判第一下」一致。下列情况照旧由那一帧来响：设了输入延迟、AUTO、暂停、没选鼓声、音色还没读完。

实体按键仍按帧时刻判定，也仍在帧内发声；缓冲减半对它同样有效。

### 验证

- `touch_test`：两种布局、三种大小、七个位置，提前响的与那一帧会响的逐一相同；响过的不再响第二次；暂停、AUTO、输入延迟、无鼓声时不提前响。
- `press_time_test`：早 3 ms 敲、晚 6 ms 才被看到，判为早 3 ms；窗口内敲下、窗口外才被看到，仍算打中；不早于上一帧；卡顿后按这一帧算。各在三种时钟偏差、三种判定偏移与速度下跑过。
- `test.sh`：34 项通过，5 项照旧跳过。触屏、按键时刻、分歧三项另用 AddressSanitizer 跑过。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- Vita3K，测试台新增 `finger` 指令，让假手指走真正的触摸线程，每 173 ms 一次：140 次敲击，看到后平均 8.1 ms（最多 18.1 ms）才轮到判定它的那一帧；鼓声在看到后平均 8.1 ms（最多 15.2 ms）开始。音乐缺数据 0 次，演奏 2,290 帧迟到 1 帧。
- VPK：75,922,622 字节，SHA-256 `70271f506c6ed425c4b51e858c6ec69507650742e3761176cd92406a6064c93b`。

### 日志新增

- 演奏结束或暂停时一行：`touch drum: N strikes seen … us before their frame took them …; the sound began … us after they were seen …`。前一个数是省下的等待，后一个数是鼓声真正的排队时间。

### 没有验证

- **真机上的一切**。表里的毫秒是按周期算的；触摸屏内部、扬声器和蓝牙耳机的延迟量不到，蓝牙耳机通常会多出一百多毫秒。
- 缓冲减半后，音频线程每 5.3 ms 必须交一次。真机日志里 `sound: starved 0 late 0` 应当仍是 0；`late` 不停增加或听到爆音，就要改回 512。模拟器里 `late` 新旧两版都会增加（平均每 4 个缓冲一次），那是模拟器的节拍，不能用来判断。
- 画面的约 48 ms 没有动：减少排队的帧会让偶尔的慢帧直接变成掉帧，与上一轮的目标冲突。
- 以前按触屏鼓的手感调过「判定偏移」的，这版应当重新调，因为判定时刻平均早了约 8 ms。

## 第三十七轮：歌单（2026-12-25，macOS）

### 上游有什么

歌单只来自服务器：账号自己的（`owned`）、收藏的（`favourite`），以及服务器给所有人的（`system`）。它们作为文件夹排在分类后面（`Online/OnlineManager.cs:851-862`）。上游没有在游戏里新建或编辑歌单的界面，所以这里也没有加。

移植版原来就有这些文件夹（登录后先列账号的，再列服务器的）。缺的是歌单自己的封面。

### 改动

| 内容 | 上游 | 移植版 |
| --- | --- | --- |
| 封面的路径、大小、SHA-256，WebP，最大 8 MiB | `Online/OnlineModels.cs:46-85` | `online.cpp` `listing_of`、`checked_resource` |
| 下载后校验，按哈希缓存；坏了就一直不显示 | `Online/OnlineManager.cs:876-904` `LoadCover` | `online.cpp` `folder_cover`、`online_folder_cover` |
| 最长边 512 | `Online/OnlineManager.cs:873` `CoverSide` | `game.c` `folder_cover` |
| 只在展开的板子上，四边各缩进 12，等比铺满后裁掉多余的 | `Scenes/SongSelectScene.Drawing.cs:263-280` `DrawFolderCover` | `game.c` `draw_folder_cover` |
| 层次：底图 → 封面 → 正在淡出的合拢样子 → 角色 → 标题；形状是底图的圆角 | `Generated/FolderBoard.prefab` | 同上，圆角按 `folder_graphic` 的透明边逐行取值 |

与上游不同：上游收到歌单就下载全部封面；这里走到文件夹附近才取，由近到远，一次一张。封面字段不合格时只当没有封面，歌单照常显示。

### 验证

- `online_test`：封面只下载一次、从选中的线路取、哈希对上才显示；路径里有 `..` 的不取；没有封面的文件夹不问服务器。AddressSanitizer、ThreadSanitizer 通过。
- 主机截图（测试图片）：圆角、裁切、开合过程中的层次。
- Vita3K：联网后翻过服务器的文件夹，没有崩溃。

### 没有验证

- **真实的封面**。公开目录里的 6 个系统歌单都没有封面，账号歌单要登录才有。

## 第三十八轮：演奏背景（2026-12-25，macOS）

### 上游的规则

上游没有手动切换背景的菜单，所以这里也没有加。背景这样决定：

| 规则 | 出处（`Assets/OurTaiko/Runtime` 下） |
| --- | --- |
| 先看谱面的 `SCENEPRESET`，再看所在文件夹，由近到远（`box.def` 的 `#SCENEPRESET`、服务器分类与歌单的 `scenePreset`）；搜索结果只看谱面 | `Scenes/PlayRequest.cs:150-161`、`Scenes/SongSelectManager.cs:647-659`、`Core/LocalSongScanner.cs:257-281` |
| 都没有，或预设没写某一部分：这一部分随机抽 | `Play/StageCatalog.cs:143-166` |
| 段位、练习用各自的预设 | 同上 |
| 玩家的 `Stage` 文件夹优先，其次是下载的，最后是自带的 | `Play/StageLibrary.cs:107-126` |
| 缺的文件在过场幕后下载，同时 4 个；最多等 20 秒，返回键取消 | `Scenes/SongLoadingScene.cs:102-134`、`Online/StageDownloads.cs:36` |
| 过线后 0.25 秒换成另一套；观众满槽时出现；连续不可时顶栏变暗到 0.55 | `Play/StageBandView.cs:26-28, 127-136` |
| 舞者人数随魂槽增加，合作舞台先只有主角 | `Core/DancerTroupe.cs:64-67` |

### 改动

- `stage_catalog`、`stage_library`、`stage_downloads`：目录与选择、三处文件夹、下载与校验。
- `png_half`、`stage_pack`：一边下载一边把图片减半，存成和自带背景一样的快读格式。
- `stage.c`、`otanim.c`：画任意一套背景的每个部分，包括满槽观众、连打抛出物、整段的舞者和小角色。
- `game.c`：在幕后选背景，幕上显示「背景 n% (x/y)」；超时或按 × 就用卡里已有的。

玩家的文件夹是 `ux0:data/ourtaiko/Stage/`。

### 与上游不同

- 发布站没有 Vita 用的包，下载的是公开的原始 `.otanim`，大小和 SHA-256 都查。
- 图片减半；一套超过 28 MB 时再把最大的几张缩小：已发布的预设里有 GUMI（0.77 倍）、IA（0.84 倍）、MIKU（0.91 倍），截图上看不出差别。
- 取消或超时后跳过文件不全的预设；上游会让缺的部分空着。
- 不带教程的一套，因为没有教程模式。

### 验证

- `test.sh`：37 项通过，5 项照旧跳过（合并歌单封面之后重跑过）。`stage_catalog`、`stage_downloads`、`stage`、`loads`、`scan`、`online` 用 AddressSanitizer 通过；`stage_downloads`、`loads`、`scan`、`online` 用 ThreadSanitizer 通过。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- 主机截图看过 11 套，各四种状态；对照的是上游代码，不是运行中的上游。
- Vita3K 打完整首（毫秒数是 Mac 的，只能互相比）：

| | 第三十六轮 | 随机，首次下载 | GUMI（最重），已在卡上 |
| --- | --- | --- | --- |
| 加载画面 | 2 s | 5 s | 2 s |
| 演奏帧数 / 迟到 | 2,290 / 1 | 2,435 / 5 | 3,496 / 6 |
| 演奏时贴图最高（上限 113,664 KB） | 93,013 | 101,727 | 111,033 |

- 上表后两次的迟到帧较多，画面处理时间也从约 0.8 ms 变成 8–10 ms。为查明原因，用同一首谱交替跑了各 30 秒：

| | 新版，自带背景 | 新版，GUMI | 第三十六轮 |
| --- | --- | --- | --- |
| 画面处理，平均 ms | 1.01、1.56 | 0.95 | 1.09、2.33 |
| 迟到帧（约 1,800 帧中） | 1、61 | 3 | 13、125 |

  在模拟器里新版不比旧版慢，差别来自 Mac 当时的负载（同时开着两个虚拟机）。
- 三次都没有被拒的贴图。加载中按 × 会马上开演，卡上不留半个文件。
- Vita3K 里练习模式用 `PRACTICE`，线上段位用 `DAN`（道场），画面与 60 帧正常；各只看了开头约十秒。

### 没有验证

- **真机上的一切**：下载和压包要多久，GUMI、IA 这类重的背景能否稳定 60 帧。上表是上限还是 33 MB 时测的，GUMI 在曲末只剩约 2.6 MB；为了给谱面背景图、歌词留地方，之后降到 28 MB，重打一遍最高 108,482 KB，留出了预留的 5 MB，没有被拒的贴图。日志里 `refused` 应当仍是 0。
- 文件夹、分类、歌单的预设只用假数据测过；公开目录现在没有一个分类或歌单写了 `scenePreset`。
- A3、IMAS、其余 I7、FUNASSYI、OSHIRI 等预设只确认文件能读，没有看画面。

### 安装包（含第三十七、三十八轮）

76,008,601 字节，SHA-256 `1d7ed0c2d1917d59c203352abfa6ebcb1c5e75d7222175216f9b65713a0d4588`，比第三十六轮多 85,979 字节。

## 第三十九轮：换装（2026-12-25，macOS）

### 上游有什么

上游游戏里没有换装菜单。装扮在网站上选，游戏在登录时取来穿上。所以移植版也没有加换装按钮：**登录的账号穿什么，咚酱就穿什么；游客是默认的样子。**

| 规则 | 出处（`Assets/OurTaiko` 下） |
| --- | --- |
| 登录时取 `GET /api/v2/users/{id}/don`，登录面板等它完成 | `Runtime/Online/OnlineManager.cs:549`、`Runtime/Chara/DonDownloads.cs:82` |
| 只下载缺的文件，核对大小和 SHA-256 | `DonDownloads.cs:152` |
| 每个账号记住最后的样子，取不到时用它 | `DonDownloads.cs:112-117, 198, 239` |
| 离座或登录失效就换回默认 | `OnlineManager.cs:325, 514` |
| 整套服装，或头加身体；缺了用 0 号；另有三个颜色、化妆、小咚咚、背景 | `Runtime/Chara/Chara3D.cs:186-204`、`DonModels.cs:654, 698` |
| 描边、裁剪、双面、混合 | `Resources/Chara/DonModel.shader:84, 97, 110, 123` |
| 两帧小咚咚 850 毫秒一轮；动画小咚咚用 otanim | `Runtime/Chara/DonView.cs:374, 420` |
| 登录面板每个账号的静止咚酱、登录进度文字 | `Runtime/Chara/DonStill.cs`、`Runtime/Scenes/LoginPanel.cs:800, 962-981` |

### 改动

- `online.cpp`（`fetch_don`、`don_download`）、`don_looks`：登录时取样子、下载、按账号记在 `don-looks.json`。
- `glb`、`don_model`、`don_outfit`：读取网站的模型。文件不可信，每次读取都查边界。
- `don3d.c`、`gfx_vita2d.c`：Entry、选曲、演奏、练习、结算都画穿好的咚酱。换模型时先等姿势线程停下、GPU 读完旧的。
- `don_poses.c`：重的装扮只由姿势线程做，游戏线程不等它。
- 合并时收紧一处：从网站来的动画小咚咚不接受移植版自己的打包格式（`otanim.c`），否则会绕过图片大小上限。

- `stage.c`（`stage_leave`）：背景的贴图预算（28 MB）先扣掉咚酱装扮占的部分，至少留 14 MB。游客不受影响。

### 与上游不同

- 穿着装扮时，贴图多的背景会再缩小一些，例如 100 号装扮配 GUMI 时背景只有约 21.5 MB 可用。
- 重的装扮每秒最多换 30 次姿势，画面其余部分不受影响。最重的 80 号一个姿势的计算量约是默认的 4.4 倍，真机上估计要 17–20 毫秒，超过一次刷新。
- 不做逐像素丢弃，改为把三角形拆开、排序后混合。21 种样子里 16 种没有像素差超过 8 级，最差的一种有 3.28% 的像素不同（早一版量的，之后没有重量）。
- 一套装扮的贴图超过约 6 MB 时减半；单个文件超过 8 MB、图片一边超过 2048 时不读。
- 颜色只认 `#RRGGBB`；动画小咚咚忽略每次绘制自带的颜色；登录面板的静止咚酱一个一个出现。
- 9 号装扮的脸是透明的，这不是移植错误：它的模型没有正面的脸板，上游也不补。

### 验证

- `test.sh`：38 项通过，5 项照旧跳过。换装、背景、曲库、在线相关的 10 项用 AddressSanitizer 和 ThreadSanitizer 都通过，并读了从网站取来的 44 个文件。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- 主机截图看过 21 种样子；游客画面与改动前相比，120 张里 114 张逐像素相同，其余 6 张是登录面板，最多差 7 级。
- Vita3K，最重的 GUMI 背景，整局打到结算（贴图上限 113,664 KB；100 号四次、游客三次，取最高）：

| | 扣预算之前，100 号 | 之后，100 号 | 之后，80 号加动画小咚咚 | 游客 |
| --- | --- | --- | --- | --- |
| 演奏中 / 全程贴图最高 KB | 107,332 / 112,792 | 100,899 / 108,420 | 100,911 / 105,937 | 100,862 / 109,803 |
| 演奏中临时多开 8 MB | 有 | 无 | 无 | 无 |
| 剩余内存最低 KB | 18,432 | 25,600 | 25,600 | 25,600 |
| 被拒的贴图 | 0 | 0 | 0 | 0 |

- **帧数没有结论。** 测试时电脑负载 20–70，100 号四次各迟到 14、199、310、59 帧，同样负载下游客两次迟到 117、24 帧。每次波动比两者的差别还大，要看真机。

### 没有验证

- **真机上的一切**：帧率、姿势耗时、发热。
- **真实账号**：没有登录过，网站对 `/don` 的真实回答没有见过，只用本机假服务器测过。模拟器里的装扮由测试文件指定，没有走登录和下载。
- 网站上真正的装扮背景，以及 10000 号以外的动画小咚咚：公开地址返回 403，背景只用自制的方块试过。
- 看过的样子之外的编号。

### 安装包（含第三十七至三十九轮）

76,059,524 字节，SHA-256 `83d4ef0bf2386530cedca1d7af02cb3066174a007e9fb21d8860c2a98b81af30`，比第三十八轮多 50,923 字节。

## 第四十轮：标题页、Entry 首页与登录面板对齐最新上游（2026-12-25，macOS）

对照上游 `502a34d`（皮肤 `4d67377`），重点看 `05c0c88..502a34d` 之间的改动。没有 Unity，对照的是源码、场景文件和素材，不是运行中的上游。

### 上游依据

出处都在 `Assets/OurTaiko/Runtime` 下。

| 上游的规则 | 出处 |
| --- | --- |
| Entry 多了「远程双人」「世界」两块牌子，排在练习、对战之后，设置之前；没打开时不显示 | `Assets/Scenes/Entry.unity`、`Scenes/SceneSwitcher.Story.cs:19` |
| 点星数按钮：把两个开关都打开、存盘、重新载入 Entry，并照常打开 GitHub；已经都开着就只打开网页。只开不关 | `Scenes/EntryScene.cs:98, 186-194`、`Scenes/EntryAbout.cs:42, 73` |
| 设置侧栏上按暗号切换开关（能开也能关），马上存盘，页脚说明结果；关闭设置后重新载入 Entry | `Settings/SecretCode.cs`、`Settings/SettingsOverlay.cs:153, 256-278, 381-406` |
| 暗号：远程双人 ↑↑↓↓←→←→ABAB，世界 ↓↓↑↑→←→←BABA | `Settings/SecretCode.cs:15-20` |
| 字段 `general.remoteTwoPlayer`、`general.worldMode`，默认都是关 | `Settings/GameSettings.cs:123, 125` |

### 逐项差异表

| 项目 | 结论 | 说明 |
| --- | --- | --- |
| 标题页的版式、停留与淡出时间、制作人员、许可文字 | 一致 | `Presented.unity` 两个版本的节点数值相同；`Contributors.json` 没有变。上游构建时会从 GitHub 刷新名单，移植版用仓库里的这一份 |
| 标题页提前读咚酱的动作（`PresentedScene.cs:181`） | 不在本项 | 归 A4 |
| 标题页先显示启动图、最多等服务器 15 秒 | 有意不同 | 第二十八轮的决定，没有动 |
| Entry 的背景、参加提示、牌子的滑动与展开、版本号位置、右上角三个按钮 | 一致 | `EntryFlow`、`EntryViews`、`RoundButton` 没有变；`Entry.unity` 只多了两块牌子 |
| 「远程双人」「世界」牌子的顺序、图片、三种语言文字 | 已改 | 都已接好。两个模式还没有实现，所以**现在不显示** |
| 星数按钮、暗号、两个开关与存盘 | 已改 | 见下一节 |
| 「自动演奏」牌子 | 有意不同 | 移植版自己的 |
| 对战、联机、故事牌子与 2P 参加行 | 有意不同 | 这些模式没有移植 |
| 按钮打开网页 | 有意不同 | 主机浏览器打不开这些页面，显示二维码 |
| 参加行写「○ 开始游戏！」，底部是按键提示 | 有意不同 | 上游写的是打鼓和键盘 |
| 登录：保存提问页的头像位置和「登录其他账号」标题 | 已改 | 头像原来高了 48 px，标题漏了（`Scenes/LoginPanel.cs:955-961`） |
| 登录：游客下面多写了「仅本次」 | 已改 | 上游只对没有保存的账号这样写（`LoginPanel.cs:719-725`） |
| 登录：已登录但没有保存的账号 | 已改 | 原来不在圆环上，回到 Entry 后只能重输密码。现在排在圆环上，可以直接选，不会因此被保存（`LoginPanel.cs:279-285, 421`） |
| 登录：关掉 3D 角色时圆环是空的 | 已改 | 显示圆形头像位（`LoginPanel.cs:702-710, 850`）；账号头像图片没有下载，先用名字的第一个字 |
| 登录：进度文字 | 已改 | 一开始显示「正在检查 1P 的 OurTaiko 账号…」（`Online/OnlineManager.cs:429`），之后是下载咚酱的进度；太长时换行，不再压扁 |
| 登录：账号名为空时显示用户名、名字与说明的最大宽度、箭头长度 | 已改 | `LoginPanel.cs:574, 727-728, 760` |
| 登录：底板、分隔线、圆环、选中框、颜色、其余文字、淡入时间、过期提示 | 一致 | |
| 登录：用户名和密码代替浏览器与二维码登录 | 有意不同 | 已定的做法，没有动（第六十九轮起改为扫码）。错误文字因此比上游低 |

`05c0c88..502a34d` 之间，`LoginPanel.cs` 只改了提前读账号装扮（归 A4）。上表登录面板的「已改」都是以前就有的差异。

### 改动

- `modes.h`、`modes.c`（新）：两个开关、星数按钮和暗号的规则。**哪个模式能进入，只由 `modes.h` 里的两行决定**：
  `REMOTE_TWO_PLAYER_SCREEN` 和 `WORLD_MODE_SCREEN` 现在都是 `-1`。模式做好后填上它的画面编号，牌子、星数按钮和暗号就一起生效。
- 模式不能进入时：星数按钮只显示二维码，不改设置；暗号不起作用，○ × 照常用，没有任何提示。
- 开关存在 `settings.txt`：`remote_two_player`、`world_mode`。
- `game.c`：Entry 每次进入时列出要显示的牌子；开关变了就在幕布后重新进入 Entry。
- `login.c`、`online.cpp`：上表登录面板的各项。`online.cpp` 只动了账号列表、选账号和第一句进度文字。
- `optimize_assets.py`：多打包四张牌子图片，压缩前共约 47 KB。没显示时不读，不占显存。

### 与上游不同

- Vita 没有 A、B 键，暗号里用 ○ 代替 A、× 代替 B。
- 点星数后先看二维码，关掉二维码才重新载入 Entry。上游的网页在另一个窗口，可以马上载入。
- 只打开能进入的模式。上游两个都能进入，所以总是一起打开。
- 圆环上最多六个账号（原来就有的上限）。存满六个时，没有保存的那个会挤掉最久没用的一个；它只是暂时不显示，不会被删。

### 截图

都在 `round40/`，是主机程序画的 960×544，为减小体积压成了 256 色。

- 标题页：`title_card.png`（三种语言相同）、`title_people.png`、`title_license_{zh,en,ja}.png`。
- Entry：`entry_{zh,en,ja}.png`。标题页和 Entry 的画面，三种语言改前改后都**逐字节相同**，所以只放一份。
- 登录：`login_save_{zh,en,ja}_{before,after}.png`、`login_guest_zh_before.png`、`login_guest_{zh,en,ja}_after.png`、
  `login_once_no3d_after.png`（没有保存的账号，并且关了 3D 角色）、`login_working_ja_after.png`。
- `unannounced_{remote,world}.png`：**单元测试里假设模式能进入时画的，现在的游戏里看不到。**

### 验证

全部只在主机上和 Vita3K 里；没有真机数据。

- `test.sh`：38 项通过，5 项照旧跳过，1 项失败。失败的是 `strings.py`：「背景 %s」与上游译文不一致，改动前就有，归 A2。
- 新增 `modes_test`：
  - 星数按钮 16 种情况（能进入的模式 4 种 × 原有开关 4 种）、暗号 32 种情况，每种都查了存盘、重启后读回、牌子列表。
  - 能进入的模式为零时，设置、画面、提示都不变；另有一条确认本次编译里两个模式都不能进入。
- `online_test` 补了没有保存的账号：在圆环上、再次选它不会登出也不会被保存、换成游客后消失；538 条检查通过。
- AddressSanitizer：`modes`、`settings`、`select`、`online`、`touch`、`title` 通过。ThreadSanitizer：`modes`、`settings`、`online`、`title` 通过。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；只放 `2 Calibration.tja` 的文件夹曲库 `score=1000230 good=77 max_combo=77`。
- Vita3K：标题页、Entry、点星数、关二维码、打开再关掉登录面板。点星数只出现二维码，关掉后 Entry 没有重新载入；日志 11 处 `refused 0, lost 0`。
  没有参加游戏，所以没有在模拟器里看牌子列表和设置，也没有动卡上的账号。当时电脑负载约 46，这次不作帧率结论。

### 没有验证

- **真机上的一切。** 要确认的步骤在 `docs/TODO_CURRENT.md`。
- **真实账号**：没有登录过。没有保存的账号、进度文字只用假服务器测过。
- 星数按钮和暗号打开牌子之后进入模式：两个模式都还没有，只测到「会切到填写的画面」。

### 安装包

76,102,466 字节，比第三十九轮多 42,942 字节。在这台 macOS 上打的包，Linux 编译机离线。

- VPK SHA-256 `379c2f0e9edffe79998d6ac5ce0e08804d4c453ded8b1a01aa2024771619aad9`
- `eboot.bin` 3,609,828 字节，SHA-256 `17908fceae4708f9c76529c689b160c48d9d952547a6542c0c335b6957236e04`

## 第四十一轮：结算的评价板（2026-12-25，macOS）

### 上游依据

上游提交 `5d9f6fc`（评价板换新图标，改文案）和皮肤提交 `4d67377`。以下路径都在 `Assets/OurTaiko` 下，按 `502a34d` 核对。

| 项目 | 上游 | 移植版 |
| --- | --- | --- |
| 图标 | `DefaultSkin/Graphics/rating/{good,skip,bad}.png`，512×512，文件名没变 | 改前是旧图（160×160）；已换成新图 |
| 文案（英 / 日 / 中） | `Localization/Strings/Result.csv`：Upvote / 高評価 / 好评；No rating / 評価しない / 不评价；WHAT? / 何の意味 / 何意味 | 改前中文是「取消」「差评」，第三项英日文是 Downvote / 低評価；已改 |
| 暗幕、底板、三块牌子的位置、大小和颜色，图标 204×204，字号 | `Runtime/Scenes/ChartRatingPrompt.cs:34-59` | 原来就一致 |
| 选中框 | `Runtime/Scenes/PlateUi.cs`（`Button`）：比牌子大 34，高 2，画在图标和文字下面 | 大小位置一致；原来画在最上面，已改 |
| 牌子的九宫格边 | `multi/plate.png.meta`：左右 32、上 30、下 36 | 原来四边都是 32，已改 |
| 按下时的样子 | 没有单独的按下效果，点一下就算回答（`Runtime/Scenes/PointerRelay.cs`） | 一致 |
| 触摸 | 按下和抬起在同一块牌子上就算，中间移动多远都行 | 原来移动超过 20 个设计像素就不算，已改 |
| 按键 | 咔左右移动并首尾相接，咚确认，返回键等于「不评价」（`ResultScene.Rating.cs:65-74`） | 一致；底部 × 的提示原来写「取消」，改成「不评价」 |
| 投票的值 | 好评 `1`、何意味 `-1`、不评价不发送（`ResultScene.Rating.cs:77-80`）；`PUT …/vote`，内容 `{"value":n}`（`OnlineClient.Votes.cs:36-44`） | 一致，没有改 |
| 什么时候问 | 在线谱面、已登录、不是自动演奏、服务器回答还没投过票；只问一次 | 一致，没有改 |

### 改动

- `optimize_assets.py`：图标从皮肤子模块取，缩到 204×204，在 Vita 的屏幕上正好两个像素缩成一个。
- `build.sh`：图标**每次构建都重做**。新图和旧图同名，只看文件在不在分不出新旧；现在不加 `--assets` 的增量构建也会用上新图。
- `game.c`：会问评价时，在进结算的幕布后面先读好图标和文字，不等按下确认才读。
- `strings.py --check`：现在也核对中文，以前只核对英文和日文，所以中文文案变了不会报。
- `strings.py --check` 原来报的「背景 %s」是移植版写错，不是上游改了文案：上游从 `7eb6239` 起一直是 `背景 {0}`。带 `%s` 的行按约定应把上游的名字写在备注栏，这一行写进了对照栏。画面上的文字没有变。
- 自动操作版多一条 `ask`，在结算直接打开评价板。没有账号时只能这样看到它；正式版没有这条。

`preview.sh` 和 `test.sh` 不会重做图标，直接用 `build/assets` 里的。只跑主机画面时，先跑一次 `build.sh`。

### 与上游不同

- 底部有一行按键提示，上游没有。
- 评价板出现后的 0.45 秒内不接受确认，防止连按时误投票。
- 歌名太长时整体缩小，上游是横向压扁。这是之前定下的做法。

### 验证

- 主机截图，三种语言、三个选项都看过。每种语言一张：

| 改前 | 中文 | 英文 | 日文 |
| --- | --- | --- | --- |
| ![改前](round41/before.png) | ![中文](round41/zh_good.png) | ![英文](round41/en_bad.png) | ![日文](round41/ja_skip.png) |

- 普通过关、全连、全良都能翻到第二页，评价板盖在第二页上也正常。其他主机画面 119 张与改动前逐像素相同。
- 文字没有缺字；44 号字最宽的是 No rating，234，放得进 260。
- `result_test` 新增：左右移动、首尾相接、○ / START / ×、四种皇冠、两页，以及牌子边缘内外、在牌子上滑动、滑到别的牌子。`loads_test` 新增：进结算时六张图已经读好，不会问时不读。
- `test.sh`：38 项通过（含 `strings.py`），0 项失败，5 项照旧跳过。`result`、`loads`、`online`、`select` 用 AddressSanitizer 和 ThreadSanitizer 都通过。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- 从零产出的图标和增量构建的逐字节相同。
- Vita3K（独立的空存储卡，游客，自动演奏到结算，用 `ask` 打开评价板）：三个选项、首尾相接、选「不评价」后回到选曲都正常，`refused 0`。
- Vita3K 里卡不卡没有结论：两次跑同一脚本，结算画面的长帧一次 1 个、一次 17 个，前后量到的电脑负载是 37 和 59。`ask` 也不经过提前读取那一步，那一步只由 `loads_test` 测过。

![Vita3K](round41/vita3k.png)

### 没有验证

- **真机上的一切。**
- **真实账号投票**：没有登录过。投票的地址和内容只对着本机的假服务器测过。
- Unity 里的上游画面：这台电脑跑不了，是按源码和素材核对的。

### 安装包

macOS 构建（Linux 构建机不在线）。

- `OurTaikoPlayV.vpk`：76,093,908 字节，SHA-256 `c4195dd7207168d77d28ccae47a987d7cb68a2bd1253e093992e50d520b5bb9b`，比第三十九轮多 34,384 字节。
- `eboot.bin`：3,607,999 字节，SHA-256 `c73605f6fe973a26edba2aa14d2eabc51d17a7c0b5242432be0fb2f664c8809c`。

## 第四十二轮：在线状态与好友上线（2026-12-25，macOS）

登录后，游戏告诉网站玩家在做什么；网站回答时带上刚上线的互关好友，画面右下角弹出卡片。游客不发任何东西。

### 上游依据

提交 `25f1d4f`（含 `64f0542`、`75fcac8`、`1bc4b41`、`d2461b4`），以 `502a34d` 的源码为准。路径在 `Assets/OurTaiko/Runtime` 下。

| 规则 | 出处 |
| --- | --- |
| 上报：`PUT <网站>/api/v2/game/presence`，字段只有 `session`、`activity`，以及有值时的 `source`、`chartId`、`danId`、`course`、`mode`、`ttl`。网站拒绝不认识的字段 | `Online/Presence.cs:57-68, 156` |
| 离开：`DELETE …/presence?session=<session>` | `Presence.cs:136, 247-252` |
| 鉴权：座位账号的游戏会话；401 时换一次会话再发 | `OnlineEndpoint.AuthorizedSiteAsync` |
| `session`：每次运行一个，32 位十六进制 | `Presence.cs:175` |
| 回答：`interval`（秒）和 `cameOnline`，每项有 `userId`、`nickname`、`avatarPath`、`kind`（`game` 或 `online`） | `Presence.cs:92-105, 338-340` |
| 周期：默认 30 秒，网站可改，限 10–300；两次至少隔 5 秒；活动变了就报 | `Presence.cs:158-160, 299-305` |
| 演奏的 `ttl`：歌长加 60 秒，不知道歌长时 600，段位 900；限 30–1200。到期前 15 秒才再报 | `Presence.cs:162-164`、`Scenes/PresenceTracker.cs:38` |
| 404：这位玩家不再问。400：算报过，活动变了再报。其他失败：之后再试 | `Presence.cs:315-330` |
| 换人、离座：先说离开；迟到的回答丢掉 | `Presence.cs:231-238, 332-333` |
| 同一位好友 60 秒内只说一次 | `Presence.cs:166, 354` |
| 卡片：最多 3 张，第 4 位起并入最上面一张；进 0.3 秒、停 5 秒、出 0.4 秒；460×116，边距 28，间隔 12（1920×1080 下） | `Scenes/FriendOnlineOverlay.cs:23-24, 90` |
| 演奏、加载、结算画面不弹，已有的收掉；回菜单、幕布打开后再弹，超过 600 秒的不弹 | `FriendOnlineOverlay.cs:93, 184-216, 232-245`、`PresenceTracker.cs:91` |

**谁算好友由网站判断**：互相关注、对方是否关了通知、多久内不重复，都在服务器上。游戏只显示 `cameOnline` 里的人。

**协议里没有平台或客户端字段**，所以没有「PS Vita」要不要被接受的问题，也没有加。

### 改动

- `presence.cpp`：上报、解析、取头像都在自己的线程，优先级最低。游戏线程只取结果，不等它。登录后才有这个线程，游客没有。
- `friends.c`：卡片的排队、动画和绘制，以及每个画面对应的活动。
- `online.cpp`：加四个小接口，后台线程在第一次有人登录时启动上报线程，停止时收掉它。`net.cpp`：连续失败时只记第一条日志。
- `online.csv`：上游的 4 条文案，加上没有昵称时用的「玩家」。

日志只有简短的 `presence:` 行，不写名字。

### 与上游不同

- 过长的名字等比缩小，上游是横向压窄。极长的名字（测试用到 127 字节）不会越界，但小得看不清。
- 等着弹的好友最多记 32 位，上游不限。
- 卡片等文字和底图准备好才出现，通常晚几帧。
- 请求最多等 15 秒，上游 60 秒。
- 离开的请求最多等 2 秒，退出不会被它拖住。
- 按 PS 键回到主屏幕或直接关掉游戏时，来不及说离开；网站等上报到期后自己当作离线。
- 只有一个座位，不报双人、幽灵、联机、远程、世界这些还没有的活动。
- Entry 的二维码卡片（移植版才有）盖在好友卡片上面。

### 验证

- `presence_test`（210 项）和 `friends_test`：周期、`ttl`、401 换会话、400、404、断网重试、畸形 JSON、超长名字、去重、离座、请求途中换账号、请求途中退出；三种语言和最长的名字都不出卡片；演奏中有好友到达时，画面逐像素不变。
- `test.sh`：39 项通过，5 项照旧跳过，1 项失败：`strings.py` 报「背景 %s」与上游文案不同。这条在基线 `d358663` 上同样失败，不是这一轮带来的。
- `presence`、`friends`、`online`、`title`、`stage_downloads` 用 AddressSanitizer 和 ThreadSanitizer 都通过，没有报告。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- Vita3K，空的存储卡，假账号，网络全部由本机假服务器回答：登录、上报、401 换会话、演奏中到达两位好友、回选曲后弹出、换成游客、再登录、停止，都按上表走完。40 秒的歌 `ttl` 是 100；没有音乐文件的内置曲是 600。
- 同一脚本、同一台电脑，改前（`d358663`）和改后各两次，交替运行。电脑负载 28–41：

| | 改前 | 改后 |
| --- | --- | --- |
| 演奏中帧率，中位数 | 59.9 / 59.9 | 59.9 / 59.6 |
| `held up` 行数 | 30 / 18 | 20 / 40 |
| `a long frame` 行数 | 24 / 16 | 13 / 39 |
| `free KB` 最低 | 25,600 / 25,600 | 24,576 / 24,576 |
| 停止在线功能，毫秒 | 36 / 39 | 271 / 254 |

- **掉帧没有结论**：同一个版本两次就差一倍以上，要看真机。
- **固定的开销**：可用内存少 1 MB；登录后多 1 个线程（栈 512 KB）、1 个事件标志、最多 2 个信号量，另有 1 个锁用的信号量（游客也有）；线程每秒醒 4 次。对象数是按 pthread 库的源码数的，不是量的。停止时多出的约 0.2 秒是在告诉网站离开。
- 模拟器里找到并改掉三处，改完重跑过全部测试和上表：第一张卡在游戏线程上读底图；卡片刚出现时可能缺字；第一次登录时游戏线程建线程，停 25–35 毫秒，现在由后台线程去建。

![三张卡片，第三位之后并入最上面一张](round42/stack_zh.png)

其他图：`round42/stack_en.png`、`stack_ja.png`、`long_zh.png`（长名字）、`longest.png`（三种语言的最长名字）、`play_none.png`（演奏中不弹）。

### 没有验证

- **真机上的一切**。
- **真实网站**：没有用真实账号，也没有向它上报过。2026-12-25 不带账号的 `GET` 得到 404，和不存在的地址一样，所以网站可能还没有上线这个接口；没有它时游戏问一次就安静下来。
- 真正的互关好友上线。

### 安装包

76,075,300 字节，SHA-256 `e57bcec4474a311cad12f5a00e0c6ea40d531d6f2061d54454f219b16eed5185`，比第三十九轮多 15,776 字节。在 macOS 上打的包，Linux 构建机不在线。
`eboot.bin` 3,623,315 字节，SHA-256 `6a4f00d15da41a47c5e4cc875208b3cd426295767f2ba28d5e66abab674893e7`。

## 第四十三轮：曲库与换场的长帧（2026-12-25，macOS）

依据是上游 `195e061`（歌单在后台线程解析）和 `b871e7f`（首次敲咚唤出登录面板不再卡顿）。要解决的是真机日志（PR #4 `d358663`）里的六处停顿。**这一轮没有真机。** 下面凡是真机数字，都是改之前那份日志里的；改之后的只有主机和 Vita3K。

### 上游依据

| 规则 | 出处（`Assets/OurTaiko/Runtime` 下，`502a34d`） |
| --- | --- |
| 歌单的 JSON 解析在后台，主线程只登记 | `Online/CatalogAnswer.cs:99`、`Online/OnlineClient.cs:266, 454` |
| Presented 期间预读 3D 咚的动作 | `Scenes/PresentedScene.cs:181`、`Chara/DonModels.cs:654` |
| 记住的造型在别的线程读取并核对 SHA-256，没读完先画默认的 | `Chara/DonDownloads.cs:222`、`Scenes/LoginPanel.cs:294` |

移植版本来就在后台解析歌单、在标题页的线程读动作、在图片线程核对记住的造型（`don3d.c` 的 `still_job`）。所以照搬上游两个提交不会减少停顿，时间花在别处。

### 六处停顿

「把握」一栏：**确定**是读代码并量过；**推断**是代码路径和日志字段都对得上，但没有真机证据。行号是改之前 `d358663` 的。

| 真机日志 | 原因 | 把握 | 处理 |
| --- | --- | --- | --- |
| Entry `28.040`，56 ms（update 52.97） | 登录和选游客都要改写 `account.dat`，写卡时一直占着在线部分的总锁（`online.cpp:1477`，登录后还在锁里读设置，`:1683`）；选游客甚至直接在主线程写。主线程每帧要拿这把锁几次，只能等 | 推断 | 写卡、读设置、写日志都移出锁，由后台线程做 |
| 首次进选曲 `67.596`，119 ms（`songs and scores` 81） | 主线程合并曲库：搬约 7 MB、给每首歌取名、逐谱面查成绩（`game.c:1481-1515`） | 确定 | 后台排好并建索引，主线程只登记；成绩只按打过的谱面填 |
| 首次 Loading `173.418`，188 ms（render 152.87，GPU fence 2） | 不是 GPU。幕布刚合上时主线程要做字形（`game.c:6166` 起），而字形线程可能拿着字体锁或内存分配锁，被优先级更高的两个解图线程挤下去 | 推断 | 主线程等锁时，临时把持锁线程提到同样的优先级 |
| 第二次 Loading `328.563` 等，51 / 37 / 40 ms（update） | 每帧准备素材的预算是 26 ms，但只在一步做完之后才看时间；最后一步可以再花 10–20 ms（`game.c:263-265`、`skin.c:470`） | 确定（代码），毫秒数是推断 | 剩余时间不够一步就不开始；最大的一步减半 |
| 回选曲 `311.648`，59 ms（render 38.82） | 幕后每帧做字形的上限是 20 ms，实际可到两倍（`game.c:6816`、`text.c:365`）；另外全曲库查一遍成绩 | 推断 | 上限降到 7 ms；查成绩见上 |
| 进结算 `543.489`，55 ms（render 31.28） | 同样是幕后做字形。成绩文件和上传内容本来就在后台写 | 推断 | 同上 |

### 改动

- `online.cpp`、`songlib.cpp`、`game.c`：后台把曲库做成游戏可以直接用的样子，连同名字、文件夹和成绩索引；本机歌曲的位置预先留在最前面。做的时候换了账号，就按新账号的歌单重做。
- `songlib.cpp`：本机成绩留在内存里，换成游客时不再读卡。
- `online.cpp`：`account.dat` 由后台线程写，退出时一定写完。段位课程的文本和日志也不在锁里做。
- `don3d.c`：在设置里打开「3D 咚酱」时，动作和模型由图片线程读，读完才出现。以前在主线程读。
- `game.c`、`skin.c`、`text.c`：上面说的几个预算。
- `locks_vita.c`（新）：链接时接管 `pthread_mutex_lock` 和 newlib 的内存分配锁，只在主线程真的要等时才介入。

### 日志新增的内容

原有格式不变，只在行尾加字段，旧日志可以直接对照：

- `held up` 行尾多了 `| work: …`，写这一帧花在什么上，与 `a long frame` 相同。只有超过 20 ms 的帧才有。
- `locks N ms in M`：主线程等锁的时间和次数。后面的 `the longest for online.cpp:2420, pthread at 175 had it` 是等得最久的那把锁（在哪一行建的）、谁拿着、它的优先级。`malloc` 表示内存分配锁。
- `longest in the account 53 ms`：这一帧停留最久的部分，10 ms 以上才写。上面各类都没算到的时间，靠它定位。

### 与上游不同

- 上游在主线程建歌曲对象；移植版在后台建好整块，主线程只接手。
- 提高持锁线程的优先级是 Vita 特有的问题，上游没有对应的代码。
- 记住的造型仍在登录面板打开时才核对，与上游相同；没有提前到标题页。

### 验证

- `test.sh` 整套：37 项通过，5 项照旧跳过，`strings.py` 失败 1 处（「背景 %s」与上游不一致，改之前就有，不在这一轮处理）。`online_test` 在整套里先失败过一次，是新测试自己没等上一次写完；改好后连跑 7 次通过。
- AddressSanitizer 9 项、ThreadSanitizer 6 项通过，包括在线、曲库、成绩、咚酱。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。

**主机上接手曲库**（真实曲库 899 + 2996 首，另有 5 首本机歌曲；成绩是假的，800 条；改前改后交替，各 24 次，电脑负载约 45）：

| 毫秒，中位 / 最大 | 改前 | 改后 |
| --- | --- | --- |
| 接手曲库，游客 | 1.639 / 2.855 | 0.110 / 0.370 |
| 接手曲库，已登录 | 1.688 / 5.211 | 0.130 / 0.420 |
| 重新填成绩，已登录 | 0.421 / 0.933 | 0.052 / 0.109 |

改前改后显示的成绩逐项相同。

**Vita3K**（自己生成的 891 + 2996 首曲库，游客，不联网；同一脚本改前改后交替各 5 次；每次结束时电脑负载 8–40）：

| 毫秒，中位 / 最大 | 改前 | 改后 |
| --- | --- | --- |
| 接手曲库（日志的 `songs and scores`） | 41.9 / 135.0 | 3.1 / 9.6 |
| 进选曲时幕布遮住的时间 | 212.3 / 630.3 | 153.0 / 218.8 |
| 进选曲幕后的 `held up` | 5 次里都有 | 5 次里 2 次 |
| Loading 准备素材，单帧最长 | 46.2 / 368.1 | 32.5 / 154.2 |
| Loading 准备素材，超过 26 ms 的帧数 | 6 / 24 | 2 / 14 |
| Loading 准备素材总时间 | 2213 / 9943 | 1576 / 7097 |
| 进结算时幕布遮住的时间 | 93.2 / 140.4 | 70.6 / 128.9 |
| 标题到 Entry 幕布遮住的时间 | 20.3 / 23.9 | **49.6 / 78.3** |

最后一行变慢了：幕后每帧少做字形，就要多遮一两帧。其他几行的波动很大，Loading 的几行只能看出没有变慢。模拟器的毫秒数不能换算成真机的。

- 新测试：曲库还在做的时候随机换账号、换线路、换语言、取消登录，最后必须是当前账号的歌单和成绩；做到一半退出 12 次。
- 新测试：用一个没人读的管道代替很慢的存储卡，写账号时主线程的询问不能等。换回旧写法，这个测试会一直卡住。

### 没有验证

- **真机上的一切**，包括六处停顿各剩多少。Vita3K 不模拟优先级抢占，「首次 Loading」的处理在它上面看不出效果。
- Entry、首次 Loading、回选曲、进结算四处的原因是推断。新字段就是为了在下一份日志里确认它们。
- 真实账号没有登录过，只用本机假服务器测过。

### 安装包

`OurTaikoPlayV.vpk` 76,065,126 字节，SHA-256 `59a76257b465e36ffc924c68683aad47c474d15e78273b791b4b4c6b9bc64c05`；`eboot.bin` 3,613,237 字节，SHA-256 `9768bc298f056cd1f78d3122b1bb37db565e7f0469ad99b0c9340fecd5abc259`。在 macOS 上打的包（Linux 构建机离线），比第三十九轮多 5,602 字节。

## 第四十四轮：音频（2026-12-25，macOS）

### 上游依据

上游 502a34d，路径都在 `Assets/OurTaiko/Runtime` 下。

| 内容 | 上游 | 移植版 |
| --- | --- | --- |
| 统一歌曲音量，默认开（**第六十四轮已按用户要求取消**，改为固定音量） | `Audio/AudioOptions.cs:57`、`Settings/SettingsCatalog.cs:600` | 设置「声音」末行，`balance_loudness`，默认 1 |
| 响度的算法：BS.1770-4，加整首最大的样本 | `Audio/LoudnessMeter.cs` | `loudness.c`，逐步照译 |
| 目标 −10 LUFS，最大样本不超过满刻度；关闭时把最大样本放到满刻度 | `Audio/AudioLevel.cs:17, 39-43` | `audio_level_gain`，相同 |
| 响度从哪里来 | 解码时现量（`NativeAudioSample.cs`）；**服务器不提供**。只存服务器歌曲的结果（`Online/AudioLevelStore.cs`） | 后台线程现量；服务器和本机的歌都存，见「与上游不同」 |
| 设置改了马上生效 | `Audio/AudioBus.cs:49` | 每帧取增益，声音线程每秒最多变 6 dB |
| 自动校正谱面偏移，默认关；只有 High 才移动谱面；偏移 A 叠在上面 | `Audio/AutoOffset.cs`、`Core/PlaySettings.cs:59-65`、`Play/PlayScene.cs:161` | `chart_offset.c`（OTOffset 0.1.0，57763a5，GPL-3.0）、`game_audio_offset_ms` |
| 量的时候过场显示「正在加载音频…」 | `Scenes/SongLoadingScene.cs:220-285`、`Menu.csv:114` | 同；段位先量完整个课题 |
| 同一个音效再响一次就从头放，不叠加 | `Audio/AudioBus.cs:174-184` | `mixer.c`：每种音效一个声部 |
| 不限幅，超出满刻度就削掉 | 没有限幅器 | 同，另外数出被削的样本 |
| 歌曲时钟 | `Core/AudioLockedClock.cs` | `song_clock.c`，以前已照做，这轮没动 |
| 音色组 | `Play/HitSoundLibrary.cs` | 以前已照做，这轮没动 |
| 音量六组 | `Audio/SoundSettings.cs` | 以前已照做，这轮没动 |
| 后台解码，作废的结果要释放 | `Audio/BackgroundAudioDecode.cs` | 新的请求来了就停下旧的 |
| 输出方式（BASS、WASAPI、ASIO、ALSA）、设备、采样率、缓冲、时钟口径（`AudioOptions.backend` 等） | `Audio/AudioOptions.cs`、`AudioEngine.cs` | **不适用**：Vita 只有 `sceAudioOut` 一种输出，固定 48 kHz，没有可选的设备和驱动。不显示入口 |

### 改动

- **统一歌曲音量（第六十四轮已取消，`loudness.c` 与 `audio_levels.bin` 不再使用）。** 新线程 `song_measure.c` 把整首歌另外解码一遍，量响度和最大样本，结果存进 `ux0:data/ourtaiko/audio_levels.bin`（每首 48 字节），第二次直接用。它的优先级最低，不在游戏线程的核上，游戏线程只取结果，从不等它。
- **自动校正谱面偏移。** 同一遍解码里顺便找出每个音的起点，与谱面的音符比较。结果作用于歌曲时间、判定、歌词、练习和上传记录里的偏移。它不写进设置：偏移 A、B 仍是玩家自己的数，结算给出的建议也只按 A、B 算。
- 在选曲听到本机歌曲的试听时就开始量，所以进歌时多半已经有结果。没有结果而又开着自动校正，过场会等；按 × 不等，这首不校正。只开统一音量时不等，结果出来后平滑过去。
- **混音。** 原来最多 12 个声部，同一个鼓声会叠很多层，满了还会抢走别的声音。现在照上游每种音效一个声部；被打断的尾巴用 1.3 ms 淡出，不留咔嗒声。
- **选曲和试听的音乐**原来比上游多乘了一次 0.8，去掉后响 1.9 dB。上游各场景里音乐都是 0.8、音效都是 1。
- **日志**：`touch drum:` 分成两行，触摸到鼓声、到判定、到画面都有平均和最大；`sound:` 加了 `clipped`；新增 `measured …` 和 `AutoOffset …`。

声音线程检查过：不申请内存，不读卡；每次最多拿三次锁，只为拷贝；重采样在解码线程。缓冲大小没有改。

### 画面反馈的约 48 ms

没有缩短，也不建议现在缩短。它来自三张画面轮流用：一张在显示、一张等着、一张在画，日志里是「3 refreshes」。少排一张能省约 16.7 ms，但任何一帧晚一点就会直接重复上一张。真机日志里仍有长帧，换来的会是跳帧。要做的话，先要在真机上确认演奏中没有长帧。

### 与上游不同

- 上游开演前必定量完；移植版只在自动校正打开时等。没量过的歌第一次可能先按原样响，之后约一秒内变到目标音量。
- 本机歌曲的结果也存（按路径、大小、修改时间），因为在 Vita 上重新解码很慢。上游只存服务器歌曲。
- 降到 16 kHz 的滤波是自己写的，上游用 BASS 的。
- 上游 AUTO 的鼓声会提前一个输出延迟响（`Play/PlayerLane.cs:466-530`），移植版没有提前，AUTO 的鼓声平均晚约 8 ms。这轮没做。
- 触屏鼓的声音仍是看到手指就响，不等判定（第三十六轮的决定）。

### 验证

全部在主机或 Vita3K 上。

- 响度与上游逐步对照：把上游的三个 C# 文件照行译成 Python，五首歌的结果与 C 版前 12 位相同。已知信号：1 kHz 双声道正弦 −20.0000 LUFS。
- 同一首歌从混音器出来的响度（含音乐固定的 0.72 倍）：

| | 文件 | 改前 | 改后，关 | 改后，开 |
| --- | --- | --- | --- | --- |
| Tobidaschool | −9.35 | −12.20 | −12.20 | −12.85 |
| Mugen no Wata-ame | −9.97 | −12.82 | −12.82 | −12.85 |
| Re:Play!! | −11.24 | −14.09 | −14.09 | −14.09 |
| Hello, Worldooon | −11.70 | −14.55 | −14.55 | −14.55 |
| TEST PULSE | −20.67 | −23.52 | −19.79 | −19.79 |

  单位 LUFS。后三首离 −10 LUFS 还差一截，但推到最大样本满刻度就得停（上游的规则），所以开和关一样。统一音量主要是把太响的歌压下来。
- 自动偏移：合成的击点音乐故意错开 15 ms，五种采样率都量出 −15.2 到 −15.5 ms；随机的音符、错的速度、中途跳拍都判为不可靠，不移动。
- 满负荷混音，10 秒共 960,000 个样本，游戏自己的鼓声、气球、语音加 Hello, Worldooon：

| | 改前：最大 / 削掉的样本 / 被抢走的声音 | 改后 |
| --- | --- | --- |
| 每秒 15.6 下 | 2.41 倍 / 71,493 / 57 | 1.98 倍 / 9,551 / 0 |
| 每秒 15.6 下，双手 | 4.00 倍 / 422,344 / 312 | 1.65 倍 / 6,819 / 0 |
| 每秒 62.5 下 | 3.46 倍 / 311,581 / 628 | 1.85 倍 / 17,429 / 0 |

  改后仍有约 1–2% 的样本被削，与上游一样没有限幅器。
- `song_measure_test`：存取、文件写到一半断电、换了文件、换了 OFFSET、放弃、停止；偏移 A 和建议值不受影响。
- `test.sh`：41 项通过，5 项照旧跳过。`strings.py` 照旧报 1 处「背景 %s」，不是这轮的。相关 10 项用 AddressSanitizer 和 ThreadSanitizer 都通过。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- Vita3K，同一首歌（Tobidaschool 剪到 50 秒）从标题页打到结算，假手指每 100 ms 敲一次，新旧交替跑。改前是 d358663：

| | 改前 1 | 改后 1 | 改前 2 | 改后 2 |
| --- | --- | --- | --- | --- |
| 音乐缺数据 `starved` | 0 | 0 | 0 | 0 |
| `late`，演奏开头 → 结尾 | 1,814 → 4,170 | 1,790 → 3,734 | 1,461 → 3,096 | 1,444 → 2,926 |
| 触摸到鼓声，平均 / 最大 µs | 8,588 / 33,454 | 8,268 / 17,708 | 8,716 / 23,468 | 8,405 / 20,598 |
| 触摸到判定完 | 没有记录 | 3,300 / 21,853 | 没有记录 | 7,754 / 53,670 |
| 触摸到画面 | 没有记录 | 52,351 / 69,853 | 没有记录 | 54,882 / 85,642 |
| 演奏帧数 / 迟到 | 3,191 / 27 | 3,215 / 18 | 3,213 / 64 | 3,205 / 119 |
| 电脑负载（跑完时 1 分钟） | 13 | 15 | 30 | 37 |

  `late` 在模拟器里新旧都一直涨，不能用来判断真机。迟到帧跟着电脑负载走，没有结论；第二次改后的测量在演奏开始前约 4 秒就结束了。另有一次改后的运行因启动时卡了一秒、脚本按错位置而作废。剩余内存 25,600 KB，比改前少 1,024 KB。
- 同一次运行的日志：`AutoOffset … -0.1 ms High … (applied)`；`measured a5.ogg: peak 1.000, -9.8 LUFS, played at 0.98, or 1.00 when songs are not evened out | 49 s of music and its onsets in 5712 ms`。
- 带着存下的结果再启动一次：日志是 `AutoOffset …: -0.1 ms, as measured before (applied)`，没有再解码整首歌。这次没有在 120 秒内打完。
- 截图（主机预览程序画的，不是上游截图）：`round44/auto-offset-*.png`、`round44/loudness-*.png`，中英日各一张。

### 没有验证

- **真机上的一切**：音量是否真的整齐、有没有爆音、触摸延迟、量一首歌要多久、量的时候会不会掉帧。
- 量一首歌的时间在 Vita 上只能估计：两分钟的歌可能要十几到三十几秒，大部分是解码（Vita3K 上量 49 秒的歌用了 5.7 秒，当时电脑很忙）。Vita3K 不报线程用掉的 CPU，日志里那一项是 0，真机才有数。
- 在线歌曲只有 15 秒试听，整首要到过场才量。开着自动校正时第一次可能要等十几秒，可以按 ×。
- 过场等测量的规则（等、不等、按 × 放弃）只在单元测试里走过，没有看过画面。MP3 歌曲的测量和段位的等待只编译过，没有实际跑。

### 安装包

76,071,028 字节，SHA-256 `bc4947619ce7b8d3b951920b3296a72abf276091317f8727dc11ba2d2a9b289a`，比第三十九轮多 11,504 字节。
其中 `eboot.bin` 3,619,269 字节，SHA-256 `1313171a6aa26130cd48a84a67eb0f29bc4f5e64241a6f71f2ba6a8b9aa28d25`。本机 macOS 产的包，Linux 构建机没有用。

## 第四十五轮：上传录像的时间原点（2026-12-25，macOS）

### 问题

- 上游录像的时间从**音乐开头**算：`Runtime/Play/PlayerLane.cs:536` 记录的就是这个时间；`Tests/Finished/EditMode/PracticeTests.cs:125-131` 里 `OFFSET:0.5` 的第一小节在 -0.5 秒。
- 移植版从 **`#START`** 算（`port/src/tja/tja.hpp` 的 `time_ms`），上传前没有换算，差一个谱面的 `OFFSET`。
- 后果：`OFFSET` 不为 0 的谱面，移植版上传的录像在上游里观看或当幽灵会整体错位。成绩按次数计算，不受影响。段位用同一段代码，也受影响。

### 改动

- `game.c` 的 `record_input` 记录时减去 `chart.offset_ms`，与 `chart_song_ms` 的换算相同。判定和计分没有改。

### 验证

- `press_time_test` 新增 `OFFSET:-2` 和 `OFFSET:0.5`：第一个音符晚 5 ms 打，应记 2005 ms 和 -495 ms。改前两者都记 5 ms，30 处失败；改后全部通过。
- 整套测试除 `strings.py` 外通过。`strings.py` 报「背景 %s」与上游文案不同，改前就有，与本轮无关，在 A2 处理。
- `press_time_test`、`dan_play_test`、`online_test` 在 AddressSanitizer 下通过。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；只放 `2 Calibration.tja` 的文件夹曲库 `score=1000230 good=77 max_combo=77`。
- 旁证：可行性研究用移植版的判定重打了 8 份线上录像，时间都要加上 `OFFSET` 才与服务器的成绩一致（分支 `docs/feasibility` 的 `docs/feasibility/B2-ghost.md`）。

### 没有验证

- 没有上传过真实录像，也没有在上游客户端里看过移植版的录像。
- 已经上传或排队的录像改不了：同一个幂等键下正文不能变。

### 安装包

macOS 产包（Linux 构建机当时连不上）：76,059,298 字节，SHA-256 `57b815004df643ca538706158fe3af8530dc6deb37f465e1a18097889b9e2075`；
`eboot.bin` 3,607,717 字节，SHA-256 `22897bf8e53f1d2911602f35949614c8860581a97de19a0e2966c9d534e43b15`。

## 第四十六轮：联机的底层——gRPC 传输与谱面摘要（2026-12-25，macOS）

两样东西都还没有任何画面或玩法在用：没有入口，没有按钮，玩起来和第三十九轮一样。

### 上游依据

| 规则 | 出处 |
| --- | --- |
| 双向流、`authorization: Bearer`、断线原因的分类 | `Assets/OurTaiko/Runtime/Online/GrpcStream.cs:20-158` |
| 远程双人的消息上限 | `Runtime/Remote/RemoteTransport.cs:32, 44` |
| 谱面摘要：规范文本，加 `course` 一行和每个长音符的准确长度 | `Runtime/Core/ChartDigest.cs`、TJAParser v0.24.0 的 `ChartCanonical.cs`、`ChartHash.cs` |
| 每个座位用哪一段谱面 | `Runtime/Core/SeatBlocks.cs` |
| 选项怎样改谱面 | `Runtime/Core/PlayOptions.cs:180-208` |

### 改动

- `grpc_line.c`、`sock.c`、`pb.h`：gRPC 客户端，用 nghttp2 1.72.0（`third_party/nghttp2`，源码没有改，附版本、来源、SHA-256 和完整的 MIT 许可）和已有的 OpenSSL。
  一条线路一个线程，开线路时才有，关掉后线程和内存都不留。证书用游戏已有的 `cacert` 核对。
- `chart_digest.cpp`、`fraction.hpp`：谱面摘要。`tja.cpp` 只在要摘要时（`ParseOptions.exact`）多记几样东西；平时读谱的结果不变。
- `bench_line.c`：只在测试包（`OTPV_BENCH=1`）里，脚本动作 `line <端口> <TLS 端口>` 连本机的假服务器。
- `tests/tja_upstream.py`：照上游源码另写的一份读谱器，用来找移植版读谱与上游的差别。

### 与上游不同

- 摘要取自移植版自己的读谱器，不是另写一份。读法与上游不同的谱面摘要也不同，双方对不上就不能开始，不会打到一半才错位。
- 上游读不了的谱面，移植版照样能玩，但不给摘要，只给原因。
- 上游用 .NET 的 HTTP/2；移植版每 20 秒发一次 PING，10 秒没有回答算断线。

### 发现的读谱差别（第四十七轮已全部改掉）

改这些会改变现有谱面的判定和分数，所以另开了一轮。每一种都单独写成谱面，两边各读一遍确认过。行号：移植版是 `port/src/tja/tja.cpp`，上游是 TJAParser v0.24.0 的 `Runtime/`。

| 写法 | 上游 | 移植版 | 移植版位置 | 上游位置 |
| --- | --- | --- | --- | --- |
| `/* … */` 注释 | 去掉，可以跨行 | 当成谱面内容 | `line()` 1092 | `TjaLines.cs:129-200` |
| `COURSE:Ura`、`COURSE:Edit_x` | 裏譜面 | 鬼 | `course_of` 209 | `SongInfo.cs:83-85` |
| 没有 `#END` 就写下一个 `COURSE:` | 这一段到此结束 | `COURSE:` 这一行也当成音符，遇到下一个 `#START` 才结束，后一段仍算前一个难度 | `line()` 1125 | `TjaLines.cs:66-99` |
| 只用 CR 换行 | 换行 | 整个文件读不出谱面 | `parse()` 1178 | `TjaLines.cs:129, 164` |
| `#START8` | 是 `#START` | 不认 | `line()` 1100 | `TjaLines.cs:75-78` |
| 小数逗号：`BPM:90,5`、`OFFSET:-1,5`、`#BPMCHANGE 90,5`、`#SCROLL 1,5` | 90.5、-1.5、90.5、1.5 | 90、-1、90、1 | `to_double` 131 | `TjaNumber.cs:10` |
| 逗号：`#DELAY 0,5`、`#DELAY 0.5,`、`#MEASURE 3,/4`、`#SUDDEN 2, 1,` | 照常读 | 整条命令不生效 | `whole_double` 161 | `TjaNumber.cs:10` |
| 读不了的 `#SCROLL`（`abc`、`0.8x`、空） | 保持原来的速度 | 变成 1、0.8、1 | `parse_scroll_value` 287 | `TjaParser.cs:93, 1047` |
| `#SCROLL 0.75 0.5i` | 0.75 和 0.5i | 横向 0，纵向 0.750.5 读成 0.75 | 同上 | `TjaParser.cs:89-112` |
| `#SCROLL 0.75 + 0.5i` | 读不了，保持原来的 | 0.75+0.5i | 同上 | 同上 |
| `#SCROLL 1e-1+2i`、`#SCROLL inf` | 0.1+2i、无穷大 | 1-1i、纵向 1 | 同上 | 同上 |
| `#JPOSSCROLL` 有读不了的参数（`1 1 x`、`x 1`、`1 abc 1`） | 整条不生效 | 当成 0 或 1，照样移动 | `command()` 945 | `TjaParser.cs:1079` |
| `#JPOSSCROLL 0.5 100,5 1` | 100.5 | 100 | 同上 | 同上 |
| 行尾的全角空格 | 去掉 | 当成三个空拍，下一小节的节奏被挤歪 | `trim` 110 | `TjaLines.cs:224` |

第一种在真实谱面里有：Fanmade「Black Widow (新版)」魔王写了三段中文注释，移植版把它们当成谱面内容。
**音符从 44.8 秒起晚 0.93 秒，91.2 秒起晚 1.72 秒，120.2 秒起晚 1.93 秒**，121.9 秒还多出一个咚和一个大连打。
把注释去掉再读，时间就对了。这也是第二十五轮「`chartHash` 与服务器不同，原因不明」的原因。

### 验证

- `test.sh`：39 项通过，5 项照旧跳过，1 项失败。失败的是 `strings.py` 的「背景 %s」，改动前就有。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- `grpc_line_test`（普通、AddressSanitizer、ThreadSanitizer）：自带的 Python 假服务器，不需要额外的包。没有 OpenSSL 头文件时会写明原因并跳过，用 `OTPV_OPENSSL` 指定位置。
  开关 50 次、每次三条线路：线程 1 → 4 → 1，打开的文件 5 → 5，内存 115,690 → 115,690 字节，中途最多 290,402。关 60 条线路最慢 5.1 毫秒。
  逐次让内存分配失败：明文 102 次、TLS 118 次，都正常收尾，不留内存。
- 摘要：上游固定的 `v2:` 值全部一致（一个小节的样例，Donkama2000 的四个难度）。`tja_upstream.py` 先与上游固定的 644 个文件的结果核对，全部一致，再拿它比移植版。
  上游的测试谱面大半故意写得很乱：4,288 个问题里 2,740 个一致，1,548 个不同。逐一把上表的写法改成两边都认的写法再比，剩下 6 个文件；逐个看过，也都是上表里的写法。
- 从公开曲库取了 61 首（两个服务器各随机 30 首，加上 Black Widow）的 185 段谱面，算出的 `chartHash` 有 184 段与服务器一致，不同的一段就是 Black Widow。
- 平时读谱的结果：710 个谱面文件，改动前后 `tja_dump --raw` 逐字节相同。
- Vita3K，测试包，连本机的假服务器：明文、TLS、按名字连接、名字不存在、没有人监听、用游戏自己的证书核对（应当被拒，确实被拒）都对。
  明文和 TLS 各两轮、每轮开关 50 次，每轮堆多 800 字节；什么都不做的线程开关 50 次也多 800 字节，所以那是 VitaSDK 的线程留下的。
  用的是没有账号的空存储卡，没有登录。

### 没有验证

- **真机上的一切**：连接、耗时、发热、休眠和断网时的表现，取消域名查询要多久。
- **真实的联机服务器**：没有打开过流。只用公开的 GET 看过 `/api/v2/game/multiplay` 和 `/duo` 的回答。
- `d1:` 摘要的整个值：上游没有固定的样例，没有 .NET 可以跑上游的程序。规范文本那一半有固定值；另一半是照源码写的，长音符长度用 `ScoreDurationTests.cs` 里的数核对过。
- 上游的游戏在 Unity 里跑，固定值出自 .NET。Unity 写小数的位数如果不同，摘要会对不上，要和真实的上游客户端核对。
- 真机上算一次摘要要多久。这台电脑上约 2 毫秒。

### 以后接上玩法时要做

- 联机模式一用上传输，安装包就含有 nghttp2，要把它的 MIT 许可放进包里并让人看得到。现在的包里没有它的代码。

### 安装包

76,079,780 字节，SHA-256 `35caf0c38a85ed1859a88f94c3ede1ecd860304cf3d825e6c12410f4bb52c465`，比第三十九轮多 20,256 字节。
`eboot.bin` 3,627,876 字节，SHA-256 `202fd8e214a8bfe84a87476a3ae06507570cfdda89467dcad2b3b81621574362`。
多出来的几乎都是 `tja.cpp` 里给摘要用的部分。传输和 `chart_digest.cpp` 没有人调用，链接器没有放进包；用上以后代码分别约 93 KB 和 18 KB。

## 第四十七轮：读谱与上游一致（2026-12-25，macOS）

第四十六轮表里的写法全部改成上游的读法，核对时又找到四种，一并改了。没有用到这些写法的谱面，读出来逐字节不变。

### 上游依据

TJAParser v0.24.0 的 `Runtime/`：

| 规则 | 出处 |
| --- | --- |
| 分行、注释、去空白，一行属于哪一类，哪里算一段的开头和结尾 | `TjaLines.cs:66-224` |
| 小数逗号、多余的逗号 | `TjaNumber.cs:10` |
| 难度的名字和数字 | `SongInfo.cs:80-91` |
| `#SCROLL` 的值，读不了时保持原来的 | `TjaParser.cs:89-112, 1048` |
| `#JPOSSCROLL` 有一个参数读不了就整条不要 | `TjaParser.cs:1079` |
| `#MEASURE` 只看前两个数 | `TjaParser.cs:1035-1046` |

### 改动

- `port/src/tja/lines.hpp`（新）：分行、去注释、去空白、判断一行是什么。`tja.cpp` 读谱和 `songlib.cpp` 读歌名用同一份，两边不会再不一样。
- `tja.cpp`：上表其余各条。
- 核对时新找到的四种：`7[　3]` 的方括号里有全角空格；一行音符中间的 `#` 不占拍；`#MEASURE 3/4/8` 算 3/4；超出 int 的整数算读不了（真机的 `long` 是 32 位，原来的结果和电脑上不同）。

其他会读文件的地方也看过：`dan.cpp` 只算谱面文件的 SHA-256，不读内容；`online.cpp` 用服务器给的 JSON；歌词是另外的文件。
`box.def` 上游自己也不去注释（`LocalSongScanner.cs:260-283`），所以没有动。

### 本机成绩

**不会丢，也不会对不上。**

- 本地歌的成绩用「歌名|难度名」作键（FNV-1a），与谱面内容无关。直接改会丢两类：写 `COURSE:Ura` 的（键里的难度从 Oni 变成 Edit），歌名里有注释或两端有全角空格的（歌名变了）。
- 所以键照旧：歌名仍按旧读法取（`title_of_records`），从前当成鬼的裏譜面仍用「歌名|Oni」（`settle_records`）。段位的记录用同一个键，也照旧。
- 同一个文件里 `COURSE:Ura` 写在 `COURSE:Oni` 前面时，从前只列出一个「鬼」，它的成绩归裏譜面；真正的鬼改用「歌名|Edit」，从没有成绩开始。
- 在线歌的键是服务器的编号和难度，不受影响。
- 旧成绩的数值不改。Black Widow 魔王这类从前读错的谱面，旧的最高分是在错的谱面上打的，会一直留着，直到被超过。
- 写在 `/* */` 里的难度从前会列出来，现在不列；它的成绩还在文件里，只是没有地方显示。

缓存：`songs.cache` 的格式号改了，更新后第一次启动会自动重新扫描一次。下载过的在线曲目不用重新下载。

### 与上游不同

- 上游遇到不认识的 `COURSE:`、同一难度同一侧写了两次、`#START` 后面不是 P1/P2，就整首歌都不列（`SongInfo.cs:104-121`）；移植版照样列出能读的部分，不认识的难度当成鬼。
- 上游读不了的 `BPM:`、`OFFSET:`、`LEVEL:`、`#BPMCHANGE`、音符和分歧，移植版跳过或取开头的数字，照样能玩，但不给联机用的摘要。这两条是原来就有的，没有改：改了会让现有的歌从列表里消失。

### 验证

- `chart_reading_test`（新）：117 项全过。同一份测试对着改动前的代码只过 53 项；没过的 64 项包括表里的每一种写法，过的是防止改坏的对照项。
- `tja_upstream.py`：4,288 个问题，不同的从 1,548 个降到 **0**。
  另外随机改坏 1,500 个测试谱面（插入上面各种写法，删行，重复行）：11,014 个问题里 48 个不同，出处的文件都含有不认识的 `COURSE:`，上游整首拒绝，见「与上游不同」。
- 公开曲库：第四十六轮的 61 首 185 段，`chartHash` 全部与服务器一致，包括 Black Widow。另外随机取了 120 首 394 段（每秒最多一次请求），也全部一致。
- 710 个谱面文件，改动前后比 `tja_dump --raw`：328 个逐字节相同，382 个变了，每一个都含有上面的写法（小数逗号 241、`#SCROLL`/`#JPOSSCROLL` 196、注释 159、`COURSE:Ura` 或带 `_` 94、缺 `#END` 57、`#START8` 2、音符中间的 `#` 1，一个文件可以有几种）。真实谱面里变的只有 Black Widow 一首，因为注释；其余是上游生成的测试谱面。
  新取的 120 首里变了 1 首：Ποσειδων(Poseidon) 写了 `#SCROLL 4,2`，49.7 秒处两条小节线从 4 倍速变成 4.2 倍，音符没有变。
- 损坏的文件：没有结尾的注释、嵌套的注释、300 万个字符的一行、空文件、截断的 UTF-8 等，加上 700 个随机改坏的谱面，AddressSanitizer 和 UBSan 没有报告。
- 成绩：用改动前的代码给 68 个谱面文件的每个难度存一个分数，再用改动后的代码读：除了写在注释里的那一个难度，全部还在原来的谱面上。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- `test.sh`：40 项通过，5 项照旧跳过，1 项失败。失败的是 `strings.py` 的「背景 %s」，改动前就有。
- 读谱用时：61 首合计 6.9 → 7.3 毫秒（这台电脑，取最快一次，三轮的中间值）。
- Vita3K，没有账号的空存储卡，游客：旧版代码写的成绩都显示在原来的歌上；`#SCROLL inf`、`-inf`、复数速度的自制谱面能打，不崩溃，无穷大速度的音符不显示。这一次的包比最后的少一处改动（`#MEASURE 3/4/8`）。

### 没有验证

- **真机上的一切**，包括 Black Widow 的音符与音乐是否对得上。
- 旧成绩只用自己写的成绩文件试过，没有用真实玩家的。

### 安装包

76,086,597 字节，SHA-256 `ba4b7f309ed3db678bc47f4ce74e1a1896a8a49da709a3fd66df89538bf564da`，比第四十六轮多 6,817 字节。
`eboot.bin` 3,634,506 字节，SHA-256 `d5ba8617d4e814f4cd11531bf38a608742b4a5651e9cdf544a21a2574f983ab5`。

## 第四十八轮：两条轨道的底层，供幽灵对战与远程双人使用（2026-12-25，macOS）

游戏里看不到任何变化。演奏原来只有一份状态，这一轮把它拆成每座位一份，并让第二个座位可以由录像或远端的敲击来打。**不含同屏双人**：没有第二套按键、2P 加入、双光标、双账号，也没有给它留开关或入口。第二条轨道的画面也还没有。

本分支合入了 `test/first-batch` 和 `feat/replay-reader`（第四十九轮），以下结果都来自合并后的代码。

### 上游依据

- 每条轨道有自己的谱面、选项、判定、分数和表现：`Play/PlayerLane.cs`、`Play/PlayScene.cs:333-361`（`AddLane`）。
- 录像或远端打的轨道，判定偏移是 0，不开 AUTO：`PlayScene.cs:346,359`。幽灵只用标准判定窗口：`Play/PlayMode.cs:18-23`、`Play/GhostMode.cs`。
- 录像先按各自的时刻敲入，再走这一帧的时间，不读玩家的输入：`PlayerLane.cs:255-282`。
- 远程对手的判定落后于画面，落后太多时静音追上：`Core/RemotePlayout.cs`、`PlayerLane.cs:285-315`。
- 幽灵的鼓不出声，做法是音色设为无音：`GhostMode.cs` 的 `Options`。
- 每位玩家自己的难度光标、选项和上次难度：`Scenes/SongSelectManager.cs:480,825`、`Scenes/SceneSwitcher.cs:145`。

### 改动

- `game.h`：新的 `OtpvSeat`，`OtpvGame` 持有两份（`seats[2]`）。判定、敲击、漏判、每帧效果、魂槽、飞行音符、分歧、结尾、结算取数和对应的绘制函数都改收座位。
  - 时钟、暂停、歌词、舞台、彩球、练习、段位仍是共用的；段位、练习和触控鼓只用第一个座位。
- `played`（这一局的偏移和判定窗口）、`auto_play`、`opt_neiro`（音色，含无音）都是每座位一份。音频偏移只有一个，用玩家的：音乐只有一份。
- `recorded`：由外部敲击的座位。判定偏移为 0，用标准窗口，不开 AUTO，不读本机输入，不记录像，不存成绩，也不上传。**现在只有测试会设它。**
- 外部敲击的两个入口（`game_parts.h`），时刻都由调用者给，可以比当前的歌曲时间早，不动另一个座位和共用的时钟：
  - `strike_at(g, seat, ms, is_ka, is_right, silent)`：在 `ms` 敲一下。
  - `advance_to(g, seat, ms, silent)`：把这个座位判定推进到 `ms`，漏判、长音结束和分歧都算到那里。
  - `silent` 为 1 时照样计数，但不出声、不放动画，只更新分数、连段、魂槽和正在打的气球、连打（`PlayerLane.cs:300-315` 的 `ShowRestored`）。远程双人追赶时用。
  - 特效从当前这一帧的时刻开始放，与上游相同（`ChartTime`）。原来是从敲击的时刻算起。
- 开演拆成 `take_settings`、`prepare_notes`、`begin_seat`，每帧拆出 `advance_seat`，结尾拆出 `begin_ending`、`finish_seat`，都可以对任一座位调用。
- `OtpvGame` 在 ARM 编译器下由 1,457,264 字节变为 1,477,152 字节，一个座位 19,864 字节。

### 可行性文档（B1）的更正

以上游源码为准，那份表有几处不对或漏了：

- `ending_crown` 每座位一份，只有结尾的时间共用；`gogo_*`、`cur_bpm` 每座位一份。
- `stage_clear_alpha`、`stage_shade` 每座位一份：上下两条背景各跟各的玩家，只有舞台、观众和舞者跟 1P。
- 漏了 `sel_course`、`diff_ura`、`don_option_*`、`don_result_miss`、`calibration*`。
- `res_ms`、`res_reveal_at`、`res_fuji_at` 和评价提问是共用的。

### 与上游不同

- 两个座位的谱面随机变色现在会相同（同一颗种子）；上游每份谱面各抽一次。幽灵和远程都用对方录好的变色，不受影响。
- 选无音时，气球和彩球的爆裂声也不响；上游只是鼓不响，爆裂声照旧（`PlayerLane.cs:440,623,628`）。这是以前就有的差别，这一轮没有改。

### 验证

全部在 Mac 主机上，另加 Vita3K 一遍。

- 改前（`feat/replay-reader` 的 cd27f1e）与改后对比，**逐像素相同**：
  - `preview.sh` 的 135 张（选曲、选项面板、演奏、结算等）。
  - 自做的谱面打五遍（AUTO、随机敲、乱敲、ドロン加偏移、练习），含连打、气球、彩球、分歧、Go-Go，共 55 张图。另有每帧的状态和每 12 帧一次的整幅画面校验值，也全部相同。
  - 测试自己画的 93 张，含段位道场。
- `seats_test`（新）：两条轨道同时打不同的谱面，每一帧的整个座位都与各自单独打时相同。座位 1 落后 300 毫秒敲入和推进时，每帧前后对比，游戏里除座位 1 以外的内存逐字节不变。
  另把座位 1 的轨道、结尾、两页结算和选项面板画成四张图，座位 0 清空或填满后重画，逐像素不变。
- `replay_test`：13 种谱面、每种 12 局、五种帧长，每种重判四遍：在座位 0；在座位 1，同时玩家在座位 0 用自己的偏移、自定义窗口和按键打；在座位 1 全程静音；在座位 1 落后画面 340 毫秒并间歇静音。良、可、不可、连打、分数、最大连段全部一致，静音时没有声音和特效。
- 故意改坏 53 处（多数是把座位 1 的读写换成座位 0，其余是静音和推进时刻），全部被发现：`replay_test` 18 处、`seats_test` 18 处、两个都发现 13 处、编译不过 2 处、测试卡死后被超时停掉 2 处。
- `test.sh` 全部：52 项通过，5 项跳过（照旧跳过的工具）。AddressSanitizer 和 ThreadSanitizer：相关的 19 项各跑一遍，全部通过。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- Vita3K：TEST PULSE 自动演奏打完一首，结算 1005500、良 131、连打 99、最大连段 131，全程 `refused 0`。

### 没有验证

- **真机没有跑过**。Vita3K 的帧率不能当真机的。
- 第二条轨道没有画面，也没有入口；座位 1 只在测试里打过。
- 两个座位同时演奏时，3D Don、舞台和彩球还是单份的，座位 1 的敲击会影响它们。接画面时要一起处理，清单在下面。

### 下一步要接的地方

- 每帧：幽灵用 `replay_take` + `strike_at`，再 `advance_seat`；远程用 `strike_at` + `advance_to`，**不要**对它调 `advance_seat`（那会直接推进到当前歌曲时间）。
- 远程对手的气球：上游在画面到气球尾时就收掉计数，之后的迟到敲击只计数（`HasLeft`）；现在要等判定推进到那里才收。
- 上游对远程对手还关掉了连段语音、气球声和结尾声（`Muted`），这里只能把鼓设为无音，`strike_at` 的 `silent` 不是用来做这个的。
- `don3d.c` 整个模块是单例，`stage.c` 的 `stage_judged`、`stage_renda_hit`、`StageView` 只认一条轨道。
- `audio_vita.c` 只装一套鼓声（跟第一个座位）。幽灵和远程的鼓都不响，一套够用。
- 彩球：幽灵对战两人打同一个，远程各打各的、按气球画（`Core/Kusudama.cs`、`PlayMode.JoinsSeats`）。现在 `clear_effects` 会把共用的彩球一起清掉，`long_running` 只看自己的谱面。
- `render_play` 的轨道位置是写死的；`song_ahead.c` 一次只读一份谱面；`s_submission` 只等一份成绩。

### 安装包

76,225,361 字节，SHA-256 `7586e38371a588a17da275259e1c16e28bc423dc59f96e2d9152b5b6cd02e14b`，比第四十九轮多 23,715 字节。
其中 `eboot.bin` 3,699,018 字节，SHA-256 `47f385199ee2fa6c1267c381b09e71610eea5a32cf14f2398f7429d5296883d2`。在 macOS 上打的包，Linux 构建机没有用。

## 第四十九轮：幽灵的底层——读录像、重判、取录像（2026-12-25，macOS）

幽灵模式的第 1、2 步。**没有界面，没有对战，游戏里看不到任何变化**：还没有画面调用它们，平时不发请求，也没有多出来的线程。
可行性与后面的步骤见 `docs/feasibility/B2-ghost.md`（在 `b0-feasibility` 分支）。

### 上游依据

上游 502a34d，路径都在 `Assets/OurTaiko/Runtime/` 下。

- 录像格式与限制：`Core/PlayRecord.cs`；上游测试 `Tests/Finished/EditMode/ReplayTests.cs` 的坏录像清单照搬进了测试。
- 重放：`Core/ReplayFeed.cs`（到点就取，保持录像里的先后）、`Play/PlayerLane.cs:266-282`（先放录像的敲击，再走这一帧）、
  `Core/PlaySession.cs:501-504`（判定前先走到敲击的时刻）。
- 选项：`Core/PlayOptions.cs` 的 `ChartModifiers.Apply(chart, record)`。
- 列表与录像：`Online/OnlineClient.Replays.cs`；错误码：`Online/OnlineEndpoint.cs`；歌曲不在、难度不在时的说法：`Scenes/GhostSelectScene.cs` 的 `PrepareAsync`。

### 改动

- `replay.cpp/.h`（新）：边读边查，不先建整棵 JSON。敲击和变色音符各最多 100,000 个，超过就拒绝；一边读一边加大内存，不按文件自称的数量分配。
  时间超过 24 小时、类型不是 0–3、`flipped` 不递增、整数写成小数，都算读不了。版本 1 没有选项，版本 2 必须有。不认识的字段跳过。
- 时间原点：录像从音乐开头算，谱面从 `#START` 算，差一个 OFFSET（在线歌曲用服务器给的），`replay_feed` 负责加上。
- `replay_apply`：从谱面原来的颜色重新算“全部反转”和“随机变色”，所以在 `start_song` 之后调用也对。
- 上传用的录像也改由 `replay.cpp` 写，内容没有变（`online_test` 仍逐字比较）。
- `game.c` 只多一个入口 `strike_at(g, ms, is_ka, is_right)`：按给定时刻响鼓、走到那一刻、判定，不再记录。为此把 `handle_drum_hit` 里判定的部分拆成 `judge_press`。
- `online_replays.cpp/.h`（新）：问一页列表、取一份录像、取一首不在曲库里的歌。每次提问立刻返回，之后看它答了没有；不要了就丢掉，不等。
  - 第一次提问才建线程；最后一次回答后约 30 秒，线程和连接自己离开。
  - 主线程与它之间只用原子变量，没有锁，不占内核信号量。
  - 总时限 10 秒。列表最多收 256 KB，录像 4 MB，歌曲 1 MB。
  - 列表里这个版本玩不了的行跳过；字段类型不对则整页作废。两者都与上游相同。
- `net.cpp` 的回答多了 `code`，即上游的网络错误码；`json.cpp` 多了“只取一个值”和“是不是整数写法”。
- `test.sh` 多三项：`replay_test`、`online_replays_test`、`replays_curl_test`。最后一项要 libcurl 头文件和 openssl，没有就跳过。

### 与上游不同

- 时限：上游单个请求 15 秒，10 秒是选幽灵画面等服务器的时间。这里按任务要求，每个请求都是 10 秒。
- 上游的这些请求带着 1P 的令牌，这里不带：都是公开内容，没有令牌服务器同样回答。
- 上游所有回答的上限都是 64 MB，这里按种类收紧。标题、昵称过长时截断（不会截出半个字）。
- 列表 404 时，上游直接给出“没有列表”的文字，这里给错误码 `HTTP_404`，由以后的画面决定怎么说。
- 上游一次问所有服务器再合并，这里一次问一个；合并留给画面。

### 验证

全部在 Mac 主机上。

- `replay_test`：13 种自做的谱面，每种 12 次随机演奏，写成录像、读回、重判。
  - 覆盖 OFFSET 正负、判定偏移 ±、全部反转、随机变色、连打、气球、彩球、三条分支、Kadon、地雷、Ad-Lib。
  - 每帧 16.7、33.3、100、7、777 毫秒，良、可、不可、连打、分数、最大连段都与原来相同；魂量、每个音符的结果、走的分支也相同。
  - 故意改坏五处（不加 OFFSET、判定前不走时间、按帧的时刻判、不变色、保留判定偏移），测试每次都报错。
  - 坏录像逐条拒绝，再把一份好录像在每个位置截断、换字符。
- `online_replays_test`：665 项。每种错误码、断在中途、超大回答、排队时丢掉、请求途中丢掉、请求途中退出、退出后再启动、线程自己离开再回来。
- `replays_curl_test`：真的 libcurl 对本机上的假网站。断开、没有尽头的回答、解压后 100 MB、不说话的服务器（10.0 秒后超时）、假证书、握手失败、连不上，以及之后恢复。请求途中退出用了 0.5 秒。10 万下敲击的录像从提问到读完 0.14 秒。
- AddressSanitizer（以上三项和 `online_test`）、ThreadSanitizer（后两项和 `online_test`）都通过。
- 用公开接口取了 8 份线上录像在临时目录核对，共 10,868 下敲击，8 首的 OFFSET 都不是 0。良、可、不可、连打、分数、最大连段与服务器记的**全部一致**，三种帧长都是。
  这 8 份都没有变色和分支，也没有打中 Ad-Lib 或地雷。数据已删除，没有进仓库。
- `test.sh` 全部：47 项通过（含 `strings.py`），6 项跳过：5 项是照旧跳过的工具，另一项是 `grpc_line_test`（这台电脑没有 OpenSSL 头文件）。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。

### 没有验证

- **真机和 Vita3K 都没有跑过**：没有画面会调用它们，只确认安装包能编译出来。读一份大录像在 Vita 上要多久、线程占多少内存，都没有量。
- 取消在请求途中约 0.5–1 秒内生效；正在查域名时不能中断。这期间画面不用等，但退出游戏要等它。
- Kadon、地雷、Ad-Lib、分支、变色只证明了“移植版打的，移植版重判一样”，没有和上游的实际结果比过。
- 判定偏移不为 0 的演奏遇到分支时，原来那局按偏移后的时刻选路，重放没有偏移。刚好卡在分界上的一下可能让两者走不同的路。上游也是这样，录像里没有足够的信息可以补救。
- 双人谱的一侧（`p1`、`p2`）：列表和录像都能取，但读谱只会读同难度的第一段，`p2` 的录像现在还不能正确重放，要等对战那一步。

### 安装包

76,201,646 字节，SHA-256 `6237f2b93c13d9ece569121da5cc855a27d54f1252a72b540488fdfa62770d0c`。
其中 `eboot.bin` 3,675,212 字节，SHA-256 `c635a5b6fca14a2606c97ca253a8463129f7a96b18918cb4c454b3a7e8b8df06`。在 macOS 上打的包，Linux 构建机没有用。

## 第五十轮：联机演奏的房间会话（2026-12-25，macOS）

联机演奏的 S2（找服务器、取会话、找曲目）和 M1（房间会话）。**还没有任何画面或演奏调用它，玩家看不到变化**；正式包里没有这部分代码，也没有 nghttp2。

### 上游依据

| 规则 | 出处（`Assets/OurTaiko/Runtime/`） |
| --- | --- |
| 查房间服务器，404、版本太新太旧、网站没有回答各报什么 | `Online/SiteRooms.cs:75-101` |
| 取会话；没有账号、换不到新会话各报什么 | `Online/SiteRooms.cs:47-59` |
| 房间的曲目：房间送来的谱面信息优先，没有才查自己的曲库 | `Online/SiteRooms.cs:116-125` |
| 加入：地址留到 `Forget`，`AUTH_REQUIRED` 换一次会话再试，20 秒没有房间算超时 | `Multi/MultiSession.cs:170-219` |
| 断线：0.5、2、2 秒后各试一次，四种回答不再试，最后都报 `CONNECTION_LOST` | `Multi/MultiSession.cs:227-298` |
| 每 15 秒一次 ping；离开时最多等 2 秒 | `Multi/MultiSession.cs:300-308, 384-394` |
| 服务器推送怎么处理，各种上报 | `Multi/MultiSession.cs:310-381` |
| 消息的字段 | `Multi/Proto/Multiplay.cs` 里的描述 |
| 流的地址、大小上限、保活 | `Multi/MultiTransport.cs:49`，`Online/GrpcStream.cs` |

### 改动

- `site_rooms.h/.cpp`（S2）：`rooms_find`、`rooms_session`、`rooms_song`、`rooms_listed`。路径和协议版本是参数，远程双人（B4）查 `/api/v2/game/duo` 用同一份。
- `room_link.h/.c`：到房间服务器的一条流。B4 可以用 `room_line_options` 得到同样的连接设置，再加自己的回调。`room_link_none.c` 是主机预览用的空壳。
- `multi_wire.h/.c`：消息的编码和解码，不分配内存。坏消息算流坏了；不认识的种类和字段跳过。
- `multi_session.h/.cpp`：状态机，不含线程、时钟和网络。
- `multi.h/.cpp`：给画面和演奏用的接口。从加入到结束有一个房间线程，另有传输自己的一个线程；不在房间时两个都没有。
  游戏线程看房间用三份快照轮换，发消息用固定大小的队列，都不加锁、不分配、不等网络。
- `online.cpp`：给房间取会话、读一首歌的信息；退出时先结束房间，再停网络。
- `pb.h`：字段号 0 算坏消息，和官方 protobuf 一致。
- 测试包脚本动作 `room <端口>`：连本机的假房间服务器。

### 固定成本

| 项目 | 不在房间 | 在房间 | 来源 |
| --- | --- | --- | --- |
| 线程 | 0 | 2 | 数代码 |
| 线程栈 | 0 | 2 × 512 KB | 数代码 |
| 自己的锁和条件变量 | 0 | 0 | 数代码 |
| 系统为线程用的对象 | 0 | 每个线程 1 个事件标志、最多 2 个信号量 | 数 VitaSDK 的 pthread 源码（第四十六轮） |
| 堆 | 0 | 约 88 KB（明文连接） | Vita3K 测量，房间前后相减 |

一份房间快照 10,800 字节。真实服务器用 TLS，堆会更多，这一轮没有在房间里量过。

### 与上游不同

- 只连 `https`；明文只准连本机。上游两种都连。
- 网站请求 15 秒算超时，上游 60 秒。
- 正在加入时可以用 `multi_leave` 放弃，服务器会收到离开的消息。
- 没有账号时直接报 `SIGN_IN_REQUIRED`，不先问网站。登录时没有拿到会话的账号会再取一次；上游报 `SIGN_IN_REQUIRED`。
- 倒计时用本机的单调时钟，从收到房间的一刻起算；上游用系统时间算差值。
- 换账号或登出时离开房间。
- 房间成员最多留 8 个（网站现在是 5 个）；名字和歌名超过 95 字节的截断在完整的字上。

### 验证

- 编解码与官方 protobuf 6.33.6 对照：`.proto` 与上游 `Multiplay.cs` 里的描述一致；随机消息两个方向各 100,000 条，0 条不同（`multi_wire_check.py`）。
  其中一部分固定值留在 `multi_vectors.h`，平时的测试不需要 protobuf；同一个测试把每条消息在每个位置截断和改坏。
- `multi_test`（797 项）：假时钟下的加入、拒绝、超时、换会话、重连的时间、离开、被踢、乱序和重复的推送、曲目、结果；以及线程在任何时刻结束。
- `site_rooms_test`（763 项）：假网站的 404、版本太新太旧、换会话、没有回答、取消、坏 JSON、中途换账号、游戏退出。
- `multi_server_test`（178 项）：真的 TCP 和 TLS 连接，对 `grpc_server.py` 里的假房间：满员、房间不存在、版本不符、被踢、断线后前两次重连失败第三次回来、三次都失败、服务器重启、超过 1 MB 的消息、坏消息、5 人房间、请求途中退出。
- 测试找到并改掉的一个错误：网站还没有回答就放弃加入时，画面会一直停在「正在加入」。
- 以上三个加 `multi_wire_test`、`grpc_line_test`、`online_test`、`presence_test`：AddressSanitizer 和 ThreadSanitizer 都没有报告。
- `test.sh` 全套：52 项通过，5 项照旧跳过，0 项失败。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- Vita3K，测试包，没有账号的空存储卡，连本机的假房间服务器：加入、5 人房间、服务器重启后回来、900 KB 的谱面信息、离开都对；任意时刻结束 50 次，堆多 1,592 字节。
  游戏线程看一次、取一次、发一次平均 1 微秒，最多 806 微秒（电脑负载约 30）。加入房间的那一次调用要 30–43 毫秒，因为要建线程：什么都不做的 512 KB 线程在同一次运行里也要 39–54 毫秒。

### 没有验证

- **真机上的一切**，包括加入那一刻建线程要多久、无线网络断开和休眠。
- **真实的房间服务器**：没有打开过流，也没有用过任何账号。只用公开的 GET 看过 `/api/v2/game/multiplay` 的回答。
- 与真实的上游客户端同在一个房间。
- Vita 上用 TLS 连房间：只在主机上试过；第四十六轮在 Vita3K 试过 TLS 传输本身。

### 安装包

76,204,153 字节，SHA-256 `e247c4970542147c7cf63673090eb05cf6d1c42f3c69b8c3fed9df7dcb2bc10a`，比第一批总安装包多 2,944 字节。
`eboot.bin` 3,677,071 字节，SHA-256 `e0b81005a8ac5a2746432cbe719fc4950084a8ed450a332055a937c6ec996b44`。
在 macOS 上打的包。多出来的是 `online.cpp` 里的几个函数；联机画面接上以后，nghttp2 的 MIT 许可要一起放进包里。

## 第五十一轮：远程双人的对时与播出（2026-12-25，macOS）

B4 的 R2。只有逻辑：没有入口、画面和网络连接，还没有人调用，玩起来和第一批总安装包一样。

### 上游依据

路径省略 `Assets/OurTaiko/Runtime/`。

| 规则 | 数值 | 出处 |
| --- | --- | --- |
| 时钟差：最近 32 次往返里最快 4 次的平均，满 5 次可用 | 32 / 4 / 5 | `Remote/RemoteClock.cs:16, 18, 32, 47-52` |
| 问时间：前 8 次每 0.2 秒，之后每秒；每 0.1 秒看一次；6 秒没有消息算断线，一次停顿最多计 0.5 秒 | | `Remote/RemoteMessages.cs:12, 13, 18`，`Remote/LiveConnection.cs:17, 39, 137-162` |
| 反馈延迟：第 95 百分位加 34 毫秒，限制在 250 到 400；不足 5 批时用上一首的，最多带 200 个 | | `Remote/RemoteDelay.cs:26-29, 52, 66-75, 88-93` |
| 收批次：可乱序、可重复，超前 4,096 批以上不要，没有缺口的才算收齐 | 4096 | `Core/RemoteInputs.cs:15, 34-56` |
| 播出：落后 0.25 秒以内最快 2 倍速追，超过就静默追平，每帧最多 256 下 | | `Core/RemotePlayout.cs:20-23, 49-93` |
| 发批次：每批最多 256 下，没有敲击时每 0.095 秒报一次进度，结束消息每 2 秒重发 | | `Remote/RemoteLink.cs:18-21, 142-217` |
| 哪些批次能用来量延迟；续接时重发 | | `RemoteLink.cs:236-298, 300-304, 340-342` |
| 约定开始：换算一次就不再动；剩余时间不少于「准备时间 − 1 秒」才答应；准备时间向上取整到毫秒 | | `RemoteLink.cs:113, 256-264`，`Play/RemoteMode.cs:23, 114, 121` |

### 改动

- `remote_clock.c`：对时，以及什么时候问、什么时候算断线。网络线程写，其他线程不用锁就能读。
- `remote_drum.c`：对方的批次、播出，自己的鼓怎样分批、重发。
- `remote_timing.c`：反馈延迟，和一局的时间：开始时刻、断线期间的批次不量延迟。
- 三个文件都没有自己的线程和时钟，时间由调用者给；编成单独的库 `remote_timing`，没有人调用就不进安装包。

### 怎样接（R3、R4）

所有本机时间都用 `grpc_now()`，它和主循环的 `told_us` 是同一个时钟。

**R3 会话**

1. 一个会话一个 `RemoteClock`，一条线路一个 `RemotePings`，都只在网络线程里写：
   - `work`：`remote_pings_work` 返回 `REMOTE_ASK` 就发 `ClockPing{remote_clock_next_id}`，返回 `REMOTE_SILENT` 就 `grpc_lose_here`。
   - `leaving`：写出的是 `ClockPing` 时调 `remote_clock_sent`。
   - `arrived`：每条消息都调 `remote_pings_heard`；是 `ClockPong` 就调 `remote_clock_answered` 并返回 1。
2. 旧线路完全结束以后才开新的，中间调 `remote_clock_forget` 和 `remote_pings_make`。两条线路不能同时写一个时钟。
3. 每局一个 `RemoteTiming`。换下一首前用 `remote_delay_measured` 取出测量，交给下一个 `remote_timing_make`。
4. `remote_clock_ready` 之后才发 `Loaded`，`lead_ms` 用 `remote_lead_ms`。收到 `StartPlay` 调 `remote_timing_start`，房间进入 PLAYING 调 `remote_timing_agreed`。
5. 房间每次更新都调 `remote_timing_partner_up`；自己断线调 `remote_timing_line_lost`。
6. 对方的 `InputBatch` 先核对 `match_id`，再调 `remote_timing_batch`；`REMOTE_NO_MEMORY` 时断开续接，`have_batch` 填 `partner.last_batch`。`PartnerFinish` 调 `remote_inputs_end`。
7. 每帧，双方已同意并且在线时：`remote_own_batch` 调到返回 0，每批都发；再问 `remote_own_finish_due`。续接后先 `remote_own_resumed`，用 `remote_own_again` 重发，再发新的。

**R4 演奏**

1. 开始：`remote_timing_in_time` 决定 `StartAnswer.ok`；起点是 `remote_timing_song_ms(now, chart.offset_ms)`。
2. 对方座位 `remote_playout_make(&p, &t.partner, remote_timing_delay_sec(&t, now), chart.offset_ms)`。时间原点的换算在里面，给出的毫秒从 `#START` 算，可以直接交给 `strike_at`。
3. 每帧的顺序照上游（`Play/PlayScene.cs:485-503`）：

```c
remote_timing_follow(&t, &p, now);
/* 判定自己的座位 */
remote_playout_frame(&p, song_ms);
while (remote_playout_take(&p, &at_ms, &is_ka, &is_right)) strike_at(g, partner, at_ms, is_ka, is_right, p.silent);
if (p.advances) advance_to(g, partner, p.advance_ms, p.restored);
if (p.restored) /* 直接显示现在的分数、连击、魂槽，不放动画 */;
remote_own_report(&t.own, inputs, input_count, progress_ms, now);
```

4. `p.silent` 为 1 时，这一下不出声也不放动画。
5. 对方的座位要设 `recorded`（第四十八轮），判定校准因此是 0。`remote_playout_test` 就是这样打第二个座位的。
6. `progress_ms` 是「到此为止的敲击都已给出」，从音乐开头算，扣掉判定校准：以后的敲击不会早于它。

### 与上游不同

- 敲击时刻不是有限数的批次整批不收。上游会收下，然后永远停在那一下。
- 最多记 64 个没有回答的询问；上游不限。6 秒没有消息就断线，正常到不了。
- 1,024 批没有得到应答时先不再发，等应答；上游继续发。敲击不会丢。
- 每人最多 100,000 下，这是协议的上限。
- 结束时刻不是数时，用已收齐的时刻。
- 本机时钟倒退时，问时间从新的时刻接着算。上游的时钟不会倒退。

### 验证

**上游测试**

| 上游 | 移植版 |
| --- | --- |
| `RemoteTimingTests` 5 项 | 全部照搬，`remote_timing_test`，同名 |
| `RemotePlayoutTests.ItCountsAsTheWholeRecordDoes`，7 种线路 × 4 局 × 4 种帧长 | `remote_playout_test`，用游戏自己的判定；另加 16.7、33、100 毫秒，和 `OFFSET:-1.25` 再来一遍 |
| `AnInputJudgedOutOfOrderKeepsItsPlace`、`WhatHasNotArrivedIsNotAMiss`、`APartnerWhoLeftStopsWhereTheirDrumDid` | `remote_playout_test` |
| `ALateBatchIsShownInOrder…`、`AJitterOfAFewFrames…`、`TheDelayFollowsTheLeadIn…` | `remote_timing_test`；只查播出，不经过判定 |
| `AKusudamaShownAsABalloonCountsAsAKusudama` | `second_seat_test`（第六十一轮搬的），36 种组合 |
| `TheDigestIsTheChartAsItIsPlayed` | **没有搬**：考的是摘要，第四十六轮的 `chart_digest_test` 查过选项和翻转 |
| `RemoteSessionTests` 里与时间、批次有关的：开始时刻、自己的鼓、断线不量延迟、结束重发、离开、续接补发、静默断线 | `remote_timing_test`，会话那一半由测试代替；其余属于 R3 |

随机的伙伴和线路照上游的 `RemoteTrialPartner`、`RemoteTrialNetwork` 生成，但随机数不同，所以不是同一批敲击。

**直接对照上游源码**：本机 Unity 带有 .NET 8。`tests/remote_upstream.py` 编译上游的 C#，把同一批随机步骤交给两边，浮点数逐位比较。

| 内容 | 步骤 | 比较的值 | 不同 |
| --- | --- | --- | --- |
| 时钟 | 70,034 | 143,203 | 0 |
| 问时间与静默 | 62,489 | 81,444 | 0 |
| 反馈延迟 | 73,587 | 158,461 | 0 |
| 批次与播出 | 413,347 | 1,898,546 | 0 |
| 一整局的 `RemoteLink` | 533,830 | 1,463,649 | 0 |

- 上游的类原样编译，只改一处：`LiveConnection` 里的 `Task.Delay` 换成由脚本给的节拍。会话、演奏判定、日志用替身。
- 故意改错移植版的 10 个常量或判断，每一个都查得出来。
- 「问时间」有一次报了 19 步不同，原因在对照程序：第一个节拍会在另一个线程里跑，脚本没有等它。同样的脚本，修正前不到 40 次就出现 2 次，修正后 100 次都一致。移植版自己每次的回答都相同。

**另加**

- 400 局随机的鼓，共 593,761 下，各用 6 种帧长（16.7、33、100、16.67、310 毫秒和随机）：每下恰好一次，顺序不变，不早于「画面时刻 − 延迟」，各种帧长的结果逐字节相同。随机帧长里有时钟倒退。
- 时钟每秒差百万分之一百、单程 20 到 80 毫秒的抖动、丢一成回答，半小时：最多错 7.24 毫秒。主要来自往返两个方向不对称，上游的算法也一样。
- 开机 30 天后换算，误差小于 0.005 毫秒；23 小时长的歌，播出误差小于百万分之一毫秒。
- 服务器时钟重来、时刻是 NaN 或无穷大、10 万下、超前太多的批次。
- 一个线程写时钟、另一个线程读：ThreadSanitizer 没有报告。两个新测试的 AddressSanitizer 也没有报告。
- `test.sh`：50 项通过，5 项照旧跳过，没有失败。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。

**耗时和内存**

- 两边每秒各 20 下、共 2 分钟，每帧发、收、播出合计平均 0.042 微秒，最慢 2.0 微秒；处理一次对时回答 0.086 微秒。在这台电脑上测，当时负载约 40，不代表真机。
- 真机上的大小：代码 5,535 字节；`RemoteClock` 1,568，`RemoteTiming` 3,440，`RemotePlayout` 96 字节。每局开始时另取 221,184 字节。
- 演奏中不再取内存：每人 4,096 下、4,096 批以内都够。超过时翻倍一次；批次乱序到达时每批取一次，正常的服务器按顺序转发，不会发生。

### 没有验证

- **真机上的一切**，包括耗时。
- 真实的服务器和公网。
- 上游在 Unity 里用 Mono 或 IL2CPP 跑，这里用的是 .NET 8。
- 接到第二个座位以后的样子：B1 和录像的分支还没有合进来，测试里用的是写法相同的替身。

### 安装包

76,201,209 字节，SHA-256 `b6a2de2103a01fd1b98ccf012e27e22f93942a0644caed1d6710ea1d61f5e159`。
`eboot.bin` 3,674,360 字节，SHA-256 `8560296c73af82da65af3c14f86587ceab64e75735d5aa9087156f85decf2bf5`，与第一批总安装包的完全相同：新代码没有人调用，没有放进包。

## 第五十二轮：联机画面的零件（2026-12-25，macOS）

只做零件：没有网络，没有房间逻辑，没有完整画面，正式游戏里没有任何入口能走到。游戏里目前没有代码调用 `room_parts.c`，留给联机、远程双人、世界模式的画面用。

### 上游依据

| 零件 | 出处（`Assets/OurTaiko/Runtime/`） |
| --- | --- |
| 颜色、板子、焦点框、焦点移动、头像、难度图标 | `Scenes/PlateUi.cs:27-30, 73-141, 164-262, 274-283` |
| 房间号键盘，5 位 | `Scenes/RoomCodePad.cs:15, 28-43, 67-92` |
| 菜单的三块板子 | `Scenes/MultiRoomScene.Build.cs:88-105`，`PlateUi.cs:207-219` |
| 成员牌和牌上的状态、踢人按钮、图章气泡 | `Scenes/MultiRoomScene.Build.cs:136-142, 160-226` |
| 选曲旁边的成员行 | `Multi/MultiPickViews.cs:15-96` |
| 图章列表（房间里、选曲上面） | `Scenes/MultiRoomScene.Build.cs:286-299`，`Multi/MultiPickViews.cs:121-139` |
| 提示条 | `Multi/MultiDirector.cs:28, 406-410, 512-519`，`Remote/RemoteDirector.cs:27, 372-378, 384-433, 505-524` |
| 再按一次才做，3 秒内 | `Scenes/MultiRoomScene.cs:287-294` |
| 确认框 | `World/Hall/WorldLobbyScene.Build.cs:20, 202-210, 508-515` |
| 图的边框 | `DefaultSkin/Graphics/multi/*.png.meta` 的 `spriteBorder` |

联机和远程双人没有确认框，都是「再按一次」；上游只有世界模式有带「返回 / 确定」两块板子的框（屏蔽玩家）。两种都做了。

### 改动

- `plates.c/.h`：板子和焦点。画面每帧先放板子，再定焦点，再收按键；画的时候按放好的位置画。
- `room_parts.c/.h`：键盘、成员牌、成员行、图章、提示条、「再按一次」、确认框，和它们要的图。成员用一个普通的结构 `RoomMember` 传入，不依赖协议。
- `room_gallery.c/.h`：陈列画面，七页。只在主机工具和 `OTPV_BENCH` 版里编译；正式版的 ELF 里没有 `room_gallery` 符号。`bench.txt` 多一个动作 `gallery <页> <状态> <语言>`。
- `prompts.c`（结算的评价板）改用 `plates.c` 的画法，`panel.c` 多一个 `panel_text_height`。预览的 135 张图改动前后逐字节相同。
- 文字在 `port/app/i18n/rooms.csv`，译文取自上游的 `Multi.csv`、`World.csv`、`Common.csv`。陈列画面用到的几条，以后的画面会用同一句。

坐标照移植版已有的做法：1920×1080 的数值直接写，画时乘 0.5，纵向加 2（`draw.h` 的 `DSX`/`DSY`）。

按键（`PlateUi.ReadKeys`）：× 返回；○ 或 START 按下；上下换行，停在两端；左右或 L/R 按放置顺序走，两端相接。手指点哪块就按哪块，叠着时取上面的。

### 贴图

| 图 | 大小 | 显存（字节） |
| --- | --- | --- |
| panel、plate | 96×96 | 各 36,864，原来就有 |
| focus | 120×120 | 57,600，原来就有 |
| inset | 32×32 | 4,096 |
| disc、mark | 64×64 | 各 16,384 |
| bubble | 60×66 | 15,840 |
| check、wait、offline、open、lock | 32×32 | 各 4,096 |
| crown_host | 36×32 | 4,608 |
| stamps/0–15 | 80×80 | 各 25,600，共 409,600 |
| `game/lane/lane_difficulty.png` | 132×672 | 354,816，原来就有，演奏也用 |

一共 30 张 973,536 字节；新打包 26 张 487,392 字节。数字是宽×高×4，没有算显存的对齐。
每人的头像另外 47×47（牌）或 24×24（行）。背景图、绶带、时钟、另外三个皇冠没有零件用，没有打包。

`room_parts_ready()` 每帧问一次，图由读图的线程读和解，全部到了返回 1；头像走 `pictures.cpp` 自己的线程。

### 与上游不同

- 放不下的文字按比例缩小；上游只压窄（`SkinUi.Squeeze`）。四十个 W 的名字因此很小，几乎看不清，但不出牌子。
- 键盘没有「粘贴」（`RoomCodePad.cs:91`）：VitaSDK 只有剪贴板模块的编号，没有可以调用的函数声明。面板因此矮 60，中心从 530 移到 500；键的位置不变。
- 没有实体键盘直接打数字、退格（`RoomCodePad.cs:54-64`）。
- 没有选难度的人，上游画一块写着难度名（空）的灰板；这里就是一块灰板。上游对皮肤没有图标的难度会写出名字，这里没有，因为房间只有五种难度。
- 头像在这里收文件路径，不收网址：下载由以后的画面做。上游的头像图是 128，这里按画出来的大小缩好。
- 其余 19 个可按的位置和大小由测试逐个对照上游的数值，全部相同。

### 验证

- `room_parts_test`（新）全过：焦点移动、两端、没有上下行、关掉的板子、换状态后焦点回到哪里；手指按到边上一个像素内外、按在缝里、叠着的两块；键盘输入满 5 位后再按、删除、没输满就按确定、× 清空；踢人和退出的两次确认；图章选择和取消；确认框的是、否、×。
  每种语言把每块板子、1 到 8 位成员乘每种状态乘最长名字的牌、成员行、16 个图章、6 种提示条单独画出来，看有没有像素出界：0 处。另放一个故意不缩的长文字，确认测试看得出来。
- 19 个控件的中心和大小与上游数值逐个相同（测试里的 `places`，写有出处）。
- 整套 `test.sh`：49 项通过，5 项照旧跳过，0 项失败。`room_parts_test`、`friends_test`、`result_test` 的 AddressSanitizer 和 `room_parts_test`、`friends_test` 的 ThreadSanitizer 通过。
- `strings.py --check`：530 条，0 错。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- Vita3K，`OTPV_BENCH` 版，`gallery` 动作：成员牌、图章、键盘、确认框、成员行都看得到，按键和 `touch` 都有反应（点 1、5、9，再走到「<」按下，剩 15）。截图 `round52/vita3k_parts.png`。
  贴图占用从 29,286 KB 到 30,248 KB，多 962 KB，读自程序自己的日志；其中 347 KB 是演奏本来就用的难度图标。Entry 和陈列画面期间日志记下的 194 帧里，主线程都没有读文件或解图（`files=0/0 decode=0/0`）；日志只记超过 5 毫秒或 64 KB 的帧。模拟器的帧时间不作结论。

其余截图是主机软件渲染的，不是上游的：`round52/host_*.png`。安装包由 b34ddab 的源码产出，之后只改了 `OTPV_BENCH` 版才编译的一处和文档。

### 没有验证

- **真机上的一切**：触摸命中的手感、字的清晰度、帧时间。
- 真的房间：没有接网络，成员都是陈列画面里写死的。
- 真实的头像文件，只用自己生成的一张 PNG 试过。
- 远程双人的座位牌（`RemoteRoomScene.Build.cs:328-345`）、演奏中的成员计分牌（`Play/MultiHudView.cs`）没有做：前者只有远程双人用，后者属于演奏画面。

### 安装包

76,305,126 字节，SHA-256 `413a7341b52de2ca84590c85ac6f99dfb1ecfa7bce42db0c5e97aed18139b2ae`，比第一批合并包（76,201,209）多 103,917 字节，其中 `pictures.pak` 压缩后多 94,353。
`eboot.bin` 3,684,419 字节，SHA-256 `df4836e9cd604341d28a30d036d1e7c1e79b8f41ab0b466eef6b11601bb86341`，多 10,059 字节。

## 第五十三轮：幽灵的选择画面和结果板（2026-12-25，macOS）

幽灵模式的第 3 步。**游戏里没有任何入口**：对战还没有做，Entry 不显示幽灵板。只有测试和测试包的 `ghost` 动作能打开这个画面。

### 上游依据

上游 502a34d，路径都在 `Assets/OurTaiko/Runtime/` 下。

- 流程：`Scenes/GhostSelectScene.cs`。一屏 5 行（38 行）、等服务器 10 秒（36）、返回（219–239）、翻页与提前取下一页（267、424–460）、
  打完回到原位置（280–314）、准备录像与谱面（320–389）、每种提示（374–389、462–482）。
- 画法：`Scenes/GhostSelectScene.Build.cs` 与 `UI/PlateUi.cs`。文案：`Localization/Strings/Play.csv` 的 `ghostSelect.*`、`ghostResult.*`。

坐标逐个照抄（1920×1080，圆点为中心）。画面与上游源码的数值对照：

| 部分 | 数值 | 上游行号（Build.cs） |
| --- | --- | --- |
| 标题、标题栏 | 图标 112 @ (92,76)，字 58 @ (164,74)；栏 1800×100 @ (960,196)，字 42 / 右侧 34 | 17–23、46–53 |
| 服务器板 | 520×340，间隔 580，y 520；内框 464×110；名字 42、条数 34 | 72–93 |
| 分类板 | 400×124，间隔 424，四列；超过 12 块时 330 宽、五列；行距 146，首行 y 340 | 97–116 |
| 录像行 | 1700×110，首行 y 304，行距 118；名字 32、日期 22、歌名 34、分数 38、判定 26 | 120–157 |
| 返回、上一页、下一页 | 300×92，y 950，x 210 / 760 / 1160；页码 36 @ (960,948) | 56、135–138 |
| 提示栏 | 1300×84，y 800（服务器）、560（空列表）、866（列表下方） | 59–64、139 |
| 结果板 | 1700×700；两行 1620×106，y 430 与 556，胜者在上；分数 46；「确定」320×92 @ (960,800) | 161–205 |

### 改动

- `ghost_select.c/.h`（新）：服务器 → 分类（含「全部」）→ 录像列表 → 准备，以及结果板。按键：方向键、摇杆、L、R 移动，○ 或 START 确定，× 返回上一层；触摸点哪块就是哪块。
- 数据全部来自 `online_replays`。主线程只问“答了没有”，不读卡，不等网络。离开画面时，没答完的请求全部丢掉。
- 结果板只比分数：高的一方 WIN，相同则双方 DRAW、名次都是 1。成绩由调用者给（`ghost_select_show`）。
- `OtpvFolder` 多了 `server` 和 `category`（服务器的分类编号）。
  **歌曲缓存的格式号没有变，也不用变**：扫描缓存只存 `OtpvSongEntry`，它没有改；在线曲库缓存的是服务器原来的 JSON，里面本来就有编号，每次启动重新生成文件夹。旧缓存可以直接用。
- `screens.txt` 加了这个画面的 17 张图；安装包多带 `ghost/` 和 `multi/` 的 6 张，都存成一半大小。Entry 的两张幽灵板图不放进包（`GHOST_UNUSED`），做入口时再放。
- 在线状态：这个画面算“选歌中”，同上游 `PresenceTracker.cs:51-54`。
- 测试包多一个动作 `ghost [<分数> <分数>]`（`bench_vita.h`），正式包里没有。

### 对战一步怎么接

1. 设好 `ghost_battle_begin`。选好并准备完后，画面把 `GhostMatch` 交给它：
   `record`（录像）、`song`（歌曲条目的副本）、`song_at`（在 `g->songs` 里的位置，不在曲库里是 -1）、`course` 和 `side`（双方打的那一段）、`nickname`、`score_id`、`server`、`score`。
   返回 1 表示接下了，之后用 `ghost_match_free` 释放；返回 0 时画面显示“无法开始对战。”。现在它是空的，所以选了总是这句话。
2. `song_at` 为 -1 时要用 `match->song` 演奏，像段位那样从 `song_played(g)` 给出去。谱面和音频**还没有下载**，照平常的加载去取。
3. 读谱后对幽灵的座位调用 `replay_apply`、`replay_feed`；`side` 为 2 时要靠 `b2-sides` 分支选对那一段。
4. 过场合上之前，这个画面还能照常画；合上以后调用 `ghost_select_leave(g)`，贴图和列表才归还。
5. 打完：填好 `GhostOutcome`，`ghost_select_show(&o)`，再 `switch_scene(g, OTPV_SCREEN_GHOST_SELECT)`。中途放弃就不调用 `ghost_select_show`，画面从服务器一层开始。
6. 最后才加 Entry 的板子（从 `GHOST_UNUSED` 去掉那两张图），以及演奏时的在线状态 `ghost`。

### 与上游不同

- 回到原位置：焦点落在选过的那一条上。上游在板子建好之前就要求焦点，结果落在该页第一条；「全部」在结果板关掉之前已经取完时，上游不会回到原来那页，这里会。
- 原来那一页取不到、玩家又去了别的分类时，不再翻那个分类的页；上游会翻。
- 请求在这里一个接一个地答，所以从列表返回时会丢掉该分类没答完的那一页，再进去重新问；「全部」的第一页除外，服务器板上的条数要用它。
- 曲库里双人谱每个难度只留一侧。选到另一侧的录像时，多向服务器问一次这首歌。
- 准备只取录像和歌曲信息，不下载谱面文件和音频；上游此时也只登记歌曲。
- 太长的名字和歌名等比缩小，上游是压扁（全局决定）。四位数的判定、最大连段、连打放不下时整行一起缩小；上游会压到旁边的王冠。
- 没有歌的分类不显示，因为曲库本来就不建空文件夹。一台服务器最多显示 20 块。
- 底部一行写的是 Vita 的按键。

### 验证

全部在 Mac 上：主机测试，另加一次 Vita3K。

- `ghost_select_test`（新）：398 项，对着自制的假网站。
  - 焦点与翻页、提前取下一页、同一条录像出现两次、快速返回时丢掉请求、迟到的回答、空列表、缺字段、不是 JSON、404、超时。
  - 每种准备失败的提示；准备期间按键和触摸都不起作用；准备期间曲库换了，交出去的位置仍然正确。
  - 胜、负、平；打完回到原来的分类、页和那一条；那一条不在了、分类没了、页取不到。
  - 每张截图都检查文字不出画面、互不重叠。中、英、日三种语言都跑过。
  - 名字、录像、分数全部自制。
- 截图（主机渲染，三种语言）：`round53/views.png` 每一层和最长的名字；`round53/messages.png` 各种提示；`round53/results.png` 胜、负、平和最长的名字。
- 故意去掉“曲库换了”和“页取不到”两处修正，测试会报错。
- AddressSanitizer 与 ThreadSanitizer：`ghost_select_test`、`online_replays_test`、`online_test`、`scan_test`、`friends_test`、`modes_test` 都通过。
- `test.sh` 全部：52 项通过（含 `strings.py` 和 `grpc_line_test`），5 项是照旧跳过的工具，没有失败。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- 贴图（主机，按实际尺寸计）：这个画面自己的图 2,815 KB。Entry 在进入前 19,441 KB，离开后 19,441 KB，**全部归还**。
- Vita3K（测试包，没有账号，用公开的真实列表，没有给录像列表截图）：每一层、返回、结果板都走了一遍。
  日志里的贴图总量：Entry 29,706 KB → 本画面 11,995 KB → 回到 Entry 29,286 KB → 结果板 11,575 KB → 回到 Entry 29,286 KB。换场时最长一帧 63 毫秒。
  这次用的测试包比最终代码早一步：之后只改了上面“曲库换了”和“页取不到”两处，没有再跑模拟器。

### 没有验证

- **真机没有跑过。** 触摸、帧率、换场时间、真机上的贴图占用都不知道。
- 真的录像只在 Vita3K 里列出过，没有选过；选中之后的每一步只在主机上对着假网站测过。
- 对战没有做，`ghost_battle_begin` 只有测试里的替身接过。
- 没有和上游程序的画面并排比过，只对了源码里的数值。
- 服务器很多页时，回到很后面的一条只能回到已取到的最后一页（与上游相同）。

### 安装包

76,675,126 字节，SHA-256 `8662cce21c6f05bfaafb590b7061e6e46fd892ee054c994ee9f949438e4af41e`。
其中 `eboot.bin` 3,711,329 字节，SHA-256 `2bbe1336e8649b48a9242b9cb67c52c0de116618ec84c5499f9680e0e20ef8ef`。在 macOS 上打的包，Linux 构建机没有用。

## 第五十四轮：同一难度的 1P、2P 两侧谱面（2026-12-25，macOS）

幽灵对战和远程双人要读指定的一侧。这一轮只做读取和对应关系，没有画面、按键或入口，也没有做同屏双人。单人演奏读到的谱面不变。

### 上游依据

| 规则 | 出处（`Assets/OurTaiko/Runtime/`） |
| --- | --- |
| 一个人时，1P 依次找单人、P1；2P 依次找单人、P2、P1 | `Core/SeatBlocks.cs:24-27` |
| 两个人时，1P 依次找 P1、单人；2P 依次找 P2、单人、P1 | `Core/SeatBlocks.cs:20-23` |
| 1P 从不退到 P2；一段也没有就是没有这个难度 | `Core/SeatBlocks.cs:34-39`、`Tests/Finished/EditMode/ChartSideTests.cs` |
| 指名读一侧时只读那一侧，没有就报错，不退回别的 | `Core/SongDefinition.cs:121` |
| 幽灵对战的两条轨都用录像那一段 | `Scenes/PlayRequest.cs:151-156`、`Play/GhostMode.cs:70` |
| 远程双人每个座位用双方说好的那一段；自己这段按「两个人」的顺序选 | `Scenes/PlayRequest.cs:157-162`、`Remote/RemoteSession.cs:231-239` |
| 在线谱面的 `COURSE`、`LEVEL`、`OFFSET` 用服务器列出的 | `Online/PlayableTja.cs:56-65` |
| 成绩交给所打的那一段 | `Scenes/ResultScene.cs:245`、`Play/PlayScene.cs:645` |

### 改动

- `port/src/tja/tja.cpp`：`ParseOptions.sides` 打开时，每个难度的单人、P1、P2 各留一段；不打开时和从前一样只留单人演奏的那段。座位的选择顺序在 `seat_side`，只此一份。
- `songlib.cpp`：新函数 `songlib_load_side(歌, 难度位置, 侧别, 谱面)`，侧别 0 单人、1 P1、2 P2，没有那一段就返回 0。`songlib_load_chart` 不变。
- `chart_digest.cpp`：可以直接指定侧别（`side`），可以带上服务器列出的星数（`level`）。给了服务器的 `OFFSET` 就算在线谱面，难度名写标准的（`COURSE:ura` 写成 `Edit`），这样才和电脑版算出的 `d1:` 摘要相同。
- `online.cpp`：下载歌曲时，把服务器列出的每一侧都记进这首歌的记录（多一项 `sides`，原来的 `blocks` 不变）。
  `online_song_blocks` 取出它们，`online_seat_block` 按座位选。`OnlinePlay.side` 说明打的是哪一侧，成绩和 `chartHash` 就用那一侧的；是 0 时和从前一样。
- `tja_dump --sides`、`tja_golden.py --served`：对照工具也能核对 P1、P2。

`songlib_load_side`、`online_song_blocks`、`online_seat_block`、摘要的 `side` 和 `level` 现在只有测试在用，等幽灵和远程接上。

### 幽灵和远程怎样取对应的一侧

- **幽灵**：录像列表里的 `side`（0、1、2）直接交给 `songlib_load_side`，两条轨读同一段。返回 0 就是歌已经变了，照上游提示「REPLAY_OUTDATED」。交成绩时把同一个值写进 `OnlinePlay.side`。
- **远程**：先 `online_prepare`，再 `online_song_blocks`，用 `online_seat_block(…, 自己的座位, 1)` 选出自己那段，把它的 `side`、`id`、`hash`、`level` 发给对方。对方那段用收到的 `side`。
  两条轨各用 `songlib_load_side` 读一次，各算一次摘要；摘要的 `side`、`level`、`offset_sec` 都填上。只剩一个人时最后一个参数是 0。
- 下载之前要列难度时：单人歌单里这个难度的 `side` 是 2，说明只有 P2 段，1P 不能选；其余 1P、2P 都能选。
- `online_song_blocks`、`songlib_load_side` 和摘要都读存储卡或花时间，不要在主线程调用。
- 旧版本下载过的歌没有记下各侧，返回 0 段；连上网再 `online_prepare` 一次就有了，谱面和音频不用重新下载。

### 与上游不同

- 只有 P2 段的难度，上游对 1P 不列出；移植版一直列出并能单人演奏，没有改。
- 同一难度同一侧写了两次，上游整首歌都不列；移植版用第一段，没有改。
- 段位指定了 `side`、而歌曲列表留的是另一侧时，移植版仍然说没有这个谱面，上游会用指定的那一段（`Scenes/DanCourseResolver.cs:64-65`）。这次要求段位不变，没有改。
- 上游的可玩副本会把第一个 `COURSE:` 之前的 `#BMSCROLL`、`#HBSCROLL` 也带给每一段，移植版读原文件，不认它们。核对过的 211 首里没有因此不同的。

### 缓存

歌曲列表的条目没有变，`songs.cache` 的格式号没有动，从第一批总安装包更新后不会重新扫描。

### 验证

- `chart_sides_test`（新）：128 项全过。只有单人、只有 P1、只有 P2、三段都有、各种顺序、分歧谱面、缺 `#END`、同侧重复、每段自己的 `LEVEL` 和 `BALLOON`；指定侧别读到的，与那一段单独放在一个文件里读到的逐字节相同。
- 单人演奏，改动前后比 `tja_dump --raw`：3,962 个文件（原来的 710 个，公开曲库的 150 首，由六种段落排列出的 3,102 个）全部逐字节相同。
- 改动前后各扫描一遍这 3,962 个文件：列出的 3,938 首（含自带的歌），条目、成绩键、搜索文字、每个难度读出的谱面全部相同。
- 与上游核对（`tja_upstream.py`）：5,306 个问题全部一致。
- 公开曲库：新取 30 首有两侧的歌（公开 GET，每秒最多一次，谱面没有放进仓库），62 个难度两侧都有，两侧的内容都不同。连同前两轮的 181 首，共 767 段（单人 615、P1 76、P2 76）：
  演奏用的读法算出的 `chartHash` 全部与服务器一致；另照 `PlayableTja.cs` 写了一遍电脑版的做法，两边摘要的原文也全部相同。
- `online_test` 增加：下载后各侧的编号、星数、`chartHash`，按座位选择，P2 段的成绩交给 P2 的编号。
- `test.sh` 整套：48 项通过，5 项照旧跳过，没有失败。有关的 8 项在 AddressSanitizer 和 ThreadSanitizer 下也通过；另有 1,200 个文件读三侧，AddressSanitizer 和 UBSan 没有报告。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。

速度和内存（这台电脑，负载约 25，新旧交替各三次，取每次 30 遍里最快的；30 首歌的 99 个难度）：

| | 99 次合计 | 读谱时最多占用 |
| --- | --- | --- |
| 单人，改动前 | 22.28 到 22.90 毫秒 | 1,070,304 字节 |
| 单人，改动后 | 22.20 到 22.44 毫秒 | 1,070,304 字节 |
| 指定 P1 或 P2 | 20.63 到 22.39 毫秒 | 1,070,304 字节 |

单人演奏不多占内存，也没有变慢。两条轨要多留一份谱面，这些歌里最大的一份 304,208 字节；读第二侧要再读一次文件，约 0.2 毫秒。真机会慢得多，没有量过。

### 没有验证

- **真机上的一切**，Vita3K 这一轮也没有跑。
- 与真实的电脑版客户端核对 `d1:` 摘要：没有做，上面是照源码写的对照。
- 真实服务器收 P2 段的成绩：没有发过。

### 安装包

76,204,749 字节，SHA-256 `125c89213983168fcad0dd2d6f962722c6ef36c9f169bee9820c6294deaf7331`，比第一批的总安装包多 3,540 字节。
`eboot.bin` 3,678,369 字节，SHA-256 `c92e77a1fea2c284a322ff732ad542d476e83a9e3dab243f7d2abc38d00f3907`。

## 第五十五轮：联机演奏的房间画面（2026-12-25，macOS）

联机演奏分步表（`docs/feasibility/B3-multi.md`）里的 M2：菜单、输入号码、房间大厅。**只在主机工具和测试包里有，正式版没有入口，也不含这些代码。**
选曲（M3）、演奏（M4）、结果（M5）没有做。

### 上游依据

| 内容 | 位置（`Assets/OurTaiko/Runtime/` 下） |
| --- | --- |
| 按键、返回键、连接、登录、再按一次、图章、提示已回到房间 | `Scenes/MultiRoomScene.cs` 136–418 行 |
| 位置、大小、颜色、什么时候能按、默认焦点 | `Scenes/MultiRoomScene.Build.cs` 26–300 行 |
| 提示条、重连提示、阶段的文字、什么时候去选曲和加载 | `Multi/MultiDirector.cs` 136–268、343–363、511–529 行 |
| 代码对应的文字 | `Multi/MultiArt.cs` 81 行，`Localization/Strings/Multi.csv` |
| 头像 | `Multi/MultiAvatars.cs` |
| 应有的行为 | `Tests/Finished/PlayMode/MultiRoomFlowTests.cs` |

### 改动

- `room_screen.h/.c`：画面本身，状态机和绘制都在里面。只通过 `multi.h` 看房间，所以换一套 `MultiServices` 就能用脚本房间测试。
- 菜单：公开匹配、私人房、输入号码。正在连接时三块板子和返回都不能按；失败的原因写在板子下面，输入号码时写在键盘下面，号码留着可以改。
- 房间：
  - 房主在大厅能踢人、公开房间、开始。人数不够时「开始」是灰的，下面写还差几人；有人还在看结果时写有几人会被移出。
  - 不是房主时写「等待房主开始…」。图章和退出任何阶段都能用。
  - 默认焦点：能开始时在「开始」，否则在「贴图」。玩家自己移过焦点以后，同一阶段里有人进出，焦点不动。
  - 踢人、公开房间、退出都要在 3 秒内按第二次。换一个人踢，要重新问。
- 返回键：图章列表开着时关列表；输入号码时回菜单；房间里问要不要退出；菜单里回主菜单，正在连接时不理会。
- 没有登录时打开现有的登录面板，登录后接着做刚才选的那一项；以游客进入或关掉面板，就写需要账号。服务器不认登录时再问一次，仍不行才报错。
- 没有网络、服务器没有开放、版本过旧、满员、被踢、房间解散、断线等 33 个代码都有三种语言的文字；不认识的代码连代码一起写出来。
- 头像：`online_picture` 在现有取封面的线程上一张一张下载，试听、封面、备歌都排在它前面；解码用现有的图片线程。游戏线程只问有没有，每张最多每 0.25 秒问一次。取不到的在这次运行里不再取。
- `game.c`：画面编号 9，照其他画面走换场、读图、音乐、好友状态（`multi_room`）。这些都在 `OTPV_ROOMS` 里，正式版不编译。
- `multi.h`：`MultiServices` 末尾加了可以不填的 `signed_in`，测试不需要账号。
- `room_parts.c`：`room_parts_free` 也归还难度牌的图。`room_parts.h` 没有改。
- 测试包的脚本动作 `rooms [<端口>]`：从主菜单进房间画面，连本机的假房间服务器；不写端口就用网站的，没有账号时会停在登录。

### 还没有做的阶段

房间进入选曲、抽选、选难度、加载、结果以后，这个画面留在原处，照上游写出阶段和倒计时，另有一行黄色英文 `TEST BUILD: …`，说明哪一步会接在这里。
轮到自己加载时，游戏告诉房间 `LOAD_FAILED`（每局一次），其他人不用等到超时。这一行和这个回答只在主机和测试包里有，接上 M4 时要删掉 `refuse_round`，三步都接好后删掉 `draw_missing`。

后面三步的接口已经在 `room_screen.h` 里，有测试，但游戏还没有用：

- M3：`room_call()` 返回 `ROOM_CALL_CHOOSE` 时去选曲。在那里每帧调用 `room_follow()`，提示条、图章、断线、头像照常更新；`room_members()` 给出成员行要的数据。
- M4：返回 `ROOM_CALL_LOAD` 时用 `multi_song()` 备歌，结果用 `multi_loaded()` 告诉房间。
- M5：`room_result_waits()` 说有没有一份没看过的结果，看完调用 `room_result_seen()`。回到房间用 `room_screen_open(&r, 0)`，画面会自己告诉房间「回来了」。名次画面和「上局结果」按钮要在 M5 加。

### 显存

进画面时读，离开时全部归还（测试里数过）。下面是主机上解码后的大小，按每点 4 字节算：

| 图 | 大小 | 字节 |
| --- | --- | ---: |
| `room_bg.png`（上游 1920×1080，缩一半） | 960×540 | 2,073,600 |
| 难度牌 `lane_difficulty.png` | 132×672 | 354,816 |
| 16 个图章 | 各 80×80 | 409,600 |
| 板子、边框、图标等 14 张 | | 213,216 |
| 合计 32 张 | | 3,051,232 |

头像另算，解码后最多留 12 张。Vita3K 里主菜单的贴图共 29,286 KB，房间画面 11,675 KB（含各画面共用的）。

### 与上游不同

- 没有「复制房间号」按钮：Vita 没有给游戏用的剪贴板。
- 底部的提示写的是 Vita 的按键。
- 英文的 `Open to anyone` 用这里的字体会碰到右边的阶段文字，所以限宽 190，自动缩小。
- 头像只从 `https` 取；上游还准许本机的 `http`。头像文件留在存储卡上，不清理，和账号头像一样。
- 没有「上局结果」按钮（M5）。

### 验证

- `room_screen_test`（658 项）：真的会话和线程，服务器由测试扮演，按键和触摸各走一遍：三种进房方式、满员、号码错误、没有网络、没有开放、版本过旧、登录的各种结果、开始、公开、踢人、换房主、图章、退出、被踢、解散、断线重进、房间没了、连接中离开、服务器不回答退出、6,000 帧连按。
  焦点、位置、5 人加最长名字和三种语言的文字不越界，也在里面。越界检查先用一行放不下的字确认查得出来。
- `online_test` 加了头像：不等待、被试听打断后接着取、取不到的不再问、备歌时撤回。
- `test.sh` 全套：60 项通过，5 项照旧跳过，0 项失败。
- AddressSanitizer（10 个相关测试）和 ThreadSanitizer（7 个）没有报告。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- Vita3K，测试包，没有账号的存储卡，连本机的假房间服务器：菜单、满员、没有这个号码、断线重连、图章、退出、被踢、5 人演奏中、回主菜单、没有账号时的登录面板，都走过并截图。房间画面 56.5–60.2 帧（电脑负载约 10–25），不能代表真机。
  头像文件是事先放在卡上的，所以在 Vita3K 里只试了显示，没有试下载。
- 加入房间的那一次按键要 23–43 毫秒（电脑忙时到 110 毫秒），全花在建线程上：同一次运行里，空线程也要 31–69 毫秒。这是模拟器的代价，和第五十轮量到的一样；真机要多久不知道。

![菜单、连接中、需要账号、满员（主机）](round55/host_menu.png)
![大厅：一个人、5 人、有人没回来、人数不够、公开、踢人（主机）](round55/host_room.png)
![图章、重连、选曲中、演奏中（主机）](round55/host_states.png)
![Vita3K](round55/v_rooms.png)

### 没有验证

- **真机上的一切**：手指按号码、帧率、建线程的时间、休眠和断开无线网络。
- **真实的房间服务器和真实账号**：都没有用过。登录面板在房间画面上打开、关闭试过，真的登录没有试。
- 从网上下载头像：只在主机上用假网站试过。

### 安装包

正式版 76,339,243 字节，SHA-256 `103b32d03e175f9e6f32429c1a7ebeff92c51f72b5fccc693ee9e5ba8150ac7c`。这一轮开始前（35b3aac）同样打包是 76,333,473 字节，多 5,770 字节。
`eboot.bin` 3,717,822 字节（之前 3,713,102），SHA-256 `8738957dc0a93fceb232f9a6371f4dad90106dc57d30cd058b94a16b1d06f47d`。
多出来的主要是 `online_picture`（正式版里还没有调用它）、三种语言的文字和读图清单。两张新图和加入的声音只放进测试包。
正式版的符号表里没有 nghttp2、房间会话和房间画面，所以这一轮不用随包放 nghttp2 的许可。
测试包 76,866,667 字节。都在 macOS 上打的包；重新打包时 VPK 的 SHA 会变，`eboot.bin` 的不变。

## 第五十六轮：两条轨道的演奏画面（2026-12-25，macOS）

给幽灵对战和远程双人用的双轨演奏画面，以及第二个座位的接口。按用户决定，同屏双人不做：第二条轨道只由录像或远端驱动，没有它的按键、加入或入口。
**正式版里还没有任何入口**，只有主机工具和 `OTPV_BENCH` 版能看到。单人演奏的画面和绘制量不变。

### 上游依据

| 规则 | 出处（`Assets/OurTaiko/Runtime/`） |
| --- | --- |
| 两条轨各自的位置，下面那条的零件不是把上面的平移 264 | `Scenes/Play/Play.Double.unity`，坐标表见 `docs/feasibility/B1-local-two-player.md` |
| 哪条轨在上由 `Place` 决定，不由座位编号决定 | `Play/GhostMode.cs:81-82`、`Play/RemotePairMode.cs`（`Attach`） |
| 飞行音符的弧线，下面那条向下弯 | `Core/NoteArcPath.cs:14, 35-39` |
| 两人时只有头带和连打效果，没有场景、舞者、台座、人群 | `Play/StageCatalog.cs`（`Choose`）、`Play/StageView.cs:31-36` |
| 彩球共打一个，或各打各的、按气球画 | `Play/PlayMode.cs:55-59`、`Core/Kusudama.cs:121`、`Play/PlayScene.cs:195-196` |
| 远程对手静音，音符在判定圈前 140 像素内淡出 | `Play/RemotePairMode.cs`（`DefaultFade`、`Attach`）、`Play/PlayerLane.cs:43, 63-64, 160, 432, 442` |
| 对手的气球到尾时还没有显示过一下，之后的敲击不再把它叫回来 | `Play/PlayerLane.cs:317-322`（`HasLeft`） |
| 结尾：各演各的，时长取最长；远程对手还没播完就没有结尾 | `Play/PlayScene.cs:633-639`、`Play/RemotePairMode.cs`（`PlaysEnding`） |
| 两种模式都用标准判定窗口 | `Play/GhostMode.cs:47`、`Play/RemoteMode.cs:45` |

### 改动

- `second_seat.h`：模式填一个 `SecondSeat`，说明对方是谁、穿什么、在上还是在下、打哪一段谱面、彩球共用与否、静不静音、怎么敲、能不能暂停、结束后去哪里。
  `game.c` 只看这些字段，不判断是幽灵还是远程。
- `game.c`：`render_play` 按层画，每层依次画各条轨；位置都在 `LANES[2]` 一张表里。判定、连打、分歧、GOGO、结尾都按座位各算各的。
- `don3d.c`：可以有第二个 Don。`plate.c`：第二块名牌，按所在的一侧上色。`stage.c`：两条头带，下面那条优先用 `_2p` 的素材。
- `kusudama.c`（新）：共用彩球的配对和计数。`song_ahead.c`：一次读两份谱面，放在后台。
- `second_demo.c`（新，只在主机工具和 `OTPV_BENCH` 版里编译）：现做一份录像，当作幽灵，或者当作带延迟和断线的远程对手。
- 2P 盖板按半尺寸存放，和 1P 的一样。已有的 `build/assets` 要跑一次 `build.sh --assets` 才会换；不换也能用，只是多占约 390 KB 贴图。
- **顺带修正单人演奏**：打破一个彩球之后，同一首歌的下一个彩球原来不会出现，现在会。

### 怎样接

**共同的**

1. 选好歌和难度后、开始加载之前调用 `play_with(g, &second)`。`second` 要一直有效，直到 `leave` 被调用；离开演奏、加载、结算这三个画面时会自动撤掉。
2. `prepare` 在每份谱面读完后各调用一次，设定那个座位的选项。玩家自己的选项在下次选歌时恢复。
3. `play` 每帧一次，用 `strike_at` 敲，再用 `advance_to` 推进。结尾动画期间也继续调用。
4. `over` 里用 `switch_scene` 去自己的结果画面，那个画面开始时调用 `finish_seats(g)`，两个座位的结果就在 `seats[].res_*` 里。`over` 为空则显示玩家一个人的普通结算。
5. `second_demo.c` 里两种都有完整的写法，可以照着改。

**幽灵对战（第四步）**

- 在 `ghost_battle_begin` 里填 `SecondSeat`：`shares = 1`、`timing = 1`，`course`、`side`、`own_side` 都用 `match` 里的，`back` 指向幽灵选择画面。
- `prepare`：对幽灵的座位调用 `replay_apply` 并返回 1（音符颜色已经由它换好）；玩家的座位照 `GhostMode.cs` 设选项。
- `begin`：`replay_feed`。`play`：`replay_take` 取到就 `strike_at`，最后 `advance_to(g, seat, g->song_ms, 0)`。
- `over`：填 `GhostOutcome`，调用 `ghost_select_show`，再切到幽灵选择画面。
- **还缺**：`match->song_at` 为 -1（歌不在曲库里）时没有办法演奏。`song_played(g)` 现在只认段位和 `g->songs`，要由那一步补上。（第五十七轮已补上。）

**远程双人（R4）**

- `behind = stays = muted = 1`，`shares = 0`，`fade = 140`；`own_below` 由自己的座位决定；`plate`、`dress` 用对方发来的。
- `begin`：`remote_playout_make`。`play`：`remote_playout_frame`，`remote_playout_take` 取到就 `strike_at(…, p->silent)`，`p->advances` 时 `advance_to(g, seat, p->advance_ms, p->restored)`。
- **第二个座位不要用 `advance_seat`**，它会直接推进到画面时刻，把没有到的敲击判成不可。
- `ends`：`remote_playout_reached(&p, 谱面结束 + 不可窗口)`。
- **还缺**：连接状态、对方断线时把那条轨压暗并写原因（`Play/RemoteHudView.cs`、`Play/LaneNotice.cs`）、约定开始时刻。都属于 R3、R4。

### 与上游不同

- 两个 Don 轮流重画，每个最多每两帧一次（上游每帧都画）。为的是一帧只画一次 3D 模型。
- 连段播报没有 2P 的语音，幽灵用 1P 的那套声音。
- 手つなぎ音符（两人同时打的 A、B）不画牵手，按普通的大音符显示：读谱时没有留下这个标记。
- 不用上游的双人结算板。幽灵用第五十三轮的结果板，远程用它自己的。（第五十七轮起，幽灵用上游的双人结算板。）
- 第二个 Don 的装扮没有准备好时，加载最多多等 6 秒，之后先用默认样子。

### 验证

**单人演奏不变**

- `preview.sh` 135 张逐字节相同；只放一首歌的曲库另有 133 张，也相同。每张画面的绘制次数、贴图数量也和改动前一样。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。

**两条轨**

- `second_seat_test`（新）140 项：
  - 旁边有幽灵或远程对手、玩家在上或在下，玩家座位每一帧的状态都和一个人打时相同。
  - 上面那条轨的画面（屏幕 y 140 到 270）与一个人打时逐像素相同。玩家在下时，轨道内部与一个人打时一致。这一项画的是没有人敲的谱面。
  - 两份谱面长度不同、彩球共用、不共用、没打完、接连两个、时间错开；静音；`HasLeft`；暂停、重来、中途离开；只有玩家自己的成绩会保存。
- 位置对照 B1 的坐标表：在主机截图里找出 10 种零件，上下两条轨共 20 处，全部在表上的位置，误差 0 像素（截图精度 1 像素，等于上游的 2 像素）。
  查的是盖板、判定圈、魂槽框左端、魂（亮、暗）、连打扇子、气球、气球计数泡、「良」、连段播报。名牌、难度标、分数、计数板、两个 Don 和飞行音符只用眼睛看过。
- `test.sh` 整套（带 OpenSSL）：62 项通过，0 项失败，5 项照旧跳过。
- 与改动有关的 14 项在 AddressSanitizer 和 ThreadSanitizer 下跑过，两者都没有报告内存或线程错误。其中 `online_test` 在低优先级下各有 3 处超过 1 秒的等待时限而失败；换成正常优先级、空文件夹，各重跑 3 次，都是 0 失败。整套没有在这两种检查下跑。
- 文字检查 `strings.py --check`：551 条，0 错。
- 自制谱面 `tests/two_lanes/two_lanes.tja`：`OTPV_SECOND=ghost|partner|alone`（加 `OTPV_BELOW=1` 让玩家在下）配合 `preview.sh`，每 0.5 秒一张。

**绘制量**（主机，同一份自制谱面的前 36 秒，72 张的平均，括号里是最多的一张）

| | 一个人 | 幽灵 | 远程对手 |
| --- | --- | --- | --- |
| 绘制次数 | 317（484） | 531（703） | 531（703） |
| 顶点 | 2,108（3,108） | 3,419（4,460） | 3,359（4,394） |
| 画满屏幕的倍数 | 4.95（6.24） | 5.13（6.19） | 5.11（6.16） |
| 贴图 MB | 90.0（90.1） | 73.3（74.8） | 69.2（69.3） |

**Vita3K**（`OTPV_BENCH` 版，TEST PULSE，自动演奏，同一脚本轮流各跑 3 次）

| | 改动前，一个人 | 改动后，一个人 | 幽灵 | 远程对手 |
| --- | --- | --- | --- | --- |
| 主线程每帧，微秒（3 次各自的中位数） | 2,496、3,124、3,627 | 3,357、2,170、2,542 | 3,022、2,467、2,998 | 3,826、2,720、2,398 |
| 帧率中位数 | 59.8 到 60.0 | 59.8 到 59.9 | 59.9 到 60.0 | 59.9 |
| 实际提交的绘制（合并前） | 84 到 88（325 到 418） | 84 到 86（335 到 358） | 122 到 123（496 到 546） | 120（492 到 534） |
| 演奏中贴图最多，KB | 108,090 | 108,393 | 89,268 | 89,798 |

- 上限 113,664 KB，两条轨时至少还剩 23,866 KB。没有一次贴图被拒绝。
- **帧时间只能说明没有明显变慢，不代表真机。** 当时电脑负载在 6 到 34 之间，同一个版本几次之间的差别比两条轨与一条轨的差别还大。背景每次随机，绘制次数因此也有出入。
- 每种情况都有过个别长帧，最长的一次是幽灵第 1 次的 142,556 微秒，当时负载约 28；后两次最长 6,039 和 9,855 微秒。原因没有查明，真机上要留意。

截图：`round56/host_ghost.png`、`round56/host_partner.png` 是主机软件渲染的，`round56/vita3k.png` 是 Vita3K 的窗口；都不是上游的截图。

### 没有验证

- **真机上的一切**：帧率、两个 Don 的流畅程度、960×544 上两条轨是否看得清。
- 没有拿上游程序的画面逐张对比，位置是和场景文件里的数字比的。
- 真实的录像和真实的远程对手：演示里两者都是现做的。
- 两人都穿装扮时的贴图占用：演示里两个 Don 都是默认样子。按 B1 的估算，每套最多多 6 MB，仍有余量。

### 安装包

macOS 上打的包（Linux 构建机不在线）：76,747,198 字节，SHA-256 `7f88849b2a4a46b43c08cc454aa6286d89aa5b6d88daeafd877a7072d80071a8`，比同样方法打的起点 1317409（76,783,173 字节）少 35,975 字节。
`eboot.bin` 3,735,019 字节，SHA-256 `fa68bc47d3246b69e6d05c64a392d37d69063e5ad02589aed1a84e86caac2b69`，比起点多 8,338 字节。演示的代码不在正式包里。

## 第五十七轮：幽灵对战与结果（2026-12-25，macOS）

幽灵模式的第 4 步，也是给玩家用之前的最后一步。Entry 有了「幽灵对战」板：选服务器、分类、一份录像，和它在两条轨道上打同一张谱面，看两块结算板和胜负，再回到列表里原来那一条。
按用户决定，同屏双人不做：没有 2P 按键、第二个账号或双人入口。**没有在真机上跑过。**

### 上游依据

| 规则 | 出处（`Assets/OurTaiko/Runtime/`） |
| --- | --- |
| 两条轨都用录像的谱面块和选项，玩家保留自己的鼓声和偏移，录像静音，标准判定，不能切换模式 | `Play/GhostMode.cs` |
| 不带文件夹指定的背景，不能自动演奏 | `Scenes/PlayRequest.cs`（`GhostBattle`） |
| 两块结算板；只存玩家的成绩，规则与单人相同；录像那份只显示 | `Scenes/ResultScene.cs:167-173`（`SaveScores`、`SaveScore`、`IsRecordable`） |
| 一次咔同时翻两块板的页 | `Scenes/ResultScene.cs:332-345` |
| 评价谱面的提问与单人相同 | `Scenes/ResultScene.Rating.cs:30-41` |
| 胜、负、平只在幽灵画面的结果板上，结算画面没有 | `Scenes/GhostSelectScene*.cs`、`GhostArt.cs` |
| 打完回到原来的页和行；中途退出或加载失败，从服务器那一层重新开始 | `Scenes/GhostSelectScene.cs:156-172`（`TakeOutcome`） |
| 演奏时的在线状态是 `ghost` | `Scenes/PresenceTracker.cs`、`Online/Presence.cs` |
| Entry 的板子始终显示；离线时由幽灵画面说明 | `Scenes/EntryScene.cs`；文字在 `Menu.csv` 12-14 行 |
| 右边那块板的位置 | `Result.Enso.unity`：整块 +956，选项牌 +955，魂槽 +947，名牌 (1509, 922)，翻页 (1400, 1039)，Don (1682, 919) |

### 改动

- `ghost_battle.c/.h`（新）：把选好的录像接到 `second_seat.h` 上。`second_seat.h` 多了几项：打的是哪首歌（`song`）、要不要两块结算板（`both`）、在线状态的名字、结算看完以后做什么。
- **曲库里没有的歌也能打。** 上游直接用录像带来的歌曲资料，按需下载谱面和音频，移植版现在一样。加载、暂停、成绩、评价和结算都用这首歌的资料。
- 结算画面可以有两块板，美术、Don、名牌、语音、翻页都按上游。`ResultScene` 右边的六段语音加进安装包。
- 玩家自己的选项和选曲画面上的难度在离开对战后恢复。
- 成绩里写明打的是 P1 还是 P2。本机只在曲目列表里正好有这一侧时才记最好成绩；上传不受影响。
- Entry 的板子排在「练习模式」和「远程双人」之间，三种语言。两张图存成一半大小。
- 两块板的结算图提前在后台解码。改之前，Vita3K 里一场对战有 22 张图由主线程临时读取，其中结算 17 张；现在是 1 张（轨道上的速度标记，本来就没有列进预读表）。
- 测试台新增 `battle`：在幽灵画面上用现做的录像和第一首歌对战。

### 与上游不同

- 右边的 Don 是把画好的图左右翻转，上游是转模型。
- 判定详情页的偏移校准按钮只在玩家那块板上。
- 两个翻页按钮之间是一行按键提示，上游是按钮。
- 录像那块板总是显示「最高分更新」，差额等于整个分数：上游就是这样，因为录像没有以前的成绩可比。这里照做。

### 验证

全部在 Mac 上：主机测试和 Vita3K。

- `ghost_battle_test`（新）：两份自制录像重判后的六项数字等于录像里记的（627200、31、13、6、62、9；750100、9、3、2、4、7）；玩家的选项不外泄；只交一份成绩；暂停、重打、退出；共用彩球；曲库里没有的歌；没有这个难度、没有录像、下载失败、谱面读不出。版本不对或残缺的录像由 `replay_test` 和 `ghost_select_test` 覆盖。
- `ghost_flow_test`（新）：对着写在测试里的假网站，登录后从 Entry 走到列表、对战、结算、评价、结果板，再回到同一条录像。三份录像：P1、P2、曲库里没有的歌。每场只发出一份成绩，是玩家的，里面没有录像的敲击和对战标记；中途退出一份也不发。
- `test.sh` 整套（带 OpenSSL）：64 项通过，0 项失败，5 项照旧跳过。有关的 12 项在 AddressSanitizer、7 项在 ThreadSanitizer 下通过。整套没有在这两种检查下跑。
- 文字检查：553 条，0 错。
- 单人不变：135 张预览图里 93 张与改动前逐字节相同；不同的 42 张都是 Entry、登录和设置，因为 Entry 多了一块板；另外多出一张新图。只放一首歌的曲库结果相同。
- 两条回归基线不变：`score=1005500 good=131 rolls=99 max_combo=131`；`score=1000230 good=77 max_combo=77`。
- Vita3K（`OTPV_BENCH` 版，空的存储卡，游客）：Entry 的板子、服务器、对战、两块结算板、判定详情、结果板、返回 Entry，走完五遍，最后一遍是下面这个测试包。贴图演奏中约 80,000 KB；结尾预读结算板时到过 107,816 KB（上限 113,664 KB，合并后的包里记到的；日志每两秒一行，前五遍没有碰上），预读会留出 5 MB，没有一次被拒绝。

截图：`round57/host_entry.png` 是主机软件渲染的；`round57/vita3k_result.png`、`round57/vita3k_outcome.png` 是 Vita3K 的窗口。都不是上游的截图。

### 没有验证

- **真机上的一切**：帧率、两块结算板、下载时间、内存。
- Vita3K 里的录像是现做的，没有选过服务器上的真录像，也没有登录账号；登录后的流程只对着假网站测过。
- Vita3K 里玩家没有敲，成绩是 0；两边同时敲的情形只在主机测试里有。
- 六段新语音解码后共 1,528,958 字节，由文件长度算出，不是在 Vita 上量的。

### 安装包

macOS 上打的包（Linux 构建机不在线）：77,240,773 字节，SHA-256 `6674d3b415db5d045c8b30fa3d707c235c27339c6d57337f716faa269d0edec1`，比第五十六轮多 493,575 字节。
`eboot.bin` 3,739,488 字节，SHA-256 `5c47f6f1521d398067ea922f6342c99049fcdeff2ea10c35de914d57a046bac3`，多 4,469 字节。
`OTPV_BENCH` 版：77,346,550 字节，SHA-256 `ffaa12668c073c8386a01fb2c945efdf35297cf030955405acbfc717aaf90df8`；`eboot.bin` 3,848,568 字节，SHA-256 `eafa79df85524e3a16a847e37295bc09c4b2b2d6253133bdb644a016c2dd6559`。

## 第五十八轮：远程双人的会话（2026-12-25，macOS）

远程双人的 R3：从进房间到离开，以及一局里双方的鼓点怎样来回。**没有入口，也没有画面或演奏调用它，玩家看不到变化**；正式包里没有这部分代码。

### 上游依据

| 规则 | 出处（`Assets/OurTaiko/Runtime/Remote/`） |
| --- | --- |
| 协议 1、规则 1；加入 20 秒、续接 5 秒、离开 2 秒、重试隔 0.5 秒、座位票 30 秒 | `RemoteSession.cs:51-62` |
| 每一步做什么，何时放弃 | `RemoteSession.cs:324-344` |
| 找服务器、取会话、打开连接，第一条消息 | `RemoteSession.cs:346-384` |
| 断线：谁再试、换一次会话、哪些回答直接结束 | `RemoteSession.cs:386-437` |
| 服务器的每种消息，房间状态，回来后补说 | `RemoteSession.cs:452-535` |
| 选歌、设置、再来一局只在各自的阶段 | `RemoteSession.cs:202-253` |
| 一局：准备、载入、答应开始、批次、结束、离开、补发 | `RemoteLink.cs:101-360` |
| 每条最多 512 KB，`SERVER_FULL` | `RemoteTransport.cs:32-54` |
| 问时间，6 秒没有消息算断线 | `LiveConnection.cs`，第五十一轮 |
| 消息的字段 | `Proto/Duo.cs` 里的描述 |

### 改动

- 从联机演奏（第五十轮）抽出来共用的，原来的行为不变：`room_run.h/.cpp`（房间线程、三份快照、单写单读的环）、`room_services.h`（线程对外要用的函数）、`room_wire.h/.c`（消息的公共部分）；`site_rooms` 多了 `RoomSong` 和倒计时；`room_link` 多了可以从连接的线程里看消息的 `room_link_watched`。
- `remote_wire.h/.c`：消息的编码和解码，不分配内存。
- `remote_link.h/.cpp`：一首歌（`RemoteLink.cs`）。时间和批次用第五十一轮的 `remote_timing`、`remote_drum`、`remote_clock`。
- `remote_session.h/.cpp`：状态机（`RemoteSession.cs`），不含线程、时钟和网络。
- `remote.h/.cpp`：给画面和演奏用的接口。
- `remote_drum` 多了 `remote_own_more`（只交新的敲击），`remote_timing` 多了两个不需要整局状态的换算，因为游戏线程手里只有快照。
- 测试包脚本动作 `duel <端口> <房间号>`。

**线程之间**：游戏线程看到的是快照；对方的鼓点放在一块只在末尾追加的内存里，换大块时旧的留到游戏看过新快照才释放。自己的鼓点走 2,048 下的环，放不下的下一帧再交。游戏线程不加锁、不等网络。

**换连接的次序**，照第五十一轮：旧连接的线程先结束，然后 `remote_clock_forget`、`remote_pings_make`，再开新连接，所以时钟始终只有一个线程写。回来的第一份房间状态到了以后，先 `remote_own_resumed`，再用 `remote_own_again` 补发，然后才有新的批次。

### R4（演奏）怎样调用

1. 每帧开头 `s = remote_look()`，再用 `remote_take` 取完事件。`s` 到下一次 `remote_look` 之前有效，不要留着里面的指针。
2. 收到 `REMOTE_LOAD`（或 `s->has_match` 且 `s->play.round` 变了）就开始载入，记下 `round`。两边的设置在 `s->play.seats`，自己的座位是 `s->play.seat`，`there` 为 0 的座位没有人。
3. 歌和自己的谱面好了：`remote_prepared(音频摘要, 翻转的音符, 个数)`。`flipped_known` 以后按 `flipped` 做对方的谱面，算出两边的摘要：`remote_loaded(1P, 2P, 提前秒数)`。失败用 `remote_load_failed`。
4. `has_start` 以后：`remote_answer_start(remote_in_time(s, grpc_now(), 提前秒数))`。歌曲时刻是 `remote_song_ms(s, grpc_now(), chart.offset_ms)`。
5. 每帧，自己的座位判定完以后：

```c
remote_report(inputs, input_count, progress_ms);     /* 到现在为止的全部敲击 */
remote_follow(s, round, &playout, grpc_now());       /* 代替第五十一轮的 remote_timing_follow */
remote_playout_frame(&playout, song_ms);             /* 往下照第五十一轮「怎样接」 */
```

6. 打完：`remote_finish(&stats, final_ms)`，返回 0 就下一帧连同 `remote_report` 再来一次。中途离开：`remote_leave_play()`，房间还在。
7. `play.voided`：服务器取消了这一局，停止演奏。`play.over` 而没有 `voided`：连接没了，自己的一局照常打完。成绩里的比赛编号用 `play.match`，空的就不写。
8. `stats.crown` 由调用的一方算好；上游从 `PlayResult` 推出。

### R5（房间画面）怎样调用

- `remote_signed_in()` 决定能不能进；`remote_quick_match()`、`remote_create_private()`、`remote_join(号码)`，返回 0 就是还有一个会话没有结束。
- 按 `s->status`、`s->room.phase` 决定画面；`s->rooms` 变了才需要重画。对方是 `remote_partner(s)`，倒计时 `remote_left_ms(s, grpc_now())`，-1 表示没有。
- 选歌：`remote_is_chooser(s)` 时 `remote_pick_song(歌)`，`s->picking` 期间等回答；回答不行时来 `REMOTE_NOTICE`。房间的歌用 `remote_song` 取，交给 `online_prepare`。
- 设置：`remote_setup_for` 选出自己座位的那一段，`remote_set_setup(&setup, 准备好没有)`，每次改动都再发。结果：`remote_again(1)`。
- 离开：`remote_leave()`，最多等 2 秒，画面看 `REMOTE_OUT` 和 `s->code`；结束以后 `remote_forget()`。退出游戏时 `online_stop` 会收尾。
- 加入的那一次调用要建线程，Vita3K 里用了 34 毫秒，放在换场后面。

### 固定成本

| 项目 | 不在会话 | 在会话 | 来源 |
| --- | --- | --- | --- |
| 线程 | 0 | 2：房间线程、连接线程 | 数代码；主机测试也数过，离开后回到原来的个数 |
| 线程栈 | 0 | 2 × 512 KB | 数代码 |
| 自己的锁和条件变量 | 0 | 0 | 数代码 |
| 系统为线程用的对象 | 0 | 每个线程 1 个事件标志、最多 2 个信号量 | 数 VitaSDK 的 pthread 源码（第四十六轮） |
| 堆，进了房间 | 0 | 110,992 字节（明文连接） | Vita3K 实测，前后相减 |
| 堆，三首歌里最多 | 0 | 406,128 字节（明文连接） | 同上，每帧看一次 |

一份快照 4,056 字节，共三份；鼓点的环 32,776 字节。一首歌一开始为双方各留 4,096 下（64 KB），打得更多再加倍。真实服务器用 TLS，堆会更多，没有量过。

### 与上游不同

- 会话在自己的线程里跑，游戏看快照；上游在主线程里跑。
- 网站请求 15 秒算超时，上游 60 秒。断线后要换新会话时，房间线程会等它，等完再看有没有超过期限。
- 换账号或登出时离开房间。
- 续接用的凭证超过 255 字节就当没有，断线即结束，日志里写明。
- 1,024 批没有得到应答时先不再发（第五十一轮）。
- 只连 `https`，明文只准连本机。

**没有做，留给后面**：`RemoteSession.Takes`（目录里的 `remoteScoreMatchVersion`，移植版还不读），交成绩时带比赛编号（R4）；拿座位票加入（`SeatAt`，世界模式）只在会话里做了，`remote.h` 没有给出。

### 验证

**上游测试**：`RemoteSessionTests` 的 22 项全部照搬，在 `remote_session_test`，同名。里面没有搬或换了查法的断言：

| 断言 | 原因 |
| --- | --- |
| `ARoomIsComeBackToWithoutTheRound` 里的 `RemoteFlow.ViewOf` | 是选哪个画面，属于 R5 |
| `BothSeatsLoad…` 里 `Match.Seats[…].Options.Flipped` | 移植版的状态只有对方的翻转列表，自己的在游戏手里；对方的查了 |
| `WhatALossHeldBack…` 里 `Delay.Measured` 的三个数 | 这个列表没有露出来，改查它决定的延迟；数值本身第五十一轮逐位对照过 |
| `TheEndIsSaid…` 里由 `PlayResult` 推出皇冠 | 移植版由调用的一方给，查的是原样送到 |

**另加**

- 编解码与官方 protobuf 6.33.6 对照（`remote_wire_check.py`）：`.proto` 与上游 `Duo.cs` 里的描述一致；随机消息两个方向各 100,000 条，0 条不同。`remote_wire_test` 1,940 项，每条消息在每个位置截断和改坏。
- `remote_session_test`（1,533,540 项）：等人、选歌、设置、载入、开始、演奏、结果，每个阶段断线再回来；会话失效、被封、暂时查不了；`LOAD_FAILED`、`AUDIO_MISMATCH`、`CHART_MISMATCH`、`LOAD_TIMEOUT`、`START_VOIDED`；对方离开；坏消息。
- 同一个测试里，两个会话在一个假房间里对打：150 个房间、300 首歌，断线 615 次，309 批重发，批次有颠倒、重复和迟到；双方从 `remote_playout_take` 取到的每一下都与对方的记录相同。
- `remote_test`（1,145 项）：两个线程全速，对方 20,000 下、自己 9,000 下，每首歌换 9 条连接；任何时刻结束 300 次。
- `remote_server_test`：真的 TCP 和 TLS，两个进程经 `grpc_server.py` 的房间对打。快速配对那一对连接不断被切断，打 4 首；用房间号的那一对依次遇到载入失败、摘要不一致、来不及开始、中途离开，共 6 首。每一下都与对方的相同。另有满员、没有这个房间、版本过新、会话失效、登出、任何时刻退出。
- 有关的 12 个测试（以上几个，加上时间、播出、联机演奏、`grpc_line_test`、`online_test`）在 AddressSanitizer 和 ThreadSanitizer 下都通过，没有报告。
- 故意改错 7 处：不补发、收早一轮的房间状态、没对好时就说载入完成、续接时不说收到哪一批、没回到房间就发批次，都查得出来。另外两处（提前释放游戏还在看的内存、换连接时不清掉旧的询问）起初查不出来，补了测试以后才行。
- Vita3K，测试包，没有账号的空存储卡，经本机的假服务器与主机上的进程打 3 首，两边每一下都对。游戏线程一帧里全部调用平均 19 到 28 微秒，最多 1,321 微秒（电脑负载约 15 到 17）。离开用了 24 毫秒。
- `test.sh` 整套：64 项通过（含 `strings.py`），5 项照旧跳过，没有失败。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。

写测试时改掉的都是测试自己的错：一处读了无效的内存，几处等待的条件或时刻写错。

**验收时改掉的一处**：上一首结束后，会话还留着它给画面看（`RemoteState.play`）。在选歌、设置时断线，续接的请求会带上那一局的编号和收到的批次；上游这时 `Link` 已是空的，不带（`RemoteSession.cs` 的 `TakeRoom`、`SignedIn`）。改成只在那一首还是房间的当前一首时才带，新测试 `ALossAfterASongSaysNothingOfIt` 在旧代码上失败 2 处。

### 没有验证

- **真机上的一切**。
- **真实的远程服务器**：没有打开过流，没有用过任何账号，这一轮也没有发过 GET。假服务器是照 `duo.proto` 的说明写的，真实服务器的先后次序可能不同。
- 与真实的上游客户端对打；真实的无线网络；Vita 上用 TLS 连房间。
- 画面、声音、判定：都还没有接。

### 安装包

76,783,703 字节，SHA-256 `dfd2b3aaa85ea71efdeffb96caa783f39d1b9b7a1abc7f30cb8db169aef6bc97`。
`eboot.bin` 3,727,323 字节，SHA-256 `8f87ce2b6909ecbfe4c4a5d2b8fc4ab6ff28272db24e795a006b51f0b3c926e1`。
由 80fcf44 的源码在 macOS 上产出，之后只改了文档。同一台电脑上从起点 0604aa0 打的包是 76,783,093 字节，`eboot.bin` 3,726,639 字节：多 610 和 684 字节，来自 `online.cpp` 退出时能收尾两种房间；ELF 里没有会话和 nghttp2 的符号。

**并入第五十五轮（`feat/multi-rooms`）并改掉上面那一处以后**，由 164bfc7 产出：76,788,589 字节，SHA-256 `0830f8aa6fc119394b5a1ce0e6266de22e6791ac6bec1a951e61d33e0c08bd25`；`eboot.bin` 3,732,107 字节，SHA-256 `6df2ec8506439cf9b32e4c0a5c87f43d3d30f6498d25a537292d79509240c64e`。整套测试没有失败，有关的 14 个测试在 AddressSanitizer 和 ThreadSanitizer 下都通过，两条基线不变。Vita3K 没有用这一版重跑。

## 第五十九轮：联机演奏的选曲与抽选（2026-12-25，macOS）

联机演奏分步表（`docs/feasibility/B3-multi.md`）里的 M3：选曲、随机、取消选择、抽选、选难度、准备好。**只在主机工具和测试包里有，正式版没有入口，也不含这些代码**（`OTPV_ROOMS`）。
演奏（M4）和结果（M5）不在这一轮。

### 上游依据

| 内容 | 位置（`Assets/OurTaiko/Runtime/` 下） |
| --- | --- |
| 选了什么、抽选怎样滚、滚到哪一块、取消选择后 5 秒内不理会房间的旧消息 | `Scenes/SongSelectManager.Multi.cs`（`RollMs` 2600、`RollBoards` 10、`UnpickSeconds` 5） |
| 抽选时每块板上是谁选的：头像、名字、标题变窄 | `Scenes/SongSelectScene.Multi.cs` |
| 房间里能选哪些歌、返回键、开始演奏改成告诉房间 | `Scenes/SongSelectManager.cs` 200–265、383–487 行 |
| 跟着房间走、提示条、成员行、最后 5 秒、已选择、图章 | `Multi/MultiDirector.cs`（`Update`、`FollowRoom`、`ShowDraw`、`Show`、`HandleStamps`） |
| 应有的行为 | `Tests/Finished/PlayMode/MultiRoomFlowTests.cs` 244–600 行 |

### 改动

- 新文件 `room_select.h/.c`：房间在选曲时允许做什么、画什么，都在这里。每一帧只看房间最新的状态来决定，不记「上一步是什么」，所以少收到几条消息也会到对的地方。画面仍是 `game.c` 的选曲。
- **选曲**：房间进入选曲阶段就换到选曲画面。只列在线服务器的文件夹；本机的歌不列出，搜索也找不到，因为别人下载不了。没有歌单时仍能返回。
- 选中一首歌或「随机」就告诉房间，画面变暗，写「已选择」；←→、L、R 或点「取消选择」收回。
- 旁边是成员行、图章、倒计时；最后 5 秒倒计时变红，还没选的人每秒响一声。
- **抽选**：大家都选好或时间到了，房间抽出一首。每人一块板，2.6 秒里先快后慢地滚过至少 10 块，停在抽中的那块。没有人选中的歌（全是随机）时，停下的那块翻成抽中的歌。只有一个人时不滚。
- **选难度**：滚完以后只剩抽中的这首歌，直接打开难度；可以改演奏选项。确定后等「开始」的语音说完，再告诉房间难度和准备好。
- **抽中的歌不在这台机器的列表里**：用房间带来的说明（歌名、难度、星级）。列表里有同一首时，成绩、皇冠和颜色取自列表。两边都没有就写出原因并等待，不会停在空画面。
- **房间往前走时玩家在别处**：文件夹、搜索（包括系统键盘开着）、搜索结果、演奏选项、图章列表都会先关掉，再到房间所在的阶段。下一局的选曲回到上次的文件夹。
- **断线**：留在选曲画面，写「正在重连」；重新连上后到房间当时的阶段。断线前发出、房间没有收到的选择会放开，让玩家再选；收到了的照旧算数。
- **离开**：在最外层、等待时、抽选时、选难度时按 ×，3 秒内按第二次才退出房间。文件夹和搜索里的 × 仍是返回上一层。
- `wheel.c`：`first_folder`（前面的文件夹不列出）、`wheel_show_songs`（只有几首歌的转盘）、`wheel_reveal`（把当前一块翻成一首歌）。
- `game.c`：选曲部分接上以上几处；歌曲数组末尾多留一格，放房间带来的歌（正式版也多这一格，没有别的用处）。
- `keyboard_vita.c`：`keyboard_close`，玩家被带走时关掉系统键盘。
- 好友状态在房间里选曲时是 `multi_room`。
- `room_screen.c` 的 `draw_missing` 去掉了选曲那一行，`refuse_round` 没有动。

### 交给 M4 的

房间进入加载阶段时，不管玩家在选曲画面还是房间画面：

- 歌：`g->songs[room_song(g, &code)]`；返回 -1 时 `code` 是要告诉房间的原因。
- 难度：`multi_me(g->room.now)->course`。没有选的人由房间给一个，所以不要用本机的光标。
- 选项：`g->seats[0].opt_*`，是玩家在选难度时留下的。
- 自动演奏：进选难度时关掉，但选项里的「自动」一行仍能打开 `auto_play`。上游的 `PlayRequest.MultiRound` 固定不用自动，所以 M4 开始演奏时必须强制关掉，不能只看这个值。

现在房间加载时，选曲画面先换到房间画面，由那里的 `refuse_round` 回答 `LOAD_FAILED`。上游（`TryLaunch`）从选曲直接开始演奏；M4 要改的是 `room_select.c` 里 `follow` 的第一个判断。

### 与上游不同

- 图章用 △ 打开，上游用 ↑；这里 ↑↓ 用来转转盘。房间画面里成员行下面的字也跟着改成「贴图（△）」。
- 「取消选择」是一块小板，写着按键；上游是一段鼓的动画。
- SELECT 切换自动演奏的快捷键在房间里不起作用。选项里的「自动」一行和上游一样留着，但不影响联机。
- 上游发出选择后一直等房间；这里在断线重连、房间回绝以后，若房间没有记下，就放开让玩家重选。

### 验证

- `room_select_test`（686 项，新）：整个游戏加真的会话和线程，服务器由测试扮演。选歌、随机、取消、房间不认取消、回绝、抽选的时长和落点、全是随机、只有一人、成员中途离开、歌不在列表里、歌读不出来、选项、准备好、连按、从四种地方被带到三种阶段、断线后没收到和收到了、图章、最后 5 秒、被踢、离开、没有歌单；选歌、难度和图章用按键和触摸各走一遍；最后确认单人选曲没有受影响。三种语言加最长的名字都画了出来，逐张看过；提示栏的宽度由测试检查。
- `room_screen_test` 660 项，`wheel_test` 108 项。
- 主机画面 135 张与改动前逐字节相同。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- `test.sh` 全套：63 项通过，5 项照旧跳过（`curtain`、`digits`、`don`、`skin`、`webp`），0 项失败。
- AddressSanitizer（8 个相关测试）和 ThreadSanitizer（`multi`、`multi_server`、`room_select`、`room_screen`）没有报告。
- Vita3K，测试包，没有账号的存储卡，本机的假房间服务器（`grpc_server.py`，房间号 10020、10021、10022）：选歌、取消、图章、时间到、搜索开着时被带走、抽选、触摸改选项和选难度、断线重连、准备好、加载被回绝后回大厅、离开。选曲画面 59.6–60.2 帧，没有记到长帧（电脑负载约 16），不能代表真机。
- 这一趟查出一个问题并改好：按 ← 取消选择时，转盘也跟着转了一格。测试里原来没有「按住」，现在有了。

![主机，中文](round59/host_zh.png)
![主机，英文和日文，最长的名字](round59/host_en_ja.png)
![Vita3K](round59/v_select.png)

### 没有验证

- **真机上的一切**，包括系统键盘开着时被带走：主机上只确认了会要求关键盘，Vita3K 里也没有试。
- **真实的房间服务器和真实账号**：都没有用过。
- 名字长到 80 个字母时会缩得看不清，但不会越界。

### 安装包

正式版 76,788,783 字节，SHA-256 `b7de34e5e1a2d5fd841ec6fb9c4db45bcdc0384a43cf4f21d987c5318176d71b`。这一轮开始前（10ad071）同样打包是 76,788,412 字节，多 371 字节。
`eboot.bin` 3,732,625 字节（之前 3,732,074），SHA-256 `c6633f9eb8513594bc87ea6cfa55bd5a050766e8ab7510c79b366718a9304839`。
正式版的符号表里没有 `room_select`、`room_screen`、`keyboard_close`、nghttp2 和房间会话。
测试包 77,324,202 字节，SHA-256 `0246b288a09b10c91e1e163e2e2dea44b40e532a5f8e4dc81599a85c87cd0309`。
都在 macOS 上打的包；重新打包时 VPK 的 SHA 会变，`eboot.bin` 的不变。

## 第六十轮：联机演奏的载入、演奏和结果（2026-12-25，macOS）

联机演奏分步表（`docs/feasibility/B3-multi.md`）里的 M4 和 M5，并把第五十九轮的选曲（M3）接了进来。现在一局可以从头走到尾：房间、选曲、抽选、选难度、载入、演奏、结果、名次，再到下一局的选曲。
**只在主机工具和测试包里有，正式版没有入口，也不含这些代码**（`OTPV_ROOMS`）。

### 上游依据

| 内容 | 位置（`Assets/OurTaiko/Runtime/` 下） |
| --- | --- |
| 何时开始一局、歌读不出来时怎样回答、每局只回答一次 | `Multi/MultiDirector.cs` 343–363 行（`TryLaunch`） |
| 联机的一局不用自动演奏，也不用文件夹指定的背景 | `Scenes/PlayRequest.cs` 117 行（`MultiRound`） |
| 等其他人、上报状态、曲终、离开、标准判定、没有暂停和重来 | `Play/MultiMode.cs`（`StatusSeconds` 0.2、`LeaveConfirmSeconds` 3，33 行；56–59 行；89–210 行） |
| 上方的计分板和「退出」 | `Play/MultiHudView.cs`（卡片 172×204，间隔 10，中心 980，顶端 12） |
| 提示条的位置和时间，断线和房间关闭时说什么 | `Multi/MultiDirector.cs` 28、144–152、510–518 行 |
| 名次、奖项、「上一局结果」、告诉房间回来了 | `Scenes/MultiRoomScene.cs` 172–186、263 行，`Scenes/MultiRoomScene.Build.cs` 148–149、304–360 行 |
| 应有的行为 | `Tests/Finished/PlayMode/MultiRoomFlowTests.cs` 278、721、863、920 行起 |

### 改动

- 新文件 `room_play.h/.c`：一局从载入到结束。告诉房间什么、何时可以开始、上方的计分板，都在这里。它不知道游戏的内容，由 `game.c` 每帧来问。
- 新文件 `room_result.h/.c`：名次画面。
- **开始**：房间一进入加载阶段，就从玩家所在的画面（选曲或房间）直接拉幕载入。歌用 `room_song`，难度用房间记下的那个，不看本机的光标；演奏选项照选难度时留下的。
- **固定不用自动演奏和练习**：选项里开了「自动」也一样，开始时关掉，成绩照常保存和上传。判定窗口用标准的，自己的两个偏移照旧。
- **载入**：成功和失败都告诉房间。失败（下载不到、谱面读不出、没有这个难度、来源不明）时写出原因并回到房间，不会卡住。
- **等其他人**：载入完停在演奏画面，写「等待其他玩家…　剩余 N 秒」，房间说开始才开始；不改歌曲时钟。晚到也从头开始。
- **演奏中**：最多五张卡片，写名次、头像色、分数、连击、魂槽；掉线、打完、还没载入的人有各自的记号。状态有变化才发，间隔至少 0.2 秒。
- 没有暂停和重来。按暂停键（或点左上角「退出」），3 秒内再来一次才离开；离开的这一局不保存、不上传。
- **断线**：演奏继续，提示条写「正在重连」；重新连上后补发载入完成、当前状态或曲终。被请出、房间解散、重连失败时照上游：演奏打断，回到菜单并写出原因。
- **曲终**：告诉房间最后的成绩，照常进入结果画面，成绩照常保存和上传。上方写房间的阶段和倒计时。
- **结果以后**：回到房间先看名次（分数、良可不可、最大连击、连打、皇冠或未过关、掉线、MVP 和 SUPER STAR、团队分数），这时能发图章；「确定」回大厅，大厅里有「上一局结果」可以再看。看完名次才告诉房间「回来了」。
- **再来一局**：房主开始后又到选曲，转盘在上一局那首歌上（列表里有的话），文件夹也是打开的。
- 房间带来、列表里没有的歌，成绩也能保存和上传。列表里有同一首时，最高分和皇冠也会更新。
- 离开时归还：演奏用的图、名次画面的图、选曲的图。
- 删掉了 `refuse_round` 和 `draw_missing`。
- `game.c` 里和判定有关的只有三处：开始前多等一个条件；一局中关掉自动和自定判定窗口；曲终多一次通知。单人演奏不走这些分支。

### 与上游不同

- 重新连上以后，「载入完成」和「曲终」会再说一次。上游只说一次，断线时说的那次可能没有送到。
- 「退出」能点的范围比画出来的大（108×72），手指容易点到；字的最大宽度从 68 减到 54，英文 `Leave` 才不会压到黑边。
- 名次画面里，良可不可一行太长时会缩小（最宽 320），四位数也放得下。
- 自己那张卡片的亮边在所有卡片之后画，不会被旁边的盖住。
- 卡片的次序固定，只有名次数字会变。上游也是这样，`MultiHudView.cs` 里没有排序动画。

### 费用

主机上量的（`room_round_test` 的 `costs`，五个人，软件绘制）：

| | 有计分板 | 没有 |
| --- | ---: | ---: |
| 演奏中一帧的绘制 | 393 | 217 |
| 计分板的贴图 | 311 KB（图 161 KB，五个头像 150 KB） | 0 |

房间画面 6,367 KB，演奏时 75,340 KB，第一次回到房间 7,961 KB（名次画面和图章的图留着），五局以后还是 7,961 KB，后两局经过选曲。退回主菜单后，房间、选曲、结果和演奏的图都不在了。

Vita3K 里演奏中，同一首歌：有计分板时每帧提交 97–109 次、画 347–389 个，没有时 67–77 次、250–290 个，约多 30 次提交。这一对数字是合并选曲之前量的，合并没有改计分板。

合并以后在 Vita3K 里走整局五次（测试包、没有账号的存储卡、本机的假服务器、一首 30 秒的歌）：

| 画面 | 贴图显存 |
| --- | ---: |
| 主菜单，进房间以前 | 29,286–32,565 KB |
| 房间，第一局以前 | 11,962 KB |
| 选曲，第一次／第二次 | 66,993–78,811 KB／66,272–81,253 KB |
| 演奏中最高（随背景不同） | 100,853–104,491 KB，上限 113,664 KB |
| 结果 | 44,351–47,240 KB |
| 房间，一局以后 | 16,581 KB |
| 主菜单，退出房间以后 | 36,559 KB |

退出房间后比进去以前多 3,994 KB。字形表最多两张，每张 4,096 KB，第二张在字多时才建，之后一直留着，单人游戏也是这样；大小对得上，但这是推断，没有在日志里逐张确认。
没有放不下的贴图（`refused` 0、`lost` 0）。演奏中 58.4–60.2 帧。电脑的速度不等于真机，这些帧率不能代表真机。
单人演奏在真机日志里的峰值是 108,240 KB，加上计分板的 311 KB 仍低于上限，但剩下的只有约 5 MB。

### 验证

- `room_round_test`（新，471 项）：整个游戏加真的会话和线程，服务器由测试扮演，一台客户端加四个假成员。等待开始、晚到、载入失败的各种原因、断线 5 秒后回来、重连失败、被请出、房间解散、成员中途离开、同分名次、全程五人、按键和触摸、单人演奏不受影响、三种语言和最长的名字、绘制和贴图的数目。
- 其中整局的流程走两遍（歌在列表里、不在列表里），每遍两局：房间、选曲、抽选、选难度、载入、演奏、结果、名次、再到选曲。选难度时打开「自动」、打开练习、改速度：开始以后仍是手动，速度留下，成绩保存一次、上传一次。房间给的难度和光标不同，用房间的。搜索开着时载入失败也能回到房间。
- `room_select_test`、`room_screen_test` 按新的接法改过，都通过。
- Vita3K 走完整局并截图：在选项里打开「自动」以后开始，名次画面里自己是良 0、可 1、不可 2、连打 81，都来自脚本的敲击，不是自动。退出房间、回到主菜单也走过。
- 主机画面 135 张与改动前逐字节相同；文件夹曲库的 133 张也相同。
- 两条回归基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- `test.sh` 全套：64 行 `ok`（含文字表检查），5 项照旧跳过（`curtain`、`digits`、`don`、`skin`、`webp`），0 项失败。文字表 620 条，0 条有误。
- AddressSanitizer（`room_round`、`room_select`、`room_screen`、`room_parts`、`multi`、`multi_server`、`friends`、`seats`、`result`、`select`、`touch`）和 ThreadSanitizer（`room_round`、`room_select`、`room_screen`、`multi`、`multi_server`）没有报告。ThreadSanitizer 下 `room_round_test` 起初有 6 项因等得不够久而失败，把测试里的等待加长后通过，游戏代码没有因此改动。
- 这一轮查出并改好的：结果画面用了选曲的一张图（1,320 KB），回到房间后没有归还。

![主机，中文：等待、演奏、问是否离开、结果、名次、大厅](round60/host_zh.png)
![主机，英文和日文，最长的名字](round60/host_en_ja.png)
![Vita3K](round60/v_flow.png)

### 没有验证

- **真机上的一切**：帧率、显存、触摸「退出」、演奏中断开无线网络。
- **真实的房间服务器和真实账号**：都没有用过，也没有向真实服务器发过成绩。上传只在测试里由假的接口确认；Vita3K 里没有账号，不会上传。
- 其他成员都是测试扮演的，没有和电脑上的上游客户端打过一局。
- 触摸打鼓时，左上角「退出」和旁边的鼓面会不会误触。

### 发现但没有改的问题

`curtain.c` 76 行的 `curtain_free()` 想归还彩虹幕的图，但给出的名字是 `global/rainbow_transition/.png`，对不上任何文件，所以什么也没有归还（bfda418 起就这样，单人演奏也有）。
这些图解码后共 6,257 KB，一直留在显存里。改好以后单人演奏每次载入都要重读，开销会变，所以这一轮没有动，只在回到房间时由房间自己归还。要不要改由用户决定。

### 放开正式版入口还差

- Entry 上的联机板子，以及打开 `OTPV_ROOMS`。
- `CMakeLists.txt` 里给正式版删掉 `room_bg.png`、`clock.png`、`bar.png` 的一段要去掉（259–261 行）。
- nghttp2 的 MIT 许可放进安装包。
- 用真实账号和真实服务器打一局，并在真机上走完下面「待办」里的步骤。

### 安装包

正式版 76,789,861 字节，SHA-256 `32c86a621f2fa4885a4d88a41f7e0c297c72ad443935db54f1707e816cfc204b`。第五十九轮是 76,788,783 字节，多 1,078 字节。
`eboot.bin` 3,733,247 字节（之前 3,732,625），SHA-256 `dd3262595022a08da776c258653a52d7b42135be5b52e5aa711b3acca0e4dced`。
正式版的符号表里没有 `room_play`、`room_result`、`room_select`、`room_screen`、`launch_round`、nghttp2 和房间会话；包里没有 `room_bg.png`、`clock.png`、`bar.png`。第五十二轮的零件（`room_parts.c`）和它的图从那一轮起就在包里，没有代码调用。
测试包 77,333,101 字节，SHA-256 `fb9c9dd60ad43ce358b5e8df7ff3bcc0d01bdf35eb1abfdcd33e05e6f6bb9d63`。
都在 macOS 上打的包（Linux 构建机不在线）；重新打包时 VPK 的 SHA 会变，`eboot.bin` 的不变。

## 第六十一轮：远程双人的演奏（2026-12-25，macOS）

第五十八轮的房间会话（`remote.h`）和第五十六轮的两条轨道（`second_seat.h`）接在了一起：载入、约定时刻开始、演奏、结束、存成绩。
**只进主机工具和 `OTPV_BENCH=1` 的包，正式版没有入口。** 房间画面和两行的结果画面是另一轮的事，这一轮打完后显示的是单人的结果板。

### 上游依据

- `Play/RemoteMode.cs`：没有暂停和重来（47–49）、两边的选项（56–67）、等同伴和约定时刻（101–121）、离开要按两次（139–150）、演奏中取消和切到后台（152–163）、上报（171–176）。
- `Play/RemotePairMode.cs`、`Play/RemoteHudView.cs`、`Play/LaneNotice.cs`：第二条轨、「退出」牌、等待和断线的提示。
- `Scenes/SongLoadingScene.cs` 117–159：`LoadRemote`、`PreparePartner`，以及中途放弃（`GivenUp`，31）。
- `Remote/RemoteOutcome.cs`：双方的结果和差异。
- `Scenes/ResultScene.cs` 177、196：`SaveRemoteScore`，只存自己的一份，带比赛编号和座位（1 或 2）。
- `Online/OnlineClient.cs` 533：目录里的 `remoteScoreMatchVersion` 必须是整数 1。

### 改动

| 文件 | 内容 |
| --- | --- |
| `remote_play.h/.c` | 一首歌从载入到结束，是第二个座位的一种玩法 |
| `remote_charts.h/.cpp` | 在自己的线程里算两份谱面的摘要 |
| `remote_outcome.h/.c` | 结果数据，给结果画面用：双方的数字、在本机重算的对方数字、差异、对方的状态 |
| `audio_pace.h/.c`、`audio_vita.c` | 让音乐的第一个采样落在约定的时刻 |
| `second_seat.h`、`game.c` | 第二个座位可以自带歌曲、决定何时开始、能否继续、怎样离开 |
| `online.*` | 读 `remoteScoreMatchVersion`；成绩带 `match`；成绩按谱面的 1P、2P 侧上传 |
| `bench_line.c`、`bench_vita.*` | 测试包的 `remote` 动作：自己进房间、自己打、把几个时钟写进日志 |

**怎样进入**：房间画面每帧在 `remote_look` 之后调 `remote_play_launch(g, state, back)`。返回 1 起由演奏接管，直到 `back` 画面重新打开。

**存成绩**：

- 对方的那一份只用来显示和比较，不保存，也不上传。
- 服务器不收远程双人的成绩时，这一份留在上传队列里，等它收了再传；不会去掉编号单独上传。
- 服务器以 400 拒收时也留下，等下一次读到目录再试。

### 约定时刻怎样对齐

双方约定的是歌曲 0 点在服务器时钟上的时刻 `zero_at`，会话把它换成本机的进程时间。

移植版的音频线程每次交出 256 个采样（5.33 毫秒）。`sceAudioOutOutput` 返回时，系统刚开始播放交出的那一份。
因此从最近 32 次返回里最早的那个节拍，可以推出下一份何时开始响。开始时在音乐前补上算好的静音，每交一份都重算一次，直到音乐的第一个采样交出去为止。

- **能校正到什么程度**：主机上模拟这段计算，误差不超过 10.9 微秒；音频端口慢百万分之一百时不超过 28.0 微秒。这只是计算的误差。
- **校正不到的**：系统收下声音以后到喇叭或耳机出声还有多久，程序量不到，没有计入。蓝牙耳机会晚得多。
- **开始以后不再校正**（已定，照上游）：游戏时钟跟着音乐走，和单人一样。声音线程若被耽误，音乐会一直晚下去。这不影响计分，因为判定用的是自己的时钟，对方收到的是谱面上的时刻。
- **来不及**：收到约定时，剩下的时间少于自己需要的提前量，就回答「不行」，服务器取消这一局，双方回到房间。
- 单人的开始仍走原来的路，歌曲时钟（`song_clock.c`）没有改。

### 与上游不同

- 对方的自定义咚酱外观没有随房间成员发来，第二个咚酱用默认的样子。
- 切到后台或待机由电源回调得知，回来后离开这一局；上游由 Unity 的暂停事件得知。
- 摘要在另一个线程里算，算完才报「载入完成」；上游在主线程里算。
- 谱面有 1P、2P 两侧时，歌曲列表只显示一侧的最高分。打的是另一侧时照样上传，本机列表不改。
- 服务器的歌曲列表还没有到，或列表里没有这首歌时，本机成绩记在房间给的那首歌名下，和联机演奏一样。幽灵对战在这种情况下不记。
- 演奏中房间发来的通知没有显示，留给房间画面那一轮。
- 一个人进房间打（世界模式）没有做。

### 验证

**两个主机程序互打**：新测试 `remote_play_server_test`，用 `grpc_server.py` 的本机假房间，网站也是假的。

| 情形 | 查了什么 |
| --- | --- |
| 连打三首 | 自己在上、在下；两人难度、侧别、选项不同；分歧、くす玉、ランダム。本机对对方的重算，与对方自己的数字逐项相同 |
| 断线 5 秒再续上 | 自己照常打，鼓点不缺，双方数字仍相同 |
| 对方中途离开 | 轨道压暗并写「对方已离开」，自己打完 |
| 服务器取消 | 停止演奏，回到房间 |
| 载入失败 | 下载失败、谱面读不了、谱面摘要不同、音频摘要不同，各报上游的代码 |
| 开始时刻来不及 | 回答「不行」，之后能再打一整首 |
| 对方晚 2.5 秒 | 不等他们的结束动画 |
| 对方断线不再回来 | 自己打完，结果里没有对方的数字，也不显示成 0 |

成绩在假接口里只收到一份，带对的编号和座位。两个主机程序的歌曲 0 点最后一次整套测试里相差 0.01–0.24 毫秒，它们用的是同一台电脑的时钟。

上游的 `AKusudamaShownAsABalloonCountsAsAKusudama`（第五十一轮留下的）搬进了 `second_seat_test`，36 种组合都通过。

**其他**

- 单人不变：主机预览图 135 张、文件夹曲库的 133 张，与改动前逐字节相同。
- 计分基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- `test.sh` 全套：71 项 `ok`，5 项照旧跳过（`curtain`、`digits`、`don`、`skin`、`webp`），0 项失败。文字表 627 条，0 条有误。
- AddressSanitizer 和 ThreadSanitizer 各跑了 11 项，都没有报告：`remote_play_server`、`remote_server`、`remote`、`remote_session`、`remote_timing`、`remote_playout`、`second_seat`、`online`、`room_round`、`audio_pace`、`branch`。

![主机：等待、自己在上、自己在下、断线、对方离开、再按一次离开](round61/host.png)

### Vita3K

测试包连本机的假服务器，和一个主机程序打网站上的一首 30 秒的歌（Fanmade `2306bed0…`）。进房间前以游客进入，没有账号，所以没有上传任何成绩。
**这些数字都来自电脑上的模拟器，不代表真机。**

- **计数**：打完 4 首，自己在上 1 首，在下 3 首，本机重算的对方数字都与对方相同（0 处不同）。
- **歌曲 0 点**：比较了 6 首的开头，两边相差都在 1 毫秒以内，这也是测法的精度。模拟器的日历时钟慢 115–291 毫秒，已用日志行上的电脑时间扣掉。
- **同一音符的时间差**：以约定的时刻为准，主机程序按会话时钟走，差不多是 0；模拟器里的谱面在多数时候晚 2–10 毫秒，最多 17 毫秒。
- **有一次差得多**：其中一首晚到 70 毫秒，音乐最多晚 102 毫秒。当时这台电脑很忙（负载约 27），模拟器掉到 53 帧，声音交得晚。音乐晚了以后没有追回来，原因见上面「开始以后不再校正」。
- **每帧耗时**：演奏中更新、咚酱和绘制合计，每两秒的平均值中位数是 4.5 毫秒（自己在下）和 4.9 毫秒（自己在上），最大 10.4 毫秒。最长的一帧 42 毫秒，电脑很忙的那次 77 毫秒。
- **贴图**：日志每两秒记一次，这几次记到的最大是 93,672 KB，但真正的峰值会漏掉。每帧都记的数字在下面「和幽灵对战合并」里，是 108,540 KB。`refused` 和 `lost` 都是 0。
- 载入时有 58–151 毫秒的长帧。单人载入的旧日志里也有 58–98 毫秒的，没有在同一条件下对比过。

![Vita3K：等待、自己在下、自己在上、单人的结果板](round61/v3k.png)

### 没有验证

- **真机上的一切**：开始时两边的声音差多少、帧率、待机后回来、断开无线网络。
- **真实的房间服务器、真实账号**，以及和电脑上的上游客户端对打。
- 声音从系统到出声的延迟，要有录音才能量。

### 和幽灵对战合并

第五十七轮的幽灵对战用普通合并并了进来，两轮各写的一套合成了一套：

- 模式自带的歌曲只经过 `song_brought`，记本机成绩只经过 `song_kept`，回到哪里只经过 `way_back`。
- 好友看到的状态用 `SecondSeat.activity`，远程双人写 `remote`。
- 成绩按侧上传都由 `make_play` 按 `own_side` 决定，幽灵对战和远程双人走同一段代码。`ghost_battle_test` 查了 1P、2P 两侧。
- 合并时 `remote_play_server_test` 查出一处：列表还没有到时，远程双人的本机成绩没有记下来。已改好，规则见上面「与上游不同」。

合并后重新验证：

- `test.sh` 全套：73 项 `ok`，5 项照旧跳过，0 项失败。文字表 629 条，0 条有误。
- AddressSanitizer 和 ThreadSanitizer 各 17 项，都没有报告：上面的 11 项，加上 `ghost_battle`、`ghost_flow`、`ghost_select`、`seats`、`result`、`friends`。
- 单人和幽灵对战不变：主机预览图 136 张、文件夹曲库的 134 张，与合并前的 ce7fad3 逐字节相同；两条计分基线不变。
- Vita3K，远程双人：自己在下、在上各打完一首，并开始了第二首。重算 0 处不同，4 次开始的歌曲 0 点都相差 1 毫秒以内。谱面最多晚 30 毫秒，音乐最多晚 70 毫秒，当时电脑负载约 30。
- Vita3K，幽灵对战：Entry 的板子、服务器、对战、两块结算板、判定详情、结果板、返回 Entry 都走完，画面和用 ce7fad3 的测试包走出来的一致。

**贴图峰值**（Vita3K，测试包现在每帧都记，换画面时写出最大值；上限 113,664 KB）：

| 走法 | 载入 | 演奏，含结尾预读结算板 | 换到结算的那一刻 |
| --- | --- | --- | --- |
| 远程双人，自己在下 | 108,417 KB | 104,040 KB | 105,937 KB |
| 远程双人，自己在上 | 108,540 KB | 107,588 KB | 108,246 KB |
| 幽灵对战 | 76,342 KB | 107,630 KB | 107,630 KB |

离上限最少还有约 5,100 KB，`refused` 和 `lost` 都是 0。远程双人现在只有一块结算板，两行的结果画面接上以后要再量一次。

### 安装包

合并后由 1d58b57 的源码在 macOS 上产出（Linux 构建机不在线），之后只改了文档。

正式版 76,862,565 字节，SHA-256 `6c8b2fad895fd31ba1fc39f03642096091b2d15c3b6cbc6617fd6977720045f9`。
`eboot.bin` 3,752,894 字节，SHA-256 `10f00ce2456c3a57d6b7f7a3383b687d034c7c5ff15d213340744642d13b8af7`。
正式版的符号表里有幽灵对战，没有 `remote_play`、`remote_charts`、`remote_outcome`、房间会话、房间画面和 nghttp2。
测试包 77,479,074 字节，SHA-256 `85aee7e8b861d756b8dfd8a4c300da341c881b2822e510fec9b31eaa9857adf0`，`eboot.bin` 3,955,021 字节，SHA-256 `afb0c48952760c38bb54a9d9c935d7ed8b8cdb8e5fcec9f7ba3f1b0ce7ce093e`。
重新打包时 VPK 的 SHA 会变，`eboot.bin` 的不变。

## 第六十二轮：远程双人的房间、选曲、设置、载入和结果（2026-12-25，macOS）

远程双人分步表（`docs/feasibility/B4-remote.md`）里的 R5。会话是第五十八轮的，演奏（R4）是第六十一轮的，已把 `feat/remote-play`（含第五十七轮的幽灵对战）合并进来，重复的提交以那边为准。现在一局可以从头走到尾：进房间、选歌、设置、载入、演奏、两行结果、再来一首。
**只在主机工具和测试包里有，正式版没有入口，也不含这些画面**（`OTPV_ROOMS`）。`modes.h` 的 `REMOTE_TWO_PLAYER_SCREEN` 仍是 `-1`。

### 上游依据

| 内容 | 位置（502a34d，`Assets/OurTaiko/Runtime/` 下） |
| --- | --- |
| 房间画面的各个状态、按钮、两边的人 | `Scenes/RemoteRoomScene.cs`、`Scenes/RemoteRoomScene.Build.cs` |
| 什么阶段在哪个画面、显示哪一种 | `Remote/RemoteFlow.cs` 51–75 行（`SceneFor`） |
| 提示、倒计时、对方是谁、何时换画面 | `Remote/RemoteDirector.cs` 150–312 行 |
| 选曲里多出来的文字、选定和返回 | `Scenes/SongSelectManager.Remote.cs` |
| 载入时两人的名牌和状态 | `Remote/RemoteLoadView.cs` |
| 两行结果、再来一首、自己的详情 | `Scenes/ResultScene.Remote.cs` |
| 自己的咚酱站在哪一边就用哪一边的底色 | `Chara/DonLooks.cs`（`For(seat, side)`）、`Remote/RemotePlayers.cs` 15–22 行 |
| 文字（英、日、简中） | `Remote.csv`，新表 `port/app/i18n/remote.csv` 102 行 |
| 应有的行为 | `Tests/Finished/PlayMode/RemoteRoomFlowTests.cs`、`Tests/Finished/EditMode/RemoteFlowTests.cs` |

### 改动

- `remote_flow.c`：`RemoteFlow` 的规则，只算不画。
- `remote_screen.c`：房间画面。三块板子、输入号码、等待、碰面、设置、被回绝、断线、结束。用第五十二轮的 `plates`、`room_parts`，没有另写一份。
- `remote_load.c`：载入时两人的名牌和「载入中／准备好／重连中」。
- `remote_result.c`：两行结果和三个按钮。字和数字的画法与联机名次画面合用（`room_result_word`、`room_number`，从 `room_result.c` 里放出来，画法没有变）。
- `remote_scene.c`：把上面几个接进游戏。何时换画面、两个咚酱和名牌站哪里、归还哪些图，都在这里。
- `game.c`：新画面编号 11（`OTPV_SCREEN_REMOTE`）；选曲、载入、结果、登录、评价各多一个「在远程房间里」的分支。单人和联机不走这些分支。
- **设置只有难度和四项选项**（流速、阴阳、消失、随机）。远程固定手动演奏、标准判定，所以没有「自动」和判定两项，进演奏时也会关掉自动。
- **选曲**：轮到自己才进，右上角写轮到谁、剩余时间和回绝原因。房间不认识的歌（没有来源编号，或来源不是这台服务器）在本机就回绝，不发出去。
- **号码**：手指点数字板，或方向键加 ○。
- 测试包新动作：`duo <端口>` 用本机假服务器进远程房间，`plate <名字>` 按下一个按钮（`bench_vita.h`）。

- **2P 一侧的咚酱**（`don3d_mirror`）：上游的 2P 有自己的动作（`animations.glb` 里的 `…_mirror`），这里把 1P 的动作左右对调算出来，装扮上的字和花纹不会反。`feat/remote-play` 里幽灵结果板用的是另一种同名的做法（把整张画面翻过来），合并时只留了这一种，`gfx_model_show` 去掉了那边加的参数。幽灵结果板右边的咚酱因此有细小的像素差别，看起来相同。

### 和演奏（R4）的接缝

| 谁调用 | 什么 | 何时 |
| --- | --- | --- |
| 房间 → 演奏 | `remote_play_launch(g, s, OTPV_SCREEN_REMOTE)` | 房间画面每帧；阶段到了载入它才开始。没有比赛时也要叫，它才会忘掉上一个房间的那一局 |
| 房间 → 演奏 | `remote_play_on()`、`remote_play_now()` | 演奏期间从这里看会话，其他时候用 `remote_look()` |
| 房间 → 演奏 | `remote_outcome()` | 有值，结果画面就画两行 |
| 游戏 → 房间 | `remote_scene_follow(g, dt)` | 每帧，在 `g->second->frame` 之后 |
| 房间 → 会话 | `remote_take()` | 只有 `remote_screen.c` 取事件，演奏不取 |
| 房间 → 会话 | `remote_forget()` | 离开这个模式时一次 |

### 与上游不同

- **两行结果时不载入结算画面的图。** 上游把两行盖在自己的结算画面上。这里两行单独一张画面，按「我的成绩详情」才载入结算图；演奏背景在那之前已经归还。
- 载入画面上的两个咚酱等幕布合上后才淡入：每人只有一套模型，幕布合上前还站在房间里。
- 对方的咚酱和名牌是默认样子，只写名字。会话给的只有名字，没有去取对方的公开装扮。
- 选曲里自己的咚酱仍在左下角，只换颜色和「2P」标记。
- 没有复制、粘贴号码的按钮：Vita 上没有可用的剪贴板。底部多一行按键提示。
- 右上角的提示若只剩一个标点落到第二行，字从 25 缩到 23。

### 暗号

第四十轮已经做好识别、存盘和测试（`modes.c`、`modes_test`），这一轮没有改。现在 A 是 ○、B 是 ×，**由用户定**。建议保留：手柄上 A 在右、B 在下，与 ○、× 的位置相同；○ 是确定，× 是返回，也和 A、B 的用途一致。星数按钮同时打开世界模式，这一轮不做。

### 费用

Vita3K，测试包，没有账号的存储卡，本机假服务器，一首 30 秒的歌，两种走法（打两首，第二首中途离开；打一首，中途断线）。测试包每帧都记贴图，换画面时写出最大值（第六十一轮合并时加的）；上限 113,664 KB，`refused` 0、`lost` 0：

| 画面 | 贴图峰值 KB |
| --- | ---: |
| 房间 | 37,911 |
| 选曲 | 85,323 |
| 载入 | 81,887 |
| 演奏，含结尾预读两行的图 | 91,237 |
| 换到两行结果的那一刻 | 91,735 |
| 两行结果、自己的详情、再回来 | 85,786 |
| 换到选曲的那一刻 | 88,042 |

- **看过「我的成绩详情」后回到两行，会归还详情的图。** 不归还时，再来一首要同时放着详情和选曲的图，同样的走法峰值是 107,163 KB，只剩 6,501 KB；归还后全程峰值 91,735 KB，剩 21,929 KB。代价是再看一次详情要重新读图，和第一次一样。
- 停在两行时约 28,652 KB，停在详情时约 52,495 KB。可行性文档担心的「结果页只剩 5,424 KB」不会出现：演奏背景、两行、详情、选曲的图不会全部同时在。
- 演奏背景每次随机，最重的那种会比表里高。第六十一轮量到过 108,540 KB，那时还没有两行的结果画面。
- 主机上连打四首，每次停在结果画面时的贴图是 21,294–22,421 KB，没有越积越多。

### 验证

- `test.sh` 全部：76 项通过，0 失败，跳过 5 项（curtain、digits、don、skin、webp，要另给参数，与之前相同）。`strings.py --check`：731 条，0 wrong。
- `remote_scene_test`（新）：整个游戏加真的会话，服务器由测试扮演。分 12 部分：按键走四首、触摸走一首、选曲回绝、设置、载入失败、每个阶段对方离开、每个阶段断线、结果的每种情形、三语文字宽度、没有账号。共 502 项，0 失败。
- `remote_screen_test`（新）1,158 项，`remote_flow_test`（新，照 `RemoteFlowTests`）226 项。
- ASan、TSan：合并后各跑 13 项：`remote_scene`、`remote_screen`、`remote_flow`、`remote_session`、`remote_play_server`、`remote_server`、`room_parts`、`room_select`、`room_screen`、`room_round`、`second_seat`、`ghost_flow`、`ghost_battle`，最后都通过。第一次在电脑负载 30 以上时，两种都有 `remote_play_server`、`remote_scene` 两项失败：测试赶不上时间，其中一处是测试自己有先后竞争，已改；ThreadSanitizer 还报过一次程序退出时 `stage.c` 的读图线程没有 `join`，重跑没有再出现。没有数据竞争的报告。
- 验收时又跑了 `room_round_test`（第六十轮的）：ThreadSanitizer 报了测试自己的竞争，假的上传函数先加计数、后写成绩，主线程可能读到一半。游戏的代码没有问题。改成最后加计数以后，ASan、TSan 各跑两次都通过。
- 单人和联机不变：主机预览图与合并进来的 `feat/remote-play`（07bd858，之后那边只改了测试包和文档）逐字节比较，136 张和 134 张，都没有差别。合并之前与起点 b3230a4 比，135 张和 133 张，也没有差别；合并后与 b3230a4 的差别来自第五十七轮。`score=1005500 good=131 rolls=99 max_combo=131`；`score=1000230 good=77 max_combo=77`。
- Vita3K 走过：开房等待、取消、没有这个号码、加入、设置、载入、演奏、两行结果、详情、再来一首、选曲、第二首、中途离开、演奏中断线约 5 秒后自己回来（「已重新连上」）、回主菜单。

截图：`round62/host_zh.png`、`round62/host_en_ja.png` 是主机软件绘制的，`round62/v_flow.png` 是 Vita3K 的窗口；都不是上游的截图。图里的名字是自制的。

### 途中改正的

- 看完自己的详情再来一首时，详情和选曲的图同时留着：见「费用」。
- 从房间进过一次「输入号码」后，下一次打开还停在数字板上。
- 结果画面还开着、下一个房间已经在找人时，两行的名牌会对调：现在按那一局的座位画。
- 假服务器（`grpc_server.py`）：打完一首就换选歌的人，与上游测试的假服务器一致（`RemoteRoomFlowTests.cs` 148 行）；用默认账号续接时也回到双人房间。

### 途中发现、没有改的

**两个线程同时调用 C 库的 `fopen`，可能让程序退出。** Vita3K 走两首的流程有一次在载入时停掉：读地址 0x4，位置在 `_lseek_r`（`__vita_fd_grab` 没有找到文件号）。出错前同一毫秒里有两个文件被打开（歌曲的 ogg 和 tja）。
反汇编看到 vitasdk 的 newlib 给 `FILE` 找空位的 `__sfp` 没有上锁，`__sfp_lock_acquire` 是空函数，所以两个线程可能拿到同一个 `FILE`；一边关掉，另一边就用着已经关掉的文件号。
这个原因是推断，没有重现。手上 120 份 Vita3K 日志里只有这一次。正式版用的是同一个库，单人演奏也有多个线程读文件，所以不是远程双人才有，真机上应当也有。
建议另开一轮：链接时用 `-Wl,--wrap=__sfp`，在找空位的几微秒里上锁，不用动各处的 `fopen`。

### 没有验证

- **真机上的一切**，包括帧率、触摸号码板会不会按错。
- 真实的服务器和上游客户端；TLS 上的房间。
- `remote_play_server_test`（第六十一轮的）在电脑负载 30 以上时失败过几次，两边开始的时刻差得太多或敲击赶不上；负载低时重跑和整套里都通过。
- 两人都穿装扮时的贴图占用。
- 没有和上游程序的画面逐张对比，位置照的是源码里的数字。

### 放开正式版入口还差

- `modes.h` 填上画面编号、打开 `OTPV_ROOMS`；`CMakeLists.txt` 里给正式版删 `skin/remote` 的一段去掉。
- 用户决定暗号的 A、B；nghttp2 的 MIT 许可放进安装包。
- R6：与上游客户端、两台真机联调。

### 安装包

由 1e0d0a6 的源码在 macOS 上产出（Linux 构建机不在线），之后只改了文档和一个测试。重新打包时 VPK 的 SHA 会变，`eboot.bin` 的不变。

正式版 76,868,667 字节，SHA-256 `c463617e56ef2b13bfb6944d92b828b0cdb3fff1101d3b9731f7d0d5b3b4729c`（先前写的 76,957,321 字节是用旧的素材缓存打的包，三张结算图没有缩到一半，已用 `build.sh --assets` 重做）；`eboot.bin` 3,759,136 字节，SHA-256 `5a558300a763db2df3fe327d3d2023600759584fda1bcb8ae327839d01b43c93`。
正式版的符号表里没有 `remote_screen`、`remote_scene`、`remote_result`、`remote_load`、`remote_flow`、`remote_play`、`remote_outcome`，包里没有 `remote_bg.png` 等四张图。
测试包 77,957,417 字节，SHA-256 `96d04df7b764e9fee9825b1fa6e8d83781c883d89b1d652f2c1c7f1f872aeb5a`；`eboot.bin` 3,984,961 字节，SHA-256 `6dedd390762be2a4f91a501b974b802d00f1e7429a61ff3e0c5801bc078b1e85`。测试包也是用旧的素材缓存打的，结算的贴图因此只会比表里的低。上面的贴图峰值就是这个 `eboot.bin` 走出来的，Vita3K 的截图来自合并之前的测试包。

## 第六十三轮：同时打开文件不再崩溃（2026-12-25，macOS）

上游没有对应的内容，这是 VitaSDK 的 C 库的问题，从移植版最早就有，所有模式都受影响。

### 原因

- `fopen`、`fmemopen` 都从 `__sfp` 拿一个空的 `FILE`。反汇编 VitaSDK 的 `lib_a-findfp.o`：找空位和占空位之间没有锁，`__sfp_lock_acquire`、`__sfp_lock_release` 是空函数。
- 两个线程同时进来会拿到同一个 `FILE`。一边关掉，另一边就读到别人的内容，或者用已经释放的内存。
- 游戏里有好几个线程读文件：图片、封面、曲库、谱面、音乐、日志。第六十二轮在 Vita3K 载入时退出过一次（`_lseek_r` 读地址 0x4），与此相符，但那一次本身没有重现。

### 改动

- `locks_vita.c`：拿 `FILE` 和还 `FILE` 时持有 `malloc` 的锁。`__sfp` 自己就会调用 `malloc`，这把锁可以重入，也已经会让拿着锁的线程先跑（第四十三轮），所以不另占信号量。
- 测试包新动作 `files <n>`：四个线程各开、读、关 n 次，数出拿到别人的 `FILE` 和读错内容的次数。

### 验证

| Vita3K，同一脚本，四个线程各 20,000 次，共三轮 | 结果 |
| --- | --- |
| 改前 | 第一轮就崩溃：`_ftello_r` 读到无效地址 |
| 改后 | 三轮走完，拿到别人的 0 次，读错 0 次 |

- 改前的包只跑了一次。这个脚本比真实的游戏密得多，不能由此推算平时多久会遇到。
- 正式包反汇编：三处调用都走加锁的版本。主机的代码没有改，没有重跑主机测试。
- **没有验证**：真机。也不能说以前真机上的任何一次退出就是它。

### 安装包

macOS 产出，以 `test/first-batch`（315dbb0）为基础：76,201,300 字节，SHA-256 `b07543e6d6f2e038fa36c907c7de19f7008ff9e47e954cec4537c200eef89ba7`。
`eboot.bin` 3,674,716 字节，SHA-256 `c657008f0c162fc99ba92c8c507934b1aba6e0b94cca048ff7287097b0234022`。

### 第二批总安装包（第二版）

`test/fourth-batch`：第一批，加 PR #14 到 #29。macOS 产出，76,868,841 字节，SHA-256 `9a25f364c72c1cdf3e1577820d290a6a9feee1d8484a29cf0bacc317de34fcf1`；`eboot.bin` 3,759,257 字节，SHA-256 `914f4647575b17f64c9abc37b83f4f9aa476d8575e150970a6f6ffba829823fa`。打包以后只改了文档和一个测试。

- 整套测试没有失败，5 项照旧跳过；两条计分基线不变。
- Vita3K 走通幽灵对战和单人各一首，贴图最高 112,100 KB（上限 113,664 KB，单人结算；结尾的预读本来就会用到接近上限），`refused` 0。
- **Vita3K 里文字偶尔花掉，是模拟器的贴图缓存**：第一次走的截图里有两处。临时加了核对，逐个比较字的贴图在内存里和写进去时是否相同，再走 10 次；其中一次又花了，当时 1,614 个字全部相同。与第三十三轮「文字偶尔缺几个字」是同一回事。真机没有验证。

## 第六十四轮：真机验收后的七项修复（2026-12-26，macOS）

PR #30（0d8a44e）真机验收提出七个问题，任务书是 [`docs/PR30_FIXES_AND_NEXT.md`](../PR30_FIXES_AND_NEXT.md) 第 1 节。七项各在自己的分支上做，再合到 `fix/pr30-p0`，以 `test/fourth-batch` 为基。上游仍以 502a34d、默认皮肤 4d67377 为准。**这一轮没有在真机上跑过**，真机步骤见 [`docs/reports/p0-steps.md`](../reports/p0-steps.md)。

| 项 | 找到了什么 | 改了没有 |
| --- | --- | --- |
| 1 背景闪烁 | 所有横向滚动的背景都忽清忽糊，每 2 或 4 帧一轮；另外转动的部件每秒有一帧画成外接矩形（common_3、toho） | 都已改。要真机确认 |
| 2 完成演出 | 截图里的演出不缺图；白色圆弧是触屏鼓，下轨的字按上游 2.98 秒收走。另有层级画错 | 层级已改，那两处与上游相同，没有动 |
| 3 结算界面 | 面板没有用原版素材；录像那块板缺「调整 A / B」 | 已改。照片标题条下沿的杂点来源不明 |
| 4 小咚漏音符 | 动作规则与上游逐帧一致，本来就只有约一拍。两只咚都穿服装时，表情可能晚到 | 晚到已改，时长没有动 |
| 5 贡献者 | 读的是上游仓库里的旧快照 | 已改，4 人变 6 人 |
| 6 连打衔接 | 条身最后半个纹素混进图集里的邻居 | 已改 |
| 7 固定音量 | 按歌调整，歌曲中途会变小声，并大量削顶 | 已改，每首歌固定 0.202 倍 |

### 合并后的检查

各项小节里的测试数字是在各自分支上的；下面是七项合在一起以后的。

- 整套测试 82 项通过，0 失败，5 项照旧跳过（curtain、digits、don、skin、webp）。`strings.py --check`：729 条，0 错。
- 相关的 18 项在 ASan 下通过，没有报告；24 项在 TSan 下跑过，只有一处竞争，在 `don_two_test` 自己的假时钟上（不是游戏的代码），已改，咚酱的四项重跑通过。TSan 是在合并「不再写深度」之前跑的，那一处只在 Vita 专用代码里。加上滚动背景的改动后，整套、相关的 ASan 8 项和 TSan 4 项、两条基线都重跑过，结果相同；预览图只有演奏和练习的画面变了。
- 两条计分基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- Vita3K 走了三次（第三次是第二版，幽灵对战接单人，贴图最高 107,824 KB，其余相同）；前两次：幽灵对战一次，幽灵对战接单人一次，游客、没有人敲鼓。贴图最高 107,604 KB（上限 113,664 KB），71 行 `fps` 全是 `refused 0, lost 0`、`starved 0`、`clipped 0`、`edges … 0 off`；歌曲都是 `0.202`；没有缺图。结算标题条下沿是干净的渐变，没有照片里的杂点。
- Vita3K 的 `gpu check` 全是坏值，因为它不把 GPU 画的内容交回 CPU，不能当结果；`late` 在它里面一直增长，也不能代表真机。

### 1. 演奏背景闪烁

![1-turning-part](round64/1-turning-part.png)

#### 现象与重现
- 主机上按 59.94 Hz 逐帧画 35 秒（2,100 帧），改前与改后（改后逐件等于上游算法）比较：
  - `common_3+common_1`，两条轨：37 帧有像素相差超过 16，大多正好隔 60 帧一次，每次只有一帧；最多 13,114 个像素，最大差 222。
  - `toho`，单人：126 帧，最多 183 个像素，最大差 241。
- 图：`round64/1-turning-part.png`（第 1973～1975 帧，上排改前，下排改后）。中间一帧的气球突然变宽。
- 另一处（第 3 项转来）：真机照片里最上、最下各两行是没有重复过的原始内容。

#### 上游依据
- `Runtime/Chara/Otanim.cs:356` FrameAt、`:515` Sample：四个角各自向下一帧插值，按插值后的四边形画。
- 原始数据没有「一帧有、一帧无」：另写的解析器查了 69 个公开背景文件，common_0～5 和 toho 的 header 都是 0 处。

#### 根因
1. **已在主机证实**：`otanim.c` 的 `is_upright(here, p)` 只看当前帧。部件本帧是正的、下一帧开始转时，插值后已是斜的，却画成外接矩形，下一帧又恢复。只有带转动部件的背景会这样：common_3（含 `_2p`）、toho 的 header，以及 common_3 的 scene。**common_4 没有这种部件，这一条解释不了 common_4。**
2. **边缘两行：现象已由照片证实，原因未定。** `show_edge` 开始场景是成功的（推断：失败会等 GPU，而迟到帧的 end 只有 0.7～1.7 ms，GPU 用了 4.5～7 ms），但像素没写进去。
   - 它**不是**演奏时闪烁的原因：只画背景时，这四行 120 帧里逐帧变化为 0，一直是底色 (165,44,36)，看上去是固定的暗红线。
3. **同深度取舍：按重放结果看，不像是 common_4 的原因，但依赖已去掉。** 旧代码里半透明部件与下面的不透明部件、以及半透明部件彼此之间，深度完全相同，能否画上靠「相等也通过」。
   - 假设 GPU 对每个三角形的深度有 ±1/2^24 的误差，在主机上重放旧代码：common_4 背景平时每帧约 3,800 个像素新出错；过线换色的十几帧里，每帧约 21,900 个，最多 52,123 个，看上去确实是一块一块地闪。
   - 但同一假设下，分数、连段数、判定数和小咚的脸每一帧都会缺三角形。真机照片 `ending-missing-textures.png`（旧包）里这些字全部完整，用户也没报告。所以这一条**有反证，不提为首要嫌疑**。只有一张照片，不能完全排除。
4. **滚动时忽清忽糊：所有背景都有，common_4 也有。** 见下一节。

#### 全部背景：滚动时忽清忽糊（第三轮，2026-12-26）

用户指出不止 TOHO 会闪，于是把上游公开的 69 个 `.otanim` 全部查了一遍。

![连续四帧](round64/1-scroll-flicker.png)

- **根因。** 上游的背景大多以每帧 1 或 1.5 像素（1080p）横向滚动，移植版的画面和贴图都是一半大小，变成每帧 0.5 或 0.75 像素。双线性采样时，正好落在像素上的那一帧清晰，落在两个像素之间的那一帧模糊，于是每 2 帧或每 4 帧一轮，花纹里的细线以 30 或 15 Hz 闪。上游在 1080p 上，每帧 1 像素的层完全没有这个问题。所有会横向滚动的背景都受影响，与 GPU、日志里的掉帧无关。
- **量法。** 每套背景画连续 90 帧，量每个 16×16 小块的对比度逐帧起伏多少，与上游算法按 1080p 画好再缩小的结果比。共 84 种有滚动的画面（头图、场景、过关层，过关前后各一次）：

| | 改前 | 改后 |
| --- | --- | --- |
| 起伏是上游的几倍，平均 | 1.27 | 0.79 |
| 比上游多出 15% 以上的 | 40 种 | 2 种 |
| common_5 头图 | 1.75 | 0.88 |
| common_4 头图 | 1.39 | 0.95 |
| common_3 过关层 | 2.75 | 1.34 |
| common_0 过关层 | 2.20 | 1.13 |
| IA、GUMI、MIKU 头图 | 1.93、1.84、1.64 | 0.81、0.84、0.88 |

- **改动。** `otanim.c` 的 `steady`：载入头图、场景、过关层和台座时，找出会横向移动的部件，对它们的贴图横着做一次 `[-1 4 10 4 -1]/16`。它正好去掉一个像素宽的条纹，更宽的基本保留。不动的部件一个像素也不变，部件的边缘不混进邻居。画的时候没有额外开销，贴图大小不变，背景文件的载入在电脑上多用 2%～7%。
- **代价。** 滚动的花纹比原来软一点，对比度平均是改前的 85%。
- **剩下的两种**是 common_2（1.55 倍）和 common_3（1.34 倍）的过关层，绝对值已经很小；再压只会更糊。
- **大套缩小显示时**（GUMI、IA、MIKU 头图，贴图再缩到 0.9、0.8、0.7）也量过：改后的起伏是上游的 0.35 到 0.51 倍。
- **其他层没有加这一步，闪烁量也没有单独量。** 只查了移动方式：台座完全不动；观众只上下跳；连打的东西每帧移动好几个像素；舞者绝大多数时候不横移。它们都没有那种慢速的横向滚动。
- **单帧跳变**也对全部 69 个文件逐件查过：741,258 帧、8,023,951 件，与上游的算法没有一件不同。
- 测试：`otanim_test` 加了一段，查不动的部件不变、不混邻居、NEON 与普通写法一致、起伏确实变小。

这一条能解释 common_4 和其他背景的闪烁，但**是不是用户看到的那一种，要真机确认**。

#### common_4 逐帧重放（第二轮）
做法：在主机上编译真正的 `gfx_vita2d.c`，用自写的小 GXM 接住它交出的顶点、索引、贴图、混合、深度和次序，再画出来比较。画面是整个游戏的幽灵对战，两条轨（含 `_2p`），自编谱面含 GOGO、连打、气球、过线。没有字体，所以曲名等文字不在内。

| 查什么 | 帧数 | 结果 |
|---|---|---|
| 切块＋剔除＋合批，对比整块画。common_4+common_1 整首 | 3,359 | 相差超过 16 的像素 0 个，最大差 14.0（透明度 254 当 255） |
| 同上，common_4+common_2，不均匀步长（含 33 ms） | 2,797 | 0 个，最大差 13.4 |
| 同上，正常/过线交叉淡入反复来回 | 700 | 0 个，最大差 12.7 |
| 同上，common_0、1、2、3、5、toho 各一段，不均匀＋淡入 | 各 900 | 0 个，最大差 12.8 |
| 与主机软件渲染器比（整首＋common_2 不均匀一段） | 3,359＋2,400 | 背景里最多 191、193 个像素；抽查的一帧是小咚身体边缘（重放没做 4 倍采样） |
| 顶点只精确到 1/16 像素（假设，真机精度未知） | 2,400＋700 | 最多 1,060 个像素、那一帧最大差 41，只有一帧；其余多为零散像素，单像素最大差 88.9 |
| 上一轮的代码与旧代码，深度比较理想时 | 2,400 | 完全相同 |
| 这一轮的代码：深度有误差，或相等全部不通过 | 2,400×3 | 完全相同，差 0.0 |

- 所以：没有错杀，没有露缝，切块边没有采到半透明邻素，合批次序没有错。common_4 在绘制清单这一层没有「一帧一块」的错误。
- 重放查不到的：GPU 的分块存储、内存读写先后、真正送显的时刻、屏幕本身。
- 剩下能量出来的差别只有细线清晰度（见「与上游不同」）。它是否就是用户看到的闪烁，没有证据。
- Vita3K 窗口连续截屏这一轮没有做，改用了重放。

#### 改动
- `otanim.c`：本帧和下一帧都是正的才走矩形。
- `gfx_vita2d.c`、`frames_vita.c`：四行改由显示线程在 GPU 画完、送显之前用 CPU 抄，每帧少两个 GPU 场景，不多占贴图。毛玻璃那一帧由最后一个模糊场景收尾。
- `gfx_vita2d.c`：半透明的深度比不透明的靠前半步，并且不再写深度（针对第 3 条）。画面不再取决于任何同深度比较。
- 日志：启动时一行 `gpu check`，每 2 秒那行多了 `edges`。
- 新测试 `vita_draws_test`（带 `fake_gxm.h`）：12 个随机场景，重放结果要等于逐个按次序画。用最初的代码和上一轮的代码都会失败。需要 VitaSDK 头文件和 ARM 主机，否则跳过。
- 新测试 `otanim_test`：每个片段连续 35 秒加不均匀步长，逐件比较四角和透明度。

#### B 类（只在真机 GPU）逐点
都是读代码和日志得出的，没有真机证明。
- 顶点环三份加栅栏，日志 lost 0：安全。栅栏现在挂在画面自己的场景上。
- 贴图延后 4 帧才归还，GPU 最多落后 2 帧；refused 0；堆不搬动贴图：安全。
- 部件切块预算用完时改为整块画：common_0～5 画面差不超过 0.45；toho 最多差 12.5（约 570 个像素），没有查下去。
- 送显：日志 0 次重复、0 次迟到。没有发现画面提前显示的迹象。
- 同深度取舍、边缘两行、common_4 重放：见上。

#### 测试结果
- 全部单元测试：78 通过，0 失败，5 项照例跳过（curtain、digits、don、skin、webp）。
- ASan：vita_draws、otanim、stage、gfx_cover、gpu_heap 通过（pace 是上一轮跑的）。TSan 没跑：跨线程的改动只在 Vita 专用代码里。
- `otanim_test` 用旧 `otanim.c` 会失败；新代码另对 14 个公开背景文件逐件一致（149,036 帧，2,393,062 件）。
- 基线：`score=1005500 good=131 rolls=99 max_combo=131`；`score=1000230 good=77 max_combo=77`。两组画面 136、134 张与改前完全相同。
- bench 包和 Vita3K 是上一轮跑的（幽灵对战到结算、毛玻璃正常），「不再写深度」这一改动没有在 Vita3K 里跑过。

#### 与上游不同
- 贴图和画面都是一半大小，滚动时细线清晰度逐帧变化。第三轮已改，见「全部背景：滚动时忽清忽糊」。

#### 没有验证
- 真机全部没有验证。
- 这台 Mac 的 Vita3K 不把 GPU 画的内容交回 CPU，所以 CPU 抄行在它的窗口里看不到，四行都会露出底色；改前它上边两行正常、下边两行也不对。它的 `gpu check` 显示全丢、全没写，不能当结果。

### 2. 完成演出

**结论先说**：截图那一刻的画面在主机上完整重现了，演出的图一张不缺，每层的位置、大小、混合与上游的动画数据一致。截图里看着不对的两处都不是缺图：

1. 那块半透明的白色大圆弧是**触屏鼓**（设置 → 演奏 → 触屏鼓），整首歌都在那里，演出时仍留着。
2. 下轨没有「クリア成功」，是因为过关的剪辑只有 3 秒，字在最后收走；上轨全连的剪辑有 5.417 秒，后面约 2.4 秒下轨只剩两个舞者。

这两处上游都是这样，**本次没有改，再测时仍会看到**。查的过程中另外找到一处真的画错：触屏鼓和演出的画布层级，已改。

#### 现象与重现

- 主机上开两条轨，上轨全连、下轨过关，开着触屏鼓，画到 3.40 秒，与真机截图对齐后比较（960×544，每个颜色通道的平均差，满值 255）：上轨 11.45、下轨 13.37，剩下的主要是截图放大造成的边缘差。关掉触屏鼓，下轨变成 40.98。
- 真机日志 854.664 秒有 `touch drum: 2 strikes seen`，说明第 4 次演奏时触屏鼓开着；全日志没有 `picture missing`，`refused 0 lost 0`。

#### 上游依据（502a34d）

- 触屏鼓：`Play.Double.unity` 的 `Hud/TouchDrum/Drum`，alpha 0.5（2019 行）。`PlayScene.cs` 183–186：只有一个人坐着就显示，注释写明幽灵对战也有。演出开始时 `DisableDrumPads()`（597–605、629）只关掉组件，图还在。
- 字收走：`EndingClear.anim` 的 Layer2 `m_Enabled` 在 2.9833333 秒为 0（5829 行），`m_StopTime: 3`（19506 行）。`EndingView.cs` 105–107 把时间夹在剪辑长度内，`PlayScene.cs` 667 让短的停在最后一帧，直到最长的演完。
- 画布层级：`NoteLane.prefab` 的 LaneForeground 50（2194 行，演出是它的子物体）、DrumrollCounter 105（3057）、ScoreAddition 110（1676）、TimingFeedback 110（3947）、PlayScoreRank 120（2117）；`Play.Double.unity` 的 Hud 100（4464）、Kusudama 130（2795）。

#### 根因（改前的 game.c）

`render_play` 7288–7301 行把演出和触屏鼓画在连打数、加分、评价和大玉之后。结果是触屏鼓把下轨的连打数和大玉蒙上一层白，演出也会盖住曲末还没消失的连打数。

#### 改动

- `port/app/src/game.c` 的 `render_play`：只调顺序。演出接在轨道前景之后；触屏鼓是 HUD 的最后一样；再往上依次是连打数、加分与偏差、评价、大玉。
- 新测试 `port/app/tests/ending_test.c`，并在 `port/scripts/test.sh` 登记。

#### 逐层核对

- 另写了一个解析器读 prefab 和四个 anim，不用 `ending_bake.py` 的代码，与 `draw_ending` 实际画出的四边形比：单人、自己在上、自己在下，四种演出，每种 326 帧，共 6,520 帧。其中 6,510 帧的图和混合逐一相同，合 51,255 个四边形，角的最大误差 0.148 屏幕像素，alpha 误差不到 1/255。
- 另外 10 帧是唯一的差别：每条轨的全连和全良第 93 帧各有一层 alpha 0.004（约 1/255）没有画，看不出来。
- 越界：没有。最宽的图 1424 设计像素，也没有 int16 溢出。
- 图：剪辑用到的 111 张都在 `ending_manifest.txt`、`build/assets` 和测试包的 `pictures.pak` 里；尺寸都是原图的一半，与原图缩小后的平均差最大 1.13/255。
- 载入：没有提前解码好的图，`skin_get` 会当场等到或自己解码，不会跳过。

#### 测试

- `ending_test` 在改前的代码上每条轨 3 项失败（连打数在触屏鼓上、连打数在演出上、大玉在最上），改后全过。它同时查四种演出每一帧的图都在、不越界，并固定住截图那一刻应有的内容。
- 整套单测：77 项通过，0 失败，照旧跳过 5 项。ASan：`ending`、`second_seat`、`seats`、`ghost_battle`、`dan_play` 通过。没有改到线程，未跑 TSan。
- 两条基线不变：`score=1005500 good=131 rolls=99 max_combo=131`、`score=1000230 good=77 max_combo=77`。主机图 136 张和 134 张与改前逐张相同（这些图里没有触屏鼓与连打数、大玉重叠的画面）。
- Vita3K：短谱幽灵对战一局，上轨失败、下轨全连，演出截了 10 张，图都在，`refused 0 lost 0`。

![演出与画布层级](round64/2-ending-before-after.png)

图中主机画面用的是另一首歌和另一套背景，只比演出和触屏鼓；最下面两排的连打数和大玉是为看层级摆出来的状态。

#### 与上游不同

- 触屏鼓在移植版默认打开。上游在手机上默认开，在电脑上默认关（`PlaySettings.cs` 30–37）。这次没有动。

#### 没有验证

- 改后的包没有上过真机。
- Vita3K 只跑了「失败 + 全连」这一组；「全连 + 过关」在 Vita 上的依据是用户那张截图。

### 3. 结算界面

![3-photo-before-after-reference](round64/3-photo-before-after-reference.png)

![3-corners](round64/3-corners.png)

一句话：照片里的画面是「左板成绩、右板判定详情」，中间那条竖直分界是上游自己的样子；真正与上游不符的有两处，都改了：详情页的面板和翻页条没有用原版素材，录像那块板缺了「调整 A / 调整 B」和状态行。

#### 现象与重现

- 照片：`docs/reports/pr30-issues/result-detail-texture-issue.png`（PR #30，0d8a44e，真机，幽灵对战）。
- 在主机上用同样的数字和同样的翻页状态渲染，得到同样的构图：左边成绩，右边判定详情，x=960 处黄蓝竖直分界，右面板下三分之一空白，面板圆角有锯齿。见 `round64/3-photo-before-after-reference.png`。
- **任务书的描述要更正**：右边那块不是玩家 1 的详情，是**录像那一方**的。右板写着有效击打 660、漏打 2，合计 662；录像的成绩是 599 / 57 / 6，合计也是 662。左板的玩家是 639 / 23 / 0，没有漏打。

#### 逐层结论

| 可疑点 | 结论 | 依据 |
| --- | --- | --- |
| x=960 的黄蓝竖直分界 | 上游如此 | 见下一节 |
| 标题条压在页脚图下面 | 上游如此 | `Result.Enso.unity`：Header 在 Background 里（GameObject 1987041751），页脚从 y=165 开始，画在它上面 |
| 底部两条翻页条高低不一 | 上游如此 | 两条的位置分别是 (562,1027) 和 (1400,1039) |
| 翻页条中间那行字 | 早先已写明的不同 | 代替上游的「继续」按钮，见 README 旧记录 |
| 魂的火焰上方一个小点 | 上游如此 | `tamashii_fire/3.png` 里本来就有一颗离开火焰的火星 |
| 面板、翻页条圆角有锯齿 | **错，已改** | 上游是 `analysis_rounded.png` 九宫格 |
| 右面板下三分之一空白 | **错，已改** | 上游两块板都有调整 A / B 和状态行 |
| 屏幕最上、最下的一两行 | 由第 1 项处理 | 见下 |
| 标题条最下面几行的红绿杂点 | **未查明** | 见「没有验证」 |
| 照片颜色更浓 | 推断是拍摄造成的 | 主机与合成的参考图颜色相同；没有真机直接截图可比 |
| 成绩页各层（页脚、板、魂槽、王冠、段位图、云、富士山、闪光） | 与上游一致 | 顺序、位置、大小、显隐逐项对过 `Result.Enso.unity`、`ResultBoard.cs`、`ResultBackground.cs` |
| 评价板三个选项 | 与上游一致 | 对过 `ChartRatingPrompt.cs`；y=900 那条按键说明是移植版自己加的，早先就有 |
| 素材缩放、图集、UV | 没有发现错 | `result` `rating` `ghost` `multi` 中缩小过的图，都是整张画或按比例取，没有用旧尺寸算 UV 的 |

#### 上游依据

路径都在 `ref/OurTaikoPlay/Assets/` 下。

- **竖直分界**：左页脚 `SuccessTwoPlayers`（`Scenes/Result/Result.Enso.unity` 29812，图是 `footer_2p/0`）挂在 `ScorePage`（29401；父节点见 29842 行）下面；右页脚（8362，`footer_2p/1`）挂在 `ScorePage2P`（12312；父节点见 8392 行）下面。翻到详情后，`ResultAnalysisView.cs:151-162` 的 `DrawPages` 关掉整个成绩页（160 行 `group.gameObject.SetActive(entering || t < 1)`），那半边的页脚跟着消失，露出天空，另一半还在。两块板各自翻页：`ResultScene.cs:405`、`474`。
- **面板**：`TimingPage` 的 Border（GameObject 4443）用 `analysis_rounded.png`，64×64，边 30，切片画法。
- **调整 A / B**：场景里两块板各有一份 `TimingCalibration`（27429 在 `ResultNavigation`，27555 在 `ResultNavigation2P`）；`ResultScene.cs:474` 的 `BindAnalysis` 对两块板接同样的按钮。
- **录像那块有没有 Calibration：有，不是 null。** `PlayScene.cs:642-649` 对每条轨都调 `PlayResult.From(…, lane.AutoPlay, playedAudioOffsetMs, …)`；录像那条轨的 `AutoPlay` 是 false（同文件 `AddLane`：`!recorded && part.AutoPlay`）；`playedAudioOffsetMs` 总有值（161 行）。`PlayResult.cs:91` 因此会生成它：音频偏移是玩家当时的设置，判定偏移是 0（`AddLane`：`recorded ? 0 : judgeOffset`）。
- **能不能点**：`TimingCalibration.cs` 的 `Matches` / `CanApply`。玩家自己的判定偏移不是 0 时，录像那块显示「偏移设置已变化」，不能点。

#### 根因

行号是改前的 `port/app/src/game.c`。

1. 7704 `result_box`：用 `gfx_round_rect` 的多边形代替了原图，边缘没有半透明像素。原图早就在包里，一直没用上。
2. 7858：`if (!seat->recorded) draw_calibration(…)`，第五十七轮有意省掉了录像那块；4684 起的触摸也只认玩家自己那块。

#### 改动

- `result_box` 改用 `analysis_rounded.png` 九宫格；结算的预读清单和 `port/app/assets/screens.txt` 各加这一张。
- 两块板都画调整 A / B 和状态行，触摸都可用。△ / □ 只管玩家自己那块，图标也只画在那块上。
- 一块板上再次点击时，先清掉上一次的「保存失败」，同 `ResultAnalysisView.cs` 的 `calibrationError = null`。

**后果，要告诉用户**：点录像那块板的按钮，会按**录像那个人**的平均偏差改**自己**的偏移设置。上游就是这样。只有点击才会写入。

#### 改前 / 改后

截图在 `round64/`，除照片外都是主机软件渲染：

- `3-photo-before-after-reference.png`：真机照片、改前、改后、参考。参考是用上游素材和场景数值**合成**的，不是上游截图；没有合成文字、数字、小咚和段位图。
- `3-corners.png`：圆角放大。
- `3-states.png`：单人 / 幽灵、成绩 / 详情、过关 / 未过关，12 种状态的改前改后。
- `3-languages-rating.png`：三种语言的详情页、评价板三个选项。没有文字出框。

16 种状态逐像素比较，面板和翻页条以外相差 0 个像素。改后与合成参考比（0–255 的平均差）：右侧背景 0.57，标题条 0.24，左页脚 0.44，富士山 0.53；按钮中心颜色两边都是 (222,204,179)。

#### 测试结果

- `second_seat_test`（加了内容）：两块面板的圆角是原图的；八种状态（提示、已保存一项、两项都已保存、保存失败、偏移已变化、不足 1 ms、没有击打、自动演奏）下两块板逐像素相同，唯一的差别是玩家那块亮着的按钮带 △ / □ 图标。
- `ghost_battle_test`（改了一条旧检查，加了内容）：点录像那块的 A / B，写入的是录像的建议值，每项只写一次，不动玩家自己的建议；从按钮上滑动、点翻页条、L / R、○、翻页途中点击、点在按钮旁边都不写；△ / □ 不碰录像那块；没有击打时点了不写。
- 最终版的这两个测试在改前的 `game.c` 上都失败：`second_seat_test` 的圆角检查和八种状态检查全部失败；`ghost_battle_test` 从第一次点右板起失败。改前点右板那块空白等于点「返回选曲」，会直接离开结算，所以它后面的多数失败是连带的，不能算逐条证明；其中直接证明缺功能的是「点了没有写入」那几条。「点在按钮旁边不写」「没有击打时不写」改前也通过。
- `test.sh` 整套：76 项通过，5 项照旧跳过（curtain、digits、don、skin、webp），0 项失败。两次提交各自单独跑过有关的三项（second_seat、ghost_battle、result），通过。同样三项在 AddressSanitizer 下通过；没有动线程，没有跑 ThreadSanitizer。
- 两条基线不变：`score=1005500 good=131 rolls=99 max_combo=131`；`score=1000230 good=77 max_combo=77`。
- 主机预览图：两套曲库 136 张和 134 张，各有 24 张变了，全是结算和评价画面，变化只在面板和翻页条的范围里。
- Vita 包能编译。没有改素材，多占的贴图是一张 64×64（按 RGBA 算 16 KB）。
- Vita3K（带脚本的测试包，空卡，游客，没有人敲鼓）：幽灵对战打完后翻到详情，两块面板圆角平滑，录像那块有调整 A / B；点它的调整 A，显示「已保存 A」，卡上 `settings.txt` 写着 `audio_offset_ms = 3`；之后按 △，没有再改。日志里没有缺图。第一次运行的详情截图拍到了翻页中途，是截窗口慢了一步，换成停留更久的脚本后正常。

#### 与上游不同

- 翻页条在上游是运行时生成的圆角形（SettingsShapes），这里用同一张九宫格图，形状和位置相同。
- △ / □ 是移植版加的按键，只对玩家自己那块板有效；上游两块板都只用指针点。
- 上游有一句「没有记录偏移」（`notRecorded`），这里没有：从演奏进入结算时不会出现这种情况（见「上游依据」）。

#### 没有验证

- **真机没有验证。** 以上都是主机和 Vita3K 的结果。
- 标题条左半最下面几行的红绿杂点：素材、包里的图、UV、绑定都查过，没有找到来源，主机上也不出现。原因不明，需要真机的直接截图。
- 屏幕最上、最下的一两行颜色不对：照片里这几行与主机上「边缘没有补画」的画面一致，日志写着 `straight to the display 1`；补画在 `gfx_vita2d.c` 的 `show_edge`（837 起）和 `gfx_vita_end`（865 起）。为什么真机上没有生效，这里没有查出来，**由第 1 项处理**，本项没有改那个文件。
- 参考图是合成的，没有在 Unity 里跑过上游。

### 4. 小咚漏音符后的反应

![4-miss-frames](round64/4-miss-frames.png)

**现象与重现**
用户在真机上看到小咚漏音符后很快恢复正常。日志没有动作切换的记录，所以真机上到底持续了多久、有没有晚到，现在查不出来。

**上游依据**（502a34d，`Runtime/` 下）
- 判成不可才算 Miss：`Play/PlayerLane.cs` 558-569。过了不可窗口没打也是不可：`Core/PlaySession.cs` 452；打中地雷也算（689）；没人打的 Ad-Lib 和地雷不算（451）。没打破的气球、没打的连打不算，也不动连续数。
- 第 1 到 5 个连续 Miss：每个都从头播一次 Miss；第 6 个播 Miss6；之后的不再触发（`Chara/DonLaneDriver.cs` 141-142）。GOGO 里不触发。
- Miss 只播一遍，大约一拍（`Chara/Chara3D.cs` 508-544、600、652-657），播完回到开始前的循环动作。源码注释写明这里与 YataiDON 不同：YataiDON 的 Miss 会循环到下一次打中。
- Miss6 循环并把咚酱调暗，打中后回到待机动作（同文件 527-535；`DonLaneDriver.cs` 240-248）。
- GOGO 结束时还有连续 Miss：先回待机循环，再播 Miss 或 Miss6（230-232）。
- 打中不会打断 Miss。十连击的 Combo、过线、满槽、GOGO 开始会换掉它。拿着气球或大玉时不反应（97-100）。待机动作：GOGO 用 Sabi，过线后 NormLoop，否则 Normal（90）。

**根因**
1. 动作规则没有错。改前的代码逐帧对照上游规则，动作、帧、脸全部一致。Miss 本来就短：BPM 60 是 933 ms，120 是 467 ms，150 是 383 ms，160 是 350 ms。用户的感觉很可能主要来自这里（推断）。
2. 另外找到一个显示上的缺陷，只在两只咚都穿服装时（幽灵对战）出现。姿势由后台线程提前算，服装的姿势位只有 92 个。两只咚轮流要，线程没走到的那部分会被另一只的姿势占掉；Miss 开始时找不到自己的姿势，画面停在旧图上，最多 12 次刷新（200 ms）。位置：改前 `port/app/src/don3d.c` 的 `draw_one`（1725 行）和 `don_poses.c` 的 `ahead`（77 行）。**真机上有没有发生过，没有证据。** 单人演奏不受影响。

**改动**
- `don3d.c` `draw_one`：有两只咚时，每只最多预报一半的姿势位。
- `don_poses.c` `ahead`：换成另一只咚来要时，名单里已经算好的先留住。只有一只咚时照旧。
- `don3d.c` `don3d_tell`、`frames_vita.c`：每个画面结束时多一行日志，写 Miss 播了几次、几次播完、多少毫秒、多少拍、最晚几次刷新才上画面。演奏中不写日志。
- 判定、计分、时钟没有动。

**改前/改后**（电脑上的模拟，线程时间按设定值计，不是真机）

| 每个姿势（自己 / 对方） | 改前晚到 | 改后晚到 |
|---|---|---|
| 4.7 / 4.7 ms | 0 / 54 | 0 / 54 |
| 6.4 / 3.0 ms | 0 / 54 | 0 / 54 |
| 7.5 / 3.5 ms | 4 / 54 | 0 / 54 |
| 9.0 / 4.0 ms（线程忙不过来） | 51 / 54 | 0 到 16 / 54，每次不同 |

真机日志里幽灵对战每秒约算 200 到 215 个姿势，平均约 4.7 ms（按线程一直在忙估算），落在改前也不晚的范围。所以这项改动在真机上可能看不出差别。
对照图：`round64/4-miss-frames.png`（改前那行是 14 次里晚到的那一次）。

**测试结果**
- `don_reactions_test`（新）：单次、连续、Miss 中打中、GOGO、不同 BPM、气球、大玉、过线、AUTO、重开、幽灵和双人两条轨，与上游规则不同的帧数都是 0。它在改前的代码上也通过。故意把 Miss 改成半拍，它会报错。
- `don_two_test`（新）：改前失败（4 次晚到），改后通过。
- 整套测试：78 项通过、0 失败、5 项照例跳过（curtain、digits、don、skin、webp）；ASan、TSan 各跑了咚酱的五项，没有报告。
- 基线：TEST PULSE 1005500 / 131 / 99 / 131；文件夹曲库 1000230 / 77 / 77。两轮截图 136 张和 134 张，改前改后逐像素相同。
- Vita 测试包编译通过。Vita3K：幽灵对战脚本跑了一遍，日志是 `the Don winced 5 times, 3 of them to the end: 350 to 350 ms, 93 to 93 hundredths of a beat; on the picture after 1 refreshes at most`。游客穿的是默认外观，所以服装那条路没有在 Vita3K 上跑到。

**与上游不同**
没有新的不同。

**没有验证**
真机没有跑。练习和段位没有单独的动作对照测试。暂停只读过代码。

### 5. 贡献者页面

![5-people-before-after](round64/5-people-before-after.png)

**现象与重现**：标题页第二页只有 4 人。用改前的 `title_people.h`（4 人）跑新加的 `title_people_test`：「6 in the list, 4 on the page」，第 4 位应为 Taichenko 却是 HenXingXingBuKanChongJi31，测试失败。

**上游依据**（502a34d）
- 名单规则：`Tools/fetch_contributors.py:57-79`、`Tools/contributors.config.json`：合并 OurTaikoPlay、OurTaikoNET、OTView，按提交数总和降序，同数按 login；去掉 type 不是 User、`[bot]` 结尾和 `exclude` 里的人；显示资料名，没有就用 login；头像 256 像素内嵌。GitHub 上 main 现在是 ac85cf4，这两个文件和 `PresentedScene.cs` 与 502a34d 逐字相同。
- `.github/workflows/build.yml:113、272`：上游每次构建前都跑这个脚本，仓库里的 `Contributors.json` 只是上一次的快照。
- 版式：`PresentedScene.cs:94-99`（PersonPosition）与 `Assets/Scenes/Presented.unity:182-192`：每行 5 人，间距 360×300，各行居中，每页 3 秒，淡入 1.2 秒。没有分页或滚动。

**根因**
1. 数据旧：移植版直接读上游仓库里的快照，没有像上游构建那样先刷新（改前 `port/scripts/build.sh:53-55`、`port/tools/title_bake.py:61`）。
2. 生成链路：`build.sh:54` 只比较 `poster.png` 的时间。把旧产物的时间改成 2030 年重现：改前的条件判为「不用重做」，留下 4 人；字体缺字检查也随之跳过。

**GitHub 返回的名单（2026-12-26 10:48 UTC）**

| login（type 都是 User） | Play / NET / OTView | 合计 | 改前 | 改后 | 显示名 |
| --- | --- | --- | --- | --- | --- |
| sparkbarry | 931 / 426 / 106 | 1463 | 1，有头像 | 1，有头像（没变） | Barry |
| sigaer | 9 / 13 / 0 | 22 | 2，有头像 | 2，有头像（没变） | Ichika |
| claude | 14 / 0 / 0 | 14 | 不显示 | 不显示 | 上游配置 `"exclude": ["claude"]` |
| hxndxn | 14 / 0 / 0 | 14 | 3，有头像 | 3，有头像（没变） | hxndxn |
| Taichenko | 1 / 0 / 2 | 3 | 缺 | 4，有头像 | Taichenko |
| Dyrox | 1 / 0 / 0 | 1 | 缺 | 5，有头像 | Dyrox |
| HenXingXingBuKanChongJi31 | 1 / 0 / 0 | 1 | 4，有头像 | 6，有头像（没变） | HenXingXingBuKanChongJi31 |

原仓库页面确实是 7 个账号，去掉 claude 后显示 6 人。另外两个仓库没有多出别的人。

**改动**
- `port/tools/contributors_fetch.py`（新）：载入上游脚本本身来取名单，写到 `port/app/assets/title/Contributors.json`；旁边的 `Contributors.txt` 记来源、日期、上游提交和每个账号的提交数，包括被去掉的。取不全就什么都不写。输出与直接跑上游脚本逐字节相同。
- `port/tools/title_bake.py`：默认读这份名单；先在内存里生成，内容不同才写文件。去掉了 `Image.fromarray` 的 `mode` 参数（Pillow 的警告说 13 版会删掉它）。
- `port/scripts/build.sh`：每次都跑 `title_bake.py`（约 0.6 秒），不看时间，也不用 shasum / sha256sum。
- `port/app/src/title_people.h`：重新生成，6 人。`title.c` 没有改，它本来就按人数排版。
- `port/app/tests/title_people_test.cpp`（新），`port/scripts/test.sh` 加了它的参数。人数和名单没有别处写死；测试读的是 JSON，刷新名单后不用改测试。

**再生名单**（要能访问 GitHub；共 15 个请求，其中 9 个计入每小时 60 次的限额，被限时设 `GITHUB_TOKEN`）

    build/venv/bin/python port/tools/contributors_fetch.py
    port/scripts/build.sh

然后提交 `port/app/assets/title/` 和 `port/app/src/title_people.h`。名字里有 `ui.ttf` 没有的字时，构建会停下并说出是哪个字。

**改前 / 改后**：`round64/5-people-before-after.png`（主机画面）。`title/people.png` 368×92 → 552×92，按 RGBA 算 132 → 198 KB，多 66 KB，离开标题页时释放（`game.c:2404`）。JSON（629,774 字节）不进安装包。

**测试结果**
- `test.sh` 整套：77 项通过，跳过 5 项（curtain、digits、don、skin、webp），没有失败。`title_people_test`、`title_test` 另跑 ASan 通过。
- `title_people_test` 查：人数、顺序、名字与 JSON 一致；没有重复和 bot；贴图尺寸正好，每格非空、圆形、互不相同；每个字游戏的字体都有；1 到 15 人都完整在屏幕内且互不重叠；中英日三种语言下头像和全名都画出来，标题以下的画面相同。改前名单、改后名单配旧贴图，两种情况都会失败。
- 旧产物时间改成 2030 年，再跑真正的 `build.sh`：重写了 `people.png` 和 `title_people.h`。名字换成「한글」「Don 🥁」，`title_bake.py` 报缺字并以 1 退出。
- 计分基线：`score=1005500 good=131 rolls=99 max_combo=131`；`score=1000230 good=77 max_combo=77`。
- 主机画面 136 张和 134 张，各只有 `title_people.png`、`title_fade.png`（淡入中的同一页）变了。
- Vita3K 测试包：6 人都在；标题页贴图 30,534 KB / 113,664 KB，`refused 0, lost 0`。

**与上游不同**：上游每次构建时联网刷新；移植版把名单固定在仓库里，手动刷新。

**要知道的**
- 两行时，标题「贡献者」下沿与第一行中间那个头像的上沿相叠约 4 个设计像素（真机约 2 像素）。上游的数值算出来就是这样（标题字 272.4–314.2，头像从 310 起，头像在上），没有挪动。
- 上游版式没有分页。11 人起有三行，会压到标题和底部进度文字；16 人起超出屏幕，那时 `title_people_test` 会失败。

**没有验证**：真机；Linux 上的构建（脚本只用 bash 和 venv 里的 Python）；没有 Unity，没有上游实际画面可比。

### 6. 连打音符衔接

![6-roll-joints](round64/6-roll-joints.png)

**现象与重现**

连打条在尾帽前有一道接缝。小连打：接缝处上下多出一段更高的橙色残影。大连打：接缝处有一段发暗、半透明的竖条。条越长越宽（SCROLL 2、4 最明显），反向和斜向滚动也有。重现用自造谱面 `port/app/tests/rolls/rolls.tja`（46 个长音符：相邻大小连打、与普通音符/气球/大玉相邻、很短的连打、连打中途 BPM/SCROLL/DELAY/GOGO 变化、SCROLL 4、-1、1+0.5i、HBSCROLL）。

**上游依据（502a34d）**

- 条身拉伸，不平铺，宽 = 头尾距离 + 高/128：`Runtime/Play/NoteLaneRenderer.cs:503-514`；转向与镜像：同文件 `:552-557`；先到的音符压在后面的上面：`:366-373`；连打判完仍继续滚：`:475`。
- 图集按点采样：`DefaultSkin/Graphics/game/notes/notes_atlas.png.meta:139`（`filterMode: 0`）。
- 判定：先给窗口内同色普通音符，再给长音符 `Runtime/Core/PlaySession.cs:552`；长音符还要求 `time >= max(起点, practiceStart)`，`:605-608`；AUTO 节奏 `:477-493`。
- 连打数气泡每次击打换成该段自己的数并重新计时：`Runtime/Play/DrumrollCounterView.cs:38`；层级 105，在车道前景（50）之上：`Generated/NoteLane.prefab`。
- 连打文字的离屏范围：`Runtime/Core/LaneWindow.cs:34-40`，`NoteLaneRenderer.cs:664`。

**根因（改前行号，48d5f05 的 port/app/src/game.c）**

1. 画面，主因：`:6845`。72 px 的条身贴图被拉长到整段，移植版两套渲染都用双线性采样（`gfx_vita2d.c:109-110`），最后半个纹素会混进图集里的邻居：小条身右边紧挨大条身，大条身右边是透明列。上游是点采样，没有这个问题。
2. 判定，只在练习模式：`:1544` 少了 `practiceStart` 条件。从连打中间开始练习时，倒数阶段的击打也算进这段连打。
3. 画面，很小：`:6135` 连打文字在头尾都到 x<370 时就消失，上游要到屏幕左边外 128 px。横向滚动时被左侧面板挡住看不出，只有斜向/纵向滚动看得见。

**改动**

`port/app/src/game.c`：`draw_lane_notes` 条身取图从首列中心到末列中心（+0.5、-1.0），几何不变；`judge_press` 加练习起点条件；`note_caption` 的界限改为 -128。

**四方面结论**

- 画面：上面 1、3 已修。头尾位置、层次、长度没有问题。
- 判定：正常演奏与上游一致；练习模式按 2 修正。判定窗口未动。
- 计数：与上游一致，未改。相邻两段各算各的，气泡在下一段第一击时换成 1。
- 声音：每次有效击打一声，与上游一致，未改。

**改前/改后**（同一个测试，只换 game.c）

| 项 | 改前 | 改后 |
|---|---|---|
| 有接缝的帧（共 4,670 帧，两条轨道） | 2,533 | 0 |
| 颜色不对的取样点（共 10,101,788） | 35,709 | 0 |
| 最大颜色差（0 到 1） | 0.662 | 0.000 |
| 练习倒数阶段的击打算进连打 | 1 | 0 |
| 头尾位置与上游公式的最大差（129,398 个位置） | 0 px | 0 px |

截图：`round64/6-roll-joints.png`（改前 / 改后 / 上游参考）。没有 Unity，上游参考由上游图集和 NoteLaneRenderer 的数值合成。

**测试结果**

- 新增 `roll_lane_test`，改前失败，改后通过。整套 77 通过、0 失败、照旧跳过 5；ASan 下 roll_lane、practice、second_seat 通过。没有动线程，未跑 TSan。
- 读谱与上游规则比较 3,920 问全部一致（其中本谱面占 2 问）。
- 基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。270 张预览与改前逐像素相同，但里面没有一张画到连打条，所以它们不能证明接缝已修，只说明别处没变。
- Vita3K（真正的 GPU 路径，同一脚本、同一谱面、改前改后两个测试包）：改前 21 秒处大连打尾帽前有 10 列发暗，18 秒处小连打有 9 列上下残影，34 秒和反向的 39 秒处也看得见；改后都没有。图：`round64/6-roll-vita3k.png`（左改前、右改后；两次运行的截图时刻差几帧，所以位置略有不同）。

**与上游不同**

- 渲染仍是双线性采样，只是条身不再取到邻居；没有把整个图集改成点采样。
- 上游 AUTO 的鼓声可以提前发出（SoundAhead，`Runtime/Play/PlayerLane.cs:124`、`:234`），移植版没有；所有音符都一样，不是连打特有，未改。
- 普通音符文字的左界限仍是 370（上游 -128），与连打无关，未改。

**没有验证**

- 没有真机结果。
- 幽灵/远程的第二条轨道只在主机上用同一绘制函数在下轨位置检查过，没有在 Vita3K 或真机上打一局。

### 7. 固定音量

![7-sound-page](round64/7-sound-page.png)

**选定的数值**：每首歌和它的试听都按文件的 **0.2016（−13.9 dB）** 播放，从第一个采样到最后一个都一样（结尾淡出除外）。它由两个常量相乘得来，都在 `port/app/src/mixer.h`：

| 常量 | 现在 | 改前 | 用在 |
| --- | --- | --- | --- |
| `MIX_SONG` | 0.7（−3.1 dB） | 每首不同：真机日志里先是 1.00，后来变成 0.66 / 0.66 / 0.47 / 0.69 | 只用在歌曲和试听 |
| `MIX_MUSIC` | 0.8 × 0.36 = 0.288（−10.8 dB） | 0.72 | 菜单音乐，也乘在歌曲上 |
| `MIX_EFFECTS` | 0.36（−8.9 dB） | 0.9 | 太鼓、音效、语音 |
| `MIX_TICKS` | 0.26（−11.7 dB） | 0.65 | 节拍器 |

**现象与重现**（`docs/reports/pr30-vita-log-20261226.txt`）
- 歌曲先按 1.00 播放，等另一条线程把整首歌量完（约 27～42 秒）才以每秒 6 dB 滑到 0.47～0.69。所以歌曲放到一半会自己变小声。
- 削顶累计 242,254 个采样：演奏画面 234,860，结算 4,080，选曲 1,798，其余是入口等画面。最响的一首在量完前 14 秒削了 27,963，量完后 14 秒仍有 3,112。没有歌曲的画面也削顶，所以只压低歌曲不够，整个混音都要留余量。

**上游依据**（502a34d）
- 按歌调整：`Audio/AudioLevel.cs:17, 39-43`（目标 −10 LUFS，最大样本不过满刻度），开关 `Audio/AudioOptions.cs:57`、`Settings/SettingsCatalog.cs:600`，默认开。
- 固定比例：各场景 AudioSource 的音量，音乐 0.8，其余 1；`Audio/AudioBus.cs:22` 是「场景音量 × 淡入淡出 × 玩家音量」。没有 `.mixer`，也没有限幅器。
- `SONGVOL` / `SEVOL`：上游不读，移植版也不读。抽查的 24 份谱里有 9 份写了 `SONGVOL`（75～100），都不起作用。

**影响音量的全部环节**

| 环节 | 位置 | 固定吗 |
| --- | --- | --- |
| 解码成 16 位 | `audio_vita.c` | 固定，不改音量 |
| 试听开头 1 秒淡入 | `audio_vita.c` | 固定曲线，与歌无关 |
| 歌曲、试听 `MIX_MUSIC × MIX_SONG` | `mixer_song_volume`，两处共用 | **固定（本次改）** |
| 结尾淡出（`Core/SongEnd.cs`） | `audio_song_set_fade` | 固定曲线，保留 |
| 菜单音乐、音效、节拍器 | `mixer.h` 的常量 | 固定 |
| 玩家的总音量 × 分组音量（各 0～200%） | `Mixer.volume` | 只由玩家改，保留 |
| 16 位截断并计数 | `mixer_out` | 没有 AGC、压缩器、限幅器 |

本地、在线、缓存、试听、单人、幽灵、练习、段位，以及还没开放的联机和远程，都经过 `audio_song_load` 或 `audio_preview_play` 这两个入口，用同一个数。

**为什么是这两个数**

先定余量（`MIX_EFFECTS`）。用真的 `mixer.c` 离线混完 24 首公开的 Fanmade 歌，按真实谱面敲默认鼓声，歌曲乘 0.70：

| `MIX_EFFECTS` | 削顶采样 | 有削顶的歌 | 最高峰值（1 = 满刻度） | 整体响度 LUFS 最低 / 中位 / 最高 |
| --- | --- | --- | --- | --- |
| 0.90（改前） | 1,010,840 | 24 | 2.16 | −10.1 / −7.9 / −6.1 |
| 0.60 | 7,228 | 23 | 1.44 | −13.6 / −11.3 / −9.5 |
| 0.50 | 227 | 18 | 1.20 | −15.2 / −12.9 / −11.1 |
| 0.45 | 16 | 4 | 1.08 | −16.1 / −13.8 / −12.0 |
| 0.42 | 2 | 1 | 1.01 | −16.7 / −14.4 / −12.6 |
| 0.40 | 0 | 0 | 0.96 | −17.2 / −14.9 / −13.0 |
| **0.36（选定）** | **0** | **0** | **0.86** | **−18.1 / −15.8 / −14.0** |

- 选定那一行用改后的 `mixer.c` 重跑过，结果相同。
- 0.40 只对默认鼓声够用。选 0.36 是为了另外 20 套鼓声：21 套里 19 套为 0；第 2 套在 6 首歌里共削 15 个采样，第 13 套在 1 首里削 8 个。0.34 也不能全部归零，所以没有再往下压。
- 如果每个音符都 don、ka 同时敲：默认鼓声仍为 0；第 2、10、13、19 套分别削 5、6、10、1 个。
- 算式上的保证：2 × 0.36 + 0.2016 = 0.92，小于 1，两声满刻度的鼓加任何歌都不会削顶。更多声音同时满刻度时没有这个保证。
- 索尼对掌机游戏的建议是平均 −18 ±2 LKFS、真峰值不超过 −1 dBTP（ASWG-R001 建议第 5、7 条）。选定值的中位数 −15.8，比它的上沿 −16 高 0.2。这里量的是采样峰值，不是真峰值。

再定歌曲和鼓的比例（`MIX_SONG`）。上游按歌调整时，−3.5 LUFS 的歌乘 0.47，−10 LUFS 且已到满刻度的歌乘 1。0.7 约是两者在 dB 上的中点（√0.47 = 0.686），响度在这之间的歌与上游的比例相差不超过约 3.5 dB。这是取舍，不是上游的数值。

**改动**（提交 96c2698、0114242）
- `mixer.c/.h`、`audio_vita.c`、`audio.h`、`main_vita.c`：换成上面的常量，去掉按歌设音量和滑动。启动时记一行固定值；每首歌开始时记一行当时实际用的倍数（含玩家音量）。
- 删掉 `loudness.c/.h` 和它的测试。`song_measure` 只剩「自动校正谱面偏移」要的部分；那个开关关着（默认）时不解码、不读写卡。
- 偏移结果改存 `ux0:data/ourtaiko/chart_offsets.bin`，以前量过的歌会再量一次。旧的 `audio_levels.bin` 不读、不改、不删，可以手动删掉。
- 设置「声音」去掉「统一歌曲音量」和两条三语文字。旧 `settings.txt` 里的 `balance_loudness` 会被忽略，下次保存时消失。

**改前 / 改后**：`round64/7-sound-page.png`（左改前，右改后，都是主机预览）。

**测试结果**
- 主机整套：75 项通过，0 失败，5 项按惯例跳过（curtain、digits、don、skin、webp）。`strings.py --check`：729 条，0 错。
- 相关测试另跑 ASan 10 项、TSan 5 项，全部通过，没有报告。
- 计分基线不变：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。
- 预览图：少了 `settings_balance.png`；另有三十多张与改前不同，原因是预览脚本少了那一步，后面动画的时刻错开。只改预览脚本、不改别的代码再跑，两套图与改后逐像素相同。
- Vita3K（测试包，同一脚本，自动演奏，四首响度不同的歌各放 30～45 秒，加来回切试听）：

| | 改前 | 改后 |
| --- | --- | --- |
| 四首歌的倍数（`MIX_SONG` 的位置） | 0.47 / 1.00 / 0.66 / 0.92 | 都是 0.7；日志里 4 次演奏、14 次试听全是 0.202 |
| `clipped` | 13,853 | **0** |
| `starved` | 0 | 0 |
| `late` | 12,497（每秒约 42） | 12,840（每秒约 41） |

  `late` 在 Vita3K 里两版一样增长，是模拟器环境的数，不能代表真机。卡里放了一份内容无效的旧 `audio_levels.bin` 和 `balance_loudness = 0`：没有报错，文件的 MD5 前后相同。
- 正式包和测试包都能编译。

**与上游不同**
- 上游默认 `balanceLoudness = true`；这里按用户要求固定音量，也没有这个开关。
- 所有声音比上一版低约 8 dB，各组之间的比例没有变。
- 安静的歌不再被提高。例如 TEST PULSE（−20.7 LUFS）改前乘 1.54，现在和别的歌一样乘 0.7。

**没有验证**
- 真机上没有跑过。外放和耳机的实际听感、真机的 `clipped` / `starved` / `late` 都要等复测。
- Vita3K 里只跑了单人演奏和试听；幽灵、练习、段位、在线歌曲、联机和远程只确认走同一个入口。
- 玩家把音量调到 100% 以上时，余量会被用掉，仍可能削顶。

### 途中发现、没有改的

- 过关以后，miku 背景的普通层少画，与上游有固定的差别，不是闪烁。
- AUTO 的鼓声没有上游的提前量（SoundAhead）；普通音符文字的左界限是 370，上游是 −128。
- `game/lane/mod_speed_x1_5.png` 演奏时没有预读。

### 等用户决定

1. 完成演出时要不要自动收起触屏鼓。上游不收；想完全看不到，现在可以在「设置 → 演奏」里关掉。
2. Miss 要不要一直保持到下一次打中。上游约一拍就恢复，源码注释写明是有意的。

### 安装包

macOS 产出，第二版，代替 76,888,450 字节的那一个（只差滚动背景这一处），代码是 `fix/pr30-p0` 的 c851113，之后只改了文档：76,888,990 字节，SHA-256 `270efeb7c1e02d672e733d0cfe353a1943a1139e04e39f191b46afdbb9b04b83`。
`eboot.bin` 3,760,356 字节，SHA-256 `272134902575a6069a1501c077d5be082f010b5df7f04c2c641c3b0c37be8010`。Linux 构建机当时连不上，没有在它上面打包。

## 第六十五轮：真机复测 PR #31 后仍未解决的三项（2026-12-26，macOS）

用户在真机上复测 PR #31（76d0174，Linux 包 76,944,267 字节）后，指出三项仍未解决：幽灵模式缺图（R1）、结算背景割裂（R2）、幽灵模式的手柄操作（R3）。任务书是 main 分支的 `docs/PR30_FIXES_AND_NEXT.md` 顶部。**第六十四轮第 2 项的「截图里的演出不缺图」和第 3 项的「中间那条竖直分界上游如此」两个结论作废。** 上游仍以 502a34d、皮肤 4d67377 为准；凡是用户要求改、上游却相同的地方，都写在各项的「按用户要求与上游不同」里。

**这一轮没有在真机上跑过。** 三项是否解决，以用户按 [`docs/reports/r65-steps.md`](../reports/r65-steps.md) 复测的结论为准。

| 项 | 找到了什么 | 改动 |
| --- | --- | --- |
| R1 缺图 | 图缓存 64 MB，装不下有くす玉的演奏（约 78 MB）：预读好的图在幕布拉开以前就被丢掉，第一次要显示时画不出来，日志也不记 | 预读的图不再被丢；裁掉透明边省 16 MB；没画出来的图写进日志 |
| R1 完成演出 | 过关的字比另一条轨的演出早收 2.4 秒，只剩两个舞者；触屏鼓蒙住下轨 | 两条轨的字都留到幕布合上；鼓在演出时淡出，双轨时画在轨道下面 |
| R2 背景 | 过关底图画在每块板的成绩页里，跟着翻页淡出、滑动，左右各算各的 | 整屏一幅背景，不随翻页变 |
| R3 操作 | 四个方向和 L / R 都只是上一个、下一个 | 十字键按位置走，L / R 翻整页，长按连发 |

### R1. 幽灵模式缺图

#### 演奏中的图来不及画

![audit-vita3k-gogo-before](round65/audit-vita3k-gogo-before.png)
![audit-vita3k-gogo-after](round65/audit-vita3k-gogo-after.png)

Vita3K，同一首测试歌的同一时刻，上图改前，下图改后（布景是随机的）。改前 GOGO 开始时轨道下方的六处爆发整段没有画。

**根因**
- `skin.c` 的缓存上限是 64 MB。两条轨的基本图 52,870 KB，下轨另有 1,105 KB，彩虹幕 6,257 KB，谱面有くす玉再加 19,429 KB，合计约 78 MB。超过上限时按「最久没用」丢图，而幕布还没拉开时，刚预读好的图都没有用过，于是被丢掉。
- 正式版不等图（`title.c:84` 的 `skin_patient`）：没读好就跳过不画。爆发的每一格只显示一帧，等图回来已经过去。
- 会缺的有：GOGO 开始的爆发、GOGO 火焰、大音符的光环、音符飞到魂时的火花、满魂火焰、くす玉第一帧和数字、幕布上沿。有くす玉的单人演奏也一样。
- 主机预览会等图，旧日志只记「读不出来」，不记「没读好所以没画」，所以前几轮都没有发现。
- 另有两处：结算的曲名、名牌、留言气球里的字临到显示才做；录像那一方的选项徽章没有预读。

**改动**
- `skin.c`：当前画面预读的图、正在显示的图不再被丢，幕布拉开以后也一样；超过 64 MB 时先丢上一个画面留下的，总量封顶 76 MB。
- `skin.c`、`game.c`：48 张四周全透明的图读入时裁边，位置不变，省 16,108 KB。素材文件没有动。逐张核对过，裁掉的部分透明度都是 0。
- `game.c`：选项徽章在幕布合着时预读；结算的字在幕布后先做好。
- `main_vita.c`：正式版日志新增 `a picture came late: <图>, N frames without it, screen S at T ms`（每张图只记一次）和 `characters came late on screen S: …`。画完一帧以后才记，不等锁。

**逐画面查过的**

| 画面 | 怎么查 | 结论 |
| --- | --- | --- |
| 幽灵选择 | 图名和安装包逐个核对，Vita3K | 没看到缺图；各种状态文字没有逐个在 Vita3K 上看 |
| 彩虹幕、双轨演奏、くす玉 | 主机测试数「没有预读就要用的图」；Vita3K 连打两局 | 上述各处已修；分歧谱没有跑 |
| 完成演出 | 主机 16 种组合逐帧；Vita3K 看了失败＋过关、全良＋过关 | 见下 |
| 结算两页 | Vita3K | 缺字已修，仍有 1 帧 |
| 评价面板、DRAW | 只核对图名 | 没有在 Vita3K 上看 |
| 胜负板、第二局 | Vita3K | 没有迟到的图 |

- 代码里 660 个图名都在皮肤里。上游双人演奏引用的 263 张，移植版没用到 3 张：两张 8×8 全透明，一张暂停图标另画。结算的 107 张都用到了。
- 录像一方的名牌只有名字，没有称号和段位：上游的录像数据就没有这两样（`GhostMode.cs` Attach）。

#### 完成演出

![1-ending-before-after](round65/1-ending-before-after.png)
![1-ending-cover-before-after](round65/1-ending-cover-before-after.png)
![1-touch-drum-before-after](round65/1-touch-drum-before-after.png)
![1-ending-alone-before-after](round65/1-ending-alone-before-after.png)
![1-vita3k](round65/1-vita3k.png)

前四张是主机图，左改前（76d0174）右改后，第四张是单人；画面是测试程序直接指定的演出，所以分数对不上。最后一张是 Vita3K，改后。

**根因**：`EndingClear.anim` 在 2.983 秒收走「クリア成功」，场景却要等最长的一条（全连、全良 5.417 秒）。触屏鼓是 HUD 的最后一层，演出时只停用、不隐藏。

**改动（按用户要求与上游不同）**
- 有两条轨时，过关的字在任何组合下都留到幕布完全合上。剪辑第 89 帧和第 161 帧画面相同，之后在这一段里循环，没有跳变；舞者用全连剪辑里同两张图的动作一起跳。
- 演出开始后 0.25 秒内触屏鼓淡出，单人、段位、双轨都一样。演出时本来就不收触摸。
- 双轨时触屏鼓画在布景之上、其余一切之下，不再蒙住下轨的音符、魂槽、名牌和统计板。触摸范围和反馈没有动，单人演奏时的层级没有动。
- 演出总时长、进结算的时刻没有变；单人的演出除了触屏鼓淡出，也没有变。

### R2. 结算背景

![R2-two-boards-before-after](round65/R2-two-boards-before-after.png)
![R2-one-clear-one-not-before-after](round65/R2-one-clear-one-not-before-after.png)
![R2-alone-before-after](round65/R2-alone-before-after.png)
![R2-vita3k-one-clear-one-not](round65/R2-vita3k-one-clear-one-not.png)

前三张主机图，左改前右改后。第一张从上到下：第一页、右板详情、左板详情、两板详情、翻页中间、返回。最后一张是 Vita3K，改后。

**根因**：`draw_result_score_page` 把 `footer_2p/0.png`、`1.png`（各 960×915，不透明）当成各自成绩页的一层，用那一页的透明度和 65 px 滑动、那一方自己的过关进度。翻到判定详情，那半屏的黄底就没了，露出天空和富士山，在 x=960 硬切；一方过关、一方没过关时第一页也切。上游相同（`ResultBoardView.cs:23-25`、`ResultBoard.cs:79-84`）。

**改动（按用户要求与上游不同）**
- 过关底图归整屏背景，只用一个过关进度，不随翻页淡出或滑动。
- 两块板：`footer_2p` 从第 8 行起与 `bg_sky_clear` 同一位置逐像素相同，它只是盖住富士山和云。所以过关后直接用过关天空铺满整屏，不再画被它盖住的富士山和云，页眉两角的云也不再在 y=165 被切断。看起来就是原来第一页的黄色花纹。
- 单人：`footer_1p` 的星光固定在背景里，上移 6 px，最上面一颗被原图边缘切平的地方接在页眉金线下。
- 没过关的富士山 x 由 583 改为 584，补上屏幕最右一列。

一方没过关时，由它自己的板、魂槽和留言表示，背景仍是过关的。

### R3. 幽灵模式的手柄操作

![pad_lists](round65/pad_lists.png)
![pad_views](round65/pad_views.png)
![pad_pages](round65/pad_pages.png)

主机图，自制数据。前两张左改前右改后，第三张只有改后。

**根因**：`ghost_select.c:557-560`（76d0174）把 ←↑L 都当上一个、→↓R 都当下一个，照的是上游 `GhostSelectScene.cs:184-185`。

| 画面 | 键 | 改前 | 改后 |
| --- | --- | --- | --- |
| 服务器、分类 | ←/→ | 上一个 / 下一个，绕圈，会串行 | 只在同一行走，边上停住 |
| | ↑/↓ | 同 ←/→ | 保持列；末行不满时落到最近一块；↓ 到「返回」，↑ 回到原来的列 |
| | L/R | 走一格 | 不做事，只有一屏 |
| 录像列表 | ↑/↓ | 上一个 / 下一个 | 走行；末行 ↓ 到底部按钮；不自动翻页 |
| | ←/→ | 同 ↑/↓ | 行里不做事；底部在返回、上一页、下一页之间走 |
| | L/R | 走一格 | 翻整页，焦点留在同一行号；首末页停住 |
| | 上一页 / 下一页 | 按完跳到新页第一行 | 焦点留在按钮上，可以连按 |
| 各层 | × | 回上一层第一块 | 回上一层刚才打开的那块 |
| 两块结算板 | ←/→、L/R | 两块一起翻页 | 不变 |

- 长按：十字键 200 ms 后每 120 ms 一步，L/R 每 350 ms 一页，不随帧率变。松开、换键、触摸、换画面都会停。
- 边界停住：与设置、暂停菜单、段位的翻页一致。
- 页数按服务器的总数显示。原来只数已经取到的，45 条会显示成 `1 / 4`。数据没到时显示「加载中…」，到了以后按住的 R 会接着翻。
- 底部提示在能翻页时多一项「L R 翻页」。为放下三位数的页数，上一页、下一页各往外移 40。
- ○、×、START、触摸、摇杆不变。上表的做法都是按用户要求与上游不同。

### 合并后的检查

代码是 `fix/r65-lead` 的 ca6d303，四项改动合并之后。合并后的复审又找出 `skin.c` 两处不严的地方：幕布拉开后读过的图仍可能先被丢；超过 76 MB 时先丢了还要用的。已改，`loads_test` 新增的一段在改前的代码上失败。

| 检查 | 结果 |
| --- | --- |
| `test.sh` 全部 | 85 ok，0 失败，5 跳过（curtain、digits、don、skin、webp，与改前相同） |
| ASan，与这三项有关的 13 个 | 通过 |
| TSan，6 个（ghost_pictures、ghost_flow、ghost_select、second_seat、loads、don_two） | 通过 |
| 计分基线 | `1005500 / 131 / 99 / 131`、`1000230 / 77 / 77` |
| 新测试放到旧代码上 | `ghost_pictures` 报 46 张没有预读的图，`result_background` 474 处不符；现在都是 0 |
| Vita3K 连打两局有くす玉的幽灵对战 | `a picture came late` 0 次（改前 43 张），`picture missing` 0，refused 0，lost 0；贴图最高 93,232 KB，上限 113,664 KB |
| 同一次运行里的缺字 | `characters came late` 4 次，各 1 帧（幽灵选择、加载画面两次、结算） |

### 没有验证

- **真机全部没有跑。** 真机原生截图和录像也没有。
- 不知道《酒鬼☆RaiRai!!!》那份谱有没有くす玉；没有くす玉的谱，主机上旧代码也不缺图。所以不能断定用户当时看到的就是缓存这一处。
- 称号、段位、服装、宠物要登录账号，没有看。
- 长按只在主机测试里跑过，350 ms 一页的手感要真机判断。
- Vita3K 里偶尔缺字；内存里的字逐个核对没有错，判断是模拟器没有刷新贴图。真机要看一眼胜负板。
- Vita3K 有一次在演出末尾记到一帧 44 ms，同一脚本改前改后各再跑 4 次没有再出现，原因没查到。

### 安装包

macOS 产出，代码是 ca6d303，之后只改了文档。上一轮 macOS 包是 76,888,990 字节。Linux 构建机没有打这一轮的包；它打出来的大小和 SHA-256 会不同。

正式版 76,891,709 字节，SHA-256 `f81dd875322437c375e321abc0fbc2d367e7a11b7b1a69aee85958c02da334b8`。
`eboot.bin` 3,762,699 字节（之前 3,760,356），SHA-256 `3e4da76ae195739c7d662030ed08f787a2f75413625b11af690df02bbb20e22f`。

测试包 77,894,339 字节，SHA-256 `f8b6ea6dde6e028c7bbe725d3f38800f3b219bfbc2186d9bcfdc7f3cac00f07b`；`eboot.bin` 3,990,364 字节，SHA-256 `bd322c601881ee54e05960b2fe18748a4c29a00b66184eb0403aa91cb7e5f972`。上面的 Vita3K 结果就是它跑出来的。

## 第六十六轮：幽灵的触屏鼓、练习切普通的背景、练习里拖动音符（2026-12-27，macOS）

用户在真机上复测 PR #31（d456ef2，Linux 包 76,948,519 字节）后提的三项。任务书是 main 分支 `docs/PR30_FIXES_AND_NEXT.md` 顶部的 G1、G2、G3。上游以 502a34d、皮肤 4d67377 为准。

**这一轮没有在真机上跑过。** 步骤在 [`docs/reports/r66-steps.md`](../reports/r66-steps.md)。

| 项 | 找到了什么 | 改动 |
| --- | --- | --- |
| G1 触屏鼓 | 上一轮把鼓挪到了下轨后面，圆顶被切断，剩一大片白罩 | 双轨时缩到 42%，完整放在下轨魂槽下面，回到最上层 |
| G2 背景 | 暂停菜单的「切换到普通演奏」丢掉了歌曲所在文件夹的背景预设，于是随机 | 保留文件夹的预设；日志写出按哪条规则选的 |
| G3 拖动 | 新功能 | 在练习的轨道上左右拖动，松手处的精确毫秒就是起点 |

### G1. 幽灵模式的触屏鼓

![G1-drum-before-after](round66/G1-drum-before-after.png)

主机图，自制谱面，左改前（d456ef2）右改后。从上到下：居中、100%；GOGO 中；左右两角、100%。

**看到的**：真机截图里，鼓画在下轨、魂槽、统计板和咚酱的**后面**，不是前面。圆顶被下轨齐齐切断，剩下约 1000×270 的一片白罩铺在布景上。这是第六十五轮造成的：为了不蒙住下轨，把鼓挪到了布景之上、其余一切之下，但没有改大小。

**上游依据**：鼓是 HUD 的最后一层（`Play/PlayScene.cs` 的 TouchDrum），在最前面；大小按设置缩放，圆心在画面下沿中点或两角（`Play/DrumPad.cs` 的 `Place`）；鼓高 466。双轨时下轨魂槽以下只剩 196，所以上游的双轨里它必然盖住下轨。

**改动（按用户要求与上游不同）**：`game.c` 的 `draw_drum_pad`。
- 层级回到 HUD 的最后一层，和单人、和上游一样，鼓是完整的。
- 双轨时缩到原图的 42%（高 196），正好在魂槽下面，左右不碰统计板。设置里的大小在 50% 到 100% 之间照样有用，超过 100% 按 100% 画。
- 只有两条轨时这样；单人、段位、练习的画法和大小都没有动。远程双人也是两条轨，一样处理。
- 敲击判定没有动：`settings_drum_pad_zone` 仍是上游的椭圆（100% 时横 503、纵 465）。

**要知道的**：画出来的鼓比「咚」的范围小。紧挨着鼓外面的一圈，敲下去仍是「咚」，要到原来的位置才是「咔」。任务书要求判定保持原样，所以没有改。

**测试**：`ending_test` 新增：双轨、单轨各六种摆法（居中／两角 × 50／100／150%），鼓在 HUD 最后一层；双轨时与音符轨道、魂槽、连击、轨道左侧、统计板都不重叠；八个点的判定与上游公式相同。放到旧代码上有 19 处失败。

### G2. 从练习切到普通时没有读取歌曲的背景

![G2-vita3k-practice-to-normal-before-after](round66/G2-vita3k-practice-to-normal-before-after.png)

Vita3K，上改前下改后。谱面放在指定了「道场」背景的文件夹里，练习→普通→练习→普通，这是第二次切回普通。

**现象与重现**：主机上重现了。歌曲放在有 `#SCENEPRESET` 的文件夹里（在线歌曲的分类也带预设），进练习，在暂停菜单选「切换到普通演奏」，普通演奏拿到的是随机背景，不是文件夹指定的背景。谱面自己写了 `SCENEPRESET` 的歌不受影响，所以不是每首都出现。

**上游依据**：
- `PlayRequest.ScenePresets`（PlayRequest.cs:176）：谱面自己的预设在前，后面是打开它的那些文件夹的，由近到远；没有指定的部分随机。
- `PlayRequest.ForModeSwitch`（PlayRequest.cs:139）：切换模式时文件夹预设传的是 null，丢掉了；同时把暂停菜单里背景图片的开关（ShowsPicture）带过去。
- `StageLibrary.ChooseHere`（StageLibrary.cs:196）：预设的文件不全在手边时，换下一个预设。

**根因**（行号是改前 d456ef2 的）：
1. `game.c:927` `open_loading`：`loading_over_play`（切换模式）时不收集文件夹预设。移植版照抄了上游，这是用户看到的现象。
2. `game.c:4027`、`game.c:833`：切换模式时没有像上游那样带上背景图片（BGIMAGE）的开关。设置里是关、练习里打开了，切到普通演奏后图片又没了。
3. `game.c:221` `stage_comes`：用「后台正在选」来判断「这一局已经问过」。加载在选背景途中因出错退出时，那次的结果会留着，被下一局当成自己的：先练习再普通，普通演奏就用上练习的舞台。这个窗口很短，真机读卡慢，比主机容易碰到；用户那次是不是它，不能确定。
4. `stage_library.cpp` `stage_choose_here`：与上游不同，不检查预设的文件在不在，缺文件时对应部分是空的。只有没能提前读谱时才走到。

**改动**：
- `game.c` `open_loading`：切换模式时保留这首歌打开时的文件夹预设，并带上背景图片的开关。
- `game.c` 新函数 `stage_ask_anew`、`stage_comes`，`game.h` 新字段 `stage_asked`，`dan_play.c` `dan_begin`：每次新的加载都重新选；上一次没用掉的结果等它结束后丢弃，不卡住画面。加载出错时（`update_screen`）停掉还在进行的下载，上游也是取消。
- `stage_library.cpp` `stage_choose_here`：按上游 ChooseHere，预设不全就换下一个。
- 日志能看出按哪条规则选的（`say_choice`）：
  `stage: backdrop TOHO (single, its folder's; asked - TOHO MIKU): …`；另有 `the chart's`（谱面）、`drawn`（随机）、`the mode's`（练习、段位自己的）。`asked` 后面第一个是谱面的，`-` 表示谱面没写。

**按用户要求与上游不同**：切换模式后仍用文件夹的背景。上游会丢掉。

**没有改**：从搜索结果打开的歌、幽灵对战，照上游只认谱面自己的预设，不认文件夹的。完全没有预设的歌每次随机，所以练习前后两次可以不同。

**走过的路**（新测试 `stage_flow_test`，谱面、文件夹、谱面写了不存在的预设三种歌）：直接普通；练习→切换到普通，来回三次；练习→返回选曲→普通；普通→重来；普通→练习→普通；加载中途出错退出→下一首；练习→双轨（用演示用的幽灵座位）→单人；练习→段位的舞台→普通；选背景故意拖慢 200 帧并按 ✕ 放弃。

**测试**（都是删掉从 lead 复制来的 build/tests、build/host 之后重新编的）：
- `stage_flow_test`：改前 15 项失败，改后全过。`stage_downloads_test` 加了日志规则和「预设文件不全」的检查。
- 整套：86 项 ok（含 strings.py），0 失败，跳过 5 项（curtain、digits、don、skin、webp，本来就跳过）。
- TSan：stage_flow、stage_downloads 通过，没有报告。ASan：stage_flow、stage_downloads、stage、stage_catalog、practice、dan_play、ghost_flow 通过。
- 两条基线：1005500 / 131 / 99 / 131；1000230 / 77 / 77。
- Vita3K（自动操作版），同一首歌放在带预设 OFFOLDER（用游戏自带的 dojo 图）的文件夹里，练习→普通→练习→普通：
  改前两次普通都是随机：`backdrop: common_0 common_4 …`、`backdrop: common_0 common_1 …`；
  改后两次都是 `backdrop OFFOLDER (single, its folder's; asked - OFFOLDER): dojo dojo …`。两次运行的日志里都是 refused 0、lost 0。
- 截图：`docs/pc28/round66/G2-vita3k-practice-to-normal-before-after.png`（上改前，下改后，都是第二次切回普通演奏）。

**没有验证**：没有真机。没有在 Vita3K 上用要联网下载预设的在线歌走这条路（下载的部分只有主机假站点的测试）。长帧没有专门比较。

### G3. 练习模式：在轨道上拖动音符（移植版新增，上游没有）

![3-practice-drag-host](round66/3-practice-drag-host.png)
![3-practice-drag-vita3k](round66/3-practice-drag-vita3k.png)

第一张主机图：上改前，中、下改后。第二张 Vita3K，改后：打开、拖动中、松手后、准备段、演奏中、演奏中拖动。

#### 现象与需求
练习模式原来只能按小节移动（开始、重试都落在小节开头）。用户要求：在音符轨道上左右划动拖动音符，不吸附小节，拖到哪里就从哪里开始。

#### 上游依据
上游没有这个手势。
- `Runtime/Core/PracticeProgress.cs:33,46`：Target 是任意时刻，`PauseAt` 可放在任意位置；`:65-68` 只有按钮移动才取小节线。
- `PracticeProgress.cs:21` 与 `Runtime/Play/PracticeMode.cs:384-400`：从 Target 往前留 2 秒（乘速度）的准备段，再 Seek 音乐。
所以精确起点沿用上游已有的 Target / PauseAt / Rewind，只是多了一种设置 Target 的方法。

#### 改动
- 新文件 `port/app/src/scrub.c/.h`：把画音符用的「时间→位置」规则反过来，得到「手指横坐标→谱面毫秒」。支持 BPM、SCROLL、负 SCROLL、BMSCROLL/HBSCROLL、DELAY、拍号、JPOSSCROLL、SUDDEN 和流速选项。
- 以谁为准：手指按下处最近的、会动的音符；没有就取最近的小节线；再没有就按当前 BPM。各音符速度不同时，只有被按住的那个保证跟手。
- 音符静止或极慢（SCROLL 0、停止段）时，按谱面普通速度走，每像素最多 10 毫秒，不除零、不跳。范围限制在第一小节到曲末。
- 演奏中：按下照旧立刻响、立刻判定（点击没有变慢）。500 毫秒内横移到 64 像素且横向至少是纵向 1.5 倍，才算拖动：音乐暂停、菜单打开，成绩和判定回顾退回到按下之前。按下时那一声「咔」已经发出，收不回来。
- 暂停中：横移 16 像素开始拖，竖划仍是滚动左侧列表。
- 松手后停在原处不自动播放；按 START 从该处开始，先有 2 秒准备段（音符和音乐从更早处滚入，准备段里的音符不判定）。
- 重新开始、曲子放完：都回到拖动的起点，按几次都一样。要回开头，用「小节」那一行。按钮移动小节后，拖动的起点作废；取消调整则还原。
- 演奏中途按暂停再继续：从暂停处继续（同上游）。
- 拖动时：其他按键不起作用；START 或 × 在当前位置结束拖动并开始；第二根手指不起作用；手指消失（系统取消、切后台）等于在最后位置松手。
- 轨道上方显示「起点 分:秒.毫秒 · 第 n / m 小节」，下方有一行操作说明，中日英三语。
- 顺带修正：暂停预览往回拖时，已过去的气球会重新出现，过了结尾则消失。
- 日志新增一行 `practice starts at … us of the chart …`，供真机核对。测试包脚本新增 `slide`、`where`。

#### 与上游不同（按用户要求与上游不同）
- 整个手势、位置提示、说明文字；「重新开始」和曲末回到拖动的起点。
- 拖动的起点之后，仍会演奏起点前「良」范围内的音符：手把音符放在判定圈上总有几毫秒偏差，否则刚对准的音符会被跳过。起点毫秒和音乐不受影响。

#### 手感数值（供用户判断）
- 演奏中起拖 64 像素（1920 宽的设计坐标，Vita 屏上是 32 像素），500 毫秒内。
- 暂停中起拖 16 像素（屏上 8 像素），这 16 像素不计入移动。
- 惯性：没有。准备段 2 秒。松手后保持暂停。

#### 测试（主机）
- 新增 `scrub_test`：映射、精确起点（音乐、音符、判定一致；含 0.5×、1.7× 和判定/音频偏移）、不回退、点击与拖动区分、按键/第二指/手指消失、模式隔离、边界、长谱。
- 全套：86 通过、0 失败、5 跳过（curtain、digits、don、skin、webp）。
- scrub、practice、touch、press_time 另跑 ASan 与 TSan，均通过。
- 计分基线：1005500 / 131 / 99 / 131；1000230 / 77 / 77。
- 长谱 12000 音符、1501 个变速点（电脑上测，不是 Vita）：开始拖约 0.2–0.3 毫秒（含两帧更新），每次移动约 0.03 微秒。

#### Vita3K（测试包，TEST PULSE）
- 拖动中、松手后、按 START 后，起点都是 2197916 微秒；音乐从 197916 微秒开始，正好早 2 秒。
- 演奏中拖动：停在 3593941 微秒，之后从该处开始，音乐从 1593941 微秒开始。refused 0。
- 截图：docs/pc28/round66/3-practice-drag-host.png（上：改前；中、下：改后），3-practice-drag-vita3k.png。

#### 没有验证
- 真机一项都没有验证：手感、帧时间、长帧、真实触摸屏的抖动和系统取消。
- Vita3K 里只走了练习模式；「其他模式不触发」只有主机测试（普通、幽灵/双轨、段位、幕布未开）。真实联机房间没有测。
- 没有用真实的变速长曲在 Vita3K 或真机上拖过。

### 合并后的检查

代码是 `500a101`，从干净的目标文件编的。

- 整套 `test.sh`：87 项 ok，0 失败，5 项照旧跳过（curtain、digits、don、skin、webp，要原版素材）。
- ASan：stage_flow、stage_downloads、scrub、practice、ending、ghost_flow、dan_play、touch、press_time、second_seat、settings 通过（合并后、`500a101` 以前的代码上跑的，之后只改了 `stage.c` 一处读取和一个测试）。
- TSan：stage_flow、stage_downloads、scrub、practice、ghost_flow、loads、ghost_pictures 通过。第一次跑时报了 `stage.c` 的 `stage_prepare` 用普通读取看 `g_reading`，另一个线程正在原子写入；是老代码，没有实际后果，已改成原子读取。
- 两条基线不变：1005500 / 131 / 99 / 131；1000230 / 77 / 77。
- Vita3K：两场幽灵对战（110 秒）、练习拖动、练习→普通→练习→普通，全部走完。`refused 0, lost 0`，没有 `picture missing`，贴图最多 84,734 / 113,664 KB。
- Vita3K 里仍有的：换画面时个别文字晚 1 到 4 帧出现（`characters came late`，每次运行 3 到 6 行）；标题画面和换场时有长帧；演奏里各有一次 37、44 毫秒的长帧。模拟器的帧时间不代表真机。

### 没有验证

- **真机全部没有跑**：拖动的手感、帧时间、触摸屏的抖动、鼓的观感。
- 要联网下载背景预设的在线歌，只在主机上用假站点测过。

### 安装包

| 包 | 字节 | SHA-256 |
| --- | --- | --- |
| 正式 `OurTaikoPlayV.vpk` | 76,897,936 | `363fadd72ad66eb81453b99b4684a8cc566c52b9dac168dc19972a25e5854aad` |
| 其中 `eboot.bin` | 3,769,455 | `93f6a8ecbd86b889cfeb35e80c6341184ff9c93a53d5c007b9357cc231e3c20b` |
| 测试包（`OTPV_BENCH=1`，模拟器用） | 77,900,685 | `794e9e91313ff556341f27ec4039f46effaae11904a72c2734722e3f5470a4cd` |

## 第六十七轮：联机演奏和远程双人接到主菜单（2026-12-27，macOS）

G1 到 G3 以后接着做的两个联机模式。房间、会话、演奏、结果在第四十六到六十二轮已经做好，这一轮把它们接到主菜单，从头走到尾，补上走查中发现的缺口。上游以 502a34d 为准。

**没有真实账号、没有连过真实房间服务器、没有上过真机。** 下面都是主机和 Vita3K 对着本机假服务器的结果。

### 开关和安装包

- `OTPV_ONLINE`（`port/app/CMakeLists.txt`）决定安装包里有没有这两个模式，**默认关**：正式包里没有它们的代码、图片和板子。`OTPV_ONLINE=1 port/scripts/build.sh` 出 `build/online-vita/`。真机联调通过以后，把默认值改成 ON 就是正式开放。
- 联机包里，主菜单「幽灵对战」下面多一块「联机演奏」。「远程双人」和上游一样，要先点右上角的星星按钮（或在设置左侧输入 ↑↑↓↓←→←→○×○×）才出现。
- **世界模式没有做，也没有板子。** 星星按钮和暗号都带不出它。
- nghttp2 的 MIT 许可在每个包的 `data/licenses/nghttp2.txt`，标题画面的开源协议页多一行说明。

| 包（代码 `2638a3f`） | 字节 | SHA-256 | `eboot.bin` 字节 | `eboot.bin` SHA-256 |
| --- | ---: | --- | ---: | --- |
| 正式包（没有联机） | 76,906,580 | `a008e46b9d143ac15498b42f560b985439e42e4d2dbcd0baf49fcdcc4c43cbf3` | 3,776,734 | `cdad508f60d3e47d0344681a737d2e9b4e13ef7e43ac6f09b2bfb7c6679b1600` |
| 联机包（`OTPV_ONLINE=1`） | 77,900,159 | `9440dbf53726e665ed9fdbdf19dceb57ede3b31ea70343ab85d97b0ad486d813` | 3,988,922 | `09c60d2167715650d587c017a512e027da0b50b24d9b8b850d719bbdb3e649f9` |

真机步骤：联机演奏 [`docs/reports/r66-online-steps.md`](../reports/r66-online-steps.md)，远程双人 [`docs/reports/r66-remote-steps.md`](../reports/r66-remote-steps.md)。

### 联机演奏

![rooms-menu-vita3k](round66/rooms-menu-vita3k.png)
![rooms-round-vita3k](round66/rooms-round-vita3k.png)
![rooms-line-lost-vita3k](round66/rooms-line-lost-vita3k.png)

#### 走查时发现并修好的

| 现象 | 原因 | 改法 |
| --- | --- | --- |
| 断线后约 4.5 秒就放弃，服务器却为人留 10 秒位置 | 照上游只试 3 次（`MultiSession.cs:30`、264） | `multi_session.cpp:15、90`：一直试到约 10 秒 |
| 重连时登录令牌正好过期，直接被请出房间 | 重连不换新会话 | `multi_session.cpp:110`：每次断线换一次 |
| 网站暂时连不上，被当成「没登录」，弹出登录面板 | 换会话失败一律报 `AUTH_REQUIRED` | `online.cpp:2551`：断网或 5xx 报 `AUTH_UNAVAILABLE` |
| 方向键按列表顺序跳，L / R 也会移动焦点 | 焦点按添加顺序走 | 按位置走，到边停，按住连走；L / R 不做事（`room_screen.c`、`room_select.c`；`plates.c`） |
| 五个人时计分板压住左边的良率、良、可、不可的数字，也压住长歌名 | 卡片固定以 980 为中心（`MultiHudView.cs:24`），五张从 530 开始，判定统计到 576 | `room_play.c:186`、`game.c` 的 `cards_from`、`draw_play_title`：开着判定统计时卡片从 592 开始；歌名只用卡片右边的宽度 |
| 选曲时打开搜索，成员列表压在搜索框的右边 | 两者都画在最上面 | `room_select.c:30`：搜索开着时收起成员 |
| 演奏选项里能打开「自动」，开始后又不算数 | 选项不知道自己在房间里 | `game.c` 的 `option_greyed`：在房间里「自动」变灰，光标从「速度」开始 |
| 退出房间后，菜单上还留着「再按一次退出房间。」 | 提示按时间消失 | `room_parts.c:310`：第二次按下时就收掉 |
| 等别人载入时，「等待其他玩家…剩余 N 秒」每过一秒整行消失一两帧（Vita3K 拍到过空的面板） | 每秒是一句新文字，字要重新做 | `room_play.c` `draw_waiting`：字按任何位置都能用的样子做，数字在幕后先做好。改后连拍 5 张，40→39 秒都有字 |
| 在大厅等人时没有按键，主机会熄屏、待机，然后掉线 | 没有告诉系统 | `main_vita.c:62`：在房间里每秒一次 `sceKernelPowerTick`。**只能在真机上看到效果** |

#### 逐项

| 项目 | 状态 | 怎么测的 / 为什么没法测 |
| --- | --- | --- |
| 主菜单板子 → 三块板子 | 已测 | 主机；Vita3K a |
| 公开自由房间、建私人房、5 位房号加入 | 已测（假服务器） | 主机 `room_screen`、`multi_server`；Vita3K a 用十字键输号码 |
| 房间列表 | 没有这个功能 | 上游也只有自由房间、私人房间、输入号码三种入口 |
| 每人选一首、随机、取消重选、本机歌被拒 | 已测 | 主机 `room_select`；整局见下 |
| 抽选、选难度、载入、等齐 | 已测 | 主机 `room_select`、`room_round` |
| 歌曲缺失时下载；下载或谱面失败 | 已测 | 主机 `room_round`；Vita3K c、d 的歌不在列表里，由本机假站点下载 |
| 计分板、名次、结果、再来一局 | 已测 | 主机；Vita3K d 连打三局 |
| 五个人 | 已测 | 主机；Vita3K |
| 中途加入、离开、房主离开、移出、公开房间 | 已测 | 主机 `room_screen`、`room_round` |
| 房满、号码不存在、忙、版本不符、被踢、被顶替、房间关闭 | 已测 | 主机，每个代码一遍 |
| 选曲或难度超时 | 已测 | 主机 `multi_server`（10021）、`room_select` |
| 断网 5 秒 | 已测 | 主机：选曲（`room_select` lost）、载入后等别人、演奏、曲终（`room_round` breaks）各一次，另有服务器离开 5 秒再回来（`multi_server` 10016）；Vita3K c：演奏中断 5 秒，歌不停，第 4 次连回，计分板继续 |
| 断网很久 | 已测 | 主机：约 10 秒后写明原因，单人的部分照常打完 |
| 真的关掉 Wi-Fi 再打开 | 没法测 | 要真机。假服务器只能拒绝连接，不能让网卡消失 |
| 待机、PS 键、不自动熄屏 | 没法测 | 要真机。唤醒后歌接着走，断线由重连处理 |
| 开着「自动」仍要自己打 | 已测 | 主机 `room_round` |
| 触屏：不误触左上「退出」；触屏鼓不盖计分板 | 已测 | 主机：按在「退出」上不出鼓声，要按两次；Vita3K 截图：鼓在下半部，卡片、「退出」、提示都在鼓之上 |
| 成绩上传 | 已测（假站点） | 主机：一局只交一次；中途退出不交。真实网站没法测 |
| TLS 上的 gRPC | 已测 | 主机：自签证书，根证书对了能连，不对就拒绝 |
| 真实服务器地址 | 只看了公开信息 | 游戏本来就会问的那个只读地址，不带登录：回 200，协议 1 到 2，最多 5 人；移植版说 2。TLS 1.3，接受 h2 |
| 协议版本检查 | 已测 | 主机 `site_rooms`；服务器最低要求高于 2 时提示更新 |
| 令牌过期后换新 | 已测（假站点） | 主机 `multi`、`site_rooms`；真实有效期不知道 |
| 真实账号、真实房间、第二个真实客户端 | 没法测 | 清单在 `docs/reports/r66-online-steps.md` |

#### 合并 fix/r66-lead（b8843af）以后

- 一局的背景仍是自己的：`open_loading` 里 `song_brought` 不为空就不带文件夹预设，种子 0（`PlayRequest.cs:168` 只有远程双人有种子），也不留练习或上一首的预设。`room_round` 先塞进假的旧预设再查。
- 练习的划动轨道在房间里不会开始，也不会暂停：`lane_drags` 有 `!in_round`；测试里故意打开练习再划，歌照走。
- 触屏鼓又是 HUD 的最后一层，`room_play_draw` 仍在它之后，所以盖不住计分板。截图可见。
- 合并把生成的 `lang_table.h` 的条数留成了 733（实有 736），最后三句会丢；已重新生成。

#### 内存和贴图

Vita3K d，连打三局再回主菜单（日志每 2 秒一行）：三局演奏中都是 80,626 KB，曲终最高 105,194 KB（上限 113,664 KB），大厅 16,581 KB，全程 refused 0、lost 0。

回到主菜单后是 36,004 KB，进房前是 31,385 KB，**没有回到完全一样**。打一局和打三局后都是 36,004 KB，不会越打越多；普通单人打一首再回主菜单是 39,870 KB，所以这是演奏后本来就留下的，不是房间留下的。只进出房间菜单、不演奏，会回到 31,385 KB。

#### 与上游不同

1. 断线重试到约 10 秒（上游约 4.5 秒）。
2. 重连时换一次登录会话。
3. 网站连不上不弹登录面板。
4. 五个人时计分板右移 62，歌名收窄。
5. 搜索打开时收起成员列表。
6. 在房间里「自动」变灰。上游的 `OptionMenu.cs:41` 有这个灰法，但选曲没有用它。
7. 退出后立即收起「再按一次」的提示。

#### 已知、没有改

- 连打数的扇形出现时（约 1.8 秒）会盖住左边的判定统计，也会被第一张卡片压住一角。单人演奏时扇形同样盖住统计。
- 服务器地址、协议都照上游；真服务器有没有别的要求，只能联调时知道。

#### 截图（`docs/pc28/round66/`）

- `rooms-menu-vita3k.png`：主菜单板子、三块板子、用十字键输号码、五人大厅
- `rooms-round-vita3k.png`：抽选、选难度、等别人、演奏、名次
- `rooms-line-lost-vita3k.png`：演奏中断线 5 秒、连回以后、名次、回主菜单
- `rooms-counter-host.png`：主机画的，五张卡片不压判定统计，很长的歌名收在右边

### 远程双人

![remote-vita3k-walk](round66/remote-vita3k-walk.png)
![remote-host-touch-drum](round66/remote-host-touch-drum.png)

#### 现象、根因、改动

| 现象 | 根因 | 改动 |
| --- | --- | --- |
| 没有入口 | `modes.h` 的 `REMOTE_TWO_PLAYER_SCREEN` 固定是 -1 | 有 `OTPV_ROOMS` 时是 `OTPV_SCREEN_REMOTE`，否则仍是 -1。世界模式永远是 -1，星星按钮和暗号都带不出它 |
| 对方总是默认的咚酱和名牌 | 会话只给名字，移植版没有去取。上游 `Remote/RemotePartner.cs` 会取 | `online.cpp` 新增 `online_partner`、`online_partner_look`，向网站要对方的名牌和装扮；房间、载入、演奏、结果都用它。取不到就保持默认，下一个阶段再要一次；有歌曲文件要下时先让路 |
| 方向键不按位置走 | 上游的 `PlateUi` 把所有按钮排成一圈，左右依次走 | `plates` 加 `by_place`，两种联机画面都打开：左右留在本行，上下走到最近的一格并记住原来那一列，按住会连走 |
| 载入完、等同伴时主机睡眠，醒来还留在这一局 | `remote_play.c` 的 `starts` 没有看 `suspended`，上游 `RemoteMode.Ready` 看 | 从演奏画面出现起记下，照上游离开这一局 |
| 「3 秒内再按一次」在慢帧时变长 | 按帧累加，而每帧的时间有上限 | 改用时钟，与上游相同 |
| 离开 Entry 时没有归还两块板子的图 | 归还的清单里没有 `ghost/ghost_board` 和 `multi/entry_board` | 加上 |

#### 与上游不同

- 方向键按位置走：**按用户要求与上游不同**（第六十五轮 R3 对幽灵模式的要求）。联机演奏也一样。
- 仍没有复制号码的按钮，Vita 上没有可用的剪贴板。
- 两条轨道时触控鼓缩小到 42%，见第六十六轮 G1。

#### 测试

新测试 `remote_pair_server_test`：两个完整的游戏进程，只用按钮（1P 用按键，2P 用手指），从标题画面走到标题画面。`bad_line.py` 在中间加延迟、抖动、重传和断线。以前的 `remote_play_server_test` 由测试代码直接操作房间，`remote_scene_test` 的对方由测试扮演，都没有覆盖这一段。

| 走法 | 内容 | 两边歌曲 0 时刻相差（多次运行中最大） |
| --- | --- | ---: |
| songs | 三首，轮流选歌，难度和选项各不相同，看详情，触控鼓和轨道划动 | 0.12 ms |
| near | 延迟 20 ms，抖动 10 ms，1% 丢包 | 0.87 ms |
| far | 80 / 30 ms，2% | 5.81 ms |
| farther | 200 / 60 ms，3% | 9.26 ms |
| cuts | 等待、选歌、设置、载入、演奏、结果各断 5 秒，都回到原来那一步 | 0.12 ms |
| quiet | 线路静默 8 秒 | 0.03 ms |
| lost | 演奏中断 25 秒，两边都打完自己的歌 | 0.02 ms |
| leaves | 等待时睡眠、演奏中睡眠、START 两次、对方离开 | 0.06 ms |
| lacks | 一边下载不了，双方都有说明，换一首后正常 | 0.02 ms |

- 对方打完整首的每一局，对方的分数、良可不可、连段、连打、魂槽、皇冠在两台机器上逐项相同。
- 假网站收到的只有自己的成绩，每首一次，带自己的座位和这一局的编号。
- 合并 G1–G3 以后另查了三点：两边用同一个种子和同一份请求选背景，不带选曲文件夹的预设；手指划过轨道不会暂停也不会拖动；触控鼓在下轨魂槽下方，不挡轨道。主机上只有一套背景，所以「选到同一套」只由请求相同来保证。
- 协议和时间规则：`remote_upstream.py` 用上游自己的 C# 产生对照数据，`remote_wire_check.py` 查字节，覆盖够用，没有再加。


#### 没有验证

- 真实房间服务器、真实账号、上游客户端、两台真机、真机上的声音差、真实 Wi-Fi 断线。
- 谱面摘要和判定与上游客户端对打时是否一致：只和本移植自己的另一个进程对过。
- Vita3K 里走的是游客，成绩上传只在主机测试里验证。

#### 对方坐下的那一刻

![remote-arrival-before-after](round66/remote-arrival-before-after.png)

合并包在 Vita3K 上看到：对方刚坐下时自己的咚酱消失，对方先是红脸的普通咚酱、没有名牌，气泡和中间的牌子是空的。

- 原因一：`remote_scene.c` 的 `dress()` 在对方到来时把两个咚酱都重新摆放，自己的也要等新姿势。现在只摆放位置真的变了的那一个。
- 原因二：对方的外观还没读到就开始画。现在没有准备好之前座位仍显示为空，画面停在「等待朋友加入」；咚酱、名牌、名字、气泡同一帧出现。外观最多等 1.5 秒，等不到就用那一边的普通外观；读文件最多再等 2.5 秒。
- 原因三：气泡、牌子、设置页、提示、断线、结束、载入和结果的固定文字是出现时才做的。现在进入房间后每帧提前做一部分（`remote_screen_ahead`）。
- `text.c`：上一帧以别的大小出现过的文字，如果这个大小的字已经提前做好，就直接用。这一处影响全部画面。
- 按用户要求与上游不同：上游先显示普通外观，再换成对方的。

截图：`docs/pc28/round66/remote-arrival-before-after.png`（Vita3K；每张截图时模拟器停住 0.6 秒，所以图上的倒数秒数比实际走得快）。

### 文字和图片晚几帧才出现

合并包的走查日志里还有 `came late`。真机比这台 Mac 慢，所以逐处改掉，而不是当作看不见：

- 联机演奏：改前每趟走查有 6 到 19 帧缺字（进房间、看名次、选曲、加载、演奏、结果）。现在下一个画面的字在幕布合着时先做；画面正在等的字排在预先做的字前面（`text.c` 的 `later`）；事先不知道的字（别人的名字、曲名）做好以前不画它的板子；名次画面等字齐了才出来，最多等 0.5 秒。
- 普通单人结算也有：「新纪录」的两张图晚 1 帧，只有双板时才提前读。现在一块板也提前读（`game.c` `expect_boards`）。
- 个人最佳面板把翻译用的标记画了出来，显示成「panel 连打」（单人也有），现在是「连打」。
- 测试包的日志写出是哪些字：`OTPV_BENCH late on screen N: [字] 大小/16`。
- 按用户要求与上游不同：上游先画板子、字随后到；这里一起出现。

另外 ThreadSanitizer 查出一处竞争：图片线程第一次读咚的模型时，用的是「当前在说哪一个咚」的指针，而远程双人每帧都在改它，内存可能分给错的那个。现在固定用自己的那一个（`don3d.c` `make_work`）。

### 两边合并后的检查

从干净目录重新编译以后（`7521ad0`；`2638a3f` 只放宽了一个测试的时限）：

- `test.sh`：88 通过，0 失败，跳过的 5 个本来就不由它运行。`strings.py --check`：736 条，0 错。
- 计分基线不变：1005500 / 131 / 99 / 131，1000230 / 77 / 77。
- ASan：联机、房间、远程、文字等 16 项全部通过。
- TSan：同样 16 项，0 个数据竞争。`remote_pair_server_test` 第一次没过：18 个进程和别的测试一起跑，30 秒里还没走到按键那一帧，和竞争无关；单独重跑 18 个进程全部通过，时限改为 120 秒。
- Vita3K，`2638a3f` 的测试包，本机假服务器：

| 走查 | 内容 | `came late` | refused / lost | 贴图最高（上限 113,664 KB） |
| --- | --- | ---: | --- | ---: |
| 联机 a | 主菜单、输号码、五人大厅、选歌 | 0 | 0 / 0 | 71,115 |
| 联机 c | 演奏中断线 5 秒、连回、名次、回主菜单 | 0 | 0 / 0 | 81,627 |
| 联机 d | 连打三局、回主菜单 | 0 | 0 / 0 | 105,319 |
| 远程双人 b | 星星按钮、配对、一局、结果、详情、离开到标题 | 0 | 0 / 0 | 76,878 |

远程双人那一局两边的计数 0 处不同，对方延迟 250 ms。

**仍然没有验证**：真机、真实账号、真实房间服务器、上游客户端、真实 Wi-Fi 断线。文字是否都赶得上，要看真机日志里的 `came late`。

## 第六十八轮：只选了头饰的 Don 没有身体（2026-12-28，macOS）

用户反馈 PS Vita 2000 上 3D Don 加载不出来。实际是缺了身体：装扮为「头 + 默认身体」时，网站给的 0 号身体被当成「没有」丢掉，只剩脸和头饰。与机型无关。经过、改动、检查和要用户补充的信息见 `docs/reports/psv2000-don3d-load-failure.md`。

- `don_look_needs`（`don_look.c`）：分开选的头和身体，0 号也有自己的文件。
- `Builder::stand_in`（`don_outfit.cpp`）：缺的那一份用自带的默认 Don 顶上。上游会缺一块，这里不照搬。
- `log.txt` 写出装扮的编号、缺了哪一份，以及完全没有 3D Don 时的原因。

安装包：`OurTaikoPlayV-online-cafa88c.vpk`（`OTPV_ONLINE=1`，和 v0.53 正式发布一样带联机入口）：77,902,027 字节，SHA-256 `fd740523fa0cc546b279cc27da7b36945a7802111bf1b318b1f782ae9a0a79ab`；`eboot.bin` 3,990,318 字节，SHA-256 `6ebd2462a5bd6a9fe885feca3933261406ae52f65c2080baf0cde4e243907058`。

## 第六十九轮：登录只剩扫码（2026-12-31，macOS）

### 为什么改

移植版从第二十七轮起用账号密码登录，走的是账号中心的 `POST /api/v1/game/account/login`。上游在 `25840fe`（2026-12-31）删掉了游戏里最后一处用密码登录的代码，账号中心接着会删除这个接口。删掉以后，老的安装包就登不上新账号了。

用户决定：移植版只保留扫码登录。用户名、密码两行，密码键盘和相关的文字都去掉了。已经保存在主机上的账号不受影响，照旧直接选。

### 玩家怎么登录

1. 在登录面板选「登录其他账号」，按一次 ○，右边出现二维码和 8 位验证码。
2. 用手机扫码，在打开的网页上登录自己的账号。密码只在这个网页上输，不经过主机。
3. 核对网页上的验证码和主机上的一样，然后确认。
4. 约 5 秒内主机问「要把这个账号保存在本机吗？」。选「保存」，以后直接选这个账号，不用再扫。

### 和账号中心怎么说话

依据是上游 `Online/OurTaikoAccounts.cs` 的 `AccountCenter.BrowserLoginAsync`。两个接口都在 `https://sso.ourtaiko.org/api/v1/game/account/` 下：

| 接口 | 发什么 | 回什么 |
| --- | --- | --- |
| `POST device` | 主机的名字 | `deviceCode`（64 位，只有主机知道）、`userCode`（8 位验证码）、`expiresIn` 300 秒、`interval` 5 秒 |
| `POST device/token` | `deviceCode` | 还没人确认：202，`{"pending":true}`；同意了：登录凭据和账号资料 |

二维码里是 `https://sso.ourtaiko.org/game/authorize/?code=<验证码>&lang=<语言>`。语言跟着游戏，没在网页上登录过的人会看到这种语言。

| 账号中心的回答 | 主机怎么做 |
| --- | --- |
| 410，或 5 分钟到了 | 「授权已过期，请重新发起。」 |
| 403，代码 `DEVICE_DENIED` | 「已拒绝本次授权。」 |
| 要验证码时就得到 404 | 「暂时无法登录。」 |
| 其他的 401、403 | 「登录被拒绝」 |
| 要验证码时就得到 429 | 「登录尝试次数过多，请稍后再试」 |
| 等待中得到 429 | 不报错，间隔加 5 秒；回答里写了更长的时间就照它 |
| 等待中断网，或得到 5xx | 不报错，继续等；间隔加倍，最长 10 秒，恢复后回到原来的间隔 |
| 其他错误，例如要验证码时没有网络 | 「失败（原因）」 |

发起、「等待中」和 5 分钟到期，在 Vita3K 里对着真实的账号中心走过，没有人去确认。同意、拒绝和其他错误照上游源码写，只对着假的账号中心测过。

### 移植版的做法

- 联网的线程到了时间才去问一次。两次之间照常做别的事，例如投票、下载名牌。取最高分、上传成绩、查星数这些可能很慢又不急的，等登录有了结果再做；发起登录时正在做的会让开，之后重来。
- Vita 上 C++ 的「稳定时钟」其实就是系统时间。等待时系统时间被往回拨，也会照常去问，不会停在二维码上。
- 谁拿着 `deviceCode`，谁就能领走这次登录。所以它不写进日志，不放进二维码，也不交给画面，用完就抹掉。
- 按 × 取消或离开面板，就不再问。如果玩家刚好在这时确认了，那份没人用的登录会退掉，不留在账号中心。
- 等待时屏幕不变暗，主机不自动待机，因为玩家这时拿着手机，不会碰主机。
- 主要改动在 `online.cpp`（要验证码、轮询）、`login.c`（面板）、`panel.c`（画二维码）、`main_vita.c`（保持亮屏）。入口的网页二维码用同一个画法，也变成整数像素。

### 与上游不同

| 项目 | 上游 | 移植版 | 原因 |
| --- | --- | --- | --- |
| 登录方式 | 浏览器、扫码两种 | 只有扫码 | Vita 自带的浏览器不适合打开这个网页 |
| 出二维码 | 选「登录其他账号」，再选一种方式 | 选「登录其他账号」按一次 ○ 就出 | 只有一种方式，不用再选 |
| 等待时取消 | 敲咔就取消，因为太鼓没有返回键 | 只有 × 和「取消」按钮；十字键、L / R、摇杆不起作用 | 主机有返回键；拿手机时容易碰到别的键 |
| 等待中得到 5xx | 报错，要重来 | 继续等 | 网站偶尔出错时，不用重新扫码 |
| 等待中断网 | 间隔一直加倍，可以长到几分钟 | 间隔最长 10 秒 | 主机可能正连着这部手机的热点，扫码时断一下很常见；连回来后不该再等几分钟 |
| 屏幕 | 没有特别处理 | 等待时保持亮屏 | 手机要扫屏幕上的码 |
| 二维码的大小 | 先画成一张图，再缩到固定的大小 | 每个小方块是整数个像素 | Vita 的屏只有 960×544，缩放后小方块会发虚、大小不一，不好扫 |

### 测试结果和安装包

代码 `ab51325`，之后只改了文档。

| 检查 | 结果 |
| --- | --- |
| 整套测试 | 89 项通过，0 项失败，5 项按惯例跳过（curtain、digits、don、skin、webp） |
| ASan（online、qr、presence、room_screen、settings） | 5 项通过 |
| TSan（online、presence、site_rooms） | 3 项通过 |
| 画面回归 | `score=1005500 good=131 rolls=99 max_combo=131`，和之前一样。和 main 逐张比，138 张里有差别的只有登录的几张、入口的二维码，以及 curtain、loading（新的补齐了原来缺的字）和 wheel_skip（颜色差 1 级） |
| 文字表 | 736 条，0 条有错 |

`online_test` 里有一个假的账号中心，走过同意、拒绝、过期、请求太频繁、断网、网站出错、取消时刚好确认等情况。

Vita3K 连真实的账号中心：

- 中文、英文、日文各走一遍：出码、等待、按 ×、再出码、用手指点「取消」，都正常，约 60 帧。
- 从截图里解出来的二维码，网址、验证码和语言都对，验证码和画面上的字一样。
- 等待时按十字键、L / R、推摇杆，二维码都不消失（L 和摇杆是在 `b1ac359` 上走的，之后面板的代码没有再改）。大约每 5 秒问一次。
- 不去确认，放满 5 分钟：提示「授权已过期，请重新发起。」，再按 ○ 得到新的验证码。
- 日志里没有 `deviceCode`。
- 偶尔验证码会少画一两位（专门重复 32 遍，出现 1 遍）。那时内存里这个字的像素是完整的，和第三十三、五十七轮查过的一样，是模拟器的贴图缓存没有更新，不是游戏漏画。

| 包 | 字节 | SHA-256 | `eboot.bin` 字节 | `eboot.bin` SHA-256 |
| --- | ---: | --- | ---: | --- |
| `OurTaikoPlayV-online-ab51325.vpk`（`OTPV_ONLINE=1`，带联机入口，和 v0.53 正式发布一样） | 77,904,023 | `40070759b36e14f5796ef64c8b53d40125a3080f60142a7f6c01871b338869b3` | 3,992,272 | `713d9b56f99c488f87cf452fa5df195bedc0aa5eb37ba00de6c96406f318992a` |
| `OurTaikoPlayV-ab51325.vpk`（不带联机入口） | 76,913,066 | `cb96e85cda6f83cecd92f8e9ebf780f8b278cfd4ee893337c9766e16fd45dfcd` | 3,783,304 | `18edd7209c4711600d7c2fed64c1ded6b4fa8c1955b92f2ea079dfdceeb13087` |

两个包里都已经没有 `account/login` 这个地址。

### 已知、这次没有改

- 登录着一个账号再登录另一个时，如果同时弹出三张好友通知，最下面那张会盖住验证码的最后一位，约 6 秒后消失。
- 发起登录时如果正在核对原来的账号、投票或取设置，要等它做完才出二维码。
- 等待时系统时间被往后拨过 5 分钟，会提示已过期，重新发起即可。

### 没有验证

- **真实账号**：还没有用真实账号扫码登录过。
- **真机**：手机能不能扫出 Vita 屏幕上的二维码、等待时屏幕是否一直亮，都要在真机上看。步骤见 `docs/TODO_CURRENT.md` 第六十九轮。
