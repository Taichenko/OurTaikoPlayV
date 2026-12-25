# B3 联机演奏（Multi）：可行性，以及 B3、B4 共用的传输层

基准：上游 `502a34d`，移植版 `d358663`。没有改游戏代码，没有打包，没有上 Vita3K 或真机，没有登录，没有进过真实房间。
上游路径省略 `Assets/OurTaiko/Runtime/`，移植版路径省略 `port/app/src/`，试验路径省略 `docs/feasibility/transport-spike/`。

## 结论

**部分可行。** 传输层在主机上已跑通，同一份源码能为 Vita 编译并链接。玩法是单人演奏加一块计分板，不需要双轨。缺的是真实房间服务器和真机的确认。

| 部分 | 结论 | 依据 | 状态 |
| --- | --- | --- | --- |
| 传输：gRPC over HTTP/2 | 可行，用 nghttp2 直接接现有 OpenSSL | 主机试验全部通过，ASan、TSan 无报告 | 只在主机验证；Vita 只到编译链接 |
| 协议 | 可行，两份 `.proto` 已完整还原 | 取自生成代码内嵌的描述符 | 已核实 |
| 房间、抽选、同曲演奏 | 可行，工作量在界面 | 同步很松，不要求毫秒级对时 | 只读过源码 |
| 连上真实房间服务器 | **未定** | 地址就是网站主机 `net.ourtaiko.org`，已握过手；没有打开过房间流 | 未验证 |
| 真机的线程、内存、握手耗时 | **未定** | 没有真机 | 未验证 |

- gRPC-Web 不可行。
- 现有的 libcurl 走不通，见「可选实现」。
- 建议先做「共用部分」S1–S3，它同时是 B4 和世界模式的地基。

## 上游的传输（已核实）

**是标准 gRPC over HTTP/2，不是 gRPC-Web。**

| 项 | 内容 | 位置 |
| --- | --- | --- |
| 客户端 | Grpc.Net.Client 接 YetAnotherHttpHandler，一条双向流，方法名 `Connect` | `Online/GrpcStream.cs:20-81, 105-118` |
| TLS | `https` 用 ALPN 协商 h2；`http` 用明文 HTTP/2，只给开发用 | `Online/GrpcStream.cs:39-40` |
| 保活 | HTTP/2 PING 每 20 秒，10 秒没有回应算断，空闲时也发 | `Online/GrpcStream.cs:41-43` |
| 上限 | 收 1 MB；发 64 KB（Remote 为 512 KB） | `Online/GrpcStream.cs:34, 49`、`Remote/RemoteTransport.cs:32` |
| 鉴权 | 元数据 `authorization: Bearer <游戏会话>` | `Online/GrpcStream.cs:116` |
| Multi 路径 | `/ourtaiko.multiplay.v1.MultiEnso/Connect` | `Multi/MultiTransport.cs:49` |
| Remote 路径 | `/ourtaiko.duo.v1.Duo/Connect` | `Remote/RemoteTransport.cs:44` |
| 服务器地址 | `GET /api/v2/game/multiplay` 或 `/duo`，回 `url`、`protocol`、`maxProtocol` | `Multi/MultiSession.cs:150`、`Remote/RemoteServices.cs:32`、`Online/SiteRooms.cs:75-91` |
| 网站 | `https://net.ourtaiko.org`，另有大陆线路 | `Online/ServerConfig.cs:15`、`Online/SiteLines.cs:18` |
| 多条流共用一条连接 | 世界模式这样用 | `Online/GrpcStream.cs:55-80` |

**状态码到游戏内代码**（`Online/GrpcStream.cs:147-158`）

