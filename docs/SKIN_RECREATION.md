# ç”¨çœŸå®çš„ OurTaikoPlay ç´ æé‡åšç•Œé¢ï¼ˆ2026-12-21ï¼‰

## ç»“è®ºå…ˆå†™

ä¸Šä¸€ç‰ˆçš„ç•Œé¢æ˜¯**ç¨‹åºç”»çš„å‡ ä½•å›¾å½¢**ï¼ˆåœ†ã€çŸ©å½¢ã€5Ã—7 ç‚¹é˜µå­—ï¼‰ï¼Œæ²¡æœ‰ç”¨ OurTaikoPlay çš„èµ„æº â€”â€” è¿™æ˜¯é”™çš„ã€‚
ç°åœ¨å››ä¸ªç”»é¢å…¨éƒ¨æ”¹ä¸ºåŠ è½½ **OTPlayNijiiroSkin** çš„ PNGï¼š

- æ¥æºï¼š<https://code.ourtaiko.org/OurTaiko/OTPlayNijiiroSkin>ï¼Œcommit `4f9d7bb`
- å®ƒæ˜¯ OurTaikoPlay çš„ **DefaultSkin submodule**ï¼ˆæ¸¸æˆè¿è¡Œæ—¶çœŸæ­£åœ¨ç”¨çš„é‚£ä»½çš®è‚¤ï¼‰ï¼Œ
  `Graphics/` 1110 ä¸ªæ–‡ä»¶ã€140.5 MBï¼›`Sounds/` æ˜¯æ¸¸æˆè‡ªå¸¦çš„å‡»æ‰“/æ°”çƒéŸ³æ•ˆã€‚
- æœ¬ä»“åº“ä¸å¤åˆ¶è¿™ä»½çš®è‚¤ï¼ˆGPL ä¸»ä»“åº“ä¸è¦†ç›–çš®è‚¤æˆæƒï¼‰ï¼›æ„å»ºæ—¶ç”¨ `-DOTPV_SKIN_DIR=...` æŒ‡å‘æœ¬åœ°æ£€å‡ºï¼Œ
  CMake åªæŠŠç”¨åˆ°çš„ 25.8 MB å­é›†æ‰“è¿› VPK çš„ `app0:/data/skin/`ã€‚

## æ”¹äº†ä»€ä¹ˆ

| ç”»é¢ | ä¹‹å‰ | ç°åœ¨ï¼ˆçœŸå®ç´ æï¼‰ |
|---|---|---|
| Entry | æ¸å˜è‰² + ç”»çš„å’šé…± + çŸ©å½¢æŒ‰é’® | `entry/background/bg.png` ç¥­å…¸è¡—æ™¯ã€`mode_select/box/0,1.png` é€‰æ¨¡å¼æ¿ã€`box_highlight_center.png` é«˜äº®ã€`side_select/credit_pill.png` 1P ç‰Œ |
| Song Select | æ¸å˜ + è‰²å—å¡ç‰‡ | `song_select/box/background/{genre}.png` èƒŒæ™¯ã€`box/bar_genre/{n}.png` æ›²ç›®æ¿ã€`diff_select/difficulty_bar/{0..4}.png` éš¾åº¦å¡ã€`yellow_box/level_number/{n}.png` ç­‰çº§æ•°å­—ã€`yellow_box/crown_clear|fc|dfc/{0..4}.png` çš‡å†  |
| Play | ç”»çš„åœ†å½“éŸ³ç¬¦/é¼“/é­‚æ§½ | `game/lane/1p_lane_cover.png`ã€`drum.png`ã€`drum_don/kat.png`ã€`lane_difficulty.png`ã€`lane_hit_circle.png`ã€`score_number.png`ã€`lane_background.png`ï¼›`game/notes/notes_atlas.png` çš„ 192px éŸ³ç¬¦å›¾é›†ï¼ˆæŒ‰ `notes_atlas.png.meta` çš„ Sprite rect åˆ‡ï¼‰ï¼›`game/gauge/` çš„ 50 æ ¼é­‚æ§½ã€clear æ ‡ã€é­‚ç‰ï¼›`game/hit_effect/judge_good|ok|bad.png`ï¼›`game/combo/counter*.png`ï¼›`game/drumroll_counter/*`ï¼›`game/gogo_time/fire.png` |
| Result | è‰²å—é¢æ¿ | `result/background/bg_sky_clear.png` / `background_1p.png`ã€`bg_header.png`ã€`bg_fuji_clear.png`ã€`footer_1p.png`ã€`score/overlay/0.png`ã€`crown/crown_*.png`ã€`crown/message/*.png`ã€`score/score_num.png`ã€`score/judge_num.png` |

åæ ‡å…¨éƒ¨æŒ‰ OuRustTaiko / OurTaikoPlay çš„ 1920Ã—1080 è®¾è®¡ç¨¿æ¢ç®—ï¼š`x*0.5`ã€`y*0.5+2` åˆ° 960Ã—544ã€‚
ï¼ˆ`JUDGE_X=618`ã€`LANE_TOP=276`ã€`LANE_HEIGHT=264`ã€`GAUGE_LEFT=738`ã€éŸ³ç¬¦ 192pxã€50 æ ¼Ã—21pxï¼Œéƒ½ç…§æŠ„è‡ª
`OuRustTaiko/src/player.rs`ã€‚ï¼‰

éŸ³æ•ˆä¹Ÿæ¢æˆçš®è‚¤é‡Œçš„ `Sounds/don.ogg`ã€`ka.ogg`ã€`balloon_pop.ogg`ï¼ˆVorbis è§£ç åè¿›æ··éŸ³ï¼‰ï¼Œ
æ²¡æœ‰æ–‡ä»¶æ—¶æ‰é€€å›åˆæˆéŸ³ã€‚

## è¸©åˆ°çš„å‘ï¼ˆéƒ½ä¿®äº†ï¼‰

- `result/score/score_num.png` å®½ 1280 ä½†å®é™…æ˜¯ **20 ä¸ª 64px æ•°å­—æ ¼**ï¼ˆå‰ 10 æ ¼æ˜¯å¤§æ•°å­—ï¼‰ï¼Œ
  æŒ‰ 10 æ ¼åˆ‡ä¼šæŠŠä¸¤ä¸ªæ•°å­—è¿åœ¨ä¸€èµ·è¯»æˆä¹±ç ï¼›`result/score/judge_num.png` æ‰æ˜¯ 10Ã—36pxã€‚
- é•¿éŸ³ç¬¦ï¼ˆè¿æ‰“/æ°”çƒï¼‰çš„å¤´éƒ¨å·²æ»šå‡ºå±å¹•å·¦ä¾§æ—¶ä¸èƒ½ç”¨â€œå¤´éƒ¨åœ¨å±å¹•å†…â€æ¥è£å‰ªï¼Œå¦åˆ™æ•´æ¡ä¹Ÿä¸ç”»ã€‚
- `entry/side_select/credit_flash.png` æ˜¯ä¸€å¼ ç™½è‰²é—ªå›¾ï¼Œç›´æ¥ç›–åœ¨ credit_pill ä¸Šä¼šå˜æˆç™½å—ï¼ˆåªåœ¨æŒ‰ä¸‹æ—¶é—ªä¸€ä¸‹ï¼‰ã€‚

