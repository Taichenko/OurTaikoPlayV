# PR #30 `0d8a44e` Linux 构建记录（2026-12-26，待真机测试）

PR：<https://github.com/Taichenko/OurTaikoPlayV/pull/30>「第二版：对齐上游 502a34d，加入幽灵对战（汇总 PR #3–#29）」
（`test/fourth-batch` → `main`，**OPEN / DRAFT**，未合并；汇总 PR #3–#29，已逐个确认它们的 head 都是本 PR head 的祖先）。

- head：`0d8a44eabc27dee31303888b8ca5a592a8a817f7`（merge `feat/ghost-battle` 的提交）
- GitHub 统计：474 个文件 +100,352/−4,073，100 个提交；MERGEABLE/CLEAN，无 CI 检查、无 review。
- 正式版可见：PR #3 流畅度/登录/触屏鼓延迟、#4 歌单封面/背景/换装、#5 上传录像时间原点、#7 结算评价板新图标与文案、
  #8 标题页/Entry/登录面板对齐上游、#10 六处停顿处理、#11 音频（统一歌曲音量、自动校正偏移、混音）、#12 在线状态与好友上线通知、
  #13 读谱与上游一致、#14/#16/#19/#20/#24/#26 幽灵对战（主菜单新入口）、#28 两个线程同时打开文件的崩溃修复。
- 有代码、正式版无入口：联机演奏（#9 #15 #18 #21 #23 #25）、远程双人（#17 #22 #27 #29）；开放前需用测试账号连真实房间。
- 同屏双人暂不做（两条轨道只供幽灵对战/远程双人）；世界模式只有可行性结论（#6）与独立 `world-spike.vpk`。

## Linux 构建（192.168.1.36：`/srv/share/OurTaikoV/OurTaikoPlayV-git`，本地分支 `pr30`，未合并）

- 构建前更新了构建机上的只读参考树：`ref/OurTaikoPlay` 从 `05c0c88` 更到上游 **`502a34d`**（浅抓取 + 检出），
  子模块 `Assets/OurTaiko/DefaultSkin` 从 `4f9d7bb` 更到 `502a34d` 固定的 **`4d67377`**（`feat(skin): replace chart rating faces`），
  并用 git-lfs 拉取真实素材。第一次用旧参考树构建在 `optimize_assets.py` 的 `stage_mode_boards` 报缺 `DefaultSkin/Graphics/remote`；
  更新后通过。`docs/` 仍在 sparse-checkout 外，不影响构建。
- 构建命令：`VITASDK=/srv/share/tjapvita/vitasdk PATH=... bash port/scripts/build.sh --assets`（日志 `build/build_pr30.log`，exit 0，143 步）。
- `build/vita/OurTaikoPlayV.vpk`：**76,924,434 字节**
- SHA-256：`996bc638b338259740b1d7719f753f8419a449224e87def16d62af2a5a8fb8ab`
- `eboot.bin`：3,784,457 字节，SHA-256 `c51e6abf5dd97c99da39877080830f463c66acecb719503deaeb51d14c201a81`
- `sce_sys/param.sfo`：912 字节，SHA-256 `2118be171ca54340968b36f1aee064a88c5d5c9931fcb458970ad1b878406c7d`
- zip 160 个条目，`testzip()` 无坏条目。
- 与 Claude 的 macOS 包（76,868,841 字节，SHA-256 `9a25f364c72c1cdf3e1577820d290a6a9feee1d8484a29cf0bacc317de34fcf1`，eboot 3,759,257 字节）是同一提交；大小/哈希不同源于两边 SDK 静态库与编译器差异。

## 部署

- 已拉回 Windows：`D:\OurTaikoPlayV\dist\OurTaikoPlayV.vpk`（76,924,434 字节，SHA-256 与 Linux 一致）。
- Vita 的 IP 变为 **192.168.1.105:1337**（原 .104 已无响应；VitaShell FTP anonymous）。本地上传脚本候选地址已加入 .105。
- 已覆盖上传到 Vita `ux0:/OurTaikoPlayV.vpk`（旧文件是 PR #4 的 76,116,152 字节包），读回 SHA-256 一致（`996bc638…`）。
- 需要 VitaShell 重新安装该 VPK；真机尚未测试。

