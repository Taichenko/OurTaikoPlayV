# 贴图布局与缺项修正 · 2026-12-22

参照本地只读上游 `ref/OurTaikoPlay`（提交 `a80637e`，同时核对 GitHub `main` 最新 `66eb0846` 含 `global/course_guide` 指引提交 `#229`）、`ref/OuRustTaiko/src/player.rs` 及本地 PC 基准（`docs/pc22/*.png`），逐屏修正选曲轮盘、难度选择、演奏与结算的贴图、UV、层级和缺项。

## 对照结果

宿主 `fairy stage` 与 PC 基准（内容区 RGB 平均绝对差 0–255，越低越接近；基准与宿主采样时刻及成绩仍不同，演奏帧为 20.5 s GOGO 与 PC 静态帧对照）：

| 画面 | 修改前 | pc22 | 本次 | 三联对照 | Vita3K (960×544) |
|---|---:|---:|---:|---|---|
| 入口 | 11.11 | 7.73 | **7.73** | [credit](../pc22/compare_credit.png) | [v_credit](v_credit.png) |
| 选曲轮盘 | 56.21 | 36.69 | **31.00** | [compare_select](compare_select.png) | [v_select](v_select.png) / [v_scroll](v_scroll.png) |
| 难度选择 | 41.60 | 19.83 | **11.79** | [compare_select_diff](compare_select_diff.png) | [v_diff](v_diff.png) |
| 演奏 | 62.36 | 60.72 | **35.85** | [compare_play](compare_play.png) | [v_play](v_play.png) |
| 结算 | 40.08 | 30.42 | **20.19** | [compare_result](compare_result.png) | [v_result](v_result.png) |

宿主单帧：[select](select.png)、[select_diff](select_diff.png)、[play](play.png)、[result](result.png)、[wheel_motion](wheel_motion.png)、[cursor_motion](cursor_motion.png)、内置曲里魔王提示 [default_select_diff](default_select_diff.png)；返回轮盘：[v_return](v_return.png)。

## 主要改动

### 素材 staging（`port/tools/optimize_assets.py`）
- 补齐 3 个缺失目录：`song_select/score_table`、`global/course_guide`、`ui/material_symbols`。
- 将 `song_select/score_table/score_table.png` 加入半分辨率预缩放（1924×852 → 962×426）。
- 对 `L`/`LA` 灰度带透明 PNG（如 `ui/material_symbols/pause_circle.png`）在 staging 时转为 `RGBA`，确保宿主 `stb_image` 与 Vita `vita2d` 一致解码。

### 渲染后端（`port/app/src/gfx_soft.c`、`port/app/src/gfx_vita2d.c`）
- `gfx_soft.c`：`gfx_texture_draw_uv` 遵守 `gfx_clip` 裁剪区域，对齐 Vita2D 音符轨道裁剪表现。
- 双后端支持 `sw < 0` 水平镜像（用于右半鼓面高光 `drum_don_r`/`drum_kat_r` 以及结算天空和翻转云层）；Vita3K Vulkan 实机验证无背面剔除异常。

### 选曲轮盘（`port/app/src/game.c`）
- **成绩统计板 `ScoreTableView.cs`**：弃用旧错位 `select_nijiiro/tally.png`，改用原版 `song_select/score_table/score_table.png`（6 板 + 13 标记 + 双闪光）与 `game/lane/score_number.png` 数字；修正此前 `7 - best_rank` 导致的金/紫雅与白/银粹 4 项对调错误；魔王/里魔王默认显示合并板（index 5），并同时统计 `course_id` 3 与 4。
- **谱师气泡 `BoardBalloons.cs`**：改用原版 `song_select/box/song_count_balloon.png`（864×144，指针深入展开板顶边 8 px，中心 y=323），替换纯几何圆角条。
- **轮盘曲板**：改用 `song_select/box/bar_genre/0.png` 纵向三切片（`spriteBorder=56/352`），消除闭合态（164 px）圆角边框压扁；补齐曲板皇冠 `song_select/yellow_box/crown_{clear,fc,dfc}/%d.png`（闭合 0.75×、展开上移 87 px）。
- **封面框 `SongJacketView.cs`**：改为保持原图长宽比缩放到最大边 288，外黑框（+28，圆角 18）内白框（+16，圆角 12），中心 (1740, 430)。
- **个人最佳框**：从 (24, 522) 下移到 (24, 530) 310×138，避免贴近成绩板底边 (503) 并与咚酱顶部 (685) 留白。

