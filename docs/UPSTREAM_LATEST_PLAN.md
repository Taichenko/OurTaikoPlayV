# OurTaikoPlayV 对标上游最新版任务书（2026-12-25）

## 0. 口径与现状

- **上游最新**：`OurTaiko/OurTaikoPlay` main **`502a34d55d5075c534fb2e3740350a1e892c100e`**（2026-12-25）；
  nightly **`1.0.5-962`** = `e651aeb9c3d3038b993b0a3a6db5bf38d99781c7`（2026-12-25）。
  最新稳定 tag 仍是 `v1.0.4` = `1.0.4-780`（12-10）。
- **PSV 当前**：开源自研移植 `OurTaikoPlayV`，自身版本 **v0.53**；PR #3（`perf/default-clocks`，头 `ee209d1`，
  分支 tip 已见到 `82921f1`）与 **PR #4 `d358663a33f08ba7acf86f0da64e86ba8c749e10`**（`feat/upstream-parity`，
  66 个文件 +7014/−669）都**未合并**。PR #4 基于 PR #3，只能在 PR #3 之后合并；真机复测前不要合并。
- **移植版对照上游的源码基准**：`05c0c88`（2026-12-22，`perf(play): spend less on each frame of play`），按上游
  `GameVersion.cs` 的「版本-提交数」规则约 `1.0.5-858`。`05c0c88..502a34d` 有 **105 个提交、300 个文件**。
- **本次真机基线**（PR #4 `d358663` 的 Linux 包：76,116,152 字节，SHA-256
  `a463777a25407dd1fda90df97d0b09b6bb91277fadda7e4d5447e007b8bae1cc`；日志 `C:\Temp\otpv-log.txt`，
  420 行，0.422–607.018 s，clocks 333/222/111/111）：
  - 在线正常：`12.719 net: 136 certificates`；`31.515 online: 891 and 2996 songs`；19 次试听成功；无 `net:` 错误。
  - `held up` 11 条、`a long frame` 3 条、`between frames` 0 条、`refused 0 lost 0`；`sound: starved 0 late 0`。
  - 重点停顿：Entry `28.040 s` 56 ms（update 52.97 ms）；首次进选曲 `67.596 s` 幕后 119 ms
    （update 86.14 ms + render 24.05 ms，`songs and scores 81 ms`）；两次 Loading 的
    `173.418 s` 188 ms（render 152.87 ms，GPU fence 2）与 `328.563/328.702/328.875 s` 51/37/40 ms；
    回选曲 `311.648 s` 59 ms；进结算 `543.489 s` 55 ms。两次 Loading 共 27 s / 21 s（背景首次下载）。
  - 演奏中：第一首 111 s、6703 帧、0 late，最慢 16.85 ms；第二首 194 s、11631 帧、1 late，最慢 33.36 ms。
    textures 峰值 108240/113664 KB（2 块）；`free KB` 启动 23552 → 稳定 22528 → 最低 19456。
  - 触控鼓（第二首 1399 次）：`seen 14089 us before their frame took them, 16147 at most; the sound began
    7974 us after they were seen, 10694 at most`。

### 通用规矩（每一项都适用）

1. 一切以上游 **源码 / prefab / anim / 素材（DefaultSkin 等子模块）/ 服务器协议**为准，逐项写 `文件:行号` 或提交号；
   不凭感觉猜数值、动画、协议。上游已改而文档旧的地方，以最新 main 源码为准。
2. 不做假按钮、空壳界面或只有标题的菜单。功能未完成的部分不显示入口（或明确标为实验并默认关闭）。
3. 每项单独可构建、可测试、可回滚；一个 PR 只做一组相关改动，不要大杂烩。PR #3、#4 未合并前不要动它们的提交历史。
4. 计分基线不得回归：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库
   `score=1000230 good=77 max_combo=77`。并发/线程相关测试跑 ASan/TSan。
5. 每轮更新 `docs/pc28/README.md`（依据、改动、实测、未验证项）与 `docs/TODO_CURRENT.md`，写清 VPK 真实字节数、
   SHA-256、`eboot.bin` SHA-256；构建机 Linux（`192.168.1.36:/srv/share/OurTaikoV/OurTaikoPlayV-git`）产包。
6. 真机验收要带 `ux0:data/ourtaiko/log.txt`（退出后、再次启动前取；重启会改名为 `log_old.txt`），记录日志行
   `held up`、`a long frame`、`between frames`、`refused`、`free KB`、`sound: starved … late …`、`touch drum:`。
7. 明确区分「已实现」「只主机/Vita3K 验证」「真机已验证」「未验证/做不到」。做不到的写出证据与卡点，不吹成完成。

---

## 第一批：先补齐上游最新版已有的改动（低风险、直接收益）

