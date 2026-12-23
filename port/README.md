# port/ —— OurTaikoPlay 的 PS Vita 移植工作区

可行性结论见 [`../docs/PSVITA_FEASIBILITY.md`](../docs/PSVITA_FEASIBILITY.md)：
Unity 工程不能直接出 Vita 包，只能重写平台层、复用谱面与规则逻辑。

## 现状（已构建验证 / 未验证）

| 部分 | 文件 | 状态 |
|---|---|---|
| TJA 解析内核（C++17，无平台依赖） | `src/tja/tja.hpp` `.cpp` | **已在本机编译并通过 3 个官方测试谱面** |
| 桌面 dump 工具 | `tools/tja_dump.cpp` | **已构建运行**（g++ 13, C++17） |
| VitaSDK 时序实验（M0–M2） | `vita/src/main.cpp` + `vita/CMakeLists.txt` | 只写好，**本机无 VitaSDK，未编译、未上真机** |

## 1. 桌面端：验证谱面解析

```bash
cd port
g++ -std=c++17 -O2 -Wall -I src/tja -o build/tja_dump.exe tools/tja_dump.cpp src/tja/tja.cpp
./build/tja_dump.exe "../ref/OurTaikoPlay/Assets/OurTaiko/Tests/Shared/Songs~/1 TestPulse.tja" --notes
```

`../ref/OurTaikoPlay` 是上游仓库的只读副本（`git clone --depth 1`），不要在里面改东西。

### 已核对的结果（可复现）

`2 Calibration.tja`：BPM 150 → 一小节 1600 ms；22 小节 → 时长 34400 ms；
`1111`/`1110` 交替 → 77 个 Don。解析输出与之逐项一致。

`3 BranchTraining.tja`：BPM 120 → 一小节 2000 ms；两个 `#BRANCHSTART` 块取 Master 路线
（`1212` → Don/Ka 各 500 ms 交替，`3434` → 大音符），共 20 个音符，末音符 25500 ms。
解析输出与手算一致。

`1 TestPulse.tja`：五个难度（Oni/Hard/Normal/Easy/Edit）全部解析，Oni 135 音符、
Edit 133 音符，含连打与气球（`BALLOON:10,12`）。

> 与 C# 原实现（`OurTaiko.TjaParser`）的金标准对拍**尚未做**：本机只有 .NET SDK 3.1，
> TJAParser 需要更新的目标框架。M1 阶段请在装了 .NET 8+ 的机器上跑一遍
> `ref/TJAParser/dotnet~/OurTaiko.TjaParser.Tests`，把 GoldenTests 的期望值导成 JSON 再逐条比对。

### 方言映射（依据 `TJAParser/Runtime/NoteMoji.cs` 的 `NoteKind` 枚举）

```
0 空 | 1 Don | 2 Ka | 3 大Don | 4 大Ka | 5 连打 | 6 大连打 | 7 气球 | 8 长音结束 | 9 葛玉
NoteKind: Don=1, Ka=2, BigDon=3, BigKa=4, Roll=5, BigRoll=6, Balloon=7, Kusudama=9
```

`8` 与 `E` 不是音符；`8` 关闭前一个 `5/6/7/9` 长音。

## 2. Vita 端：时序实验（M0–M2）

```bash
export VITASDK=/path/to/vitasdk       # 用 vdpm 装 vita2d、libvorbis
vdpm install vita2d
cmake -S port/vita -B build/vita -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake"
cmake --build build/vita
# → build/vita/ourtaiko.vpk
```

把 `chart.tja` 放进 `ux0:data/ourtaiko/chart.tja`，程序会解析并列出各难度。
屏幕上会实时显示：

1. **音频时钟**（`sceAudioOutOutput` 成功次数 × 512 样本 / 48000 Hz）——这是唯一允许用来判定的时钟；
2. **FPS**，用于确认 960×544 的 2D 批处理是否稳在 60；
3. **按键沿相对音频时钟的偏移**（last / min / max / avg）——真机输入延迟的实际分布。

**这三个数字比任何设计文档都重要。** 先跑它，再决定 §4.2 的判定窗口是否需要调整。

## 3. 下一步（M1）

把 `src/tja` 扩展成完整语义：`#SCROLL` 的可视滚动曲线、`#BRANCHSTART` 的条件判定
（`p`/`r`/`jp`/`jg`/`jb`/`s`/`rb`）、`NoteMoji` 的「咚/咔/连打」文字规则、
`JudgeShift`、`ShinuchiScoring`。这些都只有一两百行 C#，一比一照着写即可，
验收标准就是上面对拍的 JSON。