### 难度选择（`port/app/src/game.c`）
- **底部操作指引**：引入原版 `global/course_guide/`（`panel.png`、`drum.png`、`rim_sharp.png`、`stick_drop.png`）绘制双鼓「选择 / 确定」提示板，居中 (960, 978)。
- **里魔王支持**：同时含魔王与里魔王谱面时，于魔王卡下方显示按 `UraSwitchButton.cs` 配色的「切换: 里魔王 / 切换: 魔王」胶囊，里魔王卡片底部条使用 `ura_oni_plate.png`。
- **AUTO 徽章位置**：阶段 2 移至 `CourseSelect.Enso.unity` 指定坐标 `(596, 486)` 40×40。

### 演奏（`port/app/src/game.c`）
- **暂停图标**：改用 `ui/material_symbols/pause_circle.png` 置 `(24, 0)` 72×72（对齐 `Play.Single.unity`）。
- **加分与时差浮字**：加分改用橙色 `game/lane/score_number.png` 按 `ScoreAddition.anim` 曲线右对齐 `x=255` 上浮，不再遮挡咚酱脚部；手动时差 `-Xms`/`+Xms` 移至 `player.rs` 的鼓上方位置（蓝早红晚，黑描边）。
- **判定图与层级**：判定图（`良/可/不可`）改回 0.25 s 淡出并位于鼓/遮罩层之上；所有 `moji` 假名提示改为音符全部绘完后统一叠绘，避免相邻音符遮挡；小节线改为设计宽 3 px、高 200 px、`alpha=89`。
- **GOGO 与鼓面、气球**：补 GOGO 光带纵向展开（0.1334 s）与火焰缩放（3.474 → 1.351）；右半击鼓高光改为水平镜像；接入 `game/balloon/pop.png` 与 `game/balloon/bubble.png` 气球膨胀/炸裂提示（区别于连打扇形气泡）。

### 结算（`port/app/src/game.c`）
- **魂槽**：移除手绘纯色矩形条，改用原版 `game/gauge/*` + `result/gauge/clear{,_dark}_ja.png` / `rainbow_*.png` / `tamashii_fire/*` 按 `Result.Enso.unity` 0.7× 坐标绘制（`Unfilled` (74,209) 840×58.8、`Soul` (823,207) 61.6×61.6、`Clear` (663,210) 84×28、`SoulFire` (794,118) 179.2×179.2）。
- **背景与云层**：`Sky1` 水平镜像；按 `ResultBackground.cs` + `result_bg.txt` 还原 11 层飘动云（从第 200 帧起始并随 `end_timer` 持续漂移，支持翻转层）。
- **评分徽章**：对齐 `Result.Enso.unity` `(77, 397)` 208×208。

## 验证记录