| gRPC 状态 | 代码 |
| --- | --- |
| Unauthenticated | `AUTH_REQUIRED` |
| PermissionDenied | `BANNED` |
| ResourceExhausted | `TOO_MANY_MESSAGES`；Remote 的 detail 为 `SERVER_FULL` 时是 `SERVER_FULL` |
| Unimplemented | `NOT_AVAILABLE` |
| Unavailable，detail 为 `AUTH_UNAVAILABLE` | `AUTH_UNAVAILABLE` |
| 其余 | `CONNECTION_LOST` |

**会话**：取登录后的游戏会话；`AUTH_REQUIRED` 时换一次新会话再试（`Online/SiteRooms.cs:47-59`）。没登录不能进房间。

**Multi 的时限**（`Multi/MultiSession.cs`）：加入 20 秒，应用层 Ping 每 15 秒（`:31`）；断线后服务器留位 10 秒，客户端用房间号重进，最多 3 次，间隔 0.5、2、2 秒（`:263-298`）；离开最多等 2 秒（`:384-394`）。

**协议文件**：`proto/multiplay.proto`、`proto/duo.proto`，由 `protodump.py` 从 `Multi/Proto/Multiplay.cs`、`Remote/Proto/Duo.cs` 的描述符还原，字段号没有猜测。注释取自生成代码。重新生成与存档逐字节一致。

- Multi 协议版本 2（`MultiSession.cs:25`）。客户端 15 种消息，服务器 8 种。
- 房间状态以整份 `Room` 快照下发；客户端不需要自己推算。
- 抽中的曲目随 `Song.chart_json` 下发，内容与 `/api/v1/sources/<源>/charts/<id>` 相同，移植版已有这种 JSON 的读取。

**网站的握手查看**（只握手，没有发 HTTP 请求）：`net.ourtaiko.org:443` 用 OpenSSL 1.1.1w 加移植版自带的 `cacert.pem`，结果是 TLS 1.3、`TLS_AES_256_GCM_SHA384`、ALPN 为 `h2`、证书通过。房间服务器的地址也是它，见文末。

## 可选实现的比较

| 方案 | 自写代码 | 第三方代码 | Vita 上增加的代码段 | 线程 | 许可证 | 结论 |
| --- | --- | --- | --- | --- | --- | --- |
| **A. nghttp2 直接接 OpenSSL** | 试验为 1,072 行（线路、套接字、protobuf 编解码） | nghttp2 1.72.0 的 `lib/`，23,651 行，不用改 | 86,718 字节（去掉没用到的段后，nghttp2 77,341 加自写 9,377） | 每条连接 1 个 | MIT，可并入 GPL-3.0 | **选它** |
| B. 自写最小 HTTP/2 | 再多约 700–900 行（估计）：帧、HPACK 解码与 Huffman、流控 | 无 | 比 A 小（没有量） | 同 A | 无问题 | 能做，但省不了多少，协议边角全要自己担 |
| C. 重编带 nghttp2 的 libcurl | 少量，但双向流要靠暂停、恢复回调拼出来 | nghttp2 加整个 libcurl 重编 | 不小于 A（推断） | 同 A | 无问题 | 要改编译环境，会牵动现有下载，不选 |
| D. gRPC-Web | — | — | — | — | — | **不可行**：官方 grpc-web 说明不支持双向流，两个服务都是双向流；上游源码和文档里没有出现 `grpc-web`，也没有服务器支持它的证据 |

- 现状：`$HOME/vitasdk` 的 libcurl 8.17.0 里没有 nghttp2 符号；OpenSSL 1.1.1 的静态库有 ALPN 接口。
- A 与 B 的内存、内核对象几乎一样，因为大头是线程栈和 TLS。

**A 的每条连接占用**

