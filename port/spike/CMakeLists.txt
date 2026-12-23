cmake_minimum_required(VERSION 3.16)

# De-risk spike (see docs/OPTION_DECISION.md 搂4): link the Rust judgment core into a tiny Vita
# program and see whether it builds and how fast it runs on a Cortex-A9.
#
# Build the library first, from port/rust:
#   cargo build -Z build-std=std,panic_abort --target=armv7-sony-vita-newlibeabihf --release
# then:
#   cmake -S port/spike -B build/spike -DCMAKE_BUILD_TYPE=Release \
#         -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake"
#   cmake --build build/spike

project(ourtaiko_spike C)

include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_TITLEID "OTSP00001")
set(VITA_APPNAME "OT Spike")
set(VITA_VERSION "00.01")

add_compile_options(-O2 -ffp-contract=off -Wall -Wextra)

# Where cargo put the static library. Override with -DOT_CORE_LIB=... if the toolchain dir differs.
set(OT_CORE_LIB
  "${CMAKE_CURRENT_SOURCE_DIR}/../rust/target/armv7-sony-vita-newlibeabihf/release/libourtaiko_core.a"
  CACHE FILEPATH "Rust core static library")
if(NOT EXISTS "${OT_CORE_LIB}")
  message(FATAL_ERROR
    "libourtaiko_core.a not found at ${OT_CORE_LIB}\n"
    "Build it first: cd port/rust && cargo build -Z build-std=std,panic_abort "
    "--target=armv7-sony-vita-newlibeabihf --release")
endif()

add_executable(ourtaiko_spike main.c)
target_include_directories(ourtaiko_spike PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../rust/include")
# Rust's std on newlib: the archive is linked as a whole group so the compiler-builtins and
# std symbols resolve regardless of order.
target_link_libraries(ourtaiko_spike
  -Wl,--start-group
  "${OT_CORE_LIB}"
  -Wl,--end-group
  vita2d
  ScePvf_stub
  SceGxm_stub
  SceDisplay_stub
  SceCtrl_stub
  SceKernelThreadMgr_stub
  ScePower_stub
  SceKernelModulemgr_stub
  SceCommonDialog_stub
  SceAppMgr_stub
  SceLibKernel_stub
  pthread
  c
  m
)
# Rust std's unix pal pulls in pthread symbols; --gc-sections keeps the rest from being dragged in.
target_link_options(ourtaiko_spike PRIVATE -Wl,--gc-sections)

vita_create_self(ourtaiko_spike.self ourtaiko_spike)

vita_create_vpk(ourtaiko_spike.vpk ${VITA_TITLEID} ourtaiko_spike.self
  VERSION ${VITA_VERSION}
  NAME ${VITA_APPNAME}
  FILE sce_sys/icon0.png sce_sys/icon0.png
  FILE sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
)