- **宿主（`fairy stage`）**：`./port/tools/preview.ps1 -Out C:/Temp/otp26/host -Songs C:/Temp/otp-reference01/Songs`，AUTO 456 良 / 0 可 / 0 不可 / 87 连打 / 1007340 分，`Result -> wheel OK`。
- **宿主（内置默认曲库含 `TEST PULSE` 里魔王）**：`./port/tools/preview.ps1 -Out C:/Temp/otp26/default`，AUTO 131 良 / 0 可 / 0 不可 / 73 连打 / 1004210 分，`Result -> wheel OK`。
- **VPK 构建与完整性**：`cmake -S port/app -B C:/Temp/otpv-vita -DCMAKE_C_FLAGS=-fno-inline-functions && cmake --build C:/Temp/otpv-vita` 零警告零错误；`dist/OurTaikoPlayV.vpk` 49,234,442 字节，524 条目 CRC 全部通过，SHA-256 `C8F575BB6549A4D112F2C764760534877C35C104E3B23C5C5FFDF25F154ED05F`。
- **Vita3K SDL 部署与实跑**：524 个解包文件逐一 SHA-256 与 VPK 一致（`mismatches=0`）；从入口 → 轮盘 → 难度 → 演奏（`AFTER PANDORA` 未击打，不可 700）→ 失败结算 → 返回轮盘全流程通过，`OTPV_PERF` 稳态 `fps10=599~600`、`free_user=118489088`（约 113 MiB 空闲，无内存泄漏）；实跑日志无皮肤贴图缺失报错。
- **背景 1:1 滚动与返回回归**：
  - `host_select` `phase=4 y=318 err=3.9e-7`
  - `host_diff` `phase=8 y=318 err=4.7e-7`
  - `v_select` `phase=226 y=318 err=1.0e-7`
  - `v_scroll` `phase=292 y=318 err=1.6e-7`（间隔 1.038 s，横移 66 px）
  - `v_diff` `phase=377 y=318 err=1.4e-7`
  - `v_select` 与 `v_return` 中央轮盘区域平均 RGB 差 `0.000`。

## 余项与未覆盖项

1. **选曲与难度**：
   - 曲库仍为平铺列表（未实现分类文件夹展开、`返回`/`搜索/排序` 条、`bar_genre/1..12` 分流派着色与 `box_chara` 文件夹角色）。
   - 谱面分支标记（`branch_indicator.png` / `branch_indicator_diff.png`）需先在 `port/src/tja/tja.hpp` 与 `songlib` 暴露 `has_branch` 后接入。
   - 个人最佳面板（`SongBestScoreView`）当前仅存总分/冠/级，未保存良/可/不可/连打明细及难度切换轮播；`ScoreTable` 尚未支持按搜索等级切换等级板视图。
   - 难度选择里的「设置 / 演奏选项」图标仅为视觉占位（实际用 `Select` 切 AUTO）；里魔王切换尚无完整 90 帧 `ura_change` 翻面动画；底部指引为静态双鼓贴图，未做敲槌周期动画。
   - 轮盘单行仅展示 `MAKER` 单字段，无 2P 邀请云与 2P 光标。
2. **演奏**：
   - 舞台仍固定为 `common_1`（回退 `common_0`），无随机舞台切换；未接 `#BRANCHSTART` 实时分支切换提示（`branch/level_up|down`）与 `kusudama` 大球演出；左上咚酱为静态裁剪图（仅节拍起伏，无完整 3D 表情）。
   - 手动击打时差浮字（`-Xms`/`+Xms`）与气球炸裂动画尚未在 Vita3K 实机按键回放中截图核验（仅宿主代码检查通过）。
   - `AUTO` 下 Vita3K 实机满魂彩虹/火焰与结算成功页尚未在本轮按键脚本中跑出（`VK_RSHIFT` 未在 SDL 窗口触发，后续需排查 Vita3K 键盘映射并补充实机成功结算截图）。
   - 演奏中连击/分数 `TextStretch` 拉伸动画、100 连击以上 `combo/gleam.png` 闪光、单格魂槽 `cell_fade` 与 `tamashii_overlay` 细节待补。
3. **结算与全局**：
   - 结算缺少「成绩 / 判定详情」分段切换页与判定偏移散点图、未记录历史最高分差值及「最高分更新！」字样；`result/score/difficulty.png` 与 `max_combo_ja.png` 仍为日文图集；Entry 缺少动态烟花、在线入口与双人模式。
   - 未在 PS Vita 1000 真机上测试长时间滚动、显存峰值、帧率稳定性与音频/打击延迟。
---

## 追加修复（2026-12-22 04:09，按 OurTaikoPlay 源码补齐）