## è¿˜æ²¡åšçš„ï¼ˆä¸‹ä¸€æ­¥ï¼‰

- **èˆå°èƒŒæ™¯**ï¼šOurTaikoPlay çš„èˆå°æ˜¯ `Resources/Stage/*.otanim` åŠ¨ç”»ï¼ˆèˆè€…ã€ç¯ç¬¼ã€åœºæ™¯ã€GOGO çˆ†ç‚¸ï¼‰ï¼Œ
  ç›®å‰è¿˜æ˜¯æš–è‰²æ¸å˜å ä½ã€‚`.otanim` çš„æ ¼å¼åœ¨ OuRustTaiko çš„ `backdrop.rs` é‡Œæœ‰å®Œæ•´è§£æå®ç°ï¼Œå¯ä»¥ç§»æ¤ã€‚
- **å­—ä½“**ï¼šVita ç«¯æ–‡å­—ç”¨çš„æ˜¯ç³»ç»Ÿ PVF å­—ä½“ï¼ˆèƒ½æ˜¾ç¤ºæ—¥æ–‡/ä¸­æ–‡ï¼‰ï¼Œè¿˜ä¸æ˜¯ OurTaikoPlay çš„ UI å­—ä½“ï¼›
  æ›²åå­—ä½“æ˜¯ `Assets/OurTaiko/Fonts/å¤§æ±Ÿæˆ·å‹˜äº­æµ.otf`ï¼ˆCFFï¼‰ï¼Œstb_truetype è¯»ä¸äº†ã€‚
  ä¸»æœºé¢„è§ˆï¼ˆWindowsï¼‰ç”¨çš„æ˜¯ 5Ã—7 ç‚¹é˜µï¼Œä»…åšå¸ƒå±€æ£€æŸ¥ã€‚
- åˆ¤å®šçš„ `hit_effect` å¤–åœˆã€combo 50/100 å¤§å­—æŠ¥ã€æ°”çƒ/è‘›ç‰ã€åˆ†æ”¯æ ‡è¯†ã€è§¦æ‘¸é¼“è¿˜æ²¡æ¥åˆ°çœŸå®ç´ æä¸Šã€‚

## æ„å»ºä¸äº§ç‰©

```powershell
cmake -S port/app -B C:/Temp/otpv-vita -G Ninja -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_TOOLCHAIN_FILE="$env:VITASDK/share/vita.toolchain.cmake" ^
      -DOTPV_SKIN_DIR=C:/Temp/OTPlayNijiiroSkin/Graphics ^
      -DOTPV_SOUND_DIR=C:/Temp/OTPlayNijiiroSkin/Sounds
cmake --build C:/Temp/otpv-vita
```

äº§ç‰©ï¼š`dist/OurTaikoPlayV.vpk`ï¼ˆ25,173,156 Bï¼Œ413 ä¸ªæ¡ç›®ï¼šeboot + LiveArea + `data/skin/` + `data/sound/`ï¼‰ã€‚
å®¿ä¸»æœºé¢„è§ˆï¼š`port/app/tests/` + `tools` é‡Œçš„ç¼–è¯‘æ–¹æ³•ï¼ˆ`gcc -w` ç¼–è¯‘ game/gfx_soft/skinï¼Œ`g++` é“¾æ¥ï¼‰ã€‚

é¢„è§ˆå›¾ï¼ˆ960Ã—544ï¼ŒçœŸå®çš®è‚¤æ¸²æŸ“ï¼‰ï¼š`docs/screens/{entry,select,play,result}.png`ã€‚

çœŸæœºè¿˜æ²¡æµ‹ï¼šFTP 192.168.1.106:1337 å½“å‰ä¸å¯è¾¾ï¼ˆè¶…æ—¶ï¼‰ã€‚

---

## µÚ¶şÂÖ£¨2026-12-21 Íí£©£ºÔ­°æ×ÖÌå¡¢.otanim ÎèÌ¨¡¢ÏÔ´æÓÅ»¯

### ×ÖÌå£¨Ô­°æ×ÖÌåÎÄ¼ş£¬°´ÓÃÍ¾·Ö¹¤£©

| ÓÃÍ¾ | ×ÖÌå | À´Ô´ |
|---|---|---|
| UI ÎÄ×Ö | `ResourceHanRoundedCN-Heavy.ttf`£¨`Fonts/` Ô­¼ş£© | OurTaikoPlay ×Ô´ø£»Óë `UiFonts/HanRounded SDF` Í¬×å |
| ÇúÃû / ±êÌâ£¨Edo ·ç¸ñ£© | `´ó½­»§¿±Í¤Á÷.otf` ¡ú ×ª»»Îª TrueType `title.ttf`£¨`otf2ttf` + fontTools/cu2qu£¬¶ş´ÎÇúÏß½üËÆ£© | OurTaikoPlay `Fonts/´ó½­»§¿±Í¤Á÷.otf` |

- Vita ¶Ë£º`vita2d_load_font_file`£¨libvita2d ÄÚ²¿ÓÃ FreeType£©¼ÓÔØ `app0:/data/fonts/{ui,title}.ttf`£»PVF Ö»×÷È±×ÖÌåÊ±µÄ¶µµ×¡£
- Ö÷»úÔ¤ÀÀ£º`stb_truetype` ¼ÓÔØÍ¬Ò»·İ TTF¡£
- ×ø±ê£º×ÖÌå API ÒÔ¡°»ùÏß¡±¶¨Î»£¬ËŞÖ÷»úÓÃ `stbtt_GetFontVMetrics` µÄ ascent£¬Vita ¶ËÓÃ `0.8 * px` ½üËÆ£¬»»Ëã³ÉÍ¬Ò»Ì×¡°¶¥¶ÔÆë¡±×ø±ê¡£
- Í³Ò»¶ÈÁ¿£º`gfx_text(scale)` µÄ em ¸ß = `scale * 18` ÏñËØ£»`dtext(size_design)` ´«Èë `scale = size_design / 36`£¬ÕıºÃ¶ÔÓ¦ 0.5 Ëõ·ÅºóµÄÉè¼Æ×ÖºÅ¡£

### ÎèÌ¨±³¾°£º`Resources/Stage/*.otanim` ÕæÊµ½âÎö

ĞÂÔö `port/app/src/otanim.{h,c}` + `stage.{h,c}`£¨C11£¬zlib ½âÑ¹£©£¬°´ OuRustTaiko `backdrop.rs` µÄ¸ñÊ½ËµÃ÷ÊµÏÖ£º