| 项 | 数值 | 来源 |
| --- | --- | --- |
| 线程栈 | 512 KB | 沿用移植版 TLS 线程的设定 |
| nghttp2 堆 | 最多 23 KB | 主机计数，含 1 MB 消息 |
| OpenSSL 堆 | 28 KB；首次另有约 104 KB 留着不还 | 主机（64 位）计数，单张测试证书 |
| 未取走的消息 | 按 256 KB 设限，实测停在 316–364 KB | 主机；单条消息最大 1 MB |
| 线程 | 1 | 源码 |
| 套接字、epoll | 各 1；连接时临时 1 个解析器 | 源码 |
| 锁、条件变量 | 0，两条队列不用锁 | 源码 |
| OpenSSL 的锁 | 0，沿用 `crypto_locks.c` | 源码 |

pthread 线程本身还会带几个内核对象，数量没有量。不进房间时以上全部为 0。

VitaSDK 的 `poll`、`select` 每调用一次就建一个 epoll 再销毁，所以试验直接用 `sceNet`，整条连接只建一个（`sock.c`）。

## 传输试验（主机已跑通）

**做法**
- 客户端：`grpc_line.c`（连接与流）、`sock.c`（主机 POSIX，Vita 用 `sceNet`）、`live.c`（对时与静默检测）、`pb.h`。
- 假服务器：`fake_server.py` 用纯 Python 自写帧与 HPACK，不用 nghttp2，避免两边错得一样。它会检查客户端是否越过流控窗口。
- TLS 1.3 由 `tls13_front.c` 转发，因为本机 Python 只到 TLS 1.2。
- 只监听 127.0.0.1，证书现场生成。

| 场景 | 结果 |
| --- | --- |
| 一元调用，明文、TLS 1.2、TLS 1.3 | 通过；第二次请求的头走压缩表 |
| 四种拒绝：未登录、鉴权服务不可用、无此方法、首条消息不对 | 状态与 detail 正确，含百分号转义 |
| 拆帧：5,000 条小消息切成 101 字节的帧，头部分成 HEADERS 加 CONTINUATION | 通过 |
| 流控：下行 1 MB；上行 512 KB 且窗口每次只开 3,000 字节 | 内容一致 |
| 超过 1 MB 的消息连续 8 次 | 每次拒绝，同一连接仍可用 |
| 游戏端 1.3 秒不取消息 | 服务器 4,000 KB 只送出 316–364 KB（多次运行）就停住，取走后续传完整 |
| RST_STREAM | 只结束那条流，同连接另一条照常 |
| GOAWAY | 旧流收完；新流立即报不可用；被放弃的流报不可用 |
| 服务器突然断开 | 几毫秒内报 `CONNECTION_LOST` |
| 服务器不再出声 | 按 PING 时限判断断线 |
| 证书不可信、主机名不符、没有 h2 | 全部拒绝 |
| Remote 协议：加入、对时、批次、离开，60 帧节奏跑 4 秒和 8 秒 | 通过，数字见 B4 |
| 任意时刻开关 60 次 | 关闭不到 20 毫秒，没有遗留文件描述符 |

整套另在 AddressSanitizer 和 ThreadSanitizer 下各跑过，均通过且没有报告。主机时间受当时机器负载影响，不能当成 Vita 的数字。

**Vita 编译链接**（arm-vita-eabi-gcc 15.2.0，`-O2`）

| 目标文件 | 字节（text+data+bss） |
| --- | --- |
| `grpc_line.o` | 8,255 |
| `sock.o` | 662 |
| `live.o` | 1,667 |
| nghttp2 全部目标文件 | 98,945 |

连同 OpenSSL 链接成的小程序：text 1,755,194，data 16,734，bss 1,347,008（其中 1 MB 是网络池）。`vita-elf-create` 也通过。OpenSSL 本来就在移植版里，不算增加。**这个程序没有运行过。**

**第三方源码**（官方 GitHub release，已与发布的校验值对上；没有放进仓库）

| 文件 | SHA-256 | 用途 |
| --- | --- | --- |
| `nghttp2-1.72.0.tar.gz` | `443b05d6cae9ffe934257d350c6fb93a68d0a082503f09030a08f4b32d798dcd` | 主机与 Vita |
| `openssl-1.1.1w.tar.gz` | `cf3098950cb4d853ad95c0841f1f9c6d3dc102dccfcacd521d93925208b76ac8` | 只给主机测试 |