- **PREIMAGE 封面**：`port/src/tja/tja.hpp/.cpp` 现在解析 `#PREIMAGE`；`OtpvSongEntry` 新增 `jacket[300]`，
  由 `LocalSongScanner.cs:196` 的规则生成：有 PREIMAGE 时用 TJA 目录 + PREIMAGE，否则退回 OpenTaiko 习惯的同名 `.png`。
  `skin.c:skin_jacket` 现在直接接受准备好的 PNG 路径（.png 保持、.tja 换 .png、其他扩展名跳过）。
  覆盖到本地曲库里 3 个带 PREIMAGE 的谱面（其中 `秘境のマーメイド` 的 PNG 可正常显示；`cover.jpg`/`Melodiniq.jpg` 文件本身缺失或为 JPEG，Vita 端仅支持 PNG，暂不显示）。
- **谱面分支标记**：`tja.cpp` 在 `#BRANCHSTART` 处给当前 CourseChart 记录 `has_branch`，经 `songlib` 暴露为
  `OtpvCourseInfo.has_branch`；按 `SongBoard.prefab` 的 `Plate/Branch`（锚点左上、anchoredPosition -69,-23、40×40）
  在轮盘难度牌上绘制 `song_select/yellow_box/branch_indicator.png`；按 `CourseSelect.Enso` 的 Branch 槽
  (725,707) 在难度卡上绘制 `branch_indicator_diff.png`。
- 本轮未采用任何截图比对结论，只依据 `OurTaikoPlay` 源码与 Unity prefab/scene 数据。
- 验证：`port/tools/preview.ps1` 构建并出图成功（AUTO 131 良/0 可/0 不可/73 连打/1004210 分，`Result -> wheel OK`）；
  `cmake --build C:/Temp/otpv-vita` 通过。VPK：49,236,609 B，SHA-256 `20D5BFAE4DAC43D7F570778C71D91A52154AC74CE188BF3BA683DBEE20F3A477`。
- 仍未覆盖：JPEG PREIMAGE 的 Vita 解码、分支路线的实际播放（parser 仍只保留 Master/Normal 路线）、搜索/文件夹/2P 等前述余项。
---

## 追加修复（2026-12-22 04:16，谱面 OFFSET / 音频提前量按源码对齐）

依据：`ref/TJAParser/Runtime/TjaParser.cs:10`（"TJA time is measured relative to the audio start. Positive OFFSET starts the chart earlier."、`Now = RawMs - offsetMs`）、`ScrollClockTimeline`（`now + offsetMs`）、`ref/OuRustTaiko/src/player.rs`（`LEAD_IN = 2.0` 秒）。

- `game.c:start_song`：内部/宿主时钟从 `LEAD_IN_MS + chart.offset_ms` 起步（之前只用了 `LEAD_IN_MS`，非音频时钟下 OFFSET 会被忽略）；
  `OTPV_ACT_START_SONG` 只把 `chart.offset_ms` 交给音频层（不再把 LEAD_IN 混进 offset）。
- `audio_vita.c`：音频层自己保留 `SONG_LEAD_MS = 2200` 的预备拍：
  - 加载 OGG 后前 2200 ms 不解码、不出 BGM，`audio_song_time_ms()` 按墙钟返回 `-2200 + elapsed + offset`；
  - 2200 ms 后音频开始播放，时钟切到 `samples*1000/48000 + offset`，与前一阶段在 `offset` 处连续；
  - 没有 OGG 的内置曲同样走 2200 ms 时钟再进入 samples 计时。
- 结果：谱面上的 `RawMs` 时间与 `OFFSET` 的关系等价于 TJAParser 的 `Time = RawMs - offsetMs`（正值把谱面整体提前），BGM 在谱面时间 0 处开始，不会再把整首歌固定拖后 2.2 秒。
- 验证：`preview.ps1` 对内置曲与 `ux0` 本地曲库均可构建出图并跑完 AUTO（Result -> wheel OK）；`cmake --build C:/Temp/otpv-vita` 通过。
  VPK：49236793 B，SHA-256 `29C7A72D21C2972A44613022021D1A7AC6602832961D5791750FBD556FAC39E2`。
