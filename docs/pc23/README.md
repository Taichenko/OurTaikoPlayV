# 选曲滚动背景与舞台回归 · 2026-12-22

[旧版选曲](../pc22/v_select.png) → [新版选曲](v_select.png) → [约 1 秒后](v_scroll.png) → [难度](v_diff.png) → [演奏](v_play.png) → [结算](v_result.png) → [返回](v_return.png)。宿主截图：[选曲](select.png)、[难度](select_diff.png)、[演奏](play.png)、[结算](result.png)。

旧背景已经把 2880×1080 长图横向挤进 960×544。按上游 SongSelectScene.Drawing.cs 的 DrawBackground，改为原图两轴各 0.5 倍，从 1440×540 取 960×540，y=2，不拉伸。背景每 480 像素重复，按每秒 64 像素左移，7.5 秒回绕一次，相当于原版每 15 秒移动 1920 设计像素。选曲、难度共用同一时钟。

运行 `python port/tools/check_select_strip.py`，从 VPK 解码长图，匹配截图右下 155×210 背景块，禁止缩放。宿主两屏及 Vita3K 三帧均命中源 y=318，归一化平方差 < 0.000001；两张选曲帧间背景横移 67 像素（采集间隔含 PNG 保存）。

通过后继续：接入安装版 common_1 夜市场景和五份祭典舞者，按 rig 长度循环，原 common_0 回退；选曲读取 TJA 的 MAKER 绘制谱师文字；演奏增加跟拍起伏及加分、手动时差文字；结算增加角色跳动、魂槽填充及彩虹滚动。重建舞台需要 UnityPy、Pillow：

```powershell
python port/tools/stage_bundle.py D:/OurTaikoPlay/Resources/Stage C:/Temp/otpv-assets/stage scene/common_1 dancers/common_1_0 dancers/common_1_1 dancers/common_1_2 dancers/common_1_3 dancers/common_1_4
./port/tools/preview.ps1 -Out C:/Temp/otp23/final -Songs C:/Temp/otp-reference01/Songs
cmake -S port/app -B C:/Temp/otpv-vita -DCMAKE_C_FLAGS=-fno-inline-functions
cmake --build C:/Temp/otpv-vita
```

宿主 fairy stage AUTO 456 良、1007340 分，结算返回成功。随后最终 VPK 501 条目 CRC 通过、模拟器安装文件逐项相符；AFTER PANDORA 未击打，走完失败结算再返回，轮盘中央内容一致。SHA-256 `92EEF05C45B85391E43D8AB82422B1E8D3659BD5B56A0A845033E85E09A0425F`。

未覆盖：真机 Vita 1000 需另测长时间滚动、显存、帧率与打击延迟；手动时差文字未在模拟器命中测试。舞台为基准固定组合，无随机切换；角色仍是二维图，不含完整表情。谱师只显示解析出的单个字段，未实现文件夹、搜索、TMP 字形还原和完整判定详情。