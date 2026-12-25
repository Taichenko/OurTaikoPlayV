# OurTaikoPlayV 当前待办清单

更新时间：2026-12-25。当前快照：0.53 + 第一批总安装包（分支 `test/first-batch`，合并 PR #3 到 #13），`OurTaikoPlayV.vpk` 76,201,209 字节，
SHA-256 `a09adc1c96e8cc9ce92edd13f1b8cef668112fc3dc30354b012fd196bd225da5`，`eboot.bin` SHA-256 `8560296c73af82da65af3c14f86587ceab64e75735d5aa9087156f85decf2bf5`。在 macOS 上打的包，**没有在真机上跑过**。
真机步骤见 `docs/reports/first-batch-steps.md`。每个 PR 自己的安装包写在 `docs/pc28/README.md` 的各轮里。
PR #3 停在第三十六轮：75,922,622 字节，SHA-256 `70271f506c6ed425c4b51e858c6ec69507650742e3761176cd92406a6064c93b`。
PR #4 停在第三十九轮：76,059,524 字节，SHA-256 `83d4ef0bf2386530cedca1d7af02cb3066174a007e9fb21d8860c2a98b81af30`。

决定：**同屏双人暂不做**，两条轨道的画面只供幽灵对战和远程双人使用（2026-12-25）；幽灵、联机、远程、世界模式按 `docs/feasibility/` 的结论分步做；过长文字保持等比缩小；不做背景影片（BGMOVIE）；网页按钮显示二维码，不打开浏览器；登录用账号密码。

自动回归基准：TEST PULSE `score=1005500 good=131 rolls=99 max_combo=131`；文件夹曲库 `score=1000230 good=77 max_combo=77`。

## 真机反馈（0.53 + PR #3 ee209d1，2026-12-25，详见 docs/reports/pr3-ee209d1-vita-test.md）

- [ ] **换装功能**（第三十九轮已做，**待真机用选过装扮的账号确认**）：上游没有游戏内换装菜单，装扮在网站上选，登录时取来穿上
- [ ] **歌单功能**（第三十七轮已补封面，**待真机用有歌单的账号确认**）：上游只有账号与服务器的歌单，以文件夹出现，没有游戏内自建；移植版原来就有，只缺封面
- [ ] **演奏模式的背景风格**（第三十八轮已做，**待真机确认**）：上游没有手动切换，由谱面、文件夹指定，否则随机；缺的素材在过场时下载
- [ ] **触控鼓输入延迟**（第三十六轮已改，**待真机确认**；画面反馈的延迟没有降低）：触控鼓（屏幕鼓）有可感受到的输入延迟，需要降低触摸→判定/音效/可视反馈的延迟
- [ ] **3D Don 动画不顺畅**（第三十五轮已改，**待真机确认**）：3D 咚的动画有些不顺畅，尤其 GOGO TIME 刚开始那段时间；建议全面检查动作切换/拍同步/脸切换/Don 姿态预计算线程与帧 pacing（对照上游 Chara3D、DonLaneDriver）
- [x] PR #3 ee209d1 真机：登录/在线曲库已修复（136 certificates、877+2996 首、无 malloc failure、无 DNS 错误）
- [x] PR #3 ee209d1 真机：24 s 卡死未复现（810 s 连续运行，5 次演奏到 Result）
- [ ] PR #3 性能（第三十五轮已改，**待真机确认**；贴图上限没有降低）：Select/Loading 换场 130–195 ms 长帧、长曲末段一次 148 ms 渲染长帧、最低可用内存约 22 MB；PR #3 尚未合并

## 第五十五轮：联机演奏的房间画面（2026-12-25，见 pc28/README.md 同名小节）

- [x] 菜单、输入号码、房间大厅、图章、房主的操作、断线和被请出时的文字、头像；只在主机工具和测试包里有，正式版没有入口
- [ ] M3 选曲与抽选、M4 演奏、M5 结果：接法见那一节「还没有做的阶段」；接好后删掉 `refuse_round` 和 `draw_missing`
- [ ] 正式版接上入口时，把 nghttp2 的 MIT 许可（`port/app/src/third_party/nghttp2/COPYING`）放进包里，并去掉 `CMakeLists.txt` 里删 `room_bg.png`、`clock.png` 的一段
- [ ] **真机**（要用 `OTPV_BENCH=1` 的包，`ux0:data/ourtaiko/bench.txt` 写 `1 until 0 3000`、`3000ms rooms`、`60000ms note end`、`60 quit`，不登录）：一分钟内按「输入房间号」，用手指打几次 5 位号码，看会不会按错邻键；按「确定」应出现登录面板，× 关掉后写需要账号
- [ ] **真机**：同一次里看背景、板子的字是否清楚，进出画面有没有卡住

## 第四十九轮：幽灵的底层（2026-12-25，见 pc28/README.md 同名小节）

- [x] 读录像、按录像重判（`replay.cpp`、`strike_at`），取列表和录像（`online_replays.cpp`）；还没有画面使用，游戏里看不到变化
- [ ] 对战那一步：读谱时按 `p1`/`p2` 选对那一段，否则 `p2` 的录像放不对
- [ ] 选幽灵的画面要按分类筛选：曲库的文件夹（`OtpvFolder`）现在没有留下分类的编号
- [ ] **真机**：有了选幽灵的画面后，取一份录像从头放到尾，六个数字应与列表上的相同；取的途中断开 Wi-Fi，约 10 秒内应有错误提示，画面不卡
## 第五十二轮：联机画面的零件（2026-12-25，见 pc28/README.md 同名小节）

- [x] 板子与焦点、房间号键盘、成员牌和成员行、图章、提示条、再按一次、确认框；三种语言，按键和触摸都能用
- [ ] 接到真正的画面上：现在正式版里没有入口，也没有代码调用它们
- [ ] **真机**（要用 `OTPV_BENCH=1` 的包，`ux0:data/ourtaiko/bench.txt` 写 `1 until 0 3000`、`300 gallery 2 4 zh`、`600 shot members`、`60 quit`）：看成员牌的名字和 16 个图章的字是否看得清
- [ ] **真机**：接上画面以后，用手指打 5 位房间号，看相邻的键会不会按错
- [ ] 远程双人的座位牌、演奏中的成员计分牌还没有做
## 第五十四轮：1P、2P 两侧谱面（2026-12-25，见 pc28/README.md 同名小节）

- [x] 能读同一难度指定的一侧，摘要、在线目录和交成绩也按侧别对应；还没有模式使用，单人演奏、曲目列表和成绩键不变
- [ ] 幽灵、远程接上时照那一节「怎样取对应的一侧」做；读谱和摘要不要放在主线程
- [ ] 段位指定 `side` 而列表留的是另一侧时仍说没有谱面，上游能打；要不要改由用户决定
- [ ] **真机**：从第一批总安装包更新后，第一次启动不应重新扫描歌曲；打一首有 1P、2P 两侧的在线歌（单人），谱面和成绩应与从前一样
- [ ] **真机**：幽灵接上后，选一份 P2 的录像，两条轨的音符应相同，敲击对得上
## 第五十一轮：远程双人的对时与播出（2026-12-25，见 pc28/README.md 同名小节）