---

## 追加修复（2026-12-22 04:32，音频预备拍改为采样时钟 + 难度界面按钮/选项面板）

### 音频偏移
- `audio_vita.c` 去掉墙钟预备拍，完全按 `OurTaikoPlay player.rs::LEAD_IN` / `AudioBus.PlayAfter` 的做法：
  预备拍与歌曲共用同一个输出采样流；`g_song_samples` 从加载起就按 48 kHz 走，前 2200 ms 只写静音、不混 OGG，
  到 2200 ms 才开始混 BGM；`audio_song_time_ms = samples*1000/48000 - 2200 + chart.offset`。
- 之前 04:16 构建虽已含修复，但 Vita3K 的 `ux0/app/OTPV00002` 里仍是 03:49 的旧 eboot；本次已把新 VPK 解包覆盖到该目录，
  需要重启 Vita3K 才会加载新 `eboot.bin`。

### 难度选择界面（按 SongSelectManager / DifficultyCursor / OptionMenu）
- 光标模型加入 Back(-2)、Modifier(-1) 和 0..3 课程列；Oni/Ura 共用第 4 列。
- 左/右：从课程卡向左依次到 Modifier、Back；Back 停留；Modifier 向右到第一张卡。在 Oni/Ura 列连按右 10 次翻转里魔王（DifficultyCursor.Right）。
- ○：Back 返回轮盘；Modifier 打开演奏选项；课程卡开始演奏。× 仍可直接返回。
- Back/Option 按钮的选中状态按 `SongSelectScene.buttonGlow` 绘制；1P 气球在 Back/Option/卡片间跟随光标。
- 演奏选项面板（`song_select/modifier/top.png` 等原版素材）7 行：自動演奏 / 速度 / ドロン / あべこべ / ランダム / 演奏スキップ / 音色；
  ↑↓ 选行、←→ 改值、○ 下一行（最后一行关闭）、× 关闭。速度沿用 `PlayOptions.StepSpeed`；
  Auto、Speed、Display、Inverse、Random、Mute 已接入演奏逻辑（Skip 灰显）。
- 前置触摸：`main_vita.c` 读取屏幕触摸，`game_touch()` 命中 Back/Option/Ura 按钮或课程卡：第一次选中，再点一次确认。
- 验证：`preview.ps1` 通过（AUTO 131 良 / 1004210 分，Result -> wheel OK）；临时宿主测试 4 次左移后 `diff_focus=-1`、○ 后 `option_open=1`；
  `cmake --build C:/Temp/otpv-vita` 通过。VPK：49239004 B，SHA-256 `6FDE4F81E558325A8398DE6D63B1144DE3090B46BEA4DD556B6B21FC40A8B7DC`。
---

## 追加修复（2026-12-22 04:41，演奏选项面板按 PlayOptions.prefab 复位 + TJA SCROLL 系统补全）

### 演奏选项面板位置（依据 `Generated/PlayOptions.prefab`）
- 之前误放在屏幕中央（x=750）；prefab 实际是 `PlayOptions/Board` 位于 (0,-532)、Top 位于 (215,-269) 420x538，
  静止时设计坐标 **x=5..425、y=532..1070**，即屏幕左侧。
- 行 y 依次为 Board 下 -114/-175/-236/-297/-358/-419/-480（间距 61），行底板 368x56 位于 x=31，
  Icon 40x40 位于 x=185，名称左对齐于 x=44、字号 26，Box 184x40 位于 x=300，左右箭头 x=230/370、32x32。
- 标题「演奏オプション」字号 32、位于 (215,49)；1P 图标 (64,49) 64x64；标签改为源文件默认：
  オート / はやさ / ドロン / あべこべ / ランダム / 演奏スキップ / 音色，值 する/しない、速度、太鼓/無音 等。
