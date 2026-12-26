# PR #30 真机问题修复与后续功能任务书（2026-12-26）

## 0. 背景与顺序

- 被测包：PR #30 `test/fourth-batch` head **`0d8a44e`** 的 **Linux 构建**（上游参考 `502a34d`、皮肤 `4d67377`）：
  VPK **76,924,434 字节**，SHA-256 `996bc638b338259740b1d7719f753f8419a449224e87def16d62af2a5a8fb8ab`，
  `eboot.bin` SHA-256 `c51e6abf5dd97c99da39877080830f463c66acecb719503deaeb51d14c201a81`。
- 真机日志：`ux0:data/ourtaiko/log.txt` 已存为 [`reports/pr30-vita-log-20261226.txt`](reports/pr30-vita-log-20261226.txt)
  （857 行、0.419–1287.647 s，clocks 333/222/111/111）。5 次演奏共 41,819 帧、全部 `0 late`；贴图峰值 101,475/113,664 KB，
  `refused 0 lost 0`；无崩溃/网络错误；音频 `starved 0 late 0`，响度归一化生效。
- 用户验收结论：**幽灵对战、联机隐藏代码存在下的日常游玩等其余表现良好**。本次需要修/改的是下面七个问题（含用户新定的固定音量要求）；
  **先把 P0 七项做完并出包真机复测通过，再开始下一阶段的大功能**，不要同时混入联机/世界等大改动导致回归难定位。
- 上游仍以 `OurTaiko/OurTaikoPlay` main **`502a34d55d5075c534fb2e3740350a1e892c100e`**（nightly 1.0.5-962）为准；
  规则同 [`UPSTREAM_LATEST_PLAN.md`](UPSTREAM_LATEST_PLAN.md)：源码/prefab/动画/素材为准并写 `文件:行号`，不自绘近似素材、
  不做假入口；计分基线不变（TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库
  `score=1000230 good=77 max_combo=77`）；每轮更新 `docs/pc28/README.md`、`docs/TODO_CURRENT.md`，给 VPK 真实大小/SHA 与真机日志。
  PR #30 仍是 DRAFT；修复提交放在它之上（新分支/新 PR，以 `test/fourth-batch` 或合并后的 main 为基），真机复测通过前不要合并。

---

> 进度（2026-12-26）：七项已做完一轮并出包，**真机还没有复测**，第 1 项里 common_4 的闪烁原因没有找到。见 [`pc28/README.md`](pc28/README.md) 第六十四轮和 [`reports/p0-steps.md`](reports/p0-steps.md)。

## 1. P0：先完成这七项修复/调整

### 1.1 演奏界面：背景贴图闪烁

**用户现象**：演奏时背景贴图有闪烁（其他方面表现良好，未报掉帧；本次日志 5 次演奏全部 0 late，`refused 0 lost 0`，
所以更像是绘制/资源生命周期问题，不是贴图分配被拒）。

**日志可用的线索**（`reports/pr30-vita-log-20261226.txt`，`stage: backdrop` 行）：

```text
81.270  stage: backdrop: common_4 - - - - - common_1 -
241.429 stage: backdrop: common_4 - - - - - common_2 -
596.116 stage: backdrop: common_3 - - - - - common_0 -
719.556 stage: backdrop: common_3 - - - - - common_1 -
1091.324 stage: backdrop TOHO: toho toho toho toho - toho toho -
```

前四次是幽灵对战（两条轨），最后是单人 TOHO。幽灵背景只有 header 与一个部位，其余为 `-`。

**排查要求**

- 先在真机复现：记录哪首曲、单人还是幽灵对战、哪套背景（上面五行哪一行）、哪一部分在闪、是整块闪/半透明闪/交替两帧，
  还是只在换段（GOGO、过线、clear、满槽观众、曲终）出现；用录屏或逐帧截图定位确切时段。与本次日志的 `screen 2` 时段对照。
- 对照上游 `Assets/OurTaiko/Runtime/Play/StageView.cs`、`StageBandView.cs`、`StageRendaView.cs`、`StageDraw.cs`、`StageCatalog.cs`
  与 `.otanim` 动画规则；检查移植版 `port/app/src/stage.c`、`otanim.c`、`gfx_vita2d.c`、`game.c` 中：
  - 各部位（header / scene / clear / dancers / footer / crowd / renda / chibi）的绘制顺序、混合模式、alpha/淡入淡出、子帧插值；
  - 纹理/缓冲区生命周期：何时上传、覆盖、释放、复用，是否一帧用旧纹理一帧用新纹理；多块纹理池（本次 2 块）或纹理解压、幕布/换场是否让背景两帧交替；
  - 只对幽灵/双轨模式下背景图块被单独裁剪或缩放的分支（前四次背景与第 5 次不同，需要确认是否所有模式都闪）。
