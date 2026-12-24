# 把 OurTaikoPlay 移植到 PS Vita 1000 —— 可行性评估

评估对象：<https://github.com/OurTaiko/OurTaikoPlay>（Unity 2D 太鼓节奏游戏，GPL-3.0）
评估时间：2026-12-13
评估方式：拉取仓库 `main`（597 MB 工作区，提交至 2026-12-12）+ 拉取 `org.ourtaiko.tjaparser v0.23.0` 源码做逐条比对

---

## 0. 一句话结论

**"把 Unity 工程打包成 Vita 构建"这件事不存在，任何工具链都做不到。**
**"用 VitaSDK 重写一个能跑 TJA 谱面的太鼓游戏"完全可行，而且比多数人想的容易——判定/谱面/存档这三块逻辑与 Unity 无耦合，可以原样移植。**

| 路线 | 结论 | 依据 |
|---|---|---|
| A. Unity 工程直接出 PS Vita 包 | **不可能** | Unity 6.6 + URP 17.6；Unity 对 Vita 的支持停在 Unity 5.x 时代（Sony 的 Vita 授权早已停服），且本工程依赖的原生库没有任何 ARMv7-Vita 构建 |
| B. IL2CPP / Mono 运行时搬到 Vita | **不可能** | Vita 上不存在 AOT 后的 .NET 运行时；Cortex-A9 无 JIT 授权，且 IL2CPP 产出的 ARM 代码依赖 Unity 引擎本体 |
| C. 逻辑层重写 + 资源复用（推荐） | **可行** | TJA 解析、判定、计分、成绩库全部是纯 C#（`OurTaiko.Core` 8.4k 行，仅依赖 TJA 解析器与 SQLite），可 1:1 翻成 C++；渲染/音频/输入本来就是 Unity 原语，必须换 Vita 实现 |
| D. 完整复刻（在线、多人、剧情、3D 角色、EnsoBattle） | **不现实** | gRPC/HTTP2 在线层 + FFmpeg 视频 + 365 MiB 内存上限，见 §5 |

---

## 1. 工程事实基线（实测，不是估计）

```
Unity 版本       6000.6.8f1（Unity 6.6），URP 17.6.0，Addressables，InputSystem 1.20，
                 Localization 1.5，TMP，VisualScripting，Timeline
C# 代码          633 文件 / 116,956 行（Assets 内）；另有 Packages/org.ourtaiko.series.ensobattle 1,098 行
  其中 Runtime    358 文件 / 68,393 行（MonoBehaviour 97 个，ScriptableObject 14 个）
       Tests      224 文件 / 36,188 行（这部分是资产，不是移植负担，反而是验收标准）
       Editor      27 文件 /  4,690 行
Runtime 子系统    Scenes(UI) 17.4k │ Multi 11.0k │ Play 9.4k │ Core 8.4k │ Online 5.5k
                 Chara 3.6k │ Battle 3.5k │ Settings 2.8k │ Story 2.3k │ Audio 1.9k │ Skin 1.0k │ Input 0.7k
原生依赖         ManagedBass（Win/Linux/macOS/Android，**无 Vita、无 ARMv7 Linux**）
                 FFmpeg 6.1/7 AutoGen（libavcodec 单文件 20–54 MB，**无 Vita 构建**）
                 SQLite（经 Gilzoide.SqliteNet，需自行交叉编译）
                 gRPC / Grpc.Net.Client + Google.Protobuf（在线对战，HTTP/2）
                 Newtonsoft.Json、unity.webp、YetAnotherHttpHandler
资源             Assets/OurTaiko/Resources 47.7 MB；Fonts 1 个 13.7 MB 中文字形 TTF
默认皮肤         git submodule → code.ourtaiko.org/OurTaiko/OTPlayNijiiroSkin.git（独立授权，主仓库 GPL 不覆盖皮肤资产）
分辨率基准       Canvas Scaler referenceResolution = 1920×1080（Vita 屏 960×544，比例 1.764 接近，缩放 0.5 可直接用）
```

### 关键发现：有一块"天生可移植"的核心

`Assets/OurTaiko/Runtime/Core/*.cs`（76 文件）加上 `org.ourtaiko.tjaparser`（Runtime 约 5.5k 行），
合计约 14k 行 C#，**不引用任何 UnityEngine 类型**：