- 速度图标按 `PlayOptions.SpeedBadge` 对应 `modifier/mod_speed_*.png`；Auto/ドロン/あべこべ/ランダム按选项显示原版 badge。
- 选项面板打开时全屏加暗色 scrim；行高亮使用 `mod_bg_highlight.png`，行底使用 `mod_bg.png`。

### TJA 读取系统（对照 TJAParser / NoteScroll / ScrollClockTimeline / JudgeShift）
- `tja.hpp/.cpp` 的 Note/BarLine 增加：复数的 `SCROLL X+Yi`（`scroll_y`）、`scroll_mode`（NM/BM/HB）、
  16 分音符拍钟 `scroll_clock16`、长音符尾钟 `end_scroll_clock16`、`#SUDDEN show move`。
- 命令解析：`#NMSCROLL/#BMSCROLL/#HBSCROLL` 现在真正切换模式（之前直接忽略）；`#SCROLL` 支持复数/纯虚数、
  `#SUDDEN`、`#JPOSSCROLL seconds complex [direction]`（direction 0 取反）；`#DELAY` 的拍钟改为
  `v*BPM/60` 拍（之前固定 `v*4`，BPM≠240 时滚动时钟错误）。
- `songlib` 把这些字段和 `judge_moves[]` 传入 `OtpvLoadedChart/OtpvNote/OtpvBar`。
- 演奏渲染改按 `NoteScroll.cs`：
  - NM：`scrollX * (t-note时间) * BPM / 240000 * 1440`；
  - BM/HB：`(note.clock16 - clock16(now))/16 * 1440`，BM 强制 X=1、Y=0；
  - 长音符尾使用 `end_clock16`；杆线同样走 NOTE 位置计算；
  - `#SUDDEN` 实现出现时间与静止等待（show/move）；
  - `#JPOSSCROLL` 按 `JudgeShift.Link/At` 计算并应用 1.5 缩放后的判定点位移，音符/杆线/判定圈/命中特效一起移动。
- 仍保留原有节拍/偏移语义；AUTO 与预览验证通过。

### 验证
- host `preview.ps1` 内置曲：AUTO 131 良 / 1004210 分；真实本地曲库 172 首：AUTO 700 良 / 1001200 分；均 `Result -> wheel OK`。
- 合成 TJA 单元测试：#SCROLL 复数、BM/HB/NM 切换、BPM 变化、JPOSSCROLL、SUDDEN 字段与拍钟输出符合预期。
- `cmake --build C:/Temp/otpv-vita` 通过；VPK 已解包覆盖到 Vita3K `ux0/app/OTPV00002`。
  VPK：49243791 B，SHA-256 `FFCF35F0D73EC64EAD438AAA457A21A5734037954FD29EF9E3920D9FB7C62B04`。
---

## 追加修复（2026-12-22 04:52，暂停抽屉 + 图层顺序 + GOGO 火花/玉火）

- 暂停界面按 `PauseMenuView.cs` 重做：
  - 左侧 498 宽深色抽屉（x=-498 滑入，0.18s），盖住 HUD 列；
  - 仅上下遮暗、保留 y=240..588 的演奏/音符带；
  - 标题「ポーズ」+ 曲名，分组「演奏」，四行 つづける / はじめから / 練習モードにする / 曲えらびにもどる（102 高、间距 12）；
  - 行颜色按 SettingsOverlayView：Ink F4F7FB、Muted 9FB0CC、Section 8496B6、选中 RowFocus。
  - 模式切换目前只实现开关与重开（练习模式内部的 measure/speed/route 设置尚未接入）。
- 图层顺序按 `player.rs` 的 draws 顺序修正：
  - GOGO fire 现在先于 fireworks 绘制（原来反了）；
  - 判定图（judge_good/ok/bad）移到 combo 之后，并使用 #JPOSSCROLL 后的判定点位置；
  - 仍保持 lane 底图 → GOGO lane effect → 判定圈 → fire → 烟花 → 命中 flash → 杆线 → 音符 → moji → hit ring → HUD。