### 1.1 标题页面（开屏 / Entry 首页 / 登录面板）对齐最新上游

**上游依据**

- `Assets/OurTaiko/Runtime/Scenes/EntryScene.cs`、`EntryAbout.cs`、`PresentedScene.cs`、`LoginPanel.cs`、
  `SceneSwitcher.cs`、`EntryFlowTests.cs`、`EntryTouchFlowTests.cs`、`EntryAboutFlowTests.cs`、`EntryTests.cs`。
- `ff3dd74 feat(entry): 点首页的星数按钮也显示远程双人和世界两个隐藏模式 [build]`：
  点首页右上角星数按钮（照旧打开 GitHub 页面）会把远程双人与世界两个模式都打开并保存，首页随即重新加载出它们的牌子；
  只开不关，重新隐藏仍用设置侧栏的暗号。暗号里的 A、B 原先只认键盘，没接键盘的设备开不了，这条是为触屏设备补的。
- `b871e7f perf(entry): 首次敲咚唤出登录面板不再卡顿 [build]`：登录面板的静止小咚是启动后第一个用到 3D 咚的地方，
  12 MB 的 `animations.glb` 在那一帧同步解析会停约 400 ms；改为 Presented 期间由 `DonLibrary.ReadMotionsAhead`
  在后台读好；已记住的各账号造型也改为后台读文件、校验 SHA-256（`DonDownloads.RememberedAsync`），读到的先画。
- `aa8a9d4`、`c83ff4c`：远程双人 / 世界模式各自的首页入口牌子。
- `5d9f6fc` 同时升级了 `Assets/OurTaiko/DefaultSkin` 子模块；若其中有标题/首页素材改动，一并同步到移植版素材。

**做什么**

- 先把移植版现有「开屏 / 标题页（`title_bake.py` 产物）」与「Entry 首页（`port/app/src/title.c`、`entry` 相关）」
  对着最新上游做一次逐项差异表：布局、图标、动画、文案、三语、贡献者/FPS/版本号/星数按钮、登录面板。
  能按上游素材对齐的全部对齐（保留 Vita 分辨率 960×544 与平台按键适配）。
- 移植 `ff3dd74` 的星数按钮行为：**等远程双人/世界模式至少有一个已经能进入时**再让对应牌子显示，之前不显示假入口；
  点击星数仍打开 GitHub 页面；只开不关、设置暗号仍可隐藏。对应 flag 要落盘（同上游 `GameSettings`/`SecretCode` 语义）。
- 移植 `b871e7f`：登录面板的 3D 咚动作与已记住造型预读放后台，首次敲咚不新增长帧；与 1.4 一起验证。
- 登录方式：移植版只保留扫码登录。这是 2026-12-31 用户的新决定，取代原来的「保持账号密码」，因为上游将删除账号密码登录接口。
  面板的视觉/文案/进度表现按最新上游；不做上游的「浏览器登录」。见 `docs/pc28/README.md` 第六十九轮。

**验收**：上游最新 Entry 与移植版截图并排（标题页、Entry 首页、登录面板 zh/en/ja）；首次敲咚前后 `held up`/`a long frame`
对比；星数按钮与隐藏模式入口按开关正确；计分基线与既有测试不变。

### 1.2 结算评价板新样式

**上游依据**：`5d9f6fc feat(result): 评价板换新图标，文案改为好评/不评价/何意味`

- `Assets/OurTaiko/DefaultSkin` 子模块指针 +1/-1（新图标在皮肤子模块里，按 gitsubmodule 记录的 commit 取，LFS 拉全）；
- `Assets/OurTaiko/Localization/Strings/Result.csv`（+3/-3）与 `Localization/Tables/Result/Result_{zh-Hans,ja,en}.asset`；
- `Assets/OurTaiko/Runtime/Scenes/ChartRatingPrompt.cs`、`RatingArt.cs`；已移除 `Documentation/rating-art.swift`。

**做什么**

- 取 `5d9f6fc` 指向的 DefaultSkin 提交，找出新评价板图标（三档：好评 / 不评价 / 何意味）的原图与切片；
  更新 `port/tools` 的打包来源与 `port/app/assets` 中对应图集，**不用自绘近似图**。
- 三语文案按上游 `Result.csv` 最新值更新到 `port/app/i18n`（简体中文 / English / 日本語）；中文为「好评 / 不评价 / 何意味」。
- `ChartRatingPrompt` / `RatingArt` 的图标选择、尺寸、位置、命中区、按下/选中反馈逐项照上游（`ResultScene.Rating.cs` 相关在本提交里被改）。
- 在结算第二页验证三档各一次（普通 / 全连 / 全良等能触发的档位），翻页后仍正常；旧图不留残影。

