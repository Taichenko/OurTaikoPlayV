cmake_minimum_required(VERSION 3.16)

# OurTaikoPlay V 鈥?OurTaikoPlay's screens on the PS Vita 1000, built from the game's own assets:
#  - OTPlayNijiiroSkin (DefaultSkin submodule) pictures and sounds
#  - Resources/Stage .otanim animations (rendered by src/otanim.c)
#  - Fonts: ResourceHanRoundedCN-Heavy (UI) and 澶ф睙鎴峰嫎浜祦 (titles, converted OTF鈫扵TF)
#
# Prepare the staged assets first (also downsizes textures 1:1 with the Vita's 0.5 scale):
#   python port/tools/optimize_assets.py --skin <skin/Graphics> ^
#        --stage <OurTaikoPlay/Assets/OurTaiko/Resources/Stage> --fonts <ui.ttf,title.ttf> ^
#        --out C:/Temp/otpv-assets
#
#   cmake -S port/app -B C:/Temp/otpv-vita -G Ninja -DCMAKE_BUILD_TYPE=Release ^
#         -DCMAKE_TOOLCHAIN_FILE="$env:VITASDK/share/vita.toolchain.cmake" ^
#         -DOTPV_SKIN_DIR=C:/Temp/otpv-assets/skin ^
#         -DOTPV_STAGE_DIR=C:/Temp/otpv-assets/stage ^
#         -DOTPV_FONT_DIR=C:/Temp/otpv-assets/fonts ^
#         -DOTPV_SOUND_DIR=C:/Temp/OTPlayNijiiroSkin/Sounds
#   cmake --build C:/Temp/otpv-vita

project(OurTaikoPlayV C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_TITLEID  "OTPV00002")
set(VITA_APPNAME  "OurTaikoPlayV")
set(VITA_VERSION  "00.40")

set(OTPV_SKIN_DIR  "C:/Temp/otpv-assets/skin"  CACHE PATH "Staged OTPlayNijiiroSkin Graphics folder")
set(OTPV_STAGE_DIR "C:/Temp/otpv-assets/stage" CACHE PATH "Staged .otanim folder (header/scene/footer/dancers)")
set(OTPV_FONT_DIR  "C:/Temp/otpv-assets/fonts" CACHE PATH "ui.ttf and title.ttf")
set(OTPV_SOUND_DIR "C:/Temp/OTPlayNijiiroSkin/Sounds" CACHE PATH "OTPlayNijiiroSkin Sounds folder")

if(NOT EXISTS "${OTPV_SKIN_DIR}/game/lane/drum.png")
  message(FATAL_ERROR "Staged skin not found at OTPV_SKIN_DIR=${OTPV_SKIN_DIR}")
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
  src/audio_vita.c
  src/game.c
  src/skin.c
  src/otanim.c
  src/stage.c
  src/don3d.c
  src/songlib.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../src/tja/tja.cpp
)

target_include_directories(${PROJECT_NAME} PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src
  ${CMAKE_CURRENT_SOURCE_DIR}/../src/tja
)

target_link_libraries(${PROJECT_NAME}
  vita2d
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
  SceLibKernel_stub
  m
)

# ---- stage the assets the game reads ------------------------------------------------------
set(STAGE_DIR "${CMAKE_CURRENT_BINARY_DIR}/stage")
file(REMOVE_RECURSE "${STAGE_DIR}/data/skin" "${STAGE_DIR}/data/stage" "${STAGE_DIR}/data/fonts" "${STAGE_DIR}/data/sound")
file(COPY "${OTPV_SKIN_DIR}" DESTINATION "${STAGE_DIR}/data" PATTERN "tj_select" EXCLUDE PATTERN "select_nijiiro" EXCLUDE)
file(COPY "${OTPV_STAGE_DIR}" DESTINATION "${STAGE_DIR}/data")
file(COPY "${OTPV_FONT_DIR}" DESTINATION "${STAGE_DIR}/data")
# Packed OurTaikoPlay select-screen sheets (same layout as the reference OurTaikoPlayV port).
# They live under data/skin/select_nijiiro because the select renderer resolves them through skin_get().
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/assets/select_nijiiro" DESTINATION "${STAGE_DIR}/data/skin")
set(SOUND_ARGS)
foreach(s don.ogg ka.ogg balloon_pop.ogg kusudama_pop.ogg adlib.ogg)
  if(EXISTS "${OTPV_SOUND_DIR}/${s}")
    list(APPEND SOUND_ARGS FILE "${OTPV_SOUND_DIR}/${s}" "data/sound/${s}")
  endif()
endforeach()

vita_create_self(${PROJECT_NAME}.self ${PROJECT_NAME})

vita_create_vpk(${PROJECT_NAME}.vpk ${VITA_TITLEID} ${PROJECT_NAME}.self
  VERSION ${VITA_VERSION}
  NAME ${VITA_APPNAME}
  FILE ${CMAKE_CURRENT_SOURCE_DIR}/../vita/sce_sys/icon0.png sce_sys/icon0.png
  FILE ${CMAKE_CURRENT_SOURCE_DIR}/../vita/sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE ${CMAKE_CURRENT_SOURCE_DIR}/../vita/sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE ${CMAKE_CURRENT_SOURCE_DIR}/../vita/sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
  FILE ${STAGE_DIR}/data/skin data/skin
  FILE ${STAGE_DIR}/data/stage data/stage
  FILE ${STAGE_DIR}/data/fonts data/fonts
  ${SOUND_ARGS}
)