- GOGO/魂槽火花：
  - 满魂时按 `gauge_draws` 补上 `game/gauge/tamashii_fire/0..7.png`（x=1877、top(73)、side=0.75×宽、50ms/帧）；
  - GOGO fire 仍使用 4×2 的 440x440 单元、0.03334s/帧、3.474→1.351 缩放（与 player.rs:1189 一致）。
- TJA SCROLL 系统见上一节（NM/BM/HB、复数 SCROLL、时钟、JPOSSCROLL、SUDDEN、DELAY 拍钟）。
- 验证：preview.ps1 通过（AUTO 131 良 / 1004210 分）；暂停抽屉截图 `docs/pc25/pause.png`；`cmake --build` 通过并部署到 Vita3K。
  VPK：49245241 B，SHA-256 `17D4F03A3E0D249CA92F23D99E35D5FEB8922A9D93291801680C095D48536153`。注意此时 VPK 是本条修改前的构建，需再次构建部署（见命令行后续）。

- 最终重建（同上，含判定图顺序修正）：VPK 49245167 B，SHA-256 `922FA0A26998AB3761B513DEF56BA18D101A76699F4123440F7C693EBCFCF18A`；已再次部署到 Vita3K。
---

## 追加修复（2026-12-22 04:59，空小节被跳过导致整首谱面错位；界面中文化）

### 关键 TJA 修复
- `tja.cpp::note_line`：`,` 一定结束一个小节；空段 `,` 是**空小节**，仍必须推进时间与拍钟。
  之前 `if (m.empty()) continue` 会跳过所有空小节，导致大量谱面（如 `osumoisKusofumen for BELLE` 开头 52 个空小节）
  的音符时间整体提前数十秒；这是“谱面播放严重错误”的根因之一。修复后该曲首音从 3.2 s 变为正确的 92.4 s。
- 由此空小节的 BarLine 与拍钟也全部补齐，HB/BM scroll 与 JPOSSCROLL 的时间基准恢复正确。
- 本地曲库 172 首 AUTO 预览：700 良 / 0 可 / 0 不可 / 104 连打 / 1004400 分，`Result -> wheel OK`。

### UI 中文化
- 演奏选项：演奏选项 / 自动 / 速度 / 隐身 / 反转 / 随机 / 跳过演奏 / 音色，开/关、随性/乱来、太鼓/静音。
- 暂停抽屉：暂停 / 继续 / 重新开始 / 切换到练习模式（或切换到普通演奏）/ 返回选曲 / 选择·确定·返回。
- 入口：演奏游戏 / 自动演奏 / 自由选择喜欢的歌曲 / 和难度来游玩！
- HUD 文字标签：连击 / 通关。
- 图片类日文贴图（判定“良可不可”、combo_ja 等）继续使用原版素材，因为皮肤没有中文版贴图。

### 其他
- 暂停抽屉、GOGO fire/烟花顺序、满魂 tamashii_fire、判定图位置等见上一条。
- 仍待完成：`#BRANCHSTART` 动态路线、`#LANE_ALPHA`、练习模式内部设置。

VPK：49245123 B，SHA-256 `7B0AA6831A245DDAD26C85E2246CC23A5F4CA395259D1F906EC792DB2068C1B1`；已部署到 Vita3K，需重启模拟器。

- 追加：	ja.cpp 的 A/B/G 音符字符（大音符带伙伴、Kadon）已解析；C（Mine）与 F（AdLib）仍忽略。最终 VPK 49245160 B，SHA-256 `1AD5E9489B4D5144DECAD1B80B982784D7AA361F594E5748ED22FB4F778B08A0`，已部署。
---

## 追加修复（2026-12-22 05:2x，TJA 改为跨行 token 流：修复 幽霊楽団 PG-mix）

- 对照 `TJAParser/TjaParser.cs`：小节只由逗号结束，换行不是小节边界；一个 TJA 小节可以跨越多行，
  行与行之间可以夹 #BPMCHANGE / #SCROLL 等命令。之前每行当作一个小节，导致 幽霊楽団 PG-mix 的
  `#MEASURE 900/192` 多行小节被错误拆成 211 个巨大 BPM 小节，谱面时长 1694 s、音乐与音符严重错位。