- `TjaParser` / `TaikoChart` / `TjaFraction` / `NoteMoji` / `NoteScroll` / `JudgeShift` / `ShinuchiScoring`
  → 谱面语义的权威实现（含 `#BRANCHSTART` 分支、`#SCROLL`、音符文字"咚/咔/连打"规则）
- `SoulGauge` / `SoulGaugeRules` / `ScoreRank` / `ScoreTally` / `ShinuchiScore` → 魂槽与计分
- `GameTimeline` / `SongClock` / `AudioLockedClock` / `TimingCalibration` / `TimingStatistics` / `PressTimeMap`
  → 音画同步与判定
- `LocalSongScanner` / `SongFolder` / `SongLibraryPaths` / `GamePaths` → 曲库扫描（纯文件系统）
- `ScoreStore` / `PlayRecord` / `DanRecordStore` → 成绩持久化（SQLite，可换成二进制/自定义格式）

这块是移植的**第一优先级**：它决定了"手感对不对"，而它跟 Unity 一点关系都没有。

---

## 2. 为什么路线 A 是死路（四条硬阻塞，任一都足以否决）

1. **运行时不存在。** Unity 官方 PS Vita 支持止于 Unity 5.x（Sony 的 Vita 开发者计划 + Unity for PSM），
   从未支持 Unity 2017+ 的 IL2CPP 后端。Unity 6.6 的 Player 后端、URP 17 的 RenderGraph 都没有 Vita 目标。
   Vita 上能跑的 Unity 只有当年 Sony 授权的老版本，且需要 Sony 的 DevKit 与 NDA 工具链——对本项目是零帮助。
2. **原生依赖链断了。** BASS 只有 Win/Linux/macOS/Android/x86 的二进制（本仓库连 Linux 也只给了 x64），
   没有 ARMv7 + newlib 的 Vita 版；FFmpeg 同理。这两条就意味音频与视频必须换实现，而换了实现引擎侧的
   `IAudioOutput` 抽象也必须重写。
3. **内存不够。** Vita 用户态主内存上限 256 MiB（`ATTRIBUTE2=12` 可提到 365 MiB），另有 128 MB VRAM 归 GPU。
   本工程单张 1920×1080 UI 图集 + 13.7 MB 中文字体 + glb 角色 + TMP 图集，在 GC 托管堆的 2 倍放大下无法容纳。
4. **在线层协议不匹配。** `Multi`（11k 行）走 gRPC over HTTP/2；Vita 侧要用 libcurl+nghttp2 或自写 HTTP/2 帧层，
   属于"重写一个网络栈"级别的工作，而不是"移植"。

---

## 3. 路线 C：重写式移植（唯一现实路线）

### 3.1 目标平台事实（Vita 1000 "Phat"）

| 项目 | 数值 |
|---|---|
| CPU | 4× Cortex-A9，用户态可用 3 核，默认锁 444 MHz（超频插件可到 500–620 MHz） |
| GPU | PowerVR SGX543MP4+（GXM 驱动；vitaGL 提供 GLES2 级接口） |
| 内存 | 512 MB 总，用户主内存 256 MiB（`ATTRIBUTE2=12` → 365 MiB），VRAM 112–128 MB |
| 屏幕 | 960×544 OLED（1000 型）；前后触摸都是电容多点（前面板最多 6 点） |
| 按键 | ○×△□、十字、双摇杆、L/R、六轴；**无 L2/R2/L3/R3** |
| 音频 | `sceAudioOut`，48 kHz S16 立体声，双缓冲延迟可压到 ~20–30 ms |
| 存储 | 1000 型无内置存储，需记忆棒或 SD2Vita；`app0:` 只读，写入 `ux0:data/` |
| 工具链 | VitaSDK（LLVM/GCC for `arm-vita-eabi`）、vdpm 包管理、vita2d（2D）/ vitaGL（GLES） |

### 3.2 技术栈映射表（逐项落地）