- [x] 对时、反馈延迟、敲击分批与重发、对方敲击的播出、约定开始时刻的换算；与上游 C# 逐位一致。还没有任何模式使用
- [ ] R3 会话、R4 演奏照「怎样接」一节调用；`strike_at` 要能不出声、不放动画，`game.c` 要给出「把座位判定到某一刻」的入口
- [ ] くす玉在远程双人里当作各自的气球（`Kusudama.Separate`），以及对应的上游测试：R4
- [ ] **真机**（接上 R3、R4 以后）：两台机器或与电脑上的上游客户端打一首，看日志里那行 `delay … ms, … strikes, …% late`，记下延迟和迟到的比例
- [ ] **真机**：约定时刻到真正出声差多少，每次是否一样
## 第五十轮：联机演奏的房间会话（2026-12-25，见 pc28/README.md 同名小节）

- [x] 找房间服务器、取会话、房间会话（加入、离开、重连、心跳、上报与推送）。**还没有画面调用它**，正式包里没有这部分代码
- [ ] M2–M5 接上画面和演奏；接上时把 nghttp2 的 MIT 许可放进安装包
- 现在没有可以在真机上做的步骤：没有入口，测试包的 `room` 动作只连本机
- [ ] **真机**，M2 以后：用账号开一个私人房间，看从按下到进房间要多久、那一刻画面停不停
- [ ] **真机**，M2 以后：在房间里关掉 Wi-Fi 约 2 秒再打开，应当显示正在重连，然后回到同一个房间；关掉 20 秒以上，应当提示连接断开并回到菜单
- [ ] **真机**，M2 以后：在房间里让 Vita 休眠再唤醒；在房间里登出；在「正在加入」时按 × 和直接退出游戏
- [ ] **真机**，M2 以后：退出后取走 `ux0:data/ourtaiko/log.txt`，看 `multi:` 开头的几行和 `free KB`

## 第四十七轮：读谱与上游一致（2026-12-25，见 pc28/README.md 同名小节）

- [x] 注释、`COURSE:Ura`、缺 `#END`、小数逗号、读不了的 `#SCROLL` 等全部照上游读；旧成绩的键不变
- [ ] **真机**：打一次 Fanmade「Black Widow (新版)」魔王，听 44.8 秒以后和曲末的音符是否跟着音乐（从前晚 0.93 到 1.93 秒）
- [ ] **真机**：更新后第一次启动会重新扫描歌曲，看要多久；再看以前打过的歌，成绩是否都在
- [ ] 上游会整首拒绝的谱面（不认识的 `COURSE:`、同一难度写两次）要不要也不列出：现在照样列，没有改

## 第四十六轮：联机的底层（2026-12-25，见 pc28/README.md 同名小节）

- [x] gRPC 传输（`grpc_line.c`）和谱面摘要（`chart_digest.cpp`），还没有任何模式使用
- [x] 读谱：`/* */` 注释被当成谱面内容等差别（第四十七轮已改）
- [ ] **真机**：测试包的 `line` 动作连一次电脑上的假服务器
- [ ] 与真实的上游客户端核对一次 `d1:` 摘要
- [ ] 联机模式用上传输时，把 nghttp2 的 MIT 许可放进安装包

## 第四十五轮：上传录像的时间原点（2026-12-25，见 pc28/README.md 同名小节）

- [x] 录像时间改为从音乐开头算，与上游一致；判定和计分没有改
- [ ] **真机**：用账号在 `OFFSET` 不为 0 的歌上打一局并上传，再用上游客户端看这份录像，敲击应当对得上音符

## 第四十四轮：音频（2026-12-25，见 pc28/README.md 同名小节）

- [x] 设置「声音」加「统一歌曲音量」（默认开），「演奏」加「自动校正谱面偏移」（默认关），规则照上游
- [x] 同一种音效再响就从头放，不再叠加、不再抢走别的声音；选曲音乐响了 1.9 dB
- [x] 日志分别记录触摸到鼓声、到判定、到画面
- [ ] **真机**：连打几首大小声不同的歌，看音量是否整齐，有没有爆音；在设置里关掉再听一次
- [ ] **真机**：带大音符和连打的歌快速敲，听有没有少一下、有没有咔嗒声
- [ ] **真机**：打开「自动校正谱面偏移」，先停在一首本机歌上听一会再进，再直接进一首在线歌。看「正在加载音频…」要等多久，按 × 能不能马上开演
- [ ] **真机**：退出后、再次启动之前取走 `ux0:data/ourtaiko/log.txt`。看 `sound: starved 0 late 0`（应仍为 0）、`clipped`、`touch drum:` 两行、`measured …` 末尾的毫秒数、`AutoOffset …`、`free KB`
- [ ] AUTO 的鼓声没有像上游那样提前响，平均晚约 8 ms

## 第四十三轮：曲库与换场的长帧（2026-12-25，见 pc28/README.md 同名小节）

- [x] 曲库在后台做好，主线程只接手；成绩按打过的谱面填
- [x] 写账号文件不再占着锁；打开「3D 咚酱」不再在主线程读文件
- [x] Loading 每帧的预算、幕后做字形的上限；主线程等锁时提高持锁线程的优先级
- [ ] **真机**：照 PR #4 那次的流程走一遍：登录、进选曲、打两首、回选曲。退出后、再次启动之前取走 `ux0:data/ourtaiko/log.txt`
- [ ] 日志对照以下各行（改前毫秒数）。`held up` 行尾的 `work:` 会写时间花在哪里：
  - Entry `screen 0`（56）：若仍出现，看有没有 `locks`、`longest in the account`
  - 首次进选曲 `screen 1 behind the cover`（119）：`songs and scores` 应从 81 降到个位数
  - 首次 Loading `screen 4`（188）：若有 `locks`，看 `had it` 前面是谁；若没有，说明不是等锁，要另找原因
  - 第二次 Loading `screen 4`（51 / 37 / 40）、回选曲（59）、进结算 `screen 3`（55）：看 `glyphs`、`textures`、`longest in`
- [ ] **真机**：`between frames` 应当没有，`sound: starved 0 late 0`，`free KB` 最低值不应低于 19456
- [ ] **真机**：在设置里关掉再打开「3D 咚酱」，画面不应停住，咚酱稍后出现
- [ ] 如果还留着 PR #4 那份 `otpv-log.txt`：里面 3 行 `a long frame` 和 `28.040`、`173.418` 两行 `held up` 的全文能直接验证上面的推断

## 第四十二轮：在线状态与好友上线（2026-12-25，见 pc28/README.md 同名小节）

- [x] 登录后向网站上报在做什么；互关好友上线时右下角弹卡片，演奏中到达的回菜单再弹
- [ ] **先确认网站**：`/api/v2/game/presence` 上线了没有。12 月 25 日不带账号访问得到 404
- [ ] **真机**：用有互关好友的账号登录，停在选曲。请好友打开游戏，约半分钟内右下角应当弹出「开始游戏了」
- [ ] **真机**：自己演奏时请好友上线，演奏和结算画面不应弹，回选曲后弹一次
- [ ] **真机**：换成游客后不应再弹；好友那边应当看到自己离线
- [ ] **真机**：退出后、再次启动之前取走 `ux0:data/ourtaiko/log.txt`。看 `presence:` 开头的行，以及 `held up`、`a long frame`、`free KB`

