cmake_minimum_required(VERSION 3.16)

# PS Vita 1000 / 2000 (HENkaku / VitaSDK) build for the OurTaikoPlay rewrite.
#
# Prerequisites:
#   export VITASDK=/path/to/vitasdk        (Windows: set VITASDK=C:\vitasdk)
#   vdpm vita2d libvorbis   (or: vdpm install vita2d libvorbisfile --latest)
#
# Build:
#   cmake -S port/vita -B build/vita -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/vita
# Output: build/vita/ourtaiko.vpk

project(ourtaiko C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_TITLEID  "OTPV00001")
set(VITA_APPNAME  "OurTaikoPlay")
set(VITA_VERSION  "00.10")

# Cortex-A9: no NEON FMA rounding surprises in timing code, and keep FP strictly IEEE-754.
add_compile_options(-O2 -fno-fast-math -ffp-contract=off -ftrivial-auto-var-init=zero)
add_compile_options(-Wall -Wextra -Wno-unused-parameter)

# Portable core (host-testable, no platform headers).
set(CORE_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/../src/tja/tja.cpp
)

add_executable(${PROJECT_NAME}
  src/main.cpp
  ${CORE_SOURCES}
)

target_include_directories(${PROJECT_NAME} PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../src
  ${CMAKE_CURRENT_SOURCE_DIR}/../src/tja
)

target_link_libraries(${PROJECT_NAME}
  vita2d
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
  c
  m
)

vita_create_self(${PROJECT_NAME}.self ${PROJECT_NAME})

vita_create_vpk(${PROJECT_NAME}.vpk ${VITA_TITLEID} ${PROJECT_NAME}.self
  VERSION ${VITA_VERSION}
  NAME ${VITA_APPNAME}
  FILE sce_sys/icon0.png sce_sys/icon0.png
  FILE sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
)