**验收**：主机 960×544 三档截图（改前/改后/上游参考）；Vita3K 或真机结算页实拍；输入左右切换与确认无回归；
既有基线不变；VPK 大小/SHA 记录。

### 1.3 在线状态 + 好友上线通知

**上游依据**

- PR #255 `25f1d4f feat(online): 上报玩家在线状态，互关好友上线时在右下角弹出通知 (#255)`；
  补丁 `75fcac8`（.meta 与字符串表）、`1bc4b41`（卡片贴游戏画面右下角，不压宽屏黑边）、
  `d2461b4`（游玩期间到达的好友上线通知留到回菜单后再显示）。
- 新增 `Runtime/Online/Presence.cs`（361 行）、`Runtime/Scenes/PresenceTracker.cs`、`Runtime/Scenes/FriendOnlineOverlay.cs`（376 行）；
  改 `Runtime/Online/OnlineClient.cs`、`OnlineEndpoint.cs`、`OnlineManager.cs`；`Localization/Strings/Online.csv` +4 条。

**做什么**

- 先读全 `Presence.cs` / `PresenceTracker.cs` / `FriendOnlineOverlay.cs` 与 `OnlineEndpoint.cs` 的线上端点、上报/查询周期、
  登录态如何带入、互关好友的判定、去重/防抖、离线与 401/403 处理、被屏蔽用户等边界；协议照上游线上服务实际契约，不自创字段。
- 移植版网络层（`port/app/src/online.cpp`、`net.cpp`）实现：登录后上报在线状态；获取互关好友上线；下线/离座清理。
  所有网络/解析在后台线程，主线程只消费结果；不阻塞 60 帧，不增加内核对象/内存泄漏。
- 右下角覆盖层：位置以**游戏画面（960×544）右下角**为准；不遮关键按钮/输入；三语文案照上游 `Online.csv`；字体用现有字体管线。
  好友上线卡片在 Entry / 选曲 / 结算等菜单显示；**演奏期间到达的通知排队，回到菜单后再显示**；同一位好友不重复弹。
- 游客/未登录/离线/服务器不可用：静默不显示，不报错弹窗、不拖慢启动。日志给出简洁诊断行（登录/上线/通知数），不刷屏。

**验收**：假服务器或单元测试覆盖：互关上线→弹一次；非互关/自己/已在线不弹；离线与失败重试；演奏中到达→回菜单再弹；
去重；三语；960×544 下不越界。主机截图；真机（或至少 Vita3K）连同 `held up`/`long frame`/`free KB` 日志；无新增崩溃。

### 1.4 上游顺手修的性能点（移植到 PSV 的对应卡顿）

**上游依据**

- `195e061 perf(online): 歌单在后台线程解析，Presented 不再停顿`：网站回答到达后，几千首歌的 JSON 在主线程逐首读成
  `OnlineChart`，Presented 期间一帧停约 360 ms；`CatalogAnswer.ParseAsync` 把解析放后台线程（全站与单服务器歌单都走），
  登记仍在主线程；该帧降到约 28 ms。
- `b871e7f`：登录面板动画/造型后台预读（见 1.1）。
- 其它同期性能提交（`f10d284` 远程对时、`d8d67a2` 世界观众混音等）属于尚未移植的模式，随对应模式再做。

**对照移植版真机日志（PR #4 `d358663`）**

| 位置 | 日志 | 量 |
|---|---|---|
| Entry | `28.040 held up, screen 0` | 56 ms（update 52.97 ms） |
| 首次进选曲 | `67.596 held up, screen 1 behind the cover` | 119 ms（update 86.14 ms；长帧行 `songs and scores 81 ms`） |
| 首次 Loading | `173.418 held up, screen 4` | 188 ms（update 34.57 ms + render 152.87 ms，GPU fence 2） |
| 第二次 Loading | `328.563 / 328.702 / 328.875 held up, screen 4` | 51 / 37 / 40 ms（update 48.47 / 34.57 / 37.38 ms） |
| 回选曲 | `311.648 held up, screen 1 behind the cover` | 59 ms（render 38.82 ms） |
| 进结算 | `543.489 held up, screen 3 behind the cover` | 55 ms（render 31.28 ms） |

**做什么**

- 在 `online.cpp` / `game.c`：网站与单服务器歌单的 JSON 解析、OnlineChart 构造移到后台线程；主线程只做登记与必要同步；
  注意与登录/切线路/取消时的竞态（TSan）。目标：曲库数据到达时 Present/幕后不再出现 `songs and scores` 类长帧。
- `don3d.c` / `don_looks` / 登录面板：12 MB 级动作数据和记住的造型文件读/校验移后台，Presented/幕布期间预读；
  未读完时等待或先用已有结果，主线程不读卡、不做 SHA-256。