- ¶Á `OTAN` v1£º`INFO`£¨view 1920¡Á1080 »ò 1920¡Á276¡¢unit 0.5£©¡¢`TEXR`£¨ÄÚÇ¶ PNG ¡ú ÏÔ´æÎÆÀí£©¡¢`PART`£¨zlib ¡ú ²¿¼ş UV£©¡¢`CLIP`£¨zlib ¡ú Ö¡ ¡ú »æÖÆ±í£¬º¬ `difference` ÀÛ¼Æ£©¡£
- Ö»±£ÁôÊµ¼ÊĞèÒªµÄ clip£¨header/scene/footer µÄ `normal`£¬dancer µÄ `rig`£©£¬±ÜÃâ°Ñ 10560 Ö¡µÄ `clear` clip Ò²Èû½øÄÚ´æ¡£
- °´Ô­Ê¼²¼¾Ö»æÖÆ£º`UPPER`(0,0,1920,276) ¡ú ÆÁÄ» `(0,2,960,138)`£»`LOWER`(0,540,1920,540) ¡ú `(0,272,960,270)`£»ÎèÕßÕûÆÁ `(0,2,960,540)`¡£
- ÎèÕß£º3¨C5 ÈËËæ»ê²ÛµãÁÁ£¬Ö¡ 80¨C719 Ñ­»·£¬ËÙ¶È = BPM/60 ¡Á 40 Ö¡/Ãë¡£
- ÏßĞÔ/Ğı×ª²¿¼ş£º`backdrop.rs` »á°Ñ·ÇÖá¶ÔÆë²¿¼şÔ¤äÖÈ¾³ÉĞı×ªÍ¼£»±¾ÊµÏÖÄ¿Ç°Ìø¹ıÔ¼ 10% µÄĞı×ª²¿¼ş£¨ÆäÓà 90% Öá¶ÔÆëËÄ±ßĞÎÕı³£»æÖÆ£©£¬ÊôÒÑÖª²î¾à¡£
- Î´½Ó£º`clear` clip£¨Âú²Û»»×°£©¡¢`crowd`¡¢`renda`£¨Á¬´òÍ¶ÖÀÎï£©¡¢ÎèÌ¨±ä°µÕÚÕÖ¡£

### ÓÅ»¯

1. **ÎÆÀí¼õ°ë**£¨`port/tools/optimize_assets.py`£©£ºVita ÆÁÄ»ÊÇ 960¡Á544£¬Éè¼Æ¸åÊÇ 1920¡Á1080£¬ËùÓĞ¡°ÕûÕÅ»æÖÆ¡±µÄÍ¼°´ 0.5 Ô¤Ëõ·Å´æ´¢£¨LANCZOS£©£¬ÆÁÄ»ÏñËØ 1:1£¬ÏÔ´æ½µÎª 1/4£º
   - `skin/` 20.4 MB£¨Ô­ 25.8 MB µÄ PNG ¼¯£¬º¬ËùÓĞÓÃµ½µÄ×ÓÄ¿Â¼£©£»
   - `.otanim` µÄ `TEXR` ÄÚÇ¶ PNG Í¬Ñù¼õ°ë£¨`stage/` 11.2 MB£©£»²¿¼ş UV ÊÇ¹éÒ»»¯µÄ u16£¬²»ÊÜÓ°Ïì£»
   - ´øÏñËØ¼¶ Sprite rect / Êı×Ö¸ñµÄÍ¼¼¯£¨`notes_atlas`¡¢`gauge/*`¡¢`score_number`¡¢`combo/counter`¡¢`score_num`¡¢`judge_num`¡¢`fire.png` µÈ£©±£³ÖÔ­³ß´ç£¬±ÜÃâ×ø±ê´íÎ»¡£
2. **°´ÆÁÄ»ÊÍ·Å**£ºÀë¿ªÑ¡Çú½øÑİ×àÊ± `skin_evict("song_select/box/background/")` ÊÍ·Å 3 MB/ÕÅµÄÇú·ç±³¾°£»`finish_song()` µ÷ `stage_shutdown()` ÊÍ·ÅÎèÌ¨ÎÆÀíÓë 13.7 MB µÄ CLIP Êı¾İ¡£
3. **×ÖÌå** 23.5 MB ÈÔÔÚ VPK ÄÚ£»`vita2d` µÄ FTC »º´æ°´Ğè¼ÓÔØ×ÖĞÎ¡£
4. VPK£º`dist/OurTaikoPlayV.vpk` = **45,934,056 B**£¬423 ¸öÌõÄ¿£¨eboot + LiveArea + `data/skin` + `data/stage` + `data/fonts` + `data/sound`£©¡£
5. ÒÑÖªÎ´×ö£ºĞı×ª²¿¼ş£»`.otanim` Ö¡¼ä²åÖµ£¨`draw_frames` µÄË«Ö¡»ìºÏ£©£»`crowd/clear/renda`¡£ËŞÖ÷Ô¤ÀÀ CPU ¹âÕ¤»¯ĞÔÄÜ²»´ú±í Vita£»Õæ»úÖ¡ÂÊÈÔ´ı²â¡£

---

## Vita3K Ä£ÄâÆ÷²âÊÔ£¨2026-12-21 Íí£©

»·¾³£º`C:\Temp\Vita3K`£¨Vita3K v0.2.1 4710-084de54bd£¬Á¬Ğø°æ Windows x64£©£«¹Ù·½ PS Vita 3.74 ¹Ì¼ş
£¨`C:\Temp\PSP2UPDAT.PUP`£¬´Ó Sony ¸üĞÂ·şÎñÆ÷ÏÂÔØ²¢ÓÃ `--firmware` °²×°£©¡£

```powershell
# °²×°/Æô¶¯ VPK£¨»á°²×°µ½ ux0/app/OTPV00002 ²¢×Ô¶¯Æô¶¯£©
C:\Temp\Vita3K\Vita3K.exe --console D:\OurTaikoPlayV\dist\OurTaikoPlayV.vpk
```

### Ê×´ÎÆô¶¯×¢Òâ

- µÚÒ»´Î´ò¿ª»á³öÏÖ¡°»¶Ó­Ê¹ÓÃ Vita3K¡±¶Ô»°¿ò£¬±ØĞëµã¡°È·¶¨¡±£»Ö®ºó²Å½øÈëÓÎÏ·´°¿Ú¡£
- Ä¬ÈÏ¼üÅÌÓ³Éä£¨`C:\Temp\Vita3K\config.yml`£©£º`C`=¡ğ¡¢`X`=¡Á¡¢`Z`=¡õ¡¢`V`=¡÷¡¢·½Ïò¼ü=Ê®×Ö¼ü¡¢
  `RightShift`=Select¡¢`Enter`=Start¡¢`Q/E`=L/R¡¢`U/O`=L2/R2¡£
- Æô¶¯²ÎÊıĞèÒª´øÉ¨ÃèÂëµÄ `keybd_event`£¨»ò SendInput£©£»µ¥´¿ `PostMessage(WM_KEYDOWN)` ²»»á±» Vita3K ½ÓÊÕ¡£
- Windows ÏÔÊ¾Ëõ·ÅÎª 125% Ê±£¬´°¿ÚÂß¼­³ß´ç 960¡Á544£¯ÎïÀí³ß´ç 1200¡Á680£»
  ÓÃ·Ç DPI-aware µÄ½ØÍ¼»á¿´ÆğÀ´¡°±»·Å´ó 1.25 ±¶²¢²ÃÇĞ¡±£¬ÄÇ²»ÊÇÓÎÏ·äÖÈ¾ÎÊÌâ¡£

