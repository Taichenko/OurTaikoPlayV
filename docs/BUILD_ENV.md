# 移植应该在 Linux 还是 Windows 上做

结论先说：**两个都要，但重心在 Linux；Windows 只负责三件它不可替代的事。**

| 工作 | 环境 | 理由 |
|---|---|---|
| 编译 VPK、交叉编译依赖、写 CMake/toolchain | **Linux（WSL2 + Ubuntu）** | VitaSDK 的官方推荐路径；社区移植项目全部走 WSL/原生 Linux；Windows 侧只有 MSYS2 这条次选路线 |
| Unity 6.6 打开上游工程、导出图集/字体子集/皮肤 | **Windows** | 工程本身就是 Windows 侧产物（`.vscode`、`fastlane`、Unity 6.6 编辑器）；Unity 有 Linux 版，但没必要为此把 30 GB 工程搬两次 |
| Vita3K 冒烟 + 真机 FTP 部署 | **Windows** | Vita3K 的 Windows 构建最成熟；WSL2 的 NAT 让"从 Linux 连局域网 FTP"白受罪，用 Windows 侧 `curl` 直接推 |
| 纯逻辑段（`src/tja`、`src/game`）开发与单测 | 任意 | 无平台依赖；本仓库现在就是在这台 Windows 上用 MinGW g++ 13.1 编译验证的 |

---

## 1. 为什么构建侧必须偏 Linux