## 第四十一轮：结算的评价板（2026-12-25，见 pc28/README.md 同名小节）

- [x] 换上上游的新图标和三种语言的新文案；选中框、牌子边缘、触摸按上游改正
- [x] 图标每次构建都重做，不会再用到旧图；`strings.py --check` 通过
- [ ] **真机**：登录后手动打完一首还没评价过的在线谱面，在结算按 ○。应当出现「好评 / 不评价 / 何意味」和三个新图标；左右键和触摸都试一下。选了会真的投票，只想看就按 ×
- [ ] **真机**：先翻到「判定详情」再按 ○，评价板应当同样出现；看它出现时有没有卡一下，日志里不应有 `held up, screen 3`

## 第四十轮：标题页、Entry 首页与登录面板（2026-12-25，见 pc28/README.md 同名小节）

- [x] 登录面板对齐上游：保存提问页、游客说明、没有保存的账号、关掉 3D 角色时的头像位、进度文字
- [x] 「远程双人」「世界」的牌子、星数按钮、暗号和存盘都已接好；两个模式还没有做，所以现在不显示
- [ ] **真机**：在 Entry 点星数按钮，应当只出现二维码；关掉后牌子还是五块，画面不闪
- [ ] **真机**：打开设置，在左侧栏按 ↑↑↓↓←→←→ 再按 ○，应当只是进入那一页，没有任何提示
- [ ] **真机**：登录一个账号并选「仅本次使用」，返回 Entry 再参加。圆环上应有这个账号，写着「仅本次」，选它不用再输密码；重启游戏后它应当不在了
- [ ] **真机**：在设置里关掉 3D 角色再打开登录面板，圆环上应是圆形头像位，不是空的
- [ ] 做好远程双人或世界模式后，在 `port/app/src/modes.h` 填上画面编号

## 第三十九轮：换装（2026-12-25，见 pc28/README.md 同名小节）

- [x] 登录时取账号的装扮并下载，Entry、选曲、演奏、练习、结算都穿上；离座换回默认
- [x] 背景的贴图预算扣掉装扮占的部分，演奏中不再临时开内存
- [ ] **真机**：先在网站上给账号选好装扮，再登录。看各画面的咚酱对不对、登录要等多久、演奏是否掉帧；换成游客应当变回默认
- [ ] **真机**：退出后、再次启动之前取走 `ux0:data/ourtaiko/log.txt`（已经重启就连 `log_old.txt` 一起带）。看 `the Don wears another look`、`the Don of the player`、`refused`（应为 0）、`between frames`（不应出现）、`Don's poses`
- [ ] 模拟器里 100 号装扮迟到的帧数忽多忽少，电脑负载太高，没有结论

## 第三十八轮：演奏背景（2026-12-25，见 pc28/README.md 同名小节）

- [x] 按谱面、文件夹的预设选背景，没有就每部分随机；段位、练习用各自的
- [x] 缺的文件在过场幕后下载，最多 20 秒，× 取消；玩家可以放自己的 `Stage` 文件夹
- [ ] **真机**：联网打三首以上，看背景是否每次不同、过场等多久、是否掉帧；日志看 `stage: backdrop` 与 `refused`（应为 0）
- [ ] **真机**：过场显示「背景 n%」时按 ×，应当马上开演

## 第三十七轮：歌单（2026-12-25，见 pc28/README.md 同名小节）

- [x] 展开歌单文件夹时显示它的封面
- [ ] **真机**：用有自建或收藏歌单的账号登录，看歌单是否排在分类后面、封面是否出来

## 第三十六轮：触屏鼓的延迟（2026-12-25，见 pc28/README.md 同名小节）

- [x] 鼓声在看到手指时就响，不等下一帧；声音缓冲减半。按周期计算，平均 34.7 → 17.3 ms
- [x] 触摸按自己的时刻判定（上游 PressTimeMap），不再按帧的时刻
- [ ] **真机**：触屏鼓打一首歌，判定偏移先归零。听鼓声是否跟手、有没有爆音；日志看 `touch drum:` 一行，以及 `sound: starved … late …` 是否仍为 0
- [ ] 画面反馈仍约 48 ms（三帧排队），没有改

## 第三十五轮：咚酱动画与剩余长帧（2026-12-25，见 pc28/README.md 同名小节）

- [x] 咚酱的姿势按实际步长预做，GOGO 开始与结束提前准备
- [x] 贴图用的 32 MB 主内存启动时一次申请，演奏中不再临时申请
- [x] 最好成绩的填写加快；成绩文件与待上传成绩改由后台线程写
- [ ] **真机**：不改频率，从标题页走到选曲，打一首带 GOGO 的歌和一首长曲，各看完结算再返回选曲。看 GOGO 开头的咚酱是否连贯
- [ ] **真机**：退出后、**再次启动之前**取走 `ux0:data/ourtaiko/log.txt`（重启会把它改名为 `log_old.txt`，已经重启就两个都带）。看 `between frames`（不应出现）、`Don's poses`、`a long frame`、`held up`、`free KB`
- [ ] 进入结算约 94 ms 的停顿原因没有确认，等上面的日志

接下来按顺序各做一轮：触控鼓延迟、背景风格、换装、歌单。

## 第三十四轮：在线登录（2026-12-25，见 pc28/README.md 同名小节）

- [x] OpenSSL 的锁不再占用内核信号量；证书没读全时下次重读
- [x] 选好账号或游客后，没连上的曲库立刻再取一次
- [ ] **真机**：用真实账号密码登录一次；选游客看在线曲库。日志应有 `net: 136 certificates`，不应再有 `malloc failure`

## 第三十三轮：60 帧下的跳帧与长帧（2026-12-25，见 pc28/README.md 同名小节）

- [x] 每帧按它将要显示的刷新来画，慢帧之后不再忽快忽慢；按键仍按真实时刻判定
- [x] 图片、字体、谱面、歌词、舞台由后台线程读取；幕布等画面到齐再拉开
- [x] 直接画进显示缓冲，设置、登录、搜索的半透明层合并
- [x] AUTO 时不显示触屏鼓；演奏中 SELECT 不再切换 AUTO
- [ ] **真机**：不改频率、不开超频插件，从标题页走到结算再返回选曲，打开一次设置和登录，带回 `ux0:data/ourtaiko/log.txt`（看 `on the display`、`held up`、`a long frame`、`free KB`）
- [ ] **真机**：看画面颜色、最上和最下两行、文字有没有缺字
- [ ] 段位模式从第一首打到第三首走一遍

## 第三十二轮：默认频率（2026-12-24，见 pc28/README.md 同名小节）

