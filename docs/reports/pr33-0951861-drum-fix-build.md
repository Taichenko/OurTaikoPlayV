# PR #33 `0951861`：幽灵/远程双人触控鼓恢复完整大小并置顶（2026-12-27）

PR：<https://github.com/Taichenko/OurTaikoPlayV/pull/33>「幽灵对战与远程双人：触控鼓恢复完整大小并置顶」
分支 `fix/ghost-drum-full-top` → `feat/r66-online`（PR #32 分支之上），提交 `0951861`，由用户要求「这个你来改」后本地实现。

## 用户要求

- 实机 PR #32 联机包后反馈：幽灵模式触控鼓大小不对，把鼓放大到上一次的大小，然后图层置顶；随后补充 **远程双人也改**。

## 改动

- `port/app/src/game.c`：
  - 去掉 `cf0f2dc` 给双轨加的 `DRUM_UNDER_TWO = 42` 缩放与小号置底。幽灵对战和远程双人的双轨演奏，触控鼓改用 `settings.drum_pad_size` 完整值（同单人/上一次），50%/100%/150% 按设置真实缩放，不再 42% 或 100% 封顶。
  - 双轨时 `draw_drum_pad()` 从 HUD 最后一个移到 `draw_kusudama()` 之后：在全部演奏画面、轨道、HUD、连打数、加分/判定文字、评价、Kusudama 等之上（仍低于开场幕布、暂停菜单、FPS 读数）；完结演出淡出仍保留。
  - 单人演奏不变（触控鼓仍是 HUD 最后一层，连打数等在其上）；联机房间单轨不变。
- `port/app/tests/ending_test.c`：双轨（SECOND_GHOST demo）断言改为全尺寸比例（50%<100%<150%，高度 2×/1.5×）且位于连打数/rank/Kusudama 之后、演奏最后；单人旧断言保留。

## 验证（Linux 192.168.1.36）

- `port/scripts/test.sh ending_test` → **ok / all ok**。
- `port/scripts/test.sh ghost_pictures_test second_seat_test touch_test` → `touch_test ok`、`second_seat_test ok`；`ghost_pictures_test` 在 Linux 因既有 `nftw`/`FTW_PHYS` 未声明编译失败（glibc feature 宏，旧测试可移植性问题，与改动无关，未验证）。
- `OTPV_ONLINE=1 bash port/scripts/build.sh --assets`：exit 0，增量编译 8 步（23:26:17–23:28:21）。
- `build/online-vita/OurTaikoPlayV.vpk`：**77,957,029 字节**，SHA-256 `542f8a9fb4833e69ae306004db2cb57eafd39ca70f35c9359587d9a9ea40a67d`。
- `eboot.bin`：4,015,488 字节，SHA-256 `f4a326699619dbce7da36cfbc9000867d285a2a3fb0c532197adc43bc4ed1984`。
- `sce_sys/param.sfo` 912 字节 SHA-256 `2118be171ca54340968b36f1aee064a88c5d5c9931fcb458970ad1b878406c7d`；zip 162 条目，CRC 全过。
- 已拉回 Windows `dist\OurTaikoPlayV.vpk` 并留副本 `dist\OurTaikoPlayV-online-r66-drumfix-0951861.vpk`。
- 已覆盖上传 Vita `192.168.1.102:1337` 的 `ux0:/OurTaikoPlayV.vpk`（原为 PR #32 a8c74ee 联机包 77,956,672 字节），读回 SHA-256 `542f8a9f…` **match True**。
- **未做真机视觉复测**：请重新安装后在真机分别开幽灵对战、远程双人确认触控鼓恢复上一次完整大小且置顶（连打数/评价/大玉不再盖住鼓）；单人、联机房间保持原样。