- 修复以上游行为为准；若上游本来没有该闪烁（正常不应有），找出移植版差异，不靠调暗/隐藏背景绕过。

**验收**：同一首歌（单人 + 幽灵对战）、同一背景在真机连续录制 ≥ 30 s 或整曲，无可见闪烁；改前/改后对照；
日志无新增 `held up`/`a long frame`/`refused`/`lost`，演奏仍 0 late；相关单测/主机截图。

### 1.2 演奏完成后的动画演出：贴图缺失（图 1）

![演奏完成动画贴图缺失（幽灵对战，フルコンボ!!）](reports/pr30-issues/ending-missing-textures.png)

**用户现象**：演奏完成后的动画演出有贴图缺失。截图为双轨幽灵对战：曲目「酒鬼☆RaiRai!!!」，上排玩家 1 Taichenko
992750 分 / 662 连击 / 良 639・可 23・不可 0・连打数 170，下排玩家 2（M272）960150 分；中央 `フルコンボ!!` 演出时
下半部可见异常的大块半透明白灰覆盖、部分演出贴图不完整（以原图为准；左上角 FPS60 是第三方浮层，不是游戏问题）。

**定位参考**：从画面与本次日志看，很可能对应第 4 次演奏（幽灵对战，screen 2 约 721–861 s、140 s 曲长，随后 861.154 s 进结算；
`measured 2225c000…` 132 s 音乐）。日志此时贴图峰值约 10 MB 级、未触顶（全程峰值 101,475/113,664 KB，`refused 0 lost 0`），
所以优先查**素材是否打进 VPK / 图集索引 / 透明度与混合 / 双轨幽灵演出的绘制路径**，而不是简单归因于内存不足。

**排查要求**

- 对照上游 `Runtime/Play/EndingView.cs`、`Runtime/Scenes/ResultScene*`、`Runtime/Play/Stage*` 和上游 prefab / 动画曲线 /
  默认皮肤里完成演出用到的全部图块、着色、透明度与时间轴；逐一列出上游该曲该时刻应出现的图块（含 `フルコンボ!!`、扇子/舞者、
  背景、上下两轨的遮罩/评级/演出层），与真机截图逐块比对。
- 检查移植版：`port/app/src/game.c` 的 ending/完成演出绘制、`port/tools/ending_bake.py` 等烘焙脚本的帧表/裁剪、
  `port/tools/optimize_assets.py` 的打包清单（`game/ending/*`、`game/rank_result_anim/*`、`result/*` 等），以及 PR #30 新增的
  双轨/幽灵模式是否复用了正确的图集与图层；是否有些图块被半透明覆盖层错误盖住、UV 取错、用了缺失图块的占位/未初始化纹理。
- 修复后同样检查单人模式与幽灵对战两种结算/完成演出，避免只修一条路径。

**验收**：真机录屏 + 关键帧截图（进入完成演出到结算前）完整无缺图、无异常大白罩/黑块，与上游参考帧并排；
改前/改后对照写入 `docs/pc28/README.md`；贴图仍不超上限、`refused` 0；不掉帧、不破坏计分与结果。

### 1.3 结算界面：贴图问题（图 2）

![结算判定详情页贴图问题](reports/pr30-issues/result-detail-texture-issue.png)

**用户现象**：结算界面有贴图问题。截图为幽灵对战后玩家 1 的「判定详情」页：992750 分、良 639・可 23・不可 0・连打数 170、
最大连击 662、评级「雅」+皇冠、名牌 Taichenko、左下角色与气泡「做得好啦！」，右侧平均偏差 −0.1 ms、标准差 16.8 ms、
平均绝对偏差 12.1 ms、有效击打 660 / 漏打 2 / 早 318 / 晚 341 / 零偏差 1。请直接对照原图与上游结算 prefab 找出具体错误的图块
（底图、面板、标题条、按钮、评级/名牌/角色图等；用户未逐项指明），不要只修文字或跳过判定详情页。

> 更正（第六十四轮）：右侧那块「判定详情」不是玩家 1 的，是**录像那一方**的。有效击打 660 加漏打 2 是 662，录像的成绩 599 / 57 / 6 合计也是 662；玩家 1 是 639 / 23 / 0，没有漏打。

