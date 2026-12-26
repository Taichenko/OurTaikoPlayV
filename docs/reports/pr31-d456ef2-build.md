# PR #31 `d456ef2`（第六十五轮三项修复）Linux 构建记录（2026-12-27，待真机复测）

PR：<https://github.com/Taichenko/OurTaikoPlayV/pull/31>「真机验收后的七项修复（PR #30 之上）」——同一个 PR 分支 `fix/pr30-p0` 在 `76d0174` 之后又更新了 10 个提交。

- 新 head：**`d456ef2b126b011e4c2d022357c36073c5b59781`**（最后一条为文档提交；代码停在 `ca6d303`）
- 原 `76d0174`（第六十四轮 Linux 真机包）是其祖先
- GitHub 统计：104 个文件 +7,041/−742，49 个提交；OPEN 非草稿、MERGEABLE/CLEAN、0 个 CI 检查、无 review。
  PR 正文还是第六十四轮旧七项摘要，最新说明以 `docs/pc28/README.md` 第六十五轮与 `docs/reports/r65-steps.md` 为准。
- 第六十五轮针对用户真机复测 PR #31（`76d0174` Linux 包）后仍指出的三项：
  - **R1 幽灵模式缺图**：重查所有演出/演奏素材的读取与就绪时机（`image came late`、角色晚到等）；GOGO 爆点/判定圈火焰/大音符光环/魂槽火花与满槽火焰等；双轨时两只咚、触屏鼓与下轨文字层级（触屏鼓演出时淡出，下轨「クリア成功」留到画面变暗）；结算文字按弹出大小预做。
  - **R2 结算背景割裂**：整屏改为一张连续背景（`b608911 Draw the result's backdrop as one picture, whatever page a board shows`），两板翻页/判定详情共用同一背景；新增 `result_background_test.c` 等。
  - **R3 幽灵模式手柄操作**：`1f07992 Move through the ghost screens by where things are, and turn pages with L and R`：十字键按空间方向在服务器/分类/录像列表/按钮间移动，L/R 整页翻页，长按连发（文档步骤称每步 0.12 s、每页 0.35 s）；触摸/○/×/START 保持。
- Claude 的 macOS 包：**76,891,709 字节**，SHA-256 `f81dd875322437c375e321abc0fbc2d367e7a11b7b1a69aee85958c02da334b8`，`eboot.bin` 3,762,699 字节 SHA-256 `3e4da76ae195739c7d662030ed08f787a2f75413625b11af690df02bbb20e22f`。
- **未合并，也还没有真机验证第六十五轮修改**；用户确认真机解决之前不要合并 PR #30、#31，不开始联机模式。世界模式不做。

## Linux 构建（192.168.1.36：`/srv/share/OurTaikoV/OurTaikoPlayV-git`，本地分支 `pr31`）

- 参考树保持上游 `502a34d`、`DefaultSkin 4d67377`；以增量 bundle `76d0174..d456ef2`（15,930,266 字节）更新本地 `pr31`。
- `VITASDK=/srv/share/tjapvita/vitasdk PATH=... bash port/scripts/build.sh --assets`：**exit 0**（增量 42 步，06:46:30–06:48:49），日志 `build/build_pr31r65.log`；`title: 6 contributors, 552x92, up to date`。
- `build/vita/OurTaikoPlayV.vpk`：**76,948,519 字节**
- SHA-256：`a1df37d2b457768bd34b0210269563fdbad0f0ddd8d25221eb56c6fd6b4e2845`
- `eboot.bin`：3,789,398 字节，SHA-256 `49bb4e0f5da51b5fe2a4db18605edc9d4c2f3805d4fbd7e8f189ba49aea5c0f3`
- `sce_sys/param.sfo`：912 字节，SHA-256 `2118be171ca54340968b36f1aee064a88c5d5c9931fcb458970ad1b878406c7d`
- zip 160 个条目，CRC 全过。
- 与 macOS 包大小/哈希不同是两边 SDK 静态库与编译器差异。

## 部署

