【给 Claude：PR #3（3e16740）真机测试结果 + 完整 log】

版本：PR #3 分支 head 3e16740（未合并）；Linux 构建机产出 VPK 75,958,496 字节，SHA-256 261819ad30bebc403532c9e88e2b1f36880582228a01d8a809fa3c4ff0f64b78，eboot.bin SHA-256 6e53d6529c22942f9053efd356a63b37ed807892d91084dc1f72d83a7dcb6095。
设备：PS Vita 真机，Wi-Fi state 3，clocks 333/222/111/111。
本次运行日志：248 行，0.397–332.676 s，全文附在下方（从 ux0:data/ourtaiko/log.txt 提取）。

结论：
1) 卡死没有复现。主循环 fps 行持续到 332.7 s，每屏都正常出现 "screen X left after ..."；走完 Title(8) → Entry(0) → Select(1) → Entry → Select → Loading(4) → Play(2) → Result(3) → Select 的循环，共 5 次演奏（screen 2 时长约 26/36/40/22/22 s）。没有崩溃 / abort / panic 行。
   - Entry 这次分别停留 33 s、34 s 才离开（上次在约 24 s 卡死）。
2) 默认频率下的性能：大部分时间 59.9 fps，但共有 27 条 "a long frame"，集中在换屏/加载：
   - 标题页：开头 49.0 fps；`screen 8 left after 11 s: 650 frames, 4 late, slowest 491953 us: update 3064 don 2 render 487243, GPU 2634`（约 492 ms 的一帧，几乎全在 render）。
   - Entry(0)：slowest 87707 / 48102 us；每次停留 14–26 帧 late。
   - Select(1)：slowest 45.9 / 36.3 / 43.4 / 29.4 ms 等；单次 0–2 帧 late。
   - Loading(4)：每次约 7 s；slowest 160.6 / 124.4 / 149.4 / 135.9 ms（update 100–159 ms；日志有 "pictures not read ahead" 例：game/hit_effect/hit_effect_ok_big.png、game/rank_result_anim/s82.png、result/crown/shine_clear.png）；开头 fps 46.9。
   - Play(2)：59.9 fps 稳定；slowest 83.2 / 84.0 / 99.3 ms（换入/换出时），update 约 50–90 us，render 约 2.6–4.5 ms，don 约 0.4 ms。
   - Result(3)：slowest 84.7 ms 一次，其余约 16.9 ms；0–5 帧 late。
3) 资源随运行累积：`free KB` 53248 → 45056 → 36864；`heap` 末尾 61740 KB；textures 峰值 89401 of 95232 KB in 3，refused 0 lost 0。
4) 网络问题仍在（你说由另一条分支修，这里仅记录）：共 17 条 SSL 上下文创建失败（curl 27）：
   - net.ourtaiko.org：10× `error:140A9041:SSL routines:SSL_CTX_new:malloc failure`，1× `error:140A2041:SSL routines:ssl_cert_new:malloc failure`
   - otnet.sakura-bot.cn：4× 140A2041 ssl_cert_new
   - api.github.com：1× 140A9041；sso.ourtaiko.org：1× 140A9041
   `online: no server line answered` + `online: asking the origin line` 出现于 4.787 / 36.087 / 96.534 / 216.964 s。本次日志没有 `Could not resolve host` 行。
5) 旧的两份日志（供对照，不在此文件里）：C:\Temp\otpv-log_old.txt = 上一次运行（6b3af4b 之后、PR#3 fbf94c1 的那份 40 行日志，24 s 假死前的）；C:\Temp\otpv-log.txt = 本次 3e16740 的 248 行日志。