- 核实 Loading 的 188 ms（render/GPU fence）与 328s 的三个 update 长帧来源（背景下载/转码/换场幕布/纹理上传），
  按日志字段定位后分别处理；若属于 GPU fence 或纹理解压，给出原因与改善量，不假装修好。
- 每次改完给「改前/改后」同机同流程真机日志对照：上述条目逐项毫秒数、`held up`/`long frame` 条数、`free KB` 最低值。

**验收**：至少 Entry 56 ms、选曲 119 ms、Loading 188 ms 三项有明确归因与改善或书面结论；`between frames` 保持 0；
`sound: starved/late` 保持 0；计分基线不变。

---

## 第二批：音频表现按上游最新版优化（单独一轮可交付）

**上游依据（`Assets/OurTaiko/Runtime/Audio/` 与相关文件）**

- `AudioOptions.cs`：`AudioBackend`（Automatic / BassSimple / BassWASAPI / BassASIO）；`AudioClock`
  （**Heard**：谱面时钟读「现在从扬声器出来」的音乐，画面与听到的对齐；**Sent**：读「交给设备的」音乐，
  晚一个输出延迟才听到→提前量 `SoundLead` / `StartDelay` / `HeardLag` 的换算）；
  默认 `sampleRate 44100`、`balanceLoudness = true`、`updatePeriodMs 100`、`playbackBufferMs 1000`；
  `devicePeriodMs/deviceBufferMs = 0` 时平台默认：Android 8/16 ms、iOS 32 ms、桌面 16/64 ms；`wasapiBufferSeconds 0.006` 等。
- `AudioBus.cs`、`AudioEngine.cs`、`AudioLevel.cs`、`LoudnessMeter.cs`、`BackgroundAudioDecode.cs`、`HitSoundLibrary.cs`、
  `AutoOffset.cs`、`SoundSettings.cs`、`NativeAudioSample.cs`、`Core/AudioLockedClock.cs`、`Online/AudioLevelStore.cs`；
  上游 README「原生低延迟音频」基于 BASS（BassSimple/WASAPI/ASIO）。
- 上游 `5d9f6fc` 之外 AudioBus 的近期改动（`0115cda`、`f43e9a0`、`d8d67a2`）是世界模式的机台/大厅混音，随世界模式做；
  本轮的「优化音频表现」指单人演奏/菜单/触控鼓的通用音频链路。

**移植版现状（`port/app/src/audio_vita.c`、`audio.h`）**

- 三个线程：分发/混音线程只加内存里已有的数据；解码线程提前解音乐；菜单文件预开。声音在下一个缓冲开始，平均约 8 ms 后听到。
- PR #3 第三十六轮：鼓声在看到手指时就响（不等下一帧）；声音缓冲减半；按周期算平均 34.7 → 17.3 ms；触摸按自己的时刻判定
  （上游 `PressTimeMap`），不再按帧时刻；**画面反馈仍约 48 ms（三帧排队）未改**。
- 本次真机日志：`touch drum: 1399 strikes ... sound began 7974 us after they were seen, 10694 at most`；
  全部 302 条 fps 行 `sound: starved 0 late 0`。`free KB` 最低 19456、reserve 为 0。
- 移植版 README「已知限制」：设置里没有 皮肤包、轨道不透明度、自动偏移、**响度均衡**、**输出设备**；输入音色已有 21 组。

**做什么**

1. 先做上游 vs 移植版音频行为对照表（`AudioOptions/AudioBus/AudioEngine/AudioLevel/HitSoundLibrary/AudioLockedClock/AutoOffset`
   对照 `audio_vita.c/audio.h`）：输出延迟、时钟口径（Heard/Sent 等价物）、打击音层数/音量组、音色、音乐/SFX 响度平衡、
   缓冲/周期、自动偏移、响度均衡、输出设备。PC 专用的 WASAPI/ASIO/BASS 后端列为 N/A 并写理由，不硬搬。
2. 按上游口径优化 PSV 原生链路（VitaSDK `sceAudioOut` + vorbis，不能直接用 BASS）：
   - 输出周期/缓冲、音频线程优先级与核绑定；解码提前量、铃声/音效预解码常驻；减少回调内拷贝/重采样/分配/读卡/加锁等待；
   - 连续敲击（连打、大音符、鼓面 + 鞠声 + 语音同时）时不吞音、不爆音、不 underrun；`starved`/`late` 保持 0；
   - 触摸→鼓声、触摸→画面反馈、音乐时钟与判定对齐三项分别量；保持判定与计分不变（改只动音频输出与时钟对齐）。
   - 背景首次下载/重背景/换装时（本次 Loading 27 s、21 s，贴图 108 MB、free KB 19 MB）音频不被打断。