**排查要求**

- 上游依据：`Runtime/Scenes/ResultScene.cs`、`ResultView.cs`、`ResultBoard.cs`、`ResultBoardView.cs`、`ResultAnalysisView.cs`、
  `ResultBackground.cs`、`ResultScene.Rating.cs`（以及 Remote/Multi 各自的行，如果共享绘制），默认皮肤 `Graphics/result/*`、
  `Graphics/rating/*`（PR #30 新建素材固定 `4d67377` `feat(skin): replace chart rating faces`：`good.png`/`bad.png`/`skip.png` 等，
  `port/tools/optimize_assets.py` 里 `RATING_FACE = 204` 按 512→204 重采样）、`Graphics/multi/*`、`Graphics/ghost/*`。
- 重点核查：PR #30 新接入的 rating 图（大小/比例与图集槽位）、`result/score/overlay/1.png`、`footer_2p/*` 等新打包素材；
  幽灵对战结算是否误用了双人/远程专用图块或 UV/索引；纹理绑定、混合、裁切、层级；第一页与第二页、普通/幽灵对战/单人各看一遍。
- 修复必须是上游素材正确显示，不得以自绘图替代或用遮罩掩盖。

**验收**：真机（或主机 + 真机最终确认）结算第一页与判定详情页各截图，与上游同状态参考并排无缺图、错位、错色、残影；
幽灵对战与单人、三语都不回归；文档记录具体根因（文件:行号）与改前/改后。

### 1.4 小咚在漏掉音符后的反应不对

**用户现象**：漏掉音符（Miss）后小咚立刻回到普通状态；按上游不应立刻回普通，应保持 Miss/受挫反应一段规定时间后，
才在没有更高优先级动作时回普通状态。当前移植版表现为一下就恢复。

**排查要求**

- 上游依据（`502a34d`）：`Assets/OurTaiko/Runtime/Chara/Chara3D.cs`、`DonLaneDriver.cs`，以及相关的 `DonView.cs`、`DonStage.cs`、
  `DonModels.cs`、动作/表情数据（`animations.glb`）和任何 `Miss` 相关规则；先列出上游「Miss 触发哪个动作/脸、持续多久、
  可否被连击/GOGO/过线/大音符/气球/第二局等打断、连续 Miss 如何刷新、何时回到 idle」的精确规则与出处。
- 检查移植版 `port/app/src/don3d.c`、`don_poses.c`、`game.c` 中判定事件如何送入咚酱状态机：是否一帧就被 idle/普通循环覆盖；
  动作时长是否按烘焙后的 60 fps 帧数/秒数算对；幽灵对战两条轨各自的咚酱是否都受影响；是否与 GOGO 开始/结束或「空拍 idle」逻辑冲突。
- 修复照上游状态机与时长；只动咚酱表现，不改判定、计分、节奏时钟。

**验收**：真机录屏/逐帧截图（或可核对的帧时间日志）显示：单次 Miss → 进入并保持 Miss 反应到上游时长 → 回普通；
连续 Miss 每次重新触发；期间打中、GOGO、过线等优先级行为符合上游；GOGO 开头此前已优化的表现不回归。
给出改前/改后对照与上游出处。

### 1.5 贡献者页面与原始仓库不符

**用户现象**：游戏内标题页/贡献者页面（Presented 的 contributors 名单）与原始仓库 `OurTaiko/OurTaikoPlay` 的贡献者对不上。

**已核对到的事实（供定位，不要当成最终结论）**

- 移植版当前名单来自上游 `Assets/OurTaiko/Branding/Contributors.json`：`port/tools/title_bake.py` 读它，
  生成 `port/app/src/title_people.h` 与 `build/assets/skin/title/people.png`（`title/people.png`），`port/app/src/title.c` /
  `title.h` 在 Presented 标题页显示头像与名字，并列有开源协议页（PR #30 的 `title_people.h` 只有 4 人）。
- PR #30 源码里的 `title_people.h` 是 4 人：`Barry`（sparkbarry）、`Ichika`（sigaer）、`hxndxn`、`HenXingXingBuKanChongJi31`。
  他们与上游 `502a34d`（以及当前 main 快照）的 `Contributors.json` 的 4 个 login 一致，说明移植版只是照抄了上游仓库里的旧快照。