- [x] 启动时改为 333/222/111/111，不再超频
- [x] 看不见的像素不画、咚酱的姿势提前做、曲终动画提前读图
- [x] `log.txt` 按画面写帧数、迟到的帧、最慢的一帧和真实的 GPU 用时
- [x] 真机约 24 秒离开入口时黑屏卡死：内核信号量用完后，后台线程拿着锁空转。锁改在联网前建好，等待出错时放开锁
- [ ] **真机**：确认不再卡死；标题页 5.6 秒处 613 ms 的长帧原因未查明
- [ ] **真机**：默认频率下走一遍标题页到结算，带回 `ux0:data/ourtaiko/log.txt`，看 `screen` 开头的行
- [ ] 设置面板、登录、结算换页的像素量没有降到一半，真机不够时先看这几处；可以省掉整屏拷贝

## 第三十一轮：里谱面切换（2026-12-24，见 pc28/README.md 同名小节）

- [x] 魔王列上按一次右键就切换表／里（上游是十次）；提示文字改为「切换到里谱面」
- [x] 翻面动画拆成小图、提前在别的线程解码，切换时主线程不再读图
- [ ] **真机**：在有里谱面的歌上来回切换几次，看是否还掉帧

## 第三十轮：选曲试听（2026-12-24，见 pc28/README.md 同名小节）

- [x] 试听与封面有自己的线程和连接，不再等上传、曲库解析、GitHub 星数
- [x] 下载过的歌直接用卡里的音频试听，不联网也能听；听过的试听保留 32 段
- [x] 快速翻歌不再反复断开连接；失败重试一次，结果写进 `log.txt`
- [x] 联网线程、图片解码线程各等各的条件变量：几个线程等同一个时通知偶尔会丢，停在歌上也没人去取试听
- [x] 证书库全局只解析一次；Vorbis 转 16 位改用 NEON
- [ ] **真机**：停在服务器歌曲、下载过的歌曲、本地歌曲上各听一次；没有声音时把 `ux0:data/ourtaiko/log.txt` 带回来（看 `excerpt` 和 `net:` 开头的行）

## 第二十九轮：多语言、回放来源、操作类型示意图（2026-12-24，见 pc28/README.md 同名小节）

- [x] 界面：简体中文、English、日本語，默认跟随主机；歌名、分类、段位、称号跟随语言
- [x] `strings.py` 检查漏标、漏译、占位符、缺字，已接入 `test.sh`
- [x] 回放注明来自 PS Vita：只发给声明支持的服务器（`docs/REPLAY_CLIENT.md`）
- [x] 操作类型示意图按 PCH-1000 的样子重画
- [ ] **服务端**：接受回放的 `client`，并在目录里声明 `scoreReplayClientVersion`；在此之前发送的都是普通回放
- [ ] **真机**：三种主机语言下的首次启动；系统键盘的标题；换语言后的选曲界面
- [ ] 请母语者看一遍自己翻译的英文和日文（CSV 里 `upstream` 为空的行）

## 第二十八轮：标题页、按键指示、触屏鼓、操作类型、LiveArea（2026-12-24，见 pc28/README.md 同名小节）

- [x] 标题页，期间在后台准备；启动海报淡入标题页
- [x] 四个界面的按键指示；L / R 跳选；摇杆选歌
- [x] 触屏鼓默认显示；操作类型 A–G 与示意图；自定义键位另存
- [x] 结算单击任意处继续，与滑动、停留区分
- [x] 应用图标、LiveArea、启动海报
- [ ] **真机**：从 LiveArea 到入口走一遍；触屏鼓多指；两个摇杆；结算的单击与滑动
- [ ] 标准频率（333/222/111/111）下稳定 60 帧：见第三十二轮，等真机测量
- [x] `game/ending/*` 没有预读：第三十二轮改为提前读

## 第二十七轮：设置面板、命名牌、服务器状态文字、账号密码登录（2026-12-24 04:0x，见 pc28/README.md 同名小节）

- [x] 设置面板：按键、演奏、画面、声音、账号、个性化设置、侧栏
- [x] 自定义判定范围、输入延迟、触屏鼓、分组音量、21 组音色、帧率显示
- [x] 演奏选项按上游规则恢复默认（自动演奏每次从关闭开始）
- [x] 命名牌素材随包附带，不联网也显示
- [x] 选曲页的服务器状态只在搜索时出现
- [x] 登录改为账号密码
- [ ] **真机：用真实账号密码登录一次**；失败时把 `ux0:data/ourtaiko/log.txt` 带回来
- [ ] 真机：为什么连不上 net.ourtaiko.org（看 `log.txt` 里 `online` 开头的行）
- [ ] 真机：触屏鼓多指敲击、各组音量和音色的听感
- [ ] 没做的设置：轨道不透明度、自动偏移、响度均衡

## 第二十六轮：真机的加载、帧率、爆音、缺图与抖动（2026-12-23 23:3x，见 pc28/README.md 同名小节）

- [x] 显存统一分配；顶点区按 GPU 进度轮换（缺图、闪烁）
- [x] 输出缓冲轮换，解码与混音分开（爆音）
- [x] 图片打包、按页预读、舞台动画线程读取、曲库缓存（加载）
- [x] 合并绘制、Don 蒙皮用 NEON、线程分核、字形限时（帧率）
- [x] 真机日志 `ux0:data/ourtaiko/log.txt`
- [x] 真机复测（2026-12-24 反馈：可以流畅游玩）
- [ ] 日志里的 `late` 在真机上是否基本不增加
- [ ] Windows 上重新构建一次（CMake 配置时要用到带 Pillow 的 Python 3）

## 第二十五轮：Vita3K 的报错、分歧谱面的回放、账号歌单、段位道场（2026-12-23 11:5x，见 pc28/README.md 同名小节）

- [x] 查明 Vita3K 启动时的 `Unhandled EXC_BAD_ACCESS`：模拟器自己的贴图写保护，不影响运行，不用改
- [x] 分歧谱面开了随机也附带回放
- [x] 账号自己的歌单
- [x] 段位道场全流程：选段位、三首连打、结算、升段演出、本机记录、上传
- [x] 核对排行榜：上游单人模式没有，从待办里去掉
- [ ] 用真实账号核对：段位成绩上传、授予段位后的名牌、账号歌单
- [ ] Vita3K 或真机上看一次合格后的升段演出；真机帧率与声音
- [x] 「Black Widow (新版)」魔王的 `chartHash` 与服务器不同：谱面里有 `/* */` 注释，移植版当成了音符（第四十六轮查明，第四十七轮已改）

## 第二十四轮：停顿、名牌升段特效、歌词、MP3、成绩上传、网页二维码（2026-12-23 09:5x，见 pc28/README.md 同名小节）

- [x] 难度面板第一次打开、新在线曲名的停顿（Vita3K 里只剩遮幕下的读取）
- [x] 名牌的升段特效和空白标签（上游只有段位道场的结算会播放升段特效，第二十五轮已接上）
- [x] 歌词（LRC / SRT / VTT / ASS / SSA）与设置里的开关；Shift_JIS 谱面；WebP 的 BGIMAGE
- [x] MP3 歌曲：用主机自带的解码器，起点和长度与 libbass 一致
- [x] 成绩上传：离线排队、固定的幂等键、回放记录；登录后显示账号的最高分
- [x] 入口的反馈 / GitHub 按钮改为显示二维码
- [x] 投票地址不对（一直是 404），已改正；中途用过自动演奏的成绩不再算玩家的
- [ ] 用真实账号核对：成绩上传、账号最高分、投票
- [ ] 真机：MP3 解码、后台生成文字、上传时演奏是否掉帧