3. 可落地的上游设置逐项实现并验证（真实生效，不做空开关）：**响度均衡**（`balanceLoudness` 默认 true、`AudioLevel`/`LoudnessMeter` 的
   判据与参数照上游）、**自动偏移**（`AutoOffset.cs` 与上游设置语义）；**输出设备**在 Vita 只有系统单一输出，作为平台 N/A 不显示；
   轨道不透明度/皮肤包若本轮不做则不改。
4. 多语言设置文案照上游 Strings；三语截图。

**验收（给改前/改后数字）**

- `touch drum:` 行的平均/最大「seen → sound」、触摸→判定、触摸→画面反馈；`sound: starved/late` 全程 0；
- 同一首高压谱面（连打+鼓面+语音）真机或 Vita3K 的音频/帧日志；无爆音/吞音记录（听感由用户确认）；
- 响度均衡开/关的实测对比（同一曲目、同一段的电平）；自动偏移的标定值与行为；
- 音频线程不新增长帧/内存泄漏，正常语音/菜单 BGM/结算语音无回归；计分基线不变。

---

## 第三批：尝试制作缺失的模式（每项独立分支与 PR，按可行性里程碑推进）

### 共同前提

- **依赖顺序建议**：同屏双人 → 幽灵回放 / 幽灵对战 → 联机演奏（Multi）→ **远程双人（Remote）→ 世界模式（World）**。
  理由：上游世界模式建立在远程联机 gRPC 流/对时/观战重算的代码上（`5175ec3` 把多条 gRPC 流复用一条连接，`LiveConnection`、
  `RemoteClock`、`RemotePlayout`、`ICabinetTurn` 等）；远程双人先落地可为世界模式验证连接、证书、流、时钟基础设施。
  若坚持先做世界模式，则先单独做传输层 spike，不跳过基础。
- 每个模式先写「上游依据清单 + 最小可行切片」，再逐步补齐；每步保持可构建、可回滚，未完成的入口默认隐藏。
- Vita 硬约束：512 MB 主内存（本次日志 `heap` 上限约 77 MB 可用、`free KB` 常态 22 MB）、GPU 纹理上限 113,664 KB
  （本次峰值 108,240 KB/2 块）、`refused` 应为 0、目标 60 fps（本次演奏最低 58.9、最慢帧 33.4 ms）。新功能不进入时零常驻开销；
  进入/退出完整释放（内存、线程、句柄、内核对象）；线程/锁遵守 PR #3 的内核信号量修复（不用 OpenSSL 原生锁占内核对象）。
- 网络：所有 TLS/HTTP/gRPC 类通信在后台线程，带取消、超时、重试、断线提示；不阻塞主线程；日志有诊断行但不刷屏；
  内核对象/信号量计数纳入测试。协议照上游（`Multi/Proto`、`Remote/Proto`、`World` 相关 proto），不猜字段。
- 输入：Vita 只有一块触摸屏与一组实体键；每位玩家的实际操作方案在对应 PR 说明里写清并可在设置里调整；
  两个玩家同时输入不串键。真实双人体验需用户真机确认。

### 3.1 同屏双人（2P）

**上游依据**：`Runtime/Scenes/SongSelectManager.cs`、`SongSelectScene` 的双人加入、`Runtime/Play/` 本地双人 HUD/共享くす玉逻辑、
`Tests/Finished/PlayMode/DoublePlayFlowTests.cs`；`86eec94 feat(online): 本机双人的两条成绩带上同一个对局 ID (#252)`
（两个已登录玩家的一局本地双人成绩带同一个随机 match id 与各自座位号）；上游 README：第二位玩家可在选曲时敲鼓加入，
共享くす玉，最多两位玩家。

**里程碑**

1. **M1 领域逻辑**：1P/2P 两个座位、选曲时第二位敲鼓加入/退出、各自独立判定与连击/魂槽/分数；共享くす玉血量与两次敲击；
   曲终双份结算数据；练习/段位/在线曲目是否允许 2P 照上游规则。
2. **M2 画面/HUD**：960×544 下两套轨道、魂槽、连击、名牌、分数区域布局照上游 prefab/动画；共享舞台/角色不抢资源；
   与现有 3D 咚/背景/换装贴图预算共用，不超 113,664 KB；必要时给出降级参数（照 PR #4 做法记录差异）。
3. **M3 输入**：1P/2P 键位或触摸分区方案；两人同时输入、同时大音符/连打/气球；设置页文案三语。
4. **M4 账号与成绩**：两个座位分别登录的账号（若按上游；PSV 登录只有扫码，各座位登录态独立）、同局 ID 上报
   （`86eec94` 的字段/接口照上游）；离线/游客两套都要工作。