再往后：`src/game`（判定、魂槽、计分、曲库扫描、成绩）——全部纯逻辑，可继续在 PC 上开发与测试。

---

## 4. 2026-12-13 更新：判定层改用 Rust 现成实现（`port/rust/`）

发现上游另有 [OuRustTaiko](https://github.com/OurTaiko/OuRustTaiko)：把游戏的 `PlaySession` 判定逻辑用 Rust
重写了，并用 400 张生成谱面与 C# 逐帧对拍（`crates/play/tests/against_csharp.rs`）。读后记录见
[`../docs/OURUSTTAIKO_AUDIT.md`](../docs/OURUSTTAIKO_AUDIT.md)。

Rust 官方有 PS Vita 目标 `armv7-sony-vita-newlibeabihf`（Tier 3），而 `ourtaiko-play` + `ourtaiko-tjaparser`
实测**没有用到任何平台 API**（无 fs/thread/net/process，只需 `HashMap` + `serde_json` + 纯 Rust 数学库），
所以判定与读谱可以编译成 `staticlib` 直接给 C 主程序调用：

```
port/rust/Cargo.toml         crate-type = ["staticlib", "rlib"]
port/rust/src/lib.rs         extern "C" 门面：ot_load / ot_play / ot_advance / ot_hit / ot_summary / …
port/rust/include/ourtaiko_core.h   上面这些函数的 C 头文件
```

`port/src/tja/`（手写 C++）从此定位为**桌面端快速比对工具**，判定与读谱的权威实现以 Rust 那套为准
（它和游戏 C# 对拍过，手写版没有）。

> 状态：`port/rust/` **尚未编译**——这台机器没有 rustc/cargo，也没有 VitaSDK。
> 第一步是在 Linux/WSL2 上装 nightly + `rust-src` + VITASDK，然后：
> `cargo build -Z build-std=std,panic_abort --target=armv7-sony-vita-newlibeabihf --release`
> 只要能编过，就说明 Tier 3 这条路通；跑不起来多半是 newlib 初始化或 `panic_abort` 配置问题。

---

## 5. 方案已定：Rust 判定静态库 + C++（vita2d）外壳

Linux 方给的两个选项（全 Rust 基座 / 混合）取舍见 [`../docs/OPTION_DECISION.md`](../docs/OPTION_DECISION.md)。
一句话：**`src/` 那 2,000 多行表现层两个方案都得新写**（`player.rs` 18 处 gpui、`main.rs` 9 处、
`backdrop`/`skin` 各 3–4 处，只有 `effects.rs` 272 行零耦合），所以"全 Rust 更统一"省下的只有 400–900 行，
却要把整个工程压到一条 Tier 3 工具链上、且真机 panic 无回溯。选混合，把 Rust 关在 C ABI 后面。

FFI 纪律：**不把 `TaikoChart` 镜像到 C 侧**。C 只问"这一时刻判了什么"和"这一时刻画哪些音符、画在哪"：

```
ot_advance(session, time, auto, OtJudged*, cap)       每帧推进判定
ot_hit(session, ka, time, &judgment, OtJudged*, cap)  一次按键
ot_visible(session, time, travel, OtVisible*, cap)    可见音符 + 屏幕距离（#SCROLL / BM-HB 时钟全在 Rust）
ot_summary / ot_bpm_at / ot_gogo_at / ot_face_at      显示用
```

## 6. 先跑这个：`port/spike/`（无画面 de-risk）

两个方案都卡在同一个前提上——**Rust 核心能不能编到 Vita 目标、在 Cortex-A9 上跑得动**。
`port/spike/` 就是回答它的最小工程：读 `ux0:data/ourtaiko/chart.tja`、自动驾驶跑完整首、打表。

```bash
# 1) 编 Rust 核心（Linux/WSL2，需 nightly + rust-src + VITASDK）
cd port/rust
cargo build -Z build-std=std,panic_abort --target=armv7-sony-vita-newlibeabihf --release
# 2) 编 spike 并打包
cmake -S port/spike -B build/spike -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake"
cmake --build build/spike        # → build/spike/ourtaiko_spike.vpk
```

屏幕上和 `ux0:data/ourtaiko/selftest.txt` 里会给出：

| 指标 | 合格线 |
|---|---|
| `parse`（整首 TJA 解析 + 内容哈希） | < 500 ms（一次性） |
| `advance`（每帧判定） | **平均 < 200 µs，最坏 < 2 ms** |
| `hit`（一次按键） | < 20 µs |
| `judged` 计数 | 与桌面 `cargo test -p ourtaiko-play` 的总数一致 |

`advance` 超线就说明判定循环要改成"只处理时间窗口内的音符"（`crates/play` 已有 pending 索引，通常不会超）。

---

## 7. S1 界面切片：绘制后端已经二分，主机预览跑通了

范围决策见 [`../docs/SCOPE_PLAN.md`](../docs/SCOPE_PLAN.md)：**做选项 1（界面切片）**，但把"选歌"降级为极简列表，
并把"可主机预览"落实成结构——绘制被切成**与平台无关的 draw list + 两个后端**：

```
port/src/render/draw_list.h   OtDrawList：只产出轴对齐纹理四边形（纯色矩形 = 1×1 白纹理，文字 = 字体图集四边形）
port/src/render/draw_list.c   按纹理分批；换纹理/换裁剪区就 flush；dl->draws 是"绘制调用数"预算计数器
port/src/render/backend_soft.c 桌面软件光栅器（RGBA8 + 自写 PNG 编码），用于预览与逐像素比对
port/tools/render_test.c      用同一套 layout 数字画一张 960×544 的演奏画面
```

已在本机验证（gcc 13.1，纯 C11，无第三方库）：

```bash
cd port
gcc -std=c11 -O2 -Isrc/render -o build/render_test.exe \
    src/render/draw_list.c src/render/backend_soft.c tools/render_test.c -lm
./build/render_test.exe build/frame.png      # → 960x544, 41 quads, 13 batches
```

![S1 主机预览](build/frame.png)

它证明了三件事：layout 代码不碰任何平台 API；`judge X=618`、`NOTE_HALF_WIDTH=96`、`travel=1302`
这些数字是从谱面模型来的（以后换成 `ot_travel_default()` 等 FFI）；同一张图在桌面和真机上可以逐像素比对。

**顺带学到的**：41 个四边形花了 13 个批次，因为换纹理就 flush。所以 scene 代码要按纹理分组绘制
（同一图集的元素连着画），否则真机上绘制调用会超预算——这条现在就有计数器盯着（`dl.draws`）。

`backend_vita2d.c` 只要实现同一张 vtable（`texture_upload` / `set_scissor` / `batch`），
layout 代码一行不改就能上真机。




---

## 8. 2026-12-21��`port/app/` �� ��ʵƤ���زİ棨OurTaikoPlay ��۸��̣�

`port/app/` ���µĽ���汾����Ҫ���� `port/vita`��ֻ��ʱ����������Ϸ���档������
**OTPlayNijiiroSkin**��OurTaikoPlay �� DefaultSkin submodule��commit `4f9d7bb`������ʵ PNG �� OGG��
�� 1920��1080 ��Ƹ����� 0.5 ���� 960��544����ϸ���ռ� [`../docs/SKIN_RECREATION.md`](../docs/SKIN_RECREATION.md)��
Ԥ��ͼ�� `docs/screens/`��

```powershell
cmake -S port/app -B C:/Temp/otpv-vita -G Ninja -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_TOOLCHAIN_FILE="$env:VITASDK/share/vita.toolchain.cmake" ^
      -DOTPV_SKIN_DIR=C:/Temp/OTPlayNijiiroSkin/Graphics ^
      -DOTPV_SOUND_DIR=C:/Temp/OTPlayNijiiroSkin/Sounds
cmake --build C:/Temp/otpv-vita        # �� dist/OurTaikoPlayV.vpk��Լ 25 MB��
```

������Ԥ��������Ҫ VitaSDK����

```bash
gcc -std=c11 -O2 -w -I port/app/src -I port/src/tja -c port/app/src/game.c
gcc -std=c11 -O2 -w -I port/app/src -I port/src/tja -c port/app/src/gfx_soft.c
gcc -std=c11 -O2 -w -I port/app/src -I port/src/tja -c port/app/src/skin.c
gcc -std=c11 -O2 -w -I port/app/src -I port/src/tja -c port/app/src/main_host.c
g++ -std=c++17 -O2 -w -I port/app/src -I port/src/tja -c port/app/src/songlib.cpp
g++ -std=c++17 -O2 -w -I port/src/tja -c port/src/tja/tja.cpp
g++ -o preview.exe *.o -lm
./preview.exe . C:/Temp/OTPlayNijiiroSkin/Graphics
```

**ע��**��`port/rust/`��Rust �ж����ģ��� 2026-12-21 ���� D ��ʱɾ���� `target/`�����ؽ�����
�� `port/vita`��`port/spike` �ľɹ���Ŀ¼Ҳ��ɾ������ǰ������ `port/app/`��C + ��ʵƤ������
