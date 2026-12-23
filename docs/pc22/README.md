# OurTaikoPlayV 五屏对照 · 2026-12-22

## 证据与口径

主基准是 D:/OurTaikoPlay 的 Windows 安装版本 **v1.0.5-851**，不是 GitHub 最新构建。C:/Temp/otp-reference01 为隔离副本，核过主程序、OurTaiko.Runtime.dll、data.unity3d、settings.json、options.json 的 SHA-256 一致。运行时 DLL：`C7712950A315F87E144E2DD6A91D5934B904EF5F444BCAC03B4F320C7DE6EFA0`；场景包：`727B2BDFCE4E6141FD2FEB5344099C6A8C59894162BD9265B73C08F25042D6C8`。未复制账号登录态或加载原安装的玩法插件。副本曲库为单曲 fairy stage，并非原目录完整曲库。入口与结算用客户端截图，轮盘、选难度及演奏由副本场景测试采集，未修改安装目录。测试结束已停用副本采集加载器。

参考 [GitHub 上游 PlayMode 测试](https://github.com/OurTaiko/OurTaikoPlay/blob/a80637ed1f38462e0bceeddd6112a8a8b305547a/Assets/OurTaiko/Tests/Finished/PlayMode/SongSelectResultTests.cs#L14-L55) 的切场方式：SceneSwitcher → CourseSelect.Enso → 本地文件夹 → Oni → Play.Single → Result.Enso。副本直接进入选曲测试，不代表已完成账号流程。安装版的[账号选择](next.png)与 Vita 的[本地模式](v_mode.png)不是同一屏。

## 逐屏记录

点开第一列，**上为安装版，中为修改前，下为修改后**。PC 帧 1920×1080 缩至 960×540，上下各补 2 像素；误差为内容区 RGB 平均绝对差（0–255，越低越好），不是还原百分比。宿主与 PC 主曲相同，但周边曲目、采样时刻、成绩和舞台不同，尤其演奏帧不能当作同帧精度测试。

|三联对照|修改前 → 后|本次修正|仍有差异|Vita3K|
|---|---:|---|---|---|
|[入口](compare_credit.png)|11.11 → 7.73|补鼓与确认提示、加重标签，保留原按钮中心|无在线入口、动态烟花、FPS；双人仅有显示|[截图](v_credit.png)|
|[选曲](compare_select.png)|56.21 → 36.69|本地黄主题、轮盘行偏移、难度星数、成绩汇总、角色名牌；无纪录时隐藏最佳分|本地平铺列表混有内置曲；缺文件夹、搜索、谱师气泡及 2P；背景图案比例不同|[截图](v_select.png)|
|[难度](compare_select_diff.png)|41.60 → 19.83|补黄板、标题区、返回和设置图标、中文难度、底栏，调整星级与光标|图标是提示，实际用 × 返回、Select 切 AUTO；未移植完整设置菜单，缺左侧鼓影与双人|[截图](v_diff.png)|
|[演奏](compare_play.png)|62.36 → 60.72|补左上角色、暂停标志、玩家牌、标题描边及副标题控制符处理|舞台仍为 common_0；未接安装版额外 bundle、3D 表情、时差浮字；宿主为 20.5 秒 AUTO，不同步|[截图](v_play.png)|
|[结算](compare_result.png)|40.08 → 30.42|纠正底纹遮挡；补角色、名牌、魂槽、评级、云层及返回提示|魂槽和云层近似，部分标签仍是日文，缺判定详情；PC 940900，宿主 1007340，冠与评级本应不同|[截图](v_result.png)|

角色和鼓为基准帧分离的小型透明静态图，非整屏背景替换；角色名固定 Don-chan。未验证真机帧率、显存或音频时延。

## 验证与复现

先宿主后打包。宿主原曲和默认曲库均完成 Result → wheel。入口二次调校后重跑原曲，另四张主帧与前一轮逐字节一致。VitaSDK 默认参数在 Windows 下转换 ELF 报 `0xC0000374`，下列参数本次已通过，不代表已定位工具链根因。

```powershell
# 工作目录 D:/OurTaikoPlayV，沿用已优化素材和已配置 VitaSDK 缓存
Copy-Item port/app/assets/select_nijiiro/pc_*.png C:/Temp/otpv-assets/skin/select_nijiiro/
./port/tools/preview.ps1 -Out C:/Temp/after22 -Songs C:/Temp/otp-reference01/Songs
python port/tools/compare22.py docs/pc22/before C:/Temp/after22
cmake -S port/app -B C:/Temp/otpv-vita -DCMAKE_C_FLAGS=-fno-inline-functions
cmake --build C:/Temp/otpv-vita
```

[渲染补丁](game.patch)仅包含 game.c，反向检查通过；三个新增贴图在 port/app/assets/select_nijiiro，随 CMake 配置复制。可用 [extract22.py](../../port/tools/extract22.py) 重新生成。只复核已存证据可运行 `python port/tools/compare22.py docs/pc22/before docs/pc22/host`。

最终包 `OTPV00002`，45,601,747 字节，SHA-256 `5F6BEF212DD1A5FB3F29BAC7C57D197C1BEF24113E38BE1D6DF555F59725FEB2`。495 个 ZIP 条目 CRC 通过，安装后的包内文件逐一比对无差异。Vita3K SDL 使用原有曲库 AFTER PANDORA（仅魔王，未击打），实跑到不可 700 的失败结算，再确认[返回轮盘](v_return.png)，与进入前轮盘像素一致。成功结算在宿主验证，未在最终包验证。旧包备份 C:/Temp/before22/OurTaikoPlayV.vpk。