5. **M5 验证**：主机自动双人脚本/单元测试；Vita3K；真机两人实际同屏打一首（用户协助），日志 + 录屏/截图。

**验收**：上游双人流程每条规则有对照；两人同时输入互不串；分数/判定/くす玉与上游规则一致；单人不回归；
帧率与内存有改前/改后实测；做不到的（如需两套完整实体键）写明。

### 3.2 幽灵回放 / 幽灵对战

**上游依据**：`Runtime/Play/GhostMode.cs`、`ReplayMode.cs`、`Core/ReplayFeed.cs`、`Scenes/GhostSelectScene.cs`、
`GhostSelectScene.Build.cs`、`GhostArt.cs`、`Online/OnlineClient.Replays.cs`、`Online/OnlineModels.cs` 中回放/幽灵相关模型、
`Tests/Finished/PlayMode/GhostBattleFlowTests.cs`；移植版 `docs/REPLAY_CLIENT.md`（`platform=PS Vita`、`OTPV_VERSION`）与
`docs/TODO_CURRENT.md`「幽灵回放 / 录像」未做。

**里程碑**

1. **M1 回放数据**：照上游记录格式与判定/时间轴还原（谱面时间、击打时刻或判定流、得分/连击/魂槽/终结状态），
   PSV 能录制一局并保存；与上游录像的兼容边界写清（能否播放上游录像、能否被上游/服务器识别）。
2. **M2 本地幽灵回放**：在演奏画面实时复现幽灵的击打/得分/HUD（照 `ReplayMode`/`GhostMode`），不每帧解码/读卡；
   与玩家实时对比分数/连击并显示胜负。
3. **M3 幽灵对战界面**：选曲→幽灵选择（好友/排行榜/已下载，照上游 `GhostSelectScene`/`GhostArt`）→下载校验缓存→开打→结果。
   服务器回放列表/上传按上游 `OnlineClient.Replays.cs` 接口与字段；若服务器要求 `scoreReplayClientVersion` 一类声明，
   照移植版 `docs/REPLAY_CLIENT.md` 的已知情况处理并实测。
4. **M4 验证**：同输入重放逐项一致（判定、分数、连击、姿态/特效时间）；长曲回放内存/性能；离线可用；
   服务器可用时用真实账号上传/取回一次；不可用则用假服务器+单元测试并写明未验证。

**验收**：记录→重放→幽灵对战闭环；录像与分数可核对；不拖慢演奏帧率（幽灵绘制与预取有预算）；失败/损坏录像安全拒绝。

### 3.3 联机演奏（Multi，最多 5 人）

**上游依据**：`Runtime/Multi/`：`MultiSession.cs`、`MultiTransport.cs`、`MultiDirector.cs`、`MultiAvatars.cs`、`MultiPickViews.cs`、
`MultiArt.cs`、`Proto/Multiplay.cs`；`Runtime/Online/SiteRooms.cs`；`Runtime/Scenes/MultiRoomScene.cs`、
`MultiRoomScene.Build.cs`、`RoomCodePad.cs`、`SceneSwitcher.Multi.cs`、`SongSelectManager.Multi.cs`、`SongSelectScene.Multi.cs`；
`Runtime/Play/MultiMode.cs`、`MultiHudView.cs`；`Tests/Finished/PlayMode/MultiRoomFlowTests.cs`、`Tests/PlayMode/MultiLiveServerTests.cs`。
上游 README「联机演奏」：公开自由房间、5 位房间号私人房、输入房间号加入；每人选一首在线曲库歌曲，抽选决定演奏哪首；最多 5 人同曲（需登录）。

**里程碑**

1. **M1 传输与协议**：在 VitaSDK 网络栈（libcurl/OpenSSL 已修锁；可用 HTTP/2 或上游同款 gRPC 实现）上先打通最小流：
   登录鉴权 → 房间目录/创建/加入 → 心跳/断线；对照上游 proto 编解码，用本机假服务器或上游规定的测试服务；
   内核实对象/线程/内存预算记录。若现有 VitaSDK 不支持 gRPC，先做协议可行性 spike 并如实报告替代实现路径，不伪造完成。
2. **M2 房间 UI**：房间列表（公开自由房）、5 位房间号输入、私人房创建、成员列表与 5 人上限、房主/准备/选曲状态；触摸/按键都可操作。
3. **M3 选曲与抽选**：房间内每人各选一首歌→抽选→全员同步加载；曲库数据与在线缓存复用；网络延迟下倒计时正确。
4. **M4 同曲演奏**：5 人各自输入、分数/连击/魂槽/完成率/排名（名字牌、头像/角色照上游 `MultiHudView`/`MultiAvatars`）；
   开局时钟对齐、延迟补偿照 `MultiDirector`/上游；掉线/超时/歌曲结束/回房间；错误重试。
