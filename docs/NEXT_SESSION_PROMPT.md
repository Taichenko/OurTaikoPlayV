# 新会话开场话术

把下面整段复制到新会话即可：

---

继续做 **OurTaikoPlayV**：把 PC 版 OurTaikoPlay（Unity 6000.6.8f1 + URP，GPL-3.0）移植到 **PS Vita 1000**。
目标：画面尽量与 PC 原版一致、使用原版素材、字体对应、960×544、目标 60fps。最终视觉基准是 **OurTaikoPlay 本身**，`tjapvita` 只作参考；所有修复优先依据 OurTaikoPlay 源码、Unity 场景和 prefab，不能只看单张截图。

工作区：`D:\OurTaikoPlayV`
当前文档/快照：`docs/pc28/README.md`，待办清单：`docs/TODO_CURRENT.md`
最新 VPK：`dist/OurTaikoPlayV.vpk`，51,694,273 字节，SHA-256 `716513C94483C2BF1C4B2863E1B0270D0202C24F1CD9CD1AEB24D1F94D61E9E0`
Vita3K 安装目录：`C:\Users\m1610\AppData\Roaming\Vita3K\Vita3K\ux0\app\OTPV00002`；覆盖 eboot 后必须**完全重启 Vita3K**。

已确认要求/偏好：
- 游戏内 UI 用中文；原版贴图中烘焙的日文保持原样。
- 尽量使用原版贴图、原版音效/语音、原版动画；程序要实际使用这些资源。
- AUTO 游玩不得写入最高分。
- 黄色连打条（5/6）结束后不应立即消失，要继续向左掠过直到离开轨道。
- 修复要基于源码/场景/prefab，并做真实构建与测试；报告实际路径、大小、SHA-256，不要给未经测试的结论。
- 不要创建 git commit/push。

当前已做的主要工作：
- TJA 改为跨行 token 流解析，只有逗号结束小节；处理空小节、小节内 BPM/MEASURE、SCROLL/JPOSSCROLL/SUDDEN 等。
- `幽霊楽団 PG-mix`：541 音符、95.6s；AUTO 98.7s 到 Result，540 良 / 0 可 / 0 不 / 1001800 分 / clear=1。
- SongTransition 过场按 `SongTransition.cs` + `loading_song.txt` 重做：关闭 5..55 帧、停驻 55 帧、进入 PLAY 后 60..109 帧打开。
- GOGO fireworks 初始计时器等修复；AUTO 不保存成绩。
- 原版音效已接：don/ka、菜单、entry select、ura switch、cancel、开始语音、combo 50..1000、ending 音效。
- 补了 Entry 背景 glow/twinkle、轮盘 glow 呼吸、音符 Alternate/Angry 表情、combo/score TextStretch。
- 黄条掠过已按 `NoteLaneRenderer.cs:411` 修复。
- 结算节奏已按 `ResultSequence.cs`：淡入、魂槽、逐行、总分、评级、皇冠、Message 时间线。
- 谱面结束后补了 Ending 动画：失败/通关 3.0s，Full Combo/Donderful 5.4167s，结束音效已接；目前是原版 ending 素材关键层演出，**26 层 `Ending.prefab` 逐层动画还没完整还原**。
- 今日还接入阿里云官方 Qwen4 API（`alibaba-qwen/qwen4-35b-a3b`，凭据 `DASHSCOPE_API_KEY`，已实测可用）。

下一步优先顺序：
1. 先用最新 VPK 在 Vita3K 回归：SongTransition、黄条掠过、GOGO 首次出现时机、AUTO 不记分、Ending 时长、Result 时间线。
2. 完整还原 `Ending.prefab` 的 26 层 Ending 动画（高优先级，目前还原度差距最明显）。
3. 补 Result 页剩余细节：皇冠弹出/旋转/闪、High Score 下落、Message/判定弹出曲线、相关语音。
4. 然后做 TJA 深水区：`#BRANCHSTART` 动态 N/E/M、#SECTION/#LEVELHOLD、#LANE_ALPHA、Mine C、AdLib F、Kadon G、#LYRIC、#SUDDEN bar、练习模式。
5. 场景/模式：搜索排序、Dan、对战/故事/2P、完整 ura_change、2P 光标、选曲动画、曲库扫描性能。
6. 音效/动画/素材：菜单/选曲/预览/Result BGM、Neiro 0–20、剩余 voice、CellFade/GaugeHitEffect、部分日文图集汉化、3D 咚酱、随机舞台。
7. 在线账号/排行榜/幽灵回放；PS Vita 1000 真机 GXM 着色器、显存峰值、帧率、音频延迟。

构建/验证环境：
- VitaSDK：`C:\Users\m1610\vitasdk`（GCC 15.2）
- CMake：`C:\Users\m1610\Tools\cmake\bin`
- Ninja 构建目录：`C:\Temp\otpv-vita`
- 素材 staging：`C:\Temp\otpv-assets`；改动 `port/tools/optimize_assets.py` 后要重新 staging 并重跑 cmake 配置。
- 宿主预览：`powershell -ExecutionPolicy Bypass -File "D:\OurTaikoPlayV\port\tools\preview.ps1" -Out "C:/Temp/otp-verifyXX"`
- 构建后把 `C:\Temp\otpv-vita\OurTaikoPlayV.vpk` 复制到 `dist/OurTaikoPlayV.vpk`，解包后 robocopy 到 Vita3K 安装目录。
- 改 CJK 源码务必用 Python UTF-8 写入，避免 PowerShell 默认编码破坏中文。
- 先读取 `docs/pc28/README.md` 和 `docs/TODO_CURRENT.md`，不要重复已完成的内容。

现在直接从“Vita3K 回归 + 完整 Ending 26 层动画”开始。
