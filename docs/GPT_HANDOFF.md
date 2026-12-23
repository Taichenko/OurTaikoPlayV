# 给 GPT 的移植任务说明（全新移植口径）

```text
我需要你把 OurTaikoPlay（Unity 项目）移植到 PS Vita 1000。
工作区：D:\OurTaikoPlayV。这是一个新启动的移植任务，请按“从零建立可验证移植”的方式推进。

【总目标】
用 C/C++ 在 PS Vita 上实现 OurTaikoPlay 的完整可玩流程：Entry → 选曲 → 难度选择 → 演奏 → Result。
画面以 OurTaikoPlay（PC 原版）为唯一基准，使用 OurTaikoPlay 的原版素材、原版字体、原版场景布局；
目标是 960×544 原生分辨率下尽量还原 PC 画面，并保持 60fps 与受控内存。

【必须还原的 OurTaikoPlay 界面】
1. 演奏画面
   - 设计坐标 1920×1080，映射到 960×544：x*0.5、y*0.5+2。
   - 参照 ref/OuRustTaiko/src/player.rs 的 OurTaikoPlay 几何：
     lane x=498..1920、y=276、高 264；judge (618,386)；音符 192px；gauge 从 x=738 起 50 格×21px。
   - 舞台背景用 OurTaikoPlay 的 Resources/Stage/*.otanim：
     header/scene/dancers/footer 的 clip（格式见 ref/OuRustTaiko/src/backdrop.rs）。
   - 音符图集 game/notes/notes_atlas.png（按 .meta 的 Sprite rect）、gauge/、lane/、combo/、
     hit_effect/、drumroll_counter/、gogo_time/、balloon/ 等全部来自原版皮肤 OTPlayNijiiroSkin。
2. 选曲（歌曲轮盘）与难度选择
   - 以 ref/OurTaikoPlay/Assets/Scenes/CourseSelect/CourseSelect.Enso.unity 与
     Generated/SongBoard.prefab 为准；坐标可对照参考工程
     \\192.168.1.36\Share\OurTaikoV\OurTaikoPlayV\docs\select-layout-spec.md：
     轮盘中心 (960,540)，行距 135，选中展开 +120，板 960×164；
     难度牌 184×96 在 x=-273/-91/91/273、y=+75；
     课程卡 200×360 在 x=745/960/1175/1390、y=583，光标 248×408；
     标题 y=178、副标题 y=242；jacket 中心 (1740,430) 288×288；
     best-score 窗口 (24,585) 310×300；score table (26,317) 318×186。
   - 用 OurTaikoPlay 皮肤的选曲素材；工作区 port/app/assets/select_nijiiro/ 有一份从
     OTPlayNijiiroSkin 打包好的选曲图集，可直接作为起点。
3. Entry 与 Result
   - 按 OurTaikoPlay 的 Entry.unity / Result.Enso.unity 场景的 RectTransform 布局。
   - Result 的主要坐标：Board (40,180) 903×847；score 数字 8 位 64×82、y=322、个位 x=392、步进 46；
     judge 标签来自 max_combo_ja.png，数值用 judge_num.png（36×48，个位 x=842、步进 31、5 行）；
     crown (308,425) 168×168；message (410,626) 520×340。
4. 字体
   - OurTaikoPlay 自带字体：UI 用 ResourceHanRoundedCN-Heavy.ttf，标题用 大江户勘亭流.otf
     （工作区已转成 TTF：C:/Temp/otpv-assets/fonts/{ui,title}.ttf）。
   - 不要用 5×7 点阵或系统 PVF 当主字体；如果时间允许，改用 OurTaikoPlay 的
     UiFonts/*SDF.asset（TMP 字形图集）和 UiFontSet 的逐字符字体选择规则。

【环境】
- VITASDK：C:\Users\m1610\vitasdk（GCC 15.2，VitaSDK 2026.08）；
- CMake：C:\Users\m1610\Tools\cmake\bin；Ninja；Windows 原生，无 WSL。
- 构建输出放 C:\Temp，D 盘空间紧张（当前约 0.2 GB 空闲）。
- 素材 staging：C:\Temp\otpv-assets（skin/stage/fonts），由
  port/tools/optimize_assets.py 生成。该脚本会把“整张绘制”的原图按 0.5 预缩放，
  因为 Vita 屏幕正好是设计稿的 0.5。不要把 1920/2880 的大图直接塞进显存。
- 现有源码：port/app/src（main_vita.c、gfx_vita2d.c、game.c、songlib.cpp、stage.c、otanim.c 等）。
- 现有 VPK 构建目录：C:\Temp\otpv-vita；产物 dist/OurTaikoPlayV.vpk。
- 宿主预览：C:\Temp\otpv-host 里有编译产物和 preview.exe；用 gcc/g++（Strawberry）重编对象后运行：
  preview.exe <out> C:/Temp/otpv-assets/skin C:/Temp/otpv-assets/fonts C:/Temp/otpv-assets/stage
  （可选第 5 参数：曲库路径）。输出 entry/select/select_diff/play/result PNG。

【参考资料（只读）】
- D:\OurTaikoPlayV\ref\OurTaikoPlay：OurTaikoPlay 源码、Assets/Scenes、Fonts、Resources。
- D:\OurTaikoPlayV\ref\OuRustTaiko\src\player.rs、effects.rs、backdrop.rs：
  OurTaikoPlay 演奏/特效/舞台的原版实现（最权威的视觉与行为参考）。
- \\192.168.1.36\Share\OurTaikoV\OurTaikoPlayV：参考移植工程（docs 有选中/结果场景提取数据、
  assets/select_nijiiro 是选曲图集）。
- \\192.168.1.36\Share\tjapvita：只作为曲库和平台/音频参考；它的选曲/难度是 OpenTaiko 布局，
  不是 OurTaikoPlay 布局，不要照搬。
- 曲库：\\192.168.1.36\Share\tjapvita\songs（168 个 TJA、1.3 GB）；
  Vita3K 已复制到 ux0:data/ourtaiko/songs，真机请放到 ux0:data/ourtaiko/songs。

【工作区现状（请先审计）】
- 工作区已有中间产物；请把符合 OurTaikoPlay 的部分当作起点，不符合的替换。
- 演奏/Result/Entry 已有 OurTaikoPlay 方向的实现；选曲/难度当前可能还留有 tjapvita 三页
  （流派→歌单→难度）的旧实现，必须改成 OurTaikoPlay 的两阶段（歌曲轮盘→难度卡），
  且运行时不能再依赖 tj_select 素材。
- 字体、舞台 .otanim 解析、曲库递归扫描（最多 200 首）、游戏内性能日志 OTPV_PERF 已存在。
- 进度记录在 docs/SKIN_RECREATION.md，截图在 docs/screens。

【开发与验收要求】
- 每个阶段先做宿主预览出图，看图对比，再编 VPK：
  cmake -S port/app -B C:/Temp/otpv-vita -G Ninja -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_TOOLCHAIN_FILE="$env:VITASDK/share/vita.toolchain.cmake"
    -DOTPV_SKIN_DIR=C:/Temp/otpv-assets/skin -DOTPV_STAGE_DIR=C:/Temp/otpv-assets/stage
    -DOTPV_FONT_DIR=C:/Temp/otpv-assets/fonts
    -DOTPV_SOUND_DIR=C:/Temp/OTPlayNijiiroSkin/Sounds
  cmake --build C:/Temp/otpv-vita
- 改完源码要报告：改了哪些文件、哪里编译/链接失败、宿主预览截图路径、VPK 路径。
- 不要用几何图形/合成图代替原版素材；缺图就直接说明缺哪张素材，不要糊弄。
- 优化原则：整张纹理半分辨率（optimize_assets.py 做）；skin 纹理缓存 LRU 上限 64 MiB；
  .otanim 只解析需要的 clip；切屏释放；目标 60fps。
- 改含中文/日文的 C 文件时，不要用 PowerShell 的 Get-Content/Set-Content（会把无 BOM UTF-8
  按 ANSI 解析造成乱码）；用 Python 以 UTF-8 读写。game.c 目前是无 BOM UTF-8。
- 不要 git commit/push，除非我明确要求。

【第一步请做】
1. 阅读本说明和 docs/SKIN_RECREATION.md，编译一次宿主预览与 VPK，确认当前基线能构建。
2. 对照 OurTaikoPlay 原版，把当前最不像的界面列成差距清单（按影响排序）。
3. 先把选曲/难度改为 OurTaikoPlay 两阶段布局，再逐项补演奏/Entry/Result 的细节与动画。
4. 每完成一项就出预览图和截图，自检后再继续下一项。
```