- 但原始 GitHub 仓库 `OurTaiko/OurTaikoPlay` 的贡献者页当前列出 **7 个账号**：`sparkbarry`、`claude`、`hxndxn`、`sigaer`、
  `Dyrox`、`Taichenko`、`HenXingXingBuKanChongJi31`。其中 `Dyrox`、`Taichenko` 是真人贡献者却不在移植版页面（也不在上游快照）上；
  `claude` 则被上游 `Tools/contributors.config.json` 的 `"exclude": ["claude"]` 明确排除。上游脚本 `Tools/fetch_contributors.py`
  的设计是从 `OurTaiko/OurTaikoPlay`、`OurTaiko/OurTaikoNET`、`OurTaiko/OTView` 三个仓库的贡献者合并、按跨仓库提交数降序、
  去掉 bot（type 非 User 或 login 以 `[bot]` 结尾）及 exclude 名单，用 GitHub 资料名（无资料名用 login）与内嵌头像生成该 JSON；
  上游构建前会跑它，仓库文件只是最近一次快照。**所以要把「页面不符」当成数据新鲜度 + 移植版生成链路的问题一起查，不要手改几个名字了事。**

**修复要求**

1. **以原始仓库实际贡献者页为准刷新数据**：读上游 `Tools/fetch_contributors.py`、`Tools/contributors.config.json`、
   `Runtime/Scenes/PresentedScene.cs`（以及标题页相关 prefab/字符串），用当前 GitHub 原始仓库（`OurTaiko/OurTaikoPlay`，
   按上游配置合并其列出的 OurTaiko 仓库）重新生成 `Contributors.json`：真实头像（256 px，base64 内嵌）、
   GitHub 资料名/回退 login、跨仓库提交数排序、所有应感谢的人都在，bots 按上游规则排除。至少 `Dyrox`、`Taichenko` 等
   原仓库贡献者不能漏；`claude` 是否显示遵循上游 exclude 规则并在文档中写明（若用户明确要求连它也显示，再按用户要求处理；
   不要静默漏掉或手编头像）。
2. **移植版生成链路**：把刷新后的 `Contributors.json`（不经运行时的离线快照）随移植版源码/构建输入固定下来，重跑
   `title_bake.py --people <刷新后的 JSON> --font <ui.ttf> --out <staging>` 生成新的 `title/people.png` 与
   `port/app/src/title_people.h`（它是生成文件，需提交/随包），确认 `TITLE_PEOPLE_COUNT`、顺序、名字、头像 cell 全部更新；
   字体缺字检查通过；人数增加后布局/行数/滚动或分页仍照上游 `PresentedScene` 显示完整，不裁掉后面的人。
   注意 `port/scripts/build.sh` 原来只按 `poster.png` 与 `Contributors.json` 的 mtime 判断要不要重跑 `title_bake.py`，
   单纯覆盖旧时间戳文件可能继续用旧 `title_people.h`/`people.png`；应显式重跑并核对产物，或把判断改为不依赖 mtime。
3. 不要绕过上游流程自画头像或抄错大小写；若上游脚本因网络/限流只保留旧快照，使用有权限的 GitHub token 重试或人工按同样规则
   补齐缺的头像与资料并记录来源。移植版运行时不联网抓头像（沿用上游“构建时内嵌”的设计）。

**验收**：给出刷新前后名单对照表（GitHub login / 显示名 / 头像有无 / 排序）与原仓库贡献者页依据；主机 960×544 与真机标题页
贡献者页截图，人数、头像、姓名、顺序、开源协议页均与原始仓库/上游 `PresentedScene` 一致，无空头像/缺字/越界；三语不回归；
文档写清根因（旧快照、生成/缓存哪一步漏更新）与如何复现再生。此项若只涉及数据/素材与主机即可验证，也必须随修复轮出包在真机上看一眼。

### 1.6 演奏界面：连打音符衔接有问题

**用户现象**：演奏界面的**连打音符（drumroll，连打黄条）衔接有问题**。用户未进一步细分是视觉、判定、计数还是声音；
不预设结论，先复现确认，并把「连打音符/连打条之间的衔接」作为整体表现对照上游。可能的表现包括：相邻连打条或连打与前后音符之间
出现不该有的空隙/重叠/断开、首尾图形或击打点跳动/提前消失/晚出现、交接瞬间连打条位置或长度突变，或前一段连打结束到下一段开始
的击打判定、连打计数/音效/连打数显示衔接不对——以实际复现为准。