### ½á¹û£¨Êµ»úÔËĞĞ»­Ãæ£©

| »­Ãæ | ÏÖÏó |
|---|---|
| Entry | ÕæÊµ¼Àµä½Ö¾°¡¢Ä£Ê½°å¡¢1P ÅÆ£»`Ñİ×à¥²©`¥à` ÒÔÔ­°æ Edo ×ÖÌåÏÔÊ¾ |
| Song Select | Çú·ç±³¾°¡¢ÇúÄ¿°å¡¢ÄÑ¶È/µÈ¼¶Êı×Ö¡¢»Ê¹Ú£¬È«²¿À´×ÔÆ¤·ô |
| Play | ÕæÊµ `.otanim` Í·´ø¡¢½Ö¾°¡¢ÎèÕß£»Òô·û/»ê²Û/¹Ä/ÅĞ¶¨×ÖÕı³££»AUTO ÄÜ´ÓÍ·ÅÜµ½Î² |
| Result | ÕæÊµÃæ°å¡¢»Ê¹Ú¡¢ÆøÅİ¡¢·ÖÊı£»`1004610` µÈÊı×ÖÕı³£ÏÔÊ¾ |

- ´°¿Ú±êÌâ FPS£ºEntry/Select/Play/Result ¾ùÎª **60¨C61 FPS£¨17 ms£©**£¬·Ö±æÂÊ 960¡Á544£¬Vulkan£¬Bilinear¡£
- Ó¦ÓÃÄÚ `OTPV_PERF` ÈÕÖ¾£¨Ã¿ 2 Ãë£¬`sceClibPrintf`£¬Í¬Ê±ÄÜÔÚ Vita3K log / Õæ»ú VitaShell log ¿´µ½£©£º
  - Entry£º`fps10=599..600`
  - ½øÈë Play µÄË²¼ä£º`fps10=507`£¨¼ÓÔØ header/scene/dancers µÄ 2 Ãë´°¿Ú£©
  - Play£º`fps10=599..603`£¬`free_user=118489088`£¨¡Ö113 MiB£¬Vita3K ±¨¸æ£©
- **µ¥ºËÏŞÖÆ²âÊÔ**£º`ProcessorAffinity=1` + ÓÅÏÈ¼¶ BelowNormal ÏÂÈÔÎª 60 FPS£¬
  ½ø³Ì 10 Ãë½öÏûºÄ 0.80 Ãë CPU Ê±¼ä£¨¡Ö 0.08 ºË£©¡£ËµÃ÷ÕâÌ¨ÉÏ 8940HX µÄ JIT ÓàÁ¿¼«´ó£¬
  µ¥ºËÏŞÖÆ¶ÔÄ£Äâ PSV ĞÔÄÜÃ»ÓĞÊµ¼ÊÑ¹Á¦¡£

### ½áÂÛ£ºÄ£ÄâÆ÷ÄÜ²âÊ²Ã´¡¢²»ÄÜ²âÊ²Ã´

- ÄÜ²â£º**Âß¼­ÓëËØ²ÄÕıÈ·ĞÔ**£¨Æô¶¯¡¢×ÖÌå¡¢ÖĞÎÄ/ÈÕÎÄ/Ó¢ÎÄ¡¢.otanim ½âÎö¡¢×ÊÔ´È±Ê§¡¢±ÀÀ££©¡¢
  ÒÔ¼°»æÖÆ/»ìºÏË³ĞòÊÇ·ñÕıÈ·¡£
- ²»ÄÜ´ú±í PSV ĞÔÄÜ£ºVita3K ÔÚ PC ÉÏ°Ñ ARM ´úÂë JIT ³É x86-64 Ö´ĞĞ£¬GPU ÓÃ Vulkan ÅÜÔÚ
  Ryzen 8940HX µÄºËÏÔÉÏ£»Ã»ÓĞÄ£Äâ Cortex-A9@444MHz + SGX543MP4+ µÄÊ±Ğò¡¢´ø¿íÓë¹¦ºÄ¡£
  ¡°ÏŞÖÆ 1 ¸öºË¡±Ò²¼¸ºõ²»Ó°ÏìÖ¡ÂÊ£¨¼ûÉÏ£©¡£
- ¸ü½Ó½üÕæ»úÑ¹Á¦µÄ×ö·¨£¨Ö»ÄÜ×öÑ¹Á¦´úÀí£¬²»ÊÇµÈ¼Û£©£º
  ÓÃ Job Object µÄ CPU Rate Control °Ñ½ø³ÌÑ¹µ½ 1¨C3% ×Ü CPU£¬»ò°Ñ·Ö±æÂÊ±¶ÂÊµ÷µ½ 2¡Á£»
  µ«ÈÔ²»ÄÜµÈ¼ÛÎª PSTV/Vita µÄÊµ²â¡£
- ÕæÕıµÄĞÔÄÜÑéÊÕ£º°Ñ VPK ·Åµ½ Vita 1000 ÉÏÅÜ£¬¿´ÈÕÖ¾ÖĞµÄ `OTPV_PERF` ĞĞÓë `free_user`£»
  Ò²¿ÉÒÔ°Ñ²âÊÔÓÃµÄ `.tja` ·Åµ½ `ux0:data/ourtaiko/songs/`£¬ÓÃÍêÕû¸èÇúÑ¹Á¦²âÊÔ¡£

---

## µÚÈıÂÖ£º°´ OurTaikoPlay ³¡¾°¼¸ºÎÖØĞ´Ñ¡Çú£¨¶ÔÕÕ²Î¿¼¹¤³Ì£©

²Î¿¼£º
- `\\192.168.1.36\Share\OurTaikoV\OurTaikoPlayV`£ºËü´Ó OurTaikoPlay µÄ
  `CourseSelect.Enso.unity` / `Generated/SongBoard.prefab` ÀïÌáÈ¡ÁË¼¸ºÎ£¬²¢´ò°üÁËÑ¡ÇúÓÃµÄ atlas
  £¨`assets/select_nijiiro/`£¬43 ÕÅ PNG£¬1.99 MB£©¡£±¾ÏîÄ¿ÒÑ°ÑËü¿½½ø `port/app/assets/select_nijiiro/`
  ²¢´ò½ø `data/skin/select_nijiiro/`¡£
- `\\192.168.1.36\Share\tjapvita`£º**OpenTaiko Æ¤·ô**²¥·ÅÆ÷£¬²¼¾ÖÊÇ genre¡úsong¡údifficulty ÈıÒ³¡¢
  ÈüµÀ 499/288/1420/195£»Óë OurTaikoPlay£¨Two-phase select¡¢lane 498/276/1422/264£©²»ÊÇÍ¬Ò»Ì×¡£
  °´¡°»­ÃæºÍÔ­°æ PC ÏàÍ¬¡¢ÓÃÔ­°æËØ²Ä¡±µÄÒªÇó£¬Ã»ÓĞÕÕ°áËüµÄ OpenTaiko ²¼¾Ö£»Ö»ÎüÊÕËüµÄÓÅ»¯Ë¼Â·¡£
- Ë³±ãºË¶Ô£ºtjapvita ÔÚÕæ»ú½ØÍ¼µÄ FPS Îª 13.8£¨`work/shots/dd.png`£©£¬ÆäÔ¤ÀÀÒ²ÊÇ OpenTaiko Æ¤·ô¡£

### ÒÑÊµÏÖµÄÑ¡Çú²¼¾Ö£¨`render_select_list` / `render_select_course`£©

- µÚÒ»½×¶Î£¨¸èÇúÂÖÅÌ£©£ºÖĞĞÄ (960,540)£¬ĞĞ¾à 135£¬Ñ¡ÖĞÕ¹¿ª +120£¨Ñ¡ÖĞ°å 960¡Á284£¬ÆäÓà 164£©£¬
  ÁÚ¾ÓÈÃÎ» ¡À60£»°å×ÓÓÃ `bars.png`£¨13 ¸öÁ÷ÅÉ ¡Á 480¡Á176 ¸ñ×Ó£©£¬Ñ¡ÖĞĞĞ¼Ó `glow.png`
  £¨UV 8,5,1008¡Á390£©ºÍËÄ¿éÄÑ¶ÈÅÆ£º184¡Á96 @ x ¡À273/¡À91£¬y +75£¬ĞÇ¼¶ `plate_star.png`¡¢
  µÈ¼¶ `levels.png`£¨0..53£¬10¡Á6 ¸ñ£©¡¢`EASY/NORMAL/HARD/ONI` ÎÄ×Ö£»
  ¸èÇú»Ê¹Ú `crowns.png`£¨72¡Á72£¬cell 0 clear / 1 FC / 2 DFC£¬È¡¸÷ÄÑ¶È×î¸ß³É¼¨£©£»
  ×ó²à `tally.png` Í³¼Æ°å (26,317) 318¡Á186¡¢`score_panel.png` ¾Å¹¬¸ñ (24,585) 310¡Á300¡¢
  `score_bar.png` ¾Å¹¬¸ñ (100,603) 216¡Á34¡¢`lane_diff.png` »ÕÕÂ (34,597) 64¡Á48¡¢`score.png` ·ÖÊı¡£
- µÚ¶ş½×¶Î£¨ÄÑ¶ÈÑ¡Ôñ£©£º±êÌâ y=178 / ¸±±êÌâ y=242£»ËÄ¸ö¿Î³Ì¿¨ 200¡Á360 @ x 745/960/1175/1390£¬y 583£»
  ¹â±ê `cursor.png` 248¡Á408£»`back.png` (376,398,1282)¡¢`option.png` (508,398,1282)¡¢
  `mod_auto.png` (596,486,402)¡¢`balloon.png` 1P (683,308,1242)£»
  ¿¨ÄÚ `level_bar.png` (659+dx,687) 172¡Á24¡¢`dot.png` ¡Á level£¨×î¶à 10£©¡¢
  `diff_star.png` 56¡Á40¡¢`diff_crown.png` 40¡Á40¡¢¿Î³ÌÃû y=632¡£
- ²Ù×÷Á÷Ò²¸Ä³ÉÔ­°æÁ½½×¶Î£ºÂÖÅÌ ¡ğ ½øÈë¿Î³Ì¿¨£¬¡Á ·µ»ØÂÖÅÌ£¬¿Î³Ì¿¨ÉÏ ¡ğ ¿ªÊ¼¡¢¡Á ·µ»Ø£»
  ÂÖÅÌÉÏ×óÓÒ/ÉÏÏÂÇĞ¸è¡¢Select ÇĞ AUTO¡£
- 19:xx µÄ±àÂëÊÂ¹ÊÒÑĞŞ¸´£ºPowerShell 5.1 µÄ `Get-Content -Raw`£¨ÎŞ BOM µÄ UTF-8 ±»µ± ANSI£©
  °ÑÈÕÎÄ×Ö·û´®Åª»µ£»ÒÑ»Ö¸´ `Á¼/¿É/²»¿É/¥³¥ó¥Ü/»ê/¥¯¥ê¥¢`¡¢`Ñİ×à¥²©`¥à/¥ª©`¥ÈÑİ×à` ²¢È¥µô BOM¡£
  ÒÔºó±à¼­º¬ÈÕÎÄµÄ C ÎÄ¼şÒ»ÂÉÓÃ Python ÒÔ UTF-8 ¶ÁĞ´¡£

### ĞÂÔöÓÅ»¯£¨Ïà¶Ô tjapvita µÄ×ö·¨£©

- `skin.c` µÄÌùÍ¼»º´æÔö¼ÓÁË **LRU + 64 MiB Ô¤Ëã**£ºÃ¿´Î `skin_get` ´òÊ±¼ä´Á£¬³¬Ô¤Ëã/³¬ 512 ÏîÊ±
  ÊÍ·Å×î¾ÃÎ´ÓÃµÄÎÆÀí£¨Á¬Í¬ `skin_evict(prefix)`£©£»±ÜÃâ·ÃÎÊ¹ıµÄËùÓĞÇú·ç±³¾°³£×¤ÏÔ´æ¡£
- Ñ¡ÇúÓÃµÄËùÓĞÍ¼¶¼ÊÇ²Î¿¼¹¤³ÌÒÑ¾­°´ÆÁÄ»³ß¶È´ò°üºÃµÄ£¨`levels.png` 480¡Á288¡¢`bars.png` 480¡Á2288¡¢
  `tally.png` 960¡Á430 µÈ£©£¬Ã»ÓĞÔÙÈûÕûÕÅ 1920/2880 Ô­Í¼¡£
- ÆäÓàÈÔ±£³Ö£ºÕûÕÅÎÆÀí°ë·Ö±æÂÊ¡¢`.otanim` Ö»±£ÁôĞèÒªµÄ clip¡¢½øÈë Play ÊÍ·ÅÑ¡Çú±³¾°¡¢
  Result ÊÍ·ÅÎèÌ¨¡¢`OTPV_PERF` Ã¿ 2 ÃëÒ»ÌõÈÕÖ¾¡£

Ô¤ÀÀÓëÕæ»ú½ØÍ¼£º`docs/screens/{select,select_diff}.png`¡¢`docs/screens/vita3k_{select,course}.png`¡£
Vita3K ÀïĞÂÑ¡Çú½çÃæÍ¬Ñù 60¨C61 FPS£¨17 ms£©¡£

---

## µÚËÄÂÖ£ºÑ¡Çú/ÄÑ¶È°´ tjapvita£¨OpenTaiko N-SKIN£©²¼¾Ö£»Ñİ×à¼ÌĞø OurTaikoPlay

ÓÃ»§Ö¸¶¨µÄ×îÖÕ·Ö¹¤£º
- **¸èÇúÑ¡Ôñ + ÄÑ¶ÈÑ¡Ôñ**£ºÍêÈ«ÕÕ `\\192.168.1.36\Share\tjapvita` µÄ OpenTaiko N-SKIN ²¼¾Ö£»
- **Ñİ×à»­Ãæ**£º¼ÌĞø°´ OurTaikoPlay Ô­°æ£¨lane 498/276/1422/264¡¢judge 618/386¡¢gauge 738¡¢Òô·û 192¡¢`.otanim` ÎèÌ¨£©¡£

### ½ÓÈëµÄËØ²ÄÓë×ø±ê

- `port/app/assets/tj_select/`£º´Ó tjapvita µÄ `assets/nskin/select/` ¸´ÖÆ 86 ÕÅ´ò°ü PNG£¨1.99 MB£©+ `SongSelectConfig.ini`¡£
  ´ò°ü½ø VPK µÄ `data/skin/tj_select/`¡£
- ËùÓĞ×ø±êÖ±½ÓÈ¡×Ô `SongSelectConfig.ini`£¨1920¡Á1080 Éè¼Æ¿Õ¼ä£©£º
  - ÂÖÅÌ 9 Ìõ `Bar_X=321,358,395,436,486,537,579,616,654`¡¢
    `Bar_Y=-190,-54,82,217,471,727,861,997,1134`£»Ñ¡ÖĞÌõ `Bar_Select=464,353`£¬
    ¸ß¶ÈÔö¼Ó `2*Bar_Center_Move=186`£»bar Í¼ `bar_genre_N.png` 474¡Á69£¨=Éè¼Æ 948¡Á138£¬9-slice À­Éì£©¡£
  - Ñ¡ÖĞ¿ò `bar_select.png`£¨496¡Á376£¬ÉÏ/ÏÂÁ½Ö¡£©»­ÔÚ (464,353)£¬³ß´ç 992¡Á376¡£
  - ±êÌâÆ«ÒÆ `(474,93)`¡¢¸±±êÌâ `(474,135)`¡¢ÎÄ¼ş¼Ğ½ÇÉ« `box_chara_N.png` È«ÆÁÍ¼¡£
  - ÇúÄ¿ÁĞ±í£º`Frame_Score_X=600,783,966,1149`£¨±êÇ©Êµ¼ÊÂäµã y=342+233=575£©¡¢
    `Level_Number_X=729,912,1095,1278`£¨y=600£©¡¢×ó²à `table_0.png` (23,314)¡¢
    `high_score.png` ÖĞĞÄ (186,624)¡¢BPM ÓÒ¶ÔÆë (1860,30)¡£
  - ÄÑ¶ÈÒ³£º`diff_back_N.png` ÖĞĞÄ (960,435)¡¢±êÌâ (960,210)/¸±±êÌâ (960,270)¡¢
    `diff_bar.png` Æß¸öÇĞÆ¬£¨back/option/EASY..EDIT£©»­ÔÚ `X=383,512,640,855,1070,1285,1285`¡¢Y=405£»
    Ñ¡ÖĞ¸ßÁÁ/¹â±êÀ´×Ô `diff_select_bar.png` µÄ (0,171,389,413)/(0,0,389,171)£¬
    X=245,378,550,765,980,1195,1195£¬Y=363/265£»
    `diff_crown.png` (670..,426)¡¢`diff_star.png` (670..,689, ¼ä¾à15)¡¢
    `diff_number.png` (746..,653)¡£
- Á÷³Ì¸ÄÎª tjapvita µÄÈıÒ³£º**Á÷ÅÉÒ³ ¡ú ¸èµ¥Ò³ ¡ú ÄÑ¶ÈÒ³**£º
  - Á÷ÅÉÒ³£º9 ÌõÁ÷ÅÉÌõ£¨°´Çú¿â `GENRE` ×Ö¶ÎÈ¥ÖØ¡¢»·ĞÎ£©¡¢Ñ¡ÖĞÌõ·Å´ó²¢ÏÔÊ¾ `box_chara`£»
  - ¸èµ¥Ò³£ºµ±Ç°Á÷ÅÉÄÚ¸èÇú»·ĞÎÁĞ±í£¬Ñ¡ÖĞÌõÏÔÊ¾ 4 ¸öÄÑ¶È±êÇ©+µÈ¼¶¡¢»Ê¹Ú/ÆÀ¼¶£»×ó²àÍ³¼Æ°åÓë×î¼Ñ·ÖÊı£»
  - ÄÑ¶ÈÒ³£º5 ¸öÄÑ¶ÈÇĞÆ¬£¨EASY..EDIT£»EDIT Óë ONI Í¬²Û£¬Ñ¡ÖĞ EDIT Ê±²ÅÌæ»»£©¡¢1P ÆøÅİ¡¢µÈ¼¶Êı×Ö/ĞÇ¼¶/»Ê¹Ú¡£
  - °´¼ü£º¡ğ ½øÈëÏÂÒ»²ã / ¿ªÊ¼£¬¡Á ·µ»ØÉÏÒ»²ã£¬Select ÇĞ»» AUTO£¬ÉÏÏÂ/×óÓÒÒÆ¶¯¡£
- Ñİ×àäÖÈ¾´úÂëÎ´¶¯£¨`render_play` ÈÔÊÇ OurTaikoPlay ¼¸ºÎÓë `.otanim` ÎèÌ¨£©£»Ö»ÊÇ½øÈëÁË tjapvita µÄÑ¡ÇúÁ÷³Ì¡£

### ÓÅ»¯£¨ÑÓĞø²¢¼ÓÇ¿£©

- Ñ¡ÇúĞÂËØ²ÄÈ«²¿ÊÇ tjapvita ´ò°üºÃµÄ°ë·Ö±æÂÊÍ¼£¨`bar_genre_*` 474¡Á69¡¢
  `genre_bg_*` 960¡Á540¡¢`diff_back_*` 643¡Á396¡­£©£¬Ö±½Ó 1:1 ÆÁÄ»ÏñËØ£¬²»×öÔËĞĞÊ±´óÍ¼Ëõ·Å¡£
- ÎÆÀí»º´æÈÔÊÇ LRU + 64 MiB£»Ñ¡ÇúÓëÑİ×àÁ½Ì×ËØ²Ä°´Ğè¼ÓÔØ£¬ÇĞÆÁ»áÊÍ·Å²»ÔÙÓÃµÄ¡£
- ÕûÕÅ VPK 50.6 MB£¨ĞÂÔö tj_select 2.66 MB£©£»Vita3K ÖĞÈı¸öÑ¡ÇúÒ³¾ù 60¨C61 FPS£¨17 ms£©¡£
- ×¢Òâ£º±¾ÂÖ±à¼­ `game.c` Ê±ÔøÎó°ÑäÖÈ¾´úÂë²åÈë `game_update`£¨ÒÑĞŞ¸´£©£¬²¢ĞŞ¸´ÁË
  PowerShell ¶Ô UTF-8 ÈÕÎÄ×Ö·û´®µÄÆÆ»µ£»ÏÖÔÚ `game.c` ÎªÎŞ BOM UTF-8£¬ÈÕÎÄ±êÇ©
  `Á¼/¿É/²»¿É/¥³¥ó¥Ü/»ê/¥¯¥ê¥¢/Ñİ×à¥²©`¥à/¥ª©`¥ÈÑİ×à` Õı³£¡£

### ÈÔÓë tjapvita ÓĞ²î¾à£¨ÊÜÏŞÓÚÊı¾İ/Î´½ÓÄÚÈİ£©

- ÎÒÃÇ°´ `GENRE` ×Ö·û´®·Ö×é£¬ÄÚÖÃ 5 Ê×·Ö±ğÊÇ 5 ¸öÁ÷ÅÉÇÒÃ¿Á÷ÅÉ 1 Ê×£¬ËùÒÔ¸èµ¥Ò³Ã¿Ò»ĞĞ¶¼»áÏÔÊ¾Í¬Ò»Ê×£»
  »»ÓÃÕæÊµ TJA Çú¿â£¨Í¬Á÷ÅÉ¶àÊ×£©ºóÁĞ±í¾ÍÊÇ tjapvita ÄÇÑùµÄ¶àĞĞ¡£
- Î´½Ó£ºjacket£¨`SongSelect_Preimage`£©¡¢Ñ¡ÏîÃæ°å¡¢maker¡¢ËÑË÷¡¢`table` ÉÏµÄ 11 ¸öÍ³¼ÆÊı×Ö¡¢
  Ñ¡Çú¹ö¶¯/Õ¹¿ª/ÉÁ¹â¶¯»­¡¢±³¾°Æ¯ÒÆÓë½»²æµ­Èëµ­³ö¡£
- ×ÖÌå£ºÑ¡ÇúÓÃµÄÊÇÎÒÃÇÒÑÓĞµÄ OurTaikoPlay ×ÖÌå£¨HanRounded + Edo£©£¬²»ÊÇ OpenTaiko ×Ô´ø×ÖÌå£»
  ±êÌâ/Êı×ÖµÄ×ÖĞÎ¿í¶ÈÓë tjapvita ½ØÍ¼»áÓĞÏ¸Î¢²î±ğ¡£
- Ô¤ÖÃ²âÊÔÇú¿âÃ»ÓĞ `#BOXCHARA/#BOXCOLOR/#FORECOLOR` µÈ OpenTaiko ÔªÊı¾İ£¬
  bar ÑÕÉ«/½ÇÉ«/×ÖÌåÑÕÉ«°´Á÷ÅÉÉ«Ë÷Òı½üËÆ¡£