## 待真机复测（PR #30 内文档，尚未执行）

按 Claude 的 PR #30 说明，先照 `docs/reports/first-batch-steps.md` 做第 1 遍，再照 `docs/reports/second-batch-steps.md` 做；两批日志分开取。
这两份文档在 PR 分支 `test/fourth-batch`（head `0d8a44e`）里：

- https://raw.githubusercontent.com/Taichenko/OurTaikoPlayV/0d8a44e/docs/reports/first-batch-steps.md
- https://raw.githubusercontent.com/Taichenko/OurTaikoPlayV/0d8a44e/docs/reports/second-batch-steps.md

要点：
- 装前备份整个 `ux0:data/ourtaiko`，直接覆盖安装。
- 第一批第 1 遍（约 15 分钟）：启动、登录、选曲查成绩；联网按键打两首（含大音符/连打）听爆音断音与各曲音量（同一鼓声不再叠加是照上游改的）；未评价在线谱面结算按 ○ 看「好评/不评价/何意味」，按 × 只看不投；触屏鼓；退出后**再启动前**取 `log.txt` → `log-1.txt`。
- 第一批第 2 遍（约 15 分钟）：Black Widow (新版) 魔王 44.8 s 后与曲末同步；开「自动校正谱面偏移」打未打过的在线歌（音频加载等待、× 取消）；关 3D 咚酱看登录面板圆环头像位再打开；Entry 星数按钮应只出现二维码；「仅本次使用」再参加不用重输密码（第六十九轮起改为扫码）、重启后不在；有互关好友时演奏中对方上线→回选曲右下角弹卡片（网站可能还没上线该接口）；取 `log-2.txt`。可选：用账号打 OFFSET 非 0 的在线歌上传，在电脑版看录像对不对拍。
- 第二批第 1 遍（约 15 分钟）：先用游客，主菜单下选「幽灵对战」，选服务器/分类/录像打完整首：两条轨与两个咚酱是否清楚顺畅；录像轨最后的良/可/不可/连打/最大连段应与列表一致；先两块结算板再 WIN/DRAW 板，按 ○ 回原条；再登录打一场，网站只多自己一份成绩，回选曲后速度/反转/隐身/随机与战前一样；对战中 START 试重新开始/返回选曲（后者回幽灵服务器层且不上传）；打一首本机没下载过的歌记加载时间，加载时断 Wi‑Fi 应报错可返回；有 P2 录像试敲击是否对上音符；退出后取 `log.txt` → `log-3.txt`。
- 第二批第 2 遍（约 10 分钟）：普通歌、练习、段位；两彩球歌打掉第一个后第二个应出现；有 1P/2P 两侧谱面的在线歌；取 `log.txt` → `log-4.txt`。
- 若突然退出：先不要再启动，保留 `ux0:data/ourtaiko/log.txt` 和 `ux0:data/` 下最新的 `psp2core-*.psp2dmp`。
- 日志重点：`fps`、`longest`、`textures`（上限 113,664 KB）、`refused`、`free KB`、`held up`、`a long frame`、`sound:`、`touch drum:`、`presence:`。

## 已知注意点

- PR #30 仍是草稿，Claude 要求真机复测通过前不要合并；合并它会同时包含 PR #3/#4。
- Claude 只在主机与 Vita3K 验证：整套测试无失败（5 项照旧跳过）、计分基线不变、731 条界面文字 0 错；Vita3K 走通幽灵对战和单人，贴图最高 112,100/113,664 KB、`refused` 0，余量约 1.5 MB，真机重点看。
- 未验证：这个包没有上过真机（帧数/长帧/内存无真机改后数字）、未用真实账号登录、未连真实联机房间；好友上线接口网站可能尚未上线。
- `docs/TODO_CURRENT.md` 顶部快照行仍写被替代的旧包 76,853,325 字节 / SHA `f14b2f0b…`（`test/third-batch`），与 PR 正文及 `second-batch-steps.md` 的最终包 76,868,841 字节 / `9a25f364…` 不一致，属文档行待 Claude 更正。