- 已拉回 Windows：`D:\OurTaikoPlayV\dist\OurTaikoPlayV.vpk`（76,948,519 字节，SHA-256 与 Linux 一致）。
- 已覆盖上传到 Vita **`192.168.1.102:1337`** 的 `ux0:/OurTaikoPlayV.vpk`（此前是第六十四轮 Linux 包 76,944,267 字节，SHA `a3e563c0…`）。
- 上传脚本候选地址已把 `.102` 放在首位，并加长读回超时到 180 s；本次一次成功：远端 76,948,519 字节，读回 SHA-256 `a1df37d2b457768bd34b0210269563fdbad0f0ddd8d25221eb56c6fd6b4e2845`，**match True**。
- 需要 VitaShell 重新安装该 VPK；真机尚未复测。

## 真机复测步骤（`docs/reports/r65-steps.md`，尚未执行）

原始文档：https://raw.githubusercontent.com/Taichenko/OurTaikoPlayV/d456ef2b126b011e4c2d022357c36073c5b59781/docs/reports/r65-steps.md

- 只测三项。装前备份 `ux0:data/ourtaiko` 后直接覆盖安装，设置与成绩保留；打开「设置 → 演奏 → 触屏鼓」；用主机自带截图（PS + START）或录像，不要拍屏。
- **一、幽灵模式的画面**
  1. 再打一次《酒鬼☆RaiRai!!!》的同一份录像，能录像就从幽灵选择一直录到结算。
  2. 演奏时看有没有少图：GOGO 开始那一下轨道下方的六处爆发、判定圈的火焰、大音符的光环、音符飞到魂时的火花、魂槽满后的火焰。
  3. 下轨的音符、魂槽、名牌和统计板不应再被触屏鼓蒙住；鼓只在轨道下方露出来；敲触屏鼓反应和以前一样。
  4. 完成演出：触屏鼓很快淡出；下轨「クリア成功」一直留到画面变暗，不再只剩两个舞者。
  5. 从胜负板直接再打一局，同样看一遍；能找到有くす玉（两人一起敲的大球）的歌请再打一局。
  6. 胜负板和结算留言里的字应完整。
  7. 单人打完一首，触屏鼓演出时也淡出，下一首恢复。
- **二、结算背景**（每态截一张主机图）
  1. 第一页：整屏同一片黄色花纹，中间没有竖线。
  2. 只把右板翻到「判定详情」，再翻回来；左板同样。
  3. 按 R、L 两块一起翻；翻的过程中背景不动、不变色。
  4. 自己不过关、对手过关：两边仍是同一幅背景；两边都不过关：整屏红色背景。
  5. 单人过关一首，翻到「判定详情」再翻回，富士山、云、星光都不变。
- **三、幽灵模式的手柄操作**
  1. 服务器：→ 到右边，↓ 到「返回」，↑ 回到右边那块。
  2. 分类：四个方向各走几步；走到「返回」再 ↑ 回到原来那一列；○ 进分类、× 出来，焦点仍在它上面。
  3. 录像列表：↓ 到第三行，按 R 应到下一页第三行、页码加一；按 L 回来。
  4. 按住 ↓、按住 R 各几秒：一步一步走，松开就停；**反馈速度是否合适**（现在每步 0.12 s、每页 0.35 s）。
  5. ↓ 到「下一页」，连按 ○ 焦点不离开按钮；按 ← 到「上一页」和「返回」。
  6. 打完一局回来仍停在原来那条录像；触摸、○、×、START 与以前一样。
- 带回每项结论（好了/哪里不对，附截图或录像）与 `ux0:data/ourtaiko/log.txt`（**再次启动以前**取走）。
- 日志：`a picture came late: …` 应没有（若有写明图名/画面/毫秒）；`characters came late on screen …` 没有或很少；`picture missing` 没有；`textures … of 113664 KB … refused … lost …` 不超上限且后两为 0；`a long frame, screen 2` 曲终附近没有。

## 后续路线

- R1–R3 三项真机确认解决前：不合并 PR #30/#31，不开始联机模式。
- 三项确认解决后：只启动「联机模式」（联机演奏 Multi）；世界模式不做；远程双人本轮不启动；同屏双人继续暂不做。