---

## µÚÎåÂÖ£º½ÓÈë tjapvita Çú¿â£¨`\\192.168.1.36\Share\tjapvita\songs`£¬168 ¸ö TJA / 1.3 GB£©

- ¿â½á¹¹£º`songs/{Charts,THOV1,THOV2}/<ÇúÄ¿>/<ÇúÄ¿>.tja` + Í¬Ãû `.ogg` + ²¿·Ö `.zip`¡£
  TJA Ã»ÓĞ `GENRE:` Í·Ê±£¬ÓÃ×îÉÏ²ãÎÄ¼ş¼ĞÃû×÷ÎªÁ÷ÅÉ£¨`Charts` / `THOV1` / `THOV2`£©£¬
  ´ø `GENRE:` µÄ£¨Èç `¥Ê¥à¥³¥ª¥ê¥¸¥Ê¥ë`¡¢`Pop`£©ÈÔÒÔ TJA Í·Îª×¼¡£
- `songlib.cpp`£º
  - `fill_entry_from_text(..., const char* default_genre)`£¬È±Ê¡Á÷ÅÉÓÉÉ¨Ãè²ã´«Èë£»
  - ĞÂÔöÖ÷»ú¶ËÉ¨Ãè£¨`std::filesystem`£¬depth¡Ü2£©£¬Vita ¶Ëµİ¹éÉ¨Ãè±£³Ö `sceIo*`£»
  - `OTPV_MAX_SONGS` ´Ó 64 Ìáµ½ 200£»É¨ÃèË³Ğò£ºÇú¿â¸èÇú ¡ú ÄÚÖÃ 5 Ê×£»×î¶à 200¡£