## 第二十三轮：演奏页三处问题、名牌、封面、练习模式、「关于」（2026-12-23 08:4x，见 pc28/README.md 同名小节）

- [x] 背景在第一个音符前不动、音符和舞者抖动、满魂后的黑线
- [x] 名牌图层与动画；在线封面、头像（PNG / JPEG / WebP）；登录过期提示；账号圈上的咚酱静止像
- [x] 练习模式与暂停菜单的全部选项；入口的「关于」
- [x] 后台解码图片，预先生成面板文字
- [x] （第二十四轮）难度面板第一次打开的停顿；新在线曲名的文字生成
- [x] （第二十四轮）名牌的升段特效和空白标签
- [ ] 真机：后台解码、歌曲时钟、练习变速的声音
- [ ] 用真实账号核对头像和名牌

## 第二十二轮：线性光、描边、各画面逐帧核对（2026-12-23 06:5x，见 pc28/README.md 同名小节）

- [x] 所有画面按线性光混合，文字描边与上游同宽，按字号缓存字形
- [x] 入口、选曲、难度、演奏、暂停、结算的动画逐帧核对并修正
- [x] 登录 / 搜索面板的毛玻璃；设置面板的上游底色
- [x] 图片在遮幕下预读，难度面板和结算演出不再停顿
- [ ] 真机：伽马表面、毛玻璃、读图停顿、帧率
- [x] 分类背景第一次出现、面板文字第一次生成时的停顿（第二十三轮，剩余部分见该轮）
- [x] （第二十三轮）名牌动画图层；在线封面与 JPEG 封面；登录过期提示；练习模式的暂停选项；账号圈上的咚酱静止像

## 第二十一轮：选曲背景条纹、加载过场逐帧还原（2026-12-23 06:0x，见 pc28/README.md 同名小节）

- [x] 选曲背景滚动到接缝时的横条纹
- [x] 加载过场：左右幕布、线性光混合、描边、右侧角色曲线、图片预读；66 帧与计算出的上游基准对比
- [x] 歌曲倒计时改为幕布完全打开后两秒
- [x] 其他画面的半透明混合（线性光）和大字描边宽度（第二十二轮）
- [ ] 真机：GPU 伽马表面（日志 `OTPV_LINEAR`）、过场帧率
- [ ] 有 Unity 许可证后，用真正的 Unity 画面替换计算出的基准

## 第二十轮：搜索、滑动、登录、在线曲库、评分、偏移、Vita3K（2026-12-23 04:1x，见 pc28/README.md 同名小节）

- [x] 偏移 A / B 设置与结算页校准；在线谱面的评分询问
- [x] 搜索 / 排序对话框、触摸滑动；入口账号面板与扫码登录
- [x] 在线曲库：列表、试听、下载、离线再玩
- [x] Vita3K 部署、自动操作脚本与 CPU 计时；修掉 mutex 不上锁、贴图过早释放、演奏中解码图片
- [x] 每帧 CPU：Don 蒙皮、文字合批、图片查找
- [ ] 用真实账号登录一次（第二十七轮起是账号密码），确认账号保存和投票
- [ ] 真机：帧率、下载速度、键盘、`account.dat` 与本机绑定
- [x] 剩余停顿：难度面板、结算（第二十二轮）；其余见第二十二轮
- [x] MP3 歌曲、歌词、成绩上传（第二十四轮；封面：第二十三轮）

## 第十九轮：选曲、难度、过场、结算、菜单音乐、入口（2026-12-23 02:3x，见 pc28/README.md 同名小节）

- [x] 选曲轮盘与文件夹 / 返回 / 随机板；难度选择、表里切换、选项面板；场景遮罩与彩虹幕布
- [x] 结算 ResultSequence、跳过、提示音与语音、过关背景、满槽火焰、判定详情
- [x] 菜单与结算 BGM、选曲试听；入口加入与模式板（仅已有功能）
- [x] 文字按上游规则选字体（zh.ttf、faces.bin）
- [ ] 真机：新的流式音频引擎、`refresh_fonts` 重开字体时的停顿、三个字体的内存
- [x] 按字号缓存字形，替代 vita2d_font（第二十二轮）
- [x] 音频 / 判定偏移设置，以及结算页的校准按钮（第二十轮）

## 第十八轮：Mine / AdLib / Kadon 与音符表情（2026-12-23 01:4x，见 pc28/README.md 同名小节）

- [x] Mine `C`、AdLib `F`、Kadon `G` 的解析、判定、绘制和音效
- [x] 大音符张嘴 / 闭嘴方向、气球音符表情；漏掉的音符不显示不可；大玉自己的破裂音效
- [x] 纵向 `#SCROLL` 时连打条转向尾部（第二十二轮）
- [ ] 同一帧内两色按键的真实先后

## 第十七轮：谱面分歧、#LANE_ALPHA、BGIMAGE、车道层级（2026-12-23 01:4x，见 pc28/README.md 同名小节）

- [x] TJA 解析器按 TJAParser v0.24.0 重写，固定 SHA-256 6 / 6 一致
- [x] `#BRANCHSTART` 动态路线、`#SECTION`、`#LEVELHOLD`；BranchLaneView + BranchChange
- [x] `#LANE_ALPHA`；BGIMAGE 背景图
- [x] 判定改为咚 / 咔分队列；漏掉的音符继续滚出车道；音符文字按 NoteMoji
- [x] 车道不再裁剪，判定光圈在封面之上；ModifierBadges 与 prefab 一致
- [x] BGMOVIE：决定不做（暂停菜单的背景图开关：第二十三轮；WebP 背景图：第二十四轮）
- [x] 自动演奏连打 30 次 / 秒（第二十二轮，基线 rolls 已更新）
- [ ] 连打计分的精确时长（TJAParser ScoreDuration）
- [ ] 真机：BGIMAGE 解码与缩小、去掉车道裁剪后的画面

## 第十六轮：3D Don 入口 / 选曲 / 结算 / 结尾（2026-12-23 01:2x，见 pc28/README.md 同名小节）

- [x] 入口 EntryIn → EntryLoop 与跃入轨迹、名牌；选曲 SelectLoop 与选项 PanelUp / PanelDown
- [x] 结算 Normal / MissNormal → Miss6，0.865 倍；去掉没有依据的跳动和底图交替
- [x] 结尾 FullCombo（DonLaneDriver.OnEnding），结尾期间继续驱动动作
- [x] 入口名牌 200 ms 淡入；登录面板的 DonEntrance（第二十二轮）
- [ ] 真机：菜单里 don3d_prepare 的开销

## 第十五轮：3D Don 逐像素深度与 DonComposite（2026-12-23 01:2x，见 pc28/README.md 同名小节）