**已有日志的范围**：本次 PR #30 真机日志只记录到画面级（5 次演奏 41,819 帧全部 `0 late`、音频 `starved/late 0`、
`refused 0 lost 0`），**不逐条记录连打音符**，所以不能从 `reports/pr30-vita-log-20261226.txt` 直接定位；这也说明它不是全局掉帧，
更应在读谱时长、音符时间→位置映射、长条绘制/判定/计数这些逻辑里找。

**排查要求**

- 上游依据（`502a34d`）：先读上游谱面解析/TJA 的连打规则（TJAParser 的连打时长、拍/小节/BPM/SCROLL/DELAY/GOGO 下的换算、
  首尾与计分预算），以及运行时的 `Assets/OurTaiko/Runtime/Play/PlayerLane.cs`、`NoteLaneRenderer.cs`、`LaneViews.cs`、
  `LaneSpriteLayer.cs`、`NoteArcPath.cs`、`DrumrollCounterView.cs`、`Runtime/Core/NoteExpression.cs`、`LaneWindow.cs`、
  `Runtime/Core/PartnerNotes.cs`（双轨时）与相关 prefab/动画/图集（连打条底图、击打圆点、首尾帽/连接处、`game/drumroll_counter/*`）。
  写清上游对「连打开始、持续、每个击打点、结束、紧接下一个音符或下一段连打」的几何/时间/判定/音效规则与 `文件:行号`。
- 移植版：`port/src/tja/tja.cpp`（连打时长与拍/时刻换算、首尾舍入）、`port/app/src/game.c`（约 1322–1376 行 `HitLong`/连打计数与
  `DrumrollCounterView` 计时 2.698 s；约 1569 行 `AutoLongRate/AutoLongHits`；约 3668 行计数计时递减；以及 note 的滚动位置与长条绘制代码）
  和 `game.h` 的 `OTPV_NOTE_ROLL`/`OTPV_NOTE_BIG_ROLL`/`KUSUDAMA` 数据结构。核对：
  1. **读谱/时间**：连打起点、终点、持续时长是否按上游取整/累计（BPM 变化、非 16 分网格、DELAY、SCROLL、GOGO START/END、
     `#BRANCHSTART`、里谱面/双轨侧谱）；相邻两段连打之间是否错误合并、吞掉、重叠或缩短；大玉/气球与普通/大连打切换。
  2. **绘制**：黄条起点/终点/填充长度、击打圆点位置与生成时刻、首尾图形与相邻音符的重叠次序、透明度/裁切/UV；
     连打结束帧是否正确收尾后再显示下一个音符；双轨/幽灵对战时两条轨的连打是否各自正确。
  3. **判定/计数/声音**：连打首击、持续击打、尾判、紧接着的普通音符是否被误判/漏判；连打计数/显示/音效是否连续或提前归零；
     触屏鼓与按键打连打、AUTO 连打都测试；计分与判定窗口保持与上游一致。
- 修复照上游；若只是视觉 bug 就只改绘制，但若同时影响判定/计分/声音必须一起修并逐项说明。不要用降低节奏密度、缩短连打或隐藏图形来绕过。

**验收**：选含「连续/相邻多段连打」「带 BPM/SCROLL/GOGO 变化的连打」「大/普通连打与气球/大玉/普通音符相邻」的谱面，
主机逐帧序列 + 真机整段录屏对照上游同帧，衔接处无异常空隙/重叠/跳动/缺图；连打计数、判定、得分、音效与上游一致；
两条计分基线不回归（若与上游对齐导致变化，必须给出上游依据并写明，不静默改数）；演奏仍 0 late、无新增长帧；改前/改后对照入文档。

### 1.7 音频：不要动态修改音量，改用默认固定音量

**用户决定**：**不要使用动态修改音量，改成设定一个默认固定的合适的值。** 这是一条明确的用户要求，优先级高于上游
`AudioOptions.balanceLoudness = true` 的默认值；不要以上游默认开启响度均衡为由保留动态增益。

**现状（PR #30 #11 与本次真机日志）**

- 现在会测量每首歌的音乐响度，再按结果给每首歌不同的播放增益。`reports/pr30-vita-log-20261226.txt` 的 `measured …` 行：
  - `682baa9b…`：-6.4 LUFS → **played at 0.66**
  - `037182eb…`：-6.4 LUFS → **played at 0.66**
  - `2225c000…`：-3.5 LUFS → **played at 0.47**
  - `e39d9da7…`：-6.8 LUFS → **played at 0.69**
  - `preview0.ogg`：-6.6 LUFS → **played at 0.68**
  日志还写着 `or 1.00 when songs are not evened out`，并生成了 `ux0:data/ourtaiko/audio_levels.bin`。