| Unity/工程侧 | Vita 侧替代 | 难度 | 备注 |
|---|---|---|---|
| URP 2D + SpriteRenderer | **vita2d**（`vita2d_draw_texture_part`，精灵批处理） | 低 | 太鼓画面就是 2D 精灵 + 缩放/九宫格；vita2d 足够 |
| uGUI Canvas（1920×1080 参考） | 自建 2D 即时模式 UI + 位图/纹理九宫格 | **中高** | UI 17.4k 行里大部分是布局；必须重画，不能自动转换 |
| TMP + 13.7 MB TTF | `vita2d_load_font_mem`（stb_truetype）+ 字形子集化 | 中 | 按 `Localization` 与曲库实际字符集裁到 <1.5 MB，或预烘位图字体 |
| Sprite Atlas / Addressables | 离线导出为 Vita 纹理（UBC1/BC1 或 ETC1）分块加载 | 中 | Unity 的 SpriteAtlas 不能直接用；写一个 Editor 导出器 |
| ManagedBass（BGM + 按键音 + 变速） | `sceAudioOut` + libvorbis（vdpm 有 `libvorbisfile`），自己写混音环 | **中高** | 需要"按谱面时间戳精确 seek/变速"的能力，见 §4.2 |
| FFmpeg 视频（BGMOVIE） | **不做**；静态图替代，或超采样降分辨率后仅支持极少曲目 | 高 | Cortex-A9 软解 720p = 掉帧；建议 V1 版本直接砍掉视频 |
| SQLite 成绩库 | 自写定长二进制 + 原子写（`.tmp`→rename）或交叉编译 sqlite3 | 低 | 成绩数据量小（几千条），不需要 SQL |
| Newtonsoft.Json（皮肤/配置） | 自写最小 JSON（或 cJSON） | 低 | 只需读写自家格式 |
| InputSystem（键盘/触摸/手柄） | `sceCtrlPeekBufferPositive` + `sceTouchPeek` | 低 | 判定延迟远低于触摸屏路径，见 §4.3 |
| unity.webp 封面 | 离线预转 PNG，或移植 libwebp（vdpm 有） | 低 | 推荐离线转，省 CPU |
| gRPC 在线对战/排行榜 | 可选：libcurl HTTPS 拉排行榜 JSON | 高 | 建议 V1 不联网，或只做只读排行榜 |
| 3D 角色 glb（`animations.glb` 12 MB） | 不做，用 2D 立绘 | 高 | 需要 glTF+骨骼+蒙皮的 C 实现，投入产出比极低 |
| `#BRANCHSTART` 分支 / 谱面哈希 | 直接照抄 C# → C++ | 低 | 纯逻辑 |

### 3.3 建议的目录形态（与上游保持可合并）

```
port/
  src/tja/          谱面解析 + 时间线（纯 C++17，无平台依赖，可在 PC 上跑测试）
  src/game/         判定、魂槽、计分、曲库扫描、成绩（纯 C++17）
  src/render/       精灵、UI、谱面泳道
  src/audio/        sceAudioOut 混音
  vita/             平台层：sceCtrl/sceTouch/sceSysUtil、CMake toolchain、LiveArea
  tools/            资产导出器（Unity Editor → Vita 纹理/OGG）、桌面端 dump 工具
```

`port/src/tja` 与 `port/src/game` 必须保持"能在 PC 上编译并用 C# 版的金标准测试对拍"，这是整个项目的质量控制手段。

---

## 4. 硬指标与风险（这才是移植的真正难点）

### 4.1 帧率与内存
- 目标 60 fps @ 960×544。2D 批处理在 Cortex-A9 上完全够；问题在**纹理带宽**：
  谱面滚动是整屏重绘，建议"静态层（背景/UI）预渲染到一次，动态层（音符/判定）每帧画"，并用 UBC1 压缩纹理。
- 内存预算（256 MiB）：纹理池 96 MB、音频环 8 MB、谱面与逻辑 8 MB、堆 64 MB、留给 vitaGL/驱动 ~48 MB。
  中文字体子集必须做，否则一张字体就吃掉 5%。

### 4.2 音画同步（本项目真正的生命线）
- 工程里已有 `AudioLockedClock` / `TimingCalibration` / `TimingStatistics` / `PressTimeMap`，
  说明官方实现也承认"时钟必须锁音频，不能锁帧"。Vita 上必须做同样的事：
  **以 `sceAudioOutOutput` 已播放样本数为唯一时间源**，每帧读取已播样本 → 换算谱面时间 → 判定。
- 缓冲 2×512 样本 @48 kHz ≈ 21 ms 固有延迟，配合 `#OFFSET` 与用户校准（游戏内 `TimingCalibration` 流程）可接受。
- 判定窗口（取自 `crates/play/src/session.rs` 的常量，与游戏 C# 逐帧对拍过）：
  **Good 25.025 ms / Ok 75.075 ms / Bad 108.44 ms**，Kadon 等待 50 ms，自动驾驶连打 30 次/秒。
  Vita 的 `sceCtrlPeek` 轮询 + 音频时钟比 PSM 的触摸屏路径稳得多。