- `tja.cpp` 重构为 token 流：
  - Parser 新增 `pending[]` / `pending_notes`；
  - body 行按字符切 token（含 `[n]` 内联气球数），命令行进入 pending；
  - 只有 `,` 触发 `flush_measure()`；measure 内按 TJA 源码逐个 slot 推进
    （每个 slot 使用当前 BPM/MEASURE，所以小节中间的 BPMCHANGE 会影响剩余时间）；
  - `#START/#END/#BRANCHSTART` 前 flush；文件末尾 `end_pending()`；
  - 空小节 `,` 依然推进一个完整小节；
  - 分支路线重放改用同一套 token 流程。
- 验证 `幽霊楽団 PG-mix`（本地曲库 index 23，Oni Lv8）：
  - 修复前：notes=541, bars=211, duration=1694 s（错误）
  - 修复后：notes=541, bars=56, duration=95.6 s；OGG 时长 99.3 s
  - 宿主 AUTO 全曲：541 音符/540 良/0 可/0 不/1001800 分，98.7 s 到达 Result，clear=1
- 其他真实曲库回归：`AFTER PANDORA` duration 136.1 s（此前 144.6 s）；`osumoisKusofumen for BELLE`
  duration 144.3 s（此前 3635 s）。说明跨行小节修复对普通曲库也生效。
- 最终 VPK：49246980 B，SHA-256 `EBA73A3F8928A11CB5F722F94A97B85CCCF15021DBBA6AC2A3469BAB168AEC73`；已部署到 Vita3K。
---

## 追加修复（2026-12-22 05:2x，GOGO 烟花不再预播放 + AUTO 不记成绩 + 小动画/原版音效）

- **GOGO 烟花卡在第一帧**：`gogo_timer` 在 `start_song` 初始化为 -1（此前是 0，未开始 GOGO 也进入 0..0.5s 绘制条件，
  永远显示 explosion_0）。第一个 GOGOSTART 时置 0；GOGO 结束后计时继续，让烟花自然播完。
- **AUTO 不再写入成绩**：`finish_song` 中 `OTPV_ACT_SAVE_SCORE` 仅在 `!auto_play` 时发出；AUTO 既可查看也不改最高分。
- **补齐小动画**：
  - Entry：`street_lit` 前 19 帧闪光、两盏灯笼 glow 呼吸、四个 twinkle 脉冲/缩放（按 Entry.unity 的场景坐标）。
  - 选曲轮盘：展开板的 glow 按 6 秒周期呼吸（source glowClip 的简化）。
  - 音符：按 `PlaySession.face_at` 的 combo 档位和节拍奇偶切换 Rest/Open/Angry/Closed 表情
    （使用 notes_atlas 的 Alternate/Angry 精灵）。
  - combo/score 数字：按 `TextStretch.anim` 在变化时纵向拉伸回落。
- **使用原版音效**（从 `Sounds/` 加载，覆盖原先的合成音）：
  - don.ogg / ka.ogg 用于咚、咔、大咚、大咔
  - 菜单移动=ka.ogg，确认=don.ogg（PauseMenuView 的规则）
  - balloon_pop.ogg
  - entry/select_mode.ogg（入口模式切换）
  - song_select/ura_switch.ogg、cancel.ogg、voice_start_song_1p.ogg
  - combo/50_1p.ogg、100..1000_1p.ogg（50 连与整百连击）
- 验证：preview.ps1 通过；`幽霊楽団 PG-mix` AUTO 全曲仍 541 音符/540 良/0 可/0 不/1001800 分，98.7s 到 Result，clear=1。
- VPK：49249152 B，SHA-256 `A0F175A6621DE24AADEA7542052E9EA32451DCECBDF4F008183F810910EF670F`；已部署到 Vita3K。