- 本次日志 `sound: starved 0 late 0`，但 `clipped`（`mixer.h`：`samples held to 16 bits`，左右声道各计）累计到 242,254，
  约 97% 发生在演奏中（最大 2 秒增量 +6,147，741.1 s 第 4 次演奏）。改成固定增益后必须重新验证削波。

**要求**

1. **取消按曲自动响度均衡/动态改播放增益**：音乐的播放增益不再由实测 LUFS（`AudioLevel`/`LoudnessMeter`/`song_measure` 的测量结果或
   `audio_levels.bin` 缓存）决定；所有曲目（本地、在线、下载缓存、试听/预览、单人、幽灵对战、练习、段位）统一使用**同一个默认固定的增益/音量值**。
   演奏中不要有 AGC、压缩器/限幅器式的动态音量变化，也不要按帧/按段调整乐音增益；正常的曲间淡入淡出、暂停/恢复与用户在设置里手动调整的音量不算违反，
   保留手动音量设置与各音效组（打击音、语音、菜单音效等）的既有混音关系，只去掉按曲/动态自动改音量这一行为。
2. **选定“合适”的默认固定值**：由 Claude 依据上游默认混音比例/固定音量基准与现有实测数据，选定一个固定数值（写入常量或默认设置，
   在文档写明具体数值、单位/增益性质、选择依据），不要每首歌浮动。该值要兼顾之前那些曲目：如 -3.5 LUFS 的大音量曲（原先动态压到 0.47）
   与 -6.8 LUFS 的轻曲（原先 0.69），既不能明显过响/爆音，也不能整体过小；预览音与曲目使用同一套固定默认基准（若上游对菜单/预览的
   固定混音权重本来就是另一常量，可保留该静态差异并写明，但不能来自动态测量）。
3. **削波与日志**：在固定值下检查 `mixer_out` 的 16-bit 饱和计数，之前这次 `clipped 242,254` 不应继续增长（目标 0；若仍有，
   降固定默认值或调整静态余量，不靠重新引入动态增益/限幅来掩盖）。`sound:` 的 `starved 0 late 0` 保持；`measured … played at …` 日志与
   `audio_levels.bin` 不再驱动音量（可保留自动偏移/测量显示等无关功能，但不要让测量结果改播放音量）；若设置页有「响度均衡/统一音量」类选项，
   按用户要求改成固定默认行为（去掉会动态改音量的开关或固定为关闭并清理相关文案）。
4. 自动偏移校正（`AutoOffset`）、判定/计分、时钟同步不受影响；不重新引入之前出现的 `starved/late`。

**验收**：文档写明选定的固定默认增益值及依据、改了哪些文件；主机 + 真机日志显示多首不同 LUFS 的曲目（至少覆盖日志里的
`682baa9b…`、`2225c000…`、`e39d9da7…` 与 `preview0.ogg`）使用**同一固定增益**、曲中无自动音量变化；
`clipped` 计数较改前显著下降或为 0，`starved/late` 0；用户实际听感确认各曲音量可接受、无爆音/断音；计分基线不变。
此项是用户明确的定制决定，文档中注明「与上游默认 balanceLoudness=true 不同，按用户要求固定音量」。

### 1.8 修复轮交付要求

- 七个问题各自写根因、改动（文件:行号）、依据/选定值、改前/改后截图或录屏、测试结果；能主机单元测试的补测试，线程相关跑 ASan/TSan。
- 计分基线与幽灵对战重判一致性不变；`test.sh` 不新增失败。
- 更新 `docs/pc28/README.md`、`docs/TODO_CURRENT.md`；给出新 VPK 大小/SHA-256、`eboot.bin` SHA-256。
- 出包真机复测步骤：至少覆盖七项（录制整曲背景、完整完成演出、结算两页、故意漏音符观察小咚、打开标题页/贡献者页核对名单与头像、打含相邻/连续连打的谱面并录下衔接处、用不同曲目/试听确认固定音量与无爆音断音）；
  带回 `ux0:data/ourtaiko/log.txt`（再次启动前取走），看 `fps`、`held up`、`a long frame`、`textures`、`refused`、`free KB`。