- **VDPM 官方指引**：Linux/macOS 是一等公民；Windows 只给 MSYS2 分支（"For older versions of Windows, you should use msys2"），
  见 [vdpm README](https://github.com/vitasdk/vdpm)。
- **社区移植项目的统一做法**：[GreenVita](https://github.com/Day-OS/green-vita) 写得很直接——
  "On Windows, VitaSDK recommends following the Linux instructions through WSL2. MSYS2 is also supported by VDPM, but WSL2 is the simpler route."；
  [Moonlight Vita](https://github.com/xyzz/vita-moonlight) 补充两条硬要求：
  &#32; **不要在 WSL 里复用 Windows 的 VitaSDK 安装**、**仓库放在 WSL 的文件系统里**（不要放 `/mnt/c`、`/mnt/d`）。
  [EQVita](https://github.com/shev0k/EQVita)、[UE1](https://github.com/BSzili/UE1) 同样是 "Linux or WSL"。
- **构建速度**：VitaSDK 的 `vdpm` 要从源码编一堆库；源码放在 `/mnt/d`（9p 跨文件系统）时，大量小文件的构建会慢好几倍。
- **大小写与换行**：Linux 区分大小写、LF 换行，能当场暴露 `#include "Tja.hpp"` 这类在 Windows 上被掩盖的错误。
  上游仓库的 `.gitattributes` 只给 `unity-json`/`unity-yaml` 定了 `eol=lf`，`.cpp/.h/.sh` 没定 →
  **WSL 里 `git config core.autocrlf input`**，别让 CRLF 进 shell 脚本。
- **git-lfs**：上游有 LFS 规则（首次克隆拉过 275 MB 的 LFS 对象）。
  Linux 侧先 `sudo apt install git-lfs && git lfs install`，否则源码树里是一堆指针文件。

## 2. 为什么资产侧留在 Windows

- 上游工程是 Unity **6000.6.8f1 + URP 17.6**，打开就要几十 GB 的 `Library/`。
  你要做的是"导出器"：SpriteAtlas → Vita 纹理（UBC1/BC1 或 ETC1）、TTF → 字形子集、皮肤 → 分块图。
  Unity Editor 在哪台机器上都行，但这台机器上已经躺着 597 MB 的仓库副本，别来回搬。
- Vita3K 在 Windows 上是最省事的冒烟环境（需要 VC++ 2015-2022 运行库 + OpenGL 4.4/Vulkan 显卡驱动，
  见 [Vita3K quickstart](https://vita3k.org/zh-Hant/quickstart.html)）。但它**不能**用来验证音频时钟与输入延迟，
  也不能证明内存预算够——那两项必须真机。

## 3. 这台机器现在缺什么（实测）

```
CPU/内存      AMD Ryzen 9 8940HX / 15.2 GB          ✔ 够
虚拟化        VirtualizationFirmwareEnabled = True   ✔ WSL2 前提满足
WSL           未安装（只有 wsl.exe 帮助输出）
Docker        未安装
cmake         未安装          ninja: 有          bash: 没有
MinGW g++     13.1 (Strawberry)  ✔ 现在编译 tja_dump 用的就是它
ssh/scp       Windows OpenSSH 自带 ✔
磁盘          C: 530.9 GB 总 / 5.6 GB 空
              D: 399.9 GB 总 / 16.2 GB 空
              E: 938.7 GB 总 / 25.7 GB 空
```

**磁盘才是真正的拦路虎**，不是操作系统：

| 项目 | 需要 |
|---|---|
| Unity 6.6 编辑器 | ~15 GB |
| 上游工程 `Library/`（编辑器打开后生成） | 10–20 GB |
| VitaSDK（含 vdpm 编出来的库） | 1.5–2 GB |
| WSL2 Ubuntu（ext4 vhdx）+ 源码 | 5–10 GB |
| Vita3K + 固件 | ~0.5 GB |
| 合计 | **35–50 GB，建议留 100 GB 余量** |

现在三块盘加起来只有约 47 GB 空闲。所以顺序是：**先腾空间（或接一块外置 SSD），再谈工具链。**

## 4. 落地步骤

### 4.1 Windows 侧（现在就能做）

```powershell
# 1) 装 WSL2 + Ubuntu（管理员 PowerShell，装完重启）
wsl --install -d Ubuntu-24.04
# 2) 装 Vita3K 与 Unity 6.6（如果要做资产导出）
# 3) 真机部署脚本已备好：
pwsh -File port/scripts/deploy-vita.ps1 -VitaIp 192.168.1.50 -Vpk build/vita/ourtaiko.vpk
```

### 4.2 WSL2 / Ubuntu 侧

```bash
bash port/scripts/setup-wsl-ubuntu.sh     # 装 apt 依赖 + vdpm + vita2d，写出 ~/.vitarc
source ~/.vitarc
```

源码放在 ext4 上（**不要**放在 `/mnt/d/OurTaikoPlayV`）：

```bash
mkdir -p ~/src && cd ~/src
git clone https://github.com/OurTaiko/OurTaikoPlay.git ref        # 需要 git-lfs
git clone <你的移植仓库> ourtaiko-vita                             # 或从 Windows 侧 push 过来
cd ourtaiko-vita
git config core.autocrlf input
```

构建：

```bash
cmake -S port/vita -B build/vita -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake"
cmake --build build/vita -j
# → build/vita/ourtaiko.vpk，用 4.1 的脚本推到 ux0:，再在 VitaShell 里安装
```

### 4.3 日常循环（混合工作流）

```
Windows: 改代码（VS Code / Rider）──git push──▶ WSL2: cmake --build ──▶ ourtaiko.vpk
                                                                        │
Windows: curl 推到 ux0: ◀──────────────────────────────────────────────┘
        → VitaShell 安装 → 真机看 960×544 画面 + 音频时钟 + 按键延迟
```

## 5. 如果你只有一台机器、且不想折腾

- **只做重写、不做 Unity 资产导出**（纹理/音频从上游 release 或自己的脚本产出）→ **纯 Linux 单系统最省事**，
  VitaSDK 原生安装，没有任何 Windows 相关的坑。
- **要做 Unity 资产导出** → 就用本机这套 Windows + WSL2 混合，别双系统。
- **想最省心又要真机**：WSL2 构建 + Windows 部署，这套组合是社区移植项目的默认形态。

## 6. 需要你自己确认的外部条件

- Vita 1000 已破解（HENkaku/Ensō），并且 `vitacompanion` 或 VitaShell 的 FTP（1337）能连上；
  1000 型没有内置存储，必须插记忆棒或 SD2Vita。
- Vita3K 只做结构冒烟：**它不能证明音频时钟精度与输入延迟**，这两项必须在真机上量（见 `port/vita/src/main.cpp` 的屏显）。
- 本文件里的路径与包名按当前 VitaSDK 系列写；`vdpm list` 才是准的，包名对不上就按它的输出来。

## 7. macOS（2026-12-23 起实际使用的环境）

- 依赖：`vdpm install libvita2d libvorbis libogg freetype libpng libjpeg-turbo zlib bzip2 curl openssl-1.1.1 zstd`。
  少了 curl 或 openssl 就链接不过。Windows 的主机预览用 `net_none.cpp` 代替联网部分。
- `port/scripts/build.sh` 产出 `build/vita/OurTaikoPlayV.vpk`；`OTPV_BENCH=1` 时产出 `build/bench-vita/OurTaikoPlayV.vpk`，带自动操作和计时。
- HTTPS 根证书在 `port/app/assets/cacert.pem`，用 `port/tools/make_cacert.py` 从 certifi 重做。
- Vita3K：官方 `macos-arm64-latest.dmg` 里的 `Vita3K.app` 放到 `build/vita3k/`（不进 git），先单独启动一次。

```bash
port/scripts/run-vita3k.sh                      # 正常玩
port/scripts/run-vita3k.sh --bench <脚本> 280   # 自动操作；日志和窗口照片在 build/bench
```

- 脚本格式见 `port/app/src/bench_vita.h`，例子是 `port/tools/bench_play.txt`（Entry → 选曲 → 难度 → 演奏 → 结算）。拍窗口需要给终端“屏幕录制”权限。
- `--slow` 只用能效核，CPU 速度接近 Vita；这时只看 CPU 时间，不看帧率。

### Linux（没有显示器和 GPU 也行）

同一个脚本。`--bench` 在 Xvfb 里用 Mesa 的 lavapipe（Vulkan 软件渲染）跑，用来检查主机预览覆盖不到的代码
（`gfx_vita2d.c`、`main_vita.c`、`audio_vita.c`）。不需要索尼的固件：游戏只用到 Vita3K 自己实现的模块。

```bash
apt-get install xvfb xdotool mesa-vulkan-drivers
OTPV_BENCH=1 port/scripts/build.sh
port/scripts/run-vita3k.sh --bench port/tools/bench_play.txt
port/scripts/run-vita3k.sh --vpk <别处的 bench 包> --out <目录> --bench <脚本> 600
```

- 官方 AppImage 第一次运行时自动下载并解开到 `~/.local/share/otpv-vita3k`。
- 输出目录里有截图（游戏自己存的画面）、`log.txt`（游戏的日志）、`vita3k.log`、`emulator.txt`、`sound.wav`（游戏放出的全部声音）；
  超时的话还有 `last.png`。脚本没有走到 `quit`、游戏崩溃或 `until` 等不到时返回非 0。
- 每次运行用一张临时的“存储卡”，互不影响，可以同时跑几个；`--songs`、`--data` 放进歌曲和 `settings.txt` 等。
- `note xdotool …` 在模拟器窗口上动鼠标和键盘，由 `main_vita.c` 当成真的触摸、摇杆、按键读进来。
- 帧率（空闲的 4 核机器上约 10～50，机器忙时个位数）与主机无关。脚本里的等待因此最好写成 `500ms` 这样的游戏时间，而不是帧数。
- `emulator.txt` 里成片的 `Unhandled SIGSEGV` 是 Vita3K 跟踪内存写入的方式，不是崩溃。

## 8. 应用图标、LiveArea 与启动画面

`port/vita/sce_sys` 里的图由 `port/tools/make_livearea.py` 用上游的图标（`Assets/OurTaiko/Branding/AppIcon.png`）画出，
已提交在仓库里，构建时不需要重画。LiveArea 按瑞士国际主义风格排版：米白、橙、黑三色，三栏网格（启动门占中栏），圆弧以启动门为圆心逐圈加倍变粗，
文字左对齐，用 `port/tools/fonts` 里的 Inter（SIL OFL，许可证在旁边）。图标不按边框居中，而按 `BALANCE` 作视觉居中。改了样式才运行：

```bash
build/venv/bin/python port/tools/make_livearea.py --preview build/livearea.png   # 顺带拼一张主机上的样子
build/venv/bin/python port/tools/check_livearea.py                               # 只检查
```

| 文件 | 尺寸 | 用处 |
|---|---|---|
| `icon0.png` | 128×128 | 主屏幕的泡泡，主机把它切成圆形 |
| `pic0.png` | 960×544 | 启动时的全屏画面，到程序画出第一帧为止 |
| `livearea/contents/bg.png` | 840×500 | LiveArea 背景；启动门盖住 (280,139)–(560,297) |
| `livearea/contents/startup.png` | 280×158 | 启动门；“开始”按钮盖住底部约 40 像素。打开后它会放大，快铺满屏幕时瞬间切换成 `pic0.png`，所以两张是同一构图（脚本的 `opening`），标题页也从黑底开始 |

真机的安装程序只收 8 位索引色、非隔行的 PNG，尺寸必须准确，除 `startup.png` 外不能带透明，否则在 99% 左右报 `0x8010113D`；
Vita3K 不检查。`template.xml` 的根元素要写 `format-ver="01.00" content-rev="1"`，否则报 `0x80104004`。