- [x] Don 画进自己的 640×640 目标（深度测试、4 采样、背面剔除），再按 DonComposite.shader 合成
- [x] 描边改为 DonModel.shader 的背面外壳：线宽 3.75 设计单位（原来 1.875）、颜色 (63,63,63)（原来 13）
- [x] 身体贴图 REPEAT + 线性空间过滤（鼓身浅色带）；Miss / 满槽 tint 按线性空间烘焙
- [x] 气球停手 400 ms 的 BALLOON_NOBEAT 从未播放、再敲不回 LOOP：已修
- [x] Vita3K 验证 GXM 离屏目标：`OTPV_MODEL target=1`，画面正常（第二十轮）；真机未测
- [ ] MSAA resolve、脸部贴图过滤、最终混合仍在 sRGB 值上做（上游是线性空间），边缘略有色差
- [ ] 456 良基线谱面不在 Mac 上；需在原机复跑一次

## 第十四轮补：3D Don 外表修正（2026-12-23 07:2x，见 pc28/README.md 07:2x 小节）

- [x] 脸平面按 `DonPart.FitFacePlane` 放大 4/3（脸宽 0.1824 m），眼睛/嘴大小对上参考
- [x] 脸号按动作 EXTRA 轨迹的 cell 取（Normal 帧 0..39 为 4 号脸），不再固定 0 号。
- [x] 修复粗黑边：面积 >40 设计 px² 的三角形细分至 3 层后再按深度画（8086 tris/帧），
      脸盘/脸平面加深度偏移代替 z-buffer（Python 逐像素 z-buffer 参考渲染比对一致）
- [ ] 轮廓 pass 仍偏细/有锯齿（无 MSAA、无 composite 16-tap）
- [ ] 细分后 CPU 绘制量约 3 倍，需真机 OTPV_PERF 复核

## 第十四轮：3D Don 接入（2026-12-23 06:3x，见 pc28/README.md 06:3x 小节）

- [x] don_bake.py：cos/0.glb + 19 段演奏动作（60 fps 蒙皮矩阵 uint16 量化）+ 1P 调色贴图 + 脸表 → skin/don（don3d.bin 1.10 MB）
- [x] don3d.c：Chara3D 动作状态机（BPM/拍同步、一次性回 prev、脸来自 EXTRA 关节）、CPU 蒙皮、固定正交投影
- [x] DonLaneDriver：GOGO/满槽/过线/Miss 连击/连击 Combo/气球/大玉 + 线性空间的 Miss / 满槽 tint；持气球改到 (615,180) 并盖到 lane 上
- [x] 渲染：全局深度排序 + 同贴图合并批次；轮廓 pass（法线外扩 1.875·COLOR_0.g，实心黑）；gfx_texture_draw_tris / gfx_solid_tris
- [x] 接入演奏页（替换 2D pc_don）、main_vita/main_host 根目录、CMake、VPK 含 skin/don 四个文件
- [x] 逐像素深度、2× 超采样 + 4×MSAA、16-tap composite 边缘（第十五轮，主机已验证；真机未测）
- [x] 入口/选曲/结算的 Don（第十六轮）
- [x] FullCombo 结尾（第十六轮）、金色满槽 tint（第十五轮）
- [ ] 真机 OTPV_PERF 性能未测

## 第十二轮：演奏界面再审计（2026-12-23 05:3x，见 pc28/README.md 05:3x 小节）

- [x] StageRendaView：连打命中随机播 renda/common_0 的 hit_0..5（±375/±15 偏移，整屏，最多 24 个并发）；staging 加 renda/common_0
- [x] NoteArcView 大音符烟花尾迹：42 帧 trail、9 个位置、firework.png 13 帧
- [x] TimingFeedback：.45s 显示、末 .12s 淡出；offset 0 白色；保留符号 + AwayFromZero
- [x] ModifierBadgeView：网格 (170,77) 44px×3 列；auto/speed(>1.0)/doron/abekobe/kimigure/detarame
- [x] ScoreAddition 池（16 行并行）、橙色 (254,102,0)、连打/气球 +100 也重开 TextStretch(0.45)
- [x] 核对 Judgment 拉伸=TextStretch 正确；ComboView 阈值/间距与 prefab 一致
- [x] BranchLaneView + BranchChange（第十七轮）
- [x] #LANE_ALPHA、ChartBackdropView 的 BGIMAGE（第十七轮）；影片仍未支持
- [x] 3D Don 已接入（第十四轮）；Otanim part RGB 与 Hermite 两条经核对不影响已打包的素材（第十七轮）

## 第十一轮：演奏界面保真（2026-12-23 05:1x，见 pc28/README.md 05:1x 小节）

- [x] （已作废：上游把 crowd 画在屏幕外，第二十二轮移除）crowd 不可见根因：otanim 坐标为视图中心基准，改为围绕下带中心绘制（满槽 gauge>=10000）
- [x] 魂槽 pending CellFade（1p_bar_fade/bar_clear_fade/bar_clear_transition_fade，450 ms，solid 隐藏新格）
- [x] 彩虹按 SoulRainbow*.anim 精确 A/B 帧与 alpha（0.6 s 入场 + 0.6 s 循环、75 ms/帧）
- [x] DrumrollCounter 生命周期 2.698 s、alpha 2.532→2.698；爆气球计数显示 0
- [x] HitRing 大音符 cel 0/.04/.06/.08、alpha .15→.25、时长 .25 s
- [x] GaugeHitEffect 阶梯色 (253,249,0)/(255,161,55)/(230,41,55)
- [x] ComboGlimmer y 上升 0..14 px/0.2334 s、0.25 s 回落、行错开 1/6 s
- [x] GOGO 火与 6 个爆炸位置改为 prefab 数值
- [x] 新增演奏 HUD 评级徽章 PlayScoreRank（play_bake.py → play_clips.h，2.6833 s 漂移淡出）
- [x] otanim 子帧缓动（Otanim.Sample 的 toward 插值：角点 + alpha；verify48 header 区 7,724 px 变化）
- [ ] otanim 的 RGB part 着色未实现（只用了 alpha）；已打包的 common_0 没有带颜色的绘制，加入其它舞台时再做
- [ ] 演奏 HUD 其它近似项逐 prefab 核对（NoteLane PlayerIcon/ModifierBadges、连打&气球互斥等）

## 第十轮：Ending 抽搐根因（越界读取）+ crowd（2026-12-23 04:4x，见 pc28/README.md 04:4x 小节）

- [x] ending_bake 曲线 n 改为去重后数量（832/1352 条此前越界读相邻数组 → 抽搐）；烘焙自检 0 不匹配
- [x] Ending 全通道按原版 Infinity 切线做 step 采样（源数据为常量插值）
- [x] （已作废，同上）演奏界面补 crowd/common_0 full/release（满槽按拍数播放、离满槽播 release）
- [ ] 演奏界面继续核对：HUD 逐 prefab、renda 连打角色、GOGO/烟花、气球/连打计数位置等

## 第九轮：按源码消除“猜”的公式与数据（2026-12-23 04:2x，见 pc28/README.md 04:2x 小节）