- Êµ²â£ºVita3K Àï `Charts (25 Ê×)`¡¢`THOV1 (40 Ê×)` µÈÁ÷ÅÉ³öÏÖ£¬¸èµ¥¿É¿´µ½
  AFTER PANDORA / Azure Fragments / CAST?R / CENSORED!! / Chase the world ¡­£»
  ÇúÄ¿ÁĞ±íÒ³´Ó¡°Ã¿ĞĞÍ¬Ò»Ê×¡±±äÎªÕæÕıµÄ¶àÇúÂÖÅÌ¡£
- Ä£ÄâÆ÷Çú¿âÂ·¾¶£¨ÒÑ¸´ÖÆ 1.3 GB£©£º
  `C:\Users\m1610\AppData\Roaming\Vita3K\Vita3K\ux0\data\ourtaiko\songs`£»
  Õæ»ú¶ÔÓ¦ `ux0:data/ourtaiko/songs`¡£VPK ±¾Éí²»´ò°üÇú¿â£¨Ì«´ó£©¡£
- ³¬³¤ÇúÃû£ºĞÂÔö `sel_text_fit()`£¬³¬¹ı `Title_MaxSize=825`£¨¸±±êÌâ 765£©Ê±°´±ÈÀıËõĞ¡×ÖºÅ£¬
  ±ÜÃâÏñ tjapvita ÄÇÑù±ØĞëÓÃ×ÖĞÎÍ¼¼¯×öË®Æ½¼·Ñ¹¡£
