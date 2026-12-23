# OuRustTaiko 读后记录（以及它如何改变 Vita 移植方案）

仓库：<https://github.com/OurTaiko/OuRustTaiko>
读出时间：2026-12-13
实测：`git clone --depth 1` → `D:\OurTaikoPlayV\ref\OuRustTaiko`（217 KB，1 个提交 `4d7c0ea`，仓库创建于 2026-12-12 22:49Z，即 1 天前）
连带：`ref\TJAParser-Rust`（`7e9c001`，纯 Rust 的 TJA 解析器）

---

## 1. 它是什么

> "OurTaikoView（内嵌谱面播放器，现行版本是 Unity WebGL 的 `OurTaikoView_Web`）的 Rust 版本，界面用 gpui。"

也就是说：**它不是游戏，是一个读 TJA + 音频、按 OurTaikoPlay 的画面与判定演奏的播放器／播放器组件**，
自带 `--auto`（自动驾驶）、`--replay`（回放）和 `--bench`（帧时间统计），同时出桌面版与 Web 版（wasm + WebGPU/WebGL2）。
原名 `OurTaikoView_Rust`，一天前改名成 `OuRustTaiko`。

**关键点：它把《游戏》的两块最难的纯逻辑用 Rust 重新实现并用 C# 逐帧对拍验证了。**

## 2. 结构（实测 LOC）

```
src/                       约 3,660 行   播放器本体：gpui 界面 + 舞台 + 特效 + 皮肤 + 音频
  player.rs      1,591     谱面、时钟、绘制、帧时间
  backdrop.rs      667     读游戏的 .otanim 舞台（背景、舞者）
  skin.rs          343     皮肤图片与字体
  main.rs          313     入口与命令行选项
  effects.rs       272     命中动画、气球、彩球
  audio_web/audio  290     Web Audio / rodio
  bridge/touch     185     iframe postMessage 协议、网页触屏

crates/play/       1,296 行   判定核心：PlaySession 的 Rust 重写（session 802 / gauge 107 / record 91 / lib 77）
crates/tjaparser/   ~990 行   只为测试：把 C# 的 TJAParser 与游戏 PlaySession 经 NativeAOT 包成 Rust 接口
dotnet/Shared/       ~21 KB   ChartWire / PlayWire / ReplayWire（C# 侧的 wire 协议）
tools/, web/, Cargo.lock (168 KB，依赖树很重)
```

依赖：`gpui 0.3`（Zed 的 UI 框架）+ `gpui_platform`（桌面用 `runtime_shaders`/`font-kit`）、`rodio`（桌面音频）、
`image`（纯 Rust PNG 解码）、`serde_json`、`flate2`；wasm 侧是 `wasm-bindgen` + `web-sys`。
工具链锁 Rust **1.100.0**，edition 2024。

## 3. 判定层已经是什么水平（这是最有价值的部分）

`crates/play/src/session.rs` 的窗口常量（直接引自源码 L15–17）：

```rust
pub const GOOD_WINDOW: f64 = 0.0250250015258789;   // 25.025 ms
pub const OK_WINDOW:   f64 = 0.0750750045776367;   // 75.075 ms
pub const BAD_WINDOW:  f64 = 0.108441665649414;    // 108.44 ms
pub const KADON_WAIT:  f64 = 0.05;
pub const AUTO_ROLL_RATE: f64 = 30.0;              // 自动驾驶每秒打 30 下连打
```

对外 API 极小、极适合做 FFI：

```rust
load(text: &str, course: &str) -> Result<Loaded, TjaError>   // 读一块谱面（含 content hash）
Loaded::play(forced: Option<BranchRoute>, rate: f64) -> Result<PlaySession, TjaError>
PlaySession::advance(&mut self, time: f64, auto: bool) -> Vec<Judged>
PlaySession::hit(&mut self, ka: bool, time: f64) -> (Option<Judgment>, Vec<Judged>)
PlaySession::summary(&self) -> Summary               // hits / early / late / mean / deviation
PlaySession::bpm_at / gogo_state_at / face_at / is_shown / resolved
```

`Summary` 直接给"击打时刻相对谱面的均值与标准差"——**这就是音游移植后做延迟校准要用的东西**，
不用自己在 Vita 上重新发明。

验证方式写在 README 与 `crates/play/tests/against_csharp.rs`（17.6 KB）：
生成 400 张谱面（各种音符、分歧、`#SECTION`、`#LEVELHOLD`、GOGO、`#JPOSSCROLL`、`#LANE_ALPHA`），
用自动驾驶 / 生成的击打序列 / 练习起点 / 三种倍速 / 回放记录同时喂给 Rust 与游戏 C# 的 `PlaySession`，
每步之后比较分数、连击、各判定数、魂槽、分歧路线、每个音符的去留。**有差异就照 C# 改 Rust。**

## 4. 对 Vita 移植的影响：方案从"全 C++ 重写"改为"Rust 核心 + C 表现层"

Rust 官方**有 PS Vita 目标**：`armv7-sony-vita-newlibeabihf`（Tier 3，Cortex-A9，硬浮点）：