- [x] 真打计分 ShinuchiScoring（连打预算 reserve、气球/大玉 min(hits,reserve)、良/可/kiwami 精确）
- [x] 魂槽增量 SoulGaugeRules + SoulGauge（星级 70.7/70/75，伤害 0.625/2.0，截断/舍入）
- [x] 评级 ScoreRankUtil（kiwami 线 + 50..95% 精确比较）
- [x] 结算评级入场：rank_result(.kiwami).txt → rank_clips.h，ScoreRankAnimation 逐帧（根 181.1,500.7）
- [x] 舞台舞者 DancerTroupe 状态机精确移植；gauge 相对过线值；is_clear 传入
- [x] 难度面板按钮光标改用场景原图 s_crown_clear.png 168×168（去掉自创呼吸圆角矩形）
- [x] BALLOON 缺省 5、显式 0 保留（tja.cpp/songlib.cpp）
- [x] （第十九轮）选曲轮盘/光标 CubicOut 动画、CourseFade 400/483ms、UraChange 1500/450ms
- [ ] 结算魂槽美术比例、TimingPage 直方图、Don 弹跳；演奏 HUD 逐 prefab 核对
- [x] Stage renda（第十二轮）；crowd 上游不显示（第二十二轮）；TJA 分支（第十七轮）

## 第八轮：未吹完气球永久停留修复（2026-12-23 04:0x，见 pc28/README.md 04:0x 小节）

- [x] 长音符在 `song_ms > end_ms` 即 resolved（对齐 PlaySession `time > EndTime`），未吹完气球过尾即清除
- [x] 气球命中不再复用连打计数器：新增 active_balloon_total / balloon_timer，膨胀帧 = min(5, hits*6/total)
- [x] BALLOON 0 不爆（`balloon_hits > 0`）；爆裂后 166 ms 淡出（PopFadeSeconds）；大玉未爆到尾同样清除
- [x] 长音符命中窗口收紧为 [time_ms, end_ms]（HittableLong）
- [x] 逻辑测试（test_balloon.c）通过：hit@1000ms rem=4 → end 2000ms 后 active=0 state=4

## 第七轮：Ending 位置确认 + 音乐淡出（2026-12-23 03:5x，见 pc28/README.md 03:5x 小节）

- [x] 确认 Ending 26 层动画在演奏界面（screen=PLAY）播放：`render_play` → `draw_ending`，
      `ending_t >= ending_duration` 后才 `finish_song` 切 Result；宿主日志 screen=2 实证
- [x] 补上 SongEnd.Fade：Ending 期间音乐线性淡出（audio_song_set_fade，main_vita 每帧更新）

## 第六轮：Ending 采样器 + 过线下半场景（2026-12-23 03:4x，详见 pc28/README.md 03:4x 小节）

- [x] `otpv_ending_sample` / `lumen_sample` 跳键 bug（`i += 2` → `i += 1`），Ending/结算动画恢复正确
- [x] 删除 Ending 非上游全局淡出与黑幕；层 alpha 完全由剪辑关键帧驱动
- [x] 过线后下半场景：新增 `clear/common_0` clear 剪辑预加载与 0.25s 交叉淡入（StageBandView）
- [x] header clear 叠加层按 `syncClear:true` 与 normal 同相位（采样 Seconds）
- [x] 素材 staging 增加 `clear/common_0.otanim` 并重跑 cmake 配置

## 第五轮：演奏界面源码审计（2026-12-23 03:0x，详见 pc28/README.md 审计小节）

- [x] Easy/Normal 判定窗口：按上游 JudgeWindows.Standard 改宽（41.708/108.442/125.125 ms）
- [x] 连打条身 +1.5px 搭接（drumroll_width_offset = size.y/128）
- [x] 核对一致：轨道/判定脸/外环几何、滚动 1440、moji 下落 123、气球偏移、尾宽、小节线 α、飞行落点
- [x] 分支起始小节线 6px 金色（第十七轮）
- [ ] 魂槽增量改用 SoulGaugeRules.ForChart（当前为 0.72/0.85 近似，涉玩法平衡）
- [ ] 连打 moji 长条 + 尾部文字（moji_drumroll_mid）

## 第四轮：按上游源码同步（2026-12-23 02:4x，详见 pc28/README.md 02:4x 小节）

- [x] 击打特效/判定（上游 a7a5480）：HitFace 0.2833s 线性淡出、HitRingView 大音符外环 .4→1 + 两段
      outer_effect_good/ok 放射闪光、JudgmentFade 前 0.1667s 保持 1、GogoEntry 火焰缩放/alpha 时间线
- [x] NoteArcPath（上游 a7a5480）：飞行音符由旧 pivot 圆扫改为 30 帧三次贝塞尔 (618,110)→(1834,-30)
- [x] 结算皇冠（上游 49f200d）：crown_loop 扫光改用 crown/shine_clear|fc|dfc 专属三格，替换 gleam
- [x] ResultSequence RankDurationMs：2000ms → 77.5*1000/60 = 1291.6667ms
- [ ] rank_result.txt / kiwami 评级射线逐帧重写（目前仍是旧近似 sin 射线）
- [ ] NoteArcPath 的 judge shift（JPOSSCROLL 位移）与上游 Position(progress,startDx,startDy) 对接

## 第三轮实机反馈（2026-12-22 18:3x/18:4x，见 pc28/README.md 18:3x、18:4x 小节）

- [x] 分区文件夹开合动画：folder_board.txt 时间线（板 sy 展开/角色滑入/标题上移/intro 淡入/光标弹入）
- [x] 难度背景颜色：背景/文件夹板/歌行 genre 条改按原版 genre id 索引，背景跟随聚焦项 genre
      （SongSelectScene.cs ChangeGenre，200 ms 交叉淡入）
- [ ] 难度界面其余元素（左侧 diff_tower_shadow 红徽+粉飘带等）：如仍与原版不符待继续定位

## 第二轮实机反馈处理（2026-12-22 17:5x，详见 pc28/README.md 17:5x 小节）

- [x] 选歌分区文件夹：改用曲库真实 genre 目录（SongSelectScene.Boards.cs BindFolder），计数气泡挂选中行下方
- [ ] 击打火花图层位置：源码核对（HitFace/JudgeCircle/NoteArcPath/GaugeHitEffectLayout）位置与图层顺序均一致；待实机全屏截图校准
- [ ] 结束动画：根位置已修（1209,385.5）；待重启 Vita3K 复测
- [ ] 结算闪烁：result 贴图/代码未变、无每帧交替逻辑缺陷；待全屏截图定位
- [ ] 卷帘过场：逐元素对照 SongTransition.cs + loading_song.txt 一致；待重启复测

## 本轮实机反馈修复（2026-12-22 17:0x，详见 pc28/README.md 追加小节）

