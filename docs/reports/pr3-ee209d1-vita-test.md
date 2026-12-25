# PR #3 `ee209d1` 真机测试与用户新反馈（2026-12-25）

被测构建：PR #3 head `ee209d1`（未合并），Linux 构建
`build/vita/OurTaikoPlayV.vpk` = **75,976,619 字节**，SHA-256
`51b7fae4c8ebef6a5bbbea8f5c767d0fdca8ff8bcfb1689b167b4de570feafff`，
`eboot.bin` SHA-256 `92cba3e7b2a3d5406a22e8604c1359068d6401a4c9c656af31bff2efe8d761b3`；
PS Vita 真机，clocks 333/222/111/111。

日志：`ux0:data/ourtaiko/log.txt`，**558 行，151,646 字节，0.438–810.924 s**（本地副本 C:\Temp\otpv-log.txt）。

## 本次确认（对照 Claude 的复测要求）

- **在线登录 / 在线曲库：已修复**
  - `11.973 net: 136 certificates`
  - `13.035 online: asking the mainland line` → `31.022 online: 877 and 2996 songs`
  - 6 次在线试听/数据：`online: an excerpt of 163–183 KB came in 501–918 ms`
  - 全部日志中 `malloc failure` **0 次**、`Could not resolve` **0 次**、没有任何 `net:` 错误行
- **24 秒卡死没有复现**：全程 810 s 连续运行；走过 Title(8) → Entry(0) → Select(1) → Loading(4) → Play(2) →
  Result(3) → … 多轮；Play 画面共 5 次（约 106 s、4 s、135 s、137 s、130 s），都正常到 Result；
  每屏都有 `screen … left after`；无 crash / abort / panic。
- **仍存在的性能问题（默认频率 333/222/111/111）**：37 条 `held up`、17 条 `a long frame`。
  - 最差 **505 ms @171.168 s**（Select 幕布后，`update 493,690 µs`，`song_select/box/box_chara/8.png` 未预读）
  - **195 ms @47.778 s**、**157 ms @242.389 s**（Loading，render 192.9 / 155.2 ms，GPU fence）
  - **148 ms @541.438 s**（长曲末段，render 147.1 ms，GPU fence 1；该曲 8265 帧 1 帧 late）
  - Select 上多次 130–140 ms render（32.863 / 222.719 / 240.254 s 等）；Select 幕布后一次 144 ms（update 114 ms）
  - 进入 Result 时 93–94 ms held up（164.059 / 386.303 / 545.114 s）
  - 其余时间（尤其演奏画面）基本 59.9 fps、0 late
- **资源**：`free KB` 56320 → 最低 **22528**（542.64 s，长曲演奏中）→ 结束 38912；`heap` 峰值 73880 KB；
  textures 峰值 **108540 of 113664 KB in 5 blocks**；`refused 0 lost 0`。
- 标题页：`18.215 the title page closes after 15015 ms, without the servers`（网络后来才齐，随后选曲拿到 877+2996 首）。
- 日志未区分真实账号登录与游客，也没有账号相关失败行。

## 用户新反馈的缺口（2026-12-25，计入待办）

- [ ] **换装功能**：目前缺少 Don 换装（上游有整套服装 / 头+身体的换装菜单与外观数据）。
- [ ] **歌单功能**：目前缺少歌单（账号歌单 / 自建歌单）相关界面与功能。
- [ ] **演奏模式的背景风格切换**：目前缺少演奏时的背景风格（stage / preset）切换（上游有多种背景风格 / 随机舞台）。
- [ ] **触控鼓输入延迟**：演奏界面的触控鼓（屏幕鼓）有可感受到的输入延迟，需要优化触摸→判定/音效/可视反馈的延迟。
- [ ] **3D Don 动画不顺畅**：3D 咚的动画有些不顺畅，**尤其是 GOGO TIME 刚开始那段时间**；建议按上游
  `Chara3D` / `DonLaneDriver` 的动作切换、拍同步、脸切换、Don 姿态预计算线程与帧 pacing 做一次全面检查
  （含 GOGO 开始时的 Sabi/SabiStart 切换、pose 线程是否晚于主线程、以及对应时段的 `held up`/`a long frame`）。

### 给 Claude 的备注
- 以上四条是用户真机体验后的功能/体感反馈，尚未逐项对照上游源码核实；请按上游 `OurTaikoPlay` 核对具体范围、入口和素材，拆成可验证的条目写进 `docs/TODO_CURRENT.md`。
- 上一次报告见 `docs/reports/pr3-3e16740-vita-log.md`（`3e16740` 的 24 s 卡死 + SSL failure）；本次 `ee209d1` 日志表明登录与卡死问题已解决，PR #3 尚未合并。
