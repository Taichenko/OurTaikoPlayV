cmake_minimum_required(VERSION 3.16)

# OurTaikoPlay V 鈥?OurTaikoPlay's screens on the PS Vita 1000, built from the game's own assets:
#  - OTPlayNijiiroSkin (DefaultSkin submodule) pictures and sounds
#  - Resources/Stage .otanim animations (rendered by src/otanim.c)
#  - Fonts: ResourceHanRoundedCN-Heavy (UI) and 澶ф睙鎴峰嫎浜祦 (titles, converted OTF鈫扵TF)
#
# macOS: port/scripts/build.sh runs everything below. By hand, from the repo root
# (textures are also downsized 1:1 with the Vita's 0.5 scale):
#   python port/tools/make_fonts.py --out build/fonts
#   python port/tools/optimize_assets.py --skin <skin/Graphics> \
#        --stage <OurTaikoPlay/Assets/OurTaiko/Resources/Stage> --fonts build/fonts --out build/assets
#   python port/tools/curtain_bake.py --skin <skin/Graphics> --out build/assets
#   python port/tools/don_bake.py
#   python port/tools/select_bake.py --skin <skin/Graphics> --out build/assets
#   python port/tools/hint_icons.py --out build/assets
#   python port/tools/title_bake.py --font build/assets/fonts/ui.ttf --out build/assets
#   python port/tools/nameplate_fetch.py --out build/assets/plate   (needs a network; may be left out)
#   cmake -S port/app -B build/vita -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-fno-inline-functions
#   cmake --build build/vita
#
# Staged assets kept elsewhere: pass -DOTPV_SKIN_DIR / -DOTPV_STAGE_DIR / -DOTPV_FONT_DIR / -DOTPV_SOUND_DIR.

if(NOT DEFINED ENV{VITASDK})
  message(FATAL_ERROR "Set the VITASDK environment variable to the VitaSDK folder")
endif()
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "VitaSDK toolchain file")
endif()

project(OurTaikoPlayV C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_TITLEID  "OTPV00002")
set(VITA_APPNAME  "OurTaikoPlayV")
set(VITA_VERSION  "00.53")