- [x] 过及格线大卡顿：header normal/clear 双剪辑常驻 + 0.25s 交叉淡入（StageBandView.cs），过线零加载
- [x] 音符序列帧：NoteExpression.Frame 分段起始拍（10/50/100 捕获阈值拍）+ clock16 连续拍 + Closed→base 贴图
- [x] 左鼓指示器：主鼓静态（DrumSqueeze 属底部触摸 DrumPad）；drumFlashes 0.12s DrumFlash.anim；AUTO 双手交替
- [x] Ending 根位置：父级为 LaneForeground（1920x264 轨道带），中心 (1209, 385.5)（旧 448 偏低 62.5px）
- [ ] 「结算贴图有问题」：result/* 贴图逐字节未变、源码未见缺陷；待实机重启回归后观察，如仍异常需结算页截图定位

## P0：先回归确认最近改动

- [ ] Vita3K 完整回归：难度确认 → SongTransition 关闭/停驻/打开（宿主 preview 已通过：loading.png）
- [ ] Vita3K 回归：5/6 连打结束后黄条继续掠过（宿主代码路径已验证）
- [ ] Vita3K 回归：GOGO 彩纸在首次 GOGOSTART 前不出现（宿主 20.5s gogo=1 正常）
- [ ] Vita3K 回归：AUTO 演奏不写入最高分（宿主 finish_song 仅 !auto_play 发 SAVE_SCORE）
- [ ] Vita3K 回归：Ending 动画 3.0s / 5.4167s 后进入 Result（宿主 ending_f1/f2 抓帧 + 时长常量）
- [ ] Vita3K 回归：Result 按 ResultSequence 时间线逐行、总分、评级、皇冠、Message 显示（宿主 result*.png）
- [ ] 检查最新语音/音效路径在 Vita 上是否全部命中，无“皮肤贴图缺失”日志（宿主 preview 无 missing 日志）

## P0：还原度最高的剩余缺口

- [x] 完整还原 `Ending.prefab` 的 26 层 Ending 动画（2026-12-22 16:4x）
  - `port/tools/ending_bake.py` 烘焙 4 clips × 26 层 × 13 通道关键帧 → `port/app/src/ending_clips.h`（int16 量化）
  - `game.c` draw_ending 逐层采样：enabled/sprite/material 阶跃，位置/尺寸/pivot/缩放/旋转/alpha 线性插值，UI Additive → 加色混合，任意旋转四边形绘制
  - 111 张原版 ending 帧 0.5× 预缩打包（ending_manifest.txt）；宿主 AUTO 通关结束动画实际绘制（docs/pc28/ending_f1.png / ending_f2.png）
  - 待办：Full Combo / Donderful 结束动画与 PC 原版并排对比微调
- [x] Result 页剩余细节（2026-12-22 18:0x，见 pc28/README.md 18:0x 小节）
  - 皇冠弹出/鬼影/扫光：crown_mc + crown_loop 时间线（lumen_bake.py → result_clips.h）
  - High Score 下落/回弹：best_score.txt #196@0 ty/a，仅可记录提升时显示差值
  - 判定行/总分落定弹跳、Message 弹出曲线：result_digit_* / result_msg 时间线
  - 待补：皇冠 burstA/B、stars 贴图映射；Game/Crown/High Score 语音接入
- [ ] `entry_bg.txt` 与 `rank_result*.txt` 完整逐帧回放，不再只靠关键帧近似

## P1：TJA 解析与玩法

- [x] `#BRANCHSTART` 动态路线（第十七轮）
  - `#N/#E/#M` 实时切换
  - `#SECTION`、`#LEVELHOLD`、`#BRANCHEND`
  - 分支条件判定、`branch/level_up` / `level_down` 演出
- [x] `#LANE_ALPHA` 轨道透明度时间线（第十七轮）
- [x] （第十八轮）Mine 音符 `C`：解析、绘制、误击扣分
- [x] （第十八轮）AdLib 音符 `F`：隐藏奖励音符语义
- [x] （第十八轮）Kadon 音符 `G`：Note16 紫色外观与特殊规则
- [x] （第二十四轮）歌词：上游不读 `#LYRIC` 命令，只读 `LYRICS:` 头列出的外部文件（`Core/LyricFile.cs`、`LyricAss.cs`、`Play/LyricsView.cs`）；按这个移植
- [ ] `#SUDDEN` 对 BarLine 等对象的完整覆盖
- [x] （第二十三轮）练习模式完整设置：measure / speed / route / 练习段落循环
- [ ] 剩余 TJA 边界行为与 More 谱面样本验证

## P1：选曲与模式

- [x] 搜索、排序对话框（第二十轮）
- [x] 段位道场（Dan）全流程（第二十五轮）
- [ ] 对战、故事模式（双人见 `docs/feasibility/B1-local-two-player.md`）
- [x] （第十九轮）完整 90 帧里魔王翻面 `ura_change`
- [ ] 选曲页剩余逐帧动画（crown/box_chara/展开等）
- [ ] 曲库扫描优化：200 首上限、启动同步扫描、海量曲库性能

## P1：演奏表现与素材

- [x] （第十九轮，真机未听）原版菜单 BGM / 选曲 BGM / 预览音乐 / Result BGM
- [x] 完整 Neiro 0–20 打击音色切换（第二十七轮）
- [x] （第十九轮）结果页语音；其余未接的语音随对应功能再补
- [ ] 缺失的小动画：`CellFade`、`GaugeHitEffect` 完整三阶段等
- [ ] 部分日文图集汉化（difficulty.png、max_combo_ja.png 等）
- [ ] 3D 咚酱模型与表情状态机（当前为 2D 静态图）
- [ ] 随机舞台 / 多 stage preset（当前固定 common_1/common_0）
- [ ] `game/ending/*` 其余帧素材按需打包与裁剪

## P2：在线与平台能力

- [x] 在线账号登录（第二十轮；还没有用真实账号授权过）
- [x] 曲库下载 / 在线谱面加载（第二十轮）
- [x] 成绩上传与最高分同步（第二十四轮；还没有用真实账号验证）
- [x] 排行榜：上游单人模式没有，只在联机房间里有，不做（第二十五轮核对）
- [ ] 幽灵回放 / 录像
- [x] 在线谱面的错误与断线恢复（第二十轮：断网时玩已下载的歌，列表自动重试）

## P2：主机端发布前验证

- [ ] PS Vita 1000 实体机验证自定义 `SceGxmFragmentProgram`
- [ ] 真机任意旋转/斜切 `vita2d_draw_array_textured`
- [ ] 长时间滚动显存峰值与纹理缓存逐出验证
- [ ] 真机帧率稳定性（目标 60fps）
- [ ] 真机打击延迟、音频延迟与判定偏移测试
- [ ] 存储卡/FTP 安装、启动、读盘性能测试
- [ ] 长时间运行稳定性与崩溃恢复

## 模型 API 相关（当前已可用）

- [x] 移除 Qwen4-35B-A3B 的 AiHubMix 中转配置
- [x] 接入阿里云官方工作空间 OpenAI 兼容端点
- [x] 凭据保存为 `DASHSCOPE_API_KEY`
- [x] `qwen4-35b-a3b` 实际请求验证通过
- [ ] 如需要，把默认模型从 `deepseek-account/deepseek-flash` 切换为 `alibaba-qwen/qwen4-35b-a3b`
- [ ] 决定后续计费：按量计费 / 入门型节省计划 / Token Plan 个人版
