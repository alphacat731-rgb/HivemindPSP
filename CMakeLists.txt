cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    if(DEFINED ENV{VITASDK})
        set(CMAKE_TOOLCHAIN_FILE "${VITASDK}/share/vita.toolchain.cmake"
            CACHE PATH "VitaSDK toolchain")
    else()
        message(FATAL_ERROR "VITASDK is not defined")
    endif()
endif()

project(HivemindVita VERSION 1.0 LANGUAGES C)
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "HivemindVita")
set(VITA_TITLEID "HIVM00001")
set(VITA_VERSION "01.00")

set(VITA_REAVPLAYER_MODULE "" CACHE FILEPATH
    "Path to pinned reAvPlayer.suprx compatibility module")
if(NOT EXISTS "${VITA_REAVPLAYER_MODULE}")
    message(FATAL_ERROR "reAvPlayer.suprx is required; set VITA_REAVPLAYER_MODULE")
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(HIVEMIND_ASSET_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated-assets")
execute_process(
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/create_vita_assets.py"
            "${HIVEMIND_ASSET_DIR}"
            "${CMAKE_CURRENT_SOURCE_DIR}/ICON0.png"
    RESULT_VARIABLE ASSET_RESULT
)
if(NOT ASSET_RESULT EQUAL 0)
    message(FATAL_ERROR "Failed to generate LiveArea assets")
endif()

add_executable(HivemindVita src/main.c)
target_compile_options(HivemindVita PRIVATE
    -Wall -Wextra -O3 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard
    -ffunction-sections -fdata-sections
)
target_link_options(HivemindVita PRIVATE
    -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -Wl,--gc-sections
)
target_link_libraries(HivemindVita
    vita2d ScePgf_stub jpeg png z
    SceAvPlayer_stub SceAudio_stub SceCtrl_stub SceDisplay_stub
    SceGxm_stub SceAppMgr_stub SceCommonDialog_stub
    SceSysmodule_stub SceKernelModulemgr_stub SceProcessmgr_stub
    SceKernelThreadMgr_stub SceSysmem_stub SceIofilemgr_stub m
)

vita_create_self(HivemindVita.self HivemindVita)
vita_create_vpk(HivemindVita.vpk ${VITA_TITLEID} HivemindVita.self
    VERSION ${VITA_VERSION}
    NAME ${VITA_APP_NAME}
    FILE "${HIVEMIND_ASSET_DIR}/sce_sys/icon0.png" sce_sys/icon0.png
    FILE "${HIVEMIND_ASSET_DIR}/sce_sys/livearea/contents/bg.png" sce_sys/livearea/contents/bg.png
    FILE "${HIVEMIND_ASSET_DIR}/sce_sys/livearea/contents/startup.png" sce_sys/livearea/contents/startup.png
    FILE "${HIVEMIND_ASSET_DIR}/sce_sys/livearea/contents/template.xml" sce_sys/livearea/contents/template.xml
    FILE "${VITA_REAVPLAYER_MODULE}" modules/reAvPlayer.suprx
    FILE "${CMAKE_CURRENT_SOURCE_DIR}/intro.mp4" intro.mp4
    FILE "${CMAKE_CURRENT_SOURCE_DIR}/licenses/reAvPlayer-MIT.txt" licenses/reAvPlayer-MIT.txt
    FILE "${CMAKE_CURRENT_SOURCE_DIR}/README-Vita.md" README.txt
)
