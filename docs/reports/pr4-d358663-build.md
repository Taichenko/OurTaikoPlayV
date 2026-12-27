# PR #4 `d358663` 构建记录（2026-12-25，待真机测试）

PR：<https://github.com/Taichenko/OurTaikoPlayV/pull/4>「补齐上游的歌单封面、演奏背景与咚酱换装」
（`feat/upstream-parity` → `perf/default-clocks`，基于 PR #3；**未合并**，PR #3 也仍未合并）。

- head：`d358663a33f08ba7acf86f0da64e86ba8c749e10`（20 个提交在 `ee209d1` 之上，其中首个 `b0205ca` 是 main 上的 docs 提交）
- 改动：66 个文件 +7014/−669；Claude 只在主机与 Vita3K 验证过，真机、真实账号、真实歌单封面均未验证。
- 内容：歌单封面（展开歌单文件夹时显示，下载校验 + 按哈希缓存）；演奏背景（谱面 `SCENEPRESET` 优先，其次文件夹，未指定部分随机；玩家 `ux0:data/ourtaiko/Stage/` 优先、下载的其次、自带最后；缺的过场下载最多等 20 s，过场显示「背景 n%」按 × 立即开演）；咚酱换装（官网选装扮，登录时取来；整套或头+身体，含颜色/化妆/小咚咚/背景；游客回默认；Entry/选曲/演奏/练习/结算都画）；贴图预算（背景最多 28 MB，先扣装扮占用）；重装扮每秒最多换 30 次姿势；单文件 >8 MB 或图片边 >2048 不读。
- 上游没有游戏内换装菜单、手动切换背景或自建歌单，所以本 PR 没有加这些按钮。

## Linux 构建（192.168.1.36：`/srv/share/OurTaikoV/OurTaikoPlayV-git`，本地分支 `pr4`，未合并）

- 构建命令：`VITASDK=/srv/share/tjapvita/vitasdk PATH=... bash port/scripts/build.sh --assets`
- `build/vita/OurTaikoPlayV.vpk`：**76,116,152 字节**
- SHA-256：`a463777a25407dd1fda90df97d0b09b6bb91277fadda7e4d5447e007b8bae1cc`
- `eboot.bin` SHA-256：`693becede7f3f3dbdfd70497d6588bd251e9215cf732f833b9aa57b715e3b372`
- zip 条目 154，CRC 全过。
- 与 Claude 的 macOS 包（76,059,524 字节，SHA-256 `83d4ef0bf2386530cedca1d7af02cb3066174a007e9fb21d8860c2a98b81af30`）为同一提交，大小/哈希不同源于两边 SDK 静态库版本差异。

## 部署

- 已拉回 Windows：`D:\OurTaikoPlayV\dist\OurTaikoPlayV.vpk`。
- 已覆盖上传到 Vita（192.168.1.104:1337）`ux0:/OurTaikoPlayV.vpk`，读回 SHA-256 一致。
- Vita 上先前是 PR #3 `ee209d1` 的包（`51b7fae4…`）。

## 待真机复测（Claude 的步骤，尚未执行）

1. 默认频率，关超频插件；联网打 3 首以上，看背景按谱面/文件夹/随机变化、缺背景时过场「背景 n%」等待，掉帧情况。
2. 过场显示「背景 n%」时按 ×，应立即开演。
3. 在网站选装扮后登录，看各画面（Entry/选曲/演奏/练习/结算）的咚酱；换游客应回默认。
4. 有歌单的账号：歌单排在分类后，展开文件夹显示封面。
5. 退出后、再次启动前取走 `ux0:data/ourtaiko/log.txt`（重启会改名为 `log_old.txt`）。

日志要点：`refused` 应为 0；`between frames` 不应出现；`stage: backdrop`（每首用了哪套背景）；`the Don wears another look`（装扮已穿上）；`the Don of the player`（取装扮失败原因）；`Don's poses`、`a long frame`、`held up`、`free KB`（掉帧和内存）。
