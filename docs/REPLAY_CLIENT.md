# 回放里的来源说明（需要服务端先支持）

移植版上传成绩时附带的回放可以注明是在什么上面打的：

```json
"replay_data": { "version": 2, "…": "…", "client": { "platform": "PS Vita", "version": "0.50" } }
```

- `platform`：固定为 `PS Vita`。`version`：移植版的版本号，即 `port/app/src/version.h` 的 `OTPV_VERSION`。
- 段位道场每首歌的回放同样带 `client`。

## 什么时候发送

只有服务器声明支持时才发送：曲目目录（catalog）最外层有

```json
"scoreReplayClientVersion": 1
```

没有这个字段，或值不是 `1`，发出的就是和原来完全一样的普通回放。

必须先声明，是因为 OurTaikoNET 目前解析回放时拒绝不认识的字段：多出 `client` 不会报错，但整份回放会被丢掉。

每次成绩在排队时就定下带不带 `client`，之后重试不再改变：同一个幂等键下正文变了，服务器会当成冲突拒绝。

## 服务端要做的

1. 回放的解析接受可选的 `client`（两个字符串，限制长度），并随回放保存。
2. 目录里加上 `"scoreReplayClientVersion": 1`。
3. 顺序是先 1 后 2。以后格式有变就提高版本号，旧的移植版会自动退回普通回放。

原版 OurTaikoPlay 读回放时忽略不认识的字段，不受影响。

截至 2026-12-24，服务端还没有这项支持。字段名由移植版拟定，服务端若要用别的名字，改 `port/app/src/online.cpp` 的 `read_catalogs` 与 `score_body` 两处。