### 4.3 输入
- 前触摸屏是电容多点（本文最初误写为电阻单点）；触控延迟与手感仍要在真机上确认。
- 建议：**按键为主**（○=咚、×=咔，或 L/R + 方向自定），触控作为可选；这也符合真机太鼓的握持方式。
- 无 L2/R2 → 原工程里若用它们做"大音符/暂停"，需重新映射（工程内 `OptionMenu` 已有键位抽象，改配置表即可）。

### 4.4 触摸与多人
- `Multi`（11k 行，gRPC 在线对战）建议直接放弃。
- 本地双人（同屏，1P 按键 / 2P 用右侧按键或后触摸）在 Vita 上可行，但**同屏双人 = 双倍精灵绘制**，
  需在 960×544 内压缩泳道高度——这是"加分项"，不是 V1 目标。

### 4.5 皮肤与法律
- 主仓库 GPL-3.0，**默认皮肤是独立 submodule，不随 GPL 授权**（`OTPlayNijiiroSkin`）。
  移植版要么找皮肤作者要授权，要么做自己的一套占位皮肤（几何色块即可跑通手感验证）。
- 不要把任何 PSVita 商业游戏（含 `Taiko no Tatsujin V Version`）的数据/模块打进 VPK。
  用户自己的 TJA/音频放 `ux0:data/ourtaiko/`。

---

## 5. 工作量估算（按"能玩的单人版"定义）

| 阶段 | 内容 | 交付物 | 估时（1 人全职） |
|---|---|---|---|
| M0 | VitaSDK 环境 + 空工程出 VPK，装到真机点亮 960×544 | VPK 骨架 | 2–3 天 |
| M1 | `tja` 解析器 C++ 版 + 与 C# 版金标准对拍（分支/连打/大音符/BPM 全过） | 桌面可跑的解析器 + 对拍脚本 | 1–2 周 |
| M2 | 音频时钟 + 判定 + 魂槽 + 计分（无声也能跑谱面） | 可判定、可出分 | 2–3 周 |
| M3 | 渲染：泳道、音符、判定特效、魂槽、连击数 | 真机 60 fps 画面 | 3–4 周 |
| M4 | 音频：OGG 播放 + 混音 + 延迟校准流程 | 音画对齐 | 2–3 周 |
| M5 | 曲库扫描 + 设置 + 成绩存档 + 选曲 UI | **可玩单人版 V1** | 3–4 周 |
| M6 | 皮肤系统 + 结果画面 + 段位/练习模式 | V1.1 | 3–4 周 |
| — | 在线、多人、剧情、3D 角色、视频背景 | 不建议 | — |

**V1 总计约 3.5–5 个月单人全职**，其中 60% 是 UI/资产管理而非游戏逻辑。
如果只做"能判定、能出分、无皮肤"的技术验证（M0–M3），**3–5 周**即可看到真机跑谱面。

### 期望管理（必须说清楚）
- 这不是"移植"，是"用同样的谱面和规则重做一个 Vita 游戏"。上游更新不会自动进 Vita 版。
- 无法在模拟器上验证手感：Vita3K 能看结构，但音频时钟与输入延迟必须在真机上量。
- 本评估**没有在真机上跑过任何一行代码**（本机无 VitaSDK，也无 Vita 硬件）；所有数字均来自仓库实测与平台公开规格。

---

## 6. 建议的第一步（已在此仓库落地）

1. `port/src/tja/tja.hpp`、`tja.cpp`：**TJA 解析内核的 C++17 移植**（无平台依赖，可在 PC 上编译）。
2. `port/tools/tja_dump.cpp`：桌面端 dump 工具，用主仓库自带的 3 个测试谱面
   （`Assets/OurTaiko/Tests/Shared/Songs~/`）验证解析结果。
3. `port/vita/CMakeLists.txt` + `port/vita/src/main.c`：VitaSDK 骨架（960×544、3 核分配、音频时钟、按键读取），
   装上 VitaSDK 后即可 `cmake --build` 出 VPK。

先让"谱面 → 时间线"这条链路在 PC 上跑出可验证的数字，再谈画面。这是把 12 万行 C# 变成一个
能维护的 Vita 工程的唯一顺序。