5. **M5 结果与重连**：多人的结算、上传/排名（照上游）、再来一局/回大厅；断线重连能回到正确状态。
6. **M6 验证**：假服务器或测试服务上 2 人→5 人流程；理想 2 台 PS Vita 或 Vita3K+真机；记录同步误差、帧率/内存/线程与日志；
   真实公网服务测试若受限于环境要写明。

**验收**：从登录→房间→选曲→抽选→全员演奏→结果完整闭环；最多 5 人；不破坏单人在线；失败有可理解提示；内存/帧率实测。

### 3.4 远程双人（Remote）

> 建议排在 Multi 之后、World 之前；它与 World 共用 `LiveConnection`、gRPC 流和时钟/观战重算基础设施。

**上游依据**：`Runtime/Remote/`：`RemoteSession.cs`、`RemoteDirector.cs`、`RemoteFlow.cs`、`RemoteLink.cs`、`RemoteLoop.cs`、
`RemoteMatch.cs`、`RemotePartner.cs`、`RemotePlayers.cs`、`RemoteTransport.cs`、`RemoteClock.cs`、`RemoteDelay.cs`、
`RemoteMessages.cs`、`RemoteOutcome.cs`、`RemoteText.cs`、`RemoteArt.cs`、`RemoteLoadView.cs`、`RemoteServices.cs`、`LiveConnection.cs`、
`ICabinetTurn.cs`、`Proto/Duo.cs`；`Runtime/Play/RemoteMode.cs`、`RemotePairMode.cs`、`RemoteHudView.cs`；
`Runtime/Core/RemoteInputs.cs`、`RemotePlayout.cs`；`Runtime/Scenes/RemoteRoomScene.cs`、`RemoteRoomScene.Build.cs`、
`SceneSwitcher.Remote.cs`、`ResultScene.Remote.cs`、`RoomCodePad.cs`；`Runtime/Settings/SecretCode.cs`、`GameSettings.cs`、
`EntryAbout.cs`、`EntryScene.cs`（`ff3dd74`）；`Tests/Finished/EditMode/Remote*Tests.cs`、`Tests/PlayMode/RemoteRoomFlowTests.cs`、
`RemoteTwoPlayerFlowTests.cs`、`RemoteLiveServerTests.cs`；提交 `aa8a9d4`、`5175ec3`、`f10d284`、`60891a4`、`c9a1927`。

**里程碑**

1. **M1 复用传输**：在 Multi 已验证的共享 gRPC 连接上实现 `Duo` 双人流；登录、配对（照上游匹配/邀请/房间号语义）、
   心跳、断线重连。
2. **M2 对时与输入**：照 `RemoteClock`/`RemoteDelay`/`RemotePlayout`/`RemoteInputs` 做时钟对齐、延迟测量、输入收发与提前量；
   本地按键判定仍以本地时间为准、对方输入按约定延迟重放；量化两端误差（主机/模拟/真机）。
3. **M3 远程 HUD 与画面**：搭档的名字牌、连击/分数/魂槽/角色/HUD 照 `RemoteHudView`/`RemoteArt`/`ResultScene.Remote`；
   对方断线/迟到/重连提示照 `RemoteText`。
4. **M4 入口**：设置里的暗号开启（`SecretCode.cs`）；首页星数按钮同时打开远程双人与世界（`ff3dd74`，按 1.1 的 gating）。
5. **M5 验证**：假服务器或测试服务两端互打一首；两台 PS Vita 或一台真机 + Vita3K/主机客户端（若协议互通）；记录延迟/丢包/重连；
   真实服务器受账号/网络限制则如实标注。

**验收**：两端能配对并同曲演奏；对时误差与输入延迟有数字；断线可恢复；不新增常驻内存/内核对象泄漏；单机不回归。

### 3.5 世界模式（World，3D 街机厅）

**上游依据**：`Runtime/World/` 下：`Hall/`（HallBoards、HallCabinet、HallGrid、HallInput、HallPad、HallPeople、HallSound 等）、
`Drumming/`（DrumBody、DrumPerformance、DrumPose、DrumPoser、DrumStrokes、DrumStick 等）、`Watch/`（含 WatchMusic）、
`People/`、以及场景/协议代码；`Runtime/Scenes/World*`（如存在）、proto。测试：`Tests/Finished/EditMode/World*Tests.cs`、
`Tests/Finished/PlayMode/WorldLobbyFlowTests.cs`、`Tests/PlayMode/WorldHallCostTests.cs`、`WorldLiveServerTests.cs`、
`WorldSiteLiveTests.cs`。上游提交 `526ede4 feat(world): 世界模式（3D 街机厅）第一版 (#257)` 及之后的几十个 world 修复/优化提交
（`526ede4..502a34d`，含 `d8d67a2` 观战舞台预设+按距离混音、`ff3dd74` 星数按钮入口）。能力：3D 大厅、机台座位、一个人上机打、
观战与机台屏幕直播、3D 大厅人物（GPU 蒙皮、走路/表情/拿鼓棒打鼓动作）、镜头/输入、名字牌遮挡处理、断线/错过轮次提示、音效等。