get_filename_component(OTPV_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(OTPV_SKIN_DIR  "${OTPV_ROOT}/build/assets/skin"  CACHE PATH "Staged OTPlayNijiiroSkin Graphics folder")
set(OTPV_STAGE_DIR "${OTPV_ROOT}/build/assets/stage" CACHE PATH "Staged .otanim folder (header/scene/footer/dancers)")
set(OTPV_FONT_DIR  "${OTPV_ROOT}/build/assets/fonts" CACHE PATH "ui.ttf and title.ttf")
set(OTPV_PLATE_DIR "${OTPV_ROOT}/build/assets/plate" CACHE PATH "What nameplate_fetch.py wrote")
set(OTPV_SOUND_DIR "${OTPV_ROOT}/ref/OurTaikoPlay/Assets/OurTaiko/DefaultSkin/Sounds" CACHE PATH "OTPlayNijiiroSkin Sounds folder")
set(OTPV_GAME_SOUND_DIR "${OTPV_SOUND_DIR}/../../Sounds" CACHE PATH "OurTaikoPlay's own Sounds folder")

if(NOT EXISTS "${OTPV_SKIN_DIR}/game/lane/drum.png")
  message(FATAL_ERROR "Staged skin not found at OTPV_SKIN_DIR=${OTPV_SKIN_DIR}")
endif()
if(NOT EXISTS "${OTPV_SKIN_DIR}/hints/buttons.png")
  message(FATAL_ERROR "hints/buttons.png not found in OTPV_SKIN_DIR=${OTPV_SKIN_DIR} (run hint_icons.py)")
endif()
if(NOT EXISTS "${OTPV_SKIN_DIR}/pad/pad.png")
  message(FATAL_ERROR "pad/pad.png not found in OTPV_SKIN_DIR=${OTPV_SKIN_DIR} (run optimize_assets.py)")
endif()
if(NOT EXISTS "${OTPV_SKIN_DIR}/title/poster.png" OR NOT EXISTS "${OTPV_SKIN_DIR}/title/people.png")
  message(FATAL_ERROR "title/poster.png or title/people.png not found in OTPV_SKIN_DIR=${OTPV_SKIN_DIR} (run title_bake.py)")
endif()
if(NOT EXISTS "${OTPV_STAGE_DIR}/header/common_0.otanim")
  message(FATAL_ERROR "Staged .otanim not found at OTPV_STAGE_DIR=${OTPV_STAGE_DIR} (run optimize_assets.py)")
endif()
if(NOT EXISTS "${OTPV_FONT_DIR}/ui.ttf" OR NOT EXISTS "${OTPV_FONT_DIR}/title.ttf")
  message(FATAL_ERROR "ui.ttf / title.ttf not found in OTPV_FONT_DIR=${OTPV_FONT_DIR}")
endif()

add_compile_options(-O2 -ffp-contract=off -Wall -Wextra -Wno-unused-parameter -Wno-unused-function)

add_executable(${PROJECT_NAME}
  src/main_vita.c
  src/gfx_vita2d.c
  src/gfx_cover.c
  src/frames_vita.c
  src/pace.c
  src/work.c
  src/locks_vita.c
  src/song_ahead.c
  src/song_measure.c
  src/chart_offset.c
  src/mixer.c
  src/don_poses.c
  src/audio_vita.c
  src/mp3_file.c
  src/game.c
  src/kusudama.c
  src/dan_select.c
  src/dan_play.c
  src/dan_result.c
  src/song_clock.c
  src/audio_pace.c
  src/practice.c
  src/scrub.c
  src/pause_menu.c
  src/about.c
  src/modes.c
  src/hints.c
  src/title.c
  src/friends.c
  src/skin.c
  src/pack.c
  src/gpu_heap.c
  src/log_vita.c
  src/otanim.c
  src/plate.c
  src/stage.c
  src/stage_catalog.cpp
  src/stage_downloads.cpp
  src/stage_library.cpp
  src/stage_pack.c
  src/png_half.c
  src/don3d.c
  src/don_model.c
  src/don_look.c
  src/don_looks.cpp
  src/don_outfit.cpp
  src/glb.cpp
  src/branch.c
  src/wheel.c
  src/result_seq.c
  src/ui_font.c
  src/lumen.c
  src/panel.c
  src/curtain.c
  src/text.c
  src/search.c
  src/settings.c
  src/keyscheme.c
  src/lang.c
  src/stick.c
  src/settings_overlay.c
  src/pad_diagram.c
  src/prompts.c
  src/plates.c
  src/room_parts.c
  src/room_gallery.c
  src/ghost_select.c
  src/room_screen.c
  src/room_select.c
  src/room_play.c
  src/room_result.c
  src/remote_outcome.c
  src/remote_flow.c
  src/remote_play.c
  src/remote_screen.c
  src/remote_load.c
  src/remote_result.c
  src/remote_scene.c
  src/ghost_battle.c
  src/login.c
  src/qr.c
  src/keyboard_vita.c
  src/touch_panel.c
  src/touch_vita.c
  src/bench_vita.c
  src/second_demo.c
  src/bench_line.c
  src/songlib.cpp
  src/charset.cpp
  src/lyric_track.cpp
  src/lyrics.cpp
  src/dan.cpp
  src/online.cpp
  src/online_replays.cpp
  src/replay.cpp
  src/presence.cpp
  src/plate_set.cpp
  src/pictures.cpp
  src/webp.cpp
  src/json.cpp
  src/net.cpp
  src/net_crypto.cpp
  src/crypto_locks.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../src/tja/tja.cpp
)

target_include_directories(${PROJECT_NAME} PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src
  $ENV{VITASDK}/arm-vita-eabi/include/freetype2
  ${CMAKE_CURRENT_SOURCE_DIR}/../src/tja
)

# Live connections. An archive, so that the linker takes from it what somebody calls and nothing else.
file(GLOB NGHTTP2_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/third_party/nghttp2/lib/*.c)
set_source_files_properties(${NGHTTP2_SOURCES} PROPERTIES COMPILE_OPTIONS "-w;-ffunction-sections")
add_library(grpc_line STATIC src/grpc_line.c src/sock.c ${NGHTTP2_SOURCES})
target_include_directories(grpc_line PRIVATE src/third_party/nghttp2/lib/includes)
target_compile_definitions(grpc_line PRIVATE NGHTTP2_STATICLIB
  HAVE_ARPA_INET_H HAVE_NETINET_IN_H HAVE_CLOCK_GETTIME HAVE_DECL_CLOCK_MONOTONIC=1)

add_library(chart_digest STATIC src/chart_digest.cpp)  # likewise
target_include_directories(chart_digest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/tja)

# Rooms of the site's players: likewise, until a screen opens one.
add_library(multi STATIC src/multi.cpp src/multi_session.cpp src/multi_wire.c src/site_rooms.cpp src/room_run.cpp src/room_wire.c src/room_link.c)
add_library(remote STATIC src/remote.cpp src/remote_session.cpp src/remote_link.cpp src/remote_wire.c
  src/remote_clock.c src/remote_drum.c src/remote_timing.c src/remote_charts.cpp)  # likewise

string(REGEX REPLACE "^0([0-9])" "\\1" OTPV_VERSION ${VITA_VERSION})  # as people are told it
target_compile_definitions(${PROJECT_NAME} PRIVATE CURL_STATICLIB OTPV_VERSION="${OTPV_VERSION}")
# For runs nobody plays (port/scripts/run-vita3k.sh): presses, touches and pictures by a script.
option(OTPV_BENCH "Follow ux0:data/ourtaiko/bench.txt" OFF)
if(OTPV_BENCH)
  target_compile_definitions(${PROJECT_NAME} PRIVATE OTPV_BENCH)
endif()
# The rooms online (room_screen.h: OTPV_ROOMS), and Entry's way into them. To open them to everybody: ON here.
option(OTPV_ONLINE "Play together online" OFF)
if(OTPV_ONLINE)
  target_compile_definitions(${PROJECT_NAME} PRIVATE OTPV_ONLINE)
endif()
if(OTPV_BENCH OR OTPV_ONLINE)
  set(OTPV_ROOMS ON)
else()
  set(OTPV_ROOMS OFF)
endif()

# libstdc++ takes a program for single-threaded, and lets std::mutex lock nothing, unless
# pthread_cancel is linked in; it only refers to it weakly, which takes nothing out of libpthread.a.
target_link_options(${PROJECT_NAME} PRIVATE -Wl,-u,pthread_cancel -Wl,--wrap=inet_pton -Wl,--wrap=gethostbyname)
# frames_vita.c looks at what vita2d shows, and when.
target_link_options(${PROJECT_NAME} PRIVATE -Wl,--wrap=sceDisplaySetFrameBuf -Wl,--wrap=sceDisplayWaitVblankStart)
# locks_vita.c looks after who waits for whom.
target_link_options(${PROJECT_NAME} PRIVATE -Wl,--wrap=pthread_mutex_lock -Wl,--wrap=__malloc_lock -Wl,--wrap=__malloc_unlock)
target_link_options(${PROJECT_NAME} PRIVATE -Wl,--wrap=__sfp -Wl,--wrap=__sfp_lock_acquire -Wl,--wrap=__sfp_lock_release)
foreach(f lock_new read_lock write_lock unlock lock_free)  # crypto_locks.c
  target_link_options(${PROJECT_NAME} PRIVATE -Wl,--wrap=CRYPTO_THREAD_${f})
endforeach()
# Room between the code and the data for what vita-elf-create puts there, or it may find none.
target_link_options(${PROJECT_NAME} PRIVATE -Wl,--defsym=__sce_headroom=0x4000)
# gfx_vita2d.c gives vita2d's scene another surface.
target_link_options(${PROJECT_NAME} PRIVATE -Wl,--wrap=sceGxmBeginScene)

target_link_libraries(${PROJECT_NAME}
  remote
  multi
  grpc_line
  chart_digest
  curl
  ssl
  crypto
  zstd
  vita2d
  SceAudiodec_stub
  vorbisfile
  vorbis
  ogg
  freetype
  png
  jpeg
  z
  bz2
  ScePvf_stub
  SceGxm_stub
  SceDisplay_stub
  SceCtrl_stub
  SceTouch_stub
  SceAudio_stub
  SceSysmodule_stub
  SceKernelThreadMgr_stub
  ScePower_stub
  SceCommonDialog_stub
  SceAppMgr_stub
  SceNet_stub
  SceNetCtl_stub
  SceAppUtil_stub
  SceRtc_stub
  SceSysmem_stub
  SceIofilemgr_stub
  SceProcessmgr_stub
  SceKernelModulemgr_stub
  SceLibKernel_stub
  pthread
  m
)

# ---- stage the assets the game reads ------------------------------------------------------
set(STAGE_DIR "${CMAKE_CURRENT_BINARY_DIR}/stage")
file(REMOVE_RECURSE "${STAGE_DIR}/data/skin" "${STAGE_DIR}/data/stage" "${STAGE_DIR}/data/fonts" "${STAGE_DIR}/data/sound" "${STAGE_DIR}/data/plate")
file(COPY "${OTPV_SKIN_DIR}" DESTINATION "${STAGE_DIR}/data" PATTERN "tj_select" EXCLUDE PATTERN "select_nijiiro" EXCLUDE)
if(NOT OTPV_ROOMS)  # the screens of the rooms (room_screen.h, remote_screen.h) are not in this build
  file(REMOVE_RECURSE "${STAGE_DIR}/data/skin/remote")
  file(REMOVE "${STAGE_DIR}/data/skin/multi/room_bg.png" "${STAGE_DIR}/data/skin/multi/clock.png" "${STAGE_DIR}/data/skin/multi/bar.png"
    "${STAGE_DIR}/data/skin/multi/entry_board_closed.png" "${STAGE_DIR}/data/skin/multi/entry_board_open.png")
endif()
file(COPY "${OTPV_STAGE_DIR}/" DESTINATION "${STAGE_DIR}/data/stage" FILES_MATCHING PATTERN "*.otanim" PATTERN "catalog.json")
file(COPY "${OTPV_FONT_DIR}" DESTINATION "${STAGE_DIR}/data")
# A guest's nameplate, for before the console has fetched its own (nameplate_fetch.py); a build without it goes on.
set(PLATE_ARGS)
if(EXISTS "${OTPV_PLATE_DIR}/nameplate-set.json")
  file(COPY "${OTPV_PLATE_DIR}/" DESTINATION "${STAGE_DIR}/data/plate")
  set(PLATE_ARGS FILE ${STAGE_DIR}/data/plate data/plate)
else()
  message(WARNING "No nameplates at OTPV_PLATE_DIR=${OTPV_PLATE_DIR}: they show once the console has been online")
endif()
# Packed OurTaikoPlay select-screen sheets (same layout as the reference OurTaikoPlayV port).
# They live under data/skin/select_nijiiro because the select renderer resolves them through skin_get().
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/assets/select_nijiiro" DESTINATION "${STAGE_DIR}/data/skin")
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/assets/pad" DESTINATION "${STAGE_DIR}/data/skin")  # pad_diagram.py's
# The pictures go into the package as one file (src/pack.h). Needs Pillow, as the asset scripts do.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(OTPV_PACK "${CMAKE_CURRENT_BINARY_DIR}/pictures.pak")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../tools/pack_pictures.py" --skin "${STAGE_DIR}/data/skin"
  --lists "${CMAKE_CURRENT_SOURCE_DIR}/assets/screens.txt" --out "${OTPV_PACK}" RESULT_VARIABLE OTPV_PACKED)
if(NOT OTPV_PACKED EQUAL 0)
  message(FATAL_ERROR "pack_pictures.py failed with ${Python3_EXECUTABLE}: it needs Pillow (pip install pillow); another Python: -DPython3_EXECUTABLE=...")
endif()
file(GLOB_RECURSE OTPV_PICTURES "${STAGE_DIR}/data/skin/*.png")
file(REMOVE ${OTPV_PICTURES})
file(COPY "${OTPV_PACK}" DESTINATION "${STAGE_DIR}/data/skin")
set(SOUND_ARGS)
set(ROOM_SOUNDS)
if(OTPV_ROOMS)
  set(ROOM_SOUNDS song_select/entry_2p_add.ogg)
endif()
# What audio_vita.c's SKIN_SOUNDS and main_vita.c's MUSIC name.
set(HIT_SOUNDS)
foreach(n RANGE 20)  # settings.h: NEIRO_SETS
  list(APPEND HIT_SOUNDS hit_sounds/${n}/don.ogg hit_sounds/${n}/ka.ogg)
endforeach()
foreach(s ${HIT_SOUNDS} ${ROOM_SOUNDS}
  don.ogg ka.ogg balloon_pop.ogg kusudama_pop.ogg adlib.ogg entry/select_mode.ogg
  song_select/ura_switch.ogg song_select/cancel.ogg song_select/voice_start_song_1p.ogg
  combo/50_1p.ogg combo/100_1p.ogg combo/200_1p.ogg combo/300_1p.ogg combo/400_1p.ogg
  combo/500_1p.ogg combo/600_1p.ogg combo/700_1p.ogg combo/800_1p.ogg combo/900_1p.ogg
  combo/1000_1p.ogg game/fail.ogg game/clear.ogg game/full_combo.ogg game/donderful_combo.ogg
  song_select/skip.ogg song_select/voice_options_1p.ogg song_select/voice_enter.ogg
  entry/entry_start_1p.ogg result/count_up_loop_c.ogg result/count_stop.ogg
  result/achieve_tamashii_l.ogg result/don_big.ogg result/atmos_clear_c.ogg
  result/scorerank_c.ogg result/crown_silver_c.ogg result/crown_gold_c.ogg
  result/crown_rainbow_c.ogg result/high_score_voice_1p.ogg result/full_combo_voice_1p.ogg
  result/max_fail_voice_1p.ogg result/fail_voice_1p.ogg result/clear_voice_1p.ogg
  result/max_clear_voice_1p.ogg result/high_score_voice_2p.ogg result/full_combo_voice_2p.ogg
  result/max_fail_voice_2p.ogg result/fail_voice_2p.ogg result/clear_voice_2p.ogg
  result/max_clear_voice_2p.ogg entry/bgm.ogg song_select/bgm.ogg result/bgm.ogg
  dan_select/bgm.ogg dan_result/bgm.ogg
  dan_select/dan_select.ogg dan_select/confirm_box.ogg dan_select/dan_confirm.ogg
  song_select/dan_intro.ogg game/dan_failed.ogg game/fusuma_close.ogg
  game/fusuma_open.ogg dan_result/announce.ogg dan_result/partial_intro.ogg
  dan_result/partial_plate.ogg dan_result/total_intro.ogg dan_result/count_up_loop.ogg
  dan_result/achieve_tamashii.ogg dan_result/gauge_up_loop.ogg dan_result/gauge_down_loop.ogg
  dan_result/gauge_judgement.ogg dan_result/stamp_clear_normal.ogg dan_result/stamp_clear_upper.ogg
  dan_result/stamp_notclear.ogg dan_result/atmos_clear.ogg dan_result/voice_clear_normal.ogg
  dan_result/voice_clear_upper.ogg dan_result/voice_notclear.ogg dan_result/advance_intro.ogg
  dan_result/voice_advance.ogg dan_result/advance_shogo.ogg dan_result/voice_glad.ogg
  dan_result/popup_superlative.ogg)
  if(EXISTS "${OTPV_SOUND_DIR}/${s}")
    list(APPEND SOUND_ARGS FILE "${OTPV_SOUND_DIR}/${s}" "data/sound/${s}")
  endif()
endforeach()
if(EXISTS "${OTPV_GAME_SOUND_DIR}/presented/ourtaiko.ogg")  # the title page's voice
  list(APPEND SOUND_ARGS FILE "${OTPV_GAME_SOUND_DIR}/presented/ourtaiko.ogg" "data/sound/presented/ourtaiko.ogg")
endif()

vita_create_self(${PROJECT_NAME}.self ${PROJECT_NAME})

vita_create_vpk(${PROJECT_NAME}.vpk ${VITA_TITLEID} ${PROJECT_NAME}.self
  VERSION ${VITA_VERSION}
  NAME ${VITA_APPNAME}
  FILE ${CMAKE_CURRENT_SOURCE_DIR}/../vita/sce_sys/icon0.png sce_sys/icon0.png
  FILE ${CMAKE_CURRENT_SOURCE_DIR}/../vita/sce_sys/pic0.png sce_sys/pic0.png
  FILE ${CMAKE_CURRENT_SOURCE_DIR}/../vita/sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE ${CMAKE_CURRENT_SOURCE_DIR}/../vita/sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE ${CMAKE_CURRENT_SOURCE_DIR}/../vita/sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
  FILE ${STAGE_DIR}/data/skin data/skin
  FILE ${STAGE_DIR}/data/stage data/stage
  FILE ${STAGE_DIR}/data/fonts data/fonts
  FILE ${CMAKE_CURRENT_SOURCE_DIR}/assets/cacert.pem data/cacert.pem
  FILE ${CMAKE_CURRENT_SOURCE_DIR}/assets/licenses/nghttp2.txt data/licenses/nghttp2.txt
  ${PLATE_ARGS}
  ${SOUND_ARGS}
)