## 完整 log（ux0:data/ourtaiko/log.txt，248 行，51,849 字节）
```text
    0.397 OurTaikoPlayV 0.53, clocks 333/222/111/111
    1.458 graphics: linear light 1, blur 1, model poses 160, vertices 1; video memory 114688 KB, 92160 after the display, 81920 after the targets, for textures 78848
    1.459 graphics are up
    1.689 sound is up
    2.210 a long frame, screen 8: update 0 ms, don 0, render 244; 0 pictures not read ahead
    3.390 a long frame, screen 8: update 0 ms, don 0, render 208; 0 pictures not read ahead
    3.982 fps 49.0 screen 8 | us: update 21 don 1 render 4966 longest 244501, for the GPU 1 | draws 4 of 8, corners 82, KB 4 | textures 4228 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 27730 | sound: starved 0 late 0
    4.611 net: otnet.sakura-bot.cn: SSL: could not create a context: error:140A2041:SSL routines:ssl_cert_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:56 UTC
    4.786 net: net.ourtaiko.org: SSL: could not create a context: error:140A2041:SSL routines:ssl_cert_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:56 UTC
    4.787 online: no server line answered
    4.787 online: asking the origin line
    4.901 a long frame, screen 8: update 3 ms, don 0, render 98; 0 pictures not read ahead
    5.002 5 songs, 1622 ms into the title page
    5.490 a long frame, screen 8: update 3 ms, don 0, render 487; 0 pictures not read ahead
    5.702 net: net.ourtaiko.org: SSL: could not create a context: error:140A9041:SSL routines:SSL_CTX_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:56 UTC
    5.855 net: net.ourtaiko.org: SSL: could not create a context: error:140A9041:SSL routines:SSL_CTX_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:56 UTC
    5.984 fps 43.9 screen 8 | us: update 1567 don 1 render 6983 longest 490309, for the GPU 2 | draws 5 of 13, corners 287, KB 290 | textures 27675 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 9993 | sound: starved 0 late 0
    7.986 fps 59.9 screen 8 | us: update 17 don 1 render 282 longest 535, for the GPU 1 | draws 8 of 9, corners 203, KB 290 | textures 27675 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 11670 | sound: starved 0 late 0
    9.988 fps 59.9 screen 8 | us: update 18 don 1 render 261 longest 622, for the GPU 1 | draws 11 of 15, corners 256, KB 290 | textures 27675 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 13278 | sound: starved 0 late 0
   11.990 fps 59.9 screen 8 | us: update 16 don 1 render 357 longest 617, for the GPU 1 | draws 7 of 11, corners 443, KB 290 | textures 27675 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 15614 | sound: starved 0 late 0
   12.824 the title page closes after 9005 ms
   13.795 screen 8 left after 11 s: 650 frames, 4 late, and 0 behind the cover | us, CPU 2144 and 490309 at most, GPU 2743 and 6969 at most | slowest 491953: update 3064 don 2 render 487243, GPU 2634; behind the cover 0
   13.960 net: api.github.com: SSL: could not create a context: error:140A9041:SSL routines:SSL_CTX_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:56 UTC
   13.992 fps 58.9 screen 0 | us: update 23 don 1 render 931 longest 68463, for the GPU 1 | draws 6 of 16, corners 530, KB 290 | textures 27543 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 18046 | sound: starved 0 late 0
   15.994 fps 59.9 screen 0 | us: update 14 don 1 render 916 longest 2189, for the GPU 1 | draws 23 of 27, corners 1116, KB 290 | textures 27543 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 19755 | sound: starved 0 late 0
   17.996 fps 59.4 screen 0 | us: update 16 don 6 render 2076 longest 43346, for the GPU 1 | draws 40 of 49, corners 2235, KB 290 | textures 27543 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 22755 | sound: starved 0 late 0
   18.559 net: net.ourtaiko.org: SSL: could not create a context: error:140A9041:SSL routines:SSL_CTX_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:56 UTC
   19.998 fps 57.9 screen 0 | us: update 720 don 1195 render 1459 longest 87136, for the GPU 1 | draws 33 of 40, corners 1476, KB 290 | textures 29286 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 22925 | sound: starved 0 late 0
   22.029 fps 58.5 screen 0 | us: update 47 don 406 render 3385 longest 61635, for the GPU 1 | draws 61 of 91, corners 2444, KB 290 | textures 29734 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24254 | sound: starved 0 late 0
   24.035 fps 58.3 screen 0 | us: update 61 don 388 render 7374 longest 73844, for the GPU 1 | draws 113 of 158, corners 5517, KB 290 | textures 29734 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24214 | sound: starved 0 late 0
   26.037 fps 59.4 screen 0 | us: update 63 don 398 render 7919 longest 27968, for the GPU 1 | draws 112 of 154, corners 5817, KB 290 | textures 33830 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24214 | sound: starved 0 late 0
   28.039 fps 59.9 screen 0 | us: update 67 don 398 render 5845 longest 6888, for the GPU 1 | draws 111 of 155, corners 5862, KB 290 | textures 33830 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24214 | sound: starved 0 late 0
   30.041 fps 59.9 screen 0 | us: update 61 don 396 render 5844 longest 17003, for the GPU 1 | draws 112 of 167, corners 5699, KB 290 | textures 33830 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24214 | sound: starved 0 late 0
   32.090 fps 57.0 screen 0 | us: update 50 don 399 render 6951 longest 68552, for the GPU 1 | draws 105 of 152, corners 4512, KB 290 | textures 33830 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24231 | sound: starved 0 late 0
   34.095 fps 58.8 screen 0 | us: update 64 don 398 render 5120 longest 53394, for the GPU 1 | draws 96 of 148, corners 3635, KB 290 | textures 33830 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24214 | sound: starved 0 late 0
   35.937 net: otnet.sakura-bot.cn: SSL: could not create a context: error:140A2041:SSL routines:ssl_cert_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:57 UTC
   36.086 net: net.ourtaiko.org: SSL: could not create a context: error:140A9041:SSL routines:SSL_CTX_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:57 UTC
   36.087 online: no server line answered
   36.087 online: asking the origin line
   36.097 fps 59.9 screen 0 | us: update 99 don 403 render 3834 longest 5100, for the GPU 2 | draws 97 of 153, corners 3831, KB 290 | textures 33830 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24215 | sound: starved 0 late 0
   36.300 net: net.ourtaiko.org: SSL: could not create a context: error:140A9041:SSL routines:SSL_CTX_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:57 UTC
   38.099 fps 59.9 screen 0 | us: update 51 don 398 render 3575 longest 4333, for the GPU 1 | draws 96 of 147, corners 3587, KB 290 | textures 33830 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24214 | sound: starved 0 late 0
   40.101 fps 59.9 screen 0 | us: update 51 don 400 render 3567 longest 4461, for the GPU 1 | draws 97 of 148, corners 3595, KB 290 | textures 33830 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24214 | sound: starved 0 late 0
   42.103 fps 59.9 screen 0 | us: update 56 don 401 render 3618 longest 4665, for the GPU 1 | draws 97 of 149, corners 3640, KB 290 | textures 33830 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24214 | sound: starved 0 late 0
   43.805 screen 0 so far, 30 s: 1780 frames, 13 late, and 1 behind the cover | us, CPU 4911 and 87136 at most, GPU 12578 and 17570 at most | slowest 87707: update 81447 don 4734 render 955, GPU 9884; behind the cover 69787
   44.105 fps 59.4 screen 0 | us: update 78 don 401 render 4398 longest 39874, for the GPU 1 | draws 89 of 134, corners 3709, KB 290 | textures 33830 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24214 | sound: starved 0 late 0
   46.107 fps 59.4 screen 0 | us: update 267 don 396 render 2034 longest 37538, for the GPU 1 | draws 53 of 66, corners 1762, KB 290 | textures 33830 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 28810 | sound: starved 0 late 0
   47.326 a long frame, screen 1: update 101 ms, don 4, render 245; 0 pictures not read ahead
   47.327 screen 0 left after 33 s: 1969 frames, 14 late, and 1 behind the cover | us, CPU 4675 and 87136 at most, GPU 12257 and 17570 at most | slowest 87707: update 81447 don 4734 render 955, GPU 9884; behind the cover 69787
   48.109 fps 50.4 screen 1 | us: update 1544 don 505 render 3730 longest 351416, for the GPU 1 | draws 32 of 54, corners 857, KB 290 | textures 40110 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 51862 | sound: starved 0 late 0
   50.111 fps 59.9 screen 1 | us: update 100 don 412 render 777 longest 3232, for the GPU 1 | draws 37 of 76, corners 496, KB 290 | textures 40110 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24240 | sound: starved 0 late 0
   52.113 fps 59.9 screen 1 | us: update 104 don 413 render 767 longest 3124, for the GPU 1 | draws 37 of 76, corners 493, KB 290 | textures 40110 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24245 | sound: starved 0 late 0
   54.115 fps 59.4 screen 1 | us: update 797 don 439 render 1958 longest 45961, for the GPU 1 | draws 65 of 140, corners 988, KB 290 | textures 53716 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24304 | sound: starved 0 late 0
   56.117 fps 59.9 screen 1 | us: update 152 don 413 render 1546 longest 2782, for the GPU 1 | draws 75 of 157, corners 1101, KB 290 | textures 53716 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24304 | sound: starved 0 late 0
   57.373 a long frame, screen 0: update 48 ms, don 0, render 205; 0 pictures not read ahead
   57.374 screen 1 left after 9 s: 588 frames, 1 late, and 1 behind the cover | us, CPU 2597 and 45961 at most, GPU 7991 and 11609 at most | slowest 46775: update 740 don 437 render 44784, GPU 9240; behind the cover 352552
   58.119 fps 52.9 screen 0 | us: update 533 don 264 render 3229 longest 254482, for the GPU 1 | draws 33 of 64, corners 889, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   60.121 fps 59.9 screen 0 | us: update 27 don 41 render 2752 longest 24923, for the GPU 1 | draws 52 of 64, corners 3212, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   62.131 fps 56.2 screen 0 | us: update 15 don 4 render 2577 longest 4334, for the GPU 1 | draws 49 of 59, corners 3331, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   64.134 fps 52.4 screen 0 | us: update 16 don 4 render 2592 longest 3165, for the GPU 1 | draws 49 of 59, corners 3314, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   66.143 fps 52.2 screen 0 | us: update 15 don 4 render 2588 longest 3166, for the GPU 2 | draws 50 of 60, corners 3333, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   68.146 fps 54.9 screen 0 | us: update 16 don 4 render 2643 longest 6964, for the GPU 1 | draws 50 of 61, corners 3354, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   70.154 fps 59.2 screen 0 | us: update 26 don 4 render 2604 longest 3875, for the GPU 1 | draws 50 of 60, corners 3354, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   72.157 fps 59.9 screen 0 | us: update 16 don 4 render 2550 longest 2831, for the GPU 1 | draws 51 of 60, corners 3358, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   74.157 fps 59.4 screen 0 | us: update 15 don 4 render 2597 longest 5667, for the GPU 1 | draws 50 of 59, corners 3354, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   76.159 fps 59.9 screen 0 | us: update 15 don 6 render 2524 longest 2782, for the GPU 1 | draws 50 of 59, corners 3338, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   78.163 fps 57.8 screen 0 | us: update 15 don 4 render 2568 longest 2976, for the GPU 1 | draws 51 of 60, corners 3357, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   80.173 fps 52.2 screen 0 | us: update 17 don 4 render 2613 longest 3049, for the GPU 1 | draws 50 of 59, corners 3354, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   82.177 fps 55.9 screen 0 | us: update 15 don 5 render 2934 longest 4255, for the GPU 1 | draws 51 of 65, corners 3941, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   82.969 net: sso.ourtaiko.org: SSL: could not create a context: error:140A9041:SSL routines:SSL_CTX_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:57 UTC
   84.179 fps 59.9 screen 0 | us: update 16 don 4 render 3058 longest 31576, for the GPU 1 | draws 51 of 65, corners 3610, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   86.181 fps 59.9 screen 0 | us: update 15 don 8 render 2262 longest 2996, for the GPU 1 | draws 47 of 59, corners 2928, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   87.382 screen 0 so far, 30 s: 1722 frames, 26 late, and 1 behind the cover | us, CPU 2809 and 32921 at most, GPU 12969 and 20368 at most | slowest 48102: update 14 don 4 render 2601, GPU 10020; behind the cover 256064
   87.408 net: net.ourtaiko.org: SSL: could not create a context: error:140A9041:SSL routines:SSL_CTX_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:58 UTC
   88.183 fps 59.9 screen 0 | us: update 242 don 1067 render 1755 longest 32921, for the GPU 1 | draws 41 of 50, corners 2192, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24216 | sound: starved 0 late 0
   90.185 fps 59.9 screen 0 | us: update 16 don 397 render 1451 longest 12894, for the GPU 1 | draws 42 of 50, corners 1322, KB 290 | textures 33989 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24217 | sound: starved 0 late 0
   91.887 a long frame, screen 1: update 98 ms, don 4, render 97; 0 pictures not read ahead
   91.888 screen 0 left after 34 s: 1980 frames, 26 late, and 1 behind the cover | us, CPU 2703 and 32921 at most, GPU 12289 and 20368 at most | slowest 48102: update 14 don 4 render 2601, GPU 10020; behind the cover 256064
   92.187 fps 54.9 screen 1 | us: update 1059 don 500 render 2027 longest 201021, for the GPU 1 | draws 34 of 46, corners 1103, KB 290 | textures 40571 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 51871 | sound: starved 0 late 0
   94.189 fps 59.9 screen 1 | us: update 832 don 431 render 1273 longest 23023, for the GPU 1 | draws 55 of 121, corners 825, KB 290 | textures 56301 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24311 | sound: starved 0 late 0
   96.191 fps 59.9 screen 1 | us: update 186 don 412 render 1655 longest 12772, for the GPU 1 | draws 76 of 161, corners 1047, KB 290 | textures 56301 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24316 | sound: starved 0 late 0
   96.359 net: otnet.sakura-bot.cn: SSL: could not create a context: error:140A2041:SSL routines:ssl_cert_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:58 UTC
   96.532 net: net.ourtaiko.org: SSL: could not create a context: error:140A9041:SSL routines:SSL_CTX_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:58 UTC
   96.534 online: no server line answered
   96.535 online: asking the origin line
   96.756 net: net.ourtaiko.org: SSL: could not create a context: error:140A9041:SSL routines:SSL_CTX_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 06:58 UTC
   98.193 fps 59.9 screen 1 | us: update 609 don 420 render 1530 longest 11433, for the GPU 1 | draws 81 of 161, corners 1126, KB 290 | textures 56301 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24316 | sound: starved 0 late 0
  100.195 fps 59.9 screen 1 | us: update 434 don 417 render 1346 longest 13574, for the GPU 1 | draws 75 of 162, corners 1089, KB 290 | textures 62558 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 24341 | sound: starved 0 late 0
  100.311 screen 1 left after 8 s: 506 frames, 0 late, and 1 behind the cover | us, CPU 2759 and 23023 at most, GPU 8043 and 12365 at most | slowest 23673: update 20719 don 555 render 1749, GPU 9348; behind the cover 202235
  100.996 a long frame, screen 4: update 107 ms, don 0, render 1; 7 pictures not read ahead, such as game/hit_effect/hit_effect_ok_big.png
  101.132 a long frame, screen 4: update 132 ms, don 0, render 1; 0 pictures not read ahead
  102.197 fps 46.4 screen 4 | us: update 6513 don 206 render 1550 longest 134052, for the GPU 1 | draws 31 of 67, corners 772, KB 290 | textures 60433 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 43777 | sound: starved 0 late 0
  104.199 fps 59.9 screen 4 | us: update 18 don 1 render 360 longest 575, for the GPU 1 | draws 11 of 24, corners 308, KB 290 | textures 60433 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 55543 | sound: starved 0 late 0
  106.201 fps 59.9 screen 4 | us: update 485 don 1 render 416 longest 28742, for the GPU 1 | draws 11 of 24, corners 308, KB 290 | textures 71113 of 78848 KB in 1, refused 0, lost 0 | free KB 53248, heap 61739 | sound: starved 0 late 0
  107.311 a long frame, screen 4: update 159 ms, don 0, render 0; 0 pictures not read ahead
  107.924 a long frame, screen 2: update 184 ms, don 4, render 83; 0 pictures not read ahead
  107.926 screen 4 left after 7 s: 406 frames, 11 late, and 0 behind the cover | us, CPU 2799 and 159597 at most, GPU 6045 and 9911 at most | slowest 160555: update 159100 don 2 render 495, GPU 5880; behind the cover 0
  108.203 fps 48.9 screen 2 | us: update 3842 don 104 render 1464 longest 272349, for the GPU 2 | draws 12 of 35, corners 371, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 48785 | sound: starved 0 late 0
  110.205 fps 59.9 screen 2 | us: update 37 don 418 render 2550 longest 4012, for the GPU 1 | draws 61 of 284, corners 1949, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46235 | sound: starved 0 late 0
  112.206 fps 59.9 screen 2 | us: update 48 don 434 render 2806 longest 4022, for the GPU 1 | draws 69 of 308, corners 2064, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46235 | sound: starved 0 late 0
  114.209 fps 59.9 screen 2 | us: update 57 don 434 render 2831 longest 4061, for the GPU 1 | draws 73 of 336, corners 2209, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46235 | sound: starved 0 late 0
  116.211 fps 59.9 screen 2 | us: update 65 don 440 render 2870 longest 3801, for the GPU 1 | draws 77 of 367, corners 2370, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46235 | sound: starved 0 late 0
  118.213 fps 59.9 screen 2 | us: update 65 don 431 render 2993 longest 3972, for the GPU 1 | draws 79 of 400, corners 2534, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46249 | sound: starved 0 late 0
  120.215 fps 59.9 screen 2 | us: update 65 don 430 render 3014 longest 4130, for the GPU 1 | draws 88 of 400, corners 2570, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46262 | sound: starved 0 late 0
  122.217 fps 59.9 screen 2 | us: update 66 don 441 render 2802 longest 7072, for the GPU 1 | draws 81 of 368, corners 2395, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46262 | sound: starved 0 late 0
  124.219 fps 59.9 screen 2 | us: update 75 don 432 render 3398 longest 6206, for the GPU 1 | draws 83 of 453, corners 3044, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46289 | sound: starved 0 late 0
  126.223 fps 57.8 screen 2 | us: update 73 don 419 render 4164 longest 15246, for the GPU 1 | draws 102 of 541, corners 4732, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46289 | sound: starved 0 late 0
  128.225 fps 59.4 screen 2 | us: update 81 don 433 render 3536 longest 12231, for the GPU 1 | draws 76 of 467, corners 3698, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46289 | sound: starved 0 late 0
  130.227 fps 59.9 screen 2 | us: update 78 don 424 render 2369 longest 3176, for the GPU 1 | draws 65 of 324, corners 2167, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46289 | sound: starved 0 late 0
  132.229 fps 59.4 screen 2 | us: update 71 don 427 render 2422 longest 8440, for the GPU 1 | draws 63 of 311, corners 2048, KB 290 | textures 89887 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46413 | sound: starved 0 late 0
  134.230 fps 57.4 screen 2 | us: update 54 don 394 render 2208 longest 3750, for the GPU 1 | draws 65 of 314, corners 2065, KB 290 | textures 90402 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46297 | sound: starved 0 late 0
  135.760 a long frame, screen 3: update 30 ms, don 3, render 179; 9 pictures not read ahead, such as game/gauge/tamashii_overlay.png
  135.761 screen 2 left after 27 s: 1644 frames, 7 late, and 1 behind the cover | us, CPU 3509 and 15246 at most, GPU 11292 and 19168 at most | slowest 83210: update 75 don 509 render 14662, GPU 13800; behind the cover 273494
  136.230 fps 52.9 screen 3 | us: update 340 don 395 render 3183 longest 213801, for the GPU 1 | draws 52 of 233, corners 1577, KB 290 | textures 29746 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 38248 | sound: starved 0 late 0
  138.232 fps 59.9 screen 3 | us: update 35 don 297 render 1427 longest 14306, for the GPU 1 | draws 51 of 116, corners 981, KB 290 | textures 29788 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 52496 | sound: starved 0 late 0
  138.844 a long frame, screen 1: update 93 ms, don 3, render 97; 4 pictures not read ahead, such as game/rank_result_anim/s82.png
  138.845 screen 3 left after 2 s: 175 frames, 0 late, and 1 behind the cover | us, CPU 2808 and 14306 at most, GPU 5275 and 8493 at most | slowest 16884: update 26 don 428 render 1164, GPU 2171; behind the cover 214689
  140.234 fps 54.4 screen 1 | us: update 1513 don 365 render 2296 longest 194538, for the GPU 1 | draws 70 of 163, corners 1128, KB 290 | textures 60935 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 24600 | sound: starved 0 late 0
  142.236 fps 59.9 screen 1 | us: update 138 don 304 render 1021 longest 1736, for the GPU 1 | draws 77 of 163, corners 1088, KB 290 | textures 60935 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 24605 | sound: starved 0 late 0
  142.820 screen 1 left after 3 s: 238 frames, 1 late, and 1 behind the cover | us, CPU 2675 and 35458 at most, GPU 4881 and 6866 at most | slowest 36300: update 9209 don 491 render 25758, GPU 5187; behind the cover 195601
  144.239 fps 52.9 screen 4 | us: update 3656 don 229 render 1044 longest 69621, for the GPU 1 | draws 46 of 98, corners 923, KB 290 | textures 60950 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 43528 | sound: starved 0 late 0
  146.241 fps 59.9 screen 4 | us: update 147 don 1 render 322 longest 10126, for the GPU 1 | draws 11 of 24, corners 308, KB 290 | textures 64010 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 55081 | sound: starved 0 late 0
  148.242 fps 59.9 screen 4 | us: update 559 don 1 render 376 longest 29503, for the GPU 1 | draws 11 of 24, corners 308, KB 290 | textures 76105 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 59889 | sound: starved 0 late 0
  148.779 a long frame, screen 2: update 146 ms, don 3, render 2; 1 pictures not read ahead, such as select_nijiiro/mod_auto.png
  148.780 screen 4 left after 5 s: 335 frames, 8 late, and 0 behind the cover | us, CPU 2008 and 69621 at most, GPU 3544 and 5841 at most | slowest 70210: update 68096 don 1 render 1524, GPU 5164; behind the cover 0
  150.244 fps 56.4 screen 2 | us: update 1500 don 269 render 1421 longest 152770, for the GPU 1 | draws 44 of 198, corners 1401, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46238 | sound: starved 0 late 0
  152.246 fps 59.9 screen 2 | us: update 33 don 322 render 2079 longest 3173, for the GPU 1 | draws 66 of 298, corners 2017, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46238 | sound: starved 0 late 0
  154.248 fps 59.9 screen 2 | us: update 41 don 322 render 2124 longest 3021, for the GPU 1 | draws 71 of 314, corners 2095, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46238 | sound: starved 0 late 0
  156.250 fps 59.9 screen 2 | us: update 46 don 326 render 2056 longest 2737, for the GPU 1 | draws 74 of 322, corners 2134, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46238 | sound: starved 0 late 0
  158.252 fps 59.9 screen 2 | us: update 46 don 326 render 2325 longest 14415, for the GPU 1 | draws 71 of 335, corners 2210, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  160.254 fps 59.9 screen 2 | us: update 48 don 328 render 2190 longest 3856, for the GPU 1 | draws 76 of 355, corners 2318, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  162.256 fps 59.9 screen 2 | us: update 51 don 328 render 2093 longest 3284, for the GPU 1 | draws 78 of 367, corners 2378, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46503 | sound: starved 0 late 0
  164.258 fps 59.9 screen 2 | us: update 50 don 324 render 2180 longest 3635, for the GPU 1 | draws 82 of 363, corners 2382, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46517 | sound: starved 0 late 0
  166.260 fps 59.9 screen 2 | us: update 54 don 327 render 2089 longest 3125, for the GPU 1 | draws 79 of 363, corners 2354, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46517 | sound: starved 0 late 0
  168.262 fps 59.9 screen 2 | us: update 56 don 325 render 2040 longest 3175, for the GPU 1 | draws 84 of 369, corners 2399, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46517 | sound: starved 0 late 0
  170.264 fps 59.9 screen 2 | us: update 55 don 326 render 2244 longest 3403, for the GPU 1 | draws 84 of 403, corners 2585, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46517 | sound: starved 0 late 0
  172.266 fps 59.9 screen 2 | us: update 56 don 335 render 2629 longest 5046, for the GPU 1 | draws 86 of 452, corners 3282, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46544 | sound: starved 0 late 0
  174.268 fps 59.9 screen 2 | us: update 58 don 373 render 3107 longest 6615, for the GPU 1 | draws 90 of 515, corners 4503, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46544 | sound: starved 0 late 0
  176.270 fps 59.9 screen 2 | us: update 61 don 327 render 3066 longest 4167, for the GPU 1 | draws 107 of 540, corners 4601, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46544 | sound: starved 0 late 0
  178.272 fps 59.9 screen 2 | us: update 61 don 338 render 3074 longest 4229, for the GPU 1 | draws 116 of 549, corners 4682, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46544 | sound: starved 0 late 0
  178.789 screen 2 so far, 30 s: 1801 frames, 0 late, and 1 behind the cover | us, CPU 2819 and 14415 at most, GPU 6996 and 10854 at most | slowest 17066: update 68 don 331 render 2230, GPU 7918; behind the cover 153669
  180.274 fps 59.9 screen 2 | us: update 66 don 331 render 3408 longest 4319, for the GPU 1 | draws 117 of 607, corners 5190, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46544 | sound: starved 0 late 0
  182.276 fps 59.9 screen 2 | us: update 59 don 326 render 3102 longest 4032, for the GPU 1 | draws 103 of 514, corners 4516, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46544 | sound: starved 0 late 0
  184.278 fps 59.9 screen 2 | us: update 51 don 328 render 3073 longest 4204, for the GPU 1 | draws 99 of 488, corners 4289, KB 290 | textures 90386 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46631 | sound: starved 0 late 0
  186.280 fps 59.9 screen 2 | us: update 58 don 344 render 2971 longest 4356, for the GPU 1 | draws 97 of 486, corners 4278, KB 290 | textures 90464 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 63446 | sound: starved 0 late 0
  187.026 a long frame, screen 3: update 123 ms, don 3, render 18; 11 pictures not read ahead, such as result/crown/shine_clear.png
  187.027 screen 2 left after 38 s: 2286 frames, 0 late, and 1 behind the cover | us, CPU 2969 and 14415 at most, GPU 7162 and 10854 at most | slowest 17066: update 68 don 331 render 2230, GPU 7918; behind the cover 153669
  188.285 fps 56.3 screen 3 | us: update 1119 don 331 render 1647 longest 145315, for the GPU 1 | draws 51 of 181, corners 1692, KB 290 | textures 40957 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 24789 | sound: starved 0 late 0
  190.301 fps 60.0 screen 3 | us: update 11 don 272 render 1171 longest 8600, for the GPU 1 | draws 70 of 157, corners 1353, KB 290 | textures 40957 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 24786 | sound: starved 0 late 0
  192.305 fps 58.3 screen 3 | us: update 11 don 267 render 993 longest 2645, for the GPU 1 | draws 68 of 155, corners 1343, KB 290 | textures 40957 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 24786 | sound: starved 0 late 0
  194.308 fps 56.9 screen 3 | us: update 12 don 310 render 1172 longest 3819, for the GPU 1 | draws 68 of 155, corners 1343, KB 290 | textures 40957 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 24785 | sound: starved 0 late 0
  196.324 fps 59.5 screen 3 | us: update 39 don 369 render 1375 longest 5991, for the GPU 1 | draws 67 of 153, corners 1309, KB 290 | textures 40957 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 34512 | sound: starved 0 late 0
  197.289 a long frame, screen 1: update 114 ms, don 4, render 112; 4 pictures not read ahead, such as game/rank_result_anim/s82.png
  197.291 screen 3 left after 10 s: 593 frames, 5 late, and 1 behind the cover | us, CPU 1724 and 18443 at most, GPU 6264 and 11909 at most | slowest 84714: update 14 don 415 render 1448, GPU 5306; behind the cover 146210
  198.326 fps 52.4 screen 1 | us: update 2599 don 474 render 3205 longest 231449, for the GPU 1 | draws 77 of 169, corners 1261, KB 290 | textures 59642 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 25500 | sound: starved 0 late 0
  200.328 fps 59.9 screen 1 | us: update 237 don 409 render 1265 longest 5280, for the GPU 1 | draws 71 of 154, corners 1003, KB 290 | textures 60935 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 24855 | sound: starved 0 late 0
  201.346 screen 1 left after 4 s: 241 frames, 2 late, and 1 behind the cover | us, CPU 3807 and 42724 at most, GPU 8210 and 11939 at most | slowest 43422: update 36645 don 500 render 5579, GPU 10680; behind the cover 232732
  202.034 a long frame, screen 4: update 110 ms, don 0, render 1; 7 pictures not read ahead, such as game/hit_effect/hit_effect_ok_big.png
  202.158 a long frame, screen 4: update 121 ms, don 0, render 1; 0 pictures not read ahead
  202.362 fps 48.6 screen 4 | us: update 5075 don 404 render 1594 longest 123328, for the GPU 1 | draws 65 of 139, corners 1169, KB 290 | textures 52688 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 38848 | sound: starved 0 late 0
  204.365 fps 58.4 screen 4 | us: update 925 don 1 render 391 longest 44223, for the GPU 1 | draws 11 of 24, corners 308, KB 290 | textures 60950 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 71377 | sound: starved 0 late 0
  206.367 fps 59.9 screen 4 | us: update 137 don 1 render 410 longest 7871, for the GPU 1 | draws 11 of 24, corners 308, KB 290 | textures 64010 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 60774 | sound: starved 0 late 0
  208.369 fps 59.9 screen 4 | us: update 761 don 1 render 416 longest 34354, for the GPU 1 | draws 11 of 24, corners 308, KB 290 | textures 78354 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 60674 | sound: starved 0 late 0
  208.843 a long frame, screen 2: update 181 ms, don 4, render 3; 1 pictures not read ahead, such as select_nijiiro/mod_auto.png
  208.844 screen 4 left after 7 s: 413 frames, 10 late, and 0 behind the cover | us, CPU 2332 and 123328 at most, GPU 6050 and 11051 at most | slowest 124376: update 121445 don 3 render 1880, GPU 6553; behind the cover 0
  210.371 fps 54.9 screen 2 | us: update 1760 don 367 render 1997 longest 189705, for the GPU 1 | draws 46 of 210, corners 1474, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46489 | sound: starved 0 late 0
  212.373 fps 59.9 screen 2 | us: update 43 don 432 render 2801 longest 4268, for the GPU 1 | draws 66 of 298, corners 2018, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46489 | sound: starved 0 late 0
  214.375 fps 59.9 screen 2 | us: update 57 don 431 render 2911 longest 3955, for the GPU 1 | draws 71 of 314, corners 2099, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46489 | sound: starved 0 late 0
  216.380 fps 57.3 screen 2 | us: update 62 don 425 render 2812 longest 9308, for the GPU 1 | draws 64 of 305, corners 2047, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  216.901 net: otnet.sakura-bot.cn: SSL: could not create a context: error:140A2041:SSL routines:ssl_cert_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 07:00 UTC
  216.963 net: net.ourtaiko.org: SSL: could not create a context: error:140A9041:SSL routines:SSL_CTX_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 07:00 UTC
  216.964 online: no server line answered
  216.964 online: asking the origin line
  218.336 net: net.ourtaiko.org: SSL: could not create a context: error:140A9041:SSL routines:SSL_CTX_new:malloc failure (curl 27, errno 0); Wi-Fi state 3, clock 2026-12-25 07:00 UTC
  218.382 fps 59.4 screen 2 | us: update 72 don 432 render 2829 longest 9227, for the GPU 1 | draws 62 of 318, corners 2123, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  220.384 fps 59.9 screen 2 | us: update 65 don 426 render 2834 longest 3531, for the GPU 1 | draws 62 of 328, corners 2167, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  222.385 fps 59.9 screen 2 | us: update 73 don 426 render 2873 longest 4037, for the GPU 1 | draws 64 of 330, corners 2192, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  224.387 fps 59.9 screen 2 | us: update 70 don 424 render 2770 longest 3594, for the GPU 1 | draws 63 of 312, corners 2105, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  226.403 fps 59.5 screen 2 | us: update 71 don 432 render 2774 longest 3891, for the GPU 1 | draws 66 of 322, corners 2146, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46515 | sound: starved 0 late 0
  228.405 fps 59.9 screen 2 | us: update 36 don 440 render 3195 longest 4504, for the GPU 1 | draws 86 of 344, corners 2668, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 49093 | sound: starved 0 late 0
  230.407 fps 59.9 screen 2 | us: update 63 don 443 render 2398 longest 11505, for the GPU 1 | draws 59 of 280, corners 1897, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  232.409 fps 59.9 screen 2 | us: update 46 don 437 render 2779 longest 3544, for the GPU 1 | draws 66 of 300, corners 2027, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  234.411 fps 59.9 screen 2 | us: update 56 don 442 render 2841 longest 3869, for the GPU 1 | draws 71 of 316, corners 2104, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  236.413 fps 59.9 screen 2 | us: update 58 don 436 render 2763 longest 4157, for the GPU 1 | draws 75 of 323, corners 2180, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  238.415 fps 59.9 screen 2 | us: update 36 don 444 render 3233 longest 4295, for the GPU 1 | draws 82 of 339, corners 2591, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  238.849 screen 2 so far, 30 s: 1793 frames, 4 late, and 1 behind the cover | us, CPU 3408 and 9308 at most, GPU 10914 and 14670 at most | slowest 83957: update 64 don 427 render 8286, GPU 10612; behind the cover 190767
  240.417 fps 59.9 screen 2 | us: update 54 don 442 render 2905 longest 3858, for the GPU 1 | draws 76 of 355, corners 2303, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  242.419 fps 59.9 screen 2 | us: update 63 don 442 render 2910 longest 4035, for the GPU 1 | draws 77 of 366, corners 2351, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46490 | sound: starved 0 late 0
  244.421 fps 59.9 screen 2 | us: update 69 don 439 render 2989 longest 3930, for the GPU 1 | draws 84 of 380, corners 2456, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46517 | sound: starved 0 late 0
  246.423 fps 59.9 screen 2 | us: update 69 don 446 render 2892 longest 4220, for the GPU 1 | draws 82 of 368, corners 2382, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46517 | sound: starved 0 late 0
  248.425 fps 59.9 screen 2 | us: update 71 don 439 render 2795 longest 3731, for the GPU 1 | draws 79 of 371, corners 2375, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46517 | sound: starved 0 late 0
  250.427 fps 59.9 screen 2 | us: update 62 don 438 render 3363 longest 4942, for the GPU 1 | draws 92 of 435, corners 3018, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46517 | sound: starved 0 late 0
  252.385 a long frame, screen 1: update 114 ms, don 4, render 119; 5 pictures not read ahead, such as game/rank_result_anim/s82.png
  252.386 screen 2 left after 43 s: 2590 frames, 4 late, and 1 behind the cover | us, CPU 3455 and 9308 at most, GPU 11032 and 15964 at most | slowest 83957: update 64 don 427 render 8286, GPU 10612; behind the cover 190767
  252.429 fps 53.4 screen 1 | us: update 1145 don 538 render 4735 longest 239267, for the GPU 1 | draws 90 of 419, corners 3040, KB 290 | textures 49949 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 49849 | sound: starved 0 late 0
  254.431 fps 59.9 screen 1 | us: update 659 don 408 render 1528 longest 17108, for the GPU 1 | draws 76 of 167, corners 1106, KB 290 | textures 60935 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 24855 | sound: starved 0 late 0
  256.433 fps 59.9 screen 1 | us: update 633 don 411 render 1437 longest 6124, for the GPU 1 | draws 80 of 161, corners 1120, KB 290 | textures 60935 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 24859 | sound: starved 0 late 0
  258.318 screen 1 left after 5 s: 356 frames, 0 late, and 1 behind the cover | us, CPU 3064 and 23471 at most, GPU 7856 and 11393 at most | slowest 24556: update 875 don 447 render 22149, GPU 7662; behind the cover 240565
  258.436 fps 59.9 screen 4 | us: update 211 don 413 render 1340 longest 5080, for the GPU 1 | draws 75 of 162, corners 1089, KB 290 | textures 60935 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 36298 | sound: starved 0 late 0
  259.141 a long frame, screen 4: update 146 ms, don 0, render 1; 0 pictures not read ahead
  260.437 fps 46.9 screen 4 | us: update 6374 don 133 render 786 longest 148391, for the GPU 1 | draws 21 of 46, corners 677, KB 290 | textures 60950 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 71377 | sound: starved 0 late 0
  262.439 fps 59.9 screen 4 | us: update 78 don 1 render 380 longest 7620, for the GPU 1 | draws 11 of 24, corners 308, KB 290 | textures 62042 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 58800 | sound: starved 0 late 0
  264.441 fps 59.9 screen 4 | us: update 465 don 1 render 440 longest 27786, for the GPU 1 | draws 11 of 24, corners 308, KB 290 | textures 71630 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 60730 | sound: starved 0 late 0
  265.781 a long frame, screen 2: update 180 ms, don 4, render 3; 1 pictures not read ahead, such as select_nijiiro/mod_auto.png
  265.783 screen 4 left after 7 s: 411 frames, 10 late, and 0 behind the cover | us, CPU 2316 and 148391 at most, GPU 5590 and 9091 at most | slowest 149430: update 146771 don 2 render 1618, GPU 6486; behind the cover 0
  266.443 fps 55.4 screen 2 | us: update 2101 don 174 render 883 longest 189024, for the GPU 1 | draws 22 of 86, corners 703, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46473 | sound: starved 0 late 0
  268.445 fps 59.9 screen 2 | us: update 41 don 445 render 2657 longest 3998, for the GPU 1 | draws 63 of 288, corners 1960, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46486 | sound: starved 0 late 0
  270.447 fps 59.9 screen 2 | us: update 54 don 447 render 2798 longest 4361, for the GPU 1 | draws 70 of 312, corners 2089, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46486 | sound: starved 0 late 0
  272.450 fps 59.9 screen 2 | us: update 60 don 440 render 2861 longest 4089, for the GPU 1 | draws 74 of 344, corners 2249, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46486 | sound: starved 0 late 0
  274.451 fps 59.9 screen 2 | us: update 64 don 441 render 2887 longest 3818, for the GPU 1 | draws 77 of 372, corners 2390, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46486 | sound: starved 0 late 0
  276.453 fps 59.9 screen 2 | us: update 66 don 438 render 3051 longest 4044, for the GPU 1 | draws 81 of 404, corners 2556, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46513 | sound: starved 0 late 0
  278.455 fps 59.9 screen 2 | us: update 67 don 442 render 2979 longest 4173, for the GPU 1 | draws 87 of 392, corners 2532, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46513 | sound: starved 0 late 0
  280.460 fps 56.8 screen 2 | us: update 70 don 390 render 2754 longest 9138, for the GPU 1 | draws 73 of 357, corners 2325, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46513 | sound: starved 0 late 0
  282.476 fps 59.5 screen 2 | us: update 69 don 432 render 2602 longest 3778, for the GPU 1 | draws 72 of 384, corners 2473, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46513 | sound: starved 0 late 0
  284.478 fps 59.9 screen 2 | us: update 72 don 438 render 2723 longest 3953, for the GPU 1 | draws 84 of 396, corners 2675, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46513 | sound: starved 0 late 0
  286.480 fps 59.9 screen 2 | us: update 80 don 441 render 3530 longest 6238, for the GPU 1 | draws 89 of 473, corners 3462, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46540 | sound: starved 0 late 0
  288.482 fps 59.9 screen 2 | us: update 61 don 440 render 4211 longest 5487, for the GPU 1 | draws 93 of 484, corners 4501, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46540 | sound: starved 0 late 0
  290.623 a long frame, screen 1: update 113 ms, don 4, render 104; 5 pictures not read ahead, such as game/rank_result_anim/s82.png
  290.624 screen 2 left after 24 s: 1471 frames, 3 late, and 1 behind the cover | us, CPU 3693 and 9138 at most, GPU 11520 and 18477 at most | slowest 99339: update 67 don 423 render 8648, GPU 10158; behind the cover 190133
  290.625 fps 54.1 screen 1 | us: update 1037 don 531 render 5138 longest 222197, for the GPU 1 | draws 97 of 481, corners 4650, KB 290 | textures 49540 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 48966 | sound: starved 0 late 0
  292.636 fps 60.1 screen 1 | us: update 533 don 410 render 2015 longest 24066, for the GPU 1 | draws 91 of 191, corners 1315, KB 290 | textures 58350 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 24840 | sound: starved 0 late 0
  294.638 fps 59.9 screen 1 | us: update 1000 don 435 render 1434 longest 25311, for the GPU 1 | draws 69 of 148, corners 1032, KB 290 | textures 76129 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 24916 | sound: starved 0 late 0
  296.640 fps 59.9 screen 1 | us: update 165 don 409 render 1363 longest 2534, for the GPU 1 | draws 68 of 157, corners 1008, KB 290 | textures 76129 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 24916 | sound: starved 0 late 0
  298.642 fps 59.9 screen 1 | us: update 167 don 408 render 1135 longest 1987, for the GPU 1 | draws 66 of 151, corners 895, KB 290 | textures 76129 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 24916 | sound: starved 0 late 0
  298.809 screen 1 left after 8 s: 491 frames, 2 late, and 1 behind the cover | us, CPU 2806 and 25311 at most, GPU 8122 and 11453 at most | slowest 25897: update 23031 don 625 render 1655, GPU 6584; behind the cover 223434
  299.487 a long frame, screen 4: update 102 ms, don 0, render 1; 7 pictures not read ahead, such as game/hit_effect/hit_effect_ok_big.png
  299.623 a long frame, screen 4: update 133 ms, don 0, render 1; 0 pictures not read ahead
  300.644 fps 46.9 screen 4 | us: update 6369 don 216 render 1224 longest 134820, for the GPU 1 | draws 30 of 68, corners 749, KB 290 | textures 60950 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 43779 | sound: starved 0 late 0
  302.646 fps 59.9 screen 4 | us: update 18 don 1 render 349 longest 532, for the GPU 1 | draws 11 of 24, corners 288, KB 290 | textures 60950 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 57043 | sound: starved 0 late 0
  304.648 fps 59.9 screen 4 | us: update 592 don 1 render 398 longest 34000, for the GPU 1 | draws 11 of 24, corners 288, KB 290 | textures 71630 of 87040 KB in 2, refused 0, lost 0 | free KB 45056, heap 61740 | sound: starved 0 late 0
  306.287 a long frame, screen 2: update 179 ms, don 4, render 19; 1 pictures not read ahead, such as select_nijiiro/mod_auto.png
  306.288 screen 4 left after 7 s: 411 frames, 10 late, and 0 behind the cover | us, CPU 2341 and 134820 at most, GPU 5595 and 9710 at most | slowest 135853: update 133052 don 2 render 1766, GPU 6400; behind the cover 0
  306.650 fps 54.9 screen 2 | us: update 2029 don 114 render 819 longest 203647, for the GPU 1 | draws 14 of 45, corners 419, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 49036 | sound: starved 0 late 0
  308.652 fps 59.9 screen 2 | us: update 38 don 428 render 2637 longest 3914, for the GPU 1 | draws 61 of 292, corners 1964, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46486 | sound: starved 0 late 0
  310.654 fps 59.9 screen 2 | us: update 52 don 442 render 2949 longest 4249, for the GPU 1 | draws 74 of 357, corners 2307, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46486 | sound: starved 0 late 0
  312.656 fps 59.9 screen 2 | us: update 66 don 441 render 2932 longest 4283, for the GPU 1 | draws 78 of 370, corners 2378, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46486 | sound: starved 0 late 0
  314.658 fps 59.9 screen 2 | us: update 67 don 439 render 2836 longest 4178, for the GPU 1 | draws 77 of 361, corners 2387, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46513 | sound: starved 0 late 0
  316.660 fps 59.9 screen 2 | us: update 70 don 470 render 3249 longest 7398, for the GPU 1 | draws 80 of 440, corners 2799, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46513 | sound: starved 0 late 0
  318.662 fps 59.9 screen 2 | us: update 67 don 433 render 2778 longest 3913, for the GPU 1 | draws 82 of 405, corners 2558, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46513 | sound: starved 0 late 0
  320.664 fps 59.9 screen 2 | us: update 75 don 435 render 2735 longest 4201, for the GPU 1 | draws 83 of 408, corners 2606, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46513 | sound: starved 0 late 0
  322.666 fps 59.9 screen 2 | us: update 77 don 443 render 3513 longest 6352, for the GPU 1 | draws 89 of 473, corners 3368, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46540 | sound: starved 0 late 0
  324.668 fps 59.9 screen 2 | us: update 86 don 434 render 4313 longest 6235, for the GPU 1 | draws 112 of 580, corners 4954, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46540 | sound: starved 0 late 0
  326.670 fps 59.9 screen 2 | us: update 75 don 433 render 4371 longest 6153, for the GPU 1 | draws 109 of 576, corners 4921, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 46540 | sound: starved 0 late 0
  328.672 fps 59.9 screen 2 | us: update 64 don 449 render 4516 longest 6924, for the GPU 1 | draws 112 of 498, corners 4836, KB 290 | textures 89401 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 56266 | sound: starved 0 late 0
  329.629 a long frame, screen 1: update 94 ms, don 4, render 107; 5 pictures not read ahead, such as game/rank_result_anim/s82.png
  329.631 screen 2 left after 23 s: 1389 frames, 0 late, and 1 behind the cover | us, CPU 3985 and 8126 at most, GPU 11971 and 18437 at most | slowest 16861: update 65 don 419 render 2745, GPU 12738; behind the cover 204751
  330.674 fps 54.4 screen 1 | us: update 1455 don 520 render 3797 longest 206486, for the GPU 1 | draws 90 of 307, corners 2495, KB 290 | textures 56112 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 24830 | sound: starved 0 late 0
  332.676 fps 59.9 screen 1 | us: update 161 don 406 render 1761 longest 2763, for the GPU 1 | draws 86 of 186, corners 1264, KB 290 | textures 56112 of 95232 KB in 3, refused 0, lost 0 | free KB 36864, heap 24830 | sound: starved 0 late 0
`