**里程碑（每一阶段先写可行性与预算，再动手）**

1. **M0 可行性 spike（不做完整 UI）**：读上游 World 源码与素材；评估 PSV 在 960×544、113,664 KB 纹理、约 22 MB 常态可用内存下
   能承载多少：大厅静态场景？角色 GPU 蒙皮？观战画面（是否用低分辨率机台屏幕）？写出「必须砍/可保留」清单与依据；
   用主机或 Vita3K 做最小渲染基准（帧率、内存、贴图 refused）。若物理不可行，文档写清证据与边界，不造假入口。
2. **M1 大厅协议/座位（先用最简 2D 调试界面）**：连接大厅（复用远程双人的 `LiveConnection`/gRPC 流）、位置/编号、
   座位票、排队、上机/下机；假服务器端到端测试座位流程（大厅→上机→打完→回大厅）。证明协议与内核对象预算。
3. **M2 3D 大厅画面**：按上游模型/烘焙光照/机台 prefab（尽量原样；不可承载处有记录的降级，例如纹理减半、远处低模），
   大厅相机/输入/走路/人物站位；渲染稳定后再接真实数据。
4. **M3 机台演奏与观战**：一个人上机打（复用现有演奏核心，适配世界机台入口/退出/结果）；
   机台屏幕显示实时观战（轨道、打鼓动作、封面/布景，照上游 `World/Watch`）；专注观战；舞台预设与音乐/鼓声按距离混音。
5. **M4 大厅人物与细节**：读人物模型、GPU 蒙皮、走路/表情/鼓棒打鼓动作、名字牌近处互不遮挡、屏蔽用户隐藏、
   断线/错过轮次提示与重连；全部照上游最新修复。
6. **M5 验证**：假服务器或测试服务上单人机台→观战→回大厅全流程；真机（或 Vita3K）帧率、内存、贴图 refused、内核对象、
   日志；真实服务器在条件允许时实测并记录。

**验收**：至少「进入大厅→上机→演奏→结算→回大厅」可玩闭环（若 M0 判定某部分不可行，则明示范围与原因，不算完成世界模式全量）；
观战与机台屏幕按上游行为；不崩溃、不漏内存、不破单机/在线曲库既有功能；每次里程碑 VPK 大小/SHA/日志进文档。

---

## 4. 建议的交付顺序（一轮一 PR，逐项更新文档）

| 批次 | PR 主题 | 最低交付 |
|---|---|---|
| A1 | 标题页 / Entry 对齐最新上游（含星数按钮 gating、登录面板预读） | 截图 + 首次敲咚日志对比 |
| A2 | 结算评价板新图标与三语文案（DefaultSkin + Result 字符串） | 三档截图 + 回归 |
| A3 | 在线状态 + 好友上线通知（Presence/Overlay/队列/三语） | 假服务器/单元测试 + 真机或 Vita3K 日志与截图 |
| A4 | 上游顺手性能点移植（歌单后台解析、Don 动作/造型后台预读、Loading 长帧定位） | 改前/改后真机 `held up`/`long frame` 表 |
| A5 | 音频表现按上游口径优化（时钟/低延迟/混音/响度均衡/自动偏移；输出设备标 N/A） | `touch drum:` 前后数字 + starved/late 0 + 听感由用户确认 |
| B1 | 同屏双人 | 双人真机/录屏 + 双份结算/同局 ID |
| B2 | 幽灵回放 / 幽灵对战 | 录制→重放→对战闭环测试 |
| B3 | 联机演奏 Multi（最多 5 人） | 房间→抽选→同曲→结果闭环（假服或真服，注明拓扑） |
| B4 | 远程双人（Remote） | 两端配对、对时/输入数字、重连 |
| B5 | 世界模式（World） | M0 可行性报告；其后按里程碑逐段交付 |

> A1–A5 先做、可并行拆 PR；B1 起每项要先给可行性结论，做不到的部分写证据与原因，不虚报完成。
> 每次交付都把实测结果写进 `docs/pc28/README.md` 与 `docs/TODO_CURRENT.md`，并附 VPK 字节数、SHA-256、`eboot.bin` SHA-256。