- Î´×ö£ºdepth=3 µÄ×ÓÄ¿Â¼£¨Èç `Charts/Azure Fragments/Ô´¨¥«¥Ã¥×¥Ì©`¥É¥ë½ûÖ¹Áî/`£©ÈÔ±»Ìø¹ı£»
  ÒôÆµ/ÊÓÆµ¼ÓÔØ¡¢Çú»æ jacket¡¢Æ×Ãæ»º´æÎ´½Ó£»TJA ½âÎöÊ§°Ü»òÈ±ÉÙÆ×ÃæµÄÇúÄ¿»áÖ±½Ó²»ÏÔÊ¾¡£
- ËŞÖ÷»úÔ¤ÀÀÃüÁî×·¼ÓÇú¿â²ÎÊı£º
  `preview.exe <out> <skin> <fonts> <stage> \\192.168.1.36\Share\tjapvita\songs`

---

## µÚÁùÂÖ£ºÑİ×à / ½áËã / Èë¿Ú°´ OurTaikoPlay ³¡¾°ÖØĞÂ¶ÔÆë

ÒÀ¾İ£ºOuRustTaiko `src/player.rs` + `effects.rs`¡¢OurTaikoPlay `ResultBoard.cs`¡¢ÒÔ¼°´Ó
`Result.Enso.unity` / `Entry.unity` ÓÃ `tools/unity_scene.py` ³é³ö²¢ºË¶ÔµÄ RectTransform¡£

### Ñİ×à£¨`render_play`£©

- É¾³ıÔ­°æÃ»ÓĞµÄµ×²¿²Ù×÷ÌáÊ¾Ìõ£¨`[L/R/TRI] KA ...`£©¡£
- Ö¡»÷·´À¡£¨HitFace / HitRing£©£ºÃüÖĞ GOOD/OK Ê±ÔÚÅĞ¶¨µã»­ `hit_effect_*.png`
  £¨´óĞ¡°´ note ÀàĞÍÈ¡ `_big`£©Óë `outer_*.png` ËÄÖ¡À©É¢»·£¬µ­³öÇúÏßÕÕ `player.rs` µÄÊµÏÖ¡£
- GOGO ¿ª³¡£ºÔÚ GOGO ¿ªÊ¼ºó 30 Ö¡£¨0.5 s£©»­ 6 ´¦ `gogo_time/explosion/explosion_0..29.png`
  £¨392¡Á762 @ 150/472/795/1117/1440/1762, y 714/717£©£¬GOGO »ğÑæÓë lane_effect ±£³Ö¡£
- Á¬»÷²¥±¨£º`combo_announce_bg_1p.png` + `announce_digit_1p.png`£¨104¡Á1040 ÊúÅÅÊ®¸ñ£©+
  `announce_text.png`£¬ÔÚ 50 Á¬»÷ÓëÃ¿ 100 Á¬»÷³öÏÖ 1.7667 s£¬Êı×Ö 3/4/5 Î»°´Ô­°æËõ·ÅÓë¼ä¾à¡£
- ÅĞ¶¨×Ö°´Ô­°æÎ»ÖÃ£¨judge.x?w/2, judge.y?90?h£©ÓëÀ­Éì/µ­³ö±£Áô¡£
- ÈÔ±£Áô OurTaikoPlay µÄ stage `.otanim`£¨header/scene/dancers/footer£©¡¢lane 498/276/1422/264¡¢
  judge 618/386¡¢gauge 738¡¢Òô·û 192px¡¢¹Ä/·ÖÊı/»ê²ÛµÈ¼¸ºÎ¡£

### ½áËã£¨`render_result`£©¡ª ÓÃ³¡¾°ÕæÊµ×ø±êÖØ»­

- ±³¾°£º`bg_sky_clear/background_1p` 960¡Á1080 ÌùÍ¼ÔÚ x=0 Óë x=960 ¸÷»­Ò»´Î£¨Sky0/Sky1£©£»
  Fuji (583,280) 1336¡Á800£»Header (0,0) 1920¡Á176£»Í¨¹ØÊ± footer_1p (76,176) 1796¡Á896¡£
- Board (`result/score/overlay/0.png`) ¸ÄÎª (40,180) 903¡Á847£»Don µ××ù
  `result/bottom/chara_0/0.png` (59,606) 845¡Á355£»ÄÑ¶ÈÅÆ `result/score/difficulty.png` µ¥Ôª
  320¡Á96 ÔÚ (7,156)¡£
- ·ÖÊı£º8 Î» 64¡Á82¡¢y=322¡¢¸öÎ»ÔÚ x=392¡¢²½½ø 46£»ÏÈ»­ `score_num` Ç° 10 ¸ñ£¨Ãè±ß£©ÔÙ»­
  +10 ¸ñ£¨Ìî³ä£©£¬Á½Î»µş¼Ó ¡ª¡ª Õâ²ÅÊÇÔ­°æµÄË«²ãÊı×Ö£¨Ö®Ç°Ö»»­ÁËÃè±ß²ã£¬¶ÁÆğÀ´·¢ºÚ/´íÎ»£©¡£
- ÅĞ¶¨ĞĞ£º`max_combo_ja.png` Àï Good/Ok/Bad/Roll/MaxCombo ±êÇ©µÄÕæÊµ sprite rect£¬ÊıÖµÓÃ
  `judge_num.png` 36¡Á48 ¸ñ£¬¸öÎ» x=842¡¢²½½ø 31£¬ÎåĞĞ y=290/352/414/476/538¡£
- »Ê¹Ú£º(308,425) 168¡Á168£»`shine_*.png` (232,349) 320¡Á320 È¡Ò»Ö¡£»ÆøÅİ (410,626) 520¡Á340£¬
  message Í¼°´ miss/success/perfect Ñ¡ 0/2/3£¬ÎÄ×Ö¾ÓÖĞÔÚÆøÅİÄÚ£¨`sel_text_fit` ÏŞ¿í 380£©¡£
- Best score£º`high_score.png` (64,266) 448¡Á64£¬Êı×Ö 16¡Á20¡¢¸öÎ» x=449¡¢²½½ø 14¡£
- È¥µôÁËÔ­°æÃ»ÓĞµÄ "O RETRY / X SONG SELECT" °´Å¥Ìõ¡£

### Èë¿Ú£¨`render_entry`£©

- Ä£Ê½°å´Ó (380,500) ¸Ä»Ø³¡¾°µÄ (380,305)£¬1160¡Á460£»±êÌâ·Åµ½ y¡Ö378¡¢×ÖºÅ 80¡£
- É¾³ıÔ­°æ Entry ³¡¾°ÖĞÃ»ÓĞµÄ×óÉÏ 1P credit Ò©ÍèºÍµ×²¿ "PRESS O/X TO START" Ìõ£»
  Ä£Ê½ÎÄ×ÖÍ³Ò»ÓÃÈÕÎÄ¡¸Ñİ×à¥²©`¥à / ¥ª©`¥ÈÑİ×à¡¹£¨Ö÷»úÔ¤ÀÀµÄ TTF Ò²Ö§³Ö£©¡£
- ÈÔÎ´½Ó£ºEntry µÄ Glow/Twinkle ¶¯»­¡¢Pill/Flash¡¢Ä£Ê½°å¿ªºÏÓë±êÌâ¿ªºÏ¶¯»­¡£

### ËØ²Ä

- `optimize_assets.py` Ôö¼Ó£º`game/balloon`¡¢`game/rank_result_anim`¡¢`result/bottom`¡¢
  `result/gauge`£»ÒÔ¼°°ë·Ö±æÂÊÇ°×º `game/gogo_time/explosion/`¡¢`game/rank_result_anim/`¡¢
  `result/bottom/`¡¢`result/background/bg_cloud`¡£staged 60.2 MB¡£
- ĞÂ VPK£º50,630,132 B£¨`dist/OurTaikoPlayV.vpk`£©¡£ËŞÖ÷Ô¤ÀÀÒÑÖØÉú³É `docs/screens/*.png`¡£
- ÉĞÎ´ÔÚ Vita3K ÖØÅÜ±¾ÂÖµÄÈ«²¿Á÷³Ì£¨ËŞÖ÷Ô¤ÀÀÓë±àÒëÒÑÑéÖ¤£©£»Õæ»ú/Ä£ÄâÆ÷¸´²âÁô´ıÏÂÒ»ÂÖ¡£