- 已记录但**不阻塞本轮**的日志观测（用户表示其余良好，保留待办即可）：229.973 s Loading 一次 513 ms（`locks 487 ms` 指向
  `text.c:278`、`pthread at 164`）与两次 Loading 的 28–29 ms/8–9 late；触屏画面反馈实测约 64 ms（鼓声约 8 ms）。
  音频 `clipped 242,254` 的验证并入 1.7（固定音量后必须复查）。若修复中顺带解决其它项要单独列出，不要扩大本轮改动面。

---

## 2. P0 复测通过后：接下来的功能路线

PR #30 的状态：幽灵对战已可见并能完整游玩；**联机演奏（Multi）与远程双人（Remote）的代码已在包里但正式版没有入口**；
世界模式只有 M0 可行性结论与独立 world-spike；同屏双人按 2026-12-25 决定暂不做（双轨/两座位底层已用于幽灵与远程）。
因此接下来按以下顺序推进；每项仍按 [`UPSTREAM_LATEST_PLAN.md`](UPSTREAM_LATEST_PLAN.md) 第三批的里程碑与验收执行。

### 2.1 联机演奏 Multi（B3）：先接通真实房间，再开放正式入口

- 现状：PR #9 #15 #18 #21 #23 #25 已写房间会话、房间/选曲/抽选/载入/演奏/计分板/名次/再来一局/断线；只进主机工具与
  `OTPV_BENCH=1` 测试包，正式版没有入口；真实账号 + 真实房间服务器从未联过。
- 放开正式版入口前还差（PR #30 `docs/pc28/README.md`「放开正式版入口还差」与 TODO 已列）：
  1. 用真实账号连真实房间服务器走通：公开自由房间、5 位房间号私人房、加入、每人选一首在线歌→抽选→全员同曲→结果/名次；
     如环境拿不到真实房间或测试账号，先写清卡点并用假服务器/测试包验证到最大程度，不伪造真实服务器结论。
  2. Entry 上联机板子；打开 `OTPV_ROOMS`；`CMakeLists.txt` 里正式版删掉 `room_bg.png`、`clock.png`、`bar.png` 的段落去掉；
     `MultiServices` 的 `signed_in` 按 TODO 挪到 `RoomServices`/`room_run.cpp`；nghttp2 的 MIT 许可（`third_party/nghttp2/COPYING`）进安装包。
  3. 真机走测试包步骤：号码板 5 位数字、计分板可读与 60 帧、连打三局回主菜单贴图回落到进房前、断网 5 秒继续/回房、
     第二次按暂停才退出、触屏不误触左上退出、开到「自动」仍自己打且成绩可见、真机成绩上传。
  4. 真机正式版回归：单人演奏与从前完全一样。
- 验收：正式版从 Entry 入口→房间→选曲/抽选→多人演奏→结果/名次→再来一局/回房间完整闭环；最多 5 人；真机日志
  `textures ≤ 113,664 KB`、`refused 0`、无内存/句柄泄漏；真服不可得时明确标注「仅假服/测试包验证，正式入口暂缓」。
- 上游依据：`Runtime/Multi/*`、`Runtime/Scenes/MultiRoomScene*.cs`、`RoomCodePad.cs`、`SceneSwitcher.Multi.cs`、
  `SongSelectManager.Multi.cs`、`Runtime/Play/MultiMode.cs`、`MultiHudView.cs`、`Runtime/Online/SiteRooms.cs`、`Multi/Proto`。

### 2.2 远程双人 Remote（B4）：真实对端联调并开放入口

- 现状：PR #9 #17 #22 #27 #29 已有传输/对时/演奏/房间画面/选曲/设置/载入/两行结果/断线续接；正式版无入口。
- 放开正式版入口前还差（PR #30 文档）：
  1. `modes.h` 填画面编号、打开 `OTPV_ROOMS`；`CMakeLists.txt` 里正式版删 `skin/remote` 的段落去掉；
     nghttp2 许可进包；暗号 A、B 当前已按「A=○、B=×，与手柄一致」保留（用户要改再改）。
  2. **R6 真实联调**：与电脑上的上游客户端或第二台真机（或可用的真实房间）打一首；两边录音量同一鼓点差多少毫秒（有线耳机/喇叭各一次）；
     若拿不到上游客户端/真实服务器，写明受阻项并保持入口默认关闭（或用测试开关/测试包验证），不要声称完成真服联调。
  3. 真机测试包：自己在上/下各打一首 60 帧、贴图与 refused；演奏中断网 5 秒→「连接中断」回来双方数字相同，断 >15 秒自己一局能打完；
     START 按一次只提示、3 秒内第二次才离开；PS 键回来回到房间；成绩只多自己一份；两行结果进「我的成绩详情」来回不越来越慢；
     手指输入 5 位号码不按错邻键；选曲/设置/载入/演奏/结果各断网 5 秒回原阶段；正式版单人不受影响（含音乐开始时刻）。
