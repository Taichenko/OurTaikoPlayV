# 选方案：Linux 方给的两个选项怎么定

收到两个选项（原文）：

> **2. Rust 基座（OuRustTaiko 核心 + 新写 Vita 平台层）**
> 判定与读谱直接复用 `crates/play`，但 gpui 外壳要全部替换成 vitaGL 渲染 + `sceAudioOut`，首次出画面更慢，长期更统一。
>
> **3. 混合（Rust 判定静态库 + C++ 外壳）**
> 用 cargo-vita 把 `crates/play` 编成静态库给 C++ 链接，判定现成、UI 用 C++；代价是两套工具链和 FFI 边界，构建更复杂。

**结论：选 3（混合）。** 但两个选项共用的那块风险要先花一天验证掉，见文末。

---

## 1. 先纠正一个前提："复用 gpui 外壳"这件事两个方案都做不到

我把 `src/` 的 gpui 耦合数出来了（`Select-String 'gpui'` 计数，LOC 为实测）：

| 文件 | 行数 | gpui 引用 | 能不能直接复用 |
|---|---:|---:|---|
| `player.rs` | 1,591 | **18** | 不能。谱面、时钟、绘制、帧时间全在 gpui 的 `Entity`/`prepaint` 体系里 |
| `main.rs` | 313 | **9** | 不能（入口本身就是 gpui `Application`） |
| `backdrop.rs` | 667 | 4 | 半能：只用到 `gpui::RenderImage`，换成自己的图像结构即可 |
| `skin.rs` | 343 | 3 | 半能：同上 |
| `effects.rs` | 272 | **0** | **能**，纯逻辑，直接 `use` |
| `audio.rs` / `audio_web.rs` / `bridge.rs` / `touch.rs` | 475 | — | 不能（`rodio` 或浏览器 API） |

所以"Rust 基座"的真实收益不是"复用外壳"，而是**用同一种语言改写 `player.rs`，顺手能搬 `effects.rs` 和 `backdrop`/`skin` 的一半** —— 大约 400–900 行。
**剩下 2,000 多行的表现层，两个方案都是新写。** 于是决策就变成了：这 400–900 行的复用，值不值得把整个工程压到一条 Tier 3 工具链上？

我的答案是：**不值得**，理由见下。

## 2. 为什么选 3

1. **风险必须隔离。** `crates/play` 是别人 1 个提交、昨天才改名的仓库（`OuRustTaiko@4d7c0ea`，还没有 LICENSE 文件）；
   `armv7-sony-vita-newlibeabihf` 是 Tier 3，没有 CI，Rust 升级随时可能弄坏它。
   混着写 = 这条链一断，**整个 App 编不出来**，画面代码也跟着停摆。
   隔在 C ABI 后面 = Rust 坏了就先拿桩数据继续写渲染，那才是你 80% 的工作量。
2. **硬件调试差一个量级。** Vita 上 C/C++ 有 GDB、有 `vita-parse-core` 解析 eboot 崩溃转储；
   Rust 这边 `panic = "abort"` + newlib 没有回溯，panic 就是黑屏，你在真机上连"哪一行"都拿不到。
   节奏游戏要反复上机调手感，这条最关键。
3. **社区路径全在 C 侧。** vita2d / vitaGL / `sceAudioOut` / `sceCtrl` 的文档、样例、论坛问答都是 C API。
   Rust 侧 `vitasdk-sys` 13 star、10 个月前更新，`vita2d-sys` 是第三方且要 bindgen + libclang——
   让"没有 Vita 后端"的 gpui 世界来承担第一次上真机，是把两个未知叠一起。
4. **"两套工具链"其实是虚的。** cargo-vita 自己也要 VITASDK 来链接、`vita-make-fself`、`vita-pack-vpk`。
   真正多出来的只有 cargo 和 CMake 两个构建入口，加一个我上一轮已经写好的头文件（15 个函数）。
5. **Option 2 唯一真正的优势，可以用 1 个 FFI 函数买回来。** 渲染每帧要算的"音符屏幕坐标"在
   `TJAParser-Rust` 的 `scroll.rs` 里（`distance()`、`scroll_x/y()`、`MEASURE_WIDTH = 1440`、`NOTE_HALF_WIDTH = 96`、
   `DEFAULT_TRAVEL_DISTANCE = 1302`）。C++ 侧如果要自己重算，就等于又抄一份规则。
   解法：在 FFI 里加一个 **批量** 函数 `ot_visible(session, now, out, cap)`，
   在 Rust 里筛出可见音符并直接给出屏幕坐标——C 侧永远不碰谱面结构，边界反而更窄。

## 3. 什么时候该反过来选 2

如果团队的战略目标是"**这个播放器长期只维护一份平台无关的 Rust 代码**"（例如以后还要出 Switch / Android / 鸿蒙版），
那么统一性才真正值钱。但那种目标下，`player.rs` 也得重写成不依赖 gpui 的 Rust 层（自绘 draw list + 平台后端 trait），
工作量比现在这条路更大，而且要先把 Vita 跑通才有意义。**顺序上仍然是：先证明 Tier 3 能跑，再谈统一。**

## 4. 两个方案共同的第一步（先做这个，一天）

不管选 2 还是 3，都必须先回答同一个问题：**`crates/play` 能不能编到 `armv7-sony-vita-newlibeabihf` 上，并在 Cortex-A9 上跑得动？**

因此下一步是一个**无画面**的 de-risk spike（已经写好，在 `port/spike/`）：

1. 用 `cargo build -Z build-std=std,panic_abort --target=armv7-sony-vita-newlibeabihf --release`
   把 `port/rust`（判定 + 读谱）编成 `libourtaiko_core.a`；
2. 用一个 C 的 `main.c` 链接它（vita2d 只用来打几行字），在真机上：
   - 读 `ux0:data/ourtaiko/chart.tja`，打印标题 / 难度 / 音符数 / content hash；
   - 自动驾驶跑完整首（每帧 `ot_advance`），打印判定分布与 `ot_summary` 的均值/标准差；
   - 打表：解析耗时、每帧判定耗时、帧率。
3. 结果写 `ux0:data/ourtaiko/selftest.txt` 并显示在屏幕上。

**这一步同时对两个方案有效**：它能编过 → Option 2 的前提成立，Option 3 的核心零件也就位；
它编不过 → Option 3 退化成"判定也用 C++ 重写"（`port/src/tja` 那条线），Option 2 直接出局。

## 5. 决策记录

| 项 | 决定 |
|---|---|
| 主方案 | **3：Rust 判定/读谱静态库 + C++（vita2d）外壳** |
| 判定/读谱权威实现 | `ourtaiko-play` + `ourtaiko-tjaparser`（与游戏 C# 逐帧对拍过） |
| `port/src/tja`（手写 C++） | 降级为桌面比对工具；仅在 Rust Tier 3 失败时升为主实现 |
| FFI 边界纪律 | 只暴露"按时间取结果"和"按时间取可见音符屏幕坐标"，**不把 `TaikoChart` 镜像到 C 侧** |
| 未决 | `player.rs` 的分数/连击累加规则要从 Rust 侧搬出来（建议在 `port/rust` 里加 `score.rs` 并加对拍），否则 C 侧只能靠读码猜 |