**重跑**
```
transport-spike/run.sh  <nghttp2 源码> <主机 OpenSSL 1.1.1 前缀> <空目录>
OTPV_SANITIZE=thread transport-spike/run.sh ...
transport-spike/vita.sh <nghttp2 源码> <空目录>
```

**搬进游戏前要改的**
- 证书改用 `net.cpp` 已读好的那一份，不要每次连接再读文件。
- 域名解析在 Vita 上会卡住线程且不能取消，关闭连接时可能要等它返回。应记录时限，或改成可中止。
- 线程要设优先级和核心（`threads_vita.h` 的 `CORE_HELPERS`）。
- 内存不足时试验直接 `abort`，游戏里要改成断线。
- 每 4 毫秒看一次队列；没有房间时线程不存在。

## Multi 的同步方式（已核实）

**没有音符级同步，也没有对时。**

1. 每人载入后发 `Loaded`；全员完成后服务器发 `StartPlay{round}`，收到就开始（`Play/MultiMode.cs:108-130`）。各端相差约为单程延迟之差。
2. 演奏中，成绩变了且距上次 0.2 秒以上才发 `PlayerStatus`（`:33, 166-173`）。
3. 曲终发 `FinishPlay`，名次由服务器给出（`:192-197`）；演奏中的临时名次在本机按分数算（`Play/MultiHudView.cs:200-239`）。
4. 倒计时 = `deadline_ms - server_time_ms`，本机用快照到达时的差值换算（`MultiSession.cs:320`）。
5. 演奏中不能暂停、不能重来；3 秒内按两次返回才离开（`MultiMode.cs:33, 136-150`）。成绩照常保存和上传。

**画面跟随**（`Multi/MultiDirector.cs`）：`Update`（`:243-268`）按房间阶段决定在哪个画面；`FollowRoom`（`:274-307`）让选曲跟随房间；`ShowDraw`（`:314-340`）显示抽选；`TryLaunch`（`:343-363`）载入并开打。每一步都由最新快照决定，断线重进后会自动走到对的画面。

**移植到定步长主循环**
- 每帧开头取完队列里的消息，再更新画面；一帧内快照只留最后一份，但盖章、开始、关闭逐条处理。
- 上游用 Unix 时间算倒计时；移植版改用单调时钟，结果只差一个常数，不受系统时间调整影响。
- 房间开始信号只需让现有的「载入完成后开始」多等一个条件，不用改歌曲时钟。

## 界面、资源、内存

**界面**（上游约 3,175 行 C#）
- 房间画面四种：菜单、输入 5 位号码、房间、结果（`Scenes/MultiRoomScene.cs:39`）。全部由代码按快照重画，没有复杂动画。
- 选曲要加三种状态：等待房间、抽选转轮（2.6 秒）、只开抽中曲目的难度（`Scenes/SongSelectManager.Multi.cs`）。
- 计分板卡片 172×204，最多 5 张（`Play/MultiHudView.cs:23`），1920×1080 坐标，减半后可直接用。
- 文字 121 条（`Multi.csv`），上游已有英、日、简中三语，可直接转换。

**贴图**（按图片尺寸减半、每像素 4 字节计算，不是实测）

| 内容 | KB |
| --- | --- |
| `room_bg` 960×540 | 2,025 |
| `multi/` 其余 37 张 | 1,578 |
| 5 人头像，圆形与方形各一份 | 400 |
| 合计 | 约 4,000 |

- 已有真机日志的峰值是 108,240 KB，上限 113,664 KB，只剩 5,424 KB。房间画面没有演奏背景，不会叠在峰值上。
- 演奏中只加卡片和圆头像，不载入 `room_bg` 和图章。离开房间画面时应全部释放。
- 主内存：连接约 0.9 MB 加最大一条消息。日志里 `free KB` 最低 19,456，够用。