- 验收：两端真实（或明确标注的等价测试对端）完成配对→选曲→同曲演奏→两行结果→再来一首→离开/断线恢复；日志与录像音频；
  真机 60 帧、贴图/内存不回归；正式入口只在测试通过后打开。
- 上游依据：`Runtime/Remote/*`、`Remote/Proto/Duo.cs`、`Play/RemoteMode.cs`、`RemotePairMode.cs`、`RemoteHudView.cs`、
  `Core/RemoteInputs.cs`、`RemotePlayout.cs`、`Scenes/RemoteRoomScene*.cs`、`ResultScene.Remote.cs`、`SecretCode.cs`、`EntryAbout.cs`。

### 2.3 世界模式 World（B5）：从可行性结论进入分阶段制作

- 现状：只有 `docs/feasibility/B5-world.md` 的 M0 结论与独立 `world-spike.vpk`（OTWS00001，写日志到
  `ux0:data/ourtaiko-world-spike/log.txt`）；结论是部分可行：内存/贴图放得下，大厅已在 Vita3K 画出；上游的细人物、玩家自带模型、
  GPU 蒙皮判定做不到或代价过大；目标 30 fps，帧率要真机日志才能定。正式版没有世界模式代码入口。
- 起步：
  1. 先拿到真机 `world-spike` 的日志/帧率；据此和 `docs/feasibility/B5-world.md` 的「必须砍」清单冻结范围与预算
     （大厅常驻约 8–15 MB、不与演奏同时驻留；延续 `textures/refused/free KB` 监控）。
  2. **M1 协议与座位**：先用最简 2D 调试界面接大厅连接（复用远程双人验证过的 gRPC/时钟基础）、位置编号、座位票、排队、上机/下机、
     一个人坐下打完回大厅；用假服务器/测试服务端到端验证，真服受阻照实标注。
  3. **M2 3D 大厅**：上游大厅模型/烘焙光照/机台 prefab 的可承载版本（降级处记录：如纹理减半、远处低模）；
     相机/输入/走路/站位稳定。不可承载的上游细人物/GPU 蒙皮不要硬塞或冒充完成。
  4. **M3 机台演奏与观战**：进入现有演奏核心、机台屏幕实时观战（轨道/鼓手/封面/布景，照 `Runtime/World/Watch`）、
     舞台预设、按距离混音（`d8d67a2` 等上游规则）。
  5. **M4 细节**：名字牌近处遮挡、屏蔽用户隐藏、断线/错过轮次提示与重连、大厅音效等照上游最新 world 修复；
     按预算取舍并列出与上游差异。
- 验收：至少「进入大厅→上机→演奏→结算→回大厅」真机（或至少 Vita3K + 真机日志）闭环，目标 30 fps，`refused 0`、不漏内存；
  每个里程碑更新文档与 VPK。做不到的部分写证据与边界（延续 M0 结论），不虚报全量完成。
- 上游依据：`Runtime/World/**`（`Hall/`、`Drumming/`、`Watch/`、`People/` 等）、世界协议、上游提交 `526ede4`（第一版 #257）及之后的 world 修复。

### 2.4 暂缓项

- **同屏双人（B1）**：PR #30 已记录「同屏双人暂不做」，双轨与两座位只供幽灵对战/远程双人；本阶段不重开，除非用户另行明确要求。
- 已实现但等真实账号/真服验证的其他项：真实账号换装下载、真实歌单封面、段位成绩上传、成绩上传/投票等，继续按既有 TODO 在可用环境下补验，
  不阻塞上述顺序。

---

## 3. 每轮交付清单（提醒）

1. 上游依据（提交号 / 文件:行号）与根因；未验证的写「未验证」。
2. 改动文件清单、测试结果（`test.sh`、计分基线、ASan/TSan 适用于并发改动）。
3. 主机截图/录像 + 真机验证步骤与结果；真机日志 `ux0:data/ourtaiko/log.txt`（再次启动前取）。
4. VPK 真实字节数、SHA-256、`eboot.bin` SHA-256；文档更新提交推送。
5. 不把不同批次的日志/数字混用；旧 `log_old.txt` 或旧包（如 PR #4 无 `clipped` 字段的日志）不算本轮结果。
