cmake_minimum_required(VERSION 3.16)

# The world mode spike: see main.c and ../B5-world.md. From the repository's root, with VitaSDK and vita2d:
#   python docs/feasibility/world-spike/convert.py ref/OurTaikoPlay/Assets/OurTaiko <somewhere>/world.bin
#   cmake -S docs/feasibility/world-spike -B <somewhere>/build -DWORLD_BIN=<somewhere>/world.bin
#   cmake --build <somewhere>/build
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "VitaSDK toolchain file")
endif()
project(world_spike C)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(WORLD_BIN "" CACHE FILEPATH "What convert.py wrote")
if(NOT EXISTS "${WORLD_BIN}")
  message(FATAL_ERROR "Pass -DWORLD_BIN=, written by convert.py")
endif()
option(SPIKE_PICTURES "Stay a moment at the end of every setting, for a script that takes pictures" OFF)

set(VITA_TITLEID "OTWS00001")  # not the game's
set(VITA_APPNAME "OT World Spike")
set(SCE_SYS "${CMAKE_CURRENT_SOURCE_DIR}/../../../port/spike/sce_sys")

add_executable(world_spike main.c)
target_compile_options(world_spike PRIVATE -std=gnu11 -O2 -ffp-contract=off -Wall -Wextra -Wno-missing-field-initializers)
if(SPIKE_PICTURES)
  target_compile_definitions(world_spike PRIVATE SPIKE_PICTURES)
endif()
# Of vita2d only its compiled programs are used.
target_link_libraries(world_spike vita2d SceGxm_stub SceDisplay_stub SceCtrl_stub ScePower_stub SceSysmem_stub SceKernelThreadMgr_stub SceProcessmgr_stub m)
vita_create_self(world_spike.self world_spike)
vita_create_vpk(world_spike.vpk ${VITA_TITLEID} world_spike.self VERSION 00.01 NAME ${VITA_APPNAME}
  FILE ${WORLD_BIN} world.bin
  FILE ${SCE_SYS}/icon0.png sce_sys/icon0.png
  FILE ${SCE_SYS}/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE ${SCE_SYS}/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE ${SCE_SYS}/livearea/contents/template.xml sce_sys/livearea/contents/template.xml)