- `std` 部分支持、"mostly works"，但**不支持动态链接**，`std::process` 之类未实现；
- 需要 VITASDK 工具链 + nightly `-Z build-std=std,panic_abort`；
- 社区生态是现成的：[`vita-rust/cargo-vita`](https://repos.ecosyste.ms/hosts/GitHub/owners/vita-rust)（cargo 子命令）、
  [`vitasdk-sys`](https://github.com/vita-rust/vitasdk-sys)、`vitagl-sys`、`vita2d-sys`。

而 `ourtaiko-play` + `ourtaiko-tjaparser` 这两个 crate **恰好是最容易上 Vita 的那类代码**（实测）：

| 检查项 | 结果 |
|---|---|
| `crates/play/src` 里的 `std::fs` / `std::thread` / `std::net` / `Instant::now` | **0 处** |
| 唯一外部依赖 | `serde_json`（record.rs）+ `ourtaiko-tjaparser` |
| `TJAParser-Rust` 的 lib 依赖 | `num-bigint` / `num-integer` / `num-traits` / `sha2`（全纯 Rust），`std::collections::{HashMap, HashSet}` |
| `std::process` / `std::env` / `std::fs` | 只出现在 `src/bin/tja.rs`（命令行工具），**不在库里** |
| `HashMap` / 堆分配 | 用，但 Vita 的 `std`（newlib）支持 |

结论：**判定与读谱这两层不需要我手写 C++ 了**——`cargo build -Z build-std=std,panic_abort --target=armv7-sony-vita-newlibeabihf`
编成 `staticlib`，用一份 `extern "C"` 门面交给 C/C++ 主程序即可。

### 4.1 但 `src/` 那 3,660 行在 Vita 上不可用

`gpui 0.3` 是 Zed 的桌面 UI 框架（macOS Metal / Windows DirectX / Linux / wasm WebGPU），**没有 Vita 后端**，
`rodio` 走系统音频设备，`web-sys` 是浏览器 API。所以表现层（画面、输入、音频）仍然要重写。
不过 `backdrop.rs`（读 `.otanim` 舞台）与 `skin.rs`（皮肤图与字体布局）是纯逻辑，
**这两块可以直接编进 staticlib 复用**，省掉"重新实现游戏舞台格式"这一大块活。

### 4.2 方案对比（更新版）

| | A. 全 C++ 重写（上一轮方案） | **B. Rust 核心 + C/C++ 表现层（现在推荐）** |
|---|---|---|
| 判定/读谱 | 我按 C# 手写 C++（上轮的 `port/src/tja` 只是最初级版本） | **直接用开发团队自己验证过的 Rust crate** |
| 保真度 | 靠我对 C# 的阅读理解 | 400 张谱面逐帧对拍过 C# |
| 工具链风险 | 低（VitaSDK 成熟） | **中**：Tier 3 目标 + nightly + `build-std` + newlib 初始化 |
| 表现层 | 本来就要写 | 本来就要写（Rust 侧能复用 backdrop/skin） |
| 与上游同步 | 手动跟 | `cargo update` 跟 tag（`v0.24.0`） |

**推荐 B，但用 A 的思路兜底**：先把 `crates/play` 编到 Vita 目标上跑通一个"读谱 + 自动驾驶 + 打印 summary"
的无画面程序（这一步就证明了 Tier 3 可用），再谈 vita2d 画面。上轮的 C++ 解析器降级为桌面快速比对工具。

### 4.3 需要自己补的一块

`src/player.rs` 里分数与连击是在**播放器侧**累加的（`s.score` / `s.combo` / `s.max_combo`），`crates/play` 只吐 `Judged` 流。
Vita 版要么在 Rust 侧加一个小的 `score.rs`（把 player.rs 的累加规则搬进去、并加对拍），
要么在 C 侧重写——**建议前者**，否则又要靠"看代码猜规则"。

## 5. 结论

| 问题 | 回答 |
|---|---|
| 这仓库是什么 | OurTaikoView（谱面播放器）的 Rust 版，gpui 桌面 + WebGPU/WebGL2 网页双端，自带自动驾驶与帧时间统计；1 天前刚从 `OurTaikoView_Rust` 改名 |
| 拿来干什么 | 它是**判定与读谱的第二个权威实现**（第一权威仍是游戏 C#，两者逐帧对拍） |
| 对 Vita 移植的意义 | **把判定层从"手写重写"变成"编译现成 crate"**：Rust 有 Vita Tier 3 目标，且这两个 crate 无任何平台依赖（只用到 `HashMap` + `serde_json` + 纯 Rust 数学库） |
| 不能用的部分 | `gpui` / `rodio` / `web-sys` 那 3.6k 行表现层代码，Vita 上必须换成 vita2d / `sceAudioOut` / `sceCtrl` |
| 现在的风险 | 仓库只有 1 个提交、**没有 LICENSE 文件**（`Cargo.toml` 写的是 GPL-3.0-or-later，与游戏一致，但文件还没放）；Tier 3 目标不被 CI 覆盖，随时可能被 Rust 更新弄坏，建议锁 nightly 版本 |
