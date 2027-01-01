<div align="center">
  <img src="docs/icon.png" width="128" alt="OurTaikoPlayV">
  <h1>OurTaikoPlayV</h1>
</div>

把 PC 版 [OurTaikoPlay](https://github.com/OurTaiko/OurTaikoPlay)（Unity / C#）移植到 **PS Vita 1000**
的原生重写工程：用 C / C++ 重写平台层与渲染器，直接复用原版的 TJA 谱面解析、素材（皮肤图片、
`.otanim` 舞台动画、GLB 模型）和规则数据，在 VitaSDK（GCC 15.2）下构建 `OurTaikoPlayV.vpk`。

> 上游工程是只读参考，不随本仓库分发（见 `.gitignore` 里的 `/ref/`）。上游为 GPL-3.0，本移植同样
> 以 GPL-3.0 发布（见 `LICENSE`）；所有素材、谱面、角色与画面版权归原项目及其作者所有。

## 已实现

- **完整流程**：Entry（含扫码登录、游戏设置）→ 歌曲选择（搜索、触摸滑动）→ 演奏（Loading 幕布、暂停菜单）→ 结算（评级、真打/达人、
  ScoreRank 入场、结算演出；单击屏幕任意处继续，左右滑动翻页）。
- **演奏**：TJA 解析（`port/src/tja`，C++17 无平台依赖）、音符 / 连打 / 气球 / 大玉 / 分支谱面、
  灵魂槽与 Shinuchi 计分、判定、连击、分数、早/晚显示、Modifier 徽章、Drumroll 计数、
  SoulGauge 的 CellFade / Rainbow / GaugeHitEffect / GOGO 火等效果。
- **3D Don**：`cos/0.glb` 的 1849 顶点蒙皮 + 19 段演奏动作（`don_bake.py` 烘成 60 fps 蒙皮矩阵），
  实现 `Chara3D` 的动作状态机与 `DonLaneDriver` 的 GOGO / 满槽 / 过线 / Miss / 连击 /
  气球 / 大玉 反应；入口、选曲、结算也用它。CPU 蒙皮，画进带深度测试和 4 倍采样的离屏目标。
- **舞台与 HUD**：`.otanim`（`otanim.c`）子帧插值、Header / Scene / Clear / Footer / Crowd /
  Renda / Dancers 等阶段动画；演奏页各视图基本按上游 prefab / 动画曲线逐项复刻。
- **在线曲库**：列出、试听、下载并演奏 net.ourtaiko.org 的谱面；下载过的可以离线试听和演奏。
- **设置**：按键绑定、操作类型（官方 PS Vita 版的 A 至 F，加上默认的类型 G：按键同 B，摇杆同 D）、偏移与自定义判定、触屏鼓、分组音量、21 组音色、默认演奏选项等，结构与文字按上游的设置面板。
- **输入 / 音频**：Vita 按键、摇杆（演奏时每推一次算一击，菜单里两个摇杆都同方向键）与触摸（演奏界面默认显示触屏鼓：鼓面内为咚、其余各处为咔，左右以屏幕中线分；
  可在设置里关闭、移到左右两角或调整大小，自动演奏时不显示）、OGG（vorbisfile）播放与时钟同步、`don`/`ka` 等音效。

详细逐轮保真记录（含上游源码依据、对比截图、测试结果与 VPK 快照）见
[`docs/pc28/README.md`](docs/pc28/README.md)，当前任务清单见
[`docs/TODO_CURRENT.md`](docs/TODO_CURRENT.md)。

## 目录

| 路径 | 内容 |
|---|---|
| `port/app` | Vita 应用：`src/`（game、gfx_vita2d / gfx_soft、stage、otanim、don3d、audio、skin 等）、`assets/`（选择画面图集）、`CMakeLists.txt`、`../vita` 的 `sce_sys` |
| `port/src/tja` | TJA 谱面解析核心（C++17） |
| `port/tools` | 构建期预处理：`optimize_assets.py`（皮肤 / 动画 staging）、`don_bake.py`（3D Don 烘焙）、`hint_icons.py`（自绘 PSV 按键图标）、`pad_diagram.py`（自绘操作类型示意图）、`curtain_bake.py` / `curtain_check.py`（加载过场的图，以及与上游逐帧对比）、`title_bake.py`（标题页的启动画面、贡献者头像与名单）、`make_fonts.py`（字体转换）、`nameplate_fetch.py`（从 net.ourtaiko.org 取空白命名牌的素材）、`make_livearea.py` / `check_livearea.py`（由上游图标画出应用图标、LiveArea 与启动画面，以及检查它们能否在真机安装）、`pad_diagram.py`（操作类型页的主机示意图，结果随源码提交，改了再跑）、`pack_pictures.py`（打包时把皮肤图片合成 `pictures.pak`，由 CMake 调用）、`preview.ps1`（主机 960×544 截图回归） |
| `port/tests`、`port/vita`、`port/rust`、`port/spike` | 解析测试、早期 VitaSDK 实验、spike 代码 |
| `docs` | 各轮移植记录、可行性报告、对比截图（`screens/`、`pc22` … `pc28`） |
| `tools` | 一次性分析 / 复现脚本（谱面、素材、二进制分析） |

## 构建

前置：VitaSDK（`VITASDK` 环境变量）、CMake、Ninja、Python 3 + Pillow / NumPy / fontTools，以及上游工程
（含皮肤子模块与 LFS 文件，默认放在 `ref/OurTaikoPlay`）：

```bash
git clone --recurse-submodules https://github.com/OurTaiko/OurTaikoPlay.git ref/OurTaikoPlay
git -C ref/OurTaikoPlay lfs pull
git -C ref/OurTaikoPlay submodule foreach --recursive "git lfs pull"
vdpm install libvita2d libvorbis libogg freetype libpng libjpeg-turbo zlib bzip2 curl openssl-1.1.1 zstd
```

素材和构建产物都写到 `build/`（已被 git 忽略）。上游或素材放在别处时，设置环境变量
`OTPV_UPSTREAM` / `OTPV_ASSETS`，并给 CMake 传 `-DOTPV_SKIN_DIR` 等参数。

### macOS / Linux

```bash
port/scripts/build.sh            # 首次会自动准备素材；加 --assets 可强制重做
```

产物是 `build/vita/OurTaikoPlayV.vpk`。VitaSDK 默认取 `~/vitasdk`，Python 依赖与 CMake 装在 `build/venv`。
在 Vita3K 里运行和计时用 `port/scripts/run-vita3k.sh`，见 [`docs/BUILD_ENV.md`](docs/BUILD_ENV.md) 第 7 节。

### Windows

```powershell
# 1. 字体，以及皮肤、.otanim 舞台素材的 staging
python port/tools/make_fonts.py
python port/tools/optimize_assets.py --skin ref/OurTaikoPlay/Assets/OurTaiko/DefaultSkin/Graphics `
    --stage ref/OurTaikoPlay/Assets/OurTaiko/Resources/Stage --fonts build/fonts --out build/assets

# 2. 加载过场的图、3D Don（重跑 optimize_assets 后仍需再跑一次）
python port/tools/curtain_bake.py --skin ref/OurTaikoPlay/Assets/OurTaiko/DefaultSkin/Graphics --out build/assets
python port/tools/don_bake.py
python port/tools/select_bake.py --skin ref/OurTaikoPlay/Assets/OurTaiko/DefaultSkin/Graphics --out build/assets

#    按键提示的图标（本项目自绘）
python port/tools/hint_icons.py --out build/assets

#    标题页的启动画面（取自 port/vita/sce_sys/pic0.png）、贡献者头像和名单（取自上游的 Contributors.json），两者更新后重跑即可
python port/tools/title_bake.py --font build/assets/fonts/ui.ttf --out build/assets

#    命名牌素材（需要联网；没有它也能构建，主机联网后才会显示命名牌）
python port/tools/nameplate_fetch.py --out build/assets/plate

# 3. 配置并构建 VPK（仓库路径不要带空格，VitaSDK 的打包宏会按空格切开）
$env:PATH = "<cmake bin>;$env:VITASDK\bin;$env:PATH"
cmake -S port/app -B build/vita -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-fno-inline-functions
cmake --build build/vita
# 产物：build/vita/OurTaikoPlayV.vpk（安装到 ux0:app/OTPV00002）
# 配置时会用 Python 打包图片；默认的 Python 没有 Pillow 时加 -DPython3_EXECUTABLE=<python.exe>
```

主机回归（不依赖 Vita）：Linux / macOS 用 `port/scripts/preview.sh [输出目录] [Songs 目录]`，单元测试用 `port/scripts/test.sh [测试名…]`；Windows 用 `powershell -ExecutionPolicy Bypass -File port/tools/preview.ps1 -Out <输出目录> -Songs <Songs 目录>`，
会把 Entry / Select / Play / Ending / Result 截成 960×544 PNG，并跑 AUTO 全曲校验
（当前基准：`good=456 ok=0 bad=0 rolls=87 max_combo=456 score=1002780`，`Result -> wheel OK`）。

## 已知限制

- 没有双人模式（PS Vita 不适合，已决定不做）；没有对战、故事模式。
- 段位道场：本地段位放在 `songs/Dan/*.otdan.json`；段位成绩上传还没有用真实账号验证过。
- 不播放背景影片（已决定不做）。成绩上传和投票还没有用真实账号验证过。
- 登录只能扫二维码：在登录面板选「登录其他账号」，用手机扫主机屏幕上的二维码，在打开的网页上核对验证码并确认。
  密码只在账号中心的网页上输入，不经过主机。选「保存」时，主机只保存登录凭据（`account.dat`，加密），之后直接选这个账号，不用再扫；登录过期了才要重新扫。
  还没有用真实账号在真机上走完。
- 界面支持简体中文、English、日本語，跟随主机语言，可在「画面」页更改；译文见 `port/app/i18n`。演奏和结算里的日文美术字与原版一样不翻译。
- 设置里没有：皮肤包、轨道不透明度、自动偏移、响度均衡、输出设备。
- 反馈问题时请附上真机的 `ux0:data/ourtaiko/log.txt`（上一次运行的是 `log_old.txt`）。

## 致谢

- [OurTaikoPlay](https://github.com/OurTaiko/OurTaikoPlay)（GPL-3.0）：原始游戏、解析器、素材与设计；本移植的应用图标、LiveArea 与启动画面也用它的图标绘制。
- [TJAParser](https://github.com/MajdataPlay/TJAParser) / MajdataPlay、YataiDON 等原项目作者。
- VitaSDK、vita2d、stb、vorbis 等开源依赖。

## 维护者

- Taichenko ([@Taichenko](https://github.com/Taichenko))