## 分步实施

行数是估计，每步一个 PR，未完成的入口不显示。

**共用部分，先做**（B3、B4、世界模式都要）

| 步 | 改什么 | 测试与验收 | 行数 | 风险 |
| --- | --- | --- | --- | --- |
| S1 传输 | `grpc_line.c/h`、`sock.c/h`、`pb.h` 进 `port/app/src`；nghttp2 放 `third_party`，附版本、SHA、许可证 | `run.sh` 的全部场景进 CI；真机连一次局域网假服务器，记线程、信号量、内存、握手耗时；进出 50 次不涨 | 1,100–1,300（多数已写） | 中：`sceNetEpoll` 行为没有验证 |
| S2 找服务器与会话 | `online.cpp`：查地址、版本协商、取会话、换会话一次、按来源找曲目 | 假网站：404、版本过新、401、超时、取消 | 200–300 | 低 |
| S3 房间公用界面 | 板子按钮与焦点、5 位号码键盘、头像、提示条、贴图清单、三语 | 主机截图对照上游坐标 | 600–800 | 中 |

**Multi**

| 步 | 改什么 | 测试与验收 | 行数 | 风险 |
| --- | --- | --- | --- | --- |
| M1 会话 | 新 `multi.c`：编解码、快照、重进、离开 | 假房间服务器：加入、被踢、满员、版本、断线 3 次 | 500–700 | 低 |
| M2 房间画面 | 菜单、号码、房间、图章、房主操作 | 主机截图；按键和触摸都能走完 | 700–900 | 中 |
| M3 选曲与抽选 | `wheel.c`、`game.c` 选曲部分 | 照 `MultiRoomFlowTests` 的抽选、撤回、超时、随缘 | 400–600 | 高：与 B1 都改选曲 |
| M4 演奏 | 等待开始、计分板、上报、禁用暂停 | 1 台客户端加 4 个假成员；帧率改前改后 | 350–500 | 低 |
| M5 结果与再来一局 | 名次、奖项、回房间、`Returned` | 断线、中途离开、全程 5 人 | 300–400 | 低 |

- **最小可交付**：S1 单独合并，只在测试构建里连假服务器。
- **第一个给玩家用的版本**：S1–S3 加 M1–M5。合计约 4,150–5,500 行。
- 与 B1 的关系：不依赖双轨，只有 M3 会和 B1 第 1、4 步改到同一处，宜错开。

## 推测（没有核实）

- 房间服务器是 Go 写的，用官方 grpc-go，应当只收标准 gRPC。依据是上游测试里的启动命令，没有看过服务端代码。
- 如果房间服务器前面有代理，代理可能有自己的空闲时限；PING 每 20 秒应当够用。
- Vita 上一次 TLS 握手可能要几百毫秒以上，因为现有 OpenSSL 没有汇编优化。

## 只有真机、真实账号或真实服务器能确认

1. **房间服务器是否接受我们的 gRPC 流**。地址已确认：2026-12-25 公开 GET `/api/v2/game/multiplay` 返回 `{"url":"https://net.ourtaiko.org","protocol":1,"maxProtocol":2,"maxMembers":5}`，`/duo` 返回同一地址、`maxProtocol` 1，即上文握过手的网站主机。打开流需要登录，没有试。
2. Vita 上 `sceNetEpoll`、非阻塞连接、`SO_ERROR` 的行为。
3. 握手耗时，线程、信号量、内存的实际增量，以及对帧率的影响。
4. 掌机休眠或关闭 Wi-Fi 后，断线与重进是否正确。
5. 真实账号进房间，2 人和 5 人打完一首；服务器是否接受 Vita 的 `User-Agent`。
6. 大陆线路是否也给出房间服务器。

需要用户决定：是否允许用真实账号在公开房间测试；建议先用私人房。